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


#ifndef GPUCONTEXTPOOL_H
#define GPUCONTEXTPOOL_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <ofxhOpenGLContext.h>
#include <ofxhOpenGLRender.h>

#include "Engine/EngineFwd.h"
#include "Engine/GPURender.h"
#include "Engine/ImageKey.h"

NATRON_NAMESPACE_ENTER

/*
 * Natron's OpenGL rendering on openfx HostSupport (openfx::HostSupportOpenGL, #1984):
 * - the renderers are listed once, at startup, before the OFX plug-in scan (GPUContextPool::probe());
 * - each enabled renderer (Preferences > GPU Rendering) is a device with its own
 *   OFX::Host::OpenGL::ContextPool of at most "No. of OpenGL Contexts" contexts;
 * - a frame render picks one device for its whole tree (OpenGLFrameLease, in ParallelRenderArgsSetter), and each
 *   OpenGL render action takes a context of it after its render locks, last in the lock order
 *   (OpenGLActionContext); a thread that holds a context waits for nothing that may wait for a context;
 * - only the frame's thread renders with OpenGL: the renders of the tiles and of the multi-thread suite
 *   threads are on the CPU (OpenGLParallelWork, #1927);
 * - one OpenGL render of an instance at a time per context, in a RenderSession (OpenGLRenderScope),
 *   which attaches the instance, uploads the inputs, sets the output texture and reads it back into
 *   the output image (an OpenGL render isn't cached);
 * - between two connected nodes that render with OpenGL, the image stays in its texture instead (GPUChain.h): the
 *   second node renders on the same context (OpenGLFrameLease), and the image is only copied to RAM if something
 *   needs its pixels there (OpenGLFrameLease::ensureRAM()). No context is held between the two renders;
 * - each context keeps the textures of its finished renders for the next ones (HostSupport's
 *   Hooks::bufferPoolBytes), within kTexturePoolBytesPerDevice shared by the contexts of a device
 *   (texturePoolBytesPerContext()), trimmed with the other GPU APIs' pools (trimUnclaimedTexturePools()).
 * See Documentation/source/maintainers/rendering.rst, "GPU renders".
 */

/// An OpenGL renderer that a backend of HostSupport can create contexts on (OFX::Host::OpenGL::RendererInfo)
struct OpenGLRendererInfo
{
    std::string backend;        ///< OFX::Host::OpenGL::backendName(): "egl-device", "cgl", "wgl", ...
    int id = -1;                ///< RendererInfo::id: the renderer of the backend, -1 for its default
    std::string vendorName, rendererName, glVersionString, glslVersionString;
    int maxTextureSize = 0;
    std::int64_t maxMemBytes = 0; ///< dedicated video memory, 0 if unknown
    bool software = false;      ///< no hardware acceleration (llvmpipe, Apple Software Renderer, ...)

    /// the stable identity stored in the settings: "backend:id:vendor renderer"
    std::string key() const;
    /// the name shown to the user, which Natron 2.5 stored as its choice of renderer: "vendor renderer version"
    std::string label() const;
};

