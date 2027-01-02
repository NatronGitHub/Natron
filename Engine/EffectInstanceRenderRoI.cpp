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
#include <optional>
#include <sstream>
#include <algorithm> // min, max
#include <bitset>
#include <limits>
#include <fstream>
#include <cassert>
#include <new> // std::bad_alloc
#include <stdexcept>
#include <sstream> // stringstream

#include <QThreadPool>
#include <QReadWriteLock>
#include <QCoreApplication>
#include <QDateTime>
#include <QStringList>
#include <QtConcurrentMap> // QtConcurrent
#include <QtConcurrentRun> // QtConcurrent

#include "Global/QtCompat.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/BlockingBackgroundRender.h"
#include "Engine/DiskCacheNode.h"
#include "Engine/Cache.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Log.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPUOnlyInChain.h"
#include "Engine/GPURender.h"
#include "Engine/GraphDepthGuard.h"
#include "Engine/Plugin.h"
#include "Engine/PluginMemory.h"
#include "Engine/Project.h"
#include "Engine/RenderStats.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/Settings.h"
#include "Engine/Timer.h"
#include "Engine/Transform.h"
#include "Engine/ThreadPool.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

//#define NATRON_ALWAYS_ALLOCATE_FULL_IMAGE_BOUNDS

NATRON_NAMESPACE_ENTER

/*
 * @brief Split all rects to render in smaller rects and check if each one of them is identity.
 * For identity rectangles, we just call renderRoI again on the identity input in the tiledRenderingFunctor.
 * For non-identity rectangles, compute the bounding box of them and render it
 */
static void
optimizeRectsToRender(EffectInstance* self,
                      const RectI & inputsRoDIntersection,
                      const std::list<RectI> & rectsToRender,
                      const double time,
                      const ViewIdx view,
                      const RenderScale & renderMappedScale,
                      std::list<EffectInstance::RectToRender>* finalRectsToRender)
{
    for (std::list<RectI>::const_iterator it = rectsToRender.begin(); it != rectsToRender.end(); ++it) {
        std::vector<RectI> splits = it->splitIntoSmallerRects(0);
        EffectInstance::RectToRender nonIdentityRect;
        nonIdentityRect.isIdentity = false;
        nonIdentityRect.identityTime = 0;
        nonIdentityRect.rect.x1 = std::numeric_limits<int>::max();
        nonIdentityRect.rect.x2 = std::numeric_limits<int>::min();
        nonIdentityRect.rect.y1 = std::numeric_limits<int>::max();
        nonIdentityRect.rect.y2 = std::numeric_limits<int>::min();

        bool nonIdentityRectSet = false;
        for (std::size_t i = 0; i < splits.size(); ++i) {
            double identityInputTime = 0.;
            int identityInputNb = -1;
            bool identity = false;
            ViewIdx inputIdentityView(view);
            if ( !splits[i].intersects(inputsRoDIntersection) ) {
                identity = self->isIdentity_public(false, 0, time, renderMappedScale, splits[i], view, &identityInputTime, &inputIdentityView, &identityInputNb);
            } else {
                identity = false;
            }

            if (identity) {
                EffectInstance::RectToRender r;
                r.isIdentity = true;

                // Walk along the identity branch until we find the non identity input, or NULL in we case we will
                // just render black and transparent
                EffectInstancePtr identityInput = self->getInput(identityInputNb);
                if (identityInput) {
                    for (;; ) {
                        identity = identityInput->isIdentity_public(false, 0, time, renderMappedScale, splits[i], view, &identityInputTime, &inputIdentityView,  &identityInputNb);
                        if ( !identity || (identityInputNb == -2) ) {
                            break;
                        }
                        EffectInstancePtr subIdentityInput = identityInput->getInput(identityInputNb);
                        if (subIdentityInput == identityInput) {
                            break;
                        }

                        identityInput = subIdentityInput;
                        if (!subIdentityInput) {
                            break;
                        }
                    }
                }
                r.identityInput = identityInput;
                r.identityTime = identityInputTime;
                r.identityView = inputIdentityView;
                r.rect = splits[i];
                finalRectsToRender->push_back(r);
            } else {
                nonIdentityRectSet = true;
                nonIdentityRect.rect.x1 = std::min(splits[i].x1, nonIdentityRect.rect.x1);
                nonIdentityRect.rect.x2 = std::max(splits[i].x2, nonIdentityRect.rect.x2);
                nonIdentityRect.rect.y1 = std::min(splits[i].y1, nonIdentityRect.rect.y1);
                nonIdentityRect.rect.y2 = std::max(splits[i].y2, nonIdentityRect.rect.y2);
            }
        }
        if (nonIdentityRectSet) {
            finalRectsToRender->push_back(nonIdentityRect);
        }
    }
} // optimizeRectsToRender

ImagePtr
EffectInstance::convertPlanesFormatsIfNeeded(const AppInstancePtr& app,
                                             const ImagePtr& inputImage,
                                             const RectI& roi,
                                             const ImagePlaneDesc& targetComponents,
                                             ImageBitDepthEnum targetDepth,
                                             bool useAlpha0ForRGBToRGBAConversion,
                                             AlphaToColorEnum alphaToColor,
                                             ImagePremultiplicationEnum outputPremult,
                                             int channelForAlpha)
{
    bool imageConversionNeeded = ( /*!targetIsMultiPlanar &&*/ targetComponents.getNumComponents() != inputImage->getComponents().getNumComponents() ) || targetDepth != inputImage->getBitDepth();

    if (!imageConversionNeeded) {
        return inputImage;
    } else {
        // (if it stayed on the GPU)
        OpenGLFrameLease::ensureRAM(inputImage);

        /**
         * Lock the downscaled image so it cannot be resized while creating the temp image and calling convertToFormat.
         **/
        Image::ReadAccess acc = inputImage->getReadRights();
        RectI bounds = inputImage->getBounds();
        ImagePtr tmp = std::make_shared<Image>(targetComponents,
                                                 inputImage->getRoD(),
                                                 bounds,
                                                 inputImage->getMipmapLevel(),
                                                 inputImage->getPixelAspectRatio(),
                                                 targetDepth,
                                                 inputImage->getPremultiplication(),
                                                 inputImage->getFieldingOrder(),
                                                 false);

        // A plane converted to another plane (a layer to the color plane, the reverse, or another layer) is not the
        // source's cache entry, which an ImageKey (which has no plane) would name: it gets a key of its own, made from
        // the source's and the conversion, so that a lookup of the source in the input images of a render
        // (getImageFromCacheAndConvertIfNeeded()) never takes it for an image of the source (a layer mapped to the
        // color plane would pass for the source's color plane), and kOfxImagePropUniqueIdentifier tells it from the
        // source and from the other layers of the source (#2609). A conversion that keeps the plane (another depth, or
        // another color plane: RGBA to Alpha or RGB, as all the color planes are kNatronColorPlaneID) keeps the
        // source's key: it is still that plane of the source, and the input images of a render hold such conversions
        // (renderRoI() returns the planes asked), which a lookup of the source must find, else a node whose output is
        // not cached renders it again.
        if ( inputImage->getComponents().getPlaneID() != targetComponents.getPlaneID() ) {
            ImageKey key = inputImage->getKey();
            Hash64 hash;
            hash.append(key._nodeHashKey);
            Hash64_appendQString( &hash, QString::fromUtf8( inputImage->getComponents().getPlaneID().c_str() ) );
            Hash64_appendQString( &hash, QString::fromUtf8( inputImage->getComponents().getChannelsLabel().c_str() ) );
            Hash64_appendQString( &hash, QString::fromUtf8( targetComponents.getPlaneID().c_str() ) );
            Hash64_appendQString( &hash, QString::fromUtf8( targetComponents.getChannelsLabel().c_str() ) );
            hash.append( (int)targetDepth );
            hash.append(useAlpha0ForRGBToRGBAConversion);
            hash.append( (int)alphaToColor );
            hash.append( (int)outputPremult );
            hash.append(channelForAlpha);
            hash.computeHash();
            key._nodeHashKey = hash.value();
            key.resetHash();
            tmp->setKey(key);
        } else {
            tmp->setKey(inputImage->getKey());
        }
        const RectI clippedRoi = roi.intersect(bounds);

        bool unPremultIfNeeded = outputPremult == eImagePremultiplicationPremultiplied && inputImage->getComponentsCount() == 4 && tmp->getComponentsCount() == 3;

        if (useAlpha0ForRGBToRGBAConversion) {
            inputImage->convertToFormatAlpha0( clippedRoi,
                                               app->getDefaultColorSpaceForBitDepth( inputImage->getBitDepth() ),
                                               app->getDefaultColorSpaceForBitDepth(targetDepth),
                                               channelForAlpha, false, unPremultIfNeeded, alphaToColor, tmp.get() );
        } else {
            inputImage->convertToFormat( clippedRoi,
                                         app->getDefaultColorSpaceForBitDepth( inputImage->getBitDepth() ),
                                         app->getDefaultColorSpaceForBitDepth(targetDepth),
                                         channelForAlpha, false, unPremultIfNeeded, alphaToColor, tmp.get() );
        }

        return tmp;
    }
}

#if NATRON_ENABLE_TRIMAP
/**
 * @brief Marks the pixels of the RoI left to render as being rendered by this thread in the bitmaps of the
 * images of all planes, and releases them when destroyed: as rendered if setRendered() was called, as not
 * rendered otherwise (render aborted or failed, exception...).
 **/
class ImageBitMapMarker_RAII
{
    struct MarkedImage
    {
        ImagePtr image;
        std::list<RectI> rects; // the rectangles of image marked as being rendered by this thread
        std::size_t knownReplacements = 0; // the copies that had replaced image then (releaseImageRects())
    };

    std::list<MarkedImage> _images;
    RectI _roi;
    EffectInstance* _effect;
    std::list<RectI> _rectsToRender; // the rectangles of all planes
    bool _isBeingRenderedElseWhere;
    bool _rendered;
    bool _released;

public:

    ImageBitMapMarker_RAII(const std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>& image,
                           bool renderFullScale,
                           const RectI& roi,
                           EffectInstance* effect)
    : _images()
    , _roi(roi)
    , _effect(effect)
    , _rectsToRender()
    , _isBeingRenderedElseWhere(false)
    , _rendered(false)
    , _released(false)
    {
        for (std::map<ImagePlaneDesc,EffectInstance::PlaneToRender>::const_iterator it = image.begin(); it != image.end(); ++it) {
            const ImagePtr& cacheImage = renderFullScale ? it->second.fullscaleImage : it->second.downscaleImage;
            if (cacheImage && cacheImage->usesBitMap()) {
                MarkedImage m;
                m.image = cacheImage;
                bool renderedElsewhere = false;
                _effect->_imp->markImageAsBeingRendered(cacheImage, roi, &m.rects, &renderedElsewhere, &m.knownReplacements);
                _isBeingRenderedElseWhere |= renderedElsewhere;
                _rectsToRender.insert( _rectsToRender.end(), m.rects.begin(), m.rects.end() );
                _images.push_back(m);
            }
        }
    }

    /// The rectangles to render, for all planes
    const std::list<RectI>& getRectsToRender() const
    {
        return _rectsToRender;
    }

    /// true if other threads are rendering parts of the RoI: waitForPendingRegions() waits for them
    bool isBeingRenderedElsewhere() const
    {
        return _isBeingRenderedElseWhere;
    }

    /// Call when the rectangles returned by getRectsToRender() were successfully rendered
    void setRendered()
    {
        _rendered = true;
    }

    /**
     * @brief Release the rectangles marked by this thread (see the destructor), then wait for the portions of
     * the RoI that other threads are rendering.
     * The rectangles must be released before waiting: otherwise they would still be PIXEL_UNAVAILABLE, and
     * this thread would wait for its own pixels, possibly forever (#811).
     * Returns false if some pixels of the RoI are still not rendered (another thread released pixels without
     * rendering them, or the render was aborted): the caller must render them.
     **/
    bool waitForPendingRegions()
    {
        if (!_isBeingRenderedElseWhere) {
            return true;
        }
        release();
        bool complete = true;
        for (std::list<MarkedImage>::const_iterator it = _images.begin(); it != _images.end(); ++it) {
            if ( !_effect->_imp->waitForImageBeingRenderedElsewhere(_roi, it->image) ) {
                complete = false;
            }
        }

        return complete;
    }

    ~ImageBitMapMarker_RAII()
    {
        release();
        for (std::list<MarkedImage>::const_iterator it = _images.begin(); it != _images.end(); ++it) {
            _effect->_imp->unmarkImageAsBeingRendered(it->image);
        }
    }

private:

    void release()
    {
        if (_released) {
            return;
        }
        _released = true;
        for (std::list<MarkedImage>::const_iterator it = _images.begin(); it != _images.end(); ++it) {
            _effect->_imp->releaseImageRects(it->image, it->rects, _rendered, it->knownReplacements);
        }
    }
};
#endif // #if NATRON_ENABLE_TRIMAP

/**
 * @brief A render lock that a thread holds while it runs the render action of an effect (#1614). Each lock guards
 * the plug-in code of the render action, not data:
 * - the node's lock (Node::getRenderInstancesSharedMutex()), for Unsafe and Instance-safe effects, and for effects
 *   without concurrent OpenGL renders that render on their main instance: the render action of the node never runs
 *   twice at the same time (on the main instance, as for an Unsafe plug-in or an effect without render clones, or
 *   on a render clone);
 * - then, for an Unsafe plug-in, the plug-in's lock (Plugin::getPluginLock(), shared by all its instances): the code
 *   of the plug-in never runs on two threads at the same time.
 *
 * The render action may render images upstream (getImage() of an image that was not rendered before the action,
 * e.g. a frame not asked for in getFramesNeeded, or an identity tile), which needs the render locks of the nodes
 * upstream, or pixels that another thread is rendering (ImageBitMapMarker_RAII). The lock order (CP.21, CP.22:
 * https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-lock,
 * https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown):
 * - node locks are taken from downstream to upstream, following the graph, and are never released during the
 *   action;
 * - a plug-in lock is taken last, and released (UpstreamRenderLockRelease) before the thread renders anything
 *   upstream or waits for the pixels of other threads, then taken again. A thread that holds a plug-in lock
 *   therefore never waits for anything upstream. The locks of Unsafe plug-ins are shared by nodes anywhere in the
 *   graph: holding one while waiting upstream could deadlock.
 * Another render of an Unsafe plug-in, on another node, may then run while an action waits in clipGetImage.
 *
 * GPU renders (#1998, #1984). The GPU resources come after the render locks in the lock order. A render action of a
 * buffer API (OpenCL, Metal, CUDA) takes a queue of the frame's device after its render locks: taking one never waits
 * (GPUFrameResources), and nobody waits for a queue (HostSupport's sessions never wait for another thread, only for GPU
 * work: their own, or, when a CUDA session frees its memory with cuMemFree, that of the device's other streams; it does
 * so only without a stream or without the device's stream-ordered allocator, else it frees with cuMemFreeAsync on its
 * own stream), so a thread that holds one follows the rules above: the renders upstream of its action may wait, and
 * its plug-in lock is released for them. An OpenGL
 * render action takes its context last, after its render locks and its effect's clip preferences (and the queues of
 * the actions it is nested in), and the outermost OpenGL action of the thread gives it back (OpenGLActionContext,
 * openfx HostSupport's ContextPool): the thread may wait for a context with its render locks held, but a thread that
 * holds a context waits for nothing that may wait for a context: no render lock, no pixels that another thread renders,
 * no other thread's work, so contexts and render locks can't deadlock (openfx HostSupport's rule for its contexts and
 * attachments). Only the frame's thread renders with a GPU: the tiles and the threads of the multi-thread suite render
 * on the CPU (OpenGLParallelWork, #1927), so they never take a context, and the instances are attached on the frame's
 * thread only; with a plug-in upstream that can't render on the CPU (ParallelRenderArgs::upstreamNeedsGPU), they run
 * on the frame's thread, one after the other. While the thread holds a context, the tiles and the multi-thread suite
 * run on that thread, under the rules below. Inside an OpenGL render action (GPURenderAction), the renders upstream
 * never wait:
 * - their render locks are only tried (RenderLock::Mode::eTryLock), they are not released, and pixels being rendered
 *   by another thread are not waited for. When an upstream render would have to wait, GPURenderAction::refuseWait()
 *   makes the effect of the action render the frame again without the GPU, as when an input texture can't be
 *   allocated (#1945), or fail if it can only render on the GPU;
 * - the plug-in lock of an OpenGL render is never released;
 * - an OpenGL action nested in an OpenGL action reuses its context; in a buffer API's action, it takes one (and may
 *   wait for it: the thread holds no context, and a queue makes no one wait). A buffer API's action nested in an
 *   OpenGL action is inside that GPURenderAction: its renders upstream don't wait either.
 *
 * The plug-in lock (PluginRenderLock) is held by the render action, not by a thread: the threads of the OFX
 * multi-thread suite that the action starts hold it with the action's thread (#2697), each one once, from before
 * the action's thread can release it (OfxHost::multiThread()) to the end of its thread function, in a RenderLock of
 * its own (SpawnedThreadRenderLock), which its renders upstream release and take again as on the action's thread.
 * The action's thread releases its own hold while it waits for them (SpawnerRenderLockRelease). The lock is free
 * when no thread holds it for the action: no code of the action runs then, as when its thread waits in clipGetImage,
 * and another render action of the plug-in may run. Without that, a thread function that rendered another node of the
 * plug-in upstream waited for the lock, which the action's thread held while it waited for the thread function.
 * A thread function that waits for another one (a barrier) while that one renders upstream still deadlocks: the lock
 * stays held by the waiting one (the plug-in's own synchronisation, which Natron can't see, as with its own mutexes).
 * The tile threads of an eRenderSafetyFullySafeFrame effect have no render lock of their own, and need none: such an
 * effect holds no render lock, and the render locks downstream that its thread holds were released (the plug-in
 * locks) or come before the locks upstream in the order (the node locks). Neither runs while the starting thread holds
 * an OpenGL context (above).
 **/
class RenderLock
{
public:
    enum class Mode
    {
        eLock, // wait for the lock
        eTryLock // don't wait: owns() is false if another thread (or render action) holds it
    };

    /// The lock of a node
    RenderLock(QMutex* mutex,
               bool releasable,
               Mode mode = Mode::eLock)
        : _mutex(mutex)
        , _pluginLock(nullptr)
        , _owner(nullptr)
        , _releasable(releasable)
        , _locked(false)
        , _previous(tCurrent)
    {
        lock(mode);
        tCurrent = this;
    }

    /// The lock of an Unsafe plug-in, for the render action of this thread: the action that already holds it on this
    /// thread, if any (a render upstream of an OpenGL action, which doesn't release it), else this one
    RenderLock(PluginRenderLock* pluginLock,
               bool releasable,
               Mode mode = Mode::eLock)
        : _mutex(nullptr)
        , _pluginLock(pluginLock)
        , _owner( ownerOnThisThread(pluginLock, this) )
        , _releasable(releasable)
        , _locked(false)
        , _previous(tCurrent)
    {
        lock(mode);
        tCurrent = this;
    }

    struct SpawnedThread {};

    /// On a thread of the multi-thread suite: the plug-in lock of the render action that started it, held for that
    /// action (see SpawnedThreadRenderLock). The action's thread holds it: taken at once.
    RenderLock(SpawnedThread,
               const RenderLock& spawner)
        : _mutex(nullptr)
        , _pluginLock(spawner._pluginLock)
        , _owner(spawner._owner)
        , _releasable(spawner._releasable)
        , _locked(false)
        , _previous(tCurrent)
    {
        assert(_pluginLock && spawner._locked);
        lock(Mode::eTryLock);
        assert(_locked);
        tCurrent = this;
    }

