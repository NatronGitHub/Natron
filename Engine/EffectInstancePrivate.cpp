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

#include "EffectInstancePrivate.h"

#include <algorithm> // find
#include <cassert>
#include <iterator> // next
#include <list>
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <sstream> // stringstream
#include <thread>

#include <QDebug>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // appPTR, getFunctionArguments(), pythonGetAttr
#include "Engine/GraphDepthGuard.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/PythonObjectRef.h"
#include "Engine/ViewIdx.h"


NATRON_NAMESPACE_ENTER

ActionsCache::ActionsCacheInstance::ActionsCacheInstance()
    : _hash(0)
    , _timeDomain()
    , _timeDomainSet(false)
    , _identityCache()
    , _rodCache()
    , _framesNeededCache()
{
}

std::list<ActionsCache::ActionsCacheInstance>::iterator
ActionsCache::createActionCacheInternal(U64 newHash)
{
    if (_instances.size() >= _maxInstances) {
        _instances.pop_front();
    }
    ActionsCacheInstance cache;
    cache._hash = newHash;

    return _instances.insert(_instances.end(), cache);
}

ActionsCache::ActionsCacheInstance &
ActionsCache::getOrCreateActionCache(U64 newHash)
{
    std::list<ActionsCacheInstance>::iterator found = _instances.end();

    for (std::list<ActionsCacheInstance>::iterator it = _instances.begin(); it != _instances.end(); ++it) {
        if (it->_hash == newHash) {
            found = it;
            break;
        }
    }
    if ( found == _instances.end() ) {
        found = createActionCacheInternal(newHash);
    }
    assert( found != _instances.end() );

    return *found;
}

ActionsCache::ActionsCache(int maxAvailableHashes)
    : _cacheMutex()
    , _instances()
    , _maxInstances( (std::size_t)maxAvailableHashes )
{
}

void
ActionsCache::clearAll()
{
    QMutexLocker l(&_cacheMutex);

    _instances.clear();
}

void
ActionsCache::invalidateAll(U64 newHash)
{
    QMutexLocker l(&_cacheMutex);

    createActionCacheInternal(newHash);
}

bool
ActionsCache::getIdentityResult(U64 hash,
                                double time,
                                ViewIdx view,
                                int* inputNbIdentity,
                                ViewIdx *inputView,
                                double* identityTime)
{
    QMutexLocker l(&_cacheMutex);

    for (std::list<ActionsCacheInstance>::iterator it = _instances.begin(); it != _instances.end(); ++it) {
        if (it->_hash == hash) {
            ActionKey key;
            key.time = time;
            key.view = view;
            key.mipmapLevel = 0;

            IdentityCacheMap::const_iterator found = it->_identityCache.find(key);
            if ( found != it->_identityCache.end() ) {
                *inputNbIdentity = found->second.inputIdentityNb;
                *identityTime = found->second.inputIdentityTime;
                *inputView = found->second.inputView;

                return true;
            }

            return false;
        }
    }

    return false;
}

void
ActionsCache::setIdentityResult(U64 hash,
                                double time,
                                ViewIdx view,
                                int inputNbIdentity,
                                ViewIdx inputView,
                                double identityTime)
{
    if ( GraphDepthGuard::hasFailed() ) {
        // computed while the graph was too deep (#1440): it may be wrong, never cache it
        return;
    }
    QMutexLocker l(&_cacheMutex);
    ActionsCacheInstance & cache = getOrCreateActionCache(hash);
    ActionKey key;

    key.time = time;
    key.view = view;
    key.mipmapLevel = 0;

    IdentityResults & v = cache._identityCache[key];
    v.inputIdentityNb = inputNbIdentity;
    v.inputIdentityTime = identityTime;
    v.inputView = inputView;
}

