/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "EffectInstance.h"
#include "EffectInstancePrivate.h"

#include <map>
#include <set>
#include <unordered_set>
#include <vector>
#include <sstream> // stringstream
#include <algorithm> // min, max
#include <atomic>
#include <fstream>
#include <bitset>
#include <cassert>
#include <limits>
#include <new> // std::bad_alloc
#include <stdexcept>
#include <tuple> // tie

#include <QReadWriteLock>
#include <QCoreApplication>
#include <QtConcurrentMap> // QtConcurrent
#include <QtConcurrentRun> // QtConcurrent

#include <ofxNatron.h>

#include "Global/QtCompat.h"

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/BlockingBackgroundRender.h"
#include "Engine/Cache.h"
#include "Engine/DiskCacheNode.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Log.h"
#include "Engine/MemoryInfo.h" // printAsRAM
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/GraphDepthGuard.h"
#include "Engine/GroupOutput.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/PluginMemory.h"
#include "Engine/Project.h"
#include "Engine/OcioParamNames.h"
#include "Engine/RenderStats.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/ReadNode.h"
#include "Engine/Settings.h"
#include "Engine/Timer.h"
#include "Engine/Transform.h"
#include "Engine/UndoCommand.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Engine/WriteNode.h"

//#define NATRON_ALWAYS_ALLOCATE_FULL_IMAGE_BOUNDS


NATRON_NAMESPACE_ENTER


class KnobFile;
class KnobOutputFile;


void
EffectInstance::addThreadLocalInputImageTempPointer(int inputNb,
                                                    const ImagePtr & img)
{
    _imp->addInputImageTempPointer(inputNb, img);
}

EffectInstance::EffectInstance(NodePtr node)
    : NamedKnobHolder( node ? node->getApp() : AppInstancePtr() )
    , _node(node)
    , _imp( new Implementation(this) )
{
    if (node) {
        if ( !node->isRenderScaleSupportEnabledForPlugin() ) {
            setSupportsRenderScaleMaybe(eSupportsNo);
        }
    }
}

EffectInstance::EffectInstance(const EffectInstance& other)
    : NamedKnobHolder(other)
    , LockManagerI<Image>()
    , std::enable_shared_from_this<EffectInstance>()
    , _node( other.getNode() )
    , _imp( new Implementation(*other._imp) )
{
    _imp->_publicInterface = this;
}

void
EffectInstance::keepNodeAlive()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->keptNode = getNode();
}

EffectInstance::~EffectInstance()
{
    // a render whose end never came (the node was deleted first)
    if ( _imp->diskRenderCounted.exchange(false) ) {
        KnobHelper::countDiskRender(false);
    }
}

void
EffectInstance::lock(const ImagePtr & entry)
{
    NodePtr n = _node.lock();

    n->lock(entry);
}

GPUSupport
EffectInstance::supportsGPURender(GPUApi /*api*/) const
{
    return GPUSupport::None;
}

bool
EffectInstance::tryLock(const ImagePtr & entry)
{
    NodePtr n = _node.lock();

    return n->tryLock(entry);
}

void
EffectInstance::unlock(const ImagePtr & entry)
{
    NodePtr n = _node.lock();

    n->unlock(entry);
}


/**
 * @brief Add the layers from the inputList to the toList if they do not already exist in the list.
 * For the color plane, if it already existed in toList it is replaced by the value in inputList
 **/
static void mergeLayersList(const std::list<ImagePlaneDesc>& inputList,
                            std::list<ImagePlaneDesc>* toList)
{
    for (std::list<ImagePlaneDesc>::const_iterator it = inputList.begin(); it != inputList.end(); ++it) {

        std::list<ImagePlaneDesc>::iterator foundMatch = ImagePlaneDesc::findEquivalentLayer(*it, toList->begin(), toList->end());

        // If we found the color plane, replace it by this color plane which may have changed (e.g: input was Color.RGB but this node Color.RGBA)
        if (foundMatch != toList->end()) {
            toList->erase(foundMatch);
        }
        toList->push_back(*it);

    } // for each input components
} // mergeLayersList

/**
 * @brief Remove any layer from the toRemove list from toList.
 **/
static void removeFromLayersList(const std::list<ImagePlaneDesc>& toRemove,
                                 std::list<ImagePlaneDesc>* toList)
{
    for (std::list<ImagePlaneDesc>::const_iterator it = toRemove.begin(); it != toRemove.end(); ++it) {
        std::list<ImagePlaneDesc>::iterator foundMatch = ImagePlaneDesc::findEquivalentLayer<std::list<ImagePlaneDesc>::iterator>(*it, toList->begin(), toList->end());
        if (foundMatch != toList->end()) {
            toList->erase(foundMatch);
        }
    } // for each input components

} // removeFromLayersList


const std::vector<std::string>&
EffectInstance::getUserPlanes() const
{
    std::list<ImagePlaneDesc> projectLayers = getApp()->getProject()->getProjectDefaultLayers();


    std::list<ImagePlaneDesc> userCreatedLayers;
    getNode()->getUserCreatedComponents(&userCreatedLayers);
    mergeLayersList(userCreatedLayers, &projectLayers);

    std::vector<std::string> planes;
    planes.reserve( projectLayers.size() );
    for (std::list<ImagePlaneDesc>::iterator it = projectLayers.begin(); it != projectLayers.end(); ++it) {
        planes.push_back( ImagePlaneDesc::mapPlaneToOFXPlaneString(*it) );
    }

    // The values of kNatronOfxExtraCreatedPlanes point into these strings: replace them only when the planes changed,
    // so that the strings a plug-in got from an earlier read stay valid when it reads the property again (#2030).
    // They are per thread, so another thread never replaces them under a plug-in that reads them.
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();
    assert(tls);
    if (tls->userPlaneStrings != planes) {
        tls->userPlaneStrings.swap(planes);
    }

    return tls->userPlaneStrings;
}

void
EffectInstance::clearPluginMemoryChunks()
{
    // This will remove the mem from the pluginMemoryChunks list
    QMutexLocker l(&_imp->pluginMemoryChunksMutex);
    for (std::list<PluginMemoryWPtr>::iterator it = _imp->pluginMemoryChunks.begin(); it!=_imp->pluginMemoryChunks.end(); ++it) {
        PluginMemoryPtr mem = it->lock();
        if (!mem) {
            continue;
        }
        mem->setUnregisterOnDestructor(false);
    }
    _imp->pluginMemoryChunks.clear();
}

#ifdef DEBUG
void
EffectInstance::setCanSetValue(bool can)
{
    _imp->getOrCreateTLSData()->canSetValue.push_back(can);
}

void
EffectInstance::invalidateCanSetValueFlag()
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    assert(tls);
    assert( !tls->canSetValue.empty() );
    tls->canSetValue.pop_back();
}

bool
EffectInstance::isDuringActionThatCanSetValue() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return true;
    }
    if ( tls->canSetValue.empty() ) {
        return true;
    }

    return tls->canSetValue.back();
}

#endif //DEBUG

void
EffectInstance::setNodeRequestThreadLocal(const NodeFrameRequestPtr & nodeRequest)
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        assert(false);

        return;
    }
    std::list<ParallelRenderArgsPtr>& argsList = tls->frameArgs;
    if ( argsList.empty() ) {
        return;
    }
    argsList.back()->request = nodeRequest;
}

void
EffectInstance::setParallelRenderArgsTLS(double time,
                                         ViewIdx view,
                                         bool isRenderUserInteraction,
                                         bool isSequential,
                                         U64 nodeHash,
                                         const AbortableRenderInfoPtr& abortInfo,
                                         const NodePtr & treeRoot,
                                         int visitsCount,
                                         const NodeFrameRequestPtr & nodeRequest,
                                         const OpenGLFrameLease* glLease,
                                         int textureIndex,
                                         const TimeLine* timeline,
                                         bool isAnalysis,
                                         bool isDuringPaintStrokeCreation,
                                         const NodesList & rotoPaintNodes,
                                         RenderSafetyEnum currentThreadSafety,
                                         PluginOpenGLRenderSupport currentOpenGLSupport,
                                         bool doNanHandling,
                                         bool draftMode,
                                         const RenderStatsPtr & stats)
{
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();
    std::list<ParallelRenderArgsPtr>& argsList = tls->frameArgs;
    ParallelRenderArgsPtr args = std::make_shared<ParallelRenderArgs>();

    args->time = time;
    args->timeline = timeline;
    args->view = view;
    args->isRenderResponseToUserInteraction = isRenderUserInteraction;
    args->isSequentialRender = isSequential;
    args->request = nodeRequest;
    if (nodeRequest) {
        args->nodeHash = nodeRequest->nodeHash;
    } else {
        args->nodeHash = nodeHash;
    }
    assert(abortInfo);
    args->abortInfo = abortInfo;
    args->treeRoot = treeRoot;
    args->visitsCount = visitsCount;
    args->textureIndex = textureIndex;
    args->isAnalysis = isAnalysis;
    args->isDuringPaintStrokeCreation = isDuringPaintStrokeCreation;
    args->currentThreadSafety = currentThreadSafety;
    args->currentOpenglSupport = currentOpenGLSupport;
    args->gpuApiOrder = getNode()->getGPUApiOrder();
    args->rotoPaintNodes = rotoPaintNodes;
    args->doNansHandling = isAnalysis ? false : doNanHandling;
    args->draftMode = draftMode;
    args->tilesSupported = getNode()->getCurrentSupportTiles();
    args->stats = stats;
    args->openGLLease = glLease;
    argsList.push_back(args);
}

bool
EffectInstance::pushParallelRenderArgsTLS(double time,
                                          U64 nodeHash)
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( !tls || tls->frameArgs.empty() ) {
        return false;
    }
    const ParallelRenderArgsPtr current = tls->frameArgs.back();
    ParallelRenderArgsPtr args = std::make_shared<ParallelRenderArgs>();

    // Field by field: ParallelRenderArgs is not copyable (frameVaryingOrAnimatedRecursive is atomic; left at -1,
    // unknown, it is computed again). A field added to ParallelRenderArgs must be copied here too.
    args->time = time;
    args->timeline = current->timeline;
    args->nodeHash = nodeHash;
    // no request: it was made for the time and hash of the frame
    args->view = current->view;
    args->abortInfo = current->abortInfo;
    args->treeRoot = current->treeRoot;
    args->visitsCount = current->visitsCount;
    // no RotoPaint nodes: invalidateParallelRenderArgsTLS() would remove their render args too
    args->stats = current->stats;
    args->openGLLease = current->openGLLease;
    args->upstreamNeedsGPU = current->upstreamNeedsGPU;
    args->textureIndex = current->textureIndex;
    args->currentThreadSafety = current->currentThreadSafety;
    args->currentOpenglSupport = current->currentOpenglSupport;
    args->gpuApiOrder = current->gpuApiOrder;
    args->alphaToColor = current->alphaToColor;
    args->unlicensedRenderContinued = current->unlicensedRenderContinued;
    args->isRenderResponseToUserInteraction = current->isRenderResponseToUserInteraction;
    args->isSequentialRender = current->isSequentialRender;
    args->frameOrderRender = current->frameOrderRender;
    args->isAnalysis = current->isAnalysis;
    args->isDuringPaintStrokeCreation = current->isDuringPaintStrokeCreation;
    args->doNansHandling = current->doNansHandling;
    args->draftMode = current->draftMode;
    args->isThumbnailRender = current->isThumbnailRender;
    args->tilesSupported = current->tilesSupported;
    tls->frameArgs.push_back(args);

    return true;
}

bool
EffectInstance::getThreadLocalRotoPaintTreeNodes(NodesList* nodes) const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return false;
    }
    if ( tls->frameArgs.empty() ) {
        return false;
    }
    *nodes = tls->frameArgs.back()->rotoPaintNodes;

    return true;
}

void
EffectInstance::setDuringPaintStrokeCreationThreadLocal(bool duringPaintStroke)
{
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();

    tls->frameArgs.back()->isDuringPaintStrokeCreation = duringPaintStroke;
}

void
EffectInstance::invalidateParallelRenderArgsTLS()
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return;
    }

    assert( !tls->frameArgs.empty() );
    const ParallelRenderArgsPtr& back = tls->frameArgs.back();
    for (NodesList::iterator it = back->rotoPaintNodes.begin(); it != back->rotoPaintNodes.end(); ++it) {
        // a RotoPaint tree node destroyed during the render keeps these arguments on its effect, which is going away
        if (EffectInstancePtr rotoPaintEffect = (*it)->getEffectInstance()) {
            rotoPaintEffect->invalidateParallelRenderArgsTLS();
        }
    }
    tls->frameArgs.pop_back();
}

ParallelRenderArgsPtr
EffectInstance::getParallelRenderArgsTLS() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( !tls || tls->frameArgs.empty() ) {
        return ParallelRenderArgsPtr();
    }

    return tls->frameArgs.back();
}

AlphaToColorEnum
EffectInstance::getAlphaToColorOfRender() const
{
    const ParallelRenderArgsPtr args = getParallelRenderArgsTLS();

    return args ? args->alphaToColor : getApp()->getProject()->getAlphaToColor();
}

bool
EffectInstance::isUnlicensedRenderContinuedOfRender() const
{
    const ParallelRenderArgsPtr args = getParallelRenderArgsTLS();

    return args ? args->unlicensedRenderContinued : appPTR->getCurrentSettings()->isUnlicensedRenderContinued();
}

U64
EffectInstance::getHash() const
{
    NodePtr n = _node.lock();

    return n->getHashValue();
}

U64
EffectInstance::getRenderHash() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( !tls || tls->frameArgs.empty() ) {
        //No tls: get the GUI hash
        return getHash();
    }

    const ParallelRenderArgsPtr &args = tls->frameArgs.back();

    if (args->request) {
        //A request pass was made, Hash for this thread was already computed, use it
        return args->request->nodeHash;
    }

    //Use the hash that was computed when we set the ParallelRenderArgs TLS
    return args->nodeHash;
}

bool
EffectInstance::Implementation::aborted(bool isRenderResponseToUserInteraction,
                                        const AbortableRenderInfoPtr& abortInfo,
                                        const EffectInstancePtr& treeRoot)
{
    if (!isRenderResponseToUserInteraction) {
        // Rendering is playback or render on disk

        // If we have abort info, e just peek the atomic int inside the abort info, this is very fast
        if ( abortInfo && abortInfo->isAborted() ) {
            return true;
        }

        // Fallback on the flag set on the node that requested the render in OutputSchedulerThread
        if (treeRoot) {
            OutputEffectInstance* effect = dynamic_cast<OutputEffectInstance*>( treeRoot.get() );
            assert(effect);
            if (effect) {
                return effect->isSequentialRenderBeingAborted();
            }
        }

        // We have no other means to know if abort was called
        return false;
    } else {
        // This is a render issued to refresh the image on the Viewer

        if ( !abortInfo || !abortInfo->canAbort() ) {
            // We do not have any abortInfo set or this render is not abortable. This should be avoided as much as possible!
            return false;
        }

        // This is very fast, we just peek the atomic int inside the abort info
        if ( (int)abortInfo->isAborted() ) {
            return true;
        }

        // If this node can start sequential renders (e.g: start playback like on the viewer or render on disk) and it is already doing a sequential render, abort
        // this render, unless that sequential render is being aborted: it shows nothing more, and this render may be the
        // one that shows the current frame when it stops (ViewerTab::onEngineStopped(), which its renderFinished calls
        // while the scheduler thread is still ending it, #2435). The abort is read first: the scheduler thread clears its
        // active state before its abort (GenericSchedulerThread::run()), so the other order could see it active, then
        // not aborted, at the end of an aborted render.
        OutputEffectInstance* isRenderEffect = dynamic_cast<OutputEffectInstance*>( treeRoot.get() );
        if (isRenderEffect) {
            if ( !isRenderEffect->isSequentialRenderBeingAborted() && isRenderEffect->isDoingSequentialRender() ) {
                return true;
            }
        }

        // The render was not aborted
        return false;
    }
}

bool
EffectInstance::aborted() const
{
    QThread* thisThread = QThread::currentThread();

    /* If this thread is an AbortableThread, this function will be extremely fast*/
    AbortableThread* isAbortableThread = dynamic_cast<AbortableThread*>(thisThread);

    /**
       The solution here is to store per-render info on the thread that we retrieve.
       These info contain an atomic integer determining whether this particular render was aborted or not.
       If this thread does not have abort info yet on it, we retrieve them from the thread-local storage of this node
       and set it.
       Threads that start a render generally already have the AbortableThread::setAbortInfo function called on them, but
       threads spawned from the thread pool may not.
     **/
    bool isRenderUserInteraction;
    AbortableRenderInfoPtr abortInfo;
    EffectInstancePtr treeRoot;


    if ( !isAbortableThread || !isAbortableThread->getAbortInfo(&isRenderUserInteraction, &abortInfo, &treeRoot) ) {
        // If this thread is not abortable or we did not set the abort info for this render yet, retrieve them from the TLS of this node.
        EffectTLSDataPtr tls = _imp->getTLSData();
        if (!tls) {
            return false;
        }
        if ( tls->frameArgs.empty() ) {
            return false;
        }
        const ParallelRenderArgsPtr & args = tls->frameArgs.back();
        isRenderUserInteraction = args->isRenderResponseToUserInteraction;
        abortInfo = args->abortInfo.lock();
        if (args->treeRoot) {
            treeRoot = args->treeRoot->getEffectInstance();
        }

        if (isAbortableThread) {
            isAbortableThread->setAbortInfo(isRenderUserInteraction, abortInfo, treeRoot);
        }
    }

    // The internal function that given a AbortableRenderInfoPtr determines if a render was aborted or not
    return Implementation::aborted(isRenderUserInteraction,
                                   abortInfo,
                                   treeRoot);
} // EffectInstance::aborted

bool
EffectInstance::shouldCacheOutput(bool isFrameVaryingOrAnimated,
                                  double time,
                                  ViewIdx view,
                                  int visitsCount) const
{
    NodePtr n = _node.lock();

    return n->shouldCacheOutput(isFrameVaryingOrAnimated, time, view, visitsCount);
}

U64
EffectInstance::getKnobsAge() const
{
    return getNode()->getKnobsAge();
}

void
EffectInstance::setKnobsAge(U64 age)
{
    getNode()->setKnobsAge(age);
}

const std::string &
EffectInstance::getScriptName() const
{
    return getNode()->getScriptName();
}

std::string
EffectInstance::getScriptName_mt_safe() const
{
    return getNode()->getScriptName_mt_safe();
}

std::string
EffectInstance::getFullyQualifiedName() const
{
    return getNode()->getFullyQualifiedName();
}

int
EffectInstance::getRenderViewsCount() const
{
    return getApp()->getProject()->getProjectViewsCount();
}

bool
EffectInstance::hasOutputConnected() const
{
    return getNode()->hasOutputConnected();
}

EffectInstancePtr
EffectInstance::getInput(int n) const
{
    NodePtr inputNode = getNode()->getInput(n);

    if (inputNode) {
        return inputNode->getEffectInstance();
    }

    return EffectInstancePtr();
}

std::string
EffectInstance::getInputLabel(int inputNb) const
{
    std::string out;

    out.append( 1, (char)(inputNb + 65) );

    return out;
}

std::string
EffectInstance::getInputHint(int /*inputNb*/) const
{
    return std::string();
}

bool
EffectInstance::retrieveGetImageDataUponFailure(const double time,
                                                const ViewIdx view,
                                                const RenderScale & scale,
                                                const RectD* optionalBoundsParam,
                                                U64* nodeHash_p,
                                                bool* isIdentity_p,
                                                EffectInstancePtr* identityInput_p,
                                                bool* duringPaintStroke_p,
                                                RectD* rod_p,
                                                RoIMap* inputRois_p, //!< output, only set if optionalBoundsParam != NULL
                                                RectD* optionalBounds_p) //!< output, only set if optionalBoundsParam != NULL
{
    /////Update 09/02/14
    /// We now AUTHORIZE GetRegionOfDefinition and isIdentity and getRegionsOfInterest to be called recursively.
    /// It didn't make much sense to forbid them from being recursive.

//#ifdef DEBUG
//    if (QThread::currentThread() != qApp->thread()) {
//        ///This is a bad plug-in
//        qDebug() << getNode()->getScriptName_mt_safe().c_str() << " is trying to call clipGetImage during an unauthorized time. "
//        "Developers of that plug-in should fix it. \n Reminder from the OpenFX spec: \n "
//        "Images may be fetched from an attached clip in the following situations... \n"
//        "- in the kOfxImageEffectActionRender action\n"
//        "- in the kOfxActionInstanceChanged and kOfxActionEndInstanceChanged actions with a kOfxPropChangeReason or kOfxChangeUserEdited";
//    }
//#endif

    ///Try to compensate for the mistake

    *nodeHash_p = getHash();
    *duringPaintStroke_p = getNode()->isDuringPaintStrokeCreation();
    const U64 & nodeHash = *nodeHash_p;

    {
        RECURSIVE_ACTION();
        StatusEnum stat = getRegionOfDefinition(nodeHash, time, scale, view, rod_p);
        if (stat == eStatusFailed) {
            return false;
        }
    }
    const RectD & rod = *rod_p;

    ///OptionalBoundsParam is the optional rectangle passed to getImage which may be NULL, in which case we use the RoD.
    if (!optionalBoundsParam) {
        ///// We cannot recover the RoI, we just assume the plug-in wants to render the full RoD.
        *optionalBounds_p = rod;
        ifInfiniteApplyHeuristic(nodeHash, time, scale, view, optionalBounds_p);
        const RectD & optionalBounds = *optionalBounds_p;

        /// If the region parameter is not set to NULL, then it will be clipped to the clip's
        /// Region of Definition for the given time. The returned image will be m at m least as big as this region.
        /// If the region parameter is not set, then the region fetched will be at least the Region of Interest
        /// the effect has previously specified, clipped the clip's Region of Definition.
        /// (renderRoI will do the clipping for us).


        ///// This code is wrong but executed ONLY IF THE PLUG-IN DOESN'T RESPECT THE SPECIFICATIONS. Recursive actions
        ///// should never happen.
        getRegionsOfInterest(time, scale, optionalBounds, optionalBounds, ViewIdx(0), inputRois_p);
    }

    assert(isSupportedRenderScale(supportsRenderScaleMaybe(), scale));
    const RectI pixelRod = rod.toPixelEnclosing(scale, getAspectRatio(-1));
    try {
        int identityInputNb;
        double identityTime;
        ViewIdx identityView;
        *isIdentity_p = isIdentity_public(true, nodeHash, time, scale, pixelRod, view, &identityTime, &identityView, &identityInputNb);
        if (*isIdentity_p) {
            if (identityInputNb >= 0) {
                *identityInput_p = getInput(identityInputNb);
            } else if (identityInputNb == -2) {
                *identityInput_p = shared_from_this();
            }
        }
    } catch (...) {
        return false;
    }

    return true;
} // EffectInstance::retrieveGetImageDataUponFailure

void
EffectInstance::getThreadLocalInputImages(InputImagesMap* images) const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return;
    }
    *images = tls->currentRenderArgs.inputImages;
}

bool
EffectInstance::getThreadLocalRegionsOfInterests(RoIMap & roiMap) const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return false;
    }
    roiMap = tls->currentRenderArgs.regionOfInterestResults;

    return true;
}

const OpenGLFrameLease*
EffectInstance::getThreadLocalOpenGLFrameLease() const
{
    // the OpenGL context of the frame is taken with the render args of the tree, also when this is the root
    ParallelRenderArgsSetter::setUpPendingTree();

    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( !tls || tls->frameArgs.empty() ) {
        return nullptr;
    }

    return tls->frameArgs.back()->openGLLease;
}

void
EffectInstance::setThreadLocalGPUInputFailed()
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( tls && tls->currentRenderArgs.validArgs && tls->currentRenderArgs.isDoingGPURender ) {
        tls->currentRenderArgs.gpuInputFailed = true;
    }
}