    RenderLock(const RenderLock&) = delete;
    RenderLock& operator=(const RenderLock&) = delete;

    ~RenderLock()
    {
        assert(tCurrent == this);
        tCurrent = _previous;
        unlock();
    }

    /// The innermost render lock of this thread (locked or released), or NULL
    static RenderLock* current()
    {
        return tCurrent;
    }

    /// Unlock, if it may be released and is locked; returns true if it was unlocked
    bool release()
    {
        if (!_releasable || !_locked) {
            return false;
        }
        unlock();

        return true;
    }

    void relock()
    {
        lock(Mode::eLock);
    }

    /// false if constructed with Mode::eTryLock and another thread held the mutex
    bool owns() const
    {
        return _locked;
    }

    /// true for the lock of an Unsafe plug-in
    bool isPluginLock() const
    {
        return _pluginLock != nullptr;
    }

private:
    static PluginRenderLock::Owner ownerOnThisThread(const PluginRenderLock* pluginLock,
                                                     const RenderLock* lock)
    {
        for (const RenderLock * held = tCurrent; held; held = held->_previous) {
            if ( (held->_pluginLock == pluginLock) && held->_locked ) {
                return held->_owner;
            }
        }

        return lock;
    }

    // _locked says whether the lock is held, across the RenderLock's lifetime: not analysed
    void lock(Mode mode) NO_THREAD_SAFETY_ANALYSIS
    {
        assert(!_locked);
        if (_pluginLock) {
            if (mode == Mode::eTryLock) {
                _locked = _pluginLock->tryLock(_owner);
            } else {
                _pluginLock->lock(_owner);
                _locked = true;
            }
        } else if (mode == Mode::eTryLock) {
            _locked = _mutex->tryLock();
        } else {
            _mutex->lock();
            _locked = true;
        }
    }

    void unlock() NO_THREAD_SAFETY_ANALYSIS
    {
        if (!_locked) {
            return;
        }
        _locked = false;
        if (_pluginLock) {
            _pluginLock->unlock(_owner);
        } else {
            _mutex->unlock();
        }
    }

    static thread_local RenderLock* tCurrent;

    QMutex* const _mutex; // the lock of a node, or NULL
    PluginRenderLock* const _pluginLock; // the lock of an Unsafe plug-in, or NULL
    const PluginRenderLock::Owner _owner; // the render action that holds _pluginLock
    const bool _releasable;
    bool _locked;
    RenderLock* const _previous;
};

thread_local RenderLock* RenderLock::tCurrent = nullptr;

RenderLock*
EffectInstance::getRenderLockForSpawnedThreads()
{
    RenderLock* lock = RenderLock::current();

    // the plug-in lock of the action that runs on this thread: a released one is that of an action downstream,
    // waiting in clipGetImage, whose code doesn't run here
    return ( lock && lock->isPluginLock() && lock->owns() ) ? lock : nullptr;
}

EffectInstance::SpawnedThreadRenderLock::SpawnedThreadRenderLock(RenderLock* spawnerLock)
    : _lock( spawnerLock ? new RenderLock(RenderLock::SpawnedThread(), *spawnerLock) : nullptr )
{
}

EffectInstance::SpawnedThreadRenderLock::~SpawnedThreadRenderLock()
{
}

namespace {
// the lock that the spawned threads hold, given to SpawnerRenderLockRelease: still the current one of this thread (what
// the action pushed since has been popped)
RenderLock*
checkedSpawnerLock(RenderLock* lock)
{
    assert( lock == EffectInstance::getRenderLockForSpawnedThreads() );

    return lock;
}
} // anonymous namespace

EffectInstance::SpawnerRenderLockRelease::SpawnerRenderLockRelease(RenderLock* lock)
    : _lock( checkedSpawnerLock(lock) )
    , _released(_lock && _lock->release())
{
}

EffectInstance::SpawnerRenderLockRelease::~SpawnerRenderLockRelease()
{
    if (_released) {
        _lock->relock();
    }
}

namespace {

/**
 * @brief In renderRoI(): releases the plug-in lock of the downstream render action that called renderRoI() on this
 * thread, if any, while renderRoI() renders or waits for upstream pixels, and takes it again when renderRoI()
 * returns (see RenderLock).
 **/
class UpstreamRenderLockRelease
{
public:
    UpstreamRenderLockRelease()
        : _lock( RenderLock::current() )
        , _released(false)
    {
    }

    UpstreamRenderLockRelease(const UpstreamRenderLockRelease&) = delete;
    UpstreamRenderLockRelease& operator=(const UpstreamRenderLockRelease&) = delete;

    ~UpstreamRenderLockRelease()
    {
        if (_released) {
            _lock->relock();
        }
    }

    /// Call before rendering or waiting for pixels of other threads
    void release()
    {
        if (_lock && !_released) {
            _released = _lock->release();
        }
    }

private:
    RenderLock* const _lock;
    bool _released;
};

/**
 * @brief Marks the OpenGL render action that this thread runs, while it exists (see RenderLock): the renders upstream
 * that the action needs don't wait. When one would have to wait, refuseWait() sets the "input texture failed" flag of
 * the effect of the action, and of the OpenGL render actions it is nested in (#1945), which makes them render the frame
 * again on the CPU whatever their plug-ins return, and throws GPURenderWouldWait. Until the action ends, the renders
 * on the way (and any other render it needs) are not marked as rendered nor cached, set no persistent message and
 * rethrow GPURenderWouldWait (waitWasRefused()), as with a GraphDepthGuard that failed.
 **/
class GPURenderAction
{
public:
    explicit GPURenderAction(EffectInstance* effect)
        : _effect(effect)
        , _waitRefused(false)
        , _previous(tCurrent)
    {
        tCurrent = this;
    }

    GPURenderAction(const GPURenderAction&) = delete;
    GPURenderAction& operator=(const GPURenderAction&) = delete;

    ~GPURenderAction()
    {
        assert(tCurrent == this);
        tCurrent = _previous;
    }

    /// true if this thread runs a GPU render action
    static bool isRunning()
    {
        return tCurrent != nullptr;
    }

    /// true if a render upstream of the GPU render action that this thread runs would have waited
    static bool waitWasRefused()
    {
        return tCurrent && tCurrent->_waitRefused;
    }

    /// true if a render upstream of this action would have waited
    bool refused() const
    {
        return _waitRefused;
    }

    /// Instead of waiting upstream of the GPU render action that this thread runs
    [[noreturn]] static void refuseWait();

    /// The same without throwing: the caller fails its render, and renderRoI() then throws GPURenderWouldWait
    static void markWaitRefused();

private:
    static thread_local GPURenderAction* tCurrent;

    EffectInstance* const _effect;
    bool _waitRefused;
    GPURenderAction* const _previous;
};

thread_local GPURenderAction* GPURenderAction::tCurrent = nullptr;

/**
 * @brief Thrown by a render upstream of a GPU render action instead of waiting (see RenderLock). A
 * std::bad_alloc, like OpenGLTextureAllocationError: the input fetch returns kOfxStatErrMemory, and the effect of the
 * action renders again without the GPU.
 **/
class GPURenderWouldWait
    : public OpenGLTextureAllocationError
{
public:
    virtual const char* what() const noexcept OVERRIDE
    {
        return "a render upstream of a GPU render would wait for another render";
    }
};

void
GPURenderAction::markWaitRefused()
{
    assert(tCurrent);
    // The GPU render actions downstream, if this one is nested in another one, hold the context too: the wait would
    // be refused for them as well. All of them render again without the GPU.
    for (GPURenderAction* action = tCurrent; action; action = action->_previous) {
        action->_waitRefused = true;
        action->_effect->setThreadLocalGPUInputFailed();
    }
}

void
GPURenderAction::refuseWait()
{
    markWaitRefused();
    throw GPURenderWouldWait();
}

/**
 * @brief Holds, while it exists, the clip preferences lock of an effect (EffectInstance::getClipPreferencesLock()) for
 * reading, taken by tryLock() (#2701). Held in a std::optional set on some branches only, which the thread-safety
 * analysis can't follow: the lock that lockForRender() takes belongs to the hold, and neither is analysed.
 **/
class ClipPreferencesHold
{
public:
    explicit ClipPreferencesHold(QRecursiveReadWriteLock* lock)
        : _lock(lock)
    {
    }

    ~ClipPreferencesHold() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_lock) {
            _lock->unlock();
        }
    }

    ClipPreferencesHold(const ClipPreferencesHold&) = delete;
    ClipPreferencesHold& operator=(const ClipPreferencesHold&) = delete;

    /// Locks lock for reading: waits for it outside a GPU render action, else only tries it. NULL if not locked (a GPU
    /// render action of this thread, and another thread holds it for writing or waits for it), else lock.
    static QRecursiveReadWriteLock* lockForRender(QRecursiveReadWriteLock* lock) NO_THREAD_SAFETY_ANALYSIS
    {
        if ( !GPURenderAction::isRunning() ) {
            lock->lockForRead();

            return lock;
        }

        // (a recursive lock that this thread holds for reading is taken again at once, also with a writer waiting)
        return lock->tryLockForRead() ? lock : nullptr;
    }

private:
    QRecursiveReadWriteLock* const _lock;
};

/**
 * @brief In renderRoI(): restores the transform concatenations of the thread-local render args of the effect when
 * renderRoI() returns. They hold the effects upstream, which the thread-local storage must not keep alive after the
 * render (#1861).
 **/
class ScopedTransformRedirections
{
public:
    explicit ScopedTransformRedirections(const EffectInstance::EffectTLSDataPtr& tls)
        : _tls(tls)
        , _saved(tls->currentRenderArgs.transformRedirections)
    {
    }

    ~ScopedTransformRedirections()
    {
        _tls->currentRenderArgs.transformRedirections = std::move(_saved);
    }

    ScopedTransformRedirections(const ScopedTransformRedirections&) = delete;
    ScopedTransformRedirections& operator=(const ScopedTransformRedirections&) = delete;

private:
    const EffectInstance::EffectTLSDataPtr _tls;
    InputMatrixMapPtr _saved; // of the renderRoI() of this effect that called this one on this thread, if any
};
} // anonymous namespace

bool
EffectInstance::isUpstreamOfRefusedGPUWait()
{
    return GPURenderAction::waitWasRefused();
}

bool
EffectInstance::isRenderLockHeldByThisThread()
{
    return RenderLock::current() != nullptr;
}

void
EffectInstance::lockForReadInAction(QRecursiveReadWriteLock* lock)
{
    assert(lock);
    if ( !GPURenderAction::isRunning() ) {
        lock->lockForRead();
    } else if ( !lock->tryLockForRead() ) {
        // (a recursive lock that this thread holds for reading is taken again at once, also with a writer waiting)
        GPURenderAction::refuseWait();
    }
}