bool
ActionsCache::getComponentsNeededResults(U64 hash, double time, ViewIdx view, EffectInstance::ComponentsNeededMap* neededComps, std::bitset<4> *processChannels, bool *processAll,
                                         std::list<ImagePlaneDesc> *passThroughPlanes, int* passThroughInputNb, ViewIdx *passThroughView, double* passThroughTime)
{
    QMutexLocker l(&_cacheMutex);

    for (std::list<ActionsCacheInstance>::iterator it = _instances.begin(); it != _instances.end(); ++it) {
        if (it->_hash == hash) {
            ActionKey key;
            key.time = time;
            key.view = view;
            key.mipmapLevel = 0;

            ComponentsNeededCacheMap::const_iterator found = it->_componentsNeededCache.find(key);
            if ( found != it->_componentsNeededCache.end() ) {
                *passThroughInputNb = found->second.passThroughInputNb;
                *passThroughTime = found->second.passThroughTime;
                *passThroughView = found->second.passThroughView;
                *neededComps = found->second.neededComps;
                *processChannels = found->second.processChannels;
                *processAll = found->second.processAll;
                *passThroughPlanes = found->second.passThroughPlanes;
                return true;
            }

            return false;
        }
    }
    
    return false;
}

void
ActionsCache::setComponentsNeededResults(U64 hash, double time, ViewIdx view, const EffectInstance::ComponentsNeededMap& neededComps,
                                         std::bitset<4> processChannels,
                                         bool processAll,
                                         const std::list<ImagePlaneDesc>& passThroughPlanes, int passThroughInputNb, ViewIdx passThroughView, double passThroughTime)
{
    if ( GraphDepthGuard::hasFailed() ) {
        // computed while the graph was too deep (#1440): it may be wrong, never cache it
        return;
    }
    QMutexLocker l(&_cacheMutex);
    ActionsCacheInstance & cache = getOrCreateActionCache(hash);
    ActionKey key;

    key.time = time;
    key.view = view;
    key.mipmapLevel = 0;

    ComponentsNeededResults & v = cache._componentsNeededCache[key];
    v.neededComps = neededComps;
    v.passThroughTime = passThroughTime;
    v.passThroughView = passThroughView;
    v.passThroughInputNb = passThroughInputNb;
    v.processChannels = processChannels;
    v.processAll = processAll;
    v.passThroughPlanes = passThroughPlanes;

}

bool
ActionsCache::getRoDResult(U64 hash,
                           double time,
                           ViewIdx view,
                           unsigned int mipmapLevel,
                           RectD* rod)
{
    QMutexLocker l(&_cacheMutex);

    for (std::list<ActionsCacheInstance>::iterator it = _instances.begin(); it != _instances.end(); ++it) {
        if (it->_hash == hash) {
            ActionKey key;
            key.time = time;
            key.view = view;
            key.mipmapLevel = mipmapLevel;

            RoDCacheMap::const_iterator found = it->_rodCache.find(key);
            if ( found != it->_rodCache.end() ) {
                *rod = found->second;

                return true;
            }

            return false;
        }
    }

    return false;
}

void
ActionsCache::setRoDResult(U64 hash,
                           double time,
                           ViewIdx view,
                           unsigned int mipmapLevel,
                           const RectD & rod)
{
    if ( GraphDepthGuard::hasFailed() ) {
        // computed while the graph was too deep (#1440): it may be wrong, never cache it
        return;
    }
    QMutexLocker l(&_cacheMutex);
    ActionsCacheInstance & cache = getOrCreateActionCache(hash);
    ActionKey key;

    key.time = time;
    key.view = view;
    key.mipmapLevel = mipmapLevel;

    cache._rodCache[key] = rod;
}

bool
ActionsCache::getFramesNeededResult(U64 hash,
                                    double time,
                                    ViewIdx view,
                                    unsigned int mipmapLevel,
                                    FramesNeededMap* framesNeeded)
{
    QMutexLocker l(&_cacheMutex);

    for (std::list<ActionsCacheInstance>::iterator it = _instances.begin(); it != _instances.end(); ++it) {
        if (it->_hash == hash) {
            ActionKey key;
            key.time = time;
            key.view = view;
            key.mipmapLevel = mipmapLevel;

            FramesNeededCacheMap::const_iterator found = it->_framesNeededCache.find(key);
            if ( found != it->_framesNeededCache.end() ) {
                *framesNeeded = found->second;

                return true;
            }

            return false;
        }
    }

    return false;
}