ImagePtr
EffectInstance::getImage(int inputNb,
                         const double time,
                         const RenderScale & scale,
                         const ViewIdx view,
                         const RectD *optionalBoundsParam, //!< optional region in canonical coordinates
                         const ImagePlaneDesc* layer,
                         const bool mapToClipPrefs,
                         const bool dontUpscale,
                         const ImageBitDepthEnum* /*textureDepth*/, // < ignore requested texture depth because internally we use 32bit fp textures, so we offer the highest possible quality anyway.
                         RectI* roiPixel,
                         Transform::Matrix3x3Ptr* transform,
                         int* transformEdges)
{
    if (transformEdges) {
        *transformEdges = 0;
    }
    if (time != time) {
        // time is NaN
        return ImagePtr();
    }

    ///The input we want the image from
    EffectInstancePtr inputEffect;

    //Check for transform redirections
    InputMatrixMapPtr transformRedirections;
    EffectTLSDataPtr tls = _imp->getTLSData();
    if (tls && tls->currentRenderArgs.validArgs) {
        transformRedirections = tls->currentRenderArgs.transformRedirections;
        if (transformRedirections) {
            InputMatrixMap::const_iterator foundRedirection = transformRedirections->find(inputNb);
            if ( ( foundRedirection != transformRedirections->end() ) && foundRedirection->second.newInputEffect ) {
                inputEffect = foundRedirection->second.newInputEffect->getInput(foundRedirection->second.newInputNbToFetchFrom);
                if (transform) {
                    *transform = foundRedirection->second.cat;
                }
                if (transformEdges) {
                    *transformEdges = foundRedirection->second.transformEdges;
                }
            }
        }
    }

    NodePtr node = getNode();

    if (!inputEffect) {
        inputEffect = getInput(inputNb);
    }

    ///Is this input a mask or not
    bool isMask = isInputMask(inputNb);

    ///If the input is a mask, this is the channel index in the layer of the mask channel
    int channelForMask = -1;

    ///Is this node a roto node or not. If so, find out if this input is the roto-brush
    RotoContextPtr roto;
    RotoDrawableItemPtr attachedStroke = node->getAttachedRotoItem();

    if (attachedStroke) {
        roto = attachedStroke->getContext();
    }
    bool useRotoInput = false;
    bool inputIsRotoBrush = roto && isInputRotoBrush(inputNb);
    bool supportsOnlyAlpha = node->isInputOnlyAlpha(inputNb);
    if (roto) {
        useRotoInput = isMask || inputIsRotoBrush;
    }

    ///This is the actual layer that we are fetching in input
    ImagePlaneDesc maskComps;
    if ( !isMaskEnabled(inputNb) ) {
        return ImagePtr();
    }

    ///If this is a mask, fetch the image from the effect indicated by the mask channel
    if (isMask || supportsOnlyAlpha) {
        if (!useRotoInput) {
            std::list<ImagePlaneDesc> availableLayers;
            getAvailableLayers(time, view, inputNb, &availableLayers);

            channelForMask = getMaskChannel(inputNb, availableLayers, &maskComps);
        } else {
            channelForMask = 3; // default to alpha channel
            maskComps = ImagePlaneDesc::getAlphaComponents();
        }
    }

    //Invalid mask
    if ( isMask && ( (channelForMask == -1) || (maskComps.getNumComponents() == 0) ) ) {
        return ImagePtr();
    }


    if ( ( !roto || (roto && !useRotoInput) ) && !inputEffect ) {
        //Disconnected input
        return ImagePtr();
    }

    ///If optionalBounds have been set, use this for the RoI instead of the data int the TLS
    RectD optionalBounds;
    if (optionalBoundsParam) {
        optionalBounds = *optionalBoundsParam;
    }

    /*
     * These are the data fields stored in the TLS from the on-going render action or instance changed action
     */
    unsigned int mipmapLevel = scale.toMipmapLevel();
    RoIMap inputsRoI;
    bool isIdentity = false;
    EffectInstancePtr identityInput;
    U64 nodeHash;
    bool duringPaintStroke;
    /// Never by-pass the cache here because we already computed the image in renderRoI and by-passing the cache again can lead to
    /// re-computing of the same image many many times
    bool byPassCache = false;

    ///The caller thread MUST be a thread owned by Natron. It cannot be a thread from the multi-thread suite.
    ///A call to getImage is forbidden outside an action running in a thread launched by Natron.

    /// From http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ImageEffectsImagesAndClipsUsingClips
    //    Images may be fetched from an attached clip in the following situations...
    //    in the kOfxImageEffectActionRender action
    //    in the kOfxActionInstanceChanged and kOfxActionEndInstanceChanged actions with a kOfxPropChangeReason of kOfxChangeUserEdited
    RectD roi;
    bool roiWasInRequestPass = false;
    bool isAnalysisPass = false;
    RectD thisRod;
    RectD thisRenderWindow; // the render window of the render action, in canonical coordinates, if there is one
    double thisEffectRenderTime = time;

    ///Try to find in the input images thread-local storage if we already pre-computed the image
    EffectInstance::InputImagesMap inputImagesThreadLocal;
    if ( !tls || ( !tls->currentRenderArgs.validArgs && tls->frameArgs.empty() ) ) {
        /*
           This is either a huge bug or an unknown thread that called clipGetImage from the OpenFX plug-in.
           Make-up some reasonable arguments
         */
        if ( !retrieveGetImageDataUponFailure(time, view, scale, optionalBoundsParam, &nodeHash, &isIdentity, &identityInput, &duringPaintStroke, &thisRod, &inputsRoI, &optionalBounds) ) {
            return ImagePtr();
        }
    } else {
        assert( tls->currentRenderArgs.validArgs || !tls->frameArgs.empty() );

        if (inputEffect) {
            //When analysing we do not compute a request pass so we do not enter this condition
            ParallelRenderArgsPtr inputFrameArgs = inputEffect->getParallelRenderArgsTLS();
            const FrameViewRequest* request = 0;
            if (inputFrameArgs && inputFrameArgs->request) {
                request = inputFrameArgs->request->getFrameViewRequest(time, view);
            }
            if (request) {
                roiWasInRequestPass = true;
                roi = request->finalData.finalRoi;
            }
        }

        if ( !tls->frameArgs.empty() ) {
            const ParallelRenderArgsPtr& frameRenderArgs = tls->frameArgs.back();
            nodeHash = frameRenderArgs->nodeHash;
            duringPaintStroke = frameRenderArgs->isDuringPaintStrokeCreation;
            isAnalysisPass = frameRenderArgs->isAnalysis;
        } else {
            //This is a bug, when entering here, frameArgs TLS should always have been set, except for unknown threads.
            nodeHash = getHash();
            duringPaintStroke = false;
        }
        if (tls->currentRenderArgs.validArgs) {
            //This will only be valid for render pass, not analysis
            const RenderArgs& renderArgs = tls->currentRenderArgs;
            if (!roiWasInRequestPass) {
                inputsRoI = renderArgs.regionOfInterestResults;
            }
            thisEffectRenderTime = renderArgs.time;
            isIdentity = renderArgs.isIdentity;
            identityInput = renderArgs.identityInput;
            inputImagesThreadLocal = renderArgs.inputImages;
            thisRod = renderArgs.rod;
            thisRenderWindow = renderArgs.renderWindowPixel.toCanonical_noClipping( mipmapLevel, getAspectRatio(-1) );
        }
    }



    RectD inputRoD;
    bool inputRoDSet = false;
    if (optionalBoundsParam) {
        //Set the RoI from the parameters given to clipGetImage
        roi = optionalBounds;
    } else if (!roiWasInRequestPass) {
        //We did not have a request pass, use if possible the result of getRegionsOfInterest found in the TLS
        //If not, fallback on input RoD
        EffectInstancePtr inputToFind;
        if (useRotoInput) {
            if ( node->getRotoContext() ) {
                inputToFind = shared_from_this();
            } else {
                assert(attachedStroke);
                inputToFind = attachedStroke->getContext()->getNode()->getEffectInstance();
            }
        } else {
            inputToFind = inputEffect;
        }
        RoIMap::iterator found = inputsRoI.find(inputToFind);
        if ( found != inputsRoI.end() ) {
            ///RoI is in canonical coordinates since the results of getRegionsOfInterest is in canonical coords.
            roi = found->second;
        } else {
            // No RoI for this input: use its RoD. This is expected, not a bug (#2570): outside the render action
            // (instanceChanged, an analysis, a thread of the plug-in) there is no RoI, and in the render action a
            // plug-in may fetch an input at a frame or a region that it did not ask for (getFramesNeeded,
            // getRegionsOfInterest: an empty region removes the input from the map).

            //We are either in analysis or in an unknown thread
            //do not set identity flags, request for RoI the full RoD of the input
            if (useRotoInput) {
                assert( !thisRod.isNull() );
                // the render window (the default region of interest of an input), not the whole RoD: the RoD of a
                // shape may be huge (a perspective transform sends it near the line at infinity) or infinite (an
                // inverted shape), and the mask would be allocated over it (#1942)
                roi = thisRenderWindow.isNull() ? thisRod : thisRenderWindow.intersect(thisRod);
            } else {
                if (inputEffect) {
                    StatusEnum stat = inputEffect->getRegionOfDefinition_public(inputEffect->getRenderHash(), time, scale, view, &inputRoD, 0);
                    if (stat != eStatusFailed) {
                        inputRoDSet = true;
                    }
                }

                roi = inputRoD;
            }
        }
    }

    if ( roi.isNull() ) {
        return ImagePtr();
    }


    if (isIdentity) {
        assert(identityInput.get() != this);
        ///If the effect is an identity but it didn't ask for the effect's image of which it is identity
        ///return a null image (only when non analysis)
        if ( (identityInput != inputEffect) && !isAnalysisPass ) {
            return ImagePtr();
        }
    }


    ///Does this node supports images at a scale different than 1
    ///(an OpenGL render is always at the scale asked, see renderRoI(): its inputs too)
    const bool isDoingOpenGLRender = tls && tls->currentRenderArgs.validArgs && tls->currentRenderArgs.isDoingOpenGLRender;
    bool renderFullScaleThenDownscale = (!supportsRenderScale() && mipmapLevel != 0 && !isDoingOpenGLRender);

    ///Do we want to render the graph upstream at scale 1 or at the requested render scale ? (user setting)
    bool renderScaleOneUpstreamIfRenderScaleSupportDisabled = false;
    unsigned int renderMappedMipmapLevel = mipmapLevel;
    if (renderFullScaleThenDownscale) {
        renderScaleOneUpstreamIfRenderScaleSupportDisabled = node->useScaleOneImagesWhenRenderScaleSupportIsDisabled();
        if (renderScaleOneUpstreamIfRenderScaleSupportDisabled) {
            renderMappedMipmapLevel = 0;
        }
    }

    ///Both the result of getRegionsOfInterest and optionalBounds are in canonical coordinates, we have to convert in both cases
    ///Convert to pixel coordinates
    const double par = getAspectRatio(inputNb);
    ImageBitDepthEnum depth = getBitDepth(inputNb);
    ImagePlaneDesc components;
    ImagePlaneDesc clipPrefComps, clipPrefMappedComps;
    getMetadataComponents(inputNb, &clipPrefComps, &clipPrefMappedComps);

    if (layer) {
        components = *layer;
    } else {
        components = clipPrefComps;
    }


    RectI pixelRoI = roi.toPixelEnclosing(renderScaleOneUpstreamIfRenderScaleSupportDisabled ? 0 : mipmapLevel, par);

    ImagePtr inputImg;

    ///For the roto brush, we do things separately and render the mask with the RotoContext.
    if (useRotoInput) {
        ///Usage of roto outside of the rotopaint node is no longer handled
        assert(attachedStroke);
        if (attachedStroke) {
            if (duringPaintStroke) {
                inputImg = node->getOrRenderLastStrokeImage(mipmapLevel, par, components, depth);
            } else {
                // The neat render that follows a paint stroke (RotoContext::evaluateNeatStrokeRender()) renders the
                // whole stroke being painted: its image is the one that the next strokes are painted onto. The other
                // items, and that stroke in the other renders, need the mask over the RoI only: their box may be
                // huge or infinite (#1942). The mask is read by pixel index over pixelRoI (with this input's pixel
                // aspect ratio), and rendered with a pixel aspect ratio of 1: it is asked for those pixels. An
                // inverted shape covers the format of the node (renderMaskFromStroke()).
                NodePtr paintNode;
                RotoStrokeItemPtr paintedStroke;
                bool isPainting = false;
                getApp()->getActiveRotoDrawingStroke(&paintNode, &paintedStroke, &isPainting);
                const bool neatRenderOfThisStroke = roto->isDoingNeatRender() && paintedStroke && (paintedStroke == attachedStroke);
                const RectD maskRoI = roi.toPixelEnclosing(mipmapLevel, par).toCanonical_noClipping(mipmapLevel, 1.);
                inputImg = attachedStroke->renderMaskFromStroke(components,
                                                                time, view, depth, mipmapLevel,
                                                                neatRenderOfThisStroke ? NULL : &maskRoI);

                if (neatRenderOfThisStroke) {
                    getApp()->updateStrokeImage(inputImg, 0, false);
                }
            }
        }
        if (roiPixel) {
            *roiPixel = pixelRoI;
        }

        if ( inputImg && !pixelRoI.intersects( inputImg->getBounds() ) ) {
            //The RoI requested does not intersect with the bounds of the input image, return a NULL image.
#ifdef DEBUG
            RectI inputBounds = inputImg->getBounds();
            qDebug() << node->getScriptName_mt_safe().c_str() << ": The RoI requested to the roto mask does not intersect with the bounds of the input image: Pixel RoI x1=" << pixelRoI.x1 << "y1=" << pixelRoI.y1 << "x2=" << pixelRoI.x2 << "y2=" << pixelRoI.y2 <<
                "Bounds x1=" << inputBounds.x1 << "y1=" << inputBounds.y1 << "x2=" << inputBounds.x2 << "y2=" << inputBounds.y2;
#endif

            return ImagePtr();
        }

        // no thread-local storage on a thread that Natron doesn't know (see below, #2520)
        if ( tls && inputImg && inputImagesThreadLocal.empty() ) {
            ///If the effect is analysis (e.g: Tracker) there's no input images in the thread-local storage, hence add it
            tls->currentRenderArgs.inputImages[inputNb].push_back(inputImg);
        }

        if (mapToClipPrefs) {
            inputImg = convertPlanesFormatsIfNeeded(getApp(), inputImg, pixelRoI, clipPrefComps, depth, node->usesAlpha0ToConvertFromRGBToRGBA(), getAlphaToColorOfRender(), eImagePremultiplicationPremultiplied, channelForMask);
        }

        return inputImg;
    }


    /// The node is connected.
    assert(inputEffect);

    std::list<ImagePlaneDesc> requestedComps;
    requestedComps.push_back(isMask ? maskComps : components);
    std::map<ImagePlaneDesc, ImagePtr> inputImages;
    RenderRoIRetCode retCode = inputEffect->renderRoI(RenderRoIArgs(time,
                                                                    scale,
                                                                    renderMappedMipmapLevel,
                                                                    view,
                                                                    byPassCache,
                                                                    pixelRoI,
                                                                    RectD(),
                                                                    requestedComps,
                                                                    depth,
                                                                    true,
                                                                    this,
                                                                    thisEffectRenderTime,
                                                                    inputImagesThreadLocal), &inputImages);

    if ( inputImages.empty() || (retCode != eRenderRoIRetCodeOk) ) {
        return ImagePtr();
    }
    assert(inputImages.size() == 1);

    inputImg = inputImages.begin()->second;

    if ( !pixelRoI.intersects( inputImg->getBounds() ) ) {
        //The RoI requested does not intersect with the bounds of the input image, return a NULL image.
#ifdef DEBUG
        qDebug() << node->getScriptName_mt_safe().c_str() << ": The RoI requested to" << inputEffect->getScriptName_mt_safe().c_str() << "does not intersect with the bounds of the input image";
#endif

        return ImagePtr();
    }

    /*
     * From now on this is the generic part. We first call renderRoI and then convert to the appropriate scale/components if needed.
     * Note that since the image has been pre-rendered before by the recursive nature of the algorithm, the call to renderRoI will be
     * instantaneous thanks to the image cache.
     */


    if (roiPixel) {
        *roiPixel = pixelRoI;
    }
    unsigned int inputImgMipmapLevel = inputImg->getMipmapLevel();

    ///If the plug-in doesn't support the render scale, but the image is downscaled, up-scale it.
    ///Note that we do NOT cache it because it is really low def!
    ///(Not for an OpenGL render, for which renderFullScaleThenDownscale is false: GL_TEXTURE_2D uses normalized texture
    ///coordinates anyway, so any OpenGL plug-in should support render scale.)
    if (!dontUpscale  && renderFullScaleThenDownscale && (inputImgMipmapLevel != 0)) {
        assert(inputImgMipmapLevel != 0);
        ///Resize the image according to the requested scale
        ImageBitDepthEnum bitdepth = inputImg->getBitDepth();
        const RectI bounds = inputImg->getRoD().toPixelEnclosing(0, par);
        ImagePtr rescaledImg = std::make_shared<Image>( inputImg->getComponents(), inputImg->getRoD(),
                                                         bounds, 0, par, bitdepth, inputImg->getPremultiplication(), inputImg->getFieldingOrder() );
        inputImg->upscaleMipmap( inputImg->getBounds(), inputImgMipmapLevel, 0, rescaledImg.get() );
        if (roiPixel) {
            if (!inputRoDSet) {
                bool isProjectFormat;
                StatusEnum st = inputEffect->getRegionOfDefinition_public(inputEffect->getRenderHash(), time, scale, view, &inputRoD, &isProjectFormat);
                Q_UNUSED(st);
            }

            pixelRoI = pixelRoI.toNewMipmapLevel(inputImgMipmapLevel, 0, par, inputRoD);
            *roiPixel = pixelRoI;
        }

        inputImg = rescaledImg;
    }


    //Remap if needed
    ImagePremultiplicationEnum outputPremult;
    if ( components.isColorPlane() ) {
        outputPremult = inputEffect->getPremult();
    } else {
        outputPremult = eImagePremultiplicationOpaque;
    }


    if (mapToClipPrefs) {
        inputImg = convertPlanesFormatsIfNeeded(getApp(), inputImg, pixelRoI, clipPrefComps, depth, node->usesAlpha0ToConvertFromRGBToRGBA(), getAlphaToColorOfRender(), outputPremult, channelForMask);
    }

#ifdef DEBUG
    ///Check that the rendered image contains what we requested.
    if ( !mapToClipPrefs && ( ( !isMask && (inputImg->getComponents() != components) ) || ( isMask && (inputImg->getComponents() != maskComps) ) ) ) {
        ImagePlaneDesc cc;
        if (isMask) {
            cc = maskComps;
        } else {
            cc = components;
        }
        qDebug() << "WARNING:" << node->getScriptName_mt_safe().c_str() << "requested" << cc.getChannelsLabel().c_str() << "but" << inputEffect->getScriptName_mt_safe().c_str() << "returned an image with"
                 << inputImg->getComponents().getChannelsLabel().c_str();
    }

#endif

    // no thread-local storage on a thread that Natron doesn't know (one of the plug-in's own), which got made-up
    // arguments above: dereferencing it crashed (#2520)
    if ( tls && inputImagesThreadLocal.empty() ) {
        ///If the effect is analysis (e.g: Tracker) there's no input images in the thread-local storage, hence add it
        tls->currentRenderArgs.inputImages[inputNb].push_back(inputImg);
    }

    return inputImg;
} // getImage

void
EffectInstance::calcDefaultRegionOfDefinition(U64 /*hash*/,
                                              double /*time*/,
                                              const RenderScale & scale,
                                              ViewIdx /*view*/,
                                              RectD *rod)
{

    unsigned int mipmapLevel = scale.toMipmapLevel();
    RectI format = getOutputFormat();
    double par = getAspectRatio(-1);
    *rod = format.toCanonical_noClipping(mipmapLevel, par);
}

StatusEnum
EffectInstance::getRegionOfDefinition(U64 /*hash*/,
                                      double time,
                                      const RenderScale & scale,
                                      ViewIdx view,
                                      RectD* rod) //!< rod is in canonical coordinates
{
    bool firstInput = true;
    RenderScale renderMappedScale = scale;

    assert(isSupportedRenderScale(supportsRenderScaleMaybe(), scale));

    for (int i = 0; i < getNInputs(); ++i) {
        if ( isInputMask(i) ) {
            continue;
        }
        EffectInstancePtr input = getInput(i);
        if (input) {
            RectD inputRod;
            bool isProjectFormat;
            // the hash of the input, as for OFX plug-ins (OfxClipInstance::getRegionOfDefinitionInternal()):
            // with the hash of this effect, the RoD of the input was cached under a key that its own
            // lookups never find, so that the RoD of a chain of such effects (e.g. Dots) was computed
            // again for every node of the chain, quadratic in its length
            StatusEnum st = input->getRegionOfDefinition_public(input->getRenderHash(), time, renderMappedScale, view, &inputRod, &isProjectFormat);
            assert(inputRod.x2 >= inputRod.x1 && inputRod.y2 >= inputRod.y1);
            if (st == eStatusFailed) {
                return st;
            }

            if (firstInput) {
                *rod = inputRod;
                firstInput = false;
            } else {
                rod->merge(inputRod);
            }
            assert(rod->x1 <= rod->x2 && rod->y1 <= rod->y2);
        }
    }

    // if rod was not set, return default, else return OK
    return firstInput ? eStatusReplyDefault : eStatusOK;
}

bool
EffectInstance::ifInfiniteApplyHeuristic(U64 hash,
                                         double time,
                                         const RenderScale & scale,
                                         ViewIdx view,
                                         RectD* rod) //!< input/output
{
    /*If the rod is infinite clip it to the format*/


    assert(rod);
    if ( rod->isNull() ) {
        // if the RoD is empty, set it to a "standard" empty RoD (0,0,0,0)
        rod->clear();
    }
    assert(rod->x1 <= rod->x2 && rod->y1 <= rod->y2);
    bool x1Infinite = rod->x1 <= kOfxFlagInfiniteMin;
    bool y1Infinite = rod->y1 <= kOfxFlagInfiniteMin;
    bool x2Infinite = rod->x2 >= kOfxFlagInfiniteMax;
    bool y2Infinite = rod->y2 >= kOfxFlagInfiniteMax;

    ///Get the union of the inputs.
    RectD inputsUnion;

    ///Do the following only if one coordinate is infinite otherwise we wont need the RoD of the input
    if (x1Infinite || y1Infinite || x2Infinite || y2Infinite) {
        // initialize with the effect's default RoD, because inputs may not be connected to other effects (e.g. Roto)
        calcDefaultRegionOfDefinition(hash, time, scale, view, &inputsUnion);
        bool firstInput = true;
        for (int i = 0; i < getNInputs(); ++i) {
            EffectInstancePtr input = getInput(i);
            if (input) {
                RectD inputRod;
                bool isProjectFormat;
                RenderScale inputScale = scale;
                if (input->supportsRenderScaleMaybe() == eSupportsNo) {
                    inputScale = RenderScale::identity;
                }
                // the hash of the input, not of this effect (see getRegionOfDefinition())
                StatusEnum st = input->getRegionOfDefinition_public(input->getRenderHash(), time, inputScale, view, &inputRod, &isProjectFormat);
                if (st != eStatusFailed) {
                    if (firstInput) {
                        inputsUnion = inputRod;
                        firstInput = false;
                    } else {
                        inputsUnion.merge(inputRod);
                    }
                }
            }
        }
    }
    ///If infinite : clip to inputsUnion if not null, otherwise to project default


    RectD canonicalFormat;

    if (x1Infinite || y1Infinite || x2Infinite || y2Infinite) {
        RectI format = getOutputFormat();
        assert(!format.isNull());
        double par = getAspectRatio(-1);
        unsigned int mipmapLevel = scale.toMipmapLevel();
        canonicalFormat = format.toCanonical_noClipping(mipmapLevel, par);
    }

    // BE CAREFUL:
    // std::numeric_limits<int>::infinity() does not exist (check std::numeric_limits<int>::has_infinity)
    bool isProjectFormat = false;
    if (x1Infinite) {
        if ( !inputsUnion.isNull() ) {
            rod->x1 = std::min(inputsUnion.x1, canonicalFormat.x1);
        } else {
            rod->x1 = canonicalFormat.x1;
            isProjectFormat = true;
        }
        rod->x2 = std::max(rod->x1, rod->x2);
    }
    if (y1Infinite) {
        if ( !inputsUnion.isNull() ) {
            rod->y1 = std::min(inputsUnion.y1, canonicalFormat.y1);
        } else {
            rod->y1 = canonicalFormat.y1;
            isProjectFormat = true;
        }
        rod->y2 = std::max(rod->y1, rod->y2);
    }
    if (x2Infinite) {
        if ( !inputsUnion.isNull() ) {
            rod->x2 = std::max(inputsUnion.x2, canonicalFormat.x2);
        } else {
            rod->x2 = canonicalFormat.x2;
            isProjectFormat = true;
        }
        rod->x1 = std::min(rod->x1, rod->x2);
    }
    if (y2Infinite) {
        if ( !inputsUnion.isNull() ) {
            rod->y2 = std::max(inputsUnion.y2, canonicalFormat.y2);
        } else {
            rod->y2 = canonicalFormat.y2;
            isProjectFormat = true;
        }
        rod->y1 = std::min(rod->y1, rod->y2);
    }
    if ( isProjectFormat && !isGenerator() ) {
        isProjectFormat = false;
    }
    assert(rod->x1 <= rod->x2 && rod->y1 <= rod->y2);

    return isProjectFormat;
} // ifInfiniteApplyHeuristic

void
EffectInstance::getRegionsOfInterest(double time,
                                     const RenderScale & scale,
                                     const RectD & /*outputRoD*/, //!< the RoD of the effect, in canonical coordinates
                                     const RectD & renderWindow, //!< the region to be rendered in the output image, in Canonical Coordinates
                                     ViewIdx view,
                                     RoIMap* ret)
{
    bool tilesSupported = supportsTiles();

    for (int i = 0; i < getNInputs(); ++i) {
        EffectInstancePtr input = getInput(i);
        if (input) {
            if (tilesSupported) {
                ret->insert( std::make_pair(input, renderWindow) );
            } else {
                //Tiles not supported: get the RoD as RoI
                RectD rod;
                bool isPF;
                RenderScale inpScale = (input->supportsRenderScale() ? scale : RenderScale::identity);
                StatusEnum stat = input->getRegionOfDefinition_public(input->getRenderHash(), time, inpScale, view, &rod, &isPF);
                if (stat == eStatusFailed) {
                    return;
                }
                ret->insert( std::make_pair(input, rod) );
            }
        }
    }
}

FramesNeededMap
EffectInstance::getFramesNeeded(double time,
                                ViewIdx view)
{
    FramesNeededMap ret;
    RangeD defaultRange;

    defaultRange.min = defaultRange.max = time;
    FrameRangesMap defViewRange;
    // moved from a temporary, not copied from a local vector through std::make_pair(): gcc 13 with
    // ThreadSanitizer warned (-Warray-bounds) in that copy (#2771)
    defViewRange[view] = std::vector<RangeD>(1, defaultRange);
    for (int i = 0; i < getNInputs(); ++i) {
        if ( isInputRotoBrush(i) ) {
            ret.insert( std::make_pair(i, defViewRange) );
        } else {
            EffectInstancePtr input = getInput(i);
            if (input) {
                ret.insert( std::make_pair(i, defViewRange) );
            }
        }
    }

    return ret;
}

void
EffectInstance::getFrameRange(double *first,
                              double *last)
{
    // Natron's default for its built-in nodes; OFX effects follow the OpenFX default instead
    // (OfxEffectInstance::getFrameRange()). A mask doesn't bring its frames into the output.
    getUnionOfInputFrameRanges(eFrameRangeInputsNotMasks, first, last);
}

void
EffectInstance::getUnionOfInputFrameRanges(FrameRangeInputsEnum counted,
                                           double *first,
                                           double *last)
{
    bool connected = false;
    for (int i = 0; i < getNInputs(); ++i) {
        if ( ( (counted == eFrameRangeInputsNotMasks) && isInputMask(i) ) ||
             ( (counted == eFrameRangeInputsNotOptional) && isInputOptional(i) ) ) {
            continue;
        }
        const EffectInstancePtr input = getInput(i);
        if (!input) {
            continue;
        }
        double inpFirst = 0.;
        double inpLast = 0.;
        // cached: the uncached getFrameRange() of the input recursed over the whole graph upstream, for every node
        // of a chain of such effects (e.g. Dots)
        input->getFrameRange_public(input->getRenderHash(), &inpFirst, &inpLast);
        *first = connected ? std::min(*first, inpFirst) : inpFirst;
        *last = connected ? std::max(*last, inpLast) : inpLast;
        connected = true;
    }
    if (!connected) {
        *first = std::numeric_limits<int>::min();
        *last = std::numeric_limits<int>::max();
    }
}

EffectInstance::NotifyRenderingStarted_RAII::NotifyRenderingStarted_RAII(Node* node)
    : _node(node)
    , _didGroupEmit(false)
{
    _didEmit = node->notifyRenderingStarted();

    // If the node is in a group, notify also the group
    NodeCollectionPtr group = node->getGroup();
    if (group) {
        NodeGroup* isGroupNode = dynamic_cast<NodeGroup*>(group.get());
        if (isGroupNode) {
            _didGroupEmit = isGroupNode->getNode()->notifyRenderingStarted();
        }
    }
}

EffectInstance::NotifyRenderingStarted_RAII::~NotifyRenderingStarted_RAII()
{
    if (_didEmit) {
        _node->notifyRenderingEnded();
    }
    if (_didGroupEmit) {
        NodeCollectionPtr group = _node->getGroup();
        if (group) {
            NodeGroup* isGroupNode = dynamic_cast<NodeGroup*>(group.get());
            if (isGroupNode) {
                isGroupNode->getNode()->notifyRenderingEnded();
            }
        }
    }
}

EffectInstance::NotifyInputNRenderingStarted_RAII::NotifyInputNRenderingStarted_RAII(Node* node,
                                                                                     int inputNumber)
    : _node(node)
    , _inputNumber(inputNumber)
{
    _didEmit = node->notifyInputNIsRendering(inputNumber);
}

EffectInstance::NotifyInputNRenderingStarted_RAII::~NotifyInputNRenderingStarted_RAII()
{
    if (_didEmit) {
        _node->notifyInputNIsFinishedRendering(_inputNumber);
    }
}

static void
getOrCreateFromCacheInternal(const ImageKey & key,
                             const ImageParamsPtr & params,
                             bool useCache,
                             ImagePtr* image)
{
    if (!useCache) {
        *image = std::make_shared<Image>(key, params);
    } else {

        if (params->getStorageInfo().mode == eStorageModeRAM) {
            appPTR->getImageOrCreate(key, params, image);
        } else if (params->getStorageInfo().mode == eStorageModeDisk) {
            appPTR->getImageOrCreate_diskCache(key, params, image);
        }

        if (!*image) {
            std::stringstream ss;
            ss << "Failed to allocate an image of ";
            const CacheEntryStorageInfo& info = params->getStorageInfo();
            std::size_t size = info.dataTypeSize * info.numComponents * info.bounds.area();
            ss << printAsRAM(size).toStdString();
            Dialogs::errorDialog( QCoreApplication::translate("EffectInstance", "Out of memory").toStdString(), ss.str() );

            return;
        }

        /*
         * Note that at this point the image is already exposed to other threads and another one might already have allocated it.
         * This function does nothing if it has been reallocated already.
         */
        (*image)->allocateMemory();


        /*
         * Another thread might have allocated the same image in the cache but with another RoI, make sure
         * it is big enough for us, or resize it to our needs.
         */


        bool pinned = false;
        (*image)->ensureBounds( params->getBounds(), false, false, &pinned );
        if (pinned) {
            // An OfxImage holds the image (Image::BufferPin), whose buffer must not change, and the render that holds
            // it may wait for this thread (#2556): a resized copy replaces it in the cache, as in renderRoI()
            *image = growPinnedImage( *image, params->getBounds(), false, false );
        }
    }
}

ImagePtr
replaceCachedImage(const ImagePtr& image,
                   const ImagePtr& replacement)
{
    // the cache that holds an image changes when the image is replaced: getCacheAPI() is const only for the image
    Cache<Image>* cache = const_cast<Cache<Image>*>( dynamic_cast<const Cache<Image>*>( image->getCacheAPI() ) );

    return cache ? cache->swapOrInsert(image, replacement) : replacement;
}

ImagePtr
growPinnedImage(const ImagePtr& image,
                const RectI& bounds,
                bool fillWithBlackAndTransparent,
                bool setBitmapTo1)
{
    ImagePtr current = image;
    for (;;) {
        ImagePtr resized;
#if NATRON_ENABLE_TRIMAP
        // the pixels that renders of current are rendering stay so in the copy, which gets them when those renders end
        if ( !current->copyAndResizeForReplacementIfNeeded(bounds, fillWithBlackAndTransparent, setBitmapTo1, &resized) ) {
            return current;
        }
        Image::setReplacedImage(resized, current);
#else
        if ( !current->copyAndResizeIfNeeded(bounds, fillWithBlackAndTransparent, setBitmapTo1, &resized) ) {
            return current;
        }
#endif
        ImagePtr cached = replaceCachedImage(current, resized);
        if (cached == resized) {
            return resized;
        }
        // another thread replaced it first: grow its image, in place unless an OfxImage holds it too
        bool pinned = false;
        cached->ensureBounds(bounds, fillWithBlackAndTransparent, setBitmapTo1, &pinned);
        if (!pinned) {
            return cached;
        }
        current = cached;
    }
}

void
EffectInstance::getImageFromCacheAndConvertIfNeeded(bool /*useCache*/,
                                                    StorageModeEnum storage,
                                                    const ImageKey & key,
                                                    unsigned int mipmapLevel,
                                                    const RectI* boundsParam,
                                                    const RectD* rodParam,
                                                    ImageBitDepthEnum bitdepth,
                                                    const ImagePlaneDesc & components,
                                                    const EffectInstance::InputImagesMap & inputImages,
                                                    const RenderStatsPtr & stats,
                                                    ImagePtr* image,
                                                    bool lookupPersistentCache)
{
    ImageList cachedImages;
    bool isCached = false;

    ///Find first something in the input images list
    for (InputImagesMap::const_iterator it = inputImages.begin(); it != inputImages.end(); ++it) {
        for (ImageList::const_iterator it2 = it->second.begin(); it2 != it->second.end(); ++it2) {
            if ( !it2->get() || !(*it2)->hasPixels() ) {
                // (an OpenGL render took the texture of an image that was only there: it is rendered again)
                continue;
            }
            const ImageKey & imgKey = (*it2)->getKey();
            if (imgKey == key) {
                cachedImages.push_back(*it2);
                isCached = true;
            }
        }
    }
    const bool foundInInputImages = isCached;

    if (!isCached && lookupPersistentCache) {
        // For textures, we lookup for a RAM image, if found we convert it to a texture
        if (storage == eStorageModeRAM) {
            isCached = appPTR->getImage(key, &cachedImages);
        } else if (storage == eStorageModeDisk) {
            isCached = appPTR->getImage_diskCache(key, &cachedImages);
        }
    }

    ///A ptr to a higher resolution of the image or an image with different comps/bitdepth
    ImagePtr imageToConvert;
    // picks in images the image at mipmapLevel (*image) and the finer image (imageToConvert)
    auto selectImages = [&](ImageList & images) {
        for (ImageList::iterator it = images.begin(); it != images.end(); ++it) {
            unsigned int imgMMlevel = (*it)->getMipmapLevel();
            const ImagePlaneDesc & imgComps = (*it)->getComponents();
            ImageBitDepthEnum imgDepth = (*it)->getBitDepth();

            if ( (*it)->getParams()->isRodProjectFormat() ) {
                ////If the image was cached with a RoD dependent on the project format, but the project format changed,
                ////just discard this entry
                Format projectFormat;
                getApp()->getProject()->getProjectDefaultFormat(&projectFormat);
                const RectD canonicalProject = projectFormat.toCanonicalFormat();
                if ( canonicalProject != (*it)->getRoD() ) {
                    appPTR->removeFromNodeCache(*it);
                    continue;
                }
            }

            if ((*it)->getBounds().isNull()) {
                continue;
            }

            ///Throw away images that are not even what the node want to render
            /*if ( ( imgComps.isColorPlane() && nodePrefComps.isColorPlane() && (imgComps != nodePrefComps) ) || (imgDepth != nodePrefDepth) ) {
                appPTR->removeFromNodeCache(*it);
                continue;
            }*/

            bool convertible = (imgComps.isColorPlane() && components.isColorPlane()) || (imgComps == components);
            if ( (imgMMlevel == mipmapLevel) && convertible &&
                 ( getSizeOfForBitDepth(imgDepth) >= getSizeOfForBitDepth(bitdepth) ) /* && imgComps == components && imgDepth == bitdepth*/ ) {
                ///We found  a matching image (the first one): the finer images are still looked at, for the pixels
                ///that it lacks. An image of the plane asked is preferred to another color plane: the input images of a
                ///render may hold the node's color plane converted for another input (e.g. RGBA to Alpha for a mask),
                ///before the plane asked (#2609).
                if ( !*image || ( ( (*image)->getComponents() != components ) && (imgComps == components) ) ) {
                    *image = *it;
                }
            } else {
                // A finer image in RAM (the node cache) or on disk (the cache of the DiskCache node) is downscaled.
                // (OpenGL renders are not cached: they are read back into RAM images that are not cached.)
                const StorageModeEnum imgStorage = (*it)->getStorageMode();
                if ( ( (imgStorage != eStorageModeRAM) && (imgStorage != eStorageModeDisk) ) || (imgMMlevel >= mipmapLevel) || !convertible ||
                     ( getSizeOfForBitDepth(imgDepth) < getSizeOfForBitDepth(bitdepth) ) ) {
                    ///Either smaller resolution or not enough components or bit-depth is not as deep, don't use the image
                    continue;
                }

                assert(imgMMlevel < mipmapLevel);

                if (!imageToConvert) {
                    imageToConvert = *it;
                } else {
                    ///We found an image which scale is closer to the requested mipmap level we want, use it instead
                    if ( imgMMlevel > imageToConvert->getMipmapLevel() ) {
                        imageToConvert = *it;
                    }
                }
            }
        } //end for
    };

    if (isCached) {
        selectImages(cachedImages);
        // the image found in the input images has fewer channels than the plane asked: another color plane of the node,
        // e.g. its Alpha converted for a mask input, when its RGBA is asked. Converting it up would make the color
        // channels up from the alpha, so the cache is looked up for an image with more channels (below).
        const bool lacksChannels = *image && ( static_cast<int>( (*image)->getComponentsCount() ) < components.getNumComponents() );
        if ( ( (!*image && !imageToConvert) || lacksChannels ) && foundInInputImages && lookupPersistentCache &&
             ( (storage == eStorageModeRAM) || (storage == eStorageModeDisk) ) ) {
            // The input images of the render hold images of this node, but none of the plane, level or depth asked
            // (e.g. another plane of a multi-plane node), or only one with fewer channels: the cache may have the plane
            // asked. Without this lookup, the node goes through renderRoI() again for that plane and renders it again
            // into the cache entry that it gets when it allocates it, while an earlier fetch of that entry may still
            // read its buffer (before an OfxImage pinned its image instead of locking it, #2556, that render could also
            // wait for ever on the entry's lock that this thread held, #2609).
            const ImagePtr fromInputImages = *image;
            const ImagePtr finerFromInputImages = imageToConvert;
            ImageList fromCache;
            bool foundInCache;
            if (storage == eStorageModeRAM) {
                foundInCache = appPTR->getImage(key, &fromCache);
            } else {
                foundInCache = appPTR->getImage_diskCache(key, &fromCache);
            }
            if (foundInCache) {
                image->reset();
                imageToConvert.reset();
                selectImages(fromCache);
            }
            if (lacksChannels) {
                // The cache's selection is kept when it has more channels than the image of the input images (at this
                // level, or finer). Otherwise, the image of the input images is kept if the node's own color plane has
                // no more channels (a node that makes only Alpha, or RGB, for RGBA): it is the node's output, and a
                // render would only render it again. If the node's color plane has more channels, that image is a
                // conversion down of the node's output (its Alpha, for a mask): nothing is found, and the node renders
                // the plane asked.
                const int inputImageChannels = static_cast<int>( fromInputImages->getComponentsCount() );
                const bool cacheHasMoreChannels =
                    *image ? ( static_cast<int>( (*image)->getComponentsCount() ) > inputImageChannels ) :
                    ( imageToConvert && ( static_cast<int>( imageToConvert->getComponentsCount() ) > inputImageChannels ) );
                if (!cacheHasMoreChannels) {
                    ImagePlaneDesc ownPlane, ownPairedPlane;
                    getMetadataComponents(-1, &ownPlane, &ownPairedPlane);
                    if ( inputImageChannels < ownPlane.getNumComponents() ) {
                        image->reset();
                        imageToConvert.reset();
                        isCached = false;
                    } else {
                        *image = fromInputImages;
                        imageToConvert = finerFromInputImages;
                    }
                }
            } else {
                isCached = foundInCache;
            }
        }
    }

    if (stats && stats->isInDepthProfilingEnabled() && !isCached) {
        stats->addCacheInfosForNode(getNode(), true, false);
    }

    if (isCached) {
        // Downscales into dst (at mipmapLevel) the part of the finer image src that covers dst
        auto downscaleFiner = [&](const ImagePtr & src, const ImagePtr & dst, const RectD & rod) {
            /*
               Since the RoDs of the 2 mipmaplevels are different, their bounds do not match exactly as po2
               To determine which portion we downscale, we downscale the initial image bounds to the mipmap level
               of the downscale image, clip it against the bounds of the downscale image, re-upscale it to the
               original mipmap level and ensure that it lies into the original image bounds
             */
            const RectI srcBounds = src->getBounds();
            const int downscaleLevels = dst->getMipmapLevel() - src->getMipmapLevel();
            RectI dstRoi = srcBounds.downscalePowerOfTwoSmallestEnclosing(downscaleLevels);
            dstRoi.clipIfOverlaps( dst->getBounds() );
            dstRoi = dstRoi.upscalePowerOfTwo(downscaleLevels);
            dstRoi.clipIfOverlaps(srcBounds);

            if (srcBounds.area() > 1) {
                src->downscaleMipmap( rod, dstRoi, src->getMipmapLevel(), dst->getMipmapLevel(), src->usesBitMap(), dst.get() );
            } else {
                dst->pasteFrom(*src, srcBounds);
            }
        };

        if ( *image && imageToConvert && ( imageToConvert->getComponents() == (*image)->getComponents() ) &&
             ( imageToConvert->getBitDepth() == (*image)->getBitDepth() ) && !(*image)->isComplete() ) {
            // The image at the requested level lacks pixels that a finer image may have: when another render of the
            // same frame is still downscaling it (e.g. after a zoom, the render of the zoom and a refresh), when its
            // render was aborted, or when it was rendered over another region. The part of the finer image above the
            // pixels it lacks is downscaled into a temporary image, and only the pixels that the temporary image has
            // and that this image lacks (neither rendered nor being rendered) are copied into it and marked rendered.
            std::list<RectI> rest;
            (*image)->getRestToRender( (*image)->getBounds(), rest );
            RectI missing;
            for (std::list<RectI>::const_iterator r = rest.begin(); r != rest.end(); ++r) {
                missing.merge(*r);
            }
            // only the part that the finer image covers (none: the node renders the missing pixels)
            missing = missing.intersect( imageToConvert->getBounds().downscalePowerOfTwoSmallestEnclosing(
                                             mipmapLevel - imageToConvert->getMipmapLevel() ) );
            if ( !missing.isNull() ) {
                OpenGLFrameLease::ensureRAM(imageToConvert);
                imageToConvert->allocateMemory();
                (*image)->allocateMemory();
                const RectD rod = rodParam ? *rodParam : imageToConvert->getRoD();
                ImagePtr tmp = std::make_shared<Image>( (*image)->getComponents(), rod, missing, mipmapLevel,
                                                        (*image)->getPixelAspectRatio(), (*image)->getBitDepth(),
                                                        (*image)->getPremultiplication(), (*image)->getFieldingOrder(),
                                                        true ); // useBitmap
                downscaleFiner(imageToConvert, tmp, rod);
                (*image)->fillUnrenderedFrom(*tmp, missing);
            }
        }

        if (imageToConvert && !*image) {
            ///Ensure the image is allocated
            OpenGLFrameLease::ensureRAM(imageToConvert);
            (imageToConvert)->allocateMemory();


            if (imageToConvert->getMipmapLevel() != mipmapLevel) {
                ImageParamsPtr oldParams = imageToConvert->getParams();

                assert(imageToConvert->getMipmapLevel() < mipmapLevel);

                //The rodParam might be different of oldParams->getRoD() simply because the RoD is dependent on the mipmap level
                const RectD & rod = rodParam ? *rodParam : oldParams->getRoD();

                RectI downscaledBounds = rod.toPixelEnclosing(mipmapLevel, imageToConvert->getPixelAspectRatio());

                if (boundsParam) {
                    downscaledBounds.merge(*boundsParam);
                }

                ImageParamsPtr imageParams = Image::makeParams(rod,
                                                                               downscaledBounds,
                                                                               oldParams->getPixelAspectRatio(),
                                                                               mipmapLevel,
                                                                               oldParams->isRodProjectFormat(),
                                                                               oldParams->getComponents(),
                                                                               oldParams->getBitDepth(),
                                                                               oldParams->getPremultiplication(),
                                                                               oldParams->getFieldingOrder(),
                                                                               // in the same cache as the finer image, where the
                                                                               // next lookup of this node finds it
                                                                               imageToConvert->getStorageMode() );



                ImagePtr img;
                getOrCreateFromCacheInternal(key, imageParams, imageToConvert->usesBitMap(), &img);
                if (!img) {
                    return;
                }


                downscaleFiner(imageToConvert, img, rod);

                imageToConvert = img;
            }

            *image = imageToConvert;
            //assert(imageToConvert->getBounds().contains(bounds));
            if ( stats && stats->isInDepthProfilingEnabled() ) {
                stats->addCacheInfosForNode(getNode(), false, true);
            }
        } else if (*image) { //  else if (imageToConvert && !*image)
            ///Ensure the image is allocated (unless it is on the GPU, for an OpenGL render that loads its texture)
            if ( (*image)->isRAMValid() ) {
                (*image)->allocateMemory();
            }

            if ( stats && stats->isInDepthProfilingEnabled() ) {
                stats->addCacheInfosForNode(getNode(), false, false);
            }
        } else {
            if ( stats && stats->isInDepthProfilingEnabled() ) {
                stats->addCacheInfosForNode(getNode(), true, false);
            }
        }
    } // isCached
} // EffectInstance::getImageFromCacheAndConvertIfNeeded