/// The choice of renderers, without any OpenGL call (for the tests)
namespace OpenGLRenderers {
/// The renderers Natron may render on, from those listRenderers() gave: the hardware ones first (in their
/// order), then the software ones if allowSoftware; a renderer listed by several backends (same vendor,
/// renderer and version) only once, from the first backend that lists it.
std::vector<OpenGLRendererInfo> usable(const std::vector<OpenGLRendererInfo>& listed, bool allowSoftware);

/// Why no renderer is usable (usable() is empty), for the user (#2151): none was listed; only software renderers
/// were listed, which allowSoftware (NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1) would accept; or the listed ones don't
/// meet the requirements of Natron's OpenGL rendering.
std::string noUsableRendererReason(const std::vector<OpenGLRendererInfo>& listed, bool allowSoftware);

/// NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1: render with a software renderer (e.g. Mesa's llvmpipe on the
/// Linux CI, #2083). Otherwise the software renderers are refused (Hooks::acceptSoftware false).
bool softwareAllowed();

/// Whether the GL_RENDERER string renderer is Mesa's software rasterizer llvmpipe (e.g. "llvmpipe (LLVM 15.0.7, 256
/// bits)"), whose threads inherit the floating-point exception trapping of the thread that starts them, and whose
/// JIT-compiled shaders raise floating-point exceptions (SIGFPE in a debug build, #1537).
bool isLlvmpipe(const std::string& renderer);

/// The renderer (GL_RENDERER) of the llvmpipe that Natron will use, from those listRenderers() gave, or "" if it uses
/// none: an llvmpipe among the usable() renderers (it may render), or, when no listed renderer is hardware, the listed
/// llvmpipe (the viewer's context will be one too). An llvmpipe listed next to a GPU and refused (allowSoftware false,
/// e.g. the software device that GLVND's EGL lists on a desktop with a GPU) is not used.
std::string usedLlvmpipe(const std::vector<OpenGLRendererInfo>& listed, bool allowSoftware);

/// Debug builds: if renderer (GL_RENDERER) is llvmpipe, turns the trapping of floating-point exceptions off, as
/// NATRON_NO_FP_TRAPS=1 does: in this thread, and in every trapping scope that starts or ends after (the render
/// threads), with a one-line message. A thread that is already in its trapping scope keeps it until the scope ends.
/// Other renderers (real GPUs) keep the trapping. Nothing in a release build, which doesn't trap.
void untrapForRenderer(const std::string& renderer);
} // namespace OpenGLRenderers

struct GPUContextPoolPrivate;
class GPUContextPool
{
public:
    GPUContextPool();
    ~GPUContextPool();

    GPUContextPool(const GPUContextPool&) = delete;
    GPUContextPool& operator=(const GPUContextPool&) = delete;

    /// the hooks given to HostSupport: Natron's log, and the floating-point exceptions masked around driver calls
    const OFX::Host::OpenGL::Hooks& hooks() const;
    /// hooks(), with the texture pool of a context created now: texturePoolBytesPerContext() of the contexts per device
    OFX::Host::OpenGL::Hooks contextHooks() const;

    /// The bytes of idle textures that the contexts of a device keep for later renders, together (the bound of each
    /// API's Device for the buffer APIs, HostSupport's default)
    static constexpr unsigned long long kTexturePoolBytesPerDevice = 512ull << 20;
    /// The bound of each context (Hooks::bufferPoolBytes), for maxContextsPerDevice contexts on a device: its share of
    /// kTexturePoolBytesPerDevice. A context keeps the bound it was created with: after a change of "No. of OpenGL
    /// Contexts", the contexts created before keep theirs.
    static unsigned long long texturePoolBytesPerContext(int maxContextsPerDevice);
    /**
     * @brief Deletes the idle textures of the contexts of every device (HostSupport's ContextPool::trimTexturePools()):
     * those of the context that the calling thread holds now, the others' when they are next made current (OpenGL
     * deletes a texture in the context current on the calling thread, and another thread may be rendering on them).
     * Returns true if it deleted some now.
     **/
    bool trimTexturePools();
    /**
     * @brief Deletes now the idle textures of the contexts of every device that no render is lent and no thread holds
     * or reserves (HostSupport's ContextPool::trimUnclaimedTexturePools()), the others' when they are next made
     * current. Also those of the contexts that instances are attached to (an instance that rendered with OpenGL stays
     * attached until its node is deleted, a cleared render clone until a later OpenGL frame on its device): they stay
     * attached, with no kOfxActionOpenGLContextDetached, and no GL object of the plug-in is deleted. For the trims
     * outside the renders (OpenGLBackend::trimBufferPools()). The trim makes each context current on a thread of its
     * own, which has no current context: the calling thread may have one of Qt's (the viewer's), of another API than
     * the pool's on Linux (GLX, the pool's being EGL), which HostSupport can neither save nor restore. Waits for that
     * thread; if no thread can be started, it is trimTexturePools() (a warning). Returns true if it deleted some now.
     **/
    bool trimUnclaimedTexturePools();