EffectInstance::RenderRoIRetCode
EffectInstance::renderRoI(const RenderRoIArgs & args,
                          std::map<ImagePlaneDesc, ImagePtr>* outputPlanes)
{
    //Do nothing if no components were requested
    if ( args.components.empty() ) {
        qDebug() << getScriptName_mt_safe().c_str() << "renderRoi: Early bail-out components requested empty";

        return eRenderRoIRetCodeOk;
    }
    if ( args.roi.isNull() ) {
        qDebug() << getScriptName_mt_safe().c_str() << "renderRoi: Early bail-out ROI requested empty ";

        return eRenderRoIRetCodeOk;
    }

    // Make sure this call is not made recursively from getImage on a render clone on which we are already calling renderRoI.
    // If so, forward the call to the main instance
    if (_imp->mainInstance) {
        return _imp->mainInstance->renderRoI(args, outputPlanes);
    }

    // renderRoI recurses upstream, once per node: stop before the stack overflows (#1440)
    GraphDepthGuard depthGuard(eGraphTraversalRender, this);
    // the renders nested in this one are upstream of it: if one needs OpenGL and gets no context, this one fails with
    // it, without a message of its own (OpenGLFrameLease::neededRenderGotNoContext())
    // (not const: setNeededRenderGotNoContext() writes it through NodeRenderScope::tCurrent)
    OpenGLFrameLease::NodeRenderScope noContextScope;
    // the render lock of the render action downstream, if it called this (see RenderLock)
    UpstreamRenderLockRelease downstreamRenderLock;
    if ( depthGuard.isTooDeep() ) {
        return eRenderRoIRetCodeFailed;
    }

    // The render args of the whole tree, also when this effect is the root of a pending setter: the render may spawn
    // threads, which copy the thread-local storage of this thread
    ParallelRenderArgsSetter::setUpPendingTree();

    //Create the TLS data for this node if it did not exist yet
    EffectTLSDataPtr tls = _imp->getOrCreateTLSData();
    assert(tls);
    const ScopedTransformRedirections transformsGuard(tls);
    // the OpenGL context of this render, if it renders with OpenGL (taken in its OpenGL action: OpenGLActionContext)
    OFX::Host::OpenGL::Context* glContext = nullptr;
    const OpenGLFrameLease* glLease = nullptr;
    AbortableRenderInfoPtr abortInfo;
    ParallelRenderArgsPtr  frameArgs;
    // the render args set below if there are none, removed when this returns (#1846)
    std::unique_ptr<Implementation::ScopedFrameArgs> ownFrameArgs;
    if ( tls->frameArgs.empty() ) {
        qDebug() << QThread::currentThread() << "[BUG]:" << getScriptName_mt_safe().c_str() <<  "Thread-storage for the render of the frame was not set.";

        frameArgs = std::make_shared<ParallelRenderArgs>();
        {
            NodesWList outputs;
            getNode()->getOutputs_mt_safe(outputs);
            frameArgs->visitsCount = (int)outputs.size();
        }
        frameArgs->time = args.time;
        frameArgs->nodeHash = getHash();
        frameArgs->view = args.view;
        frameArgs->isSequentialRender = false;
        frameArgs->isRenderResponseToUserInteraction = true;
        frameArgs->alphaToColor = getApp()->getProject()->getAlphaToColor();
        frameArgs->unlicensedRenderContinued = appPTR->getCurrentSettings()->isUnlicensedRenderContinued();
        ownFrameArgs = std::make_unique<Implementation::ScopedFrameArgs>(tls, frameArgs);
    } else {
        //The hash must not have changed if we did a pre-pass.
        frameArgs = tls->frameArgs.back();
        abortInfo = frameArgs->abortInfo.lock();
        if (abortInfo) {
            // (without info to identify the render, don't render with OpenGL)
            glLease = frameArgs->openGLLease;
        }
        assert(!frameArgs->request || frameArgs->nodeHash == frameArgs->request->nodeHash);
    }
    // if this render works, the "too deep" message of the tree root is cleared too
    depthGuard.setTreeRoot(frameArgs->treeRoot);

    ///For writer we never want to cache otherwise the next time we want to render it will skip writing the image on disk!
    bool byPassCache = args.byPassCache;

    ///Use the hash at this time, and then copy it to the clips in the thread-local storage to use the same value
    ///through all the rendering of this frame.
    U64 nodeHash = frameArgs->nodeHash;
    const double par = getAspectRatio(-1);
    const ImageFieldingOrderEnum fieldingOrder = getFieldingOrder();
    const ImagePremultiplicationEnum thisEffectOutputPremult = getPremult();
    const unsigned int mipmapLevel = args.mipmapLevel;
    SupportsEnum supportsRS = supportsRenderScaleMaybe();
    ///This flag is relevant only when the mipmapLevel is different than 0. We use it to determine
    ///whether the plug-in should render in the full scale image, and then we downscale afterwards or
    ///if the plug-in can just use the downscaled image to render.
    bool renderFullScaleThenDownscale = (supportsRS == eSupportsNo && mipmapLevel != 0);
    unsigned int renderMappedMipmapLevel;
    if (renderFullScaleThenDownscale) {
        renderMappedMipmapLevel = 0;
    } else {
        renderMappedMipmapLevel = args.mipmapLevel;
    }
    RenderScale renderMappedScale( RenderScale::fromMipmapLevel(renderMappedMipmapLevel) );
    assert(isSupportedRenderScale(supportsRS, renderMappedScale));


    const FrameViewRequest* requestPassData = 0;
    if (frameArgs->request) {
        requestPassData = frameArgs->request->getFrameViewRequest(args.time, args.view);
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Get the RoD ///////////////////////////////////////////////////////////////

    RectD rodNc; //!< rod is in canonical coordinates
    bool isProjectFormat = false;
    {
        ///if the rod is already passed as parameter, just use it and don't call getRegionOfDefinition
        if ( !args.preComputedRoD.isNull() ) {
            rodNc = args.preComputedRoD;
        } else {
            ///Check if the pre-pass already has the RoD
            if (requestPassData) {
                rodNc = requestPassData->globalData.rod;
                isProjectFormat = requestPassData->globalData.isProjectFormat;
            } else {
                assert(isSupportedRenderScale(supportsRS, renderMappedScale));
                StatusEnum stat = getRegionOfDefinition_public(nodeHash, args.time, renderMappedScale, args.view, &rodNc, &isProjectFormat);

                if (stat == eStatusFailed) {
                    // an error (e.g. a Read node whose file is missing, #1602, or a graph too deep, #1440), not an
                    // empty RoD: getRegionOfDefinition_public() returns an empty RoD with eStatusOK
                    return eRenderRoIRetCodeFailed;
                } else if ( rodNc.isNull() ) {
                    //Nothing to render
                    return eRenderRoIRetCodeOk;
                }
                if ( (supportsRS == eSupportsMaybe) && (renderMappedMipmapLevel != 0) ) {
                    // supportsRenderScaleMaybe may have changed, update it
                    supportsRS = supportsRenderScaleMaybe();
                    renderFullScaleThenDownscale = (supportsRS == eSupportsNo && mipmapLevel != 0);
                    if (renderFullScaleThenDownscale) {
                        renderMappedScale = RenderScale::identity;
                        renderMappedMipmapLevel = 0;
                    }
                }
            }
        }
    }
    const RectD rod = rodNc;
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// End get RoD ///////////////////////////////////////////////////////////////

    ///Determine needed planes
    ComponentsNeededMapPtr neededComps = std::make_shared<ComponentsNeededMap>();
    ComponentsNeededMap::iterator foundOutputNeededComps;
    std::bitset<4> processChannels;
    std::list<ImagePlaneDesc> passThroughPlanes;
    int ptInputNb = -1;
    double ptTime = args.time;
    int ptView = args.view;
    {
        bool processAllComponentsRequested = false;

        {

            // the getClipComponents action of a multi-planar effect failed: the render fails, as for the
            // other actions, with an error message unless the effect posted one (#2063), the same as
            // OfxEffectInstance::render() posts. Posted here, not where the action is called, so that the
            // other callers (the layer menus) post nothing. Nor when a fetch was refused upstream of a GPU render
            // action (#1998), or a plug-in upstream that needs OpenGL got no context (#1984): that is not this
            // effect's failure.
            const StatusEnum componentsStatus = getComponentsNeededAndProduced_public(nodeHash, args.time, args.view, neededComps.get(), &passThroughPlanes, &processAllComponentsRequested, &ptTime, &ptView, &processChannels, &ptInputNb);
            if (componentsStatus != eStatusOK) {
                if ( !getNode()->hasPersistentMessage() && !aborted() && !isUpstreamOfRefusedGPUWait() &&
                     !OpenGLFrameLease::neededRenderGotNoContext() ) {
                    const QString err = (componentsStatus == eStatusOutOfMemory) ? tr("Out of memory!") : tr("Unknown failure reason.");
                    setPersistentMessage( eMessageTypeError, err.toStdString() );
                }

                return eRenderRoIRetCodeFailed;
            }


            foundOutputNeededComps = neededComps->find(-1);
            if ( foundOutputNeededComps == neededComps->end() ) {
                return eRenderRoIRetCodeOk;
            }
        }
        if (processAllComponentsRequested) {
            std::list<ImagePlaneDesc> compVec;
            for (std::list<ImagePlaneDesc>::const_iterator it = args.components.begin(); it != args.components.end(); ++it) {
                bool found = false;
                //Change all needed comps in output to the requested components
                for (std::list<ImagePlaneDesc>::const_iterator it2 = foundOutputNeededComps->second.begin(); it2 != foundOutputNeededComps->second.end(); ++it2) {
                    if ( ( it2->isColorPlane() && it->isColorPlane() ) ) {
                        compVec.push_back(*it2);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    compVec.push_back(*it);
                }
            }
            for (ComponentsNeededMap::iterator it = neededComps->begin(); it != neededComps->end(); ++it) {
                it->second = compVec;
            }
        }
    }
    const std::list<ImagePlaneDesc> & outputComponents = foundOutputNeededComps->second;

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Handle pass-through for planes //////////////////////////////////////////////////////////
    std::list<ImagePlaneDesc> requestedComponents;
    // the planes of args.components that this node produces (the others pass through), as they were asked
    std::list<ImagePlaneDesc> askedOfThisNode;
    {
        {

            EffectInstancePtr passThroughInput = getInput(ptInputNb);
            /*
             * For all requested planes, check which components can be produced in output by this node.
             * If the components are from the color plane, if another set of components of the color plane is present
             * we try to render with those instead.
             */
            for (std::list<ImagePlaneDesc>::const_iterator it = args.components.begin(); it != args.components.end(); ++it) {
                // We may not request paired layers
                assert(it->getNumComponents() > 0);


                std::list<ImagePlaneDesc>::const_iterator foundInOutputComps = ImagePlaneDesc::findEquivalentLayer(*it, outputComponents.begin(), outputComponents.end());
                if (foundInOutputComps != outputComponents.end()) {
                    requestedComponents.push_back(*foundInOutputComps);
                    askedOfThisNode.push_back(*it);
                } else {
                    std::list<ImagePlaneDesc>::iterator foundEquivalent = ImagePlaneDesc::findEquivalentLayer(*it, passThroughPlanes.begin(), passThroughPlanes.end());


                    // If  the requested component is not present, then it will just return black and transparent to the plug-in.
                    if (foundEquivalent != passThroughPlanes.end()) {
                        std::unique_ptr<RenderRoIArgs> inArgs ( new RenderRoIArgs(args) );
                        inArgs->preComputedRoD.clear();
                        inArgs->components.clear();
                        inArgs->components.push_back(*foundEquivalent);
                        inArgs->time = ptTime;
                        inArgs->view = ViewIdx(ptView);

                        if (!passThroughInput) {
                            return eRenderRoIRetCodeFailed;
                        }

                        std::map<ImagePlaneDesc, ImagePtr> inputPlanes;
                        RenderRoIRetCode inputRetCode = passThroughInput->renderRoI(*inArgs, &inputPlanes);
                        assert( inputPlanes.size() == 1 || inputPlanes.empty() );
                        if ( (inputRetCode == eRenderRoIRetCodeAborted) || (inputRetCode == eRenderRoIRetCodeFailed) || inputPlanes.empty() ) {
                            return inputRetCode;
                        }
                        outputPlanes->insert( std::make_pair(*it, inputPlanes.begin()->second) );
                    }
                }
            }
        }

        ///There might be only planes to render that were fetched from upstream
        if ( requestedComponents.empty() ) {
            return eRenderRoIRetCodeOk;
        }
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// End pass-through for planes //////////////////////////////////////////////////////////

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Check if effect is identity ///////////////////////////////////////////////////////////////
    {
        double inputTimeIdentity = 0.;
        int inputNbIdentity;
        ViewIdx inputIdentityView(args.view);
        assert(isSupportedRenderScale(supportsRS, renderMappedScale));
        bool identity;
        const RectI pixelRod = rod.toPixelEnclosing(args.mipmapLevel, par);
        ViewInvarianceLevel viewInvariance = isViewInvariant();

        if ( (args.view != 0) && (viewInvariance == eViewInvarianceAllViewsInvariant) ) {
            identity = true;
            inputNbIdentity = -2;
            inputTimeIdentity = args.time;
        } else {
            try {
                if (requestPassData) {
                    inputTimeIdentity = requestPassData->globalData.inputIdentityTime;
                    inputNbIdentity = requestPassData->globalData.identityInputNb;
                    identity = requestPassData->globalData.isIdentity;
                    inputIdentityView = requestPassData->globalData.identityView;
                } else {
                    identity = isIdentity_public(true, nodeHash, args.time, renderMappedScale, pixelRod, args.view, &inputTimeIdentity, &inputIdentityView, &inputNbIdentity);
                }
            } catch (...) {
                return eRenderRoIRetCodeFailed;
            }
        }

        if ( (supportsRS == eSupportsMaybe) && (mipmapLevel != 0) ) {
            // supportsRenderScaleMaybe may have changed, update it
            renderFullScaleThenDownscale = true;
            renderMappedScale = RenderScale::identity;
            renderMappedMipmapLevel = 0;
        }

        if (identity) {
            ///The effect is an identity but it has no inputs
            if (inputNbIdentity == -1) {
                return eRenderRoIRetCodeOk;
            } else if (inputNbIdentity == -2) {
                // there was at least one crash if you set the first frame to a negative value
                assert(inputTimeIdentity != args.time || viewInvariance == eViewInvarianceAllViewsInvariant);

                // be safe in release mode otherwise we hit an infinite recursion
                if ( (inputTimeIdentity != args.time) || (viewInvariance == eViewInvarianceAllViewsInvariant) ) {
                    ///This special value of -2 indicates that the plugin is identity of itself at another time
                    std::unique_ptr<RenderRoIArgs> argCpy ( new RenderRoIArgs(args) );
                    argCpy->time = inputTimeIdentity;

                    if (viewInvariance == eViewInvarianceAllViewsInvariant) {
                        argCpy->view = ViewIdx(0);
                    } else {
                        argCpy->view = inputIdentityView;
                    }

                    argCpy->preComputedRoD.clear(); //< clear as the RoD of the identity input might not be the same (reproducible with Blur)

                    return renderRoI(*argCpy, outputPlanes);
                }
            }

            double firstFrame, lastFrame;
            getFrameRange_public(nodeHash, &firstFrame, &lastFrame);

            EffectInstancePtr inputEffectIdentity = getInput(inputNbIdentity);
            if (inputEffectIdentity) {
                if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
                    frameArgs->stats->setNodeIdentity( getNode(), inputEffectIdentity->getNode() );
                }


                std::unique_ptr<RenderRoIArgs> inputArgs ( new RenderRoIArgs(args) );
                inputArgs->time = inputTimeIdentity;
                inputArgs->view = inputIdentityView;

                // Make sure we do not hold the RoD for this effect
                inputArgs->preComputedRoD.clear();


                /*
                   When the effect is identity, we can make 2 different requests upstream:
                   A) If they do not exist upstream, then this will result in a black image
                   B) If instead we request what this node (the identity node) has set to the corresponding layer
                   selector for the identity input, we may end-up with something different.

                   So we have to use option B), but for some cases it requires behaviour A), e.g:
                   1 - A Dot node does not have any channel selector and is expected to be a pass-through for layers.
                   2 - A node's Output Layer choice set on All is expected to act as a Dot (because it is identity).
                   This second case is already covered above in the code when choice is All, so we only have to worry
                   about case 1
                 */

                bool fetchUserSelectedComponentsUpstream = getNode()->getChannelSelectorKnob(inputNbIdentity).get() != 0;

                if (fetchUserSelectedComponentsUpstream) {
                    /// This corresponds to choice B)
                    EffectInstance::ComponentsNeededMap::const_iterator foundCompsNeeded = neededComps->find(inputNbIdentity);
                    if ( foundCompsNeeded != neededComps->end() ) {
                        inputArgs->components.clear();
                        for (std::list<ImagePlaneDesc>::const_iterator it = foundCompsNeeded->second.begin(); it != foundCompsNeeded->second.end(); ++it) {
                            if (it->getNumComponents() != 0) {
                                inputArgs->components.push_back(*it);
                            }
                        }
                    }
                } else {
                    /// This corresponds to choice A)
                    inputArgs->components = requestedComponents;
                }
                if ( inputArgs->gpuTarget && !inputArgs->gpuTarget->broken && fetchUserSelectedComponentsUpstream &&
                     ( (inputArgs->components.size() != 1) || (askedOfThisNode.size() != 1) ||
                       ( inputArgs->components.front().getNumComponents() != askedOfThisNode.front().getNumComponents() ) ) ) {
                    // converted below, in RAM
                    inputArgs->gpuTarget->broken = GPUChainBreak::Components;
                }


                std::map<ImagePlaneDesc, ImagePtr> identityPlanes;
                RenderRoIRetCode ret =  inputEffectIdentity->renderRoI(*inputArgs, &identityPlanes);
                if (ret == eRenderRoIRetCodeOk) {
                    if (!fetchUserSelectedComponentsUpstream) {
                        outputPlanes->insert( identityPlanes.begin(), identityPlanes.end() );
                    } else {
                        // We fetched potentially different components, so convert them to the format requested.
                        // Only the planes of the identity input are converted, each to the plane that was asked
                        // for it, and stored under that plane: outputPlanes may already hold planes that pass
                        // through this node (fetched above), and it is sorted by plane, not in the order of
                        // args.components.
                        assert( !askedOfThisNode.empty() ); // else we returned when requestedComponents was empty
                        AppInstancePtr app = getApp();
                        bool useAlpha0ForRGBToRGBAConversion = args.caller ? args.caller->getNode()->usesAlpha0ToConvertFromRGBToRGBA() : false;
                        const AlphaToColorEnum alphaToColor = getAlphaToColorOfRender();

                        for (std::map<ImagePlaneDesc, ImagePtr>::iterator it = identityPlanes.begin(); it != identityPlanes.end(); ++it) {
                            // the plane asked that is the one fetched if there is one
                            std::list<ImagePlaneDesc>::const_iterator target = ImagePlaneDesc::findEquivalentLayer( it->first, askedOfThisNode.begin(), askedOfThisNode.end() );
                            if ( target == askedOfThisNode.end() ) {
                                if (identityPlanes.size() != 1) {
                                    // a plane nobody asked for (the other plane of a motion or disparity pair):
                                    // it must not overwrite the plane asked
                                    continue;
                                }
                                // the node is not multi-planar and fetched one other layer (its layer selector)
                                // for the one plane asked
                                target = askedOfThisNode.begin();
                            }
                            // the premultiplication of the image converted
                            const ImagePremultiplicationEnum premult = it->first.isColorPlane() ? thisEffectOutputPremult : eImagePremultiplicationOpaque;

                            ImagePtr tmp = convertPlanesFormatsIfNeeded(app, it->second, args.roi, *target, inputArgs->bitdepth, useAlpha0ForRGBToRGBAConversion, alphaToColor, premult, -1);
                            assert(tmp);
                            (*outputPlanes)[*target] = tmp;
                        }
                    }
                } else {
                    return ret;
                }
            } else {
                assert( outputPlanes->empty() );
            }

            return eRenderRoIRetCodeOk;
        } // if (identity)

        ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
        ////////////////////////////// End identity check ///////////////////////////////////////////////////////////////


        // At this point, if only the pass through planes are view variant and the rendered view is different than 0,
        // just call renderRoI again for the components left to render on the view 0.
        if ( (args.view != 0) && (viewInvariance == eViewInvarianceOnlyPassThroughPlanesVariant) ) {
            std::unique_ptr<RenderRoIArgs> argCpy( new RenderRoIArgs(args) );
            argCpy->view = ViewIdx(0);
            argCpy->preComputedRoD.clear();

            return renderRoI(*argCpy, outputPlanes);
        }
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Transform concatenations ///////////////////////////////////////////////////////////////
    ///Try to concatenate transform effects
    bool useTransforms;

    if (requestPassData) {
        tls->currentRenderArgs.transformRedirections = requestPassData->globalData.transforms;
        useTransforms = tls->currentRenderArgs.transformRedirections && !tls->currentRenderArgs.transformRedirections->empty();
    } else {
        SettingsPtr settings = appPTR->getCurrentSettings();
        useTransforms = settings && settings->isTransformConcatenationEnabled();
        if (useTransforms) {
            tls->currentRenderArgs.transformRedirections = std::make_shared<InputMatrixMap>();
            tryConcatenateTransforms( args.time, frameArgs->draftMode, args.view, renderMappedScale, tls->currentRenderArgs.transformRedirections.get() );
        }
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    /////////////////////////////////End transform concatenations//////////////////////////////////////////////////////////


    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Compute RoI depending on render scale ///////////////////////////////////////////////////

    RectI downscaledImageBoundsNc = rod.toPixelEnclosing(args.mipmapLevel, par);
    RectI upscaledImageBoundsNc = rod.toPixelEnclosing(0, par);
    RectI roi;

    if (renderFullScaleThenDownscale) {
        //We cache 'image', hence the RoI should be expressed in its coordinates
        //renderRoIInternal should check the bitmap of 'image' and not downscaledImage!
        roi = args.roi.toNewMipmapLevel(args.mipmapLevel, 0, par, rod);

        if (frameArgs->tilesSupported) {
            roi.clip(upscaledImageBoundsNc);
            if (roi.isNull()) {
                return eRenderRoIRetCodeOk;
            }
            assert(upscaledImageBoundsNc.contains(roi));
        }
    } else {
        roi = args.roi;

        if (frameArgs->tilesSupported) {
            roi.clip(downscaledImageBoundsNc);
            if (roi.isNull()) {
                return eRenderRoIRetCodeOk;
            }
            assert(downscaledImageBoundsNc.contains(roi));
        }
    }

    /*
     * Keep in memory what the user has requested, and change the roi to the full bounds if the effect doesn't support tiles
     */
    const RectI originalRoI = roi;
    // Store the mipmapLevel for originalRoI here because renderFullScaleThenDownscale may change later and we'll lose
    // the ability to recover this information when we potentially need it for a downscale operation later.
    const unsigned int originalRoIMipmapLevel = renderFullScaleThenDownscale ? 0 : args.mipmapLevel;

    if (frameArgs->tilesSupported) {
#ifndef NATRON_ALWAYS_ALLOCATE_FULL_IMAGE_BOUNDS
        ///just allocate the roi
        const RectI upscaledRoI = renderFullScaleThenDownscale ? roi : roi.toNewMipmapLevel(args.mipmapLevel, 0, par, rod);
        upscaledImageBoundsNc.clipIfOverlaps(upscaledRoI);
        downscaledImageBoundsNc.clipIfOverlaps(args.roi);
#endif
    } else {
        roi = renderFullScaleThenDownscale ? upscaledImageBoundsNc : downscaledImageBoundsNc;
    }

    const RectI & downscaledImageBounds = downscaledImageBoundsNc;
    const RectI & upscaledImageBounds = upscaledImageBoundsNc;
    const RectD canonicalRoI = roi.toCanonical(renderFullScaleThenDownscale ? 0 : args.mipmapLevel, par, rod);

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// End Compute RoI /////////////////////////////////////////////////////////////////////////
    // (an OpenGL "needed" plug-in that may render on the CPU is "true": Node::getCurrentOpenGLRenderSupport())
    const PluginOpenGLRenderSupport openGLSupport = frameArgs->currentOpenglSupport;
    // OpenGL failed (kOfxStatGPURenderFailed, kOfxStatGPUOutOfMemory or kOfxStatErrMemory from the OpenGL render,
    // or an input texture that could not be loaded): render again without OpenGL if the plug-in can render on the
    // CPU, else fail with a message: openfx HostSupport's OpenGL::gpuFailed() and OpenGL::cpuRetryAllowed()
    // (ofxhOpenGLRender.h), whose CPU rule is canRenderOnCPU().
    // The same CPU retry after a failed render with another GPU API (GPURender.h): the render again without that API
    // picks the next one in the order, or the CPU, or fails with a message (chooseGPUApi()).
    bool ownGPUWaitRefused = false; // a render upstream of the OpenGL action of this render would have waited
    bool glNoContext = false; // an OpenGL render that got no context in its action (OpenGLActionContext)
    // another GPU API that the plug-in supports may render after OpenGL failed (chooseGPUApi() tells)
    bool otherAPIAfterOpenGL = false;
    // what allows each GPU API for this render, filled with the choice of the API below
    std::array<GPUApiLevels, kGPUApiCount> levels;
    // NATRON_GPU_RENDER_LOG=1: a GPU render failed, or could not be done now, and what renders next
    const auto logFailedGPURender = [&](GPUApi failed, GPUChainBreak why = GPUChainBreak::Failed) {
        if ( gpuRenderLogEnabled(failed) ) {
            const GPUApiChoice next = chooseGPUApi( frameArgs->gpuApiOrder, levels, args.excludedGPUApis | gpuApiBit(failed), canRenderOnCPU() );
            logGPURenderFailed(failed, getScriptName_mt_safe(), args.time, &next, why);
        }
    };
    const auto renderAgainWithoutGPU = [&](GPUApi failed) -> RenderRoIRetCode {
        if ( GPURenderAction::waitWasRefused() ) {
            // not a failure of this render: the GPU render action downstream renders again without the GPU
            throw GPURenderWouldWait();
        }
        if ( (failed == GPUApi::OpenGL) && ownGPUWaitRefused && (openGLSupport != ePluginOpenGLRenderSupportYes) && !otherAPIAfterOpenGL ) {
            // A plug-in that can't render without OpenGL, whose OpenGL action could not render an input without waiting
            // (see GPURenderAction): not a failure of OpenGL, nor of the node. It fails for this render only, without a
            // persistent message, as without a context: the next render may go on. (Rendering again with OpenGL at
            // once would not help: this thread would take back the context that it gives back, before the render that
            // the input waits for, which waits for that context, wakes up.) The error log says why the frame is
            // missing, as for the other failures of a render that are not the node's (a render that doesn't respond),
            // once until a frame of the node renders: renders of a busy input, while a parameter is dragged, would add
            // one entry per frame
            if ( !_imp->openGLBusyLogged.exchange(true) ) {
                appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getNode()->getFullyQualifiedName().c_str() ), QDateTime::currentDateTime(),
                                                 tr("Frame %1 was not rendered: this node can only render with OpenGL, and an input that its "
                                                    "OpenGL render needed was busy (with another render, or a parameter change). "
                                                    "Render the frame again.").arg(args.time) );
            }
            OpenGLFrameLease::setNeededRenderGotNoContext();

            return eRenderRoIRetCodeFailed;
        }
        // (not a failure if OpenGL was only busy: every context was in use, or an input was)
        const GPUChainBreak why = glNoContext ? GPUChainBreak::NoContext : ownGPUWaitRefused ? GPUChainBreak::InputBusy : GPUChainBreak::Failed;
        logFailedGPURender(failed, why);
        if ( (failed == GPUApi::OpenGL) && (openGLSupport != ePluginOpenGLRenderSupportYes) && !otherAPIAfterOpenGL ) {
            // The plug-in can only use GPU or doesn't support GPU
            if ( !getNode()->hasPersistentMessage() ) {
                setPersistentMessage( eMessageTypeError, tr("The OpenGL render failed or ran out of GPU memory, and this plug-in cannot render on the CPU.").toStdString() );
            }
            throw std::runtime_error("Rendering Failed");
        }
        glContext = nullptr;
        std::unique_ptr<RenderRoIArgs> newArgs( new RenderRoIArgs(args) );
        newArgs->excludedGPUApis |= gpuApiBit(failed);
        newArgs->excludedGPUApiReason = why;

        return renderRoI(*newArgs, outputPlanes);
    };
    // A node that renders on the GPU only between nodes that do (GPUOnlyInChain.h): with the APIs that the request pass found,
    // which the GPU API order then chooses from. Without a request pass, or for a frame that it doesn't have, on the CPU
    GPUOnlyInChain onlyInChain;
    if (requestPassData) {
        onlyInChain = requestPassData->gpuOnlyInChain;
    } else {
        onlyInChain.applies = getNode()->isGPUOnlyInChain();
    }
    // OpenGL may render this node: not excluded by the caller, nor by a failed OpenGL render, nor by the rule above
    const bool glFailed = (args.excludedGPUApis & gpuApiBit(GPUApi::OpenGL)) != 0;
    const bool glAllowed = args.allowGPURendering && !glFailed && onlyInChain.allows(GPUApi::OpenGL);
    // the image is smaller than the maximum OpenGL texture size
    const auto roiFitsInTexture = [&]() {
        const int maxTextureSize = glLease->maxTextureSize();

        return (roi.width() < maxTextureSize) && (roi.height() < maxTextureSize);
    };

    // The GPU API of this render (chooseGPUApi()): the first one in the GPU API order of the node that the plug-in
    // supports and that the Preferences, the project and the node allow, with a device for this frame. bufferApi: an API
    // whose images are buffers (OpenCL, Metal, CUDA: GPURender.h). Like OpenGL, only on the frame's thread (outside the
    // tiles and the thread functions of the multi-thread suite), with one output plane, and, for a plug-in that can
    // render on the CPU, not for a render that must be cached (GPU renders aren't).
    std::optional<GPUApi> bufferApi;
    GPUFrameResources* gpuResources = nullptr;
    const bool mustCache = mustBeCached(*getNode(), *frameArgs) || (args.time != args.callerRenderTime);
    if ( !dynamic_cast<DiskCacheNode*>(this) && getNode()->getPlugin() && getNode()->getPlugin()->supportsAnyGPUApi() ) {
        const bool canCPU = canRenderOnCPU();
        bool anyBufferApi = false;
        for (GPUApi api : gpuApis()) {
            GPUApiLevels& l = levels[static_cast<int>(api)];
            if (api == GPUApi::OpenGL) {
                // decided below, with the frame's OpenGL slot: here only what makes it come before the next APIs and the
                // CPU. The Preferences, the project and the node are in openGLSupport
                // (Node::getCurrentOpenGLRenderSupport(); a plug-in that needs OpenGL fails below with the reason)
                l.plugin = (openGLSupport == ePluginOpenGLRenderSupportNeeded) ? GPUSupport::Needed :
                           (openGLSupport == ePluginOpenGLRenderSupportYes) ? GPUSupport::Yes : GPUSupport::None;
                l.preferences = l.project = l.node = true;
                // (its context is taken in the action, after the render locks: OpenGLActionContext)
                l.device = glAllowed && !getNode()->hasOpenGLContextAttachFailed() && glLease && glLease->mayUseOpenGLOnThisThread() &&
                           (!canCPU || !mustCache) && roiFitsInTexture();
                continue;
            }
            if (getNode()->getPlugin()->getGPUSupport(api) == GPUSupport::None) {
                continue;
            }
            l = getNode()->getGPUApiLevels(api);
            if (l.plugin == GPUSupport::None) {
                continue;
            }
            anyBufferApi = true;
            if (!gpuResources && glLease && args.allowGPURendering) {
                gpuResources = glLease->gpuResourcesForThisThread();
            }
            l.device = gpuResources && onlyInChain.allows(api) && (args.components.size() <= 1) && (!canCPU || !mustCache) && (gpuResources->device(api) >= 0);
        }
        if (anyBufferApi) {
            const GPUApiChoice choice = chooseGPUApi(frameArgs->gpuApiOrder, levels, args.excludedGPUApis, canCPU);
            otherAPIAfterOpenGL = choice.api && (*choice.api == GPUApi::OpenGL) &&
                                  chooseGPUApi(frameArgs->gpuApiOrder, levels, args.excludedGPUApis | gpuApiBit(GPUApi::OpenGL), canCPU).api;
            if ( choice.api && (*choice.api != GPUApi::OpenGL) ) {
                bufferApi = choice.api;
            } else if ( !choice.api && !choice.cpu && choice.refused && (*choice.refused != GPUApi::OpenGL) ) {
                // the plug-in can't render on the CPU, and the API it needs can't render this
                if ( aborted() ) {
                    return eRenderRoIRetCodeAborted;
                }
                if ( !getNode()->hasPersistentMessage() ) {
                    const QString apiName = QString::fromUtf8( gpuApiName(*choice.refused) );
                    const QString notInOrder = getNode()->getGPUApisNotInOrderMessage();
                    // allowed everywhere, but its devices are disabled until Natron restarts (GPUApiBackend::disableDevice())
                    const GPUApiLevels& refused = levels[static_cast<int>(*choice.refused)];
                    const GPUApiBackend* backend = appPTR->getGPUBackend(*choice.refused);
                    const bool stoppedAfterError = refused.preferences && refused.project && refused.node && backend && !backend->hasFrameDevice();
                    const QString message = !notInOrder.isEmpty() ? notInOrder :
                                            (args.excludedGPUApis & gpuApiBit(*choice.refused)) ?
                                            tr("The %1 render failed, and this plug-in cannot render on the CPU.").arg(apiName) :
                                            stoppedAfterError ?
                                            tr("%1 needs %2 rendering, which Natron stopped using after an error (see the error log): restart Natron to use it again.")
                                            .arg( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ) ).arg(apiName) :
                                            tr("%1 needs %2 rendering, which is disabled or not available: see Preferences > GPU Rendering, "
                                               "the project's and the node's GPU Rendering settings.")
                                            .arg( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ) ).arg(apiName);
                    setPersistentMessage( eMessageTypeError, message.toStdString() );
                }

                return eRenderRoIRetCodeFailed;
            }
        }
    }
    StorageModeEnum storage = eStorageModeRAM;
    bool useOpenGL = false;
    bool gpuActionFailed = false; // the render action failed with a GPU API, without asking for another render

    // OpenGL may render this, on the frame's thread only (a tile renders on the CPU): its context is taken in the
    // action, after the render locks (OpenGLActionContext)
    const bool glPossible = !bufferApi && glLease && glLease->mayUseOpenGLOnThisThread() &&
                            frameArgs->gpuApiOrder.allows(GPUApi::OpenGL) &&
                            ( ( (openGLSupport == ePluginOpenGLRenderSupportNeeded) && !glFailed ) ||
                              ( ( openGLSupport == ePluginOpenGLRenderSupportYes) && glAllowed) );
    if (bufferApi) {
        // a render with OpenCL, Metal or CUDA (its session is opened below, after the render locks)
    } else if ( dynamic_cast<DiskCacheNode*>(this) ) {
        storage = eStorageModeDisk;
    } else if (glPossible) {
        // Enable GPU render if the plug-in cannot render another way or if all conditions are met

        if ( (openGLSupport == ePluginOpenGLRenderSupportNeeded) && getNode()->hasOpenGLContextAttachFailed() ) {
            // kOfxActionOpenGLContextAttached failed before: "the host should not attempt to run the plug-in
            // in OpenGL render mode", and it can't render without OpenGL
            if ( !getNode()->hasPersistentMessage() ) {
                setPersistentMessage( eMessageTypeError, tr("%1 needs OpenGL rendering, but it failed to attach the OpenGL context.")
                                      .arg( QString::fromUtf8( getNode()->getLabel().c_str() ) ).toStdString() );
            }

            return eRenderRoIRetCodeFailed;
        }

        useOpenGL = true;

        // If the plug-in knows how to render on CPU, check if we actually should not render on CPU instead.
        // (The image of an OpenGL render is not cached, in RAM or on the GPU, GPUChain.h.)
        if (openGLSupport == ePluginOpenGLRenderSupportYes) {
            // User want to force caching of this node but we cannot cache OpenGL renders, so fallback on CPU.
            // If a node has multiple outputs, do not render it on OpenGL since we do not use the cache. We could end-up
            // with this render being executed multiple times. Also, if the render time is different from the caller
            // render time, don't render using OpenGL otherwise we could computed this render multiple times.
            // Ensure that the texture will be at least smaller than the maximum OpenGL texture size.
            if ( mustCache || !roiFitsInTexture() ) {
                useOpenGL = false;
            }
        }
        if (useOpenGL) {
            // OpenGL renders always support render scale...
            if (renderFullScaleThenDownscale) {
                renderFullScaleThenDownscale = false;
                renderMappedMipmapLevel = args.mipmapLevel;
                renderMappedScale = RenderScale::fromMipmapLevel(renderMappedMipmapLevel);
                if (frameArgs->tilesSupported) {
                    roi = args.roi.intersect(downscaledImageBoundsNc);
                    if ( roi.isNull() ) {
                        return eRenderRoIRetCodeOk;
                    }
                } else {
                    roi = downscaledImageBoundsNc;
                }
            }
        }
    } else if (openGLSupport == ePluginOpenGLRenderSupportNeeded) {
        // No OpenGL context for this render, and the plug-in can't render without it: fail, rather than calling it
        // without OpenGL.
        if ( aborted() ) {
            // (an aborted frame render that waited for a context got none)
            qDebug() << getScriptName_mt_safe().c_str() << "needs OpenGL rendering: aborted without an OpenGL context";

            return eRenderRoIRetCodeAborted;
        }
        const QString notInOrder = getNode()->getGPUApisNotInOrderMessage();
        QString message = !notInOrder.isEmpty() ? notInOrder :
                          glFailed ? tr("%1 cannot render on the CPU.").arg( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ) ) :
                          getNode()->getOpenGLRenderUnavailableMessage();
        if ( !message.isEmpty() ) {
            // OpenGL rendering is disabled, not in the GPU API order, or not available: the user must change that. A plug-in that
            // can't render on the CPU "needs" OpenGL (OfxHost::applyCPURenderSupport()) even when it supports other APIs: then any
            // of them would do, and the message names them. If the render failed with some of them (the CPU retry,
            // chooseGPUApi()), it says so first.
            const Plugin* plugin = getNode()->getPlugin();
            QStringList supported, failed;
            for (GPUApi api : gpuApis()) {
                if ( (api == GPUApi::OpenGL) || ( plugin && (plugin->getGPUSupport(api) != GPUSupport::None) ) ) {
                    supported << QString::fromUtf8( gpuApiName(api) );
                }
                if ( args.excludedGPUApis & gpuApiBit(api) ) {
                    failed << QString::fromUtf8( gpuApiName(api) );
                }
            }
            // (the instance's CPU support: a plug-in may set CPU "false" on its instance only)
            if ( notInOrder.isEmpty() && !glFailed && !canRenderOnCPU() && (supported.size() > 1) ) {
                message = tr("%1 cannot render on the CPU, and none of the GPU APIs it supports (%2) is enabled or available: "
                             "see Preferences > GPU Rendering, and the project's and the node's GPU Rendering settings.")
                          .arg( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ) ).arg( supported.join( QString::fromUtf8(", ") ) );
            }
            if ( !failed.isEmpty() ) {
                message = ( (failed.size() == 1) ? tr("The %1 render failed. ") : tr("The %1 renders failed. ") )
                          .arg( failed.join( QString::fromUtf8(", ") ) ) + message;
            }
            setPersistentMessage( eMessageTypeError, message.toStdString() );
        } else {
            // No context for this render only: all the contexts are used by other frames, and this render can't
            // wait for one (a preview, an analysis, an action, the main thread), or it runs in a tile or on another
            // thread of the frame. Not the node's error: no persistent message, the next render may get one.
            qDebug() << getScriptName_mt_safe().c_str() << "needs OpenGL rendering, but no OpenGL context is available for this render";
            // nor the error of the nodes downstream, whose input is missing
            OpenGLFrameLease::setNeededRenderGotNoContext();
        }

        return eRenderRoIRetCodeFailed;
    } else if ( !canRenderOnCPU() ) {
        // A plug-in that can't render on the CPU, and none of whose GPU APIs this build has (e.g. CUDA on macOS): the
        // GPU choice above didn't run (Plugin::supportsAnyGPUApi()). Such a plug-in isn't offered
        // (Plugin::isOffered()), and its nodes are disabled (Node::isPluginUnavailable()): they don't render. Or one
        // that sets kOfxImageEffectPropCPURenderSupported to "false" on its instance only, and whose OpenGL is disabled
        // for it (the Preferences, which also turn the project's GPU rendering off when no GPU API is enabled, the
        // GPU API order, the project, the node), or whose OpenGL context failed to attach
        // (Node::getCurrentOpenGLRenderSupport()). "a host SHOULD render a plug-in that sets this property to "false"
        // only with a GPU API that the plug-in supports, never with images in CPU memory" (ofxGPURender.h)
        if ( aborted() ) {
            return eRenderRoIRetCodeAborted;
        }
        if ( !getNode()->hasPersistentMessage() ) {
            const QString label = QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() );
            QString message = getNode()->getGPUApisNotInOrderMessage();
            // (the instance's OpenGL support: a plug-in may turn it off on its instance, and no setting helps then)
            if ( !message.isEmpty() ) {
                // its GPU API order names none of the GPU APIs that it supports
            } else if (supportsOpenGLRender() != ePluginOpenGLRenderSupportNone) {
                // OpenGL not available, or disabled in the Preferences or by the GPU API order: the reason
                message = getNode()->getOpenGLRenderUnavailableMessage();
                if ( message.isEmpty() && getNode()->hasOpenGLContextAttachFailed() ) {
                    // (as for a plug-in that needs OpenGL, above, after the first failure's message was cleared)
                    message = tr("%1 needs OpenGL rendering, but it failed to attach the OpenGL context.").arg(label);
                } else if ( message.isEmpty() ) {
                    message = tr("%1 cannot render on the CPU, and OpenGL rendering is disabled or not available for it: "
                                 "see the project's and the node's GPU Rendering settings.").arg(label);
                }
            } else {
                message = tr("%1 cannot render on the CPU, and none of the GPU APIs it supports can render in this build.").arg(label);
            }
            setPersistentMessage( eMessageTypeError, message.toStdString() );
        }

        return eRenderRoIRetCodeFailed;
    }


    // When rendering in frame order because of a plug-in that must be rendered sequentially, its frames, and the
    // frames of the nodes downstream, may have been rendered and cached out of order: "If eventually rendering the
    // sequence, the host *must* ignore all frames rendered out of order and not cache them for use in the final
    // result" (kOfxImageEffectInstancePropSequentialRender). Only use the images rendered by this render: the input
    // images of the caller (args.inputImagesList, rendered for this frame), and the cached images that this render
    // rendered (e.g. the frames t-1..t+1 fetched by a temporal node downstream).
    const FrameOrderRenderPtr& frameOrderRender = frameArgs->frameOrderRender;
    const bool isFrameOrderAffected = frameOrderRender && frameOrderRender->isAffected( getNode().get() );
    auto mayUseCachedImage = [&](const ImageKey& lookupKey) {
        return !isFrameOrderAffected || frameOrderRender->isClaimed( lookupKey.getHash() );
    };
    // The claim of the first render of this image by the frame-order render (see FrameOrderRender): released when
    // renderRoI() returns, unless the image was rendered.
    struct FrameOrderClaim
    {
        FrameOrderRenderPtr render;
        U64 keyHash;
        bool claimed;
        bool rendered;

        FrameOrderClaim() : render(), keyHash(0), claimed(false), rendered(false) {}

        ~FrameOrderClaim()
        {
            if (claimed && !rendered) {
                render->releaseClaim(keyHash);
            }
        }

        void setRendered()
        {
            if (claimed && !rendered) {
                render->setRendered(keyHash);
                rendered = true;
            }
        }
    } frameOrderClaim;
    const bool draftModeSupported = getNode()->isDraftModeUsed();
    const bool isFrameVaryingOrAnimated = isFrameVaryingOrAnimated_Recursive();
    bool createInCache;
    const bool useGPU = useOpenGL || bufferApi.has_value();
    // Do not use the cache for GPU rendering
    if (useGPU) {
        createInCache = false;
    } else {
        // in Analysis, the node upstream of the analysis node should always cache
        createInCache = (frameArgs->isAnalysis && frameArgs->treeRoot->getEffectInstance().get() == args.caller) ? true : shouldCacheOutput(isFrameVaryingOrAnimated, args.time, args.view, frameArgs->visitsCount);
    }
    if ( !createInCache && !useGPU && isFrameOrderAffected &&
         (getSequentialPreference() == eSequentialPreferenceOnlySequential) ) {
        // A node downstream may fetch this frame again in a later frame of the render (e.g. a temporal node fetching
        // t-1..t+1): it must come from the cache, since rendering it again would be out of frame order.
        createInCache = true;
    }
    // Note: if the cache evicts such a frame before a node downstream fetches it again, it is rendered again, out of
    // frame order. The cache would have to be full for that to happen during a render.
    ///Do we want to render the graph upstream at scale 1 or at the requested render scale ? (user setting)
    bool renderScaleOneUpstreamIfRenderScaleSupportDisabled = getNode()->useScaleOneImagesWhenRenderScaleSupportIsDisabled();
    ///For multi-resolution we want input images with exactly the same size as the output image
    if ( !renderScaleOneUpstreamIfRenderScaleSupportDisabled && !supportsMultiResolution() ) {
        renderScaleOneUpstreamIfRenderScaleSupportDisabled = true;
    }
    if (useOpenGL) {
        // an OpenGL render is at the scale asked, whatever the plug-in supports (above), and so are its inputs
        renderScaleOneUpstreamIfRenderScaleSupportDisabled = false;
    }
    // The image is rendered at full scale from downscaled (thus blurry) inputs only when the effect doesn't support
    // render scale and the inputs are not rendered at full scale: it must not be found in the cache by a render
    // at full scale (#1123). ImageKey has no mipmap level, so this flag is what distinguishes these images.
    // (It used to be set from renderMappedMipmapLevel == 0, which is also true for a real full-scale render.)
    const bool fullScaleWithDownscaleInputs = renderFullScaleThenDownscale && !renderScaleOneUpstreamIfRenderScaleSupportDisabled;
    // The output of a thumbnail render (a node preview) is cached apart: the plug-in may render it otherwise
    // (kOfxImageEffectPropThumbnailRender). Both keys below have it: the draft and non-draft images of a thumbnail.
    const bool thumbnail = frameArgs->isThumbnailRender;

    std::unique_ptr<ImageKey> key( new ImageKey(getNode().get(),
                                                  nodeHash,
                                                  isFrameVaryingOrAnimated,
                                                  args.time,
                                                  args.view,
                                                  1.,
                                                  draftModeSupported && frameArgs->draftMode,
                                                  fullScaleWithDownscaleInputs,
                                                  thumbnail) );
    std::unique_ptr<ImageKey> nonDraftKey( new ImageKey(getNode().get(),
                                                          nodeHash,
                                                          isFrameVaryingOrAnimated,
                                                          args.time,
                                                          args.view,
                                                          1.,
                                                          false,
                                                          fullScaleWithDownscaleInputs,
                                                          thumbnail) );

    bool isDuringPaintStroke = isDuringPaintStrokeCreationThreadLocal();

    /*
     * Get the bitdepth and output components that the plug-in expects to render. The cached image does not necesserarily has the bitdepth
     * that the plug-in expects.
     */
    ImageBitDepthEnum outputDepth = getBitDepth(-1);
    ImagePlaneDesc outputClipPrefComps, outputClipPrefCompsPaired;
    getMetadataComponents(-1, &outputClipPrefComps, &outputClipPrefCompsPaired);
    ImagePlanesToRenderPtr planesToRender = std::make_shared<ImagePlanesToRender>();
    planesToRender->useOpenGL = useOpenGL;
    planesToRender->useGPU = useGPU;
    planesToRender->gpuAttempt = static_cast<int>( std::bitset<32>(args.excludedGPUApis).count() ) + 1;

    // The chains of GPU renders (GPUChain.h). The GPU API of this render, none for a render on the CPU:
    const std::optional<GPUApi> gpuApi = useOpenGL ? std::optional<GPUApi>(GPUApi::OpenGL) : bufferApi;
    const bool hasGPURender = !dynamic_cast<DiskCacheNode*>(this) && getNode()->getPlugin() && getNode()->getPlugin()->supportsAnyGPUApi();
    // Why it is on the CPU (if gpuApi isn't set), for the log: the conditions of usableGPUApis() and mustBeCached(), to be
    // changed with them
    const auto whyOnCPU = [&]() {
        if (args.excludedGPUApis) {
            return args.excludedGPUApiReason;
        }
        // the plug-in's support on this instance, which may depend on its parameters
        bool declined = supportsOpenGLRender() == ePluginOpenGLRenderSupportNone;
        for (const GPUApiLevels& l : levels) {
            declined = declined && (l.plugin == GPUSupport::None);
        }

        return declined ? GPUChainBreak::Declined :
               getNode()->isForceCachingEnabled() ? GPUChainBreak::ForceCaching :
               (frameArgs->visitsCount > 1) ? GPUChainBreak::SeveralReaders :
               (args.time != args.callerRenderTime) ? GPUChainBreak::OtherTime :
               onlyInChain.refused ? GPUChainBreak::NotBetweenGPUNodes : GPUChainBreak::PlannedCPU;
    };
    // how it takes its inputs
    std::optional<GPUTarget> inputTarget;
    if ( hasGPURender && glLease && glLease->chainsImages() ) {
        inputTarget.emplace();
        inputTarget->consumer = getNode()->getFullyQualifiedName();
        inputTarget->api = gpuApi;
        if (!gpuApi) {
            inputTarget->broken = whyOnCPU();
        } else {
            inputTarget->hostStep = stepInRAMAfterRender( args.time, args.view, processChannels, outputClipPrefComps.getNumComponents() );
        }
    }
    // why its output isn't left on the GPU for the render that asked for it: decided when the output is allocated
    std::optional<GPUChainBreak> outputInRAM = GPUChainBreak::Cached;
    FramesNeededMapPtr framesNeeded = std::make_shared<FramesNeededMap>();
    if (isFrameOrderAffected && createInCache) {
        // A cache entry with this key, rendered out of order (e.g. in the Viewer), would be returned by
        // getImageOrCreate() when the planes are allocated below: only the RoI would be rendered into it, while its
        // bitmap marks the rest as rendered. The first render of this key in this render removes it, atomically
        // with the claim, so that another thread rendering the same image now uses this one.
        const U64 keyHash = key->getHash();
        const U64 nonDraftKeyHash = nonDraftKey->getHash();
        frameOrderClaim.render = frameOrderRender;
        frameOrderClaim.keyHash = keyHash;
        frameOrderClaim.claimed = frameOrderRender->claimFirstRender(keyHash, [keyHash, nonDraftKeyHash]() {
            appPTR->removeFromNodeCache(keyHash);
            if (nonDraftKeyHash != keyHash) {
                appPTR->removeFromNodeCache(nonDraftKeyHash);
            }
        });
    }
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Look-up the cache ///////////////////////////////////////////////////////////////

    {
        //If one plane is missing from cache, we will have to render it all. For all other planes, either they have nothing
        //left to render, otherwise we render them for all the roi again.
        bool missingPlane = false;

        for (std::list<ImagePlaneDesc>::iterator it = requestedComponents.begin(); it != requestedComponents.end(); ++it) {
            EffectInstance::PlaneToRender plane;

            /*
             * If the plane is the color plane, we might have to convert between components, hence we always
             * try to find in the cache the "preferred" components of this node for the color plane.
             * For all other planes, just consider this set of components, we do not allow conversion.
             */
            const ImagePlaneDesc* components = 0;
            if ( !it->isColorPlane() ) {
                components = &(*it);
            } else {
                for (std::list<ImagePlaneDesc>::const_iterator it2 = outputComponents.begin(); it2 != outputComponents.end(); ++it2) {
                    if ( it2->isColorPlane() ) {
                        components = &(*it2);
                        break;
                    }
                }
            }
            assert(components);
            if (!components) {
                continue;
            }
            //For writers, we always want to call the render action when doing a sequential render, but we still want to use the cache for nodes upstream
            bool doCacheLookup = !isWriter() || !frameArgs->isSequentialRender;
            if (doCacheLookup) {
                int nLookups = draftModeSupported && frameArgs->draftMode ? 2 : 1;

                // If the node doesn't support render scale, first lookup the cache with requested level, if not cached then lookup
                // with full scale
                unsigned int lookupMipmapLevel = (renderMappedMipmapLevel != mipmapLevel && !isDuringPaintStroke)? mipmapLevel : renderMappedMipmapLevel;
                for (int n = 0; n < nLookups; ++n) {
                    getImageFromCacheAndConvertIfNeeded(createInCache, storage, n == 0 ? *nonDraftKey : *key, lookupMipmapLevel,
                                                        &downscaledImageBounds,
                                                        &rod,
                                                        args.bitdepth, *it,
                                                        args.inputImagesList,
                                                        frameArgs->stats,
                                                        &plane.fullscaleImage,
                                                        mayUseCachedImage(n == 0 ? *nonDraftKey : *key));
                    if (plane.fullscaleImage) {
                        if (byPassCache) {
                            if (plane.fullscaleImage) {
                                appPTR->removeFromNodeCache( key->getHash() );
                                plane.fullscaleImage.reset();
                            }
                        } else if (renderMappedMipmapLevel != mipmapLevel) {
                            // Only keep the cached image if it covers the roi
                            std::list<RectI> restToRender;
                            plane.fullscaleImage->getRestToRender(args.roi, restToRender);
                            if ( !restToRender.empty() ) {
                                plane.fullscaleImage.reset();
                            } else {
                                renderFullScaleThenDownscale = false;
                                renderMappedMipmapLevel = mipmapLevel;
                                roi = args.roi;
                            }
                        }
                        break;
                    }
                }
                if (!plane.fullscaleImage && renderMappedMipmapLevel != lookupMipmapLevel) {
                    // Not found at requested mipmap level, look at full scale
                    for (int n = 0; n < nLookups; ++n) {
                        getImageFromCacheAndConvertIfNeeded(createInCache, storage, n == 0 ? *nonDraftKey : *key, renderMappedMipmapLevel,
                                                            &upscaledImageBounds,
                                                            &rod,
                                                            args.bitdepth, *it,
                                                            args.inputImagesList,
                                                            frameArgs->stats,
                                                            &plane.fullscaleImage,
                                                            mayUseCachedImage(n == 0 ? *nonDraftKey : *key));
                        if (plane.fullscaleImage) {
                            if (byPassCache) {
                                if (plane.fullscaleImage) {
                                    appPTR->removeFromNodeCache( key->getHash() );
                                    plane.fullscaleImage.reset();
                                }
                            }
                            break;
                        }

                    }
                }
                

            }

            if (plane.fullscaleImage) {
                if (missingPlane) {
                    std::list<RectI> restToRender;
                    plane.fullscaleImage->getRestToRender(roi, restToRender);
                    if ( !restToRender.empty() ) {
                        appPTR->removeFromNodeCache(plane.fullscaleImage);
                        plane.fullscaleImage.reset();
                    } else {
                        outputPlanes->insert( std::make_pair(*it, plane.fullscaleImage) );
                        continue;
                    }
                }
            } else {
                if (!missingPlane) {
                    missingPlane = true;
                    //Ensure that previous planes are either already rendered or otherwise render them  again
                    std::map<ImagePlaneDesc, EffectInstance::PlaneToRender> newPlanes;
                    for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it2 = planesToRender->planes.begin();
                         it2 != planesToRender->planes.end(); ++it2) {
                        if (it2->second.fullscaleImage) {
                            std::list<RectI> restToRender;
                            it2->second.fullscaleImage->getRestToRender(roi, restToRender);
                            if ( !restToRender.empty() ) {
                                appPTR->removeFromNodeCache(it2->second.fullscaleImage);
                                it2->second.fullscaleImage.reset();
                                it2->second.downscaleImage.reset();
                                newPlanes.insert(*it2);
                            } else {
                                outputPlanes->insert( std::make_pair(it2->first, it2->second.fullscaleImage) );
                            }
                        } else {
                            newPlanes.insert(*it2);
                        }
                    }
                    planesToRender->planes = newPlanes;
                }
            }

            plane.downscaleImage = plane.fullscaleImage;
            plane.isAllocatedOnTheFly = false;
            planesToRender->planes.insert( std::make_pair(*it, plane) );
        }
    }

    assert( !planesToRender->planes.empty() );

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    /////////////////////////////////End cache lookup//////////////////////////////////////////////////////////

    if ( framesNeeded->empty() ) {
        if (requestPassData) {
            *framesNeeded = requestPassData->globalData.frameViewsNeeded;
        } else {
            *framesNeeded = getFramesNeeded_public(nodeHash, args.time, args.view, renderMappedMipmapLevel);
        }
    }


    ///In the event where we had the image from the cache, but it wasn't completely rendered over the RoI but the cache was almost full,
    ///we don't hold a pointer to it, allowing the cache to free it.
    ///Hence after rendering all the input images, we redo a cache look-up to check whether the image is still here
    ImagePtr isPlaneCached;

    if ( !planesToRender->planes.empty() ) {
        isPlaneCached = planesToRender->planes.begin()->second.fullscaleImage;
    }

    if ( !isPlaneCached && args.roi.isNull() ) {
        ///Empty RoI and nothing in the cache with matching args, return empty planes.
        return eRenderRoIRetCodeFailed;
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Determine rectangles left to render /////////////////////////////////////////////////////

    std::list<RectI> rectsLeftToRender;
    bool fillGrownBoundsWithZeroes = false;

    //While painting, clear only the needed portion of the bitmap
    RectI lastStrokePixelRoD;
    if ( isDuringPaintStroke && args.inputImagesList.empty() ) {
        RectD lastStrokeRoD;
        NodePtr node = getNode();
        if ( !node->isLastPaintStrokeBitmapCleared() ) {
            lastStrokeRoD = getApp()->getLastPaintStrokeBbox();
            node->clearLastPaintStrokeRoD();
            // qDebug() << getScriptName_mt_safe().c_str() << "last stroke RoD: " << lastStrokeRoD.x1 << lastStrokeRoD.y1 << lastStrokeRoD.x2 << lastStrokeRoD.y2;
            lastStrokePixelRoD = lastStrokeRoD.toPixelEnclosing(mipmapLevel, par);
        }
    }

#if NATRON_ENABLE_TRIMAP
    std::unique_ptr<ImageBitMapMarker_RAII> guard;
#endif

    if (!isPlaneCached) {
        if (frameArgs->tilesSupported) {
            rectsLeftToRender.push_back(roi);
        } else {
            rectsLeftToRender.push_back(renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds);
        }
    } else {
        if ( isDuringPaintStroke && !lastStrokePixelRoD.isNull() ) {
            fillGrownBoundsWithZeroes = true;
            //Clear the bitmap of the cached image in the portion of the last stroke to only recompute what's needed
            for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it2 = planesToRender->planes.begin();
                 it2 != planesToRender->planes.end(); ++it2) {
                it2->second.fullscaleImage->clearBitmap(lastStrokePixelRoD);

                /*
                 * This is useful to optimize the bitmap checking
                 * when we are sure multiple threads are not using the image and we have a very small RoI to render.
                 * For now it's only used for the rotopaint while painting.
                 */
                it2->second.fullscaleImage->setBitmapDirtyZone(lastStrokePixelRoD);
            }
        }

        // A cached image too small for this render grows now, before the bitmap marker below marks the pixels that this
        // render renders: if an OfxImage holds it (Image::BufferPin), a grown copy replaces it in the cache (#2556), and
        // the pixels must be marked in the copy, which this render renders into. Once an image contains the bounds, it
        // doesn't grow again for this render, so a pin taken later changes nothing. (From getImage(), the image is
        // copied after the input renders, and marked then: willCopyAndResize below. With a GPU, the marker is made
        // again after the allocation.)
        if (!args.calledFromGetImage && !planesToRender->useGPU) {
            const RectI& neededBounds = renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds;
            for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it2 = planesToRender->planes.begin();
                 it2 != planesToRender->planes.end(); ++it2) {
                ImagePtr& image = it2->second.fullscaleImage;
                if ( !image || image->getBounds().contains(neededBounds) ) {
                    continue;
                }
                bool pinned = false;
                bool hasResized = image->ensureBounds(neededBounds, fillGrownBoundsWithZeroes, fillGrownBoundsWithZeroes, &pinned);
                if (pinned) {
                    ImagePtr grown = growPinnedImage(image, neededBounds, fillGrownBoundsWithZeroes, fillGrownBoundsWithZeroes);
                    hasResized = grown != image;
                    if (it2->second.downscaleImage == image) {
                        it2->second.downscaleImage = grown;
                    }
                    image = grown;
                }
                // as in the allocation below: the grown parts have their bitmap set, but the last stroke renders again
                if (hasResized && fillGrownBoundsWithZeroes) {
                    image->clearBitmap(lastStrokePixelRoD);
                }
            }
            if (isPlaneCached) {
                isPlaneCached = planesToRender->planes.begin()->second.fullscaleImage;
            }
        }

        ///We check what is left to render.