void
ActionsCache::setFramesNeededResult(U64 hash,
                                    double time,
                                    ViewIdx view,
                                    unsigned int mipmapLevel,
                                    const FramesNeededMap & framesNeeded)
{
    if ( GraphDepthGuard::hasFailed() ) {
        // computed while the graph was too deep (#1440): it may be wrong, never cache it
        return;
    }
    QMutexLocker l(&_cacheMutex);
    ActionsCacheInstance & cache = getOrCreateActionCache(hash);
    ActionKey key;

    key.time = time;
    key.view = view;
    key.mipmapLevel = mipmapLevel;

    cache._framesNeededCache[key] = framesNeeded;
}

bool
ActionsCache::getTimeDomainResult(U64 hash,
                                  double *first,
                                  double* last)
{
    QMutexLocker l(&_cacheMutex);

    for (std::list<ActionsCacheInstance>::iterator it = _instances.begin(); it != _instances.end(); ++it) {
        if ( (it->_hash == hash) && it->_timeDomainSet ) {
            *first = it->_timeDomain.min;
            *last = it->_timeDomain.max;

            return true;
        }
    }

    return false;
}

void
ActionsCache::setTimeDomainResult(U64 hash,
                                  double first,
                                  double last)
{
    if ( GraphDepthGuard::hasFailed() ) {
        // computed while the graph was too deep (#1440): it may be wrong, never cache it
        return;
    }
    QMutexLocker l(&_cacheMutex);
    ActionsCacheInstance & cache = getOrCreateActionCache(hash);

    cache._timeDomainSet = true;
    cache._timeDomain.min = first;
    cache._timeDomain.max = last;
}

EffectInstance::RenderArgs::RenderArgs()
    : rod()
    , regionOfInterestResults()
    , renderWindowPixel()
    , time(0)
    , view(0)
    , validArgs(false)
    , isIdentity(false)
    , identityTime(0)
    , identityInput()
    , inputImages()
    , outputPlanes()
    , outputPlaneBeingRendered()
    , firstFrame(0)
    , lastFrame(0)
    , transformRedirections()
    , isDoingGPURender(false)
    , isDoingOpenGLRender(false)
    , gpuInputFailed(false)
{
}

EffectInstance::RenderArgs::RenderArgs(const RenderArgs & o)
    : rod(o.rod)
    , regionOfInterestResults(o.regionOfInterestResults)
    , renderWindowPixel(o.renderWindowPixel)
    , time(o.time)
    , view(o.view)
    , validArgs(o.validArgs)
    , isIdentity(o.isIdentity)
    , identityTime(o.identityTime)
    , identityInput(o.identityInput)
    , inputImages(o.inputImages)
    , outputPlanes(o.outputPlanes)
    , outputPlaneBeingRendered(o.outputPlaneBeingRendered)
    , firstFrame(o.firstFrame)
    , lastFrame(o.lastFrame)
    , transformRedirections(o.transformRedirections)
    , isDoingGPURender(o.isDoingGPURender)
    , isDoingOpenGLRender(o.isDoingOpenGLRender)
    , gpuInputFailed(o.gpuInputFailed)
{
}

EffectInstance::RenderArgs&
EffectInstance::RenderArgs::operator=(const RenderArgs & o)
{
    //if (this != &other) { // self-assignment check expected
    rod = o.rod;
    regionOfInterestResults = o.regionOfInterestResults;
    renderWindowPixel = o.renderWindowPixel;
    time = o.time;
    view = o.view;
    validArgs = o.validArgs;
    isIdentity = o.isIdentity;
    identityTime = o.identityTime;
    identityInput = o.identityInput;
    inputImages = o.inputImages;
    outputPlanes = o.outputPlanes;
    outputPlaneBeingRendered = o.outputPlaneBeingRendered;
    firstFrame = o.firstFrame;
    lastFrame = o.lastFrame;
    transformRedirections = o.transformRedirections;
    isDoingGPURender = o.isDoingGPURender;
    isDoingOpenGLRender = o.isDoingOpenGLRender;
    gpuInputFailed = o.gpuInputFailed;
    //}
    return *this;
}