    /**
     * @brief Lists the renderers and creates a context on the default one (once, at startup, before the
     * OFX plug-in scan). False, with the reason in *error, if there is no usable renderer: then Natron
     * renders without OpenGL and the pool is never asked for a context.
     **/
    bool probe(std::string* error);
    /// the usable renderers (OpenGLRenderers::usable()), in the order of the Preferences
    const std::vector<OpenGLRendererInfo>& renderers() const;

    /// Sets the devices that render (indices in renderers()) and the number of contexts of each.
    /// The devices already created keep their contexts; the others are created when first needed.
    void setDevices(const std::vector<int>& enabled, int maxContextsPerDevice);
    std::vector<int> devices() const;

    /// A context for the frame render key, on one of the devices: one with a free context, from the next device
    /// (round-robin); else, if wait, waits on the next device until a context is released or abort() returns true
    /// (checked when wake() is called). nullptr if none (aborted, none free without wait, or none can be created).
    /// With *device >= 0 (one of devices()), on that device only (one device per frame). Each non-null result needs a
    /// release(key, *device).
    OFX::Host::OpenGL::Context* acquire(const void* key, int* device, bool wait,
                                        const std::function<bool()>& abort = {});
    /// A given context of device, for a render that reads an image which is on it only (GPUChain.h): waits until it is
    /// released, or until abort() returns true. nullptr if aborted, or if the context is no longer one of the pool's
    OFX::Host::OpenGL::Context* acquireContext(const void* key, int device, const OFX::Host::OpenGL::Context* context,
                                               const std::function<bool()>& abort);

    /// image stays on device for the next node of its frame (GPUChain.h), until it is destroyed or read
    void addKeptImage(int device, const std::shared_ptr<OFX::Host::ImageEffect::GPUImage>& image);
    /// Whether an image of that size may stay on device (-1: any of devices()) with those that the frames in flight keep
    /// there already: a quarter of the device's memory for all of them, 1 GB if it is unknown. The rest is for the plug-ins,
    /// the idle textures and the other programs. Frames that ask at the same time may exceed it by an image each. The
    /// textures of images that are gone count until they are deleted: if it doesn't fit because of them
    /// only, trimUnclaimedTexturePools() first.
    bool keptImageFits(int device, std::size_t bytes);
    /// the size of the textures that the images that are gone left on device (-1: on all of devices()), deleted when their
    /// context is next current
    std::size_t pendingDeletionBytes(int device) const;
    /// for the tests: the budget of each device, or the one above if it is negative
    void setKeptImagesBudgetForTests(std::int64_t bytes);

    /// the maximum texture size of device (an index in renderers()), or the smallest of devices() if it is -1
    int maxTextureSize(int device) const;
    void release(const void* key, int device);
    /// wakes the frame renders waiting for a context, so that they check their abort (AbortableRenderInfo)
    void wake();
    /// the number of contexts of all the devices
    int maxContexts() const;

    /**
     * @brief Keeps instance (a render clone being destroyed, e.g. on a parameter change in the main thread) until it
     * is detached from its context (kOfxActionOpenGLContextDetached): detaching it now would wait, on the main
     * thread, for the render thread that holds the context. The next frame render that takes that context, which
     * holds no context then and is its only user, detaches it (detachDeferred()); at exit, clear() does.
     **/
    void deferDetach(const EffectInstance* mainInstance, const EffectInstancePtr& instance);
    /// detaches the deferred clones of context (on the thread of a frame render that just took it), and has them
    /// destroyed on the main thread (destroyDetached())
    void detachDeferred(const OFX::Host::OpenGL::Context* context) noexcept;
    /// detaches (on this thread, the main one) and destroys the deferred clones of mainInstance, before it is
    /// destroyed: they share its parameters (#1801)
    void detachDeferredClonesOf(const EffectInstance* mainInstance);
    /// destroys the render clones detached by render threads, and the effects of destroyLater() (main thread; at
    /// exit, before the plug-ins are unloaded). The main instance of each clone outlives it, even if its last
    /// reference drops meanwhile, e.g. in a dialog that a clone's kOfxActionDestroyInstance opens (#2133). Returns
    /// whether effects are left (a nested call left them, and the next call, posted, destroys them).
    bool destroyDetached();