#if NATRON_ENABLE_TRIMAP
        /*
         * When called from getImage(), a cached image that is too small is not resized in place: it is copied
         * into a larger image (copyAndResizeIfNeeded() below), which replaces it in the cache once rendered.
         * Other threads keep rendering into the old image, so the pixels they marked as being rendered will
         * never be rendered in the copy. In that case, render everything that is not rendered yet in the
         * copy (including those pixels), and mark the copy, not the old image: the guard is created on the
         * copy after the allocation below.
         * This is decided before the input images are rendered. If another thread grows the cached image in
         * place meanwhile (bounds only grow), no copy is made and the guard is created on the cached image:
         * this is harmless, since the rectangles rendered (computed here) contain the ones the guard marks then
         * (pixels only go from "not rendered" to "being rendered" to "rendered", or back to "not rendered").
         */
        bool willCopyAndResize = false;
        if (args.calledFromGetImage && !planesToRender->useGPU) {
            const RectI& neededBounds = renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds;
            for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::const_iterator it2 = planesToRender->planes.begin();
                 it2 != planesToRender->planes.end(); ++it2) {
                if ( it2->second.fullscaleImage && !it2->second.fullscaleImage->getBounds().contains(neededBounds) ) {
                    willCopyAndResize = true;
                    break;
                }
            }
        }
        if (willCopyAndResize) {
            // getRestToRender() treats pixels being rendered by other threads as not rendered. Render what is
            // missing in any plane, since the guard marks all planes.
            for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::const_iterator it2 = planesToRender->planes.begin();
                 it2 != planesToRender->planes.end(); ++it2) {
                const ImagePtr& planeImage = renderFullScaleThenDownscale ? it2->second.fullscaleImage : it2->second.downscaleImage;
                if (planeImage) {
                    std::list<RectI> planeRects;
                    planeImage->getRestToRender(roi, planeRects);
                    rectsLeftToRender.insert( rectsLeftToRender.end(), planeRects.begin(), planeRects.end() );
                }
            }
        } else {
            // scoped_ptr
            guard.reset(new ImageBitMapMarker_RAII(planesToRender->planes, renderFullScaleThenDownscale, roi, this));
            rectsLeftToRender = guard->getRectsToRender();
        }