EffectInstance::Implementation::Implementation(EffectInstance* publicInterface)
    : _publicInterface(publicInterface)
    , tlsData()
    , duringInteractActionMutex()
    , duringInteractAction(false)
    , pluginMemoryChunksMutex()
    , pluginMemoryChunks()
    , supportsRenderScale(eSupportsMaybe)
    , actionsCache()
#if NATRON_ENABLE_TRIMAP
    , imagesBeingRenderedMutex()
    , imagesBeingRendered()
#endif
    , overlaySlaves()
    , metadataMutex()
    , metadata()
    , runningClipPreferences(false)
    , overlaysViewport(0)
    , mainInstance(0)
    , isDoingInstanceSafeRender(false)
    , renderClonesMutex()
    , renderClonesPool()
    , mustSyncPrivateData(false)
{
    tlsData = std::make_shared<TLSHolder<EffectTLSData> >();
    actionsCache = std::make_shared<ActionsCache>(appPTR->getHardwareIdealThreadCount() * 2);
}

EffectInstance::Implementation::Implementation(const Implementation& other)
: _publicInterface(0)
, tlsData(other.tlsData)
, duringInteractActionMutex()
, duringInteractAction(other.duringInteractAction)
, pluginMemoryChunksMutex()
, pluginMemoryChunks()
, supportsRenderScale(other.supportsRenderScale)
, actionsCache(other.actionsCache)
#if NATRON_ENABLE_TRIMAP
, imagesBeingRenderedMutex()
, imagesBeingRendered()
#endif
, overlaySlaves(other.overlaySlaves)
, metadataMutex()
, metadata(other.metadata)
, runningClipPreferences(other.runningClipPreferences)
, overlaysViewport(other.overlaysViewport)
, mainInstance(other._publicInterface)
, isDoingInstanceSafeRender(false)
, renderClonesMutex()
, renderClonesPool()
{

}