    /**
     * @brief The deleter of the effects (OFX and built-in) and of the OFX render clones: an effect is destroyed on the
     * main thread.
     * - kOfxActionDestroyInstance is a main-thread action: "The only actions that can be called on a render thread
     *   are..." the render, sequence render, identity, frames needed, RoD and RoI actions (ofxThreadSafety.rst, OFX
     *   1.5.1 and openfx main), and an effect is a QObject of the main thread. Its last reference may still drop on a
     *   render thread: a node deleted while a tile of a downstream render holds its effect (its regions of interest,
     *   identity input or transform concatenations), which the tile releases when it ends (#2240).
     * - An effect attached to an OpenGL context can only be detached (kOfxActionOpenGLContextDetached) on a thread
     *   that holds no context, or only that one: a thread that holds or reserves a context waits for no other one
     *   (HostSupport's Attachment::detach() fails at once, and the plug-in's OpenGL resources would leak until quit),
     *   and the render clones of a main instance may be attached to any context (#2133).
     * So an effect whose last reference drops on another thread than the main one, or on a thread that holds,
     * reserves or leases a context (OpenGLActionContext), is destroyed by destroyDetached() on the main thread, when its
     * event loop runs; the others now.
     **/
    struct EffectDeleter
    {
        void operator()(EffectInstance* effect) const noexcept;

        bool* ownerFailed = nullptr; ///< set by destroyLater() while it makes the new owner
    };

    /// Destroys the contexts (at exit, once no instance is attached to them)
    void clear();

private:
    /// the pools of the devices (a pool stays until clear(), at exit)
    std::vector<OFX::Host::OpenGL::ContextPool*> pools() const;
    /// destroyDetached() later, on the main thread
    void postDestroyDetached();
    /// If this is not the main thread, or if it holds, reserves or leases a context, owns effect (its last reference
    /// dropped) for destroyDetached(), and returns true; false: the caller destroys it now
    bool destroyLater(EffectInstance* effect) noexcept;

    std::unique_ptr<GPUContextPoolPrivate> _imp;
};

/**
 * @brief OpenGL as one of the GPU APIs (GPURender.h): its devices are the renderers of the pool, its stable identity
 * OpenGLRendererInfo::key(), and the devices that render are the pool's (GPUContextPool::setDevices()). Its renders
 * use OpenGLActionContext and OpenGLRenderScope, not GPUBufferBackend's sessions.
 **/
class OpenGLBackend
    : public GPUApiBackend
{
public:
    explicit OpenGLBackend(GPUContextPool* pool);

    /// GPUContextPool::probe(), and the devices from its renderers
    virtual bool probe(std::string* why) OVERRIDE;
    /// the same renderer of the backend with another id ("backend:<id>:name"), or Natron 2.5's choice (the label)
    virtual bool matchesByFallback(const GPUDeviceInfo& device, const std::string& key) const OVERRIDE;
    virtual bool softwareAllowed() const OVERRIDE;
    virtual const char* softwareAllowedVariable() const OVERRIDE { return "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER"; }
    /// and to the pool, with "No. of OpenGL Contexts" contexts each
    virtual void setEnabledDevices(const std::vector<int>& enabled) OVERRIDE;
    /// kOfxImageEffectPropOpenGLRenderSupported is set by OfxHost::setProperties() (it has a cache file per value)
    virtual void setHostProperties(OFX::Host::Property::Set& /*host*/) const OVERRIDE {}
    /// the idle textures of the contexts (GPUContextPool::trimUnclaimedTexturePools()): now on the contexts that no
    /// render or thread holds, instances attached or not, the others' when they are next made current
    virtual void trimBufferPools() OVERRIDE;

private:
    GPUContextPool* const _pool;
};