void
EffectInstance::tryConcatenateTransforms(double time,
                                         bool draftRender,
                                         ViewIdx view,
                                         const RenderScale & scale,
                                         InputMatrixMap* inputTransforms)
{
    bool canTransform = getNode()->getCurrentCanTransform();

    //An effect might not be able to concatenate transforms but can still apply a transform (e.g CornerPinMasked)
    std::list<int> inputHoldingTransforms;
    bool canApplyTransform = getInputsHoldingTransform(&inputHoldingTransforms);

    assert(inputHoldingTransforms.empty() || canApplyTransform);

    Transform::Matrix3x3 thisNodeTransform;
    EffectInstancePtr inputToTransform;
    bool getTransformSucceeded = false;
    int thisNodeEdges = kNatronOfxImageEffectPropTransformEdgesNone; // this effect's own edge handling, as a transform

    if (canTransform || canApplyTransform) {
        /*
         * If getting the transform does not succeed, then this effect is treated as any other ones. An effect that
         * only applies transforms (canApplyTransform: a masked Transform or CornerPin of openfx-supportext) isn't
         * folded itself; its transform action gives its own edge handling (#2564).
         */
        StatusEnum stat = getTransform_public(time, scale, draftRender, view, &inputToTransform, &thisNodeTransform, &thisNodeEdges);
        if (stat == eStatusOK) {
            getTransformSucceeded = true;
        }
    }


    if ( (canTransform && getTransformSucceeded) || ( !canTransform && canApplyTransform && !inputHoldingTransforms.empty() ) ) {
        for (std::list<int>::iterator it = inputHoldingTransforms.begin(); it != inputHoldingTransforms.end(); ++it) {
            EffectInstancePtr input = getInput(*it);
            if (!input) {
                continue;
            }
            std::list<Transform::Matrix3x3> matricesByOrder; // from downstream to upstream
            InputMatrix im;
            im.newInputEffect = input;
            im.newInputNbToFetchFrom = *it;


            // recursion upstream
            bool inputCanTransform = false;
            bool inputIsDisabled  =  input->getNode()->isNodeDisabled();

            if (!inputIsDisabled) {
                inputCanTransform = input->getNode()->getCurrentCanTransform();
            }


            while ( input && (inputCanTransform || inputIsDisabled) ) {
                //input is either disabled, or identity or can concatenate a transform too
                if (inputIsDisabled) {
                    int prefInput;
                    input = input->getNearestNonDisabled();
                    prefInput = input ? input->getNode()->getPreferredInput() : -1;
                    if (prefInput == -1) {
                        break;
                    }

                    if (input) {
                        im.newInputNbToFetchFrom = prefInput;
                        im.newInputEffect = input;
                    }
                } else if (inputCanTransform) {
                    Transform::Matrix3x3 m;
                    inputToTransform.reset();
                    int edges = 0;
                    StatusEnum stat = input->getTransform_public(time, scale, draftRender, view, &inputToTransform, &m, &edges);
                    if (stat == eStatusOK) {
                        matricesByOrder.push_back(m);
                        // the folded edge handling: the value of the node closest to the source that isn't 0 (none,
                        // which the fold skips), as kNatronOfxImageEffectPropTransformEdges says (ofxNatron.h); this
                        // loop walks upstream, so the last such value wins
                        if (edges != 0) {
                            im.transformEdges = edges;
                        }
                        if (inputToTransform) {
                            im.newInputNbToFetchFrom = input->getInputNumber( inputToTransform.get() );
                            im.newInputEffect = input;
                            input = inputToTransform;
                        }
                    } else {
                        break;
                    }
                } else {
                    assert(false);
                }

                if (input) {
                    inputIsDisabled = input->getNode()->isNodeDisabled();
                    if (!inputIsDisabled) {
                        inputCanTransform = input->getNode()->getCurrentCanTransform();
                    }
                }
            }

            if ( input && !matricesByOrder.empty() ) {
                assert(im.newInputEffect);

                ///Now actually concatenate matrices together
                im.cat= std::make_shared<Transform::Matrix3x3>();
                std::list<Transform::Matrix3x3>::iterator it2 = matricesByOrder.begin();
                *im.cat = *it2;
                ++it2;
                while ( it2 != matricesByOrder.end() ) {
                    *im.cat = Transform::matMul(*im.cat, *it2);
                    ++it2;
                }
                // a folded value other than 0 replaces this effect's own edge handling (0 there: neither Black Outside
                // nor Extend Edges, its edge pixels repeat), which its transform action gives. An effect that only
                // applies transforms (a masked Transform) is folded into whether or not that action succeeds: if it
                // fails (a blur, no inverse), its edge handling isn't known and counts as repeating
                const bool ownEdgesRepeat = getTransformSucceeded ?
                                            (thisNodeEdges != kNatronOfxImageEffectPropTransformEdgesBlackOutside) : !canTransform;
                im.repeatsEdges = (im.transformEdges == kNatronOfxImageEffectPropTransformEdgesExtend) ||
                                  ( (im.transformEdges == kNatronOfxImageEffectPropTransformEdgesNone) && ownEdgesRepeat );

                inputTransforms->insert( std::make_pair(*it, im) );
            }
        } //  for (std::list<int>::iterator it = inputHoldingTransforms.begin(); it != inputHoldingTransforms.end(); ++it)
    } // if ((canTransform && getTransformSucceeded) || (canApplyTransform && !inputHoldingTransforms.empty()))
} // EffectInstance::tryConcatenateTransforms

bool
EffectInstance::allocateImagePlane(const ImageKey & key,
                                   const RectD & rod,
                                   const RectI & downscaleImageBounds,
                                   const RectI & fullScaleImageBounds,
                                   bool isProjectFormat,
                                   const ImagePlaneDesc & components,
                                   ImageBitDepthEnum depth,
                                   ImagePremultiplicationEnum premult,
                                   ImageFieldingOrderEnum fielding,
                                   double par,
                                   unsigned int mipmapLevel,
                                   bool renderFullScaleThenDownscale,
                                   StorageModeEnum storage,
                                   bool createInCache,
                                   ImagePtr* fullScaleImage,
                                   ImagePtr* downscaleImage)
{
    //If we're rendering full scale and with input images at full scale, don't cache the downscale image since it is cheap to
    //recreate, instead cache the full-scale image
    if (renderFullScaleThenDownscale) {
        *downscaleImage = std::make_shared<Image>(components, rod, downscaleImageBounds, mipmapLevel, par, depth, premult, fielding, true);
        ImageParamsPtr upscaledImageParams = Image::makeParams(rod,
                                                                               fullScaleImageBounds,
                                                                               par,
                                                                               0,
                                                                               isProjectFormat,
                                                                               components,
                                                                               depth,
                                                                               premult,
                                                                               fielding,
                                                                               storage,
                                                                               GL_TEXTURE_2D);
        //The upscaled image will be rendered with input images at full def, it is then the best possibly rendered image so cache it!

        fullScaleImage->reset();
        getOrCreateFromCacheInternal(key, upscaledImageParams, createInCache, fullScaleImage);

        if (!*fullScaleImage) {
            return false;
        }
    } else {
        ///Cache the image with the requested components instead of the remapped ones
        ImageParamsPtr cachedImgParams = Image::makeParams(rod,
                                                                           downscaleImageBounds,
                                                                           par,
                                                                           mipmapLevel,
                                                                           isProjectFormat,
                                                                           components,
                                                                           depth,
                                                                           premult,
                                                                           fielding,
                                                                           storage,
                                                                           GL_TEXTURE_2D);

        //Take the lock after getting the image from the cache or while allocating it
        ///to make sure a thread will not attempt to write to the image while its being allocated.
        ///When calling allocateMemory() on the image, the cache already has the lock since it added it
        ///so taking this lock now ensures the image will be allocated completely

        getOrCreateFromCacheInternal(key, cachedImgParams, createInCache, downscaleImage);
        if (!*downscaleImage) {
            return false;
        }
        *fullScaleImage = *downscaleImage;
    }

    return true;
} // EffectInstance::allocateImagePlane

void
EffectInstance::clampRoIToSourceEdges(const EffectInstancePtr& source,
                                      double time,
                                      const RenderScale & scale,
                                      ViewIdx view,
                                      RectD* roi)
{
    if ( !source || roi->isNull() ) {
        return; // a null RoI needs no pixels
    }
    // A render repeating the edges reads the source's edge pixels where the RoI misses the source's RoD or reaches into
    // its edge strip, and the intersection with the RoD alone would give no pixels, or too few, there.
    RectD srcRoD;
    if ( (source->getRegionOfDefinition_public(source->getRenderHash(), time, scale, view, &srcRoD, nullptr) == eStatusFailed) ||
         srcRoD.isNull() ) {
        return;
    }
    // The strip is 2 source pixels thick on each axis, as openfx-supportext's own clamp (ofxsTransformRoIToNearestEdge),
    // which this one replaces on Natron: there, a field line (2 canonical rows) on a fielded render, and a whole source
    // pixel in x wherever the RoD's edge is, without relying on the host rounding the RoI outward. Natron renders
    // frames only (kOfxImageFieldNone), where these 2 rows hold an edge line of each field of a fielded source.
    const auto scalePt = scale.toOfxPointD();
    const double stripX = 2. * source->getAspectRatio(-1) / scalePt.x; // in canonical coordinates
    const double stripY = 2. / scalePt.y;
    clampRoIToRoDEdges(srcRoD, stripX, stripY, roi);
}

void
EffectInstance::clampRoIToRoDEdges(const RectD& srcRoD,
                                   double stripX,
                                   double stripY,
                                   RectD* roi)
{
    // openfx-supportext's ofxsTransformRoIToNearestEdge, on each side. The low side of an axis, [lo, hi] the RoI and
    // [e1, e2] the RoD along it: where the RoI's near end is before the edge plus the strip (clipped to the RoD), the
    // RoI gets that strip added. An RoI that misses the RoD on that side, or only touches it, starts at the edge; one
    // that reaches beyond the edge keeps its near end (the host clips it). A larger RoI starts no later, so it gets the
    // strip too, and never gives fewer pixels once clipped to the RoD. The high side is the low side of -x.
    const auto low = [](double e1, double e2, double size, double* lo, double* hi) {
        const double strip = (std::min)(e1 + size, e2);
        if (*lo < strip) {
            *lo = (*hi <= e1) ? e1 : (std::min)(*lo, e1);
            *hi = (std::max)(*hi, strip);
        }
    };
    const auto high = [&low](double e1, double e2, double size, double* lo, double* hi) {
        double l = -*hi, h = -*lo;
        low(-e2, -e1, size, &l, &h);
        *lo = -h;
        *hi = -l;
    };
    low(srcRoD.x1, srcRoD.x2, stripX, &roi->x1, &roi->x2);
    high(srcRoD.x1, srcRoD.x2, stripX, &roi->x1, &roi->x2);
    low(srcRoD.y1, srcRoD.y2, stripY, &roi->y1, &roi->y2);
    high(srcRoD.y1, srcRoD.y2, stripY, &roi->y1, &roi->y2);
}

int
EffectInstance::getOwnTransformRepeatedEdgesInput(double time,
                                                  const RenderScale & scale,
                                                  ViewIdx view)
{
    // an effect that can transform, or that only applies transforms on some of its inputs (tryConcatenateTransforms())
    const bool canTransform = getNode()->getCurrentCanTransform();
    std::list<int> inputsHoldingTransform;
    if ( !canTransform && !getInputsHoldingTransform(&inputsHoldingTransform) ) {
        return -1;
    }
    EffectInstancePtr inputToTransform;
    Transform::Matrix3x3 transform;
    int edges = kNatronOfxImageEffectPropTransformEdgesNone;
    const bool succeeded = (getTransform_public(time, scale, /*draftRender=*/false, view, &inputToTransform, &transform, &edges) == eStatusOK) &&
                           inputToTransform;
    if ( succeeded && (edges == kNatronOfxImageEffectPropTransformEdgesBlackOutside) ) {
        return -1;
    }
    if (canTransform) {
        return succeeded ? getInputNumber( inputToTransform.get() ) : -1;
    }
    // an effect that only applies transforms: the input of its transform action, or if that action fails (its edge
    // handling isn't known, and counts as repeating) its first input that holds transforms
    if (succeeded) {
        const int input = getInputNumber( inputToTransform.get() );

        return ( std::find(inputsHoldingTransform.begin(), inputsHoldingTransform.end(), input) != inputsHoldingTransform.end() ) ? input : -1;
    }

    return inputsHoldingTransform.empty() ? -1 : inputsHoldingTransform.front();
}

void
EffectInstance::clampOwnTransformInputRoI(int ownInput,
                                          const InputMatrixMapPtr& foldedTransforms,
                                          double time,
                                          const RenderScale & scale,
                                          ViewIdx view,
                                          RoIMap* inputsRoi)
{
    if ( (ownInput < 0) || ( foldedTransforms && foldedTransforms->count(ownInput) ) ) {
        return;
    }
    const EffectInstancePtr input = getInput(ownInput);
    const RoIMap::iterator foundRoI = input ? inputsRoi->find(input) : inputsRoi->end();
    if ( foundRoI != inputsRoi->end() ) {
        clampRoIToSourceEdges(input, time, scale, view, &foundRoI->second);
    }
}

void
EffectInstance::mergeRoI(RoIMap* rois,
                         const EffectInstancePtr& effect,
                         const RectD& roi)
{
    std::pair<RoIMap::iterator, bool> inserted = rois->insert( std::make_pair(effect, roi) );

    if ( !inserted.second && !roi.isNull() ) {
        RectD& existing = inserted.first->second;
        if ( existing.isNull() ) {
            existing = roi;
        } else {
            existing.merge(roi);
        }
    }
}

void
EffectInstance::transformInputRois(const EffectInstance* self,
                                   const InputMatrixMapPtr & inputTransforms,
                                   double par,
                                   const RenderScale & scale,
                                   double time,
                                   ViewIdx view,
                                   RoIMap* inputsRoi,
                                   std::map<int, EffectInstancePtr>* reroutesMap)
{
    if (!inputTransforms) {
        return;
    }
    //Transform the RoIs by the inverse of the transform matrix (which is in pixel coordinates)
    for (InputMatrixMap::const_iterator it = inputTransforms->begin(); it != inputTransforms->end(); ++it) {
        RectD transformedRenderWindow;
        EffectInstancePtr effectInTransformInput = self->getInput(it->first);
        assert(effectInTransformInput);


        RoIMap::iterator foundRoI = inputsRoi->find(effectInTransformInput);
        if ( foundRoI == inputsRoi->end() ) {
            //There might be no RoI because it was null
            continue;
        }

        // invert it
        Transform::Matrix3x3 invertTransform;
        double det = Transform::matDeterminant(*it->second.cat);
        if (det != 0.) {
            invertTransform = Transform::matInverse(*it->second.cat, det);
        }

        const auto scalePt = scale.toOfxPointD();
        Transform::Matrix3x3 canonicalToPixel = Transform::matCanonicalToPixel(par, scalePt.x,
                                                                               scalePt.y, false);
        Transform::Matrix3x3 pixelToCanonical = Transform::matPixelToCanonical(par,  scalePt.x,
                                                                               scalePt.y, false);

        invertTransform = Transform::matMul(Transform::matMul(pixelToCanonical, invertTransform), canonicalToPixel);
        Transform::transformRegionFromRoD(foundRoI->second, invertTransform, transformedRenderWindow);

        const EffectInstancePtr source = it->second.newInputEffect->getInput(it->second.newInputNbToFetchFrom);
        if ( it->second.repeatsEdges && source && !foundRoI->second.isNull() ) {
            // the receiver repeats the edges of the source: here, in the request pass or in a render without one, so
            // that the source, and its own inputs through its RoI, are requested and rendered for the strip. A null RoI
            // needs no pixels (its mapped box need not be null)
            clampRoIToSourceEdges(source, time, scale, view, &transformedRenderWindow);
        }

        // Replace the original RoI by the transformed RoI, unless an input that isn't folded (e.g. a mask) reads the
        // folded node directly: that input still needs the node's own image
        bool readDirectly = false;
        for (int i = 0; i < self->getNInputs() && !readDirectly; ++i) {
            readDirectly = ( inputTransforms->find(i) == inputTransforms->end() ) &&
                           (self->getInput(i) == effectInTransformInput);
        }
        if (!readDirectly) {
            inputsRoi->erase(foundRoI);
        }
        // the source may already have a RoI (another input of this effect is the same node, e.g. a mask): merge
        mergeRoI(inputsRoi, source, transformedRenderWindow);
        reroutesMap->insert( std::make_pair(it->first, it->second.newInputEffect) );
    }
}

EffectInstance::RenderRoIRetCode
EffectInstance::renderInputImagesForRoI(const FrameViewRequest* request,
                                        bool useTransforms,
                                        const std::optional<GPUTarget>& gpuTarget,
                                        double time,
                                        ViewIdx view,
                                        const RectD & rod,
                                        const RectD & canonicalRenderWindow,
                                        const InputMatrixMapPtr& inputTransforms,
                                        unsigned int mipmapLevel,
                                        const RenderScale & renderMappedScale,
                                        bool useScaleOneInputImages,
                                        bool byPassCache,
                                        const FramesNeededMap & framesNeeded,
                                        const EffectInstance::ComponentsNeededMap & neededComps,
                                        EffectInstance::InputImagesMap *inputImages,
                                        RoIMap* inputsRoi)
{
    if (!request) {
        // without a request pass (an analysis render, such as the tracker's), the RoIs come from here. The actions get a
        // render scale that the plug-in supports: an OpenGL render may be at another one
        const RenderScale roiScale = isSupportedRenderScale(supportsRenderScaleMaybe(), renderMappedScale) ? renderMappedScale : RenderScale::identity;
        getRegionsOfInterest_public(time, roiScale, rod, canonicalRenderWindow, view, inputsRoi);
        clampOwnTransformInputRoI(getOwnTransformRepeatedEdgesInput(time, roiScale, view),
                                  useTransforms ? inputTransforms : InputMatrixMapPtr(), time, roiScale, view, inputsRoi);
        // a folded input is read from the source of its chain: its RoI, mapped by the inverse of the folded matrix
        // (and clamped to the source's edges where the receiver repeats them), goes to that source, as in the request
        // pass (getInputsRoIsFunctor()). Otherwise the source would get the RoI of another input that reads it directly,
        // or none (its whole RoD)
        if (useTransforms && inputTransforms) {
            std::map<int, EffectInstancePtr> reroutes;
            transformInputRois(this, inputTransforms, getAspectRatio(-1), roiScale, time, view, inputsRoi, &reroutes);
        }
    }
#ifdef DEBUG
    if ( !inputsRoi->empty() && framesNeeded.empty() && !isReader() && !isRotoPaintNode() ) {
        qDebug() << getNode()->getScriptName_mt_safe().c_str() << ": getRegionsOfInterestAction returned 1 or multiple input RoI(s) but returned "
                 << "an empty list with getFramesNeededAction";
    }
#endif


    return treeRecurseFunctor(true,
                              getNode(),
                              framesNeeded,
                              *inputsRoi,
                              inputTransforms,
                              useTransforms,
                              gpuTarget,
                              mipmapLevel,
                              time,
                              view,
                              NodePtr(),
                              0,
                              nullptr,
                              inputImages,
                              &neededComps,
                              useScaleOneInputImages,
                              byPassCache);
}

EffectInstance::RenderingFunctorRetEnum
EffectInstance::Implementation::tiledRenderingFunctor(EffectInstance::Implementation::TiledRenderingFunctorArgs & args,
                                                      const RectToRender & specificData,
                                                      QThread* callingThread)
{
    // Host frame threading (kOfxImageEffectPluginPropHostFrameThreading): the render action needs the thread-local
    // storage of the calling thread, copied to this thread while the tile renders, if it is another thread
    const CopiedTLS_RAII copiedTLS(callingThread);

    EffectInstance::RenderingFunctorRetEnum ret = tiledRenderingFunctor(specificData,
                                                                        args.renderFullScaleThenDownscale,
                                                                        args.isSequentialRender,
                                                                        args.isRenderResponseToUserInteraction,
                                                                        args.firstFrame,
                                                                        args.lastFrame,
                                                                        args.preferredInput,
                                                                        args.mipmapLevel,
                                                                        args.renderMappedMipmapLevel,
                                                                        args.rod,
                                                                        args.time,
                                                                        args.view,
                                                                        args.par,
                                                                        args.byPassCache,
                                                                        args.outputClipPrefDepth,
                                                                        args.outputClipPrefsComps,
                                                                        args.compsNeeded,
                                                                        args.processChannels,
                                                                        args.planes);

    return ret;
}

EffectInstance::RenderingFunctorRetEnum
EffectInstance::Implementation::tiledRenderingFunctor(const RectToRender & rectToRender,
                                                      const bool renderFullScaleThenDownscale,
                                                      const bool isSequentialRender,
                                                      const bool isRenderResponseToUserInteraction,
                                                      const int firstFrame,
                                                      const int lastFrame,
                                                      const int preferredInput,
                                                      const unsigned int mipmapLevel,
                                                      const unsigned int renderMappedMipmapLevel,
                                                      const RectD & rod,
                                                      const double time,
                                                      const ViewIdx view,
                                                      const double par,
                                                      const bool byPassCache,
                                                      const ImageBitDepthEnum outputClipPrefDepth,
                                                      const ImagePlaneDesc & outputClipPrefsComps,
                                                      const ComponentsNeededMapPtr & compsNeeded,
                                                      const std::bitset<4>& processChannels,
                                                      const ImagePlanesToRenderPtr & planes) // when MT, planes is a copy so there's is no data race
{
    ///There cannot be the same thread running 2 concurrent instances of renderRoI on the same effect.
#ifdef DEBUG
    {
        EffectTLSDataPtr tls = getTLSData();
        assert(!tls || !tls->currentRenderArgs.validArgs);
    }
#endif
    EffectTLSDataPtr tls = getOrCreateTLSData();

    if ( rectToRender.rect.isNull() ) {
        // should never happen, but crashes when loading
        // https://github.com/NatronGitHub/Natron/files/4630686/maskissue.log
        //assert(false);
        return eRenderingFunctorRetOK;
    }

    /*
     * renderMappedRectToRender is in the mapped mipmap level, i.e the expected mipmap level of the render action of the plug-in
     */
    RectI renderMappedRectToRender = rectToRender.rect;

    /*
     * downscaledRectToRender is in the mipmapLevel
     */
    RectI downscaledRectToRender = renderMappedRectToRender;


    ///Upscale the RoI to a region in the full scale image so it is in canonical coordinates
    if (renderFullScaleThenDownscale) {
        assert(mipmapLevel > 0 && renderMappedMipmapLevel != mipmapLevel);
        downscaledRectToRender = renderMappedRectToRender.toNewMipmapLevel(renderMappedMipmapLevel, mipmapLevel, par, rod);
    }

    // at this point, it may be unnecessary to call render because it was done a long time ago => check the bitmap here!
# ifndef NDEBUG
    const EffectInstance::PlaneToRender & firstPlaneToRender = planes->planes.begin()->second;
    RectI renderBounds = firstPlaneToRender.renderMappedImage->getBounds();
    assert(renderBounds.x1 <= renderMappedRectToRender.x1 && renderMappedRectToRender.x2 <= renderBounds.x2 &&
           renderBounds.y1 <= renderMappedRectToRender.y1 && renderMappedRectToRender.y2 <= renderBounds.y2);
# endif

#ifndef NDEBUG
    const ParallelRenderArgsPtr& frameArgs = tls->frameArgs.back();
#endif

      ///It might have been already rendered now
    if ( renderMappedRectToRender.isNull() ) {
        return eRenderingFunctorRetOK;
    }


    ///This RAII struct controls the lifetime of the validArgs Flag in tls->currentRenderArgs
    Implementation::ScopedRenderArgs scopedArgs(tls,
                                                rod,
                                                renderMappedRectToRender,
                                                time,
                                                view,
                                                rectToRender.isIdentity,
                                                rectToRender.identityTime,
                                                rectToRender.identityInput,
                                                compsNeeded,
                                                rectToRender.imgs,
                                                rectToRender.inputRois,
                                                firstFrame,
                                                lastFrame,
                                                planes->useGPU,
                                                planes->useOpenGL);
    ImagePtr originalInputImage, maskImage;
    ImagePremultiplicationEnum originalImagePremultiplication;
    EffectInstance::InputImagesMap::const_iterator foundPrefInput = rectToRender.imgs.find(preferredInput);
    EffectInstance::InputImagesMap::const_iterator foundMaskInput = rectToRender.imgs.end();

    if ( _publicInterface->isHostMaskingEnabled() ) {
        foundMaskInput = rectToRender.imgs.find(_publicInterface->getNInputs() - 1);
    }
    if ( ( foundPrefInput != rectToRender.imgs.end() ) && !foundPrefInput->second.empty() ) {
        originalInputImage = foundPrefInput->second.front();
    }
    std::map<int, ImagePremultiplicationEnum>::const_iterator foundPrefPremult = planes->inputPremult.find(preferredInput);
    if ( ( foundPrefPremult != planes->inputPremult.end() ) && originalInputImage ) {
        originalImagePremultiplication = foundPrefPremult->second;
    } else {
        originalImagePremultiplication = eImagePremultiplicationOpaque;
    }


    if ( ( foundMaskInput != rectToRender.imgs.end() ) && !foundMaskInput->second.empty() ) {
        maskImage = foundMaskInput->second.front();
    }
    if (planes->useOpenGL) {
        // What Natron does in RAM after the action reads these images, which the render of this node asked in RAM then
        // (GPUTarget::hostStep). Otherwise, they may be on the GPU only, and the action takes their textures.
        try {
            if ( _publicInterface->stepInRAMAfterRender( time, view, processChannels, outputClipPrefsComps.getNumComponents() ) ) {
                OpenGLFrameLease::ensureRAM(originalInputImage);
                OpenGLFrameLease::ensureRAM(maskImage);
            } else {
                if ( originalInputImage && !originalInputImage->isRAMValid() ) {
                    originalInputImage.reset();
                }
                maskImage.reset();
            }
        } catch (const OpenGLTextureAllocationError&) {
            return eRenderingFunctorRetOutOfGPUMemory;
        }
    }
    if (maskImage) {
        // The mask input is rendered in the layer of the selected mask channel (see getComponentsNeededDefault()),
        // e.g. RGBA for Color.A, but applyMaskMix() reads a one-channel mask: extract that channel (#367).
        if (maskImage->getComponentsCount() != 1) {
            const int maskInputNb = foundMaskInput->first;
            std::list<ImagePlaneDesc> availableLayers;
            _publicInterface->getAvailableLayers(time, view, maskInputNb, &availableLayers);
            ImagePlaneDesc maskLayer;
            const int maskChannel = _publicInterface->getMaskChannel(maskInputNb, availableLayers, &maskLayer);
            // the rectangle to render at the mipmap level of the mask (see below)
            const RectI& maskRect = (maskImage->getMipmapLevel() == renderMappedMipmapLevel) ? renderMappedRectToRender : downscaledRectToRender;
            maskImage = (maskChannel == -1) ? ImagePtr() : EffectInstance::convertPlanesFormatsIfNeeded(_publicInterface->getApp(), maskImage, maskRect,
                                                                                       ImagePlaneDesc::getAlphaComponents(), maskImage->getBitDepth(),
                                                                                       false /*useAlpha0ForRGBToRGBAConversion*/,
                                                                                       eAlphaToColorBlack /*to alpha: unused*/,
                                                                                       eImagePremultiplicationOpaque, maskChannel);
        }
    }
    // When the effect renders at full scale and the result is downscaled, the host masking applies to the full-scale
    // render (see renderHandler()): a mask at the requested mipmap level is upscaled, as the original input image is
    // there (#2038).
    if ( renderFullScaleThenDownscale && maskImage && (maskImage->getMipmapLevel() != renderMappedMipmapLevel) ) {
        assert(maskImage->getMipmapLevel() == mipmapLevel && renderMappedMipmapLevel == 0);
        ImagePtr fullScaleMask = std::make_shared<Image>(maskImage->getComponents(),
                                                         maskImage->getRoD(),
                                                         renderMappedRectToRender,
                                                         0,
                                                         maskImage->getPixelAspectRatio(),
                                                         maskImage->getBitDepth(),
                                                         maskImage->getPremultiplication(),
                                                         maskImage->getFieldingOrder(),
                                                         false);
        // upscaleMipmap() only writes the part covered by the mask image: the mask is 0 elsewhere, as outside the
        // bounds of a mask (see Image::applyMaskMix())
        fullScaleMask->fillZero(renderMappedRectToRender);
        maskImage->upscaleMipmap( downscaledRectToRender, maskImage->getMipmapLevel(), 0, fullScaleMask.get() );
        maskImage = fullScaleMask;
    }

#ifndef NDEBUG
    // check the dimensions of all input and output images
    const RectD & dstRodCanonical = firstPlaneToRender.renderMappedImage->getRoD();
    const RectI dstBounds = dstRodCanonical.toPixelEnclosing(firstPlaneToRender.renderMappedImage->getMipmapLevel(), par); // compute dstRod at level 0
    if (!frameArgs->tilesSupported) {
        const RectI dstRealBounds = firstPlaneToRender.renderMappedImage->getBounds();
        assert(dstRealBounds.x1 == dstBounds.x1);
        assert(dstRealBounds.x2 == dstBounds.x2);
        assert(dstRealBounds.y1 == dstBounds.y1);
        assert(dstRealBounds.y2 == dstBounds.y2);
    }

    for (InputImagesMap::const_iterator it = rectToRender.imgs.begin();
         it != rectToRender.imgs.end();
         ++it) {
        for (ImageList::const_iterator it2 = it->second.begin(); it2 != it->second.end(); ++it2) {
            const RectD & srcRodCanonical = (*it2)->getRoD();
            const RectI srcBounds = srcRodCanonical.toPixelEnclosing( (*it2)->getMipmapLevel(), (*it2)->getPixelAspectRatio() ); // compute srcRod at level 0

            if (!frameArgs->tilesSupported) {
                // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsTiles
                //  If a clip or plugin does not support tiled images, then the host should supply full RoD images to the effect whenever it fetches one.

                /*
                 * The following asserts do not hold true: In the following graph example: Viewer-->Writer-->Blur-->Read
                 * The Writer does not support tiles. However Blur produces 2 distinct RoD depending on the render mipmap level
                 * If a Blur image was produced at mipmaplevel 0, and then we render in the Viewer with a mipmap level of 1, the
                 * Blur will actually retrieve the image from the cache and downscale it rather than recompute it.
                 * Since the Writer does not support tiles, the Blur image is the full image and not a tile, which can be veryfied by
                 *
                 * bounds = blurCachedImage->getRod().toPixelEnclosing(blurCachedImage->getMipmapLevel(), blurCachedImage->getPixelAspectRatio())
                 *
                 * Since the Blur RoD changed (the RoD at mmlevel 0 is different than the ROD at mmlevel 1),
                 * the resulting bounds of the downscaled image are not necessarily exactly result of the new downscaled RoD to the enclosing pixel
                 * bounds, i.e: the bounds of the downscaled image may be contained in the bounds computed
                 * by the line of code above (replacing blurCachedImage by the downscaledBlurCachedImage).
                 */
                /*
                   assert(srcRealBounds.x1 == srcBounds.x1);
                   assert(srcRealBounds.x2 == srcBounds.x2);
                   assert(srcRealBounds.y1 == srcBounds.y1);
                   assert(srcRealBounds.y2 == srcBounds.y2);*/
            }
            if ( !_publicInterface->supportsMultiResolution() ) {
                // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsMultiResolution
                //   Multiple resolution images mean...
                //    input and output images can be of any size
                //    input and output images can be offset from the origin
                // Commented-out: Some Furnace plug-ins from The Foundry (e.g F_Steadiness) are not supporting multi-resolution but actually produce an output
                // with a RoD different from the input
                /*/assert(srcBounds.x1 == 0);
                   assert(srcBounds.y1 == 0);
                   assert(srcBounds.x1 == dstBounds.x1);
                   assert(srcBounds.x2 == dstBounds.x2);
                   assert(srcBounds.y1 == dstBounds.y1);
                   assert(srcBounds.y2 == dstBounds.y2);*/
            }
        } // end for
    } //end for

    if ( (_publicInterface->supportsRenderScaleMaybe() == eSupportsNo) && !planes->useOpenGL ) {
        assert(firstPlaneToRender.renderMappedImage->getMipmapLevel() == 0);
        assert(renderMappedMipmapLevel == 0);
    }
#endif // !NDEBUG

    RenderingFunctorRetEnum handlerRet =  renderHandler(tls,
                                                        mipmapLevel,
                                                        renderFullScaleThenDownscale,
                                                        isSequentialRender,
                                                        isRenderResponseToUserInteraction,
                                                        renderMappedRectToRender,
                                                        downscaledRectToRender,
                                                        byPassCache,
                                                        outputClipPrefDepth,
                                                        outputClipPrefsComps,
                                                        processChannels,
                                                        originalInputImage,
                                                        maskImage,
                                                        originalImagePremultiplication,
                                                        *planes);
    if (handlerRet == eRenderingFunctorRetOK) {
        return eRenderingFunctorRetOK;
    } else {
        return handlerRet;
    }
} // EffectInstance::tiledRenderingFunctor