#else // !NATRON_ENABLE_TRIMAP
        isPlaneCached->getRestToRender(roi, rectsLeftToRender);
#endif // NATRON_ENABLE_TRIMAP



        if ( isDuringPaintStroke && !rectsLeftToRender.empty() && !lastStrokePixelRoD.isNull() ) {
            rectsLeftToRender.clear();
            const RectI intersection = downscaledImageBounds.intersect(lastStrokePixelRoD);
            if ( !intersection.isNull() ) {
                rectsLeftToRender.push_back(intersection);
            }
            // If nothing is rendered, the guard releases its rectangles as not rendered.
        }

        // If doing GPU renders, we don't allow retrieving partial images from the cache
        if ( !rectsLeftToRender.empty() && (planesToRender->useGPU) ) {
            ///The node cache is almost full and we need to render  something in the image, if we hold a pointer to this image here
            ///we might recursively end-up in this same situation at each level of the render tree, ending with all images of each level
            ///being held in memory.
            ///Our strategy here is to clear the pointer, hence allowing the cache to remove the image, and ask the inputs to render the full RoI
            ///instead of the rest to render. This way, even if the image is cleared from the cache we already have rendered the full RoI anyway.
            rectsLeftToRender.clear();
            rectsLeftToRender.push_back(roi);
#if NATRON_ENABLE_TRIMAP
            // The cached images are not rendered into: release their rectangles as not rendered. The guard is
            // created again on the newly allocated images.
            guard.reset();
#endif
            for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it2 = planesToRender->planes.begin(); it2 != planesToRender->planes.end(); ++it2) {
                //Keep track of the original cached image for the re-lookup afterward, if the pointer doesn't match the first look-up, don't consider
                //the image because the region to render might have changed and we might have to re-trigger a render on inputs again.

                ///Make sure to never dereference originalCachedImage! We only compare it (that's why it s a void*)
                it2->second.originalCachedImage = it2->second.fullscaleImage.get();
                it2->second.fullscaleImage.reset();
                it2->second.downscaleImage.reset();
            }
            isPlaneCached.reset();
        }


        ///If the effect doesn't support tiles and it has something left to render, just render the bounds again
        ///Note that it should NEVER happen because if it doesn't support tiles in the first place, it would
        ///have rendered the rod already.
        if (!frameArgs->tilesSupported && !rectsLeftToRender.empty() && isPlaneCached) {
            ///if the effect doesn't support tiles, just render the whole rod again even though
            rectsLeftToRender.clear();
            rectsLeftToRender.push_back(renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds);
        }
    } // isPlaneCached

    /*
     * If the effect has multiple inputs (such as masks) try to call isIdentity if the RoDs do not intersect the RoI
     */
    bool tryIdentityOptim = false;
    RectI inputsRoDIntersectionPixel;
    if (frameArgs->tilesSupported && !rectsLeftToRender.empty() && isDuringPaintStroke) {
        RectD inputsIntersection;
        bool inputsIntersectionSet = false;
        bool hasDifferentRods = false;
        int maxInput = getNInputs();
        bool hasMask = false;
        RotoDrawableItemPtr attachedStroke = getNode()->getAttachedRotoItem();
        for (int i = 0; i < maxInput; ++i) {
            bool isMask = isInputMask(i) || isInputRotoBrush(i);
            RectD inputRod;
            if (attachedStroke && isMask) {
                getNode()->getPaintStrokeRoD(args.time, &inputRod);
                hasMask = true;
            } else {
                EffectInstancePtr input = getInput(i);
                if (!input) {
                    continue;
                }
                ParallelRenderArgsPtr inputFrameArgs = input->getParallelRenderArgsTLS();
                U64 inputHash = (inputFrameArgs) ? inputFrameArgs->nodeHash : input->getHash();
                StatusEnum stat = input->getRegionOfDefinition_public(inputHash, args.time, args.scale, args.view, &inputRod, nullptr);
                if ( (stat != eStatusOK) && !inputRod.isNull() ) {
                    break;
                }
                if (isMask) {
                    hasMask = true;
                }
            }
            if (!inputsIntersectionSet) {
                inputsIntersection = inputRod;
                inputsIntersectionSet = true;
            } else {
                if (!hasDifferentRods) {
                    if (inputRod != inputsIntersection) {
                        hasDifferentRods = true;
                    }
                }
                inputsIntersection.clipIfOverlaps(inputRod);
            }
        }

        /*
           If the effect has 1 or more inputs and:
           - An input is a mask OR
           - Several inputs have different region of definition
           Try to split the rectangles to render in smaller rectangles, we have great chances that these smaller rectangles
           are identity over one of the input effect, thus avoiding pixels to render.
         */
        if ( inputsIntersectionSet && (hasMask || hasDifferentRods) ) {
            inputsRoDIntersectionPixel = inputsIntersection.toPixelEnclosing(mipmapLevel, par);
            tryIdentityOptim = true;
        }
    }

    RenderSafetyEnum safety = frameArgs->currentThreadSafety;
    if (safety == eRenderSafetyFullySafeFrame) {
        int nbThreads = appPTR->getCurrentSettings()->getNumberOfThreads();
        // If the plug-in is eRenderSafetyFullySafeFrame that means it wants the host to perform SMP aka slice up the RoI into chunks
        // but if the effect doesn't support tiles it won't work.
        // Also check that the number of threads indicating by the settings are appropriate for this render mode.
        if ( !frameArgs->tilesSupported || (nbThreads == -1) || (nbThreads == 1) ||
            ( (nbThreads == 0) && (appPTR->getHardwareIdealThreadCount() == 1) ) ||
            ( QThreadPool::globalInstance()->activeThreadCount() >= QThreadPool::globalInstance()->maxThreadCount() )) {
            safety = eRenderSafetyFullySafe;
        }
    }


    if (tryIdentityOptim) {
        optimizeRectsToRender(this, inputsRoDIntersectionPixel, rectsLeftToRender, args.time, args.view, renderMappedScale, &planesToRender->rectsToRender);
    } else {
        // If plug-in wants host frame threading and there is only 1 rect to render, split it
        /*if (safety == eRenderSafetyFullySafeFrame && rectsLeftToRender.size() == 1 && frameArgs->tilesSupported) {
            QThreadPool* tp = QThreadPool::globalInstance();
            int nThreads = (tp->maxThreadCount() - tp->activeThreadCount());

            std::vector<RectI> splits;
            if (nThreads > 1) {
                splits = rectsLeftToRender.front().splitIntoSmallerRects(nThreads);
            } else {
                splits.push_back(rectsLeftToRender.front());
            }
            for (std::vector<RectI>::iterator it = splits.begin(); it != splits.end(); ++it) {
                RectToRender r;
                r.rect = *it;
                r.isIdentity = false;
                planesToRender->rectsToRender.push_back(r);
            }
        }*/
        for (std::list<RectI>::iterator it = rectsLeftToRender.begin(); it != rectsLeftToRender.end(); ++it) {
            RectToRender r;
            r.rect = *it;
            r.isIdentity = false;
            planesToRender->rectsToRender.push_back(r);
        }
    }

    bool hasSomethingToRender = !planesToRender->rectsToRender.empty();
    if (hasSomethingToRender) {
        // the inputs are rendered, and this effect takes its render locks, below
        downstreamRenderLock.release();
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// End Determine rectangles left to render /////////////////////////////////////////////////


    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Pre-render input images ////////////////////////////////////////////////////////////////

    ///Pre-render input images before allocating the image if we need to render
    {
        if ( !outputComponents.empty() && outputComponents.front().isColorPlane() ) {
            planesToRender->outputPremult = thisEffectOutputPremult;
        } else {
            planesToRender->outputPremult = eImagePremultiplicationOpaque;
        }
    }
    for (std::list<RectToRender>::iterator it = planesToRender->rectsToRender.begin(); it != planesToRender->rectsToRender.end(); ++it) {
        if (it->isIdentity) {
            continue;
        }
        RenderRoIRetCode inputCode;
        bool inputTextureFailed = false;
        {
            const RectD canonicalRoI = it->rect.toCanonical(renderFullScaleThenDownscale ? 0 : args.mipmapLevel, par, rod);

            try {
                inputCode = renderInputImagesForRoI(requestPassData,
                                                    useTransforms,
                                                    inputTarget,
                                                    args.time,
                                                    args.view,
                                                    rod,
                                                    canonicalRoI,
                                                    tls->currentRenderArgs.transformRedirections,
                                                    args.mipmapLevel,
                                                    renderMappedScale,
                                                    renderScaleOneUpstreamIfRenderScaleSupportDisabled,
                                                    byPassCache,
                                                    *framesNeeded,
                                                    *neededComps,
                                                    &it->imgs,
                                                    &it->inputRois);
            } catch (const OpenGLTextureAllocationError&) {
                if (!useGPU) {
                    // not a GPU render: rendering again without the GPU would do the same
                    throw;
                }
                // An input of this GPU render could not be rendered (#1945, #1998)
                inputTextureFailed = true;
            }
        }
        if (inputTextureFailed) {
            // Nothing was allocated or rendered for this node yet (and for an OpenGL render no frame-order claim or
            // trimap guard is held)
            return renderAgainWithoutGPU( bufferApi ? *bufferApi : GPUApi::OpenGL );
        }
        if ( planesToRender->inputPremult.empty() ) {
            for (InputImagesMap::iterator it2 = it->imgs.begin(); it2 != it->imgs.end(); ++it2) {
                EffectInstancePtr input = getInput(it2->first);
                if (input) {
                    ImagePremultiplicationEnum inputPremult = input->getPremult();
                    if ( !it2->second.empty() ) {
                        const ImagePlaneDesc & comps = it2->second.front()->getComponents();
                        if ( !comps.isColorPlane() ) {
                            inputPremult = eImagePremultiplicationOpaque;
                        }
                    }

                    planesToRender->inputPremult[it2->first] = inputPremult;
                }
            }
        }

        //Render was aborted
        if (inputCode != eRenderRoIRetCodeOk) {
            // The guard (if any) releases its rectangles as not rendered
            return inputCode;
        }
    }

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// End Pre-render input images ////////////////////////////////////////////////////////////


    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////// Allocate planes in the cache ////////////////////////////////////////////////////////////

    ///For all planes, if needed allocate the associated image
    if (hasSomethingToRender) {
        if (args.gpuTarget) {
            outputInRAM = [&]() -> std::optional<GPUChainBreak> {
                const GPUTarget& target = *args.gpuTarget;
                if (!gpuApi) {
                    return hasGPURender ? whyOnCPU() : GPUChainBreak::PlannedCPU;
                }
                if (target.broken) {
                    return target.broken;
                }
                if (target.api != gpuApi) {
                    return GPUChainBreak::OtherAPI;
                }
                if (gpuApi != GPUApi::OpenGL) {
                    return GPUChainBreak::APINotChainedYet;
                }
                if (frameArgs->visitsCount > 1) {
                    // (a plug-in that needs OpenGL: rendered once per reader, as is a node that several nodes read through a Dot, which
                    // counts as one reader. Each reader gets an image of its own, whose texture it may take)
                    return GPUChainBreak::SeveralReaders;
                }
                if ( (planesToRender->planes.size() != 1) || (args.components.size() != 1) ) {
                    return GPUChainBreak::Planes;
                }
                if ( isDuringPaintStroke || (planesToRender->rectsToRender.size() != 1) || planesToRender->rectsToRender.front().isIdentity ||
                     (planesToRender->rectsToRender.front().rect != downscaledImageBounds) ) {
                    return GPUChainBreak::PaintStroke;
                }
                // (the same conversions as in renderHandler(), and at the end of this function)
                const ImagePlaneDesc& plane = planesToRender->planes.begin()->first;
                if ( ( (plane.isColorPlane() ? outputClipPrefComps : plane) != outputClipPrefComps ) ||
                     ( outputClipPrefComps.getNumComponents() != args.components.front().getNumComponents() ) ) {
                    return GPUChainBreak::Components;
                }
                if (outputDepth != args.bitdepth) {
                    return GPUChainBreak::Depth;
                }
                if (inputTarget && inputTarget->hostStep) {
                    return inputTarget->hostStep;
                }
                if ( !glLease->mayKeepImages() ) {
                    return GPUChainBreak::NoWait;
                }
                const std::size_t bytes = static_cast<std::size_t>( downscaledImageBounds.area() ) * 4 * getSizeOfForBitDepth(args.bitdepth);

                return glLease->keptImageFits(bytes) ? std::nullopt : std::optional<GPUChainBreak>(GPUChainBreak::Budget);
            }();
        }
        for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planesToRender->planes.begin();
             it != planesToRender->planes.end(); ++it) {
            const ImagePlaneDesc *components = 0;

            if ( !it->first.isColorPlane() ) {
                //This plane is not color, there can only be a single set of components
                components = &(it->first);
            } else {
                //Find color plane from clip preferences
                for (std::list<ImagePlaneDesc>::const_iterator it = outputComponents.begin(); it != outputComponents.end(); ++it) {
                    if ( it->isColorPlane() ) {
                        components = &(*it);
                        break;
                    }
                }
            }
            assert(components);
            if (!components) {
                continue;
            }

            if (args.gpuTarget && !outputInRAM) {
                assert(useOpenGL && !renderFullScaleThenDownscale && !it->second.fullscaleImage);
                it->second.fullscaleImage = std::make_shared<Image>(*key,
                                                                    Image::makeParams(rod, downscaledImageBounds, par, args.mipmapLevel,
                                                                                      isProjectFormat, *components, args.bitdepth,
                                                                                      planesToRender->outputPremult, fieldingOrder),
                                                                    Image::OnGPU());
                it->second.downscaleImage = it->second.fullscaleImage;
            } else if (!it->second.fullscaleImage) {
                ///The image is not cached
                allocateImagePlane(*key,
                                   rod,
                                   downscaledImageBounds,
                                   upscaledImageBounds,
                                   isProjectFormat,
                                   *components,
                                   args.bitdepth,
                                   planesToRender->outputPremult,
                                   fieldingOrder,
                                   par,
                                   args.mipmapLevel,
                                   renderFullScaleThenDownscale,
                                   storage,
                                   createInCache,
                                   &it->second.fullscaleImage,
                                   &it->second.downscaleImage);
            } else {
                /*
                 * There might be a situation  where the RoD of the cached image
                 * is not the same as this RoD even though the hash is the same.
                 * This seems to happen with the Roto node. This hack just updates the
                 * image's RoD to prevent an assert from triggering in the call to ensureBounds() below.
                 */
                RectD oldRod = it->second.fullscaleImage->getRoD();
                if (oldRod != rod) {
                    oldRod.merge(rod);
                    it->second.fullscaleImage->setRoD(oldRod);
                }


                /*
                 * Another thread might have allocated the same image in the cache but with another RoI, make sure
                 * it is big enough for us, or resize it to our needs.
                 */
                bool hasResized = false;
                // an OfxImage holds the image (Image::BufferPin): it can't be resized in place (#2556)
                bool pinned = false;
                if (!args.calledFromGetImage) {
                    hasResized = it->second.fullscaleImage->ensureBounds(renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds,
                                                                         fillGrownBoundsWithZeroes, fillGrownBoundsWithZeroes, &pinned);
                }
                if (pinned) {
                    // An OfxImage holds the image, whose buffer must not change: a grown copy replaces it in the cache
                    // (with a GPU, where the image was not grown before the bitmap marker, made again after this). The
                    // other renders of the image find the copy and wait for the pixels of this render there, rather
                    // than each growing a copy of their own
                    ImagePtr grown = growPinnedImage(it->second.fullscaleImage,
                                                     renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds,
                                                     fillGrownBoundsWithZeroes, fillGrownBoundsWithZeroes);
                    hasResized = grown != it->second.fullscaleImage;
                    it->second.fullscaleImage = grown;
                    if (!renderFullScaleThenDownscale) {
                        it->second.downscaleImage = it->second.fullscaleImage;
                    }
                } else if (args.calledFromGetImage) {
                    /*
                     * When called from EffectInstance::getImage() we must prevent from taking any write lock because
                     * this image probably already has a lock for read on it. To overcome the write lock, we resize in a
                     * separate image and then we swap the images in the cache directly, without taking the image write lock.
                     */

                    hasResized = it->second.fullscaleImage->copyAndResizeIfNeeded(renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds, fillGrownBoundsWithZeroes, fillGrownBoundsWithZeroes, &it->second.cacheSwapImage);
                    if (hasResized) {
                        ///Work on the swapImg and then swap in the cache
                        ImagePtr swapImg = it->second.cacheSwapImage;
                        it->second.cacheSwapImage = it->second.fullscaleImage;
                        it->second.fullscaleImage = swapImg;
                        if (!renderFullScaleThenDownscale) {
                            it->second.downscaleImage = it->second.fullscaleImage;
                        }
                    }
                }


                /*
                 * Note that the image has been resized and the bitmap explicitly set to 1 in the newly allocated portions (for rotopaint purpose).
                 * We must reset it back to 0 in the last stroke tick RoD.
                 */
                if (hasResized && fillGrownBoundsWithZeroes) {
                    it->second.fullscaleImage->clearBitmap(lastStrokePixelRoD);
                }

                if ( renderFullScaleThenDownscale && (it->second.fullscaleImage->getMipmapLevel() == 0) ) {
                    const RectI bounds = rod.toPixelEnclosing(args.mipmapLevel, par);
                    it->second.downscaleImage = std::make_shared<Image>(*components,
                                                                          rod,
                                                                          downscaledImageBounds,
                                                                          args.mipmapLevel,
                                                                          it->second.fullscaleImage->getPixelAspectRatio(),
                                                                          outputDepth,
                                                                          planesToRender->outputPremult,
                                                                          fieldingOrder,
                                                                          true);

                    it->second.fullscaleImage->downscaleMipmap( rod, it->second.fullscaleImage->getBounds(), 0, args.mipmapLevel, true, it->second.downscaleImage.get() );
                }
            }

            ///The image and downscaled image are pointing to the same image in 2 cases:
            ///1) Proxy mode is turned off
            ///2) Proxy mode is turned on but plug-in supports render scale
            ///Subsequently the image and downscaled image are different only if the plug-in
            ///does not support the render scale and the proxy mode is turned on.
            assert( (it->second.fullscaleImage == it->second.downscaleImage && !renderFullScaleThenDownscale) ||
                    ( ( it->second.fullscaleImage != it->second.downscaleImage || it->second.fullscaleImage->getMipmapLevel() == it->second.downscaleImage->getMipmapLevel() ) && renderFullScaleThenDownscale ) );
        } // for each plane

    } // hasSomethingToRender