/**
 * @brief The OpenGL slot of a frame render: which device the frame uses, and whether its OpenGL actions may wait for
 * a context. It holds no context: an OpenGL render action takes one when it starts, after its render locks (and the
 * queues of the other GPU APIs), last in the lock order, and the outermost one gives it back (OpenGLActionContext).
 * A thread that holds a context never waits for anything (EffectInstanceRenderRoI.cpp, RenderLock).
 **/
class OpenGLFrameLease
{
public:
    /// needed: a node of the frame's tree may render with OpenGL. Only the render of a frame by a render thread
    /// (isFrameRender, not on the main thread, not nested in another frame render of the thread) may wait for a
    /// context, with abortInfo checked; the others take a free one or none (the CPU).
    /// time: the frame, for the log
    OpenGLFrameLease(bool needed, bool isFrameRender, const AbortableRenderInfoPtr& abortInfo, double time = 0.);
    ~OpenGLFrameLease();

    OpenGLFrameLease(const OpenGLFrameLease&) = delete;
    OpenGLFrameLease& operator=(const OpenGLFrameLease&) = delete;

    /// a node of the tree may render with OpenGL, and OpenGL rendering is enabled and available
    bool wanted() const { return _wanted; }
    /// A render on the calling thread may render with OpenGL (its context taken in the action): wanted(), on the
    /// frame's thread outside a parallel work (OpenGLParallelWork); false on another thread (the CPU, #1927)
    bool mayUseOpenGLOnThisThread() const;
    /// the maximum texture size of the frame's device (before its first context, the smallest of the devices)
    int maxTextureSize() const;
    std::thread::id owner() const { return _owner; }

    /**
     * @brief The render of a node on this thread (EffectInstance::renderRoI()), for setNeededRenderGotNoContext(). The
     * renders that it needs and that run on this thread, the nodes upstream of it, are nested in it. The nodes downstream
     * of a plug-in that needs OpenGL render on the frame's thread (ParallelRenderArgs::upstreamNeedsGPU), so the renders
     * that are nested on this thread are the only ones that fail with it.
     **/
    class NodeRenderScope
    {
    public:
        NodeRenderScope();
        ~NodeRenderScope();

        NodeRenderScope(const NodeRenderScope&) = delete;
        NodeRenderScope& operator=(const NodeRenderScope&) = delete;

    private:
        friend class OpenGLFrameLease;
        bool _neededRenderGotNoContext = false;
        NodeRenderScope* const _previous;
        static thread_local NodeRenderScope* tCurrent;
    };

    /// A plug-in that needs OpenGL got no context in the render of its node on this thread (all were used by other
    /// frames, and this render could not wait): its render failed, and so do the renders of the nodes downstream, which
    /// it is nested in (NodeRenderScope), for this render only. None of them is the node's error (no persistent
    /// message, like isUpstreamOfRefusedGPUWait()). The other renders of the frame, e.g. of another input of a node
    /// downstream, still report their own failures.
    static void setNeededRenderGotNoContext();
    /// whether a render nested in the innermost NodeRenderScope of this thread (the node that renders now, or one
    /// upstream of it) got no context, or the node itself
    static bool neededRenderGotNoContext();
    /// the context that an OpenGL render action of this thread holds (also during a fetch), nullptr if none
    static OFX::Host::OpenGL::Context* contextOfThisThread();
    /// whether this thread has an OpenGL context: it holds one (a CurrentContext of HostSupport, e.g. while it sends
    /// kOfxActionOpenGLContextAttached or kOfxActionOpenGLContextDetached), reserves one (a suspended render, during a
    /// fetch), or an OpenGL render action of it holds one (contextOfThisThread()). Such a thread waits for nothing that
    /// may wait for a context, and must not run an event loop.
    static bool thisThreadHasAContext();
    /// whether a message or a question that a plug-in posts now must go to the error log rather than to a dialog: on
    /// another thread than the main one (a dialog would wait for the main thread), or while this thread has an OpenGL
    /// context (thisThreadHasAContext(): a modal dialog runs an event loop). Node::message(), Node::question() and
    /// OfxHost::vmessage().
    static bool messageMustBeLogged();