std::optional<GPUChainBreak>
EffectInstance::stepInRAMAfterRender(double time,
                                     ViewIdx view,
                                     const std::bitset<4>& processChannels,
                                     int nComps) const
{
    // the conditions of renderHandler(), after the render (useMaskMix, doMask, mix), to be changed with them
    if ( isHostMaskingEnabled() || isHostMixingEnabled() ) {
        if ( getNode()->isMaskEnabled(getNInputs() - 1) ) {
            return GPUChainBreak::HostMask;
        }
        if (getNode()->getHostMixingValue(time, view) != 1.) {
            return GPUChainBreak::HostMix;
        }
    }
    if ( Image::hasUnProcessedChannels(nComps, processChannels) ) {
        return GPUChainBreak::HostChannels;
    }

    return std::nullopt;
}

void
EffectInstance::convertNaNs(const ImagePtr& image,
                            const RectI& roi)
{
    if ( !image->checkForNaNsAndFix(roi) ) {
        return;
    }
    QString warning = QString::fromUtf8( getNode()->getScriptName_mt_safe().c_str() );
    warning.append( QString::fromUtf8(": ") );
    warning.append( tr("rendered rectangle (") );
    warning.append( QString::number(roi.x1) );
    warning.append( QChar::fromLatin1(',') );
    warning.append( QString::number(roi.y1) );
    warning.append( QString::fromUtf8(")-(") );
    warning.append( QString::number(roi.x2) );
    warning.append( QChar::fromLatin1(',') );
    warning.append( QString::number(roi.y2) );
    warning.append( QString::fromUtf8(") ") );
    warning.append( tr("contains NaN values. They have been converted to 1.") );
    setPersistentMessage( eMessageTypeWarning, warning.toStdString() );
}

EffectInstance::RenderingFunctorRetEnum
EffectInstance::Implementation::renderHandler(const EffectTLSDataPtr& tls,
                                              const unsigned int mipmapLevel,
                                              const bool renderFullScaleThenDownscale,
                                              const bool isSequentialRender,
                                              const bool isRenderResponseToUserInteraction,
                                              const RectI & renderMappedRectToRender,
                                              const RectI & downscaledRectToRender,
                                              const bool byPassCache,
                                              const ImageBitDepthEnum outputClipPrefDepth,
                                              const ImagePlaneDesc & outputClipPrefsComps,
                                              const std::bitset<4>& processChannels,
                                              const ImagePtr & originalInputImage,
                                              const ImagePtr & maskImage,
                                              const ImagePremultiplicationEnum originalImagePremultiplication,
                                              ImagePlanesToRender & planes)
{
    TimeLapsePtr timeRecorder;
    const ParallelRenderArgsPtr& frameArgs = tls->frameArgs.back();

    if (frameArgs->stats) {
        timeRecorder = std::make_shared<TimeLapse>();
    }

    const EffectInstance::PlaneToRender & firstPlane = planes.planes.begin()->second;
    const double time = tls->currentRenderArgs.time;
    const ViewIdx view = tls->currentRenderArgs.view;

    // at this point, it may be unnecessary to call render because it was done a long time ago => check the bitmap here!
# ifndef NDEBUG
    RectI renderBounds = firstPlane.renderMappedImage->getBounds();
    assert(renderBounds.x1 <= renderMappedRectToRender.x1 && renderMappedRectToRender.x2 <= renderBounds.x2 &&
           renderBounds.y1 <= renderMappedRectToRender.y1 && renderMappedRectToRender.y2 <= renderBounds.y2);
# endif

    RenderActionArgs actionArgs;
    actionArgs.byPassCache = byPassCache;
    actionArgs.processChannels = processChannels;
    actionArgs.mappedScale = RenderScale::fromMipmapLevel(firstPlane.renderMappedImage->getMipmapLevel());
    // (an OpenGL render is always at the scale asked, see renderRoI())
    assert( planes.useOpenGL || isSupportedRenderScale(_publicInterface->supportsRenderScaleMaybe(), actionArgs.mappedScale) );
    actionArgs.originalScale = RenderScale::fromMipmapLevel(mipmapLevel);
    actionArgs.draftMode = frameArgs->draftMode;
    actionArgs.useOpenGL = planes.useOpenGL;
    actionArgs.gpuAttempt = planes.gpuAttempt;
    actionArgs.fixNaNs = frameArgs->doNansHandling;

    std::list<std::pair<ImagePlaneDesc, ImagePtr> > tmpPlanes;
    bool multiPlanar = _publicInterface->isMultiPlanar();

    actionArgs.roi = renderMappedRectToRender;


    if (tls->currentRenderArgs.isIdentity) {
        std::list<ImagePlaneDesc> comps;

        for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planes.planes.begin(); it != planes.planes.end(); ++it) {
            //If color plane, request the preferred comp of the identity input
            if ( tls->currentRenderArgs.identityInput && it->second.renderMappedImage->getComponents().isColorPlane() ) {
                ImagePlaneDesc prefInputComps, prefInputCompsPaired;
                tls->currentRenderArgs.identityInput->getMetadataComponents(-1, &prefInputComps, &prefInputCompsPaired);
                comps.push_back(prefInputComps);
            } else {
                comps.push_back( it->second.renderMappedImage->getComponents() );
            }
        }
        assert( !comps.empty() );
        std::map<ImagePlaneDesc, ImagePtr> identityPlanes;
        // scoped_ptr
        std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs(tls->currentRenderArgs.identityTime,
                                                                                                       actionArgs.originalScale,
                                                                                                       mipmapLevel,
                                                                                                       view,
                                                                                                       false,
                                                                                                       downscaledRectToRender,
                                                                                                       RectD(),
                                                                                                       comps,
                                                                                                       outputClipPrefDepth,
                                                                                                       false,
                                                                                                       _publicInterface,
                                                                                                       time) );
        if (!tls->currentRenderArgs.identityInput) {
            for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planes.planes.begin(); it != planes.planes.end(); ++it) {
                it->second.renderMappedImage->fillZero(renderMappedRectToRender);

                if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
                    frameArgs->stats->addRenderInfosForNode( _publicInterface->getNode(),  NodePtr(), it->first.getChannelsLabel(), renderMappedRectToRender, timeRecorder->getTimeSinceCreation() );
                }
            }

            return eRenderingFunctorRetOK;
        } else {
            EffectInstance::RenderRoIRetCode renderOk;
            try {
                renderOk = tls->currentRenderArgs.identityInput->renderRoI(*renderArgs, &identityPlanes);
            } catch (const OpenGLTextureAllocationError&) {
                // the input could not be loaded into a texture (#1945): render again without OpenGL, after the
                // usual end of this OpenGL render (endSequenceRender, the context detached)
                return eRenderingFunctorRetOutOfGPUMemory;
            }
            if (renderOk == eRenderRoIRetCodeAborted) {
                return eRenderingFunctorRetAborted;
            } else if (renderOk == eRenderRoIRetCodeFailed) {
                return eRenderingFunctorRetFailed;
            } else if ( identityPlanes.empty() ) {
                for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planes.planes.begin(); it != planes.planes.end(); ++it) {
                    it->second.renderMappedImage->fillZero(renderMappedRectToRender);

                    if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
                        frameArgs->stats->addRenderInfosForNode( _publicInterface->getNode(),  tls->currentRenderArgs.identityInput->getNode(), it->first.getChannelsLabel(), renderMappedRectToRender, timeRecorder->getTimeSinceCreation() );
                    }
                }

                return eRenderingFunctorRetOK;
            } else {
                for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planes.planes.begin(); it != planes.planes.end(); ++it) {
                    // the image of the same plane (the identity input may lack some of the planes asked; both maps
                    // are keyed by plane, and a colour plane is a colour plane whatever its components)
                    std::map<ImagePlaneDesc, ImagePtr>::iterator idIt = identityPlanes.find(it->first);
                    if ( idIt == identityPlanes.end() ) {
                        it->second.renderMappedImage->fillZero(renderMappedRectToRender);
                        if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
                            frameArgs->stats->addRenderInfosForNode( _publicInterface->getNode(),  tls->currentRenderArgs.identityInput->getNode(), it->first.getChannelsLabel(), renderMappedRectToRender, timeRecorder->getTimeSinceCreation() );
                        }
                        continue;
                    }
                    if ( renderFullScaleThenDownscale && ( idIt->second->getMipmapLevel() > it->second.fullscaleImage->getMipmapLevel() ) ) {
                        if ( !idIt->second->getBounds().contains(renderMappedRectToRender) ) {
                            ///Fill the RoI with 0's as the identity input image might have bounds contained into the RoI
                            it->second.fullscaleImage->fillZero(renderMappedRectToRender);
                        }

                        ///Convert format first if needed
                        ImagePtr sourceImage;
                        if ( ( it->second.fullscaleImage->getComponents() != idIt->second->getComponents() ) || ( it->second.fullscaleImage->getBitDepth() != idIt->second->getBitDepth() ) ) {
                            sourceImage = std::make_shared<Image>(it->second.fullscaleImage->getComponents(),
                                                                    idIt->second->getRoD(),
                                                                    idIt->second->getBounds(),
                                                                    idIt->second->getMipmapLevel(),
                                                                    idIt->second->getPixelAspectRatio(),
                                                                    it->second.fullscaleImage->getBitDepth(),
                                                                    idIt->second->getPremultiplication(),
                                                                    idIt->second->getFieldingOrder(),
                                                                    false);

                            ViewerColorSpaceEnum colorspace = _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( idIt->second->getBitDepth() );
                            ViewerColorSpaceEnum dstColorspace = _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.fullscaleImage->getBitDepth() );
                            idIt->second->convertToFormat( idIt->second->getBounds(), colorspace, dstColorspace, 3, false, false, _publicInterface->getAlphaToColorOfRender(), sourceImage.get() );
                        } else {
                            sourceImage = idIt->second;
                        }

                        ///then upscale
                        const RectD & rod = sourceImage->getRoD();
                        const RectI bounds = rod.toPixelEnclosing(it->second.renderMappedImage->getMipmapLevel(), it->second.renderMappedImage->getPixelAspectRatio());
                        ImagePtr inputPlane = std::make_shared<Image>(it->first,
                                                       rod,
                                                       bounds,
                                                       it->second.renderMappedImage->getMipmapLevel(),
                                                       it->second.renderMappedImage->getPixelAspectRatio(),
                                                       it->second.renderMappedImage->getBitDepth(),
                                                       it->second.renderMappedImage->getPremultiplication(),
                                                       it->second.renderMappedImage->getFieldingOrder(),
                                                       false);
                        sourceImage->upscaleMipmap( sourceImage->getBounds(), sourceImage->getMipmapLevel(), inputPlane->getMipmapLevel(), inputPlane.get() );
                        it->second.fullscaleImage->pasteFrom(*inputPlane, renderMappedRectToRender, false);
                    } else {
                        if ( !idIt->second->getBounds().contains(downscaledRectToRender) ) {
                            ///Fill the RoI with 0's as the identity input image might have bounds contained into the RoI
                            it->second.downscaleImage->fillZero(downscaledRectToRender);
                        }

                        ///Convert format if needed or copy
                        if ( ( it->second.downscaleImage->getComponents() != idIt->second->getComponents() ) || ( it->second.downscaleImage->getBitDepth() != idIt->second->getBitDepth() ) ) {
                            ViewerColorSpaceEnum colorspace = _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( idIt->second->getBitDepth() );
                            ViewerColorSpaceEnum dstColorspace = _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.fullscaleImage->getBitDepth() );
                            const RectI convertWindow = idIt->second->getBounds().intersect(downscaledRectToRender);
                            idIt->second->convertToFormat( convertWindow, colorspace, dstColorspace, 3, false, false, _publicInterface->getAlphaToColorOfRender(), it->second.downscaleImage.get() );
                        } else {
                            it->second.downscaleImage->pasteFrom(*(idIt->second), downscaledRectToRender, false);
                        }
                    }

                    if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
                        frameArgs->stats->addRenderInfosForNode( _publicInterface->getNode(),  tls->currentRenderArgs.identityInput->getNode(), it->first.getChannelsLabel(), renderMappedRectToRender, timeRecorder->getTimeSinceCreation() );
                    }
                }

                return eRenderingFunctorRetOK;
            } // if (renderOk == eRenderRoIRetCodeAborted) {
        }  //  if (!identityInput) {
    } // if (identity) {

    tls->currentRenderArgs.outputPlanes = planes.planes;
    for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = tls->currentRenderArgs.outputPlanes.begin(); it != tls->currentRenderArgs.outputPlanes.end(); ++it) {
        /*
         * When using the cache, allocate a local temporary buffer onto which the plug-in will render, and then safely
         * copy this buffer to the shared (among threads) image.
         * This is also needed if the plug-in does not support the number of components of the renderMappedImage
         */
        ImagePlaneDesc prefComp;
        if (multiPlanar) {
            prefComp = _publicInterface->getNode()->findClosestSupportedComponents( -1, it->second.renderMappedImage->getComponents() );
        } else {
            prefComp = outputClipPrefsComps;
        }

        if ( ( it->second.renderMappedImage->usesBitMap() || ( prefComp != it->second.renderMappedImage->getComponents() ) ||
               ( outputClipPrefDepth != it->second.renderMappedImage->getBitDepth() ) ) && !_publicInterface->isPaintingOverItselfEnabled() ) {
            it->second.tmpImage = std::make_shared<Image>(prefComp,
                                                            it->second.renderMappedImage->getRoD(),
                                                            actionArgs.roi,
                                                            it->second.renderMappedImage->getMipmapLevel(),
                                                            it->second.renderMappedImage->getPixelAspectRatio(),
                                                            outputClipPrefDepth,
                                                            it->second.renderMappedImage->getPremultiplication(),
                                                            it->second.renderMappedImage->getFieldingOrder(),
                                                 false); //< no bitmap
        } else {
            it->second.tmpImage = it->second.renderMappedImage;
        }
        tmpPlanes.push_back( std::make_pair(it->second.renderMappedImage->getComponents(), it->second.tmpImage) );
    }


    /// Render in the temporary image


    actionArgs.time = time;
    actionArgs.view = view;
    actionArgs.isSequentialRender = isSequentialRender;
    actionArgs.isRenderResponseToUserInteraction = isRenderResponseToUserInteraction;
    actionArgs.inputImages = tls->currentRenderArgs.inputImages;

    std::list<std::list<std::pair<ImagePlaneDesc, ImagePtr> > > planesLists;
    if (!multiPlanar) {
        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::iterator it = tmpPlanes.begin(); it != tmpPlanes.end(); ++it) {
            std::list<std::pair<ImagePlaneDesc, ImagePtr> > tmp;
            tmp.push_back(*it);
            planesLists.push_back(tmp);
        }
    } else {
        planesLists.push_back(tmpPlanes);
    }

    bool renderAborted = false;
    std::map<ImagePlaneDesc, EffectInstance::PlaneToRender> outputPlanes;
    for (std::list<std::list<std::pair<ImagePlaneDesc, ImagePtr> > >::iterator it = planesLists.begin(); it != planesLists.end(); ++it) {
        if (!multiPlanar) {
            assert( !it->empty() );
            tls->currentRenderArgs.outputPlaneBeingRendered = it->front().first;
        }
        actionArgs.outputPlanes = *it;

        if (planes.useOpenGL) {
            // Effects that render several planes at once are not supported by the OpenGL render suite: the "main"
            // output plane is the render target (OfxEffectInstance::render(), OpenGLRenderScope::setOutput())
            assert(actionArgs.outputPlanes.size() == 1);
            actionArgs.glContextData = planes.glContextData;
        }

        StatusEnum st;
        {
            // The plug-in may fetch images that were not pre-rendered, which renders them now (on this
            // thread, possibly a thread of the pool that renders the tiles). The guard keeps a "too
            // deep" failure of these renders (#1440) until it is checked below: otherwise the outermost
            // guard of a pool thread would reset it first.
            GraphDepthGuard depthGuard(eGraphTraversalRender, _publicInterface);
            if ( depthGuard.isTooDeep() ) {
                st = eStatusFailed;
            } else {
                st = _publicInterface->render_public(actionArgs);
                if ( (st == eStatusOK) && GraphDepthGuard::hasFailed() ) {
                    // An image the plug-in fetched could not be rendered because the graph is too
                    // deep: the result is wrong, don't mark it as rendered in the cache.
                    st = eStatusFailed;
                } else if ( planes.useGPU && tls->currentRenderArgs.gpuInputFailed ) {
                    // An input could not be given to the GPU API (OpenGL: a texture, #1945; the buffer APIs: GPURenderSession::failed()). The plug-in should have returned
                    // kOfxStatErrMemory ("The plug-in should abort the GL render and return kOfxStatErrMemory,
                    // after which the host can decide to retry the operation with CPU based processing",
                    // ofxGPURender.h, clipLoadTexture), but it may have rendered without that input (e.g. a
                    // black frame): render the frame again without OpenGL, whatever it returned.
                    st = eStatusOutOfMemory;
                }
            }
        }

        renderAborted = _publicInterface->aborted();

        /*
         * Since new planes can have been allocated on the fly by allocateImagePlaneAndSetInThreadLocalStorage(), refresh
         * the planes map from the thread-local storage once the render action is finished
         */
        if ( it == planesLists.begin() ) {
            outputPlanes = tls->currentRenderArgs.outputPlanes;
            assert( !outputPlanes.empty() );
        }

        if ( (st != eStatusOK) || renderAborted ) {
#if NATRON_ENABLE_TRIMAP
            //if ( frameArgs->isCurrentFrameRenderNotAbortable() ) {
                /*
                   At this point, another thread might have already gotten this image from the cache and could end-up
                   using it while it has still pixels marked to PIXEL_UNAVAILABLE, hence clear the bitmap
                 */
                for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::const_iterator it = outputPlanes.begin(); it != outputPlanes.end(); ++it) {
                    it->second.renderMappedImage->clearBitmap(renderMappedRectToRender);
                }
            //}
#endif
            switch (st) {
            case eStatusFailed:

                return eRenderingFunctorRetFailed;
            case eStatusOutOfMemory:

                return eRenderingFunctorRetOutOfGPUMemory;
            case eStatusOK:
            default:

                return eRenderingFunctorRetAborted;
            }
        } // if (st != eStatusOK || renderAborted) {
    } // for (std::list<std::list<std::pair<ImagePlaneDesc,ImagePtr> > >::iterator it = planesLists.begin(); it != planesLists.end(); ++it)

    assert(!renderAborted);

    // (what needs the inputs in RAM here: stepInRAMAfterRender(), to be changed with it)
    bool unPremultIfNeeded = planes.outputPremult == eImagePremultiplicationPremultiplied;
    bool useMaskMix = _publicInterface->isHostMaskingEnabled() || _publicInterface->isHostMixingEnabled();
    double mix = useMaskMix ? _publicInterface->getNode()->getHostMixingValue(time, view) : 1.;
    bool doMask = useMaskMix ? _publicInterface->getNode()->isMaskEnabled(_publicInterface->getNInputs() - 1) : false;

    //Check for NaNs, copy to output image and mark for rendered
    for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::const_iterator it = outputPlanes.begin(); it != outputPlanes.end(); ++it) {
        if ( !it->second.tmpImage->isRAMValid() ) {
            // the next node reads it on the GPU (GPUChain.h): renderRoI() checked that nothing below is needed, but the NaNs,
            // which are converted if the image is copied to RAM (OpenGLFrameLease::ensureRAM())
            if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
                frameArgs->stats->addRenderInfosForNode( _publicInterface->getNode(),  NodePtr(), it->first.getChannelsLabel(), renderMappedRectToRender, timeRecorder->getTimeSinceCreation() );
            }
            continue;
        }
        bool unPremultRequired = unPremultIfNeeded && it->second.tmpImage->getComponentsCount() == 4 && it->second.renderMappedImage->getComponentsCount() == 3;

        if (frameArgs->doNansHandling) {
            _publicInterface->convertNaNs(it->second.tmpImage, actionArgs.roi);
        }
        if (it->second.isAllocatedOnTheFly) {
            ///Plane allocated on the fly only have a temp image if using the cache and it is defined over the render window only
            if (it->second.tmpImage != it->second.renderMappedImage) {
                // We cannot be rendering using OpenGL in this case
                assert(!planes.useOpenGL);

                assert(it->second.tmpImage->getBounds() == actionArgs.roi);

                if ( ( it->second.renderMappedImage->getComponents() != it->second.tmpImage->getComponents() ) ||
                     ( it->second.renderMappedImage->getBitDepth() != it->second.tmpImage->getBitDepth() ) ) {
                    it->second.tmpImage->convertToFormat( it->second.tmpImage->getBounds(),
                                                          _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.tmpImage->getBitDepth() ),
                                                          _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.renderMappedImage->getBitDepth() ),
                                                          -1, false, unPremultRequired, _publicInterface->getAlphaToColorOfRender(), it->second.renderMappedImage.get() );
                } else {
                    it->second.renderMappedImage->pasteFrom(*(it->second.tmpImage), it->second.tmpImage->getBounds(), false);
                }
            }
        } else {
            if (renderFullScaleThenDownscale) {
                // We cannot be rendering using OpenGL in this case
                assert(!planes.useOpenGL);

                ///copy the rectangle rendered in the full scale image to the downscaled output
                assert(mipmapLevel != 0);

                assert(it->second.fullscaleImage != it->second.downscaleImage && it->second.renderMappedImage == it->second.fullscaleImage);

                ImagePtr mappedOriginalInputImage = originalInputImage;

                if ( originalInputImage && (originalInputImage->getMipmapLevel() != 0) ) {
                    bool mustCopyUnprocessedChannels = it->second.tmpImage->canCallCopyUnProcessedChannels(processChannels);
                    if (mustCopyUnprocessedChannels || useMaskMix) {
                        ///there is some processing to be done by copyUnProcessedChannels or applyMaskMix
                        ///but originalInputImage is not in the correct mipmapLevel, upscale it
                        assert(originalInputImage->getMipmapLevel() > it->second.tmpImage->getMipmapLevel() &&
                               originalInputImage->getMipmapLevel() == mipmapLevel);
                        ImagePtr tmp = std::make_shared<Image>(it->second.tmpImage->getComponents(),
                                                it->second.tmpImage->getRoD(),
                                                renderMappedRectToRender,
                                                0,
                                                it->second.tmpImage->getPixelAspectRatio(),
                                                it->second.tmpImage->getBitDepth(),
                                                it->second.tmpImage->getPremultiplication(),
                                                it->second.tmpImage->getFieldingOrder(),
                                                false);
                        // upscaleMipmap only writes the part of tmp covered by originalInputImage and by its RoD
                        // at full scale, which may start or end inside an upscaled pixel (an odd or fractional
                        // RoD, #2199), and copyUnProcessedChannels and applyMaskMix read all of renderMappedRectToRender.
                        tmp->fillZero(renderMappedRectToRender);
                        originalInputImage->upscaleMipmap( downscaledRectToRender, originalInputImage->getMipmapLevel(), 0, tmp.get() );
                        mappedOriginalInputImage = tmp;
                    }
                }

                if (mappedOriginalInputImage) {
                    it->second.tmpImage->copyUnProcessedChannels(renderMappedRectToRender, planes.outputPremult, originalImagePremultiplication, processChannels, mappedOriginalInputImage, true, _publicInterface->getAlphaToColorOfRender() );
                }
                if (useMaskMix) {
                    // without an original image, the mix is with transparent black
                    it->second.tmpImage->applyMaskMix(renderMappedRectToRender, maskImage.get(), mappedOriginalInputImage.get(), doMask, false, mix);
                }
                if ( ( it->second.fullscaleImage->getComponents() != it->second.tmpImage->getComponents() ) ||
                     ( it->second.fullscaleImage->getBitDepth() != it->second.tmpImage->getBitDepth() ) ) {
                    /*
                     * BitDepth/Components conversion required as well as downscaling, do conversion to a tmp buffer
                     */
                    // full-scale pixels (renderMappedRectToRender), so mipmap level 0: downscaleMipmap() uses it
                    ImagePtr tmp = std::make_shared<Image>(it->second.fullscaleImage->getComponents(),
                                                             it->second.tmpImage->getRoD(),
                                                             renderMappedRectToRender,
                                                             0,
                                                             it->second.tmpImage->getPixelAspectRatio(),
                                                             it->second.fullscaleImage->getBitDepth(),
                                                             it->second.fullscaleImage->getPremultiplication(),
                                                             it->second.fullscaleImage->getFieldingOrder(),
                                                             false);

                    it->second.tmpImage->convertToFormat( renderMappedRectToRender,
                                                          _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.tmpImage->getBitDepth() ),
                                                          _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.fullscaleImage->getBitDepth() ),
                                                          -1, false, unPremultRequired, _publicInterface->getAlphaToColorOfRender(), tmp.get() );
                    tmp->downscaleMipmap( it->second.tmpImage->getRoD(),
                                          renderMappedRectToRender, 0, mipmapLevel, false, it->second.downscaleImage.get() );
                    it->second.fullscaleImage->pasteFrom(*tmp, renderMappedRectToRender, false);
                } else {
                    /*
                     *  Downscaling required only
                     */
                    it->second.tmpImage->downscaleMipmap( it->second.tmpImage->getRoD(),
                                                          actionArgs.roi, 0, mipmapLevel, false, it->second.downscaleImage.get() );
                    if (it->second.tmpImage != it->second.fullscaleImage) {
                        it->second.fullscaleImage->pasteFrom(*(it->second.tmpImage), renderMappedRectToRender, false);
                    }
                }


            } else { // if (renderFullScaleThenDownscale) {
                ///Copy the rectangle rendered in the downscaled image
                if (it->second.tmpImage != it->second.downscaleImage) {
                    // We cannot be rendering using OpenGL in this case
                    assert(!planes.useOpenGL);

                    if ( ( it->second.downscaleImage->getComponents() != it->second.tmpImage->getComponents() ) ||
                         ( it->second.downscaleImage->getBitDepth() != it->second.tmpImage->getBitDepth() ) ) {
                        /*
                         * BitDepth/Components conversion required
                         */


                        it->second.tmpImage->convertToFormat( it->second.tmpImage->getBounds(),
                                                              _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.tmpImage->getBitDepth() ),
                                                              _publicInterface->getApp()->getDefaultColorSpaceForBitDepth( it->second.downscaleImage->getBitDepth() ),
                                                              -1, false, unPremultRequired, _publicInterface->getAlphaToColorOfRender(), it->second.downscaleImage.get() );
                    } else {
                        /*
                         * No conversion required, copy to output
                         */

                        it->second.downscaleImage->pasteFrom(*(it->second.tmpImage), it->second.downscaleImage->getBounds(), false);
                    }
                }

                it->second.downscaleImage->copyUnProcessedChannels(actionArgs.roi, planes.outputPremult, originalImagePremultiplication, processChannels, originalInputImage, true, _publicInterface->getAlphaToColorOfRender() );
                if (useMaskMix) {
                    it->second.downscaleImage->applyMaskMix(actionArgs.roi, maskImage.get(), originalInputImage.get(), doMask, false, mix);
                }
            } // if (renderFullScaleThenDownscale) {
        } // if (it->second.isAllocatedOnTheFly) {

        if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
            frameArgs->stats->addRenderInfosForNode( _publicInterface->getNode(),  NodePtr(), it->first.getChannelsLabel(), renderMappedRectToRender, timeRecorder->getTimeSinceCreation() );
        }
    } // for (std::map<ImagePlaneDesc,PlaneToRender>::const_iterator it = outputPlanes.begin(); it != outputPlanes.end(); ++it) {


    return eRenderingFunctorRetOK;
} // tiledRenderingFunctor