void
EffectInstance::Implementation::runChangedParamCallback(KnobI* k,
                                                        bool userEdited,
                                                        const std::string & callback,
                                                        bool nameOnly)
{
    std::vector<std::string> args;
    std::string error;

    if ( !k || (k->getName() == "onParamChanged") ) {
        return;
    }
    try {
        NATRON_PYTHON_NAMESPACE::getFunctionArguments(callback, &error, &args, nameOnly);
    } catch (const std::exception& e) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Failed to get signature of onParamChanged callback: %1").arg( QString::fromUtf8( e.what() ) ).toStdString() );

        return;
    }

    if ( !error.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Failed to get signature of onParamChanged callback: %1").arg( QString::fromUtf8( error.c_str() ) ).toStdString() );

        return;
    }

    std::string signatureError;
    signatureError.append( tr("The param changed callback supports the following signature(s):").toStdString() );
    signatureError.append("\n- callback(thisParam, thisNode, thisGroup, app, userEdited)");
    if (args.size() != 5) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Wrong signature of onParamChanged callback: %1").arg( QString::fromUtf8( signatureError.c_str() ) ).toStdString() );

        return;
    }

    if ( ( (args[0] != "thisParam") || (args[1] != "thisNode") || (args[2] != "thisGroup") || (args[3] != "app") || (args[4] != "userEdited") ) ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Wrong signature of onParamChanged callback: %1").arg( QString::fromUtf8( signatureError.c_str() ) ).toStdString() );

        return;
    }

    std::string appID = _publicInterface->getApp()->getAppIDString();

    assert(k);
    std::string thisNodeVar = appID + ".";
    thisNodeVar.append( _publicInterface->getNode()->getFullyQualifiedName() );

    NodeCollectionPtr collection = _publicInterface->getNode()->getGroup();
    assert(collection);
    if (!collection) {
        return;
    }

    std::string thisGroupVar;
    NodeGroup* isParentGrp = dynamic_cast<NodeGroup*>( collection.get() );
    if (isParentGrp) {
        std::string nodeName = isParentGrp->getNode()->getFullyQualifiedName();
        std::string nodeFullName = appID + "." + nodeName;
        thisGroupVar = nodeFullName;
    } else {
        thisGroupVar = appID;
    }

    bool alreadyDefined = false;
    const PythonObjectRef nodeObj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(thisNodeVar, NATRON_PYTHON_NAMESPACE::getMainModule(), &alreadyDefined);
    if ( !nodeObj.get() || !alreadyDefined ) {
        return;
    }

    {
        PythonGILLocker pgl;
        
        if (!PyObject_HasAttrString( nodeObj.get(), k->getName().c_str() ) ) {
            return;
        }
    }

    // thisParam, as the expressions get it (KnobHelperPrivate::declarePythonVariables()): the attribute of the node
    // when it is this parameter, the object that thisNode.<name> gives, so that the callbacks of Natron 2.5 can test
    // thisParam == thisNode.<name> (Param has no __eq__, and getParam() makes a new object at each call); the
    // parameter by its script name otherwise, since a parameter named after another Python attribute of its node (a
    // method of Effect such as getParam, a node of its group) has no attribute of its own, and the attribute of that
    // name is that other object (#2615). The name may be a Python keyword (Node::declarePythonFields())
    const std::string& name = k->getName();
    const std::string thisParamVar = ( _publicInterface->getNode()->getPythonAttribute(name, name) == Node::ePythonAttributeParam ) ?
                                     NATRON_PYTHON_NAMESPACE::pythonGetAttr(thisNodeVar, name) :
                                     thisNodeVar + ".getParam(\"" + name + "\")";
    std::stringstream ss;
    ss << callback << "(" << thisParamVar << "," << thisNodeVar << "," << thisGroupVar << "," << appID << ",";
    if (userEdited) {
        ss << "True";
    } else {
        ss << "False";
    }
    ss << ")\n";

    std::string script = ss.str();
    std::string err;
    std::string output;
    Node::PythonCallbackScope callbackScope;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Failed to execute onParamChanged callback: %1").arg( QString::fromUtf8( err.c_str() ) ).toStdString() );
    } else {
        if ( !output.empty() ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
        }
    }
} // EffectInstance::Implementation::runChangedParamCallback

void
EffectInstance::Implementation::setDuringInteractAction(bool b)
{
    QWriteLocker l(&duringInteractActionMutex);

    duringInteractAction = b;
}

#if NATRON_ENABLE_TRIMAP
void
EffectInstance::Implementation::markImageAsBeingRendered(const ImagePtr & img, const RectI& roi, std::list<RectI>* restToRender, bool *renderedElsewhere,
                                                         std::size_t* knownReplacements)
{
    *knownReplacements = 0;
    if ( !img->usesBitMap() ) {
        return;
    }

    ImageBeingRenderedPtr ibr;
    {
        // Take the reference under imagesBeingRenderedMutex, where the entry is erased: otherwise
        // unmarkImageAsBeingRendered() could drop the count to 0 and erase the entry in between, and this
        // thread would use a detached entry while another thread creates a new one for the same image (#1127).
        QMutexLocker k(&imagesBeingRenderedMutex);
        ImageBeingRenderedMap::iterator found = imagesBeingRendered.find(img);
        if ( found != imagesBeingRendered.end() ) {
            ibr = found->second;
        } else {
            ibr = std::make_shared<Implementation::ImageBeingRendered>();
            imagesBeingRendered.insert( std::make_pair(img, ibr) );
        }
        ++ibr->refCount;
    }

    // Look for the pixels left to render and mark them, atomically with respect to the other threads, and to the copies
    // of img (Image::markForRenderingCountingReplacements())
    QMutexLocker k2(&ibr->lock);
    *knownReplacements = img->markForRenderingCountingReplacements(roi, restToRender, renderedElsewhere);
}