    /// The frame's resources of the other GPU APIs (GPURender.h), for a render on the calling thread: on the frame's
    /// thread outside a parallel work only, as mayUseOpenGLOnThisThread(); nullptr on another thread (the CPU)
    GPUFrameResources* gpuResourcesForThisThread() const;

    /// the innermost frame render of the calling thread, nullptr if none
    static const OpenGLFrameLease* current() { return tCurrent; }
    /// one number per frame render (of one root), for the log
    int renderID() const { return _renderID; }

    // The chains of GPU renders (GPUChain.h)

    /// The images may stay on the GPU between two nodes (the setting "chainGPURenders")
    bool chainsImages() const { return _chains; }
    /// This render may keep its images on the GPU: only a render that may wait for a context, since the next node must
    /// get the context that the image is on, which another frame may hold
    bool mayKeepImages() const { return _chains && _mayWait; }
    /// an image of that size may stay on the frame's device (GPUContextPool::keptImageFits())
    bool keptImageFits(std::size_t bytes) const;
    /// The image that an OpenGL action of this thread just kept: the later OpenGL actions of the frame ask for its context,
    /// so that they can all read the images of the frame, e.g. two branches that meet in a node
    void imageKept(const std::shared_ptr<OFX::Host::ImageEffect::GPUImage>& image) const;
    /// adds the copies of an action to the total of the frame, logged when the frame ends
    void addTransfers(const OFX::Host::ImageEffect::GPUTransferCounts& counts) const;

    /**
     * @brief Makes sure that the pixels of image are in RAM, in the render of a frame on the calling thread: copies them
     * from the GPU if they are only there (Image::isRAMValid()), then converts its NaNs if they have to be. In an OpenGL
     * render action, its context must be suspended (OpenGLRenderScope::Fetch) or current. Throws
     * OpenGLTextureAllocationError if they can't be copied: the image must then be rendered again. Nothing for an image
     * already in RAM.
     **/
    static void ensureRAM(const ImagePtr& image);

private:
    friend class OpenGLActionContext;
    bool _wanted = false;
    bool _mayWait = false;
    AbortableRenderInfoWPtr _abortInfo;
    mutable int _device = -1;           ///< the frame's device, from its first context (one device per frame)
    mutable bool _usedContext = false;  ///< an action of this lease took a context
    std::thread::id _owner;
    OpenGLFrameLease* _previous = nullptr;
    /// the devices and queues of the buffer APIs of the frame (taking them never waits). This lease is the frame's GPU
    /// slot for every API: the render args hold it const, and its mutable members are the frame's GPU state (not
    /// caches), changed only on the frame's thread, or under GPUFrameResources' mutex
    mutable GPUFrameResources _gpuResources;
    bool _chains = false;
    int _renderID = 0;
    double _time = 0.;
    /// the context of the images kept by this frame, nullptr if it kept none. Only compared: it may be destroyed once the
    /// frame has no images left on it
    mutable const OFX::Host::OpenGL::Context* _chainContext = nullptr;
    mutable OFX::Host::ImageEffect::GPUTransferCounts _transfers;
    mutable bool _hasTransfers = false;
    static thread_local OpenGLFrameLease* tCurrent;
};