ImagePtr
EffectInstance::allocateImagePlaneAndSetInThreadLocalStorage(const ImagePlaneDesc & plane)
{
    /*
     * The idea here is that we may have asked the plug-in to render say motion.forward, but it can only render both fotward
     * and backward at a time.
     * So it needs to allocate motion.backward and store it in the cache for efficiency.
     * Note that when calling this, the plug-in is already in the render action, hence in case of Host frame threading,
     * this function will be called as many times as there were thread used by the host frame threading.
     * For all other planes, there was a local temporary image, shared among all threads for the calls to render.
     * Since we may be in a thread of the host frame threading, only allocate a temporary image of the size of the rectangle
     * to render and mark that we're a plane allocated on the fly so that the tiledRenderingFunctor can know this is a plane
     * to handle specifically.
     */
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls || !tls->currentRenderArgs.validArgs) {
        return ImagePtr();
    }

    assert( !tls->currentRenderArgs.outputPlanes.empty() );

    const EffectInstance::PlaneToRender & firstPlane = tls->currentRenderArgs.outputPlanes.begin()->second;
    bool useCache = firstPlane.fullscaleImage->usesBitMap() || firstPlane.downscaleImage->usesBitMap();
    if ( getNode()->getPluginID().rfind("uk.co.thefoundry.furnace", 0) != std::string::npos ) {
        //Furnace plug-ins are bugged and do not render properly both planes, just wipe the image.
        useCache = false;
    }
    const ImagePtr & img = firstPlane.fullscaleImage->usesBitMap() ? firstPlane.fullscaleImage : firstPlane.downscaleImage;
    ImageParamsPtr params = img->getParams();
    EffectInstance::PlaneToRender p;
    bool ok = allocateImagePlane(img->getKey(),
                                 tls->currentRenderArgs.rod,
                                 tls->currentRenderArgs.renderWindowPixel,
                                 tls->currentRenderArgs.renderWindowPixel,
                                 false /*isProjectFormat*/,
                                 plane,
                                 img->getBitDepth(),
                                 img->getPremultiplication(),
                                 img->getFieldingOrder(),
                                 img->getPixelAspectRatio(),
                                 img->getMipmapLevel(),
                                 false,
                                 img->getParams()->getStorageInfo().mode,
                                 useCache,
                                 &p.fullscaleImage,
                                 &p.downscaleImage);
    if (!ok) {
        return ImagePtr();
    } else {
        p.renderMappedImage = p.downscaleImage;
        p.isAllocatedOnTheFly = true;

        /*
         * Allocate a temporary image for rendering only if using cache
         */
        if (useCache) {
            p.tmpImage = std::make_shared<Image>(p.renderMappedImage->getComponents(),
                                                   p.renderMappedImage->getRoD(),
                                                   tls->currentRenderArgs.renderWindowPixel,
                                                   p.renderMappedImage->getMipmapLevel(),
                                                   p.renderMappedImage->getPixelAspectRatio(),
                                                   p.renderMappedImage->getBitDepth(),
                                                   p.renderMappedImage->getPremultiplication(),
                                                   p.renderMappedImage->getFieldingOrder(),
                                                   false /*useBitmap*/,
                                                   img->getParams()->getStorageInfo().mode);
        } else {
            p.tmpImage = p.renderMappedImage;
        }
        tls->currentRenderArgs.outputPlanes.insert( std::make_pair(plane, p) );

        return p.downscaleImage;
    }
} // allocateImagePlaneAndSetInThreadLocalStorage

void
EffectInstance::openImageFileKnob()
{
    const std::vector<KnobIPtr> & knobs = getKnobs();

    for (U32 i = 0; i < knobs.size(); ++i) {
        if ( knobs[i]->typeName() == KnobFile::typeNameStatic() ) {
            KnobFilePtr fk = std::dynamic_pointer_cast<KnobFile>(knobs[i]);
            assert(fk);
            if ( fk->isInputImageFile() ) {
                std::string file = fk->getValue();
                if ( file.empty() ) {
                    fk->open_file();
                }
                break;
            }
        } else if ( knobs[i]->typeName() == KnobOutputFile::typeNameStatic() ) {
            KnobOutputFilePtr fk = std::dynamic_pointer_cast<KnobOutputFile>(knobs[i]);
            assert(fk);
            if ( fk->isOutputImageFile() ) {
                std::string file = fk->getValue();
                if ( file.empty() ) {
                    fk->open_file();
                }
                break;
            }
        }
    }
}

void
EffectInstance::onSignificantEvaluateAboutToBeCalled(KnobI* knob,
                                                     bool marksProjectModified,
                                                     bool hasNewValues)
{
    //We changed, abort any ongoing current render to refresh them with a newer version (not the renders to disk: their
    //next frames use the new value)
    abortAnyEvaluationForValueChange();

    NodePtr node = getNode();
    if ( !node->isNodeCreated() ) {
        return;
    }

    bool isMT = QThread::currentThread() == qApp->thread();

    if ( isMT && ( !knob || knob->getEvaluateOnChange() ) && marksProjectModified ) {
        getApp()->triggerAutoSave();
    }
    if (isMT && hasNewValues) {
        // before the plug-in is told of the change: a message that it sets then stays
        node->clearErrorOfRenderToDisk(false);
    }


    if (isMT) {
        node->refreshIdentityState();

        //Increments the knobs age following a change
        node->incrementKnobsAge();
    }
}

void
EffectInstance::evaluate(bool isSignificant,
                         bool refreshMetadatas)
{
    NodePtr node = getNode();

    if ( refreshMetadatas && node->isNodeCreated() ) {
        refreshMetadata_public(true);
    }

    /*
       We always have to trigger a render because this might be a tree not connected via a link to the knob who changed
       but just an expression

       if (reason == eValueChangedReasonSlaveRefresh) {
        //do not trigger a render, the master will do it already
        return;
       }*/


    double time = getCurrentTime();
    std::list<ViewerInstance* > viewers = node->getConnectedViewers();
    // not before the end of an overlay drag, if the user prefers: the viewers only redraw their overlays until then
    const bool mustRender = isSignificant && !getApp()->holdRenders(node);
    for (std::list<ViewerInstance* >::iterator it = viewers.begin();
         it != viewers.end();
         ++it) {
        if (mustRender) {
            (*it)->renderCurrentFrame(true);
        } else {
            (*it)->redrawViewer();
        }
    }
    if (mustRender) {
        node->refreshPreviewsRecursivelyDownstream(time);
    }
} // evaluate

bool
EffectInstance::message(MessageTypeEnum type,
                        const std::string & content) const
{
    NodePtr node = getNode();
    assert(node);
    return node ? node->message(type, content) : false;
}

StandardButtonEnum
EffectInstance::question(const std::string & content) const
{
    NodePtr node = getNode();
    assert(node);
    return node ? node->question(content) : eStandardButtonNoButton;
}

void
EffectInstance::setPersistentMessage(MessageTypeEnum type,
                                     const std::string & content)
{
    NodePtr node = getNode();
    assert(node);
    if (node) {
        node->setPersistentMessage(type, content);
    }
}

bool
EffectInstance::hasPersistentMessage()
{
    NodePtr node = getNode();
    assert(node);
    return node ? node->hasPersistentMessage() : false;
}

void
EffectInstance::clearPersistentMessage(bool recurse)
{
    NodePtr node = getNode();
    assert(node);
    if (node) {
        // The clear must reach the node whose message hasPersistentMessage() reads (the Read or Write node of a
        // decoder or encoder). Another thread may set a message as soon as it is cleared (a plug-in clears its
        // message in kOfxActionInstanceChanged while one of its renders sets one): only the messages set before the
        // clear must be gone.
        const U64 stamp = Node::nextPersistentMessageStamp();
        node->clearPersistentMessage(recurse);
        assert( !node->hasPersistentMessageSetBefore(stamp) );
    }
}

int
EffectInstance::getInputNumber(const EffectInstance* inputEffect) const
{
    for (int i = 0; i < getNInputs(); ++i) {
        if (getInput(i).get() == inputEffect) {
            return i;
        }
    }

    return -1;
}

static bool isWriterPulledByAnotherRender(const EffectInstance& writer);

/**
 * @brief Does this effect supports rendering at a different scale than 1 ?
 * There is no OFX property for this purpose. The only solution found for OFX is that if a isIdentity
 * with renderscale != 1 fails, the host retries with renderscale = 1 (and upscaled images).
 * If the renderScale support was not set, this throws an exception.
 **/
bool
EffectInstance::supportsRenderScale() const
{
    // the rule of supportsRenderScaleMaybe(), below, for a writer pulled by another render
    if ( isWriter() && isWriterPulledByAnotherRender(*this) ) {
        return false;
    }
    if (_imp->supportsRenderScale == eSupportsMaybe) {
        qDebug() << "EffectInstance::supportsRenderScale should be set before calling supportsRenderScale(), or use supportsRenderScaleMaybe() instead";
        throw std::runtime_error("supportsRenderScale not set");
    }

    return _imp->supportsRenderScale == eSupportsYes;
}

EffectInstance::SupportsEnum
EffectInstance::supportsRenderScaleMaybe() const
{
    // A writer renders at a render scale only in its own render to disk, at the scale of its RenderWork (App.render(),
    // NatronRenderer --render-scale, the restart of such a task): any other render that pulls it (a Viewer in proxy
    // mode or zoomed out, a preview, a node downstream) calls its actions at scale 1, as for a writer that doesn't
    // support render scale, so that its files are never written at a scale that the user didn't ask for. (The probe of
    // the support, when the writer is made or its inputs change, calls its region of definition at 1/2, which writes
    // nothing.) supportsRenderScale() follows the same rule.
    if ( isWriter() && isWriterPulledByAnotherRender(*this) ) {
        return eSupportsNo;
    }

    QMutexLocker l(&_imp->supportsRenderScaleMutex);

    return _imp->supportsRenderScale;
}

/// should be set during effect initialization, but may also be set by the first getRegionOfDefinition that succeeds
void
EffectInstance::setSupportsRenderScaleMaybe(EffectInstance::SupportsEnum s) const
{
    {
        QMutexLocker l(&_imp->supportsRenderScaleMutex);

        _imp->supportsRenderScale = s;
    }
    NodePtr node = getNode();

    if (node) {
        node->onSetSupportRenderScaleMaybeSet( (int)s );
    }
}

void
EffectInstance::setOutputFilesForWriter(const std::string & pattern)
{
    if ( !isWriter() ) {
        return;
    }

    const KnobsVec & knobs = getKnobs();
    for (U32 i = 0; i < knobs.size(); ++i) {
        if ( knobs[i]->typeName() == KnobOutputFile::typeNameStatic() ) {
            KnobOutputFilePtr fk = std::dynamic_pointer_cast<KnobOutputFile>(knobs[i]);
            assert(fk);
            if ( fk->isOutputImageFile() ) {
                fk->setValue(pattern);
                break;
            }
        }
    }
}

PluginMemoryPtr
EffectInstance::newMemoryInstance(size_t nBytes)
{
    PluginMemoryPtr ret = std::make_shared<PluginMemory>( shared_from_this() ); //< hack to get "this" as a shared ptr

    addPluginMemoryPointer(ret);
    bool wasntLocked = ret->alloc(nBytes);

    assert(wasntLocked);
    Q_UNUSED(wasntLocked);

    return ret;
}

void
EffectInstance::addPluginMemoryPointer(const PluginMemoryPtr& mem)
{
    QMutexLocker l(&_imp->pluginMemoryChunksMutex);

    _imp->pluginMemoryChunks.push_back(mem);
}

void
EffectInstance::removePluginMemoryPointer(const PluginMemory* mem)
{
    std::list<PluginMemoryPtr> safeCopy;

    {
        QMutexLocker l(&_imp->pluginMemoryChunksMutex);
        // make a copy of the list so that elements don't get deleted while the mutex is held

        for (std::list<PluginMemoryWPtr>::iterator it = _imp->pluginMemoryChunks.begin(); it != _imp->pluginMemoryChunks.end(); ++it) {
            PluginMemoryPtr p = it->lock();
            if (!p) {
                continue;
            }
            safeCopy.push_back(p);
            if (p.get() == mem) {
                _imp->pluginMemoryChunks.erase(it);

                return;
            }
        }
    }
}

void
EffectInstance::registerPluginMemory(size_t nBytes)
{
    getNode()->registerPluginMemory(nBytes);
}

void
EffectInstance::unregisterPluginMemory(size_t nBytes)
{
    getNode()->unregisterPluginMemory(nBytes);
}

void
EffectInstance::onAllKnobsSlaved(bool isSlave,
                                 KnobHolder* master)
{
    getNode()->onAllKnobsSlaved(isSlave, master);
}

void
EffectInstance::onKnobSlaved(const KnobIPtr& slave,
                             const KnobIPtr& master,
                             int dimension,
                             bool isSlave)
{
    // the node may be gone while its effect is destroyed, when a Roto item or a track that its parameters read goes
    // with it (KnobHelper::removeDependenciesOfListeners())
    const NodePtr node = getNode();
    if (node) {
        node->onKnobSlaved(slave, master, dimension, isSlave);
    }
}

void
EffectInstance::setCurrentViewportForOverlays_public(OverlaySupport* viewport)
{
    assert( QThread::currentThread() == qApp->thread() );
    getNode()->setCurrentViewportForHostOverlays(viewport);
    _imp->overlaysViewport = viewport;
    setCurrentViewportForOverlays(viewport);
}

OverlaySupport*
EffectInstance::getCurrentViewportForOverlays() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->overlaysViewport;
}

void
EffectInstance::forgetViewportForOverlays(OverlaySupport* viewport)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( viewport && (_imp->overlaysViewport == viewport) ) {
        // also the OFX interact's and the host overlay's, which are set with it
        setCurrentViewportForOverlays_public(NULL);
    }
}

void
EffectInstance::setDoingInteractAction(bool doing)
{
    _imp->setDuringInteractAction(doing);
}

namespace {
// Sets the "during interact action" flag of an effect while one of its overlay actions runs, and gives it back its
// previous value when the action ends, also if it throws (#1621): an action nested in another one (a draw while a pen-up
// serves the events, RotoContext::evaluateNeatStrokeRender()) leaves the flag set for the rest of the outer one
class DuringInteractActionSetter
{
public:
    explicit DuringInteractActionSetter(EffectInstance* effect)
        : _effect(effect)
        , _previous( effect->isDoingInteractAction() )
    {
        _effect->setDoingInteractAction(true);
    }

    ~DuringInteractActionSetter()
    {
        _effect->setDoingInteractAction(_previous);
    }

    DuringInteractActionSetter(const DuringInteractActionSetter&) = delete;
    DuringInteractActionSetter& operator=(const DuringInteractActionSetter&) = delete;

private:
    EffectInstance* const _effect;
    const bool _previous;
};
} // anonymous namespace

void
EffectInstance::drawOverlay_public(double time,
                                   const RenderScale & renderScale,
                                   ViewIdx view)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay() && !getNode()->hasHostOverlay() ) {
        return;
    }

    RECURSIVE_ACTION();

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    DuringInteractActionSetter duringInteractAction(this);
    bool drawHostOverlay = shouldDrawHostOverlay();
    drawOverlay(time, actualScale, view);
    if (drawHostOverlay) {
        getNode()->drawHostOverlay(time, actualScale, view);
    }
}

bool
EffectInstance::onOverlayPenDown_public(double time,
                                        const RenderScale & renderScale,
                                        ViewIdx view,
                                        const QPointF & viewportPos,
                                        const QPointF & pos,
                                        double pressure,
                                        double timestamp,
                                        PenType pen,
                                        KeyboardModifiers modifiers)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        bool drawHostOverlay = shouldDrawHostOverlay();
        if (!shouldPreferPluginOverlayOverHostOverlay()) {
            ret = drawHostOverlay ? getNode()->onOverlayPenDownDefault(time, actualScale, view, viewportPos, pos, pressure) : false;
            if (!ret) {
                ret |= onOverlayPenDown(time, actualScale, view, viewportPos, pos, pressure, timestamp, pen, modifiers);
            }
        } else {
            ret = onOverlayPenDown(time, actualScale, view, viewportPos, pos, pressure, timestamp, pen, modifiers);
            if (!ret && drawHostOverlay) {
                ret |= getNode()->onOverlayPenDownDefault(time, actualScale, view, viewportPos, pos, pressure);
            }
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayPenDoubleClicked_public(double time,
                                                 const RenderScale & renderScale,
                                                 ViewIdx view,
                                                 const QPointF & viewportPos,
                                                 const QPointF & pos)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        bool drawHostOverlay = shouldDrawHostOverlay();
        if (!shouldPreferPluginOverlayOverHostOverlay()) {
            ret = drawHostOverlay ? getNode()->onOverlayPenDoubleClickedDefault(time, actualScale, view, viewportPos, pos) : false;
            if (!ret) {
                ret |= onOverlayPenDoubleClicked(time, actualScale, view, viewportPos, pos);
            }
        } else {
            ret = onOverlayPenDoubleClicked(time, actualScale, view, viewportPos, pos);
            if (!ret && drawHostOverlay) {
                ret |= getNode()->onOverlayPenDoubleClickedDefault(time, actualScale, view, viewportPos, pos);
            }
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayPenMotion_public(double time,
                                          const RenderScale & renderScale,
                                          ViewIdx view,
                                          const QPointF & viewportPos,
                                          const QPointF & pos,
                                          double pressure,
                                          double timestamp,
                                          KeyboardModifiers modifiers)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }


    NON_RECURSIVE_ACTION();
    DuringInteractActionSetter duringInteractAction(this);
    bool ret;
    bool drawHostOverlay = shouldDrawHostOverlay();
    if (!shouldPreferPluginOverlayOverHostOverlay()) {
        ret = drawHostOverlay ? getNode()->onOverlayPenMotionDefault(time, actualScale, view, viewportPos, pos, pressure) : false;
        if (!ret) {
            ret |= onOverlayPenMotion(time, actualScale, view, viewportPos, pos, pressure, timestamp, modifiers);
        }
    } else {
        ret = onOverlayPenMotion(time, actualScale, view, viewportPos, pos, pressure, timestamp, modifiers);
        if (!ret && drawHostOverlay) {
            ret |= getNode()->onOverlayPenMotionDefault(time, actualScale, view, viewportPos, pos, pressure);
        }
    }

    //Don't check if render is needed on pen motion, wait for the pen up

    //checkIfRenderNeeded();
    return ret;
}

bool
EffectInstance::onOverlayPenUp_public(double time,
                                      const RenderScale & renderScale,
                                      ViewIdx view,
                                      const QPointF & viewportPos,
                                      const QPointF & pos,
                                      double pressure,
                                      double timestamp,
                                      KeyboardModifiers modifiers)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        bool drawHostOverlay = shouldDrawHostOverlay();
        if (!shouldPreferPluginOverlayOverHostOverlay()) {
            ret = drawHostOverlay ? getNode()->onOverlayPenUpDefault(time, actualScale, view, viewportPos, pos, pressure) : false;
            if (!ret) {
                ret |= onOverlayPenUp(time, actualScale, view, viewportPos, pos, pressure, timestamp, modifiers);
            }
        } else {
            ret = onOverlayPenUp(time, actualScale, view, viewportPos, pos, pressure, timestamp, modifiers);
            if (!ret && drawHostOverlay) {
                ret |= getNode()->onOverlayPenUpDefault(time, actualScale, view, viewportPos, pos, pressure);
            }
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayKeyDown_public(double time,
                                        const RenderScale & renderScale,
                                        ViewIdx view,
                                        Key key,
                                        KeyboardModifiers modifiers,
                                        const QString& keyText)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }


    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        ret = onOverlayKeyDown(time, actualScale, view, key, modifiers, keyText);
        if (!ret && shouldDrawHostOverlay()) {
            ret |= getNode()->onOverlayKeyDownDefault(time, actualScale, view, key, modifiers);
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayKeyUp_public(double time,
                                      const RenderScale & renderScale,
                                      ViewIdx view,
                                      Key key,
                                      KeyboardModifiers modifiers,
                                      const QString& keyText)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    bool ret;
    {
        NON_RECURSIVE_ACTION();

        DuringInteractActionSetter duringInteractAction(this);
        ret = onOverlayKeyUp(time, actualScale, view, key, modifiers, keyText);
        if (!ret && shouldDrawHostOverlay()) {
            ret |= getNode()->onOverlayKeyUpDefault(time, actualScale, view, key, modifiers);
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayKeyRepeat_public(double time,
                                          const RenderScale & renderScale,
                                          ViewIdx view,
                                          Key key,
                                          KeyboardModifiers modifiers,
                                          const QString& keyText)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay()  && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        ret = onOverlayKeyRepeat(time, actualScale, view, key, modifiers, keyText);
        if (!ret && shouldDrawHostOverlay()) {
            ret |= getNode()->onOverlayKeyRepeatDefault(time, actualScale, view, key, modifiers);
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayFocusGained_public(double time,
                                            const RenderScale & renderScale,
                                            ViewIdx view)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay() && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }

    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        ret = onOverlayFocusGained(time, actualScale, view);
        if (shouldDrawHostOverlay()) {
            ret |= getNode()->onOverlayFocusGainedDefault(time, actualScale, view);
        }
    }
    checkIfRenderNeeded();

    return ret;
}

bool
EffectInstance::onOverlayFocusLost_public(double time,
                                          const RenderScale & renderScale,
                                          ViewIdx view)
{
    ///cannot be run in another thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !hasOverlay() && !getNode()->hasHostOverlay() ) {
        return false;
    }

    RenderScale actualScale;
    if ( !canHandleRenderScaleForOverlays() ) {
        actualScale = RenderScale::identity;
    } else {
        actualScale = renderScale;
    }


    bool ret;
    {
        NON_RECURSIVE_ACTION();
        DuringInteractActionSetter duringInteractAction(this);
        ret = onOverlayFocusLost(time, actualScale, view);
        if (shouldDrawHostOverlay()) {
            ret |= getNode()->onOverlayFocusLostDefault(time, actualScale, view);
        }
    }
    checkIfRenderNeeded();

    return ret;
}

void
EffectInstance::setInteractColourPicker_public(const OfxRGBAColourD& color, bool setColor, bool hasColor)
{
    const KnobsVec& knobs = getKnobs();
    for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
        const KnobIPtr& k = *it2;
        if (!k) {
            continue;
        }
        OfxParamOverlayInteractPtr interact = k->getCustomInteract();
        if (!interact) {
            continue;
        }

        if (!interact->isColorPickerRequired()) {
            continue;
        }
        if (!hasColor) {
            interact->setHasColorPicker(false);
        } else {
            if (setColor) {
                interact->setLastColorPickerColor(color);
            }
            interact->setHasColorPicker(true);
        }

        k->redraw();
    }

    setInteractColourPicker(color, setColor, hasColor);

}

bool
EffectInstance::isDoingInteractAction() const
{
    QReadLocker l(&_imp->duringInteractActionMutex);

    return _imp->duringInteractAction;
}

StatusEnum
EffectInstance::render_public(const RenderActionArgs & args)
{
    NON_RECURSIVE_ACTION();
    REPORT_CURRENT_THREAD_ACTION( kOfxImageEffectActionRender, getNode() );

    return render(args);
}

StatusEnum
EffectInstance::getTransform_public(double time,
                                    const RenderScale & renderScale,
                                    bool draftRender,
                                    ViewIdx view,
                                    EffectInstancePtr* inputToTransform,
                                    Transform::Matrix3x3* transform,
                                    int* transformEdges)
{
    RECURSIVE_ACTION();
    //assert( getNode()->getCurrentCanTransform() ); // called in every case for overlays

    int edges = 0;
    const StatusEnum stat = getTransform(time, renderScale, draftRender, view, inputToTransform, transform, &edges);
    if (transformEdges) {
        *transformEdges = (stat == eStatusOK) ? edges : 0;
    }

    return stat;
}

// Whether the writer is rendered by a render that is not its own render to disk (its Render button,
// app.render(), NatronRenderer -w...): a render of a node or of another writer downstream, of the Viewer,
// of a preview. A render to disk is sequential, and its root is the writer (the embedded writer of a
// Write node, see DefaultRenderFrameRunnable::renderFrame()) or the Write node that contains it. Read
// from the arguments of the current render, which this thread set: false outside a render.
static bool
isWriterPulledByAnotherRender(const EffectInstance& writer)
{
    const ParallelRenderArgsPtr frameArgs = writer.getParallelRenderArgsTLS();

    if (!frameArgs) {
        return false;
    }
    const NodePtr node = writer.getNode();
    const bool isRoot = frameArgs->treeRoot && ( (frameArgs->treeRoot == node) || (frameArgs->treeRoot == node->getIOContainer()) );

    return !isRoot || !frameArgs->isSequentialRender;
}

bool
EffectInstance::isIdentity_public(bool useIdentityCache, // only set to true when calling for the whole image (not for a subrect)
                                  U64 hash,
                                  double time,
                                  const RenderScale & scale,
                                  const RectI & renderWindow,
                                  ViewIdx view,
                                  double* inputTime,
                                  ViewIdx* inputView,
                                  int* inputNb)
{
    // A writer writes its files only in its own render to disk: pulled by another render, it passes its
    // input through, as its render action does, but without writing a file (#815). This depends on the
    // current render, not on the hash: never in the identity cache.
    if ( isWriter() && isWriterPulledByAnotherRender(*this) ) {
        *inputNb = 0;
        *inputTime = time;
        *inputView = view;

        return true;
    }

    // a thumbnail render may get another answer from the plug-in (OFX kOfxImageEffectPropThumbnailRender: "turning
    // itself off in kOfxImageEffectActionIsIdentity"): not from or into the cache of the ordinary renders
    // nor the answer of an effect whose actions depend on its render args (RenderTimeHold)
    if ( useIdentityCache && ( isThumbnailRenderThreadLocal() || actionsDependOnRenderArgs() ) ) {
        useIdentityCache = false;
    }
    if (useIdentityCache) {
        double timeF = 0.;
        bool foundInCache = _imp->actionsCache->getIdentityResult(hash, time, view, inputNb, inputView, &timeF);
        if (foundInCache) {
            *inputTime = timeF;

            return *inputNb >= 0 || *inputNb == -2;
        }
    }


    ///EDIT: We now allow isIdentity to be called recursively.
    RECURSIVE_ACTION();


    bool ret = false;
    RotoDrawableItemPtr rotoItem = getNode()->getAttachedRotoItem();
    if ( ( rotoItem && !rotoItem->isActivated(time) ) || getNode()->isNodeDisabled() || !getNode()->hasAtLeastOneChannelToProcess() ) {
        ret = true;
        *inputNb = getNode()->getPreferredInput();
        *inputTime = time;
        *inputView = view;
    } else if ( appPTR->isBackground() && (dynamic_cast<DiskCacheNode*>(this) != NULL) ) {
        ret = true;
        *inputNb = 0;
        *inputTime = time;
        *inputView = view;
    } else {
        /// Don't call isIdentity if plugin is sequential only.
        if (getSequentialPreference() != eSequentialPreferenceOnlySequential) {
            try {
                *inputView = view;
                ret = isIdentity(time, scale, renderWindow, view, inputTime, inputView, inputNb);
            } catch (...) {
                throw;
            }
        }
    }
    if (!ret) {
        *inputNb = -1;
        *inputTime = time;
        *inputView = view;
    }

    if (useIdentityCache) {
        _imp->actionsCache->setIdentityResult(hash, time, view, *inputNb, *inputView, *inputTime);
    }

    return ret;
} // EffectInstance::isIdentity_public

void
EffectInstance::onInputChanged(int /*inputNo*/)
{
}

StatusEnum
EffectInstance::getRegionOfDefinitionFromCache(U64 hash,
                                               double time,
                                               const RenderScale & scale,
                                               ViewIdx view,
                                               RectD* rod,
                                               bool* isProjectFormat)
{
    unsigned int mipmapLevel = scale.toMipmapLevel();
    bool foundInCache = _imp->actionsCache->getRoDResult(hash, time, view, mipmapLevel, rod);

    if (foundInCache) {
        if (isProjectFormat) {
            *isProjectFormat = false;
        }
        if ( rod->isNull() ) {
            return eStatusFailed;
        }

        return eStatusOK;
    }

    return eStatusFailed;
}

// Without the failures of a RoDFailureScope, an effect whose RoD fails is asked again each time a node downstream asks
// for it. An OFX effect that replies default asks for the RoD of its Source twice (in HostSupport's default RoD, then
// in OfxEffectInstance::getRegionOfDefinition()), so a chain of n such effects asked the failing node 2^n times (#1834).
struct RoDFailureScope::Key
{
    const EffectInstance* effect;
    U64 hash;
    double time;
    int view;
    unsigned int mipmapLevel;

    bool operator<(const Key& other) const
    {
        return std::tie(effect, hash, time, view, mipmapLevel) <
               std::tie(other.effect, other.hash, other.time, other.view, other.mipmapLevel);
    }
};

struct RoDFailureScope::Failures
{
    std::set<Key> keys;
};

namespace {
// The outermost RoDFailureScope of this thread, null outside any scope. A plain pointer, so the thread_local needs no
// dynamic initialisation (see GraphDepthGuard).
thread_local RoDFailureScope* tOutermostRoDFailureScope = nullptr;
} // anon namespace

RoDFailureScope::RoDFailureScope()
    : _failures()
{
    if (!tOutermostRoDFailureScope) {
        tOutermostRoDFailureScope = this;
    }
}

RoDFailureScope::~RoDFailureScope()
{
    if (tOutermostRoDFailureScope == this) {
        tOutermostRoDFailureScope = nullptr;
    }
}

bool
RoDFailureScope::hasFailed(const Key& key)
{
    const RoDFailureScope* outermost = tOutermostRoDFailureScope;

    return outermost && outermost->_failures && (outermost->_failures->keys.count(key) != 0);
}

void
RoDFailureScope::setFailed(const Key& key)
{
    RoDFailureScope* outermost = tOutermostRoDFailureScope;

    assert(outermost);
    if (!outermost) {
        return;
    }
    if (!outermost->_failures) {
        outermost->_failures = std::make_unique<Failures>();
    }
    outermost->_failures->keys.insert(key);
}