void
EffectInstance::Implementation::releaseImageRects(const ImagePtr & img,
                                                  const std::list<RectI>& rects,
                                                  bool rendered,
                                                  std::size_t knownReplacements)
{
    if ( !img->usesBitMap() || rects.empty() ) {
        return;
    }
    // These pixels belong to this thread (PIXEL_UNAVAILABLE): no need to hold ibr->lock to change them.
    for (std::list<RectI>::const_iterator it = rects.begin(); it != rects.end(); ++it) {
        if (rendered) {
            img->markForRendered(*it);
        } else {
            img->clearBitmap(*it);
        }
    }
    wakeWaitingRenders(img);
    // after the marks above: a copy made from now on has them (#2556)
    std::list<ImagePtr> forwardedTo;
    img->forwardRenderedPixels(rects, rendered, knownReplacements, &forwardedTo);
    for (std::list<ImagePtr>::const_iterator it = forwardedTo.begin(); it != forwardedTo.end(); ++it) {
        wakeWaitingRenders(*it);
    }
}

void
EffectInstance::Implementation::wakeWaitingRenders(const ImagePtr & img)
{
    ImageBeingRenderedPtr ibr;
    {
        QMutexLocker k(&imagesBeingRenderedMutex);
        ImageBeingRenderedMap::iterator found = imagesBeingRendered.find(img);
        if ( found != imagesBeingRendered.end() ) {
            ibr = found->second;
        }
    }
    if (ibr) {
        QMutexLocker kk(&ibr->lock);
        ibr->cond.wakeAll();
    }
}

bool
EffectInstance::Implementation::othersRender(const ImagePtr & img)
{
    QMutexLocker k(&imagesBeingRenderedMutex);
    ImageBeingRenderedMap::iterator found = imagesBeingRendered.find(img);
    if ( (found != imagesBeingRendered.end()) && (found->second->refCount > 1) ) {
        return true;
    }
    // the renders of the images that img replaced give it the pixels that they render (Image::forwardRenderedPixels()),
    // before they drop their reference
    const std::vector<ImagePtr> replaced = img->getReplacedImages();
    for (std::vector<ImagePtr>::const_iterator it = replaced.begin(); it != replaced.end(); ++it) {
        found = imagesBeingRendered.find(*it);
        if ( (found != imagesBeingRendered.end()) && (found->second->refCount > 0) ) {
            return true;
        }
    }

    return false;
}

bool
EffectInstance::Implementation::clearPixelsThatNoRenderOwns(const ImagePtr & img,
                                                            const ImageBeingRenderedPtr & ibr,
                                                            const RectI & roi)
{
    // ibr->lock, which a render that marks pixels of img holds (markImageAsBeingRendered()), then
    // imagesBeingRenderedMutex (othersRender()): nobody blocks on ibr->lock while holding imagesBeingRenderedMutex
    QMutexLocker k(&ibr->lock);
    if ( othersRender(img) ) {
        return true;
    }
    if ( const std::size_t cleared = img->clearPixelsBeingRendered(roi) ) {
        // no render should leave pixels being rendered: a lost hand-over to a copy (Image::forwardRenderedPixels())
        qDebug() << _publicInterface->getScriptName_mt_safe().c_str() << ":" << cleared
                 << "pixels marked as being rendered by no render were marked as not rendered";
    }

    return false;
}