/**
 * @brief The OpenGL context of an OpenGL render action, on the frame's thread, taken after the action's render locks:
 * the one this thread holds already (an action nested in another one, or in a frame nested in one), else the one that
 * the images of the frame are on (OpenGLFrameLease::imageKept()), else a free one of the frame's device, else, if the frame may wait (OpenGLFrameLease), the first one released, without the GIL,
 * until the frame is aborted. The outermost one gives it back. The thread then holds the context until the action
 * ends, and waits for nothing that may wait for a context: the renders upstream of the action only try their locks
 * and don't wait for pixels that another thread renders (GPURenderAction), and the tiles and the multi-thread suite
 * run on this thread. Waiting for anything else while holding it could deadlock (openfx HostSupport's rule).
 **/
class OpenGLActionContext
{
public:
    explicit OpenGLActionContext(const OpenGLFrameLease& lease);
    ~OpenGLActionContext();

    OpenGLActionContext(const OpenGLActionContext&) = delete;
    OpenGLActionContext& operator=(const OpenGLActionContext&) = delete;

    /// the action's context, nullptr if none (all used by other frames and no wait, aborted, or none can be created)
    OFX::Host::OpenGL::Context* context() const { return _counted ? tHeld.context : nullptr; }

private:
    friend class OpenGLFrameLease;
    struct Held
    {
        OFX::Host::OpenGL::Context* context = nullptr;
        int device = -1;
        const void* key = nullptr;
        int count = 0;
    };
    bool _counted = false;
    static thread_local Held tHeld;
};

/**
 * @brief A tile of an eRenderSafetyFullySafeFrame effect rendered in parallel, or a thread function of the OFX
 * multi-thread suite: the renders it reaches use no GPU API, on whatever thread it runs (the frame's thread may run
 * a tile too), so that the result doesn't depend on the threads (#1927). An effect with a plug-in that can't render
 * on the CPU upstream of it in the frame (ParallelRenderArgs::upstreamNeedsGPU) renders its tiles and its thread
 * functions on the frame's thread, one after the other, outside such a scope.
 **/
class OpenGLParallelWork
{
public:
    OpenGLParallelWork() { ++tDepth; }
    ~OpenGLParallelWork() { --tDepth; }

    OpenGLParallelWork(const OpenGLParallelWork&) = delete;
    OpenGLParallelWork& operator=(const OpenGLParallelWork&) = delete;

    static bool isRunning() { return tDepth > 0; }

private:
    static thread_local int tDepth;
};

/**
 * @brief On the main thread, the OpenGL context current for Qt (a viewer's, see AppManager::saveOpenGLContext()) is
 * made current again at the end of the scope: HostSupport's contexts leave none current after they are used there
 * (detaching an instance, a render on the main thread).
 **/
class MainThreadOpenGLGuard
{
public:
    MainThreadOpenGLGuard();
    ~MainThreadOpenGLGuard();

    MainThreadOpenGLGuard(const MainThreadOpenGLGuard&) = delete;
    MainThreadOpenGLGuard& operator=(const MainThreadOpenGLGuard&) = delete;

private:
    std::function<void()> _restore;
};

/**
 * @brief One OpenGL render of an instance (its Begin/Render/EndSequenceRender actions): the context current
 * on this thread and HostSupport's RenderSession, which attaches the instance. The innermost one of the
 * thread is current() (for OfxClipInstance::loadTexture()).
 **/
class OpenGLRenderScope
{
public:
    OpenGLRenderScope(OFX::Host::OpenGL::Attachment& attachment, OFX::Host::OpenGL::Context& context);
    ~OpenGLRenderScope();

    OpenGLRenderScope(const OpenGLRenderScope&) = delete;
    OpenGLRenderScope& operator=(const OpenGLRenderScope&) = delete;

    /// the context is current and the instance attached: render with OpenGL
    bool ok() const;
    /// the kOfxActionOpenGLContextAttached status (kOfxStatFailed if the context couldn't be made current)
    OfxStatus status() const;
    OFX::Host::OpenGL::RenderSession& session() { return *_session; }
    const OFX::Host::OpenGL::RenderSession& session() const { return *_session; }
    void* contextData() const { return _session ? _session->contextData() : nullptr; }