#if NATRON_ENABLE_TRIMAP
    if (!guard) {
        // scoped_ptr
        guard.reset(new ImageBitMapMarker_RAII(planesToRender->planes, renderFullScaleThenDownscale, roi, this));
    }
#endif // NATRON_ENABLE_TRIMAP
      ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
      ////////////////////////////// End allocation of planes ///////////////////////////////////////////////////////////////


    //There should always be at least 1 plane to render (The color plane)
    assert( !planesToRender->planes.empty() );

    ///If we reach here, it can be either because the planes are cached or not, either way
    ///the planes are NOT a total identity, and they may have some content left to render.
    EffectInstance::RenderRoIStatusEnum renderRetCode = hasSomethingToRender ? eRenderRoIStatusImageRendered : eRenderRoIStatusImageAlreadyRendered;
    bool renderAborted;

    renderAborted = aborted();
    if (!renderAborted && hasSomethingToRender) {

        // eRenderSafetyInstanceSafe means that there is at most one render per instance
        // NOTE: the per-instance lock should probably be shared between
        // all clones of the same instance, because an InstanceSafe plugin may assume it is the sole owner of the output image,
        // and read-write on it.
        // It is probably safer to assume that several clones may write to the same output image only in the eRenderSafetyFullySafe case.

        // eRenderSafetyFullySafe means that there is only one render per FRAME : the lock is by image and handled in Node.cpp
        ///locks belongs to an instance)


        // The render locks (see RenderLock): the node's lock, never released during the action, then the lock of an
        // Unsafe plug-in, released while the action waits for an upstream render
        std::optional<RenderLock> nodeLock;
        std::optional<RenderLock> pluginLock;


        EffectInstancePtr renderInstance;
        /**
         * Figure out If this node should use a render clone rather than execute renderRoIInternal on the main (this) instance.
         * Reasons to use a render clone is be because a plug-in is eRenderSafetyInstanceSafe or does not support
         * concurrent GL renders.
         **/
        bool useRenderClone = safety == eRenderSafetyInstanceSafe || (safety != eRenderSafetyUnsafe && useOpenGL && !supportsConcurrentOpenGLRenders());
        if (useRenderClone) {
            // (an OpenGL render takes its context after the render locks: then, preferably an instance attached to
            // it, below)
            renderInstance = getOrCreateRenderInstance(nullptr);
        } else {
            renderInstance = shared_from_this();
        }
        assert(renderInstance);

        // Upstream of an OpenGL render action, don't wait for the locks (see RenderLock). No OpenGL context is held by
        // this thread outside one: this render may wait for them (with a queue of a buffer API held, if it is upstream
        // of an OpenCL, Metal or CUDA action: nobody waits for a queue).
        const bool upstreamOfGPUAction = GPURenderAction::isRunning();
        const RenderLock::Mode lockMode = upstreamOfGPUAction ? RenderLock::Mode::eTryLock : RenderLock::Mode::eLock;
        const bool takesNodeLock = (safety == eRenderSafetyInstanceSafe) || (safety == eRenderSafetyUnsafe) ||
                                   ( useRenderClone && ( renderInstance.get() == this ) );
        if (takesNodeLock) {
            // (the last case: no concurrent OpenGL renders, and the main instance is used, which
            // also happens when the effect makes no render clones, e.g. a single-instance OFX plug-in)
            // An Unsafe plug-in renders on the main instance (no render clones): its render action must not run twice at
            // the same time on the node while it waits for an upstream render with its plug-in lock released.
            nodeLock.emplace(&getNode()->getRenderInstancesSharedMutex(), false /*releasable*/, lockMode);
        }
        if ( (safety == eRenderSafetyUnsafe) && ( !nodeLock || nodeLock->owns() ) ) {
            const Plugin* p = getNode()->getPlugin();
            assert(p);
            // not released for an OpenGL render, nor upstream of one: taking it back would wait with the context
            // held. Released in a buffer API's render (OpenCL, Metal, CUDA), whose queue makes no one wait.
            pluginLock.emplace(p->getPluginLock(), !useOpenGL && !upstreamOfGPUAction /*releasable*/, lockMode);
        }
        if ( ( nodeLock && !nodeLock->owns() ) || ( pluginLock && !pluginLock->owns() ) ) {
            assert(upstreamOfGPUAction); // only tried there
            // the GPU render action downstream renders again without the GPU
            pluginLock.reset();
            nodeLock.reset();
            if (useRenderClone) {
                releaseRenderInstance(renderInstance);
            }
            GPURenderAction::refuseWait();
        }

        // The clip preferences of the effect, before the context (#2701): its actions in the OpenGL action take them
        // again at once (the lock is recursive), and never wait with the context held, nor are they refused. Only the
        // main instance's is written (OfxEffectInstance::onMetadataRefreshed()): a render clone's actions never wait
        // for theirs. Upstream of an OpenGL action, only tried, as the render locks.
        std::optional<ClipPreferencesHold> preferencesHold;
        if (useOpenGL) {
            if ( QRecursiveReadWriteLock * preferencesLock = getClipPreferencesLock() ) {
                if ( !ClipPreferencesHold::lockForRender(preferencesLock) ) {
                    pluginLock.reset();
                    nodeLock.reset();
                    if (useRenderClone) {
                        releaseRenderInstance(renderInstance);
                    }
                    GPURenderAction::refuseWait();
                }
                preferencesHold.emplace(preferencesLock);
            }
        }

        // macOS: the autorelease pool of a GPU render (GPUAutoreleasePool), around the context or the queue, the session
        // and the actions; declared first, so destroyed last, after the frame's queue is given back
        std::optional<GPUAutoreleasePool> gpuAutoreleasePool;
        if (useGPU) {
            gpuAutoreleasePool.emplace();
        }

        // The OpenGL context of the action, last in the lock order (see RenderLock): the thread's (a nested action),
        // else one of the frame's device, for which a frame render may wait with the render locks held.
        std::optional<OpenGLActionContext> glActionContext;
        if (useOpenGL) {
            glActionContext.emplace(*glLease);
            glContext = glActionContext->context();
            if (!glContext) {
                // all used by other frames (and this render can't wait), or aborted: the CPU, or fail for a plug-in
                // that needs OpenGL (below)
                glActionContext.reset();
                glNoContext = true;
            } else if (useRenderClone) {
                // preferably an instance attached to this context (or to none): attaching one that is attached to
                // another context first detaches it there (HostSupport's Attachment), which waits for that context
                const OFX::Host::OpenGL::Context* attached = renderInstance->getAttachedOpenGLContext();
                if ( attached && (attached != glContext) ) {
                    EffectInstancePtr fitting = getOrCreateRenderInstance(glContext);
                    if ( ( fitting.get() == this ) && (fitting != renderInstance) && !nodeLock ) {
                        // the main instance, idle and fitting: its node lock is only tried (this thread holds a
                        // context, so it waits for nothing)
                        nodeLock.emplace(&getNode()->getRenderInstancesSharedMutex(), false /*releasable*/,
                                         RenderLock::Mode::eTryLock);
                        if ( !nodeLock->owns() ) {
                            nodeLock.reset();
                            releaseRenderInstance(fitting);
                            fitting.reset();
                        }
                    }
                    if ( fitting && (fitting != renderInstance) ) {
                        // (the node lock taken for the main instance, if it was renderInstance, stays held: no wait)
                        releaseRenderInstance(renderInstance);
                        renderInstance = fitting;
                    }
                }
            }
        }


        ///For eRenderSafetyFullySafe, don't take any lock, the image already has a lock on itself so we're sure it can't be written to by 2 different threads.

        if ( frameArgs->stats && frameArgs->stats->isInDepthProfilingEnabled() ) {
            frameArgs->stats->setGlobalRenderInfosForNode(getNode(), rod, planesToRender->outputPremult, processChannels, frameArgs->tilesSupported, !renderFullScaleThenDownscale, renderMappedMipmapLevel);
        }

# ifdef DEBUG


        /*{
         const std::list<RectToRender>& rectsToRender = planesToRender->rectsToRender;
         qDebug() <<'('<<QThread::currentThread()<<")--> "<< getNode()->getScriptName_mt_safe().c_str() << ": render view: " << args.view << ", time: " << args.time << " No. tiles: " << rectsToRender.size() << " rectangles";
         for (std::list<RectToRender>::const_iterator it = rectsToRender.begin(); it != rectsToRender.end(); ++it) {
         qDebug() << "rect: " << "x1= " <<  it->rect.x1 << " , y1= " << it->rect.y1 << " , x2= " << it->rect.x2 << " , y2= " << it->rect.y2 << "(identity:" << it->isIdentity << ")";
         }
         for (std::map<ImageComponents, PlaneToRender> ::iterator it = planesToRender->planes.begin(); it != planesToRender->planes.end(); ++it) {
         qDebug() << "plane: " <<  it->second.downscaleImage.get() << it->first.getLayerName().c_str();
         }
         qDebug() << "Cached:" << (isPlaneCached.get() != 0) << "Rendered elsewhere:" << planesToRender->isBeingRenderedElsewhere;

         }*/
# endif

        // The OpenGL render of the instance (its Begin/Render/EndSequenceRender actions): the context current on this
        // thread, the instance attached to it (kOfxActionOpenGLContextAttached), the textures (HostSupport's
        // RenderSession)
        std::optional<OpenGLRenderScope> glRenderScope;
        OFX::Host::OpenGL::Attachment* glAttachment = useOpenGL ? renderInstance->getOpenGLAttachment() : nullptr;
        bool attachGLOK = true;
        if (glNoContext) {
            attachGLOK = false;
            // a plug-in that can render on the CPU, or with another GPU API, renders again without OpenGL, the others
            // fail for this render
            renderRetCode = ( (openGLSupport == ePluginOpenGLRenderSupportNeeded) && !otherAPIAfterOpenGL ) ? eRenderRoIStatusRenderFailed : eRenderRoIStatusRenderOutOfGPUMemory;
        } else if (useOpenGL) {
            assert(glContext && glAttachment);
            if (glAttachment) {
                glRenderScope.emplace(*glAttachment, *glContext);
            }
            if ( !glRenderScope || !glRenderScope->ok() ) {
                attachGLOK = false;
                const OfxStatus stat = glRenderScope ? glRenderScope->status() : kOfxStatFailed;
                glRenderScope.reset();
                if ( (stat == kOfxStatErrMemory) || (glAttachment && !glAttachment->failed()) ) {
                    // out of memory, or the context couldn't be made current: render on the CPU if the plug-in can
                    renderRetCode = eRenderRoIStatusRenderOutOfGPUMemory;
                } else {
                    // kOfxActionOpenGLContextAttached returned kOfxStatFailed: "the host should not attempt to
                    // run the plug-in in OpenGL render mode" (ofxGPURender.h). Don't try OpenGL again for this
                    // node, and render with the next GPU API or on the CPU now if the plug-in can (as when it runs out of
                    // GPU memory).
                    // (log it once: other frames may be in flight with the same failure)
                    const bool firstFailure = getNode()->setOpenGLContextAttachFailed();
                    if ( (openGLSupport == ePluginOpenGLRenderSupportYes) || otherAPIAfterOpenGL ) {
                        if (firstFailure) {
                            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ), QDateTime::currentDateTime(),
                                                             tr("Attaching the OpenGL context failed: rendering without OpenGL.") );
                        }
                        renderRetCode = eRenderRoIStatusRenderOutOfGPUMemory;
                    } else {
                        logFailedGPURender(GPUApi::OpenGL);
                        if (firstFailure) {
                            setPersistentMessage( eMessageTypeError, tr("%1 needs OpenGL rendering, but it failed to attach the OpenGL context.")
                                                  .arg( QString::fromUtf8( getNode()->getLabel().c_str() ) ).toStdString() );
                        }
                        renderRetCode = eRenderRoIStatusRenderFailed;
                    }
                }
            } else {
                planesToRender->glContextData = glRenderScope->contextData();
                if (planesToRender->glContextData) {
                    // kNatronOfxImageEffectPropOpenGLContextData: the plug-in renders on several contexts at once
                    renderInstance->setSupportsConcurrentOpenGLRenders();
                }
            }
        }
        // A render with OpenCL, Metal or CUDA: the frame's queue of the API (leased while a GPU render action of the
        // frame runs: no render here waits for anything with it, see RenderLock), the API's thread scope, then
        // HostSupport's RenderSession (an ImageEffect::GPURenderScope) for the Begin/Render/EndSequenceRender actions
        // of the instance, and the session that OfxClipInstance::getImage() uses on this thread. Destroyed in the
        // reverse order, on this thread.
        struct FrameQueue
        {
            GPUFrameResources* resources = nullptr;
            GPUApi api = GPUApi::OpenGL;
            GPUQueueLease* queue = nullptr;
            FrameQueue() = default;
            FrameQueue(const FrameQueue&) = delete;
            FrameQueue& operator=(const FrameQueue&) = delete;
            ~FrameQueue()
            {
                release();
            }
            void release()
            {
                if (queue) {
                    GPUQueueLease* q = queue;
                    queue = nullptr;
                    resources->release(api, q);
                }
            }
        } frameQueue;
        std::unique_ptr<GPUThreadScope> gpuThreadScope;
        std::unique_ptr<GPURenderSession> gpuSession;
        std::optional<GPURenderSessionThread> gpuSessionThread;
        if (bufferApi && attachGLOK) {
            GPUBufferBackend* backend = dynamic_cast<GPUBufferBackend*>( appPTR->getGPUBackend(*bufferApi) );
            OfxEffectInstance* ofxInstance = dynamic_cast<OfxEffectInstance*>( renderInstance.get() );
            assert(gpuResources && backend && ofxInstance);
            if ( gpuResources && backend && ofxInstance && ofxInstance->effectInstance() ) {
                frameQueue.resources = gpuResources;
                frameQueue.api = *bufferApi;
                frameQueue.queue = gpuResources->acquire(*bufferApi);
                if (frameQueue.queue) {
                    gpuThreadScope = backend->threadScope(*frameQueue.queue);
                    GPURenderGeometry geometry;
                    geometry.renderWindow = { roi.x1, roi.y1, roi.x2, roi.y2 };
                    const RectI& bounds = renderFullScaleThenDownscale ? upscaledImageBounds : downscaledImageBounds;
                    geometry.outputBounds = { bounds.x1, bounds.y1, bounds.x2, bounds.y2 };
                    for (const RectToRender& rect : planesToRender->rectsToRender) {
                        for (const auto& input : rect.imgs) {
                            for (const ImagePtr& image : input.second) {
                                if (image) {
                                    const RectI b = image->getBounds();
                                    geometry.maxInputSize = std::max( geometry.maxInputSize, std::max( b.width(), b.height() ) );
                                }
                            }
                        }
                    }
                    gpuSession = backend->openSession(*ofxInstance->effectInstance(), *frameQueue.queue, geometry);
                }
            }
            if ( !gpuSession || !gpuSession->ok() ) {
                // no queue, or the session can't render with the API: the next API, or the CPU
                gpuSession.reset();
                attachGLOK = false;
                renderRetCode = eRenderRoIStatusRenderOutOfGPUMemory;
            } else {
                gpuSessionThread.emplace(gpuSession.get(), false /*spawned*/);
            }
        }
        if (attachGLOK) {
            // the renders upstream that an OpenGL render action needs don't wait (see RenderLock); those of an
            // OpenCL, Metal or CUDA action may (in one nested in an OpenGL action, they don't: the outer one's)
            std::optional<GPURenderAction> gpuRenderAction;
            if (useOpenGL) {
                gpuRenderAction.emplace( renderInstance.get() );
            }
            if (onlyInChain.refused && args.allowGPURendering) {
                logCPURenderOutOfChain(*onlyInChain.refused, getScriptName_mt_safe(), args.time);
            }
            renderRetCode = renderRoIInternal(renderInstance.get(),
                                              args.time,
                                              frameArgs,
                                              safety,
                                              args.mipmapLevel,
                                              args.view,
                                              rod,
                                              par,
                                              planesToRender,
                                              // kOfxImageEffectPropSequentialRenderStatus: "the host is currently rendering in a way so that it
                                              // guarantees sequential rendering", i.e. "in frame order on a single effect instance". The Writer
                                              // of a sequential render (e.g. WriteFFmpeg) always gets it: it may only write a movie then.
                                              // (No special case for Readers: ReadOIIO's "isPlayback" use of the status only matters with its
                                              // OIIO cache, which it creates only on Natron < 2.2, openfx-io d3e96ca; ReadFFmpeg ignores it.)
                                              frameArgs->isSequentialRender && ( frameArgs->frameOrderRender ||
                                                                                 ( isWriter() && (frameArgs->treeRoot == getNode()) ) ),
                                              frameArgs->isRenderResponseToUserInteraction,
                                              nodeHash,
                                              renderFullScaleThenDownscale,
                                              byPassCache,
                                              outputDepth,
                                              outputClipPrefComps,
                                              neededComps,
                                              processChannels);
            ownGPUWaitRefused = gpuRenderAction && gpuRenderAction->refused();
            gpuActionFailed = (useOpenGL || bufferApi) && (renderRetCode == eRenderRoIStatusRenderFailed);
        }
        // the textures freed and the context given back (by the outermost OpenGL action) before the render locks (and
        // the instance); the session of a
        // buffer API, its thread scope and the frame's queue likewise (the queue goes back to its pool when no other
        // GPU render action of the frame uses it)
        glRenderScope.reset();
        glActionContext.reset();
        gpuSessionThread.reset();
        const bool gpuOutOfMemory = gpuSession && gpuSession->outOfMemory();
        gpuSession.reset();
        gpuThreadScope.reset();
        if (gpuOutOfMemory && frameQueue.queue) {
            // after the session gave its buffers back: the next renders on the device, the plug-in's own allocations
            // included, get that memory (GPURenderSession::setOutOfMemory())
            frameQueue.queue->trimBufferPool();
        }
        frameQueue.release();
        if (useRenderClone) {
            releaseRenderInstance(renderInstance);
        }


        renderAborted = aborted();

    } // if (!hasSomethingToRender) {

    if ( GraphDepthGuard::hasFailed() && (renderRetCode != eRenderRoIStatusRenderFailed) ) {
        // Something upstream could not be computed because the graph is too deep (#1440): the result
        // is wrong. Don't let it be marked as rendered in the cache.
        renderRetCode = eRenderRoIStatusRenderFailed;
    }
    if ( GPURenderAction::waitWasRefused() && (renderRetCode != eRenderRoIStatusRenderFailed) ) {
        // An input of this render, or of a render downstream, could not be rendered upstream of a GPU render action
        // (see GPURenderAction): the result may be wrong. Don't let it be marked as rendered in the cache.
        renderRetCode = eRenderRoIStatusRenderFailed;
    }

    if ( !renderAborted && ( (renderRetCode == eRenderRoIStatusImageRendered) || (renderRetCode == eRenderRoIStatusImageAlreadyRendered) ) ) {
        // rendered in frame order by this render, into the cache entry of this key, by this thread or by another one
        // of the frame (already rendered): it may be used from the cache in the next frames of the render. Releasing
        // the claim would make a later frame remove that entry and render the frame again, out of order.
        frameOrderClaim.setRendered();
    }

    // An aborted render does not wait for the pixels of the RoI that other threads are rendering (an abort must not
    // wait): its image may miss them, they may even never be rendered (those threads may be aborted too). It is not
    // an image "already rendered" then, which the viewer would show and keep in its texture cache. The pixels being
    // rendered elsewhere are those that the guard found when it was made: an aborted render that found none still
    // returns its cached image, and one that found some returns none, even if they were finished meanwhile.
    bool abortedWithPixelsPendingElsewhere = false;