bool
EffectInstance::Implementation::waitForImageBeingRenderedElsewhere(const RectI & roi,
                                                                            const ImagePtr & img)
{
    if ( !img->usesBitMap() ) {
        return true;
    }
    ImageBeingRenderedPtr ibr;
    {
        QMutexLocker k(&imagesBeingRenderedMutex);
        ImageBeingRenderedMap::iterator found = imagesBeingRendered.find(img);
        if ( found != imagesBeingRendered.end() ) {
            ibr = found->second;
        }
    }
    // The portions of roi out of the image bounds are always returned as "left to render"
    const RectI roiInBounds = roi.intersect( img->getBounds() );
    std::list<RectI> restToRender;
    bool isBeingRenderedElseWhere = false;
    img->getRestToRender_trimap(roiInBounds, restToRender, &isBeingRenderedElseWhere);
    bool ab = _publicInterface->aborted();
    // ibr->lock is not held while reading the bitmap (which takes the image lock): a wake-up can be
    // missed, hence the timed wait. The pixels may also be rendered into an image that img replaced (#2556), whose
    // render gives them to img (othersRender()). Once no other thread renders, the bitmap is read once more: the last
    // one marked its pixels before it dropped its reference. Pixels still being rendered then have no render that owns
    // them, which no render should leave: they are marked "not rendered", for the caller to render, rather than make
    // every render of these pixels fail.
    while (ibr && !ab && isBeingRenderedElseWhere) {
        bool others = othersRender(img);
        if (others) {
            QMutexLocker kk(&ibr->lock);
            ibr->cond.wait(kk.mutex(), 50);
        } else {
            others = clearPixelsThatNoRenderOwns(img, ibr, roiInBounds);
        }
        restToRender.clear();
        isBeingRenderedElseWhere = false;
        img->getRestToRender_trimap(roiInBounds, restToRender, &isBeingRenderedElseWhere);
        ab = _publicInterface->aborted();
        if (!others) {
            break;
        }
    }

    return restToRender.empty() && !isBeingRenderedElseWhere && !ab;
}

void
EffectInstance::Implementation::unmarkImageAsBeingRendered(const ImagePtr & img)
{
    if ( !img->usesBitMap() ) {
        return;
    }
    ImageBeingRenderedPtr ibr;
    {
        QMutexLocker k(&imagesBeingRenderedMutex);
        ImageBeingRenderedMap::iterator found = imagesBeingRendered.find(img);
        if ( found == imagesBeingRendered.end() ) {
            assert(false); // this thread holds a reference
            return;
        }
        ibr = found->second;
        if (--ibr->refCount == 0) {
            imagesBeingRendered.erase(found);
        }
    }
    // The threads waiting until they are the only user of the image may stop waiting
    QMutexLocker kk(&ibr->lock);
    ibr->cond.wakeAll();
}

#endif \
    // if NATRON_ENABLE_TRIMAP


EffectInstance::Implementation::ScopedRenderArgs::ScopedRenderArgs(const EffectTLSDataPtr& tlsData,
                                                                   const RectD & rod,
                                                                   const RectI & renderWindow,
                                                                   double time,
                                                                   ViewIdx view,
                                                                   bool isIdentity,
                                                                   double identityTime,
                                                                   const EffectInstancePtr& identityInput,
                                                                   const ComponentsNeededMapPtr& compsNeeded,
                                                                   const EffectInstance::InputImagesMap& inputImages,
                                                                   const RoIMap & roiMap,
                                                                   int firstFrame,
                                                                   int lastFrame,
                                                                   bool isDoingGPURender,
                                                                   bool isDoingOpenGLRender)
    : tlsData(tlsData)
{
    tlsData->currentRenderArgs.rod = rod;
    tlsData->currentRenderArgs.renderWindowPixel = renderWindow;
    tlsData->currentRenderArgs.time = time;
    tlsData->currentRenderArgs.view = view;
    tlsData->currentRenderArgs.isIdentity = isIdentity;
    tlsData->currentRenderArgs.identityTime = identityTime;
    tlsData->currentRenderArgs.identityInput = identityInput;
    tlsData->currentRenderArgs.compsNeeded = compsNeeded;
    tlsData->currentRenderArgs.inputImages.insert( inputImages.begin(), inputImages.end() );
    tlsData->currentRenderArgs.regionOfInterestResults = roiMap;
    tlsData->currentRenderArgs.firstFrame = firstFrame;
    tlsData->currentRenderArgs.lastFrame = lastFrame;
    tlsData->currentRenderArgs.isDoingGPURender = isDoingGPURender;
    tlsData->currentRenderArgs.isDoingOpenGLRender = isDoingOpenGLRender;
    tlsData->currentRenderArgs.gpuInputFailed = false;

    tlsData->currentRenderArgs.validArgs = true;
}

EffectInstance::Implementation::ScopedRenderArgs::ScopedRenderArgs(const EffectTLSDataPtr& tlsData,
                                                                   const EffectTLSDataPtr& otherThreadData)
    : tlsData(tlsData)
{
    tlsData->currentRenderArgs = otherThreadData->currentRenderArgs;
}