    /**
     * @brief Sets the output of the render action, then Natron's projection for third-party plug-ins: an
     * orthographic projection of the render window and the modelview identity. glFinish() first if
     * finishFirst (Node::isGLFinishRequiredBeforeRender()). Out of OpenGL memory (std::bad_alloc), it deletes the
     * context's idle textures and tries once more, as HostSupport's buffer pools do; then it throws, and the render
     * is outOfMemory() (Texture::TooLarge too, without the second try).
     **/
    void setOutput(OFX::Host::ImageEffect::Image& image, const OfxRectI& renderWindow, bool finishFirst);

    /// RenderSession::loadTexture() (clipLoadTexture), which suspends the context while it fetches the image; its
    /// std::bad_alloc (kOfxStatErrMemory, Texture::TooLarge included) makes the render outOfMemory()
    OFX::Host::ImageEffect::Texture* loadTexture(OFX::Host::ImageEffect::ClipInstance& clip, OfxTime time, const char* format,
                                                 const OfxRectD* region);

    /// loadTexture() is fetching the image of clip: the only caller that takes an image whose pixels are only on the GPU
    bool isLoadingTexture(const OFX::Host::ImageEffect::ClipInstance& clip) const { return _loadingClip == &clip; }

    /// the plug-in got the texture itself of the image of that key for clip (GPUImageUse::Last), in this render
    void setGaveTexture(const OFX::Host::ImageEffect::ClipInstance& clip, const ImageKey& key) { _gaveTexture.emplace_back(&clip, key); }
    bool gaveTexture(const OFX::Host::ImageEffect::ClipInstance& clip, const ImageKey& key) const;

    /// the context couldn't be made current again after a fetch (Fetch): render again on the CPU
    bool contextLost() const { return _lost; }

    /**
     * @brief The render ran out of OpenGL memory (kOfxStatGPUOutOfMemory or kOfxStatErrMemory, a texture that
     * couldn't be made): when the scope ends, after the session gave its textures back, the context's idle textures
     * are deleted, with the context still current, before the render is retried on the CPU (as
     * GPURenderSession::setOutOfMemory() for the buffer APIs). The other contexts keep theirs.
     **/
    void setOutOfMemory() { _outOfMemory = true; }
    bool outOfMemory() const { return _outOfMemory; }

    /**
     * @brief A CPU image fetched during the render action (clipGetImage in an OpenGL render), which may render
     * upstream: the context is suspended meanwhile (CurrentContext::suspend(), reserved to this render), as
     * RenderSession::loadTexture() does. Nothing if the scope is fetching already (inside loadTexture()).
     **/
    class Fetch
    {
    public:
        explicit Fetch(OpenGLRenderScope* scope);
        ~Fetch();

        Fetch(const Fetch&) = delete;
        Fetch& operator=(const Fetch&) = delete;

    private:
        OpenGLRenderScope* _scope;
    };

    /// the innermost render scope of the calling thread, nullptr if none
    static OpenGLRenderScope* current();

private:
    MainThreadOpenGLGuard _mainThreadContext; // (first: restored last)
    OFX::Host::OpenGL::CurrentContext _current;
    std::optional<OFX::Host::OpenGL::RenderSession> _session;
    OpenGLRenderScope* _previous;
    bool _fetching = false; ///< in loadTexture() or a Fetch
    const OFX::Host::ImageEffect::ClipInstance* _loadingClip = nullptr; ///< the clip of loadTexture(), while it runs
    std::vector<std::pair<const OFX::Host::ImageEffect::ClipInstance*, ImageKey>> _gaveTexture;
    bool _lost = false;
    bool _outOfMemory = false;
    static thread_local OpenGLRenderScope* tCurrent;
};

NATRON_NAMESPACE_EXIT

#endif // GPUCONTEXTPOOL_H