StatusEnum
EffectInstance::getRegionOfDefinition_public(U64 hash,
                                             double time,
                                             const RenderScale & scale,
                                             ViewIdx view,
                                             RectD* rod,
                                             bool* isProjectFormat)
{
    if ( !isEffectCreated() ) {
        return eStatusFailed;
    }

    // The RoD of an effect usually depends on the RoD of its inputs: this recurses upstream, once per
    // node. Stop before the stack overflows (#1440).
    GraphDepthGuard depthGuard(eGraphTraversalRegionOfDefinition, this);
    if ( depthGuard.isTooDeep() ) {
        return eStatusFailed;
    }

    unsigned int mipmapLevel = scale.toMipmapLevel();
    RoDFailureScope failureScope;
    const RoDFailureScope::Key failureKey = { this, hash, time, view, mipmapLevel };
    if ( failureScope.hasFailed(failureKey) ) {
        // already failed during this request
        return eStatusFailed;
    }
    // the RoD of a thumbnail render may differ (see isIdentity_public()): neither from nor into the cache
    // (nor those of an effect whose actions depend on its render args: RenderTimeHold)
    const bool useActionsCache = !isThumbnailRenderThreadLocal() && !actionsDependOnRenderArgs();
    bool foundInCache = useActionsCache && _imp->actionsCache->getRoDResult(hash, time, view, mipmapLevel, rod);
    if (foundInCache) {
        if (isProjectFormat) {
            *isProjectFormat = false;
        }

        // only successes are cached: an empty RoD is a valid RoD (the output is black), not a failure (#1602)
        return eStatusOK;
    } else {
        ///If this is running on a render thread, attempt to find the RoD in the thread-local storage.

        if ( QThread::currentThread() != qApp->thread() ) {
            EffectTLSDataPtr tls = _imp->getTLSData();
            if (tls && tls->currentRenderArgs.validArgs) {
                *rod = tls->currentRenderArgs.rod;
                if (isProjectFormat) {
                    *isProjectFormat = false;
                }

                return eStatusOK;
            }
        }

        if ( getNode()->isNodeDisabled() ) {
            NodePtr preferredInput = getNode()->getPreferredInputNode();
            // no input, or one destroyed during the render (Node::destroyNode() on the main thread)
            EffectInstancePtr preferredEffect = preferredInput ? preferredInput->getEffectInstance() : EffectInstancePtr();
            if (!preferredEffect) {
                // the output is black (see isIdentity_public()): an empty RoD, not a failure (#1602)
                rod->clear();
                if (isProjectFormat) {
                    *isProjectFormat = false;
                }

                return eStatusOK;
            }

            return preferredEffect->getRegionOfDefinition_public(preferredEffect->getRenderHash(), time, scale, view, rod, isProjectFormat);
        }

        StatusEnum ret;
        {
            RECURSIVE_ACTION();


            ret = getRegionOfDefinition(hash, time, supportsRenderScaleMaybe() == eSupportsNo ? RenderScale::identity : scale, view, rod);

            if ( GraphDepthGuard::hasFailed() ) {
                // The RoD of an input could not be computed because the graph is too deep, so this RoD
                // is wrong: don't cache it, the graph may be made shorter.
                return eStatusFailed;
            }
            if ( (ret != eStatusOK) && (ret != eStatusReplyDefault) ) {
                // rod is not valid. Don't cache the failure: it would be taken for an empty RoD (#1602)
                if (ret == eStatusFailed) {
                    failureScope.setFailed(failureKey);
                }

                return ret;
            }

            if ( rod->isNull() ) {
                // RoD is empty, which means output is black and transparent
                if (useActionsCache) {
                    _imp->actionsCache->setRoDResult( hash, time, view, mipmapLevel, RectD() );
                }

                return ret;
            }

            assert( (ret == eStatusOK || ret == eStatusReplyDefault) && (rod->x1 <= rod->x2 && rod->y1 <= rod->y2) );
        }
        bool isProject = ifInfiniteApplyHeuristic(hash, time, scale, view, rod);
        if (isProjectFormat) {
            *isProjectFormat = isProject;
        }
        assert(rod->x1 <= rod->x2 && rod->y1 <= rod->y2);

        //if (!isDuringStrokeCreation) {
        if (useActionsCache) {
            _imp->actionsCache->setRoDResult(hash, time, view,  mipmapLevel, *rod);
        }

        //}
        return ret;
    }
} // EffectInstance::getRegionOfDefinition_public

void
EffectInstance::getRegionsOfInterest_public(double time,
                                            const RenderScale & scale,
                                            const RectD & outputRoD, //!< effect RoD in canonical coordinates
                                            const RectD & renderWindow, //!< the region to be rendered in the output image, in Canonical Coordinates
                                            ViewIdx view,
                                            RoIMap* ret)
{
    NON_RECURSIVE_ACTION();
    assert(outputRoD.x2 >= outputRoD.x1 && outputRoD.y2 >= outputRoD.y1);
    assert(renderWindow.x2 >= renderWindow.x1 && renderWindow.y2 >= renderWindow.y1);

    getRegionsOfInterest(time, scale, outputRoD, renderWindow, view, ret);
}

FramesNeededMap
EffectInstance::getFramesNeeded_public(U64 hash,
                                       double time,
                                       ViewIdx view,
                                       unsigned int mipmapLevel)
{
    NON_RECURSIVE_ACTION();
    FramesNeededMap framesNeeded;
    // the frames needed by a thumbnail render may differ (OFX kOfxImageEffectPropThumbnailRender: "disabling temporal
    // inputs"): neither from nor into the cache
    // (nor those of an effect whose actions depend on its render args: RenderTimeHold)
    const bool useActionsCache = !isThumbnailRenderThreadLocal() && !actionsDependOnRenderArgs();
    bool foundInCache = useActionsCache && _imp->actionsCache->getFramesNeededResult(hash, time, view, mipmapLevel, &framesNeeded);
    if (foundInCache) {
        return framesNeeded;
    }

    try {
        framesNeeded = getFramesNeeded(time, view);
    } catch (std::exception &e) {
        if ( isUpstreamOfRefusedGPUWait() ) {
            // not a failure of the effect: the action was refused upstream of a GPU render action, which renders again
            // without the GPU (#2701). No message, and no result to cache.
            throw;
        }
        if ( !hasPersistentMessage() ) { // plugin may already have set a message
            setPersistentMessage( eMessageTypeError, e.what() );
        }
    }

    if (useActionsCache) {
        _imp->actionsCache->setFramesNeededResult(hash, time, view, mipmapLevel, framesNeeded);
    }

    return framesNeeded;
}

void
EffectInstance::getFrameRange_public(U64 hash,
                                     double *first,
                                     double *last,
                                     bool bypasscache)
{
    double fFirst = 0., fLast = 0.;
    bool foundInCache = false;

    if (!bypasscache) {
        foundInCache = _imp->actionsCache->getTimeDomainResult(hash, &fFirst, &fLast);
    }
    if (foundInCache) {
        *first = std::floor(fFirst + 0.5);
        *last = std::floor(fLast + 0.5);
    } else {
        ///If this is running on a render thread, attempt to find the info in the thread-local storage.
        if ( QThread::currentThread() != qApp->thread() ) {
            EffectTLSDataPtr tls = _imp->getTLSData();
            if (tls && tls->currentRenderArgs.validArgs) {
                *first = tls->currentRenderArgs.firstFrame;
                *last = tls->currentRenderArgs.lastFrame;

                return;
            }
        }

        // The frame range of an effect usually depends on the frame ranges of its inputs: this recurses upstream, once
        // per node. Stop before the stack overflows (#1440), with the frame range of an effect that has no input. The
        // frame ranges computed meanwhile are not cached (ActionsCache::setTimeDomainResult()).
        GraphDepthGuard depthGuard(eGraphTraversalFrameRange, this);
        if ( depthGuard.isTooDeep() ) {
            *first = std::numeric_limits<int>::min();
            *last = std::numeric_limits<int>::max();

            return;
        }
        NON_RECURSIVE_ACTION();
        getFrameRange(first, last);
        // before the plug-in instance is set up, getFrameRange() gives the default frame range, not the effect's (#2439)
        if ( isEffectCreated() ) {
            _imp->actionsCache->setTimeDomainResult(hash, *first, *last);
        }
    }
}

StatusEnum
EffectInstance::beginSequenceRender_public(double first,
                                           double last,
                                           double step,
                                           bool interactive,
                                           const RenderScale & scale,
                                           bool isSequentialRender,
                                           bool isRenderResponseToUserInteraction,
                                           bool draftMode,
                                           ViewIdx view,
                                           bool isOpenGLRender,
                                           void* glContextData)
{
    NON_RECURSIVE_ACTION();
    REPORT_CURRENT_THREAD_ACTION( kOfxImageEffectActionBeginSequenceRender, getNode() );
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();
    assert(tls);
    ++tls->beginEndRenderCount;

    return beginSequenceRender(first, last, step, interactive, scale,
                               isSequentialRender, isRenderResponseToUserInteraction, draftMode, view, isOpenGLRender, glContextData);
}

StatusEnum
EffectInstance::endSequenceRender_public(double first,
                                         double last,
                                         double step,
                                         bool interactive,
                                         const RenderScale & scale,
                                         bool isSequentialRender,
                                         bool isRenderResponseToUserInteraction,
                                         bool draftMode,
                                         ViewIdx view,
                                         bool isOpenGLRender,
                                         void* glContextData)
{
    NON_RECURSIVE_ACTION();
    REPORT_CURRENT_THREAD_ACTION( kOfxImageEffectActionEndSequenceRender, getNode() );
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();
    assert(tls);
    --tls->beginEndRenderCount;
    assert(tls->beginEndRenderCount >= 0);

    return endSequenceRender(first, last, step, interactive, scale, isSequentialRender, isRenderResponseToUserInteraction, draftMode, view, isOpenGLRender, glContextData);
}

EffectInstancePtr
EffectInstance::getOrCreateRenderInstance(const OFX::Host::OpenGL::Context* glContext)
{
    // an instance attached to another OpenGL context would have to wait for that context (Attachment)
    const auto fits = [glContext](const EffectInstance* instance) {
        if (!glContext) {
            return true;
        }
        const OFX::Host::OpenGL::Context* attached = instance->getAttachedOpenGLContext();

        return !attached || (attached == glContext);
    };
    QMutexLocker k(&_imp->renderClonesMutex);
    if ( !_imp->isDoingInstanceSafeRender && fits(this) ) {
        // The main instance is not rendering, use it
        _imp->isDoingInstanceSafeRender = true;
        return shared_from_this();
    }
    // Ok get a clone
    for (std::list<EffectInstancePtr>::iterator it = _imp->renderClonesPool.begin(); it != _imp->renderClonesPool.end(); ++it) {
        if ( fits( it->get() ) ) {
            EffectInstancePtr ret = *it;
            _imp->renderClonesPool.erase(it);
            ret->_imp->isDoingInstanceSafeRender = true;
            refreshRenderCloneState(ret);
            return ret;
        }
    }
    // No idle instance fits: a new clone, unless there are already as many clones as contexts (then one switches,
    // waiting for its context, rather than the clones growing with each context they were used on)
    const bool enoughClones = glContext && appPTR->getGPUContextPool() &&
                              ( (int)_imp->renderClonesPool.size() >= appPTR->getGPUContextPool()->maxContexts() );
    if ( (!glContext || enoughClones) && !_imp->renderClonesPool.empty() ) {
        EffectInstancePtr ret =  _imp->renderClonesPool.front();
        _imp->renderClonesPool.pop_front();
        ret->_imp->isDoingInstanceSafeRender = true;
        refreshRenderCloneState(ret);
        return ret;
    }

    EffectInstancePtr clone = createRenderClone();
    if (!clone) {
        // We have no way but to use this node since the effect does not support render clones
        _imp->isDoingInstanceSafeRender = true;
        return shared_from_this();
    }
    clone->_imp->isDoingInstanceSafeRender = true;
    refreshRenderCloneState(clone);
    return clone;
}

void
EffectInstance::clearRenderInstances(bool deferOpenGLDetach)
{
    std::list<EffectInstancePtr> clones;
    {
        QMutexLocker k(&_imp->renderClonesMutex);
        clones.swap(_imp->renderClonesPool);
    }
    // A clone attached to an OpenGL context is detached later, by the next frame render that takes that context:
    // here (often the main thread, on a parameter change) its detach would wait for the render thread holding the
    // context (GPUContextPool::deferDetach())
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;
    if (pool && !deferOpenGLDetach && !_imp->mainInstance) {
        // the clones deferred before (a clone has none)
        pool->detachDeferredClonesOf(this);
    }
    if (pool && deferOpenGLDetach) {
        for (std::list<EffectInstancePtr>::iterator it = clones.begin(); it != clones.end(); ) {
            if ( (*it)->getAttachedOpenGLContext() ) {
                pool->deferDetach(this, *it);
                it = clones.erase(it);
            } else {
                ++it;
            }
        }
    }
    // the clones are destroyed here, outside the lock: their destructor calls the plug-in
}

const EffectInstance*
EffectInstance::getMainInstance() const
{
    return _imp->mainInstance;
}

void
EffectInstance::releaseRenderInstance(const EffectInstancePtr& instance)
{
    if (!instance) {
        return;
    }
    QMutexLocker k(&_imp->renderClonesMutex);
    instance->_imp->isDoingInstanceSafeRender = false;
    if (instance.get() == this) {
        return;
    }

    // Make this instance available again
    _imp->renderClonesPool.push_back(instance);
}

bool
EffectInstance::isSupportedComponent(int inputNb,
                                     const ImagePlaneDesc & comp) const
{
    return getNode()->isSupportedComponent(inputNb, comp);
}

ImageBitDepthEnum
EffectInstance::getBestSupportedBitDepth() const
{
    return getNode()->getBestSupportedBitDepth();
}

bool
EffectInstance::isSupportedBitDepth(ImageBitDepthEnum depth) const
{
    return getNode()->isSupportedBitDepth(depth);
}

ImagePlaneDesc
EffectInstance::findClosestSupportedComponents(int inputNb,
                                               const ImagePlaneDesc & comp) const
{
    return getNode()->findClosestSupportedComponents(inputNb, comp);
}

void
EffectInstance::clearActionsCache()
{
    _imp->actionsCache->clearAll();
}



EffectInstance::ComponentsNeededStatusEnum
EffectInstance::getComponentsNeededAndProduced(double time,
                                               ViewIdx view,
                                               EffectInstance::ComponentsNeededMap* comps,
                                               double* passThroughTime,
                                               int* passThroughView,
                                               int* passThroughInputNb)
{
    bool processAllRequested;
    std::bitset<4> processChannels;
    std::list<ImagePlaneDesc> passThroughPlanes;
    getComponentsNeededDefault(time, view, comps, &passThroughPlanes,  &processAllRequested, passThroughTime, passThroughView, &processChannels, passThroughInputNb);

    return eComponentsNeededStatusOK;
}

void
EffectInstance::getComponentsNeededDefault(double time, ViewIdx view,
                                           EffectInstance::ComponentsNeededMap* comps,
                                           std::list<ImagePlaneDesc>* passThroughPlanes,
                                           bool* processAllRequested,
                                           double* passThroughTime,
                                           int* passThroughView,
                                           std::bitset<4> *processChannels,
                                           int* passThroughInputNb)
{
    *passThroughTime = time;
    *passThroughView = view;
    *passThroughInputNb = getNode()->getPreferredInput();
    *processAllRequested = false;

    {
        std::list<ImagePlaneDesc> upstreamAvailableLayers;
        if (*passThroughInputNb != -1) {
            getAvailableLayers(time, view, *passThroughInputNb, &upstreamAvailableLayers);
        }

        // upstreamAvailableLayers now contain all available planes in input of this node
        *passThroughPlanes = upstreamAvailableLayers;

    }

 
    // Get the output needed components
    {

        std::vector<ImagePlaneDesc> clipPrefsAllComps;

        // The clipPrefsComps is the number of components desired by the plug-in in the
        // getTimeInvariantMetadatas action (getClipPreferences for OpenFX) mapped to the
        // color-plane.
        //
        // There's a special case for a plug-in that requests a 2 component image:
        // OpenFX does not support 2-component images by default. 2 types of plug-in
        // may request such images:
        // - non multi-planar effect that supports 2 component images, added with the Natron OpenFX extensions
        // - multi-planar effect that supports The Foundry Furnace plug-in suite: the value returned is either
        // disparity components or a motion vector components.
        //
        ImagePlaneDesc metadataPlane, metadataPairedPlane;
        getMetadataComponents(-1, &metadataPlane, &metadataPairedPlane);
        // Some plug-ins, such as The Foundry Furnace set the meta-data to disparity/motion vector, requiring
        // both planes to be computed at once (Forward/Backard for motion vector) (Left/Right for Disparity)
        if (metadataPlane.getNumComponents() > 0) {
            clipPrefsAllComps.push_back(metadataPlane);
        }
        if (metadataPairedPlane.getNumComponents() > 0) {
            clipPrefsAllComps.push_back(metadataPairedPlane);
        }
        if (clipPrefsAllComps.empty()) {
            // If metada are not set yet, at least append RGBA
            clipPrefsAllComps.push_back(ImagePlaneDesc::getRGBAComponents());
        }

        // Natron adds for all non multi-planar effects a default layer selector to emulate
        // multi-plane even if the plug-in is not aware of it. When calling getImagePlanes(), the
        // plug-in will receive this user-selected plane, mapped to the number of components indicated
        // by the plug-in in getTimeInvariantMetadatas
        ImagePlaneDesc layer;
        bool gotUserSelectedPlane;
        {
            // In output, the available layers are those pass-through the input + project layers +
            // layers produced by this node
            std::list<ImagePlaneDesc> availableLayersInOutput = *passThroughPlanes;
            availableLayersInOutput.insert(availableLayersInOutput.end(), clipPrefsAllComps.begin(), clipPrefsAllComps.end());

            {
                std::list<ImagePlaneDesc> projectLayers = getApp()->getProject()->getProjectDefaultLayers();
                mergeLayersList(projectLayers, &availableLayersInOutput);
            }

            {
                std::list<ImagePlaneDesc> userCreatedLayers;
                getNode()->getUserCreatedComponents(&userCreatedLayers);
                mergeLayersList(userCreatedLayers, &availableLayersInOutput);
            }

            gotUserSelectedPlane = getNode()->getSelectedLayer(-1, availableLayersInOutput, processChannels, processAllRequested, &layer);
        }

        // If the user did not select any components or the layer is the color-plane, fallback on
        // meta-data color plane
        if (layer.getNumComponents() == 0 || layer.isColorPlane()) {
            gotUserSelectedPlane = false;
        }

        std::list<ImagePlaneDesc> &componentsSet = (*comps)[-1];

        if (gotUserSelectedPlane) {
            componentsSet.push_back(layer);
        } else {
            componentsSet.insert( componentsSet.end(), clipPrefsAllComps.begin(), clipPrefsAllComps.end() );
        }

    }

    // For each input get their needed components
    int maxInput = getNInputs();
    for (int i = 0; i < maxInput; ++i) {

        std::list<ImagePlaneDesc> upstreamAvailableLayers;
        getAvailableLayers(time, view, i, &upstreamAvailableLayers);


        std::list<ImagePlaneDesc> &componentsSet = (*comps)[i];

        // Get the selected layer from the source channels menu
        std::bitset<4> inputProcChannels;
        ImagePlaneDesc layer;
        bool isAll;
        bool ok = getNode()->getSelectedLayer(i, upstreamAvailableLayers, &inputProcChannels, &isAll, &layer);

        // When color plane or all choice then request the default metadata components
        if (isAll || layer.isColorPlane()) {
            ok = false;
        }

        // For a mask get its selected channel
        ImagePlaneDesc maskComp;
        int channelMask = getNode()->getMaskChannel(i, upstreamAvailableLayers, &maskComp);


        std::vector<ImagePlaneDesc> clipPrefsAllComps;
        {
            ImagePlaneDesc metadataPlane, metadataPairedPlane;
            getMetadataComponents(i, &metadataPlane, &metadataPairedPlane);

            // Some plug-ins, such as The Foundry Furnace set the meta-data to disparity/motion vector, requiring
            // both planes to be computed at once (Forward/Backard for motion vector) (Left/Right for Disparity)
            if (metadataPlane.getNumComponents() > 0) {
                clipPrefsAllComps.push_back(metadataPlane);
            }
            if (metadataPairedPlane.getNumComponents() > 0) {
                clipPrefsAllComps.push_back(metadataPairedPlane);
            }
            if (clipPrefsAllComps.empty()) {
                // If metada are not set yet, at least append RGBA
                clipPrefsAllComps.push_back(ImagePlaneDesc::getRGBAComponents());
            }
        }

        if ( (channelMask != -1) && (maskComp.getNumComponents() > 0) ) {

            // If this is a mask, ask for the selected mask layer
            componentsSet.push_back(maskComp);

        } else if (ok && layer.getNumComponents() > 0) {
            componentsSet.push_back(layer);
        } else {
            //Use regular clip preferences
            componentsSet.insert( componentsSet.end(), clipPrefsAllComps.begin(), clipPrefsAllComps.end() );
        }
        
    } // for each input
}

namespace {
// The results of getComponentsNeededAndProduced_public() that are not cached (the getClipComponents action of an
// OpenFX effect failed, or gave the defaults, #2063), kept for the outermost call of the thread only: within it, a
// node asked again (by the nodes downstream, by the walk upstream first) gives the same result without calling its
// action, and without asking its inputs again, so that a run of such nodes is computed once, without a recursion
// as deep as the run. The next outermost call calls the action again, as #2063 wants.
struct ComponentsMemoKey
{
    const EffectInstance* effect;
    U64 hash; // the key that the call received: the render hash of effect (see getAvailableLayers())
    double time;
    int view;

    bool operator<(const ComponentsMemoKey& other) const
    {
        return std::tie(effect, hash, time, view) < std::tie(other.effect, other.hash, other.time, other.view);
    }
};

struct ComponentsMemoValue
{
    StatusEnum status;
    EffectInstance::ComponentsNeededMap comps;
    std::list<ImagePlaneDesc> passThroughPlanes;
    bool processAll;
    double passThroughTime;
    int passThroughView;
    std::bitset<4> processChannels;
    int passThroughInputNb;
};

thread_local int tComponentsNeededDepth = 0;
thread_local std::map<ComponentsMemoKey, ComponentsMemoValue> tComponentsNeededMemo; // empty while the depth is 0

// the depth of the calls of getComponentsNeededAndProduced_public() of the thread; the memo is cleared when it
// returns to 0
struct ComponentsNeededDepth_RAII
{
    ComponentsNeededDepth_RAII()
    {
        ++tComponentsNeededDepth;
    }

    ~ComponentsNeededDepth_RAII()
    {
        if (--tComponentsNeededDepth == 0) {
            tComponentsNeededMemo.clear();
        }
    }

    ComponentsNeededDepth_RAII(const ComponentsNeededDepth_RAII&) = delete;
    ComponentsNeededDepth_RAII& operator=(const ComponentsNeededDepth_RAII&) = delete;
};
} // anon namespace

namespace {
// see EffectInstance::computeComponentsNeededUpstreamFirst()
thread_local bool tComputingComponentsUpstreamFirst = false;
}

/**
 * @brief Before this node computes its components (its result is not cached): computes those of the nodes upstream
 * whose results are not cached, upstream first. Computing them asks each input for its layers (getAvailableLayers(),
 * from getComponentsNeededDefault() for every input, and from the getClipComponents action of an OpenFX effect for each
 * clip), which asks its own inputs, one recursion per node: that overflowed the stack on a deep graph, e.g. on the main
 * thread when the channel selectors of a node at the bottom of a chain of thousands of Dot nodes were refreshed. Here
 * the nodes are visited without a recursion (each node once, through every input), and their results computed in
 * post-order, so that each one finds those of its inputs cached: the recursion that follows is one level deep. A node
 * caches its result under its own render hash (see getAvailableLayers()), so that the walk stops at the first input
 * whose result is cached.
 * Nothing is done when called from that computation (the results upstream are being computed), and nothing is
 * allocated when the results of the inputs are cached.
 **/
void
EffectInstance::computeComponentsNeededUpstreamFirst(double time,
                                                     ViewIdx view)
{
    if (tComputingComponentsUpstreamFirst) {
        return;
    }
    const auto isCached = [time, view](const EffectInstancePtr& node) {
        const U64 hash = node->getRenderHash();
        EffectInstance::ComponentsNeededMap comps;
        std::bitset<4> processChannels;
        bool processAll;
        std::list<ImagePlaneDesc> passThroughPlanes;
        int passThroughInputNb;
        ViewIdx passThroughView;
        double passThroughTime;

        // or computed already by the outermost call of the thread (see ComponentsMemoKey)
        return node->_imp->actionsCache->getComponentsNeededResults(hash, time, view, &comps, &processChannels, &processAll, &passThroughPlanes,
                                                                    &passThroughInputNb, &passThroughView, &passThroughTime) ||
               ( tComponentsNeededDepth > 0 && tComponentsNeededMemo.count( ComponentsMemoKey{node.get(), hash, time, (int)view} ) );
    };
    struct Frame
    {
        EffectInstancePtr node; // its result is not cached
        int nextInput; // the next input to visit
    };
    std::vector<Frame> stack;
    std::set<const EffectInstance*> visited;
    for (int i = 0; i < getNInputs(); ++i) {
        EffectInstancePtr input = getInput(i);
        if ( !input || isCached(input) || !visited.insert( input.get() ).second ) {
            continue;
        }
        struct UpstreamFirst_RAII
        {
            UpstreamFirst_RAII() { tComputingComponentsUpstreamFirst = true; }
            ~UpstreamFirst_RAII() { tComputingComponentsUpstreamFirst = false; }
        } upstreamFirst;
        stack.push_back( Frame{input, 0} );
        while ( !stack.empty() ) {
            Frame& frame = stack.back();
            if ( frame.nextInput < frame.node->getNInputs() ) {
                EffectInstancePtr next = frame.node->getInput(frame.nextInput++);
                if ( next && !isCached(next) && visited.insert( next.get() ).second ) {
                    stack.push_back( Frame{std::move(next), 0} ); // frame is no longer used
                }
                continue;
            }
            EffectInstance::ComponentsNeededMap comps;
            std::list<ImagePlaneDesc> passThroughPlanes;
            double passThroughTime = 0.;
            int passThroughView = 0;
            int passThroughInputNb = -1;
            std::bitset<4> processChannels;
            bool processAll = false;
            ignore_result( frame.node->getComponentsNeededAndProduced_public(frame.node->getRenderHash(), time, view, &comps, &passThroughPlanes, &processAll,
                                                                            &passThroughTime, &passThroughView, &processChannels, &passThroughInputNb) );
            stack.pop_back();
        }
    }
} // EffectInstance::computeComponentsNeededUpstreamFirst

StatusEnum
EffectInstance::getComponentsNeededAndProduced_public(U64 hash,
                                                      double time,
                                                      ViewIdx view,
                                                      EffectInstance::ComponentsNeededMap* comps,
                                                      std::list<ImagePlaneDesc>* passThroughPlanes,
                                                      bool* processAllRequested,
                                                      double* passThroughTime,
                                                      int* passThroughView,
                                                      std::bitset<4> *processChannels,
                                                      int* passThroughInputNb)

{
    RECURSIVE_ACTION();

    // not cached for an effect whose actions depend on its render args (RenderTimeHold)
    const bool useActionsCache = !actionsDependOnRenderArgs();
    if (useActionsCache) {
        ViewIdx ptView;
        bool foundInCache = _imp->actionsCache->getComponentsNeededResults(hash, time, view, comps, processChannels, processAllRequested, passThroughPlanes, passThroughInputNb, &ptView, passThroughTime);
        if (foundInCache) {
            *passThroughView = ptView;
            return eStatusOK;
        }
    }

    const ComponentsNeededDepth_RAII depth;
    const ComponentsMemoKey memoKey = {this, hash, time, (int)view};
    {
        std::map<ComponentsMemoKey, ComponentsMemoValue>::const_iterator found = tComponentsNeededMemo.find(memoKey);
        if ( found != tComponentsNeededMemo.end() ) {
            const ComponentsMemoValue& v = found->second;
            if (v.status == eStatusOK) {
                *comps = v.comps;
                *passThroughPlanes = v.passThroughPlanes;
                *processAllRequested = v.processAll;
                *passThroughTime = v.passThroughTime;
                *passThroughView = v.passThroughView;
                *processChannels = v.processChannels;
                *passThroughInputNb = v.passThroughInputNb;
            } // else the outputs are left as they were, as by the failed call

            return v.status;
        }
    }
    

    computeComponentsNeededUpstreamFirst(time, view);

    if ( !isMultiPlanar() ) {
        getComponentsNeededDefault(time, view, comps, passThroughPlanes, processAllRequested, passThroughTime, passThroughView, processChannels, passThroughInputNb);
        if (useActionsCache) {
            _imp->actionsCache->setComponentsNeededResults(hash, time, view, *comps, *processChannels, *processAllRequested, *passThroughPlanes, *passThroughInputNb, ViewIdx(*passThroughView), *passThroughTime);
        }
        return eStatusOK;
    }


    // call the getClipComponents action. Only a success is cached: otherwise, the next call calls the action
    // again (#2063).
    const ComponentsNeededStatusEnum actionStatus = getComponentsNeededAndProduced(time, view, comps, passThroughTime, passThroughView, passThroughInputNb);
    if (actionStatus == eComponentsNeededStatusFailed) {
        ComponentsMemoValue& v = tComponentsNeededMemo[memoKey];
        v.status = eStatusFailed;

        return eStatusFailed;
    } else if (actionStatus == eComponentsNeededStatusOutOfMemory) {
        return eStatusOutOfMemory; // not kept: the action may succeed after a memory purge
    }


    // upstreamAvailableLayers now contain all available planes in input of this node
    // Remove from this list all layers produced from this node to get the pass-through planes list
    std::list<ImagePlaneDesc>& outputLayers = (*comps)[-1];

    // Ensure the plug-in made the metadata plane (the color plane) available, except when it declared its
    // output planes and passes the planes that it does not render through from an input. Such a plug-in (a
    // Shuffle that writes to another layer than the color plane) does not render the color plane: adding it
    // here removed it from the pass-through planes below, the plug-in was asked to render it, did not, and
    // the color came out black after the node.
    // A writer keeps the metadata plane: the writers of openfx-io (GenericWriter) switch to their single-plane
    // path when they are given one plane, and then write a layer as R, G, B, A. Asked for one layer that is
    // not the color plane, a writer must get that layer and the color plane to write the layer under its own
    // channel names.
    const PassThroughEnum passThrough = isPassThroughForNonRenderedPlanes();
    const bool colorFromPassThroughInput = !outputLayers.empty() && (*passThroughInputNb != -1) && !isWriter() &&
                                           (passThrough == ePassThroughPassThroughNonRenderedPlanes);
    if (!colorFromPassThroughInput) {
        std::list<ImagePlaneDesc> metadataPlanes;
        ImagePlaneDesc metadataPlane, metadataPairedPlane;
        getMetadataComponents(-1, &metadataPlane, &metadataPairedPlane);
        if (metadataPairedPlane.getNumComponents() > 0) {
            metadataPlanes.push_back(metadataPairedPlane);
        }
        if (metadataPlane.getNumComponents() > 0) {
            metadataPlanes.push_back(metadataPlane);
        }
        mergeLayersList(metadataPlanes, &outputLayers);
    }


    // If the plug-in does not block upstream planes, recurse up-stream on the pass-through input to get available components.
    if (*passThroughInputNb != -1 && ( (passThrough == ePassThroughPassThroughNonRenderedPlanes) ||
        ( passThrough == ePassThroughRenderAllRequestedPlanes)) ) {

        std::list<ImagePlaneDesc> upstreamAvailableLayers;
        getAvailableLayers(time, view, *passThroughInputNb, &upstreamAvailableLayers);


        removeFromLayersList(outputLayers, &upstreamAvailableLayers);

        *passThroughPlanes = upstreamAvailableLayers;

    } // if pass-through for planes



    for (int i = 0; i < 4; ++i) {
        (*processChannels)[i] = getNode()->getProcessChannel(i);
    }
    
    *processAllRequested = false;

    if (actionStatus == eComponentsNeededStatusOK) {
        if (useActionsCache) {
            _imp->actionsCache->setComponentsNeededResults(hash, time, view, *comps, *processChannels, *processAllRequested, *passThroughPlanes, *passThroughInputNb, ViewIdx(*passThroughView), *passThroughTime);
        }
    } else {
        tComponentsNeededMemo.insert( std::make_pair( memoKey, ComponentsMemoValue{eStatusOK, *comps, *passThroughPlanes, *processAllRequested, *passThroughTime,
                                                                                     *passThroughView, *processChannels, *passThroughInputNb} ) );
    }

    return eStatusOK;
} // EffectInstance::getComponentsNeededAndProduced_public