namespace {
// EffectInstance::setTileEndHookOfThisThreadForTesting(): armed is false in the renders, but for the tests
std::atomic<bool> gTileEndHookArmed(false);
std::mutex gTileEndHookMutex;
void (*gTileEndHook)() = nullptr;
std::thread::id gTileEndHookThread;
} // anonymous namespace

void
EffectInstance::setTileEndHookOfThisThreadForTesting( void (*hook)() )
{
    std::lock_guard<std::mutex> l(gTileEndHookMutex);

    gTileEndHook = hook;
    gTileEndHookThread = std::this_thread::get_id();
    gTileEndHookArmed = (hook != nullptr);
}

EffectInstance::Implementation::ScopedRenderArgs::~ScopedRenderArgs()
{
    assert(tlsData);
    if (gTileEndHookArmed) {
        void (*hook)() = nullptr;
        {
            std::lock_guard<std::mutex> l(gTileEndHookMutex);
            if ( gTileEndHook && (gTileEndHookThread == std::this_thread::get_id()) ) {
                hook = gTileEndHook;
                gTileEndHook = nullptr;
                gTileEndHookArmed = false;
            }
        }
        if (hook) {
            hook();
        }
    }
    tlsData->currentRenderArgs.outputPlanes.clear();
    tlsData->currentRenderArgs.inputImages.clear();
    // The input effects: the thread-local storage would keep them alive after the render, e.g. the effect of a node
    // deleted since, which would then be destroyed when this thread cleans up its storage, maybe on a render thread
    // (#1861)
    tlsData->currentRenderArgs.regionOfInterestResults.clear();
    tlsData->currentRenderArgs.identityInput.reset();
    tlsData->currentRenderArgs.validArgs = false;
}

EffectInstance::Implementation::ScopedFrameArgs::ScopedFrameArgs(const EffectTLSDataPtr& tlsData,
                                                                 const ParallelRenderArgsPtr& frameArgs)
    : _tlsData(tlsData)
    , _frameArgs(frameArgs)
{
    assert(_tlsData && _frameArgs);
    _tlsData->frameArgs.push_back(_frameArgs);
}

EffectInstance::Implementation::ScopedFrameArgs::~ScopedFrameArgs()
{
    // The render args set on this thread after these are removed before them (ParallelRenderArgsSetter, ScopedFrameArgs)
    std::list<ParallelRenderArgsPtr>& frameArgs = _tlsData->frameArgs;
    assert( !frameArgs.empty() && (frameArgs.back() == _frameArgs) );
    const std::list<ParallelRenderArgsPtr>::reverse_iterator found = std::find(frameArgs.rbegin(), frameArgs.rend(), _frameArgs);
    if ( found != frameArgs.rend() ) {
        frameArgs.erase( std::next(found).base() );
    }
}

void
EffectInstance::Implementation::addInputImageTempPointer(int inputNb,
                                                         const ImagePtr & img)
{
    EffectTLSDataPtr tls = getTLSData();

    if (!tls) {
        return;
    }
    tls->currentRenderArgs.inputImages[inputNb].push_back(img);
}

void
EffectInstance::Implementation::clearInputImagePointers()
{
    EffectTLSDataPtr tls = getTLSData();

    if (!tls) {
        return;
    }
    tls->currentRenderArgs.inputImages.clear();
}

EffectInstance::EffectTLSDataPtr
EffectInstance::Implementation::getTLSData() const
{
    ParallelRenderArgsSetter::useTLSOf(_publicInterface);

    return tlsData->getTLSData();
}

EffectInstance::EffectTLSDataPtr
EffectInstance::Implementation::peekTLSData() const
{
    return tlsData->getTLSData();
}

EffectInstance::EffectTLSDataPtr
EffectInstance::Implementation::getOrCreateTLSData() const
{
    ParallelRenderArgsSetter::useTLSOf(_publicInterface);

    return tlsData->getOrCreateTLSData();
}

NATRON_NAMESPACE_EXIT