#if NATRON_ENABLE_TRIMAP
    assert(guard);
    abortedWithPixelsPendingElsewhere = renderAborted && guard->isBeingRenderedElsewhere();
    bool regionsComplete = true;
    // If the render was aborted or failed (or ran out of GPU memory), or an exception is thrown, the guard
    // releases its rectangles as not rendered.
    if ( !renderAborted && ( (renderRetCode == eRenderRoIStatusImageRendered) || (renderRetCode == eRenderRoIStatusImageAlreadyRendered) ) ) {
        if (renderRetCode == eRenderRoIStatusImageRendered) {
            guard->setRendered();
        }
        if ( guard->isBeingRenderedElsewhere() ) {
            if ( GPURenderAction::isRunning() ) {
                // don't wait for the other thread: the GPU render action downstream renders again without the GPU
                GPURenderAction::refuseWait();
            }
            downstreamRenderLock.release();
        }
        regionsComplete = guard->waitForPendingRegions();
    }
    guard.reset();

    if (!regionsComplete) {
        if ( aborted() ) {
            return eRenderRoIRetCodeAborted;
        }
        // Another thread released pixels of the RoI without rendering them (its render was aborted or
        // failed): render them now. This should converge quickly; give up after a few attempts.
        if (args.renderAgainCount < 3) {
            std::unique_ptr<RenderRoIArgs> newArgs( new RenderRoIArgs(args) );
            ++newArgs->renderAgainCount;

            return renderRoI(*newArgs, outputPlanes);
        }
        qDebug() << getScriptName_mt_safe().c_str() << "renderRoI: some pixels of the RoI could not be rendered";

        return eRenderRoIRetCodeFailed;
    }
#endif // NATRON_ENABLE_TRIMAP

    if ( renderAborted && ( (renderRetCode != eRenderRoIStatusImageAlreadyRendered) || abortedWithPixelsPendingElsewhere ) ) {
        ///Return a NULL image

        if (isDuringPaintStroke) {
            //We know the image will never be used ever again
            getNode()->removeAllImagesFromCache(false);
        }

        return eRenderRoIRetCodeAborted;
    } else if (renderRetCode == eRenderRoIStatusRenderFailed) {
        if (glNoContext) {
            // A plug-in that needs OpenGL got no context for this render only: all the contexts are used by other
            // frames, and this render can't wait for one (a preview, an analysis, an action, the main thread, a
            // nested frame). Not the node's error: no persistent message, the next render may get one, nor the error
            // of the nodes downstream, whose input is missing.
            qDebug() << getScriptName_mt_safe().c_str() << "needs OpenGL rendering, but no OpenGL context is available for this render";
            OpenGLFrameLease::setNeededRenderGotNoContext();

            return eRenderRoIRetCodeFailed;
        }
        if ( GraphDepthGuard::hasFailed() ) {
            // the outermost GraphDepthGuard reports the error
            return eRenderRoIRetCodeFailed;
        }
        if ( GPURenderAction::waitWasRefused() ) {
            // the GPU render action downstream renders again without the GPU
            throw GPURenderWouldWait();
        }
        if ( gpuActionFailed && !OpenGLFrameLease::neededRenderGotNoContext() ) {
            // another error than a failure of the GPU (e.g. kOfxStatFailed): nothing renders the frame next
            logGPURenderFailed(bufferApi ? *bufferApi : GPUApi::OpenGL, getScriptName_mt_safe(), args.time, nullptr);
        }
        ///Throwing this exception will ensure the render stops.
        ///This is slightly clumsy since we already have a render rect code indicating it, we should
        ///use the ret code instead.
        throw std::runtime_error("Rendering Failed");
    } else if (renderRetCode == eRenderRoIStatusRenderOutOfGPUMemory) {
        /// The OpenGL render ran out of memory or failed (kOfxStatGPUOutOfMemory, kOfxStatGPURenderFailed,
        /// kOfxStatErrMemory, an input texture that could not be loaded): recall renderRoI on this node, but
        /// don't use GPU this time if possible
        return renderAgainWithoutGPU( bufferApi ? *bufferApi : GPUApi::OpenGL );
    }