void
EffectInstance::getAvailableLayers(double time, ViewIdx view, int inputNb, std::list<ImagePlaneDesc>* availableLayers)
{

    EffectInstancePtr effect;
    if (inputNb >= 0) {
        effect = getInput(inputNb);
    } else {
        effect = shared_from_this();
    }
    if (!effect) {
        return;
    }

    std::list<ImagePlaneDesc> passThroughLayers;
    {


        EffectInstance::ComponentsNeededMap comps;
        double passThroughTime = 0.;
        int passThroughView = 0;
        int passThroughInputNb = -1; // prevent infinite recursion, because getComponentsNeededAndProduced_public() may call getAvailableLayers()
        std::bitset<4> processChannels;
        bool processAll = false;
        // if the getClipComponents action of the effect fails, it has no layers
        // the key is the hash of effect: the actions cache is its own, and onNodeHashChanged() invalidates it
        ignore_result( effect->getComponentsNeededAndProduced_public(effect->getRenderHash(), time, view, &comps, &passThroughLayers, &processAll, &passThroughTime, &passThroughView, &processChannels, &passThroughInputNb) );

        // Merge pass-through planes produced + pass-through available planes and make it as the pass-through planes for this node
        // if they are not produced by this node
        std::list<ImagePlaneDesc>& outputLayers = (comps)[-1];
        mergeLayersList(outputLayers, &passThroughLayers);
    }

    // Ensure the color layer is always the first one available in the list
    bool hasColorPlane = false;
    for (std::list<ImagePlaneDesc>::iterator it = passThroughLayers.begin(); it != passThroughLayers.end(); ++it) {
        if (it->isColorPlane()) {
            hasColorPlane = true;
            availableLayers->push_front(*it);
            passThroughLayers.erase(it);
            break;
        }
    }

    // In output, also make available the default project layers and the user created components
    if (inputNb == -1) {

        std::list<ImagePlaneDesc> projectLayers = getApp()->getProject()->getProjectDefaultLayers();
        if (hasColorPlane) {
            // Don't add the color plane from the default alyers if already present
            for (std::list<ImagePlaneDesc>::iterator it = projectLayers.begin(); it != projectLayers.end(); ++it) {
                if (it->isColorPlane()) {
                    projectLayers.erase(it);
                    break;
                }
            }
        }
        mergeLayersList(projectLayers, availableLayers);
    }

    mergeLayersList(passThroughLayers, availableLayers);

     {
        std::list<ImagePlaneDesc> userCreatedLayers;
        getNode()->getUserCreatedComponents(&userCreatedLayers);
        mergeLayersList(userCreatedLayers, availableLayers);
    }
    
} // getAvailableLayers

bool
EffectInstance::getCreateChannelSelectorKnob() const
{
    return ( !isMultiPlanar() && !isReader() && !isWriter() && !isTrackerNodePlugin() &&
             getPluginID().rfind("uk.co.thefoundry.furnace", 0) == std::string::npos );
}

int
EffectInstance::getMaskChannel(int inputNb, const std::list<ImagePlaneDesc>& availableLayers, ImagePlaneDesc* comps) const
{
    return getNode()->getMaskChannel(inputNb, availableLayers, comps);
}

bool
EffectInstance::isMaskEnabled(int inputNb) const
{
    return getNode()->isMaskEnabled(inputNb);
}

bool
EffectInstance::onKnobValueChanged(KnobI* /*k*/,
                                   ValueChangedReasonEnum /*reason*/,
                                   double /*time*/,
                                   ViewSpec /*view*/,
                                   bool /*originatedFromMainThread*/)
{
    return false;
}

bool
EffectInstance::getThreadLocalRenderedPlanes(std::map<ImagePlaneDesc, EffectInstance::PlaneToRender> *outputPlanes,
                                             ImagePlaneDesc* planeBeingRendered,
                                             RectI* renderWindow) const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (tls && tls->currentRenderArgs.validArgs) {
        assert( !tls->currentRenderArgs.outputPlanes.empty() );
        *planeBeingRendered = tls->currentRenderArgs.outputPlaneBeingRendered;
        *outputPlanes = tls->currentRenderArgs.outputPlanes;
        *renderWindow = tls->currentRenderArgs.renderWindowPixel;

        return true;
    }

    return false;
}

bool
EffectInstance::getThreadLocalPlaneBeingRendered(ImagePlaneDesc* planeBeingRendered) const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (tls && tls->currentRenderArgs.validArgs) {
        *planeBeingRendered = tls->currentRenderArgs.outputPlaneBeingRendered;

        return true;
    }

    return false;
}

bool
EffectInstance::getThreadLocalNeededComponents(ComponentsNeededMapPtr* neededComps) const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (tls && tls->currentRenderArgs.validArgs) {
        assert( !tls->currentRenderArgs.outputPlanes.empty() );
        *neededComps = tls->currentRenderArgs.compsNeeded;

        return true;
    }

    return false;
}

void
EffectInstance::updateThreadLocalRenderTime(double time)
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    // Only the render args of an instance changed action of this node: those that onKnobValueChanged_public() sets,
    // an analysis whose tree root is this node (outside a render, whose args are currentRenderArgs). The values
    // without a time (getValue()) are read at their time (getCurrentTime()): they follow the timeline, as after the
    // action. Only this node's move: the nodes upstream, whose render args are set when the action first reads an
    // input (eTreeSetupWhenUsed), get the action's time, which doesn't matter since the action passes a time to read
    // them. Other render args (a render, a viewer's) keep their time.
    if ( !tls || tls->currentRenderArgs.validArgs || tls->frameArgs.empty() ) {
        return;
    }
    const ParallelRenderArgsPtr& args = tls->frameArgs.back();
    if ( args->isAnalysis && (args->treeRoot == getNode()) ) {
        args->time = time;
    }
}

bool
EffectInstance::isDuringPaintStrokeCreationThreadLocal() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( tls && !tls->frameArgs.empty() ) {
        return tls->frameArgs.back()->isDuringPaintStrokeCreation;
    }

    return getNode()->isDuringPaintStrokeCreation();
}

bool
EffectInstance::isThumbnailRenderThreadLocal() const
{
    // Only the root of a render is a thumbnail, and the root gets its render args at once, also from a setter that sets
    // up its tree when it is used: read them without setting up a pending tree (ParallelRenderArgsSetter::useTLSOf()),
    // which every RoD, identity and frames needed would then do.
    EffectTLSDataPtr tls = _imp->peekTLSData();

    return tls && !tls->frameArgs.empty() && tls->frameArgs.back()->isThumbnailRender;
}

void
EffectInstance::redrawOverlayInteract()
{
    if ( isDoingInteractAction() ) {
        getApp()->queueRedrawForAllViewers();
    } else {
        getApp()->redrawAllViewers();
    }
}

RenderScale
EffectInstance::getOverlayInteractRenderScale() const
{
    RenderScale renderScale;

    if (isDoingInteractAction() && _imp->overlaysViewport) {
        renderScale = RenderScale::fromMipmapLevel(_imp->overlaysViewport->getCurrentMipmapLevel());
    }

    return renderScale;
}

void
EffectInstance::pushUndoCommand(UndoCommand* command)
{
    UndoCommandPtr ptr(command);

    getNode()->pushUndoCommand(ptr);
}

void
EffectInstance::pushUndoCommand(const UndoCommandPtr& command)
{
    getNode()->pushUndoCommand(command);
}

bool
EffectInstance::setCurrentCursor(CursorEnum defaultCursor)
{
    if ( !isDoingInteractAction() ) {
        return false;
    }
    getNode()->setCurrentCursor(defaultCursor);

    return true;
}

bool
EffectInstance::setCurrentCursor(const QString& customCursorFilePath)
{
    if ( !isDoingInteractAction() ) {
        return false;
    }

    return getNode()->setCurrentCursor(customCursorFilePath);
}

void
EffectInstance::addOverlaySlaveParam(const KnobIPtr& knob)
{
    _imp->overlaySlaves.push_back(knob);
}

void
EffectInstance::clearOverlaySlaveParams()
{
    _imp->overlaySlaves.clear();
}

bool
EffectInstance::isOverlaySlaveParam(const KnobI* knob) const
{
    for (std::list<KnobIWPtr>::const_iterator it = _imp->overlaySlaves.begin(); it != _imp->overlaySlaves.end(); ++it) {
        KnobIPtr k = it->lock();
        if (!k) {
            continue;
        }
        if (k.get() == knob) {
            return true;
        }
    }

    return false;
}

namespace {
// the knobs that redrawParamInteractsSlavedTo() looked at (EffectInstance::paramInteractsChecked())
std::atomic<unsigned long long> gParamInteractsChecked(0);

// Redraw the OpenFX parameter interacts of knobs whose kOfxInteractPropSlaveToParam lists a parameter for which
// changed(name) is true: "The interact will need to be redrawn if any of those parameters' values change" (OFX 1.5.1,
// ofxInteract.h). The property is read each time, so that a plug-in that changes it is followed.
template <typename Changed>
void
redrawParamInteractsSlavedTo(const KnobsVec& knobs,
                             Changed changed)
{
    gParamInteractsChecked.fetch_add(knobs.size(), std::memory_order_relaxed);
    for (const KnobIPtr& other : knobs) {
        const OfxParamOverlayInteractPtr interact = other ? other->getCustomInteract() : OfxParamOverlayInteractPtr();
        if (!interact) {
            continue;
        }
        std::vector<std::string> slaves;
        interact->getSlaveToParam(slaves);
        if ( std::any_of(slaves.begin(), slaves.end(), changed) ) {
            ignore_result( interact->redraw() );
        }
    }
}
} // anonymous namespace

unsigned long long
EffectInstance::paramInteractsChecked()
{
    return gParamInteractsChecked.load(std::memory_order_relaxed);
}

bool
EffectInstance::onKnobValueChanged_public(KnobI* k,
                                          ValueChangedReasonEnum reason,
                                          double time,
                                          ViewSpec view,
                                          bool originatedFromMainThread)
{
    NodePtr node = getNode();

    ///If the param changed is a button and the node is disabled don't do anything which might
    ///trigger an analysis
    if ( (reason == eValueChangedReasonUserEdited) && dynamic_cast<KnobButton*>(k) && node->isNodeDisabled() ) {
        return false;
    }

    // the plug-in's kOfxActionInstanceChanged and the Python callback start a walk of the listeners of their own, as in
    // KnobHolder::onKnobValueChanged_public(); declared before the block below, so that the values that they set are
    // evaluated, at its end, on that walk
    const NewListenerPath newPath;

    // for image readers, image writers, and video writers, frame range must be updated before kOfxActionInstanceChanged is called on kOfxImageEffectFileParamName
    bool mustCallOnFileNameParameterChanged = false;
    if ( (reason != eValueChangedReasonTimeChanged) && ( isReader() || isWriter() ) && k && (k->getName() == kOfxImageEffectFileParamName) ) {
        node->computeFrameRangeForReader(k);
        mustCallOnFileNameParameterChanged = true;
    }


    bool ret = false;

    // The values that the handlers set (the plug-in's kOfxActionInstanceChanged and kOfxActionEndInstanceChanged, the
    // Python callback) are evaluated once they have returned, whoever calls this: in a block of the holder of the
    // knob (the Read or Write node of a decoder or encoder, see OfxParamToKnob::getKnobHolder()), as for the changes
    // that KnobHolder::endChanges() handles. Evaluated at once, inside the action, they refresh the clip preferences,
    // which may lock what the action holds: ReadOIIO sets its layer under the lock that its getClipComponents takes
    // (#2099, #2102). (Main thread only: the instance-changed actions are main-thread actions, ofxThreadSafety.rst.)
    const bool onMainThread = QThread::currentThread() == qApp->thread();
    KnobChanges_RAII changes( onMainThread ? ( (k && k->getHolder()) ? k->getHolder() : this ) : nullptr );

    // assert(!(view.isAll() || view.isCurrent())); // not yet implemented
    const ViewIdx viewIdx( ( view.isAll() || view.isCurrent() ) ? 0 : view );
    bool wasFormatKnobCaught = node->handleFormatKnob(k);
    KnobHelper* kh = dynamic_cast<KnobHelper*>(k);
    assert(kh);
    
    // While creating a PyPlug, never handle changes, but call syncPrivateData before any other action,
    // fixes https://github.com/MrKepzie/Natron/issues/1637
    // (except while the plug-ins are told of the values that the scripts set, AppInstance::isNotifyingKnobsSetByScript())
    if ( getApp()->isCreatingPythonGroup() && !getApp()->isNotifyingKnobsSetByScript() && kh && kh->isDeclaredByPlugin() &&
         !wasFormatKnobCaught ) {
        // must sync private data in EffectInstance::getPreferredMetadata_public()
        {
            QMutexLocker l(&_imp->mustSyncPrivateDataMutex);
            _imp->mustSyncPrivateData = true;
        }
        // A value that the script set on a knob of a Read (Write) node's decoder (encoder), or of an OpenColorIO node,
        // not the plug-in itself: the plug-in is told once the script has ended
        // (AppInstance::notifyKnobsSetByPythonGroupScript(), #2423)
        if ( (reason != eValueChangedReasonPluginEdited) && (reason != eValueChangedReasonTimeChanged) &&
             ( dynamic_cast<ReadNode*>(this) || dynamic_cast<WriteNode*>(this) || getKnobByName(kOcioParamConfigFile) ) ) {
            getApp()->addKnobSetByPythonGroupScript( kh->shared_from_this() );
        }
    } else if (kh && kh->isDeclaredByPlugin() && !wasFormatKnobCaught) {
        // The render args of the tree, so that if the instance changed action reads its inputs (their region of
        // definition, an image), they are computed with the right parameters. Only this node gets them at once: the
        // rest of the tree when the action first uses an input (eTreeSetupWhenUsed), so that a parameter change costs
        // O(1) instead of O(size of the tree upstream), as for the "input changed" action (#1845, #2185).
        std::unique_ptr<ParallelRenderArgsSetter> setter;
        if (reason != eValueChangedReasonTimeChanged) {
            AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
            const bool isRenderUserInteraction = true;
            const bool isSequentialRender = false;
            AbortableThread* isAbortable = dynamic_cast<AbortableThread*>( QThread::currentThread() );
            if (isAbortable) {
                isAbortable->setAbortInfo( isRenderUserInteraction, abortInfo, node->getEffectInstance() );
            }
            setter = std::make_unique<ParallelRenderArgsSetter>( time,
                                                                  viewIdx, //view
                                                                  isRenderUserInteraction, // isRenderUserInteraction
                                                                  isSequentialRender, // isSequential
                                                                  abortInfo, // abortInfo
                                                                  node, // treeRoot
                                                                  0, //texture index
                                                                  getApp()->getTimeLine().get(),
                                                                  NodePtr(), // activeRotoPaintNode
                                                                  true, // isAnalysis
                                                                  false, // draftMode
                                                                  RenderStatsPtr(),
                                                                  FrameOrderRenderPtr(),
                                                                  false, // isFrameRender
                                                                  ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed );
        }
        {
            RECURSIVE_ACTION();
            REPORT_CURRENT_THREAD_ACTION( kOfxActionInstanceChanged, getNode() );
            // Map to a plug-in known reason
            if (reason == eValueChangedReasonNatronGuiEdited) {
                reason = eValueChangedReasonUserEdited;
            } 
            ret |= knobChanged(k, reason, view, time, originatedFromMainThread);
        }
    }

    // for video readers, frame range must be updated after kOfxActionInstanceChanged is called on kOfxImageEffectFileParamName
    if (mustCallOnFileNameParameterChanged) {
        node->onFileNameParameterChanged(k);
    }

    // On the main thread, also for a value set on another thread, whose change is handled here (KnobHolder::endChanges())
    if ( kh && ( QThread::currentThread() == qApp->thread() ) && ( reason != eValueChangedReasonTimeChanged) ) {
        if ( hasOverlay() && node->shouldDrawOverlay() && !node->hasHostOverlayForParam(k) ) {
            // Some plugins (e.g. by digital film tools) forget to set kOfxInteractPropSlaveToParam.
            // Most hosts trigger a redraw if the plugin has an active overlay.
            incrementRedrawNeededCounter();

            if ( !isDequeueingValuesSet() && (getRecursionLevel() == 0) && checkIfOverlayRedrawNeeded() ) {
                redrawOverlayInteract();
            }
        }
        if (isOverlaySlaveParam(kh)) {
            kh->redraw();
        }
    }
    // the parameter interacts slaved to k (on a time change: refreshExtraStateAfterTimeChanged())
    if ( kh && ( QThread::currentThread() == qApp->thread() ) ) {
        const std::string& name = k->getOriginalName();
        redrawParamInteractsSlavedTo( getKnobsWithCustomInteract(), [&name](const std::string & slave) {
            return slave == name;
        } );
    }

    ret |= node->onEffectKnobValueChanged(k, reason);

    //Don't call the python callback if the reason is time changed
    if (reason == eValueChangedReasonTimeChanged) {
        return false;
    }

    ///If there's a knobChanged Python callback, run it
    bool nameOnly = false;
    std::string pythonCB = getNode()->getKnobChangedCallback(&nameOnly);

    if ( !pythonCB.empty() ) {
        bool userEdited = reason == eValueChangedReasonNatronGuiEdited ||
                          reason == eValueChangedReasonUserEdited;
        _imp->runChangedParamCallback(k, userEdited, pythonCB, nameOnly);
    }

    ///Refresh the dynamic properties that can be changed during the instanceChanged action
    node->refreshDynamicProperties();

    ///Clear input images pointers that were stored in getImage() for the main-thread.
    ///This is safe to do so because if this is called while in render() it won't clear the input images
    ///pointers for the render thread. This is helpful for analysis effects which call getImage() on the main-thread
    ///and whose render() function is never called.
    _imp->clearInputImagePointers();

    // If there are any render clones, kill them as the plug-in might have changed internally
    clearRenderInstances();

    return ret;
} // onKnobValueChanged_public

void
EffectInstance::clearLastRenderedImage()
{
}

void
EffectInstance::aboutToRestoreDefaultValues()
{
    ///Invalidate the cache by incrementing the age
    NodePtr node = getNode();

    node->incrementKnobsAge();

    if ( node->areKeyframesVisibleOnTimeline() ) {
        node->hideKeyframesFromTimeline(true);
    }
}

/**
 * @brief The input of a disabled node that getNearestNonDisabled() follows: the input named B (A for the Shuffle
 * before version 3), else the other one of A and B, else the first non optional input, else the first optional input,
 * or -1 if no input is connected.
 **/
static int
getInputFollowedWhenDisabled(const EffectInstance& effect)
{
    // the following is wrong, because the behavior of scripts or PyPlugs when rendering will then depend on the preferences!
    //bool useInputA = appPTR->getCurrentSettings()->useInputAForMergeAutoConnect() || (getPluginID() == PLUGINID_OFX_SHUFFLE && getMajorVersion() < 3);
    const bool useInputA = false || (effect.getPluginID() == PLUGINID_OFX_SHUFFLE && effect.getMajorVersion() < 3);
    const std::string inputNameToFind = useInputA ? "A" : "B";
    const std::string otherName = useInputA ? "B" : "A";
    const int maxinputs = effect.getNInputs();
    int foundOther = -1;

    for (int i = 0; i < maxinputs; ++i) {
        const std::string inputLabel = effect.getInputLabel(i);
        if (inputLabel == inputNameToFind) {
            if ( effect.getInput(i) ) {
                return i;
            }
        } else if (inputLabel == otherName) {
            foundOther = i;
        }
    }
    if ( (foundOther != -1) && effect.getInput(foundOther) ) {
        return foundOther;
    }
    int firstOptional = -1;
    for (int i = 0; i < maxinputs; ++i) {
        if ( effect.getInput(i) ) {
            if ( !effect.isInputOptional(i) ) {
                return i;
            }
            if (firstOptional == -1) {
                firstOptional = i;
            }
        }
    }

    return firstOptional;
}

/**
 * @brief Returns a pointer to the first non disabled upstream node: from this node, the input that
 * getInputFollowedWhenDisabled() gives is followed while the node is disabled. If it has no input, the last disabled
 * node is returned. A loop, not a recursion, which overflowed the stack on a long run of disabled nodes.
 **/
EffectInstancePtr
EffectInstance::getNearestNonDisabled() const
{
    EffectInstancePtr effect = getNode()->getEffectInstance();
    if (!effect) {
        // the node was destroyed during the render (Node::destroyNode() on the main thread)
        return EffectInstancePtr();
    }
    std::set<const EffectInstance*> visited; // against a broken graph with a cycle

    while ( effect->getNode()->isNodeDisabled() && visited.insert( effect.get() ).second ) {
        const int inputNb = getInputFollowedWhenDisabled(*effect);
        if (inputNb < 0) {
            break;
        }
        EffectInstancePtr input = effect->getInput(inputNb);
        if (!input) {
            break;
        }
        effect = input;
    }

    return effect;
}

EffectInstancePtr
EffectInstance::getInputPassedWhenDisabled() const
{
    const int inputNb = getInputFollowedWhenDisabled(*this);

    return (inputNb < 0) ? EffectInstancePtr() : getInput(inputNb);
}

/**
 * @brief Returns the first node upstream that is not an identity at time: the identity input of each identity node is
 * followed. A loop, not a recursion, which overflowed the stack on a long run of identity nodes.
 **/
EffectInstancePtr
EffectInstance::getNearestNonIdentity(double time)
{
    Format frmt;

    getApp()->getProject()->getProjectDefaultFormat(&frmt);

    EffectInstancePtr effect = shared_from_this();
    std::set<const EffectInstance*> visited; // against a broken graph with a cycle
    while ( visited.insert( effect.get() ).second ) {
        double inputTimeIdentity;
        int inputNbIdentity;
        ViewIdx inputView;
        if ( !effect->isIdentity_public(true, effect->getRenderHash(), time, RenderScale::identity, frmt, ViewIdx(0), &inputTimeIdentity, &inputView, &inputNbIdentity) ||
             (inputNbIdentity < 0) ) {
            break;
        }
        EffectInstancePtr input = effect->getInput(inputNbIdentity);
        if (!input) {
            break;
        }
        effect = input;
    }

    return effect;
}

void
EffectInstance::onNodeHashChanged(U64 hash)
{
    ///Invalidate actions cache
    _imp->actionsCache->invalidateAll(hash);

    const KnobsVec & knobs = getKnobs();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        for (int i = 0; i < (*it)->getDimension(); ++i) {
            (*it)->clearExpressionsResults(i);
        }
    }
}

bool
EffectInstance::canSetValue() const
{
    if ( isDiskRenderInProgress() ) {
        // the settings of a render to disk stay as it started, also in background mode
        return false;
    }

    return !getNode()->isNodeRendering() || appPTR->isBackground();
}

namespace {
// The Write node that contains this disk-render node, this node, and the writer that this Write node contains
std::vector<NodeWPtr>
diskRenderNodes(const EffectInstance* effect)
{
    std::vector<NodeWPtr> nodes;
    NodePtr node = effect->getNode();
    if (!node) {
        return nodes;
    }
    NodePtr container = node->getIOContainer();
    if (container) {
        nodes.push_back(container);
    }
    nodes.push_back(node);
    const WriteNode* isWrite = dynamic_cast<const WriteNode*>(effect);
    if (isWrite) {
        NodePtr writer = isWrite->getEmbeddedWriter();
        if (writer) {
            nodes.push_back(writer);
        }
    }

    return nodes;
}
} // anonymous namespace

void
EffectInstance::setDiskRenderInProgress(bool inProgress)
{
    if (_imp->diskRenderCounted.exchange(inProgress) != inProgress) {
        KnobHelper::countDiskRender(inProgress);
    }
    for (const NodeWPtr& weakNode : diskRenderNodes(this) ) {
        NodePtr node = weakNode.lock();
        EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();
        if (effect) {
            effect->_imp->diskRenderInProgress.store(inProgress);
        }
    }
}

namespace {
// Sets the values held on the node during a render to disk that ended. In the Natron application, a node that renders
// (a viewer shows it) keeps them queued until its renders end (Node::unsetNodeIsRendering()); in background mode, no
// other render runs, and unsetNodeIsRendering() dequeues nothing.
void
applyHeldValues(const NodePtr& node)
{
    EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();
    if ( effect && !effect->isDiskRenderInProgress() && ( appPTR->isBackground() || !node->isNodeRendering() ) ) {
        node->dequeueActions();
    }
}
} // anonymous namespace

void
EffectInstance::applyValuesQueuedDuringDiskRender()
{
    assert( QThread::currentThread() == qApp->thread() );
    NodePtr node = getNode();
    if (!node) {
        return;
    }
    // The Write node first: a value that it sets (e.g. a file name with another extension) may replace its writer,
    // which is looked up after it (a weak pointer for this node, which may be that writer)
    const NodeWPtr weakNode = node;
    applyHeldValues( node->getIOContainer() );
    node.reset();
    applyHeldValues( weakNode.lock() );
    const WriteNode* isWrite = dynamic_cast<const WriteNode*>(this);
    if (isWrite) {
        applyHeldValues( isWrite->getEmbeddedWriter() );
    }
    // then the parameters of other nodes that this one listens to (a link, an alias, an expression), held too
    for (const KnobIPtr& knob : KnobHelper::takeKnobsHeldForDiskRender() ) {
        KnobHolder* const holder = knob->getHolder();
        EffectInstance* const effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            applyHeldValues( effect->getNode() );
        } else if (holder) {
            holder->dequeueValuesSet();
        }
    }
}

bool
EffectInstance::hasValuesHeldDuringDiskRender() const
{
    for (const NodeWPtr& weakNode : diskRenderNodes(this) ) {
        NodePtr node = weakNode.lock();
        EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();
        if (!effect) {
            continue;
        }
        for (const KnobIPtr& knob : effect->getKnobs_mt_safe() ) {
            if ( knob->hasQueuedValues() ) {
                return true;
            }
        }
    }

    return false;
}

void
EffectInstance::startRenderWaitingForHeldValues()
{
    assert( QThread::currentThread() == qApp->thread() );
    // this node, or the Read or Write node that contains it, where the render was asked for (a no-op unless a render
    // waits there)
    OutputEffectInstance* const output = dynamic_cast<OutputEffectInstance*>(this);
    if (output) {
        output->launchRenderWaitingForHeldValues();
    }
    NodePtr node = getNode();
    const NodePtr container = node ? node->getIOContainer() : NodePtr();
    node.reset();
    const EffectInstancePtr containerEffect = container ? container->getEffectInstance() : EffectInstancePtr();
    OutputEffectInstance* const containerOutput = dynamic_cast<OutputEffectInstance*>( containerEffect.get() );
    if ( containerOutput && (containerOutput != output) ) {
        containerOutput->launchRenderWaitingForHeldValues();
    }
}

bool
EffectInstance::isDiskRenderInProgress() const
{
    return _imp->diskRenderInProgress.load();
}

void
EffectInstance::abortAnyEvaluation(bool keepOldestRender)
{
    abortOutputRenders(keepOldestRender, false /*keepDiskRenders*/);
}

bool
EffectInstance::isDiskRenderNode() const
{
    return isWriter() || dynamic_cast<const DiskCacheNode*>(this);
}

void
EffectInstance::abortAnyEvaluationForValueChange()
{
    abortOutputRenders(true /*keepOldestRender*/, true /*keepDiskRenders*/);
}

void
EffectInstance::abortOutputRenders(bool keepOldestRender,
                                   bool keepDiskRenders)
{
    /*
       Get recursively downstream all Output nodes and abort any render on them
       If an output node such as a viewer was doing playback, enable it to restart
       automatically playback when the abort finished
     */
    NodePtr node = getNode();

    assert(node);
    std::list<OutputEffectInstance*> outputNodes;
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>(this);
    if (isGroup) {
        NodesList inputOutputs;
        isGroup->getInputsOutputs(&inputOutputs, false);
        for (NodesList::iterator it = inputOutputs.begin(); it != inputOutputs.end(); ++it) {
            outputNodes.splice( outputNodes.end(), (*it)->getConnectedOutputNodes() );
        }
    } else {
        RotoDrawableItemPtr attachedStroke = getNode()->getAttachedRotoItem();
        if (attachedStroke) {
            ///For nodes internal to the rotopaint tree, check outputs of the rotopaint node instead
            RotoContextPtr context = attachedStroke->getContext();
            assert(context);
            if (context) {
                NodePtr rotonode = context->getNode();
                if (rotonode) {
                    outputNodes = rotonode->getConnectedOutputNodes();
                }
            }
        } else {
            outputNodes = node->getConnectedOutputNodes();
        }
    }
    for (std::list<OutputEffectInstance*>::const_iterator it = outputNodes.begin(); it != outputNodes.end(); ++it) {
        // A render to disk is not restarted after an abort, which would fail it (NatronRenderer exits with status 1):
        // after a value change upstream, it goes on, and its frames that start after the change read the new value.
        // A change of the disk-render node itself is applied when its render ends (setDiskRenderInProgress()).
        if ( keepDiskRenders && (*it)->isDiskRenderNode() ) {
            continue;
        }
        //Abort and allow playback to restart but do not block, when this function returns any ongoing render may very
        //well not be finished. Also for a node deactivated (deleted, cut) during a playback: the playback goes on
        //without it.
        (*it)->getRenderEngine()->abortRenderingAutoRestart(keepOldestRender);
    }
}

double
EffectInstance::getCurrentTime() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();
    AppInstancePtr app = getApp();
    if (!app) {
        return 0.;
    }
    if (!tls) {
        return app->getTimeLine()->currentFrame();
    }
    if (tls->currentRenderArgs.validArgs) {
        return tls->currentRenderArgs.time;
    }


    if ( !tls->frameArgs.empty() ) {
        return tls->frameArgs.back()->time;
    }

    return app->getTimeLine()->currentFrame();
}

ViewIdx
EffectInstance::getCurrentView() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return ViewIdx(0);
    }
    if (tls->currentRenderArgs.validArgs) {
        return tls->currentRenderArgs.view;
    }
    if ( !tls->frameArgs.empty() ) {
        return tls->frameArgs.back()->view;
    }

    return ViewIdx(0);
}

SequenceTime
EffectInstance::getFrameRenderArgsCurrentTime() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( !tls || tls->frameArgs.empty() ) {
        return getApp()->getTimeLine()->currentFrame();
    }

    return tls->frameArgs.back()->time;
}

ViewIdx
EffectInstance::getFrameRenderArgsCurrentView() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if ( !tls || tls->frameArgs.empty() ) {
        return ViewIdx(0);
    }

    return tls->frameArgs.back()->view;
}

#ifdef DEBUG
void
EffectInstance::checkCanSetValueAndWarn() const
{
    if ( !checkCanSetValue() ) {
        qDebug() << getScriptName_mt_safe().c_str() << ": setValue()/setValueAtTime() was called during an action that is not allowed to call this function.";
    }
}

#endif

bool
EffectInstance::isFrameVaryingOrAnimated_Recursive() const
{
    // Iterative, with a set of visited nodes: the recursion overflowed the stack on very deep graphs
    // (#1440), and it visited a node once per path to it, which is exponential on chains of diamonds.
    // renderRoI() calls this on every node of the tree: the result of each visited node is kept in its
    // render args of this thread, if it has some, so that a render doesn't walk the graph upstream of
    // every node again, which is quadratic in the depth of the graph.
    struct Visit
    {
        const EffectInstance* effect;
        EffectInstancePtr keepAlive; // keeps the visited input alive (null for this)
        ParallelRenderArgsPtr args; // where its result is kept (null if it has no render args)
        int nextInput;
    };
    std::set<const EffectInstance*> visited;
    std::vector<Visit> path; // from this to the node whose inputs are being visited

    // Returns true if effect, or the graph upstream of it, is frame varying or animated, as far as it is
    // known. Otherwise, effect is pushed on path if its inputs remain to be visited.
    auto visit = [&visited, &path](const EffectInstance* effect,
                                   EffectInstancePtr keepAlive) {
        if ( !visited.insert(effect).second ) {
            // already visited: the graph has no cycle, so its result is false (true ends the walk)
            return false;
        }
        ParallelRenderArgsPtr args = effect->getParallelRenderArgsTLS();
        if (args) {
            const signed char known = args->frameVaryingOrAnimatedRecursive.load(std::memory_order_relaxed);
            if (known >= 0) {
                return known == 1;
            }
        }
        if ( effect->isFrameVarying() || effect->getHasAnimation() || effect->getNode()->getRotoContext() ) {
            if (args) {
                args->frameVaryingOrAnimatedRecursive.store(1, std::memory_order_relaxed);
            }

            return true;
        }
        path.push_back( Visit { effect, std::move(keepAlive), std::move(args), 0 } );

        return false;
    };

    bool result = visit( this, EffectInstancePtr() );
    while ( !result && !path.empty() ) {
        // not a reference: visit() may reallocate path
        const EffectInstance* const effect = path.back().effect;
        const int inputNb = path.back().nextInput++;
        if ( inputNb < effect->getNInputs() ) {
            // input 0 is visited first, as before
            EffectInstancePtr input = effect->getInput(inputNb);
            if (input) {
                const EffectInstance* const inputEffect = input.get();
                result = visit( inputEffect, std::move(input) );
            }
        } else {
            if (path.back().args) {
                path.back().args->frameVaryingOrAnimatedRecursive.store(0, std::memory_order_relaxed);
            }
            path.pop_back();
        }
    }
    // the nodes left on path are downstream of the one that is frame varying or animated
    for (std::vector<Visit>::const_iterator it = path.begin(); it != path.end(); ++it) {
        if (it->args) {
            it->args->frameVaryingOrAnimatedRecursive.store(1, std::memory_order_relaxed);
        }
    }

    return result;
}

bool
EffectInstance::isPaintingOverItselfEnabled() const
{
    return isDuringPaintStrokeCreationThreadLocal();
}

StatusEnum
EffectInstance::getPreferredMetadata_public(NodeMetadata& metadata)
{
    StatusEnum stat = getDefaultMetadata(metadata);

    if (stat == eStatusFailed) {
        return stat;
    }
    // Not at the current frame: the metadata is computed once for every frame, so a node outside its lifetime at the
    // frame where it is computed (a project saved there) still gets its plug-in's clip preferences, which it needs at
    // the frames of its lifetime
    if ( !getNode()->isNodeDisabledIgnoringLifetime() ) {
        // call syncPrivateData if necessary
        bool mustSyncPrivateData;
        {
            QMutexLocker l(&_imp->mustSyncPrivateDataMutex);
            mustSyncPrivateData = _imp->mustSyncPrivateData;
            _imp->mustSyncPrivateData = false;
        }
        if (mustSyncPrivateData) {
            // for now, only OfxEffectInstance has syncPrivateData capabilities, but
            // syncPrivateData() could also be a virtual member of EffectInstance
            OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>(this);
            if (effect) {
                assert( QThread::currentThread() == qApp->thread() );
                effect->onSyncPrivateDataRequested(); //syncPrivateData_other_thread();
            }
        }
        return getPreferredMetadata(metadata);
    }
    return stat;

}

static int
getUnmappedComponentsForInput(EffectInstance* self,
                              int inputNb,
                              const std::vector<EffectInstancePtr>& inputs,
                              int firstNonOptionalConnectedInputComps)
{
    int rawComps;

    if (inputs[inputNb]) {
        rawComps = inputs[inputNb]->getMetadataNComps(-1);
    } else {
        ///The node is not connected but optional, return the closest supported components
        ///of the first connected non optional input.
        rawComps = firstNonOptionalConnectedInputComps;
    }
    if (rawComps) {
        if (!rawComps) {
            //None comps
            return rawComps;
        } else {
            ImagePlaneDesc supportedComps = self->findClosestSupportedComponents(inputNb, ImagePlaneDesc::mapNCompsToColorPlane(rawComps)); //turn that into a comp the plugin expects on that clip
            rawComps = supportedComps.getNumComponents();
        }
    }
    if (!rawComps) {
        rawComps = 4; // default to RGBA
    }

    return rawComps;
}

StatusEnum
EffectInstance::getDefaultMetadata(NodeMetadata &metadata)
{
    NodePtr node = getNode();

    if (!node) {
        return eStatusFailed;
    }

    // with multiple clip depths, each non-optional input keeps its own depth, unless the node ties them
    const bool multiBitDepth = supportsMultipleClipDepths() && !mandatedClipsHaveTheSameDepth();
    int nInputs = getNInputs();
    metadata.clearAndResize(nInputs);

    // The union of two numbers of components (0: none yet): the most components, except that Alpha and colour make
    // RGBA (Alpha into RGB would lose the alpha), as in HostSupport's default clip preferences and the Support
    // library's getDefaultOutputClipComponents().
    auto joinComponents = [](int a,
                             int b) {
        return ( a && b && ( (a == 1) != (b == 1) ) ) ? 4 : std::max(a, b);
    };

    // OK find the deepest chromatic component on our input clips and the one with the
    // most components
    bool hasSetCompsAndDepth = false;
    ImageBitDepthEnum deepestBitDepth = eImageBitDepthNone;
    int mostComponents = 0;
    int maskComponents = 0; // the most components of the masks, which stay out of the union (see below)

    //Default to the project frame rate
    double frameRate = getApp()->getProjectFrameRate();
    std::vector<EffectInstancePtr> inputs(nInputs);

    // Find the components of the first non optional connected input
    // They will be used for disconnected input
    int firstNonOptionalConnectedInputComps = 0;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        inputs[i] = getInput(i);
        if ( !firstNonOptionalConnectedInputComps && inputs[i] && !isInputOptional(i) ) {
            firstNonOptionalConnectedInputComps = inputs[i]->getMetadataNComps(-1);
        }
    }

    double inputPar = 1.;
    bool inputParSet = false;
    ImagePremultiplicationEnum premult = eImagePremultiplicationOpaque;
    bool premultSet = false;
    for (int i = 0; i < nInputs; ++i) {
        const EffectInstancePtr& input = inputs[i];
        if (input) {
            frameRate = std::max( frameRate, input->getFrameRate() );
        }


        if (input) {
            if (!inputParSet) {
                inputPar = input->getAspectRatio(-1);
                inputParSet = true;
            }
        }

        int rawComp = getUnmappedComponentsForInput(this, i, inputs, firstNonOptionalConnectedInputComps);
        ImageBitDepthEnum rawDepth = input ? input->getBitDepth(-1) : eImageBitDepthFloat;
        ImagePremultiplicationEnum rawPreMult = input ? input->getPremult() : eImagePremultiplicationPremultiplied;

        // Note: first chromatic input gives the default output premult too, even if not connected
        // (else the output of generators may be opaque even if the host default is premultiplied)
        if ( ( rawComp == 4 ) && (input || !premultSet) ) {
            if (rawPreMult == eImagePremultiplicationPremultiplied) {
                premult = eImagePremultiplicationPremultiplied;
                premultSet = true;
            } else if ( (rawPreMult == eImagePremultiplicationUnPremultiplied) && ( !premultSet || (premult != eImagePremultiplicationPremultiplied) ) ) {
                premult = eImagePremultiplicationUnPremultiplied;
                premultSet = true;
            }
        }

        if (input) {
            //Update deepest bitdepth and most components only if the infos are relevant, i.e: only if the clip is connected
            hasSetCompsAndDepth = true;
            if ( getSizeOfForBitDepth(deepestBitDepth) < getSizeOfForBitDepth(rawDepth) ) {
                deepestBitDepth = rawDepth;
            }

            // A mask doesn't bring its channels into the output: it only counts as before (the most components), after
            // the union of the other inputs whatever the input order, so that an RGB Source with a mask keeps an RGB
            // output (the masked filters that leave the output components to the host require the Source's)
            if ( isInputMask(i) ) {
                maskComponents = std::max(maskComponents, rawComp);
            } else {
                mostComponents = joinComponents(mostComponents, rawComp);
            }
        }

    } // for each input


    mostComponents = std::max(mostComponents, maskComponents);

    if (!hasSetCompsAndDepth) {
        mostComponents = 4;
        deepestBitDepth = eImageBitDepthFloat;
    }

    // The output of a node that ties it to some of its inputs (getInputsWithOutputComponents(), e.g. the Source of an
    // OpenFX filter) gets the union of the components of those that are connected, whatever its other inputs, and so
    // do these inputs. Else, or if none of them is connected, it gets the union of the components of all the inputs
    // but the masks, which only count by their number of components, above (the General context, #2471). The spec's
    // General default covers RGBA and Alpha only ("RGBA if any of the inputs is RGBA", "otherwise A if the effect has
    // any inputs", ofxClipPreferences.rst); Alpha and colour make RGBA as in HostSupport's default clip preferences and
    // the Support library's getDefaultOutputClipComponents(), which leave the masks out of the union too. Natron
    // doesn't use HostSupport's setDefaultClipPreferences().
    const std::vector<int> tiedInputs = getInputsWithOutputComponents();
    int tiedComponents = 0;
    for (int i : tiedInputs) {
        if ( (i >= 0) && (i < nInputs) && inputs[i] ) {
            tiedComponents = joinComponents( tiedComponents, getUnmappedComponentsForInput(this, i, inputs, firstNonOptionalConnectedInputComps) );
        }
    }

    // set some stuff up
    metadata.setOutputFrameRate(frameRate);
    metadata.setOutputFielding(eImageFieldingOrderNone);
    // "kOfxImageEffectFrameVarying ... default is 0" (OFX 1.5.1, ofxImageEffect.h, the outArgs of
    // kOfxImageEffectActionGetClipPreferences): an effect is frame varying if it "will generate a different image
    // from frame to frame, even if no parameters or input image changes". Animated parameters are not frame
    // varying: isFrameVaryingOrAnimated_Recursive() looks at the animation itself.
    metadata.setIsFrameVarying(false);
    metadata.setIsContinuous(false);

    // now find the best depth that the plugin supports
    deepestBitDepth = node->getClosestSupportedBitDepth(deepestBitDepth);

    bool multipleClipsPAR = supportsMultipleClipPARs();


    Format projectFormat;
    getApp()->getProject()->getProjectDefaultFormat(&projectFormat);
    double projectPAR = projectFormat.getPixelAspectRatio();

    RectI firstOptionalInputFormat, firstNonOptionalInputFormat;

    // Format: Take format from the first non optional input if any. Otherwise from the first optional input.
    // Otherwise fallback on project format
    bool firstOptionalInputFormatSet = false, firstNonOptionalInputFormatSet = false;

    // now add the input gubbins to the per inputs metadata
    for (int i = -1; i < (int)inputs.size(); ++i) {
        EffectInstance* effect = 0;
        if (i >= 0) {
            effect = inputs[i].get();
        } else {
            effect = this;
        }

        double par;
        if (!multipleClipsPAR) {
            par = inputParSet ? inputPar : projectPAR;
        } else if ( (i >= 0) && effect ) {
            // The plug-in maps each clip itself (kOfxImageEffectPropSupportsMultipleClipPARs): a connected input
            // gets the PAR of its own input, "the pixel aspect ratio of a clip or image", not the first one's.
            par = effect->getAspectRatio(-1);
        } else {
            if (inputParSet) {
                par = inputPar;
            } else {
                par = effect ? effect->getAspectRatio(-1) : projectPAR;
            }
        }
        metadata.setPixelAspectRatio(i, par);

        bool isOptional = i >= 0 && isInputOptional(i);
        if (i >= 0) {
            if (isOptional) {
                if (!firstOptionalInputFormatSet && effect) {
                    firstOptionalInputFormat = effect->getOutputFormat();
                    firstOptionalInputFormatSet = true;
                }
            } else {
                if (!firstNonOptionalInputFormatSet && effect) {
                    firstNonOptionalInputFormat = effect->getOutputFormat();
                    firstNonOptionalInputFormatSet = true;
                }
            }
        }

        if ( (i == -1) || isOptional ) {
            // "Optional input clips can always have their component types remapped"
            // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#id482755
            ImageBitDepthEnum depth = deepestBitDepth;
            int remappedComps = ( (i == -1) && tiedComponents ) ? tiedComponents : mostComponents;
            remappedComps = findClosestSupportedComponents(i, ImagePlaneDesc::mapNCompsToColorPlane(remappedComps)).getNumComponents();
            metadata.setNComps(i, remappedComps);
            metadata.setComponentsType(i, kNatronColorPlaneID);
            if ( (i == -1) && !premultSet &&
                ( ( remappedComps == 4 ) || ( remappedComps == 1 ) ) ) {
                premult = eImagePremultiplicationPremultiplied;
                premultSet = true;
            }


            metadata.setBitDepth(i, depth);
        } else {

            int rawComps = getUnmappedComponentsForInput(this, i, inputs, firstNonOptionalConnectedInputComps);
            if ( tiedComponents && ( std::find(tiedInputs.begin(), tiedInputs.end(), i) != tiedInputs.end() ) ) {
                rawComps = findClosestSupportedComponents(i, ImagePlaneDesc::mapNCompsToColorPlane(tiedComponents)).getNumComponents();
            }
            ImageBitDepthEnum rawDepth = effect ? effect->getBitDepth(-1) : eImageBitDepthFloat;

            ImageBitDepthEnum depth = multiBitDepth ? node->getClosestSupportedBitDepth(rawDepth) : deepestBitDepth;
            metadata.setBitDepth(i, depth);

            metadata.setNComps(i, rawComps);
            metadata.setComponentsType(i, kNatronColorPlaneID);
        }
    }
    
    // default to a reasonable value if there is no input
    if (!premultSet) {
        premult = eImagePremultiplicationOpaque;
    }
    // set output premultiplication
    metadata.setOutputPremult(premult);

    RectI outputFormat;

    if (firstNonOptionalInputFormatSet) {
        outputFormat = firstNonOptionalInputFormat;
    } else if (firstOptionalInputFormatSet) {
        outputFormat = firstOptionalInputFormat;
    } else {
        outputFormat = projectFormat;
    }


    metadata.setOutputFormat(outputFormat);

    return eStatusOK;
} // EffectInstance::getDefaultMetadata

RectI
EffectInstance::getOutputFormat() const
{
    QMutexLocker k(&_imp->metadataMutex);
    return _imp->metadata.getOutputFormat();
}

void
EffectInstance::getMetadataComponents(int inputNb, ImagePlaneDesc* plane, ImagePlaneDesc* pairedPlane) const
{
    int nComps;
    std::string componentsType;
    {
        QMutexLocker k(&_imp->metadataMutex);
        nComps = _imp->metadata.getNComps(inputNb);
        componentsType = _imp->metadata.getComponentsType(inputNb);
    }
    if (componentsType == kNatronColorPlaneID) {
        *plane = ImagePlaneDesc::mapNCompsToColorPlane(nComps);
    } else if (componentsType == kNatronDisparityComponentsLabel) {
        *plane = ImagePlaneDesc::getDisparityLeftComponents();
        *pairedPlane = ImagePlaneDesc::getDisparityRightComponents();
    } else if (componentsType == kNatronMotionComponentsLabel) {
        *plane = ImagePlaneDesc::getBackwardMotionComponents();
        *pairedPlane = ImagePlaneDesc::getForwardMotionComponents();
    } else {
        *plane = ImagePlaneDesc::getNoneComponents();
    }
}

int
EffectInstance::getMetadataNComps(int inputNb) const
{
    QMutexLocker k(&_imp->metadataMutex);
    return _imp->metadata.getNComps(inputNb);
}

ImageBitDepthEnum
EffectInstance::getBitDepth(int inputNb) const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getBitDepth(inputNb);
}

double
EffectInstance::getFrameRate() const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getOutputFrameRate();
}

double
EffectInstance::getAspectRatio(int inputNb) const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getPixelAspectRatio(inputNb);
}

ImagePremultiplicationEnum
EffectInstance::getPremult() const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getOutputPremult();
}

bool
EffectInstance::isFrameVarying() const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getIsFrameVarying();
}

bool
EffectInstance::canRenderContinuously() const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getIsContinuous();
}

/**
 * @brief Returns the field ordering of images produced by this plug-in
 **/
ImageFieldingOrderEnum
EffectInstance::getFieldingOrder() const
{
    QMutexLocker k(&_imp->metadataMutex);

    return _imp->metadata.getOutputFielding();
}

bool
EffectInstance::refreshMetadata_recursive()
{
    // The former recursion
    //     bool refresh(n) {
    //         if (n is marked || n runs its clip preferences) return false;
    //         ClipPreferencesRunning_RAII guard(n);
    //         ret = n->refreshMetadata_public(false); refresh its identity state and channel selectors; mark n;
    //         for (output : outputs of n, in order) refresh(output);
    //         return ret;
    //     }
    // without its stack frame per node, which overflowed the stack in a very deep chain (#1988), and with the outputs of
    // the walks of the input-related data, which visit the Group, Input and Output nodes that
    // getOutputsWithGroupRedirection() jumped over, so that they and the nodes after them in nested Groups kept stale
    // metadata (#2100). A frame of the explicit stack keeps the guard of its node until its outputs are refreshed, as
    // the recursion did: the nodes on the path from this one are skipped by the nested refresh that the project format
    // auto-set from a Reader starts (see refreshMetadata_internal()).
    struct Frame
    {
        // Keep the effect of the guard alive, as the recursion did: Node::destroyNode() resets the effect of a node
        // that lives on, and a Python callback run by the refresh may destroy a node of the path
        NodePtr node;
        EffectInstancePtr effect;
        std::unique_ptr<ClipPreferencesRunning_RAII> guard; // declared after effect: released before it
        std::vector<NodePtr> outputs;
        std::size_t next; // the next output to refresh
    };
    std::vector<Frame> path; // the nodes being refreshed, from this one
    std::unordered_set<const Node*> marked;
    // Refreshes the metadata of node, and pushes its frame. Returns whether its metadata changed.
    const auto refresh = [&path, &marked](const NodePtr& node) -> bool {
        EffectInstancePtr effect = node->getEffectInstance();
        if ( !effect || (marked.count( node.get() ) != 0) || effect->_imp->runningClipPreferences ) {
            return false;
        }
        Frame frame;
        frame.node = node;
        frame.effect = effect;
        frame.guard = std::make_unique<ClipPreferencesRunning_RAII>( effect.get() );
        const bool ret = effect->refreshMetadata_public(false);
        node->refreshIdentityState();

        if ( !node->duringInputChangedAction() ) {
            ///The channels selector refreshing is already taken care of in the inputChanged action
            node->refreshChannelSelectors();
        }

        marked.insert( node.get() );

        NodesList outputs;
        node->getInputRelatedDataOutputs(outputs);
        frame.outputs.assign( outputs.begin(), outputs.end() );
        frame.next = 0;
        path.push_back( std::move(frame) );

        return ret;
    };

    const bool ret = refresh( getNode() );
    while ( !path.empty() ) {
        Frame& top = path.back();
        if ( top.next == top.outputs.size() ) {
            path.pop_back(); // releases its guard
            continue;
        }
        const NodePtr output = top.outputs[top.next++]; // a copy: refresh() may reallocate path
        refresh(output);
    }

    return ret;
}

void
EffectInstance::setDefaultMetadata()
{
    NodeMetadata metadata;
    StatusEnum stat = getDefaultMetadata(metadata);

    if (stat == eStatusFailed) {
        return;
    }
    {
        QMutexLocker k(&_imp->metadataMutex);
        _imp->metadata = metadata;
    }
    onMetadataRefreshed(metadata);
}

bool
EffectInstance::setMetadataInternal(const NodeMetadata& metadata)
{
    bool ret;
    {
        QMutexLocker k(&_imp->metadataMutex);
        ret = metadata != _imp->metadata;
        if (ret) {
            _imp->metadata = metadata;
        }
    }
    return ret;
}

bool
EffectInstance::refreshMetadata_internal()
{
    NodeMetadata metadata;

    getPreferredMetadata_public(metadata);
    _imp->mapColorInputsToRGBA(metadata);
    _imp->checkMetadata(metadata);

    bool ret = setMetadataInternal(metadata);
    onMetadataRefreshed(metadata);
    NodePtr node = getNode();
    // the premult warning depends on the checkboxes as well as on the metadata: a project load restores the checkboxes
    // without a value change, and the metadata of a node created with the same input doesn't change, so refresh it
    // even if the metadata is the same
    node->checkForPremultWarningAndCheckboxes();
    if (ret) {
        ImagePlaneDesc plane, pairedPlane;
        getMetadataComponents(-1, &plane, &pairedPlane);
        node->refreshEnabledKnobsLabel(plane);
    }

    // The Group gets the metadata of its Output node's input (NodeGroup::getPreferredMetadata()), and the refreshes reach
    // the nodes inside it after the Group (Node::getInputRelatedDataOutputs()): its Output node refreshes it again, before
    // the outputs of the Group (#2765). Not while the Group is being created (the nodes of a Tracker or a Write are created
    // with it, before it knows its bit depths): its creation refreshes it once its nodes exist, or, in a node tree (a load,
    // a paste, a PyPlug), the refresh of the trees, whose roots include the Output node.
    if ( dynamic_cast<GroupOutput*>(this) ) {
        const NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( getNode()->getGroup() );
        if (group) {
            group->refreshMetadataOfGroup();
        }
    }

    // Auto-set the project format from the first Reader now, on the main thread, rather than
    // when the Reader first renders, which may be in the middle of a sequence render (#1294).
    // Changing the project format re-enters Project::onKnobValueChanged() ->
    // forceComputeInputDependentDataOnAllTrees(), which refreshes the metadata of all nodes while we are
    // still refreshing this one. This is safe: our metadata is already stored above, and when called from
    // refreshMetadata_recursive() the runningClipPreferences guard (ClipPreferencesRunning_RAII) makes the
    // nested refresh skip this node, while the other nodes (e.g. Writers using the project format) are
    // refreshed with the new format. The auto-set then is disabled, so the nested call doesn't recurse again.
    if ( isReader() ) {
        AppInstancePtr app = getApp();
        ProjectPtr project = app ? app->getProject() : ProjectPtr();
        if (project) {
            project->autoSetProjectFormatFromReader( getNode() );
        }
    }

    return ret;
}

bool
EffectInstance::refreshMetadata_public(bool recurse)
{
    assert( QThread::currentThread() == qApp->thread() );

    if (recurse) {

        return refreshMetadata_recursive();
    } else {
        bool ret = refreshMetadata_internal();
        if (ret) {
            NodePtr node = getNode();
            NodesList children;
            node->getChildrenMultiInstance(&children);
            if ( !children.empty() ) {
                for (NodesList::iterator it = children.begin(); it != children.end(); ++it) {
                    (*it)->getEffectInstance()->refreshMetadata_internal();
                }
            }
        }

        return ret;
    }
}

// The openfx-misc plug-ins that ask for their inputs' own components and read an Alpha input as (0, 0, 0, a): Merge 3
// and its variants and KeyMix 2 since https://github.com/NatronGitHub/openfx-misc/pull/742, whereas the versions that
// Natron 2.5 shipped (Merge 2, KeyMix 1) asked Natron to map their inputs to the output's RGBA, and AddMix, which
// Natron 2.5 didn't have (it gets them as a Merge does). The other plug-ins get the components that they ask for, which
// Natron 2.5 gave them too: SeExpr, ContactSheet and LayerContactSheet render an alpha-only input as in Natron 2.5
// (#3059).
// mapColorInputsToRGBA() overrides the components that these plug-ins ask for in their clip preferences, which OpenFX
// leaves to the plug-in ("Specifying Pixel Components", ofxClipPreferences.rst). It is safe: RGBA is among the
// components that each of their color inputs supports, checkMetadata() still maps each input to a supported one, and
// the clip reports the components of its images (the metadata, kOfxImageClipPropComponents).
static bool
readsAlphaOnlyInputsItself(const std::string& pluginID)
{
    static const std::string merge("net.sf.openfx.Merge"); // MergePlugin, MergePlus...

    return (pluginID.compare(0, merge.size(), merge) == 0) || (pluginID == "net.sf.openfx.KeyMix") || (pluginID == "net.sf.openfx.AddMix");
}

// declared in EffectInstancePrivate.h
void
EffectInstance::Implementation::mapColorInputsToRGBA(NodeMetadata& md)
{
    NodePtr node = _publicInterface->getNode();

    // not the Roto and RotoPaint nodes themselves, which copy the channels that they don't draw from their Bg as it is
    // (RotoPaint::render())
    if ( !node || node->isRotoPaintingNode() || (md.getNComps(-1) != 4) ) {
        return;
    }
    // the nodes inside the trees of the Roto and RotoPaint nodes (and the OpenFX Roto nodes), which
    // Node::usesAlpha0ToConvertFromRGBToRGBA() marks, get their RGB and alpha-only inputs as RGBA
    const bool rotoTree = node->usesAlpha0ToConvertFromRGBToRGBA();
    if ( !rotoTree &&
         ( !readsAlphaOnlyInputsItself( node->getPluginID() ) ||
           (_publicInterface->getApp()->getProject()->getAlphaToColor() != eAlphaToColorCopyAlpha) ) ) {
        return;
    }
    const int nInputs = node->getNInputs();
    for (int i = 0; i < nInputs; ++i) {
        const int nComps = md.getNComps(i);
        if ( !_publicInterface->isInputMask(i) && (md.getComponentsType(i) == kNatronColorPlaneID) && ( (nComps == 1) || ( rotoTree && (nComps == 3) ) ) ) {
            md.setNComps(i, 4);
        }
    }
}

/**
 * @brief The purpose of this function is to check that the meta data returned by the plug-ins are valid and to
 * check for warnings
 **/
void
EffectInstance::Implementation::checkMetadata(NodeMetadata &md)
{
    NodePtr node = _publicInterface->getNode();

    if (!node) {
        return;
    }
    //Make sure it is valid
    int nInputs = node->getNInputs();

    for (int i = -1; i < nInputs; ++i) {
        md.setBitDepth( i, node->getClosestSupportedBitDepth( md.getBitDepth(i) ) );
        int nComps = md.getNComps(i);
        bool isAlpha = false;
        bool isRGB = false;
        if (i == -1) {
            if ( nComps == 3) {
                isRGB = true;
            } else if (nComps == 1) {
                isAlpha = true;
            }
        }

        if ( md.getComponentsType(i) == kNatronColorPlaneID ) {
            md.setNComps(i, node->findClosestSupportedComponents(i, ImagePlaneDesc::mapNCompsToColorPlane(nComps)).getNumComponents());
        }

        if (i == -1) {
            //Force opaque for RGB and premult for alpha
            if (isRGB) {
                md.setOutputPremult(eImagePremultiplicationOpaque);
            } else if (isAlpha) {
                md.setOutputPremult(eImagePremultiplicationPremultiplied);
            }
        }
    }


    ///Set a warning on the node if the bitdepth conversion from one of the input clip to the output clip is lossy
    QString bitDepthWarning = tr("This nodes converts higher bit depths images from its inputs to work. As "
                                 "a result of this process, the quality of the images is degraded. The following conversions are done:");
    bitDepthWarning.append( QChar::fromLatin1('\n') );
    bool setBitDepthWarning = false;
    const bool supportsMultipleClipDepths = _publicInterface->supportsMultipleClipDepths();
    const bool supportsMultipleClipPARs = _publicInterface->supportsMultipleClipPARs();
    const bool supportsMultipleClipFPSs = _publicInterface->supportsMultipleClipFPSs();
    std::vector<EffectInstancePtr> inputs(nInputs);
    for (int i = 0; i < nInputs; ++i) {
        inputs[i] = _publicInterface->getInput(i);
    }


    ImageBitDepthEnum outputDepth = md.getBitDepth(-1);
    double outputPAR = md.getPixelAspectRatio(-1);
    bool outputFrameRateSet = false;
    double outputFrameRate = md.getOutputFrameRate();
    bool mustWarnFPS = false;
    bool mustWarnPAR = false;

    int nbConnectedInputs = 0;
    for (int i = 0; i < nInputs; ++i) {
        //Check that the bitdepths are all the same if the plug-in doesn't support multiple depths
        if ( !supportsMultipleClipDepths && (md.getBitDepth(i) != outputDepth) ) {
            md.setBitDepth(i, outputDepth);
        }

        const double pixelAspect = md.getPixelAspectRatio(i);

        if (!supportsMultipleClipPARs) {
            if (pixelAspect != outputPAR) {
                mustWarnPAR = true;
                md.setPixelAspectRatio(i, outputPAR);
            }
        }

        if (!inputs[i]) {
            continue;
        }

        ++nbConnectedInputs;

        // the metadata PARs of the inputs are all the output's (getDefaultMetadata()): the PAR of the connected
        // node tells whether the image is relabelled (a Reformat resamples it, see PixelAspectReformat)
        if ( !supportsMultipleClipPARs && (inputs[i]->getAspectRatio(-1) != outputPAR) ) {
            mustWarnPAR = true;
        }

        const double fps = inputs[i]->getFrameRate();



        if (!supportsMultipleClipFPSs) {
            if (!outputFrameRateSet) {
                outputFrameRate = fps;
                outputFrameRateSet = true;
            } else if (std::abs(outputFrameRate - fps) > 0.01) {
                // We have several inputs with different frame rates
                mustWarnFPS = true;
            }
        }


        ImageBitDepthEnum inputOutputDepth = inputs[i]->getBitDepth(-1);

        //If the bit-depth conversion will be lossy, warn the user
        if ( Image::isBitDepthConversionLossy( inputOutputDepth, md.getBitDepth(i) ) ) {
            bitDepthWarning.append( QString::fromUtf8( inputs[i]->getNode()->getLabel_mt_safe().c_str() ) );
            bitDepthWarning.append( QString::fromUtf8(" (") + QString::fromUtf8( Image::getDepthString(inputOutputDepth).c_str() ) + QChar::fromLatin1(')') );
            bitDepthWarning.append( QString::fromUtf8(" ----> ") );
            bitDepthWarning.append( QString::fromUtf8( node->getLabel_mt_safe().c_str() ) );
            bitDepthWarning.append( QString::fromUtf8(" (") + QString::fromUtf8( Image::getDepthString( md.getBitDepth(i) ).c_str() ) + QChar::fromLatin1(')') );
            bitDepthWarning.append( QChar::fromLatin1('\n') );
            setBitDepthWarning = true;
        }


        if ( !supportsMultipleClipPARs && (pixelAspect != outputPAR) ) {
            qDebug() << node->getScriptName_mt_safe().c_str() << ": The input " << inputs[i]->getNode()->getScriptName_mt_safe().c_str()
                     << ") has a pixel aspect ratio (" << md.getPixelAspectRatio(i)
                     << ") different than the output clip (" << outputPAR << ") but it doesn't support multiple clips PAR. "
                     << "This should have been handled earlier before connecting the nodes, @see Node::canConnectInput.";
        }
    }

    std::map<Node::StreamWarningEnum, QString> warnings;
    if (setBitDepthWarning) {
        warnings[Node::eStreamWarningBitdepth] = bitDepthWarning;
    } else {
        warnings[Node::eStreamWarningBitdepth] = QString();
    }

    if (mustWarnFPS && nbConnectedInputs > 1) {
        QString fpsWarning = tr("One or multiple inputs have a frame rate different of the output. "
                                "It is not handled correctly by this node. To remove this warning make sure all inputs have "
                                "the same frame-rate, either by adjusting project settings or the upstream Read node.");
        warnings[Node::eStreamWarningFrameRate] = fpsWarning;
    } else {
        warnings[Node::eStreamWarningFrameRate] = QString();
    }

    // the OpenFX effects only, as the check of their connections (PixelAspectReformat::getMismatch()): a Group or a
    // RotoPaint gives its inputs to nodes inside it, which handle their PARs
    if ( mustWarnPAR && (nbConnectedInputs > 1) && _publicInterface->isOpenFX() ) {
        QString parWarnings = tr("One or multiple input have a pixel aspect ratio different of the output. It is not "
                                 "handled correctly by this node and may yield unwanted results. Please adjust the "
                                 "pixel aspect ratios of the inputs so that they match by using a Reformat node.");
        warnings[Node::eStreamWarningPixelAspectRatio] = parWarnings;
    } else {
        warnings[Node::eStreamWarningPixelAspectRatio] = QString();
    }


    node->setStreamWarnings(warnings);
} //refreshMetadataProxy

void
EffectInstance::refreshExtraStateAfterTimeChanged(bool isPlayback,
                                                  double time)
{
    KnobHolder::refreshExtraStateAfterTimeChanged(isPlayback, time);

    // the parameter interacts slaved to a parameter whose value changes with the time (animated or with an
    // expression)
    // (by their OpenFX names, as onKnobValueChanged_public())
    const KnobsVec& knobs = getKnobs();
    redrawParamInteractsSlavedTo( knobs, [&knobs](const std::string & slave) {
        for (const KnobIPtr& knob : knobs) {
            if ( !knob || (knob->getOriginalName() != slave) ) {
                continue;
            }
            for (int i = 0; i < knob->getDimension(); ++i) {
                if ( knob->isAnimated(i) || !knob->getExpression(i).empty() ) {
                    return true;
                }
            }
        }

        return false;
    } );

    getNode()->refreshIdentityState();
}

void
EffectInstance::assertActionIsNotRecursive() const
{
# ifdef DEBUG
    ///Only check recursions which are on a render threads, because we do authorize recursions in getRegionOfDefinition and such
    if ( QThread::currentThread() != qApp->thread() ) {
        int recursionLvl = getRecursionLevel();
        if ( getApp() && getApp()->isShowingDialog() ) {
            return;
        }
        if (recursionLvl != 0) {
            qDebug() << "A non-recursive action has been called recursively.";
        }
    }
# endif // DEBUG
}

void
EffectInstance::incrementRecursionLevel()
{
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();

    assert(tls);
    ++tls->actionRecursionLevel;
}

void
EffectInstance::decrementRecursionLevel()
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    assert(tls);
    --tls->actionRecursionLevel;
}

int
EffectInstance::getRecursionLevel() const
{
    EffectTLSDataPtr tls = _imp->getTLSData();

    if (!tls) {
        return 0;
    }

    return tls->actionRecursionLevel;
}

void
EffectInstance::setClipPreferencesRunning(bool running)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->runningClipPreferences = running;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_EffectInstance.cpp"