#if DEBUG
    if (hasSomethingToRender && (renderRetCode != eRenderRoIStatusRenderFailed) && !renderAborted) {
        // Kindly check that everything we asked for is rendered!

        for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planesToRender->planes.begin(); it != planesToRender->planes.end(); ++it) {
            if (!frameArgs->tilesSupported) {
                //assert that bounds are consistent with the RoD if tiles are not supported
                const RectD & srcRodCanonical = renderFullScaleThenDownscale ? it->second.fullscaleImage->getRoD() : it->second.downscaleImage->getRoD();
                const RectI srcBounds = srcRodCanonical.toPixelEnclosing(renderFullScaleThenDownscale ? it->second.fullscaleImage->getMipmapLevel() : it->second.downscaleImage->getMipmapLevel(), par);
                const RectI srcRealBounds = renderFullScaleThenDownscale ? it->second.fullscaleImage->getBounds() : it->second.downscaleImage->getBounds();
                assert(srcRealBounds.x1 == srcBounds.x1);
                assert(srcRealBounds.x2 == srcBounds.x2);
                assert(srcRealBounds.y1 == srcBounds.y1);
                assert(srcRealBounds.y2 == srcBounds.y2);
            }

            std::list<RectI> restToRender;
            if (renderFullScaleThenDownscale) {
                it->second.fullscaleImage->getRestToRender(roi, restToRender);
            } else {
                it->second.downscaleImage->getRestToRender(roi, restToRender);
            }
            /*
               We cannot assert that the bitmap is empty because another thread might have started rendering the same image again but
               needed a different portion of the image. The trimap system does not work for abortable renders
             */

            //if ( frameArgs->isCurrentFrameRenderNotAbortable() ) {
                if ( !restToRender.empty() ) {
                    it->second.downscaleImage->printUnrenderedPixels(roi);
                }
                /*
                   If crashing on this assert this is likely due to a bug of the Trimap system.
                   Most likely another thread started rendering the portion that is in restToRender but did not fill the bitmap with 1
                   yet. Do not remove this assert, there should never be 2 threads running concurrently renderHandler for the same roi
                   on the same image.
                 */
                //assert( restToRender.empty() );
            //}
        }
    }
#endif

    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////// Make sure all planes rendered have the requested  format ///////////////////////////

    bool useAlpha0ForRGBToRGBAConversion = args.caller ? args.caller->getNode()->usesAlpha0ToConvertFromRGBToRGBA() : false;
    // the conversion of an alpha-only plane to color (Project::getAlphaToColor())
    const AlphaToColorEnum alphaToColor = getAlphaToColorOfRender();

    // If the caller is not multiplanar, for the color plane we remap it to the components metadata obtained from the metadata pass, otherwise we stick to returning
    //bool callerIsMultiplanar = args.caller ? args.caller->isMultiPlanar() : false;

    //bool multiplanar = isMultiPlanar();
    for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planesToRender->planes.begin(); it != planesToRender->planes.end(); ++it) {
        //If we have worked on a local swapped image, swap it in the cache
        if (it->second.cacheSwapImage) {
            // (if another thread replaced it first, its image stays in the cache, and this render returns its own)
            ignore_result( replaceCachedImage(it->second.cacheSwapImage, it->second.fullscaleImage) );
        }

        //We have to return the downscale image, so make sure it has been computed
        if ( (renderRetCode != eRenderRoIStatusRenderFailed) &&
             renderFullScaleThenDownscale &&
             ( it->second.fullscaleImage->getMipmapLevel() != mipmapLevel ) &&
             !hasSomethingToRender ) {
            assert(it->second.fullscaleImage->getMipmapLevel() == 0);
            if (it->second.downscaleImage == it->second.fullscaleImage) {
                it->second.downscaleImage = std::make_shared<Image>(it->second.fullscaleImage->getComponents(),
                                                                      it->second.fullscaleImage->getRoD(),
                                                                      downscaledImageBounds,
                                                                      args.mipmapLevel,
                                                                      it->second.fullscaleImage->getPixelAspectRatio(),
                                                                      it->second.fullscaleImage->getBitDepth(),
                                                                      it->second.fullscaleImage->getPremultiplication(),
                                                                      it->second.fullscaleImage->getFieldingOrder(),
                                                                      false);
                it->second.downscaleImage->setKey(it->second.fullscaleImage->getKey());
            }

            it->second.fullscaleImage->downscaleMipmap( it->second.fullscaleImage->getRoD(), originalRoI, 0, args.mipmapLevel, false, it->second.downscaleImage.get() );
        }

        const ImagePlaneDesc* comp = 0;
        if ( !it->first.isColorPlane() ) {
            comp = &it->first;
        } else {
            // If we were requested the color plane, we rendered what the node's metadata is for the color plane. Map it to what was requested
            for (std::list<ImagePlaneDesc>::const_iterator it2 = args.components.begin(); it2 != args.components.end(); ++it2) {
                if ( it2->isColorPlane() ) {
                    comp = &(*it2);
                    break;
                }
            }
        }
        assert(comp);
        ///The image might need to be converted to fit the original requested format
        if (comp) {
            const RectI downscaledOriginalRoI = originalRoI.toNewMipmapLevel(originalRoIMipmapLevel, args.mipmapLevel, par, rod);
            it->second.downscaleImage = convertPlanesFormatsIfNeeded(getApp(), it->second.downscaleImage, downscaledOriginalRoI, *comp, args.bitdepth, useAlpha0ForRGBToRGBAConversion, alphaToColor, planesToRender->outputPremult, -1);
            assert(it->second.downscaleImage->getComponents() == *comp && it->second.downscaleImage->getBitDepth() == args.bitdepth);

            outputPlanes->insert( std::make_pair(*comp, it->second.downscaleImage) );
        }

#ifdef DEBUG
        const RectI renderedImageBounds = rod.toPixelEnclosing(args.mipmapLevel, par);
        const RectI expectedContainedRoI = args.roi.intersect(renderedImageBounds);
        if ( !it->second.downscaleImage->getBounds().contains(expectedContainedRoI) ) {
            qDebug() << "[WARNING]:" << getScriptName_mt_safe().c_str() << "rendered an image with an RoI that fell outside its bounds.";
        }
#endif
    }


    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ////////////////// End requested format conversion ////////////////////////////////////////////////////////////////////


    ///// Termination
#ifdef DEBUG
    if ( outputPlanes->size() != args.components.size() ) {
        qDebug() << "Requested:";
        for (std::list<ImagePlaneDesc>::const_iterator it = args.components.begin(); it != args.components.end(); ++it) {
            qDebug() << it->getPlaneID().c_str();
        }
        qDebug() << "But rendered:";
        for (std::map<ImagePlaneDesc, ImagePtr>::iterator it = outputPlanes->begin(); it != outputPlanes->end(); ++it) {
            if (it->second) {
                qDebug() << it->first.getPlaneID().c_str();
            }
        }
    }
#endif

    const auto logged = [](const std::optional<GPUApi>& api) { return api && gpuRenderLogEnabled(*api); };
    if ( args.gpuTarget && hasGPURender && ( logged(gpuApi) || logged(args.gpuTarget->api) ) ) {
        if ( !outputInRAM && planesToRender->planes.begin()->second.downscaleImage->isRAMValid() ) {
            // the plug-in rendered in a texture of another depth (OfxEffectInstance::render())
            outputInRAM = GPUChainBreak::Depth;
        }
        // one of the two renders on the GPU
        if ( outputInRAM && ( args.gpuTarget->api || (gpuApi && hasSomethingToRender) ) ) {
            logGPUChainBroken( getNode()->getFullyQualifiedName(), args.gpuTarget->consumer, args.time, *outputInRAM, glLease ? glLease->renderID() : 0 );
        }
    }

    assert( !outputPlanes->empty() );
    // a frame rendered: the error log may say again that a frame was not rendered (renderAgainWithoutGPU)
    if ( _imp->openGLBusyLogged.load(std::memory_order_relaxed) ) {
        _imp->openGLBusyLogged = false;
    }

    return eRenderRoIRetCodeOk;
} // renderRoI

EffectInstance::RenderRoIStatusEnum
EffectInstance::renderRoIInternal(EffectInstance* self,
                                  double time,
                                  const ParallelRenderArgsPtr & frameArgs,
                                  RenderSafetyEnum safety,
                                  unsigned int mipmapLevel,
                                  ViewIdx view,
                                  const RectD & rod, //!< effect rod in canonical coords
                                  const double par,
                                  const ImagePlanesToRenderPtr & planesToRender,
                                  bool isSequentialRender,
                                  bool isRenderMadeInResponseToUserInteraction,
                                  U64 nodeHash,
                                  bool renderFullScaleThenDownscale,
                                  bool byPassCache,
                                  ImageBitDepthEnum outputClipPrefDepth,
                                  const ImagePlaneDesc& outputClipPrefsComps,
                                  const ComponentsNeededMapPtr & compsNeeded,
                                  const std::bitset<4> processChannels)
{
    EffectInstance::RenderRoIStatusEnum retCode;

    assert( !planesToRender->planes.empty() );

    ///Add the window to the project's available formats if the effect is a reader.
    ///Do not do this if in the main-thread (=noRenderThread = -1) otherwise we will change the parallel render args TLS
    ///which will lead to asserts down the stream.
    ///The project format must not change during a render (#1294): Writers and the RoD of the nodes that
    ///depend on the project format would differ between the first frames and the next ones. The project format is
    ///auto-set from the first Reader on the main thread, when its metadata is computed (see refreshMetadata_internal),
    ///so here it may only be auto-set if it is already equal to the Reader's format.
    if ( self->isReader() && ( QThread::currentThread() != qApp->thread() ) ) {
        Format frmt;
        RectI formatRect = self->getOutputFormat();
        frmt.set(formatRect);
        frmt.setPixelAspectRatio(par);
        self->getApp()->getProject()->setOrAddProjectFormat(frmt, /*skipAdd=*/false, /*mayChangeFormat=*/false);
    }

    unsigned int renderMappedMipmapLevel = 0;

    for (std::map<ImagePlaneDesc, EffectInstance::PlaneToRender>::iterator it = planesToRender->planes.begin(); it != planesToRender->planes.end(); ++it) {
        it->second.renderMappedImage = renderFullScaleThenDownscale ? it->second.fullscaleImage : it->second.downscaleImage;
        if ( it == planesToRender->planes.begin() ) {
            renderMappedMipmapLevel = it->second.renderMappedImage->getMipmapLevel();
        }
    }

    RenderScale renderMappedScale( RenderScale::fromMipmapLevel(renderMappedMipmapLevel) );
    RenderingFunctorRetEnum renderStatus = eRenderingFunctorRetOK;
    if ( planesToRender->rectsToRender.empty() ) {
        retCode = EffectInstance::eRenderRoIStatusImageAlreadyRendered;
    } else {
        retCode = EffectInstance::eRenderRoIStatusImageRendered;
    }


    ///Notify the gui we're rendering
    NotifyRenderingStarted_RAIIPtr renderingNotifier;
    if ( !planesToRender->rectsToRender.empty() ) {
        renderingNotifier = std::make_shared<NotifyRenderingStarted_RAII>( self->getNode().get() );
    }



    // In an OpenGL action and upstream of one, the clip preferences of the effect from before its first action here
    // (the frame range, then the Begin Sequence Render action) to after the End one (#2701): the actions in between
    // take them again at once, and none of them is refused, which would leave a Begin without its End
    // ("kOfxImageEffectActionEndSequenceRender action will be called on the instance", ofxImageEffect.h). Elsewhere
    // each action takes them: the tiles of a FullySafeFrame effect, on other threads, wait for them, and a lock held
    // here would make them wait for this thread behind a writer.
    std::optional<ClipPreferencesHold> preferencesHold;
    if ( GPURenderAction::isRunning() ) {
        if ( QRecursiveReadWriteLock * preferencesLock = self->getClipPreferencesLock() ) {
            if ( !ClipPreferencesHold::lockForRender(preferencesLock) ) {
                // renderRoI() fails, and the GPU render action downstream renders again without the GPU
                GPURenderAction::markWaitRefused();

                return eRenderRoIStatusRenderFailed;
            }
            preferencesHold.emplace(preferencesLock);
        }
    }

    double firstFrame, lastFrame;
    self->getFrameRange_public(nodeHash, &firstFrame, &lastFrame);


    ///We only need to call begin if we've not already called it.
    bool callBegin = false;

    /// call beginsequenceRender here if the render is sequential
    SequentialPreferenceEnum pref = self->getNode()->getCurrentSequentialRenderSupport();
    if ( !self->isWriter() || (pref == eSequentialPreferenceNotSequential) ) {
        callBegin = true;
    }


    // kOfxPropIsInteractive of Begin/EndSequenceRender: "is this a single frame render due to user interaction
    // in a GUI, or a proper full sequence render" (ofxImageEffect.h). A render in the GUI is interactive,
    // except a render on disk, whose tree root is a writer or a DiskCache. (Other output effects are GUI
    // renders: the viewer, and the Output node of a group, the tree root of the group's preview render.)
    // Begin and End get the same value, and a frame step of 1 (a single frame is rendered).
    EffectInstancePtr rootEffect = frameArgs->treeRoot ? frameArgs->treeRoot->getEffectInstance() : EffectInstancePtr();
    const bool isDiskRender = rootEffect && rootEffect->isDiskRenderNode();
    const bool isInteractiveRender = !appPTR->isBackground() && !isDiskRender;

    // EndSequenceRender only after a BeginSequenceRender that succeeded (as in the scheduler's sequence renders,
    // OutputSchedulerThread.cpp): after a successful Begin, "kOfxImageEffectActionEndSequenceRender action will be
    // called on the instance" (Begin's \post, ofxImageEffect.h), also if the render is aborted or fails; a failed Begin
    // is followed by no Render, and a precondition of End is that "kOfxImageEffectActionRender action was called at
    // least once on the instance" (End's \pre)
    bool beginSucceeded = false;
    if (callBegin) {
        assert( planesToRender->useOpenGL || self->isSupportedRenderScale(self->supportsRenderScaleMaybe(), renderMappedScale) );
        if (self->beginSequenceRender_public(time, time, 1, isInteractiveRender, renderMappedScale, isSequentialRender,
                                       isRenderMadeInResponseToUserInteraction, frameArgs->draftMode, view, planesToRender->useOpenGL, planesToRender->glContextData) == eStatusFailed) {
            renderStatus = eRenderingFunctorRetFailed;
        } else {
            beginSucceeded = true;
        }
    }


    /*
     * All channels will be taken from this input if some channels are marked to be not processed
     */
    int preferredInput = self->getNode()->getPreferredInput();
    if ( (preferredInput != -1) && self->isInputMask(preferredInput) ) {
        preferredInput = -1;
    }


    if (renderStatus != eRenderingFunctorRetFailed) {
        // The tiles in parallel, without a GPU for what they render (OpenGLParallelWork, #1927); one after the other on
        // this thread with a plug-in upstream that can't render on the CPU, which only the frame's thread may render with
        // a GPU (upstreamNeedsGPU), and while this thread holds an OpenGL context (an upstream render fetched in an
        // OpenGL action): the tile threads could wait for render locks or pixels of a thread that waits for that
        // context (see RenderLock)
        if ( (safety == eRenderSafetyFullySafeFrame) && (planesToRender->rectsToRender.size() > 1) && !planesToRender->useGPU &&
             !frameArgs->upstreamNeedsGPU && !OpenGLFrameLease::contextOfThisThread() ) {
            QThread* currentThread = QThread::currentThread();
            std::unique_ptr<Implementation::TiledRenderingFunctorArgs> tiledArgs(new Implementation::TiledRenderingFunctorArgs);
            tiledArgs->renderFullScaleThenDownscale = renderFullScaleThenDownscale;
            tiledArgs->isRenderResponseToUserInteraction = isRenderMadeInResponseToUserInteraction;
            tiledArgs->firstFrame = firstFrame;
            tiledArgs->lastFrame = lastFrame;
            tiledArgs->preferredInput = preferredInput;
            tiledArgs->mipmapLevel = mipmapLevel;
            tiledArgs->renderMappedMipmapLevel = renderMappedMipmapLevel;
            tiledArgs->rod = rod;
            tiledArgs->time = time;
            tiledArgs->view = view;
            tiledArgs->par = par;
            tiledArgs->byPassCache = byPassCache;
            tiledArgs->outputClipPrefDepth = outputClipPrefDepth;
            tiledArgs->outputClipPrefsComps = outputClipPrefsComps;
            tiledArgs->processChannels = processChannels;
            tiledArgs->planes = planesToRender;
            tiledArgs->compsNeeded = compsNeeded;

            std::function<RenderingFunctorRetEnum(const RectToRender&)> render = [&](const RectToRender& rect) {
                // on a thread of the pool: QtConcurrent::mapped() (Qt 5.15 and Qt 6) gives its future no runnable that
                // waitForFinished() could run on this thread, which only waits (#2235)
                const OpenGLParallelWork parallelWork;

                return self->_imp->tiledRenderingFunctor(*tiledArgs, rect, currentThread);
            };

            QFuture<RenderingFunctorRetEnum> ret = QtConcurrent::mapped(planesToRender->rectsToRender, render);
            ret.waitForFinished();
            QFuture<EffectInstance::RenderingFunctorRetEnum>::const_iterator it2;

            for (it2 = ret.begin(); it2 != ret.end(); ++it2) {
                if ( (*it2) == EffectInstance::eRenderingFunctorRetFailed ) {
                    renderStatus = eRenderingFunctorRetFailed;
                    break;
                } if ( (*it2) == EffectInstance::eRenderingFunctorRetAborted ) {
                    renderStatus = eRenderingFunctorRetFailed;
                    break;
                } else if ( (*it2) == EffectInstance::eRenderingFunctorRetOutOfGPUMemory ) {
                    renderStatus = eRenderingFunctorRetOutOfGPUMemory;
                    break;
                }
            }
        } else {
            for (std::list<RectToRender>::const_iterator it = planesToRender->rectsToRender.begin(); it != planesToRender->rectsToRender.end(); ++it) {
                RenderingFunctorRetEnum functorRet = self->_imp->tiledRenderingFunctor(*it,  renderFullScaleThenDownscale, isSequentialRender, isRenderMadeInResponseToUserInteraction, firstFrame, lastFrame, preferredInput, mipmapLevel, renderMappedMipmapLevel, rod, time, view, par, byPassCache, outputClipPrefDepth, outputClipPrefsComps, compsNeeded, processChannels, planesToRender);

                if ( (functorRet == eRenderingFunctorRetFailed) || (functorRet == eRenderingFunctorRetAborted) || (functorRet == eRenderingFunctorRetOutOfGPUMemory) ) {
                    renderStatus = functorRet;
                    break;
                }

            } // for (std::list<RectI>::const_iterator it = rectsToRender.begin(); it != rectsToRender.end(); ++it) {
        }
    } // if (renderStatus != eRenderingFunctorRetFailed) {

    ///never call endsequence render here if the render is sequential
    if (beginSucceeded) {
        assert( planesToRender->useOpenGL || self->isSupportedRenderScale(self->supportsRenderScaleMaybe(), renderMappedScale) );
        if (self->endSequenceRender_public(time, time, 1, isInteractiveRender, renderMappedScale,
                                     isSequentialRender,
                                     isRenderMadeInResponseToUserInteraction,
                                     frameArgs->draftMode,
                                     view, planesToRender->useOpenGL, planesToRender->glContextData) == eStatusFailed) {
            renderStatus = eRenderingFunctorRetFailed;
        }
    }

    if (renderStatus != eRenderingFunctorRetOK) {
        if (renderStatus == eRenderingFunctorRetOutOfGPUMemory) {
            retCode = eRenderRoIStatusRenderOutOfGPUMemory;
        } else {
            retCode = eRenderRoIStatusRenderFailed;
        }
    }

    return retCode;
} // renderRoIInternal

NATRON_NAMESPACE_EXIT
