/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

#ifndef NATRON_ENGINE_GPURENDER_H
#define NATRON_ENGINE_GPURENDER_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ofxCore.h>
#include <ofxhGPUImage.h>
#include <ofxhImageEffect.h>
#include <ofxhUtilities.h>

#include "Engine/EngineFwd.h"
#include "Engine/GPUApiOrder.h"
#include "Engine/GPUChain.h"

NATRON_NAMESPACE_ENTER

/*
 * The GPU APIs that Natron renders OFX plug-ins with (OpenGL, OpenCL, Metal, CUDA), on openfx HostSupport's
 * components, with one mechanism for all of them:
 * - the ordered list in which a node tries them (GPUApiOrder, chooseGPUApi()), of the Preferences, the plug-in or the
 *   node, and the switches that allow the GPU: the Preferences, the project and the node;
 * - one backend per API (GPUApiBackend): its devices, listed once at startup, before the OFX plug-in scan, with a
 *   stable identity stored in the Preferences (GPUDevices::enabled());
 * - for the APIs whose images are buffers (OpenCL, Metal, CUDA: GPUBufferBackend), one device per frame tree, a
 *   queue (or stream) leased only while a GPU render action of the frame runs (GPUFrameResources), and the render
 *   session of an action (GPURenderSession), which multiThread() passes from the action's thread
 *   (GPURenderSessionThread::find()) to the plug-in's threads of the multi-thread suite (SpawnedThreadEffect_RAII).
 * OpenGL's contexts (GPUContextPool.h) are taken last, in the OpenGL render actions (OpenGLActionContext): they are
 * the only GPU resource a render can wait for, and a thread that holds one waits for nothing.
 * See Documentation/source/maintainers/rendering.rst, "GPU renders".
 */

/// How a plug-in instance supports an API (from its properties)
enum class GPUSupport
{
    None,  ///< not supported
    Yes,   ///< supported
    Needed ///< OpenGL only: "needed", "a plug-in has to have OpenGL support, without which it cannot work"
    ///< (ofxGPURender.h), or "true" with kOfxImageEffectPropCPURenderSupported "false" (OpenGLBackend); a "needed"
    ///< plug-in that set kOfxImageEffectPropCPURenderSupported to "true" itself renders as "true"
    ///< (Node::getCurrentOpenGLRenderSupport()). The buffer APIs have no "needed" (a plug-in's is "true"): a plug-in
    ///< that can only render with them sets the CPU to "false" (EffectInstance::canRenderOnCPU())
};

/**
 * @brief The support of an API whose images are buffers (OpenCL, Metal, CUDA) in the properties of a plug-in
 * descriptor or instance, whether this build has the API or not: Yes if its buffer property
 * (kOfxImageEffectPropOpenCLRenderSupported, kOfxImageEffectPropMetalRenderSupported,
 * kOfxImageEffectPropCudaRenderSupported) is "true" (or "needed", which "A host treats [...] as "true"",
 * ofxGPURender.h), or if its other mode (kOfxImageEffectPropOpenCLSupported, Images;
 * kOfxImageEffectPropMetalTextureSupported, textures) is "true", else None; never Needed. None for OpenGL
 * (OfxEffectInstance::supportsOpenGLRender()).
 **/
GPUSupport bufferApiSupport(GPUApi api, const OFX::Host::Property::Set& props);

/// What allows an API for the render of a node, besides its GPUApiOrder: all must be true for the API to be used
struct GPUApiLevels
{
    GPUSupport plugin = GPUSupport::None; ///< the instance's support of the API
    bool preferences = false;   ///< Preferences > GPU Rendering, and the API has a device (Settings::isGPURenderingEnabled())
    bool project = false;       ///< the project's gpuRendering
    bool node = false;          ///< the node's enableGPURendering
    bool device = false;        ///< the render has a device (OpenGL: a context) for the API
};

/// The choice of chooseGPUApi()
struct GPUApiChoice
{
    std::optional<GPUApi> api;  ///< the API to render with; none: the CPU, or fail (cpu false)
    bool cpu = false;           ///< render on the CPU
    /// no API and no CPU: the first API the plug-in needs (GPUSupport::Needed, or its only one when it can't render on
    /// the CPU) that a level refused, for the message
    std::optional<GPUApi> refused;
};

/**
 * @brief The API a node renders with: the first one of order that it may use (GPUApiOrder::allows()), that the plug-in
 * supports, that no level refuses, and that is not in excluded (the APIs whose render failed, the CPU retry); else the
 * CPU if canRenderOnCPU; else none (the render fails, with refused).
 * canRenderOnCPU: kOfxImageEffectPropCPURenderSupported isn't "false", and the plug-in doesn't need OpenGL unless it
 * set kOfxImageEffectPropCPURenderSupported to "true" itself (openfx HostSupport's ImageEffect::canRenderOnCPU(),
 * EffectInstance::canRenderOnCPU()). refused names the first API that the plug-in needs, else its first one.
 **/
GPUApiChoice chooseGPUApi(const GPUApiOrder& order, const std::array<GPUApiLevels, kGPUApiCount>& levels, GPUApiSet excluded, bool canRenderOnCPU);

/// A device of an API, as listed in the Preferences
struct GPUDeviceInfo
{
    std::string key;     ///< the stable identity stored in the Preferences
    std::string label;   ///< the name shown to the user
    std::string details; ///< the "Active <API> device" text (HTML)
    bool software = false; ///< not a GPU (a CPU OpenCL device, a software OpenGL renderer)
    std::int64_t memBytes = 0; ///< its memory, 0 if unknown
};

/// The choice of devices from the stored keys (for the tests too)
namespace GPUDevices {
/// matches(device, key): the backend's fallback, when no key matches exactly (e.g. the same name)
typedef std::function<bool (const GPUDeviceInfo& device, const std::string& key)> FallbackMatch;

/**
 * @brief The indices in devices of the enabled devices, from the stored keys: a key matches its device, else the first
 * device that fallback matches and that no other key took. The keys that match nothing go to *missing. With no key,
 * or no key that matches, the default device: the first one that usable accepts (all of them if it is empty). Empty if
 * none is usable.
 **/
std::vector<int> enabled(const std::vector<GPUDeviceInfo>& devices,
                         const std::vector<std::string>& stored,
                         const FallbackMatch& fallback,
                         std::vector<std::string>* missing,
                         const std::function<bool (const GPUDeviceInfo&)>& usable = {});

/// Gives the devices that have the same key as an earlier one the keys key#2, key#3, ...
void makeKeysUnique(std::vector<GPUDeviceInfo>* devices);
} // namespace GPUDevices

/**
 * @brief A GPU API's devices and its part of the host descriptor. One per API that this build has (AppManager), created
 * and probed on the main thread at startup, before the OFX plug-in scan.
 **/
class GPUApiBackend
{
public:
    explicit GPUApiBackend(GPUApi api);
    virtual ~GPUApiBackend();
    GPUApiBackend(const GPUApiBackend&) = delete;
    GPUApiBackend& operator=(const GPUApiBackend&) = delete;

    GPUApi api() const { return _api; }

    /**
     * @brief Lists the devices (main thread, while no render runs: at startup, or again in the tests). False, with the
     * reason in *why, if none can render: then the API's Preferences are hidden and the host descriptor doesn't
     * declare it. Precondition: no render runs, and none starts until it returns (the backends' tables and driver
     * hooks are reset without a lock that renders take).
     **/
    virtual bool probe(std::string* why) = 0;

    /// the devices listed by probe(), in the order of the Preferences (the software ones too)
    std::vector<GPUDeviceInfo> devices() const;
    /// a device can render: a GPU, or a software device that softwareAllowed() accepts
    bool usable(int device) const;
    bool canRender(const GPUDeviceInfo& device) const { return !device.software || softwareAllowed(); }
    bool hasUsableDevice() const;

    /// the fallback match of a stored key that matches no device exactly (default: none)
    virtual bool matchesByFallback(const GPUDeviceInfo& device, const std::string& key) const;
    /// whether the software devices may render (an environment variable of the API)
    virtual bool softwareAllowed() const { return false; }
    /// the name of that variable, for the messages ("" if none)
    virtual const char* softwareAllowedVariable() const { return ""; }

    /// The devices that render (indices in devices()), chosen in the Preferences
    virtual void setEnabledDevices(const std::vector<int>& enabled);
    std::vector<int> enabledDevices() const;
    /// The device of a new frame tree: the next enabled device that is not disabled, round-robin; -1 if none
    int nextFrameDevice();
    /// a new frame tree gets a device: an enabled one is not disabled
    bool hasFrameDevice() const;
    /// A device failed (lost, a sticky error): it renders no more frames in this session (a warning)
    void disableDevice(int device, const std::string& why);
    bool isDisabled(int device) const;
    /// The number of queues in a row that device couldn't create before it is disabled (queueFailed()); at most one
    /// per frame, as a frame doesn't try the API again (GPUFrameResources::acquire())
    static constexpr int kMaxQueueFailures = 3;
    /**
     * @brief A queue of device couldn't be created (why): only the frame that wanted it renders without the API, as
     * the failure may be transient (memory taken by other frames or applications). The device is disabled when
     * deviceLost, or after kMaxQueueFailures failures in a row (a warning for the others). queueCreated() resets the
     * count. Each failure also trims the API's buffer pools (trimBufferPools()).
     **/
    void queueFailed(int device, const std::string& why, bool deviceLost);
    void queueCreated(int device);

    /// the host descriptor properties of the API (OfxHost::setProperties(), before the plug-ins are described):
    /// "true" when a device can render, independently of the Preferences. A plug-in's support of a buffer API is
    /// bufferApiSupport(), of OpenGL OfxEffectInstance::supportsOpenGLRender().
    virtual void setHostProperties(OFX::Host::Property::Set& host) const = 0;

    /// Clear all caches: the API's caches (e.g. OpenCL's program cache; OpenCL and Metal also drop their Devices from
    /// the backend, CUDA keeps them). Renders may run (only the viewers' are aborted first,
    /// AppManager::clearAllCaches()): a queue leased before keeps its device until it is released.
    virtual void clearCaches() {}

    /**
     * @brief Releases the device memory that the API's Devices keep idle between renders (HostSupport's buffer pools,
     * Hooks::bufferPoolBytes: 512 MiB per Device by default, which would stay held until the Device goes; system RAM
     * on Apple silicon, integrated GPUs and CPU OpenCL devices), and the host memory of their staging buffers (as much
     * again at most): Clear all caches (before clearCaches()), and a change of the API's Preferences
     * (Settings::onKnobValueChanged()). Renders may run: the buffers of their sessions go back to the pool when they
     * end, after the trim. Default: nothing. OpenGL: the idle textures of its contexts (OpenGLBackend).
     **/
    virtual void trimBufferPools() {}

    /// The API was turned off in the Preferences: drops its Devices from the backend (a Device that a queue still
    /// uses goes, with its pool, when its last queue is given back), so that the buffers that the renders still
    /// running give back don't stay held. The next render with the API creates them again. Default: nothing (OpenGL).
    virtual void dropDevices() {}

protected:
    void setDevices(std::vector<GPUDeviceInfo> devices);
    void log(OFX::Host::LogLevel level, const std::string& message) const;

private:
    /// usable(), with _mutex held
    bool usableLocked(int device) const;

    const GPUApi _api;
    // protects the members below; a leaf: no other lock is taken and the driver is not called while it is held
    mutable std::mutex _mutex;
    std::vector<GPUDeviceInfo> _devices;
    std::vector<int> _enabled;
    std::vector<bool> _disabled;
    std::vector<int> _queueFailures; ///< queueFailed() in a row, per device
    unsigned int _next = 0;
};

class GPURenderSession;

/// The queue (or stream) of an API on a device, leased from the device's pool (unbounded: taking one never waits)
class GPUQueueLease
{
public:
    virtual ~GPUQueueLease();
    /// the device, an index in GPUApiBackend::devices()
    virtual int device() const = 0;
    /// false if the queue couldn't be created (then error() says why)
    virtual bool ok() const = 0;
    virtual std::string error() const = 0;
    /// the queue couldn't be created because the device is gone or unusable (not a transient failure)
    virtual bool deviceLost() const { return false; }
    /// releases the idle device memory of the queue's Device (HostSupport's Device::trimBufferPool()), e.g. after a
    /// render on it ran out of GPU memory; nothing if it has no Device
    virtual void trimBufferPool() {}
};

/// What a render scope opens on a thread for an API (Metal and OpenCL: an autorelease pool; CUDA: the device's context)
class GPUThreadScope
{
public:
    virtual ~GPUThreadScope();
};

/**
 * @brief On macOS, an Objective-C autorelease pool for the lifetime of the scope (HostSupport's Metal::AutoreleasePool);
 * nothing elsewhere. Metal, and Apple's OpenCL and OpenGL drivers, which run on Metal, autorelease objects on the
 * calling thread, and Natron's render threads have no pool of their own: they would keep those objects until they
 * end. openfx's HostSupport guide: "a host keeps one around each render on its render threads, for its OpenCL and
 * OpenGL renders too". Natron opens one around the GPU part of each renderRoI() (the OpenGL context and session, the
 * queue and session of the other APIs), on each thread of the multi-thread suite of an OpenCL or Metal render (the
 * backend's threadScope()), and around the deferred detaches of a frame (OpenGLFrameLease). Pools nest; each is
 * destroyed on its thread, innermost first.
 **/
class GPUAutoreleasePool
    : public GPUThreadScope
{
public:
    GPUAutoreleasePool();
    virtual ~GPUAutoreleasePool() OVERRIDE;

    GPUAutoreleasePool(const GPUAutoreleasePool&) = delete;
    GPUAutoreleasePool& operator=(const GPUAutoreleasePool&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> _imp;
};

/// Releases a reference to a HostSupport image (Image::releaseReference())
struct ImageReferenceRelease
{
    void operator()(OFX::Host::ImageEffect::Image* image) const;
};

/// A reference to a HostSupport image, released when the handle goes, also on an exception (C++ Core Guidelines R.1)
using ImageReference = std::unique_ptr<OFX::Host::ImageEffect::Image, ImageReferenceRelease>;

/// The geometry of a render, known when its session is opened
struct GPURenderGeometry
{
    OfxRectI renderWindow = {0, 0, 0, 0};
    OfxRectI outputBounds = {0, 0, 0, 0};
    /// the largest width or height of the input images rendered before the action, which the session copies to the
    /// GPU (0 if none; an image fetched later, in the action, isn't known)
    int maxInputSize = 0;
};

/**
 * @brief One GPU render of an instance with a buffer API (its Begin/Render/EndSequenceRender actions): HostSupport's
 * RenderSession of the API, which is an ImageEffect::GPURenderScope, on the calling thread. An automatic object
 * (held by a GPURenderSessionScope): destroyed on its thread, innermost first.
 **/
class GPURenderSession
{
public:
    /// a session on queue, which outlives it
    GPURenderSession(GPUApi api, GPUQueueLease& queue);
    virtual ~GPURenderSession();
    GPURenderSession(const GPURenderSession&) = delete;
    GPURenderSession& operator=(const GPURenderSession&) = delete;

    GPUApi api() const { return _api; }
    /// the actions are sent with the API (the instance and the host both support it)
    virtual bool ok() const = 0;
    /// The output of the next render action: the host's output image, a reference that the session takes (released
    /// when the session ends or at the next setOutput(): HostSupport's session needs it until then). The API's image,
    /// nullptr if that failed. May throw (a std::bad_alloc from a staging buffer or a new image, from HostSupport's
    /// session): the session has taken the reference then too.
    virtual OFX::Host::ImageEffect::Image* setOutput(OFX::Host::ImageEffect::ClipInstance& clip,
                                                     OFX::Host::ImageEffect::Image* image,
                                                     const OfxRectI& renderWindow) = 0;
    bool hasOutput() const { return _hasOutput; }
    /// The render ran out of GPU memory (kOfxStatGPUOutOfMemory or kOfxStatErrMemory from the action or the readback;
    /// not a failed setOutput(), whose allocations HostSupport retried after clearing the pool): once the session has
    /// given its buffers back, its renderRoI() trims the Device of its queue (GPUQueueLease::trimBufferPool()), so that
    /// the next renders, the plug-in's own allocations included, get that memory. ofxGPURender.h: "If a plug-in returns
    /// kOfxStatGLOutOfMemory, the host may choose to free resources on the GPU"
    void setOutOfMemory() { _outOfMemory = true; }
    bool outOfMemory() const { return _outOfMemory; }
    /// clipGetImage during the session (thread-safe): for an input, cpuImage (not consumed) copied to the API; for
    /// the output, the output of setOutput(). A new reference, nullptr if it failed (then failed()). May throw (a
    /// std::bad_alloc from a staging buffer or a new image, from HostSupport's session): the caller still owns
    /// cpuImage, and calls setInputFailed()
    virtual OFX::Host::ImageEffect::Image* getImage(OFX::Host::ImageEffect::ClipInstance& clip,
                                                    OFX::Host::ImageEffect::Image* cpuImage) = 0;
    /// waits for the queue and copies the output back to the host's image; false if that fails
    virtual bool readOutput() = 0;
    /// an image couldn't be copied to or from the API: HostSupport's session failed, or an input couldn't be given
    /// to the plug-in (setInputFailed()). The render is then made again without the API, whatever the action
    /// returned: a plug-in may ignore a failed clipGetImage and render without that input, as with OpenGL
    /// (inputFailed())
    bool failed() const { return _inputFailed || apiFailed(); }
    /// an input couldn't be rendered or copied to the API (clipGetImage threw); thread-safe: also on the threads of
    /// the multi-thread suite
    void setInputFailed() { _inputFailed = true; }
    /// the HostSupport scope API and native queue, for the threads of the multi-thread suite (GPURenderScope)
    virtual OFX::Host::ImageEffect::GPURenderScope::API scopeApi() const = 0;
    virtual void* nativeQueue() const = 0;
    /// the queue of the session, and its device (an index in GPUApiBackend::devices())
    GPUQueueLease& queue() const { return _queue; }
    int device() const { return _queue.device(); }
    /// the name of the device, for the logs
    virtual std::string deviceName() const = 0;
    /// the instance the session renders
    virtual const OFX::Host::ImageEffect::Instance& effect() const = 0;

protected:
    /// HostSupport's session failed
    virtual bool apiFailed() const = 0;
    /// The derived class's setOutput(): set(*image) is HostSupport's session's setOutput(). The session takes the
    /// reference to image first: HostSupport's session refers to it (and no longer to the previous output) as soon as
    /// it is called, also when it throws (a std::bad_alloc from a staging buffer or a new image). The previous output
    /// is released after it, on every path; image is released when the session ends (releaseOutput()) or at the next
    /// setOutput().
    template <typename Set>
    OFX::Host::ImageEffect::Image* setOutputKept(OFX::Host::ImageEffect::Image* image,
                                                 Set set)
    {
        // (render() gives an image: with none, HostSupport's session would still refer to the previous output)
        assert(image);
        const ImageReference previous( std::move(_output) );
        _output.reset(image);
        _hasOutput = false;
        OFX::Host::ImageEffect::Image* ret = image ? set(*image) : nullptr;
        _hasOutput = ret != nullptr;

        return ret;
    }
    /// the derived class's destructor: releases the output, after HostSupport's session is destroyed
    void releaseOutput();

private:
    const GPUApi _api;
    GPUQueueLease& _queue;
    bool _hasOutput = false;
    bool _outOfMemory = false;
    std::atomic<bool> _inputFailed{false};
    ImageReference _output; ///< the host's output image
};

/// A backend whose images are buffers: OpenCL, Metal, CUDA
class GPUBufferBackend
    : public GPUApiBackend
{
public:
    using GPUApiBackend::GPUApiBackend;

    /// a queue of device, from its pool (never waits); its ok() is false if it couldn't be created
    virtual std::unique_ptr<GPUQueueLease> takeQueue(int device) = 0;
    /// the session of a render of effect on queue (a scope on this thread), in the API's mode for it
    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& effect,
                                                          GPUQueueLease& queue,
                                                          const GPURenderGeometry& geometry) = 0;
    /// what the API opens on a thread that renders on the device of queue (taken from this backend): around the
    /// session on the render thread (opened before it, destroyed after it), and on each thread of its multi-thread
    /// suite (Metal: an autorelease pool; CUDA: the device's context). Default: nothing.
    virtual std::unique_ptr<GPUThreadScope> threadScope(const GPUQueueLease& /*queue*/) const { return nullptr; }
    /// after a session: whether its device must be disabled (e.g. a sticky CUDA error), with why
    virtual bool deviceFailed(const GPUQueueLease& /*queue*/, std::string* /*why*/) const { return false; }
};

/**
 * @brief The devices of a buffer API that its probe() lists (Info: HostSupport's DeviceInfo of the API), and their
 * HostSupport Device, created on first use and shared with the queues leased on it (GPUDeviceLease). Its data mutex
 * is short: a Device is created and destroyed without it (that calls the driver); creations take another mutex, one
 * at a time.
 **/
template <typename Info, typename Device>
class GPUDeviceTable
{
public:
    /// creates the Device of a device that probe() listed; nullptr if it can't (then *error)
    using Create = std::function<std::unique_ptr<Device>(const Info& info, std::string* error)>;

    explicit GPUDeviceTable(Create create)
        : _create( std::move(create) )
    {
    }

    /// the devices of a probe() (no render runs); the Devices of the former ones go when their last lease ends
    void reset(std::vector<Info> infos)
    {
        std::vector<std::shared_ptr<Device> > old;
        {
            std::lock_guard<std::mutex> l(_mutex);
            _infos = std::move(infos);
            old.swap(_devices);
            _devices.resize( _infos.size() );
        }
    }

    std::vector<Info> infos() const
    {
        std::lock_guard<std::mutex> l(_mutex);

        return _infos;
    }

    /// drops the Devices (Clear all caches, while renders may run): a Device in use goes when its last lease ends
    void clearDevices()
    {
        std::vector<std::shared_ptr<Device> > old;
        {
            std::lock_guard<std::mutex> l(_mutex);
            old.swap(_devices);
            _devices.resize( _infos.size() );
        }
    }

    /// trimBufferPool() on each Device created and not dropped since (GPUApiBackend::trimBufferPools()), without the
    /// mutex (it calls the driver)
    void trimBufferPools()
    {
        std::vector<std::shared_ptr<Device> > devices;
        {
            std::lock_guard<std::mutex> l(_mutex);
            devices = _devices;
        }
        for (const std::shared_ptr<Device>& d : devices) {
            if (d) {
                d->trimBufferPool();
            }
        }
    }

    /// the Device of device if it was created (and not dropped since); nullptr otherwise
    std::shared_ptr<Device> cached(int device) const
    {
        std::lock_guard<std::mutex> l(_mutex);

        return ( (device >= 0) && ( device < static_cast<int>( _devices.size() ) ) ) ? _devices[device] : nullptr;
    }

    /// the Device of device (an index in infos()), created on first use; nullptr if there is no such device or if it
    /// can't be created (then *error)
    std::shared_ptr<Device> device(int device,
                                   std::string* error)
    {
        if ( std::shared_ptr<Device> d = cached(device) ) {
            return d;
        }
        // one creation at a time, checked again once it's our turn: a frame that waited gets the Device that another
        // one created, and a creator that fails never stands for a device that another one created
        std::lock_guard<std::mutex> creating(_createMutex);
        Info info;
        {
            std::lock_guard<std::mutex> l(_mutex);
            if ( (device < 0) || ( device >= static_cast<int>( _devices.size() ) ) ) {
                *error = "no device " + std::to_string(device);

                return nullptr;
            }
            if (_devices[device]) {
                return _devices[device];
            }
            info = _infos[device];
        }
        // (without _mutex: the leases of the created Devices and clearDevices() don't wait for the driver)
        std::shared_ptr<Device> created( _create(info, error) );
        if (!created) {
            return nullptr;
        }
        std::lock_guard<std::mutex> l(_mutex);
        if ( device < static_cast<int>( _devices.size() ) ) {
            _devices[device] = created;
        }

        return created;
    }

private:
    const Create _create;
    std::mutex _createMutex; // one Device created at a time (device() only, held across _create, before _mutex)
    mutable std::mutex _mutex; // protects _infos and _devices; never held while a Device is created (the driver)
    std::vector<Info> _infos;
    std::vector<std::shared_ptr<Device> > _devices;
};

/// A queue lease on a Device of a GPUDeviceTable, which lives as long as its leases; the derived class adds the API's
/// queue (destroyed first)
template <typename Device>
class GPUDeviceLease
    : public GPUQueueLease
{
public:
    virtual int device() const OVERRIDE { return _index; }
    virtual std::string error() const OVERRIDE { return _error; }
    /// no Device: it couldn't be created
    virtual bool deviceLost() const OVERRIDE { return !_device; }

    virtual void trimBufferPool() OVERRIDE
    {
        if (_device) {
            _device->trimBufferPool();
        }
    }

    /// the Device (nullptr if deviceLost()), shared with the table
    const std::shared_ptr<Device>& sharedDevice() const { return _device; }

protected:
    GPUDeviceLease(int index,
                   std::shared_ptr<Device> device,
                   const std::string& error)
        : _index(index)
        , _device( std::move(device) )
        , _error(error)
    {
    }

    void setError(const std::string& error) { _error = error; }

private:
    const int _index;
    const std::shared_ptr<Device> _device;
    std::string _error;
};

/// The lease of a HostSupport Queue (OpenCL, Metal: created at once, native() is nullptr if that failed) on a Device
template <typename Device, typename Queue>
class GPUDeviceQueueLease
    : public GPUDeviceLease<Device>
{
public:
    GPUDeviceQueueLease(int index,
                        std::shared_ptr<Device> device,
                        const std::string& error)
        : GPUDeviceLease<Device>(index, std::move(device), error)
    {
        if ( this->sharedDevice() ) {
            _queue.emplace( *this->sharedDevice() );
            if ( !_queue->native() ) {
                this->setError( _queue->error() );
            }
        }
    }

    virtual bool ok() const OVERRIDE { return _queue && _queue->native(); }

    Queue& queue() { return *_queue; }
    Device& apiDevice() const { return *this->sharedDevice(); }

private:
    std::optional<Queue> _queue; // (back to the Device's pool, waiting for its commands, before the Device may go)
};

/**
 * @brief The buffer-API resources of a frame render (owned by its ParallelRenderArgsSetter): per API, the device of the
 * frame tree (one for the whole tree) and its queues, leased by the GPU render actions of the frame that need them and
 * given back when the outermost one ends, so that a queue is only held where the renders upstream never wait
 * (GPURenderAction, EffectInstanceRenderRoI.cpp). An action gets a queue that no open action of the frame uses: the
 * frame's queue, or, for an action nested in another open action of the same API (a node upstream, rendered during a
 * fetch), another queue of the same device. HostSupport's queues and streams serve one render at a time (a Metal
 * plug-in may enqueue a command buffer before a fetch and commit it after: a nested render on its queue would wait
 * behind it forever). The pools are unbounded: taking a queue never waits.
 **/
class GPUFrameResources
{
public:
    /// the backend of each API (for the tests); by default, appPTR's
    using Backends = std::function<GPUApiBackend*(GPUApi api)>;

    explicit GPUFrameResources(Backends backends = Backends());
    ~GPUFrameResources();
    GPUFrameResources(const GPUFrameResources&) = delete;
    GPUFrameResources& operator=(const GPUFrameResources&) = delete;

    /// the device of the frame for api (chosen on first use, round-robin among the enabled devices), -1 if none
    int device(GPUApi api);

    /**
     * @brief A queue of api for a GPU render action of the frame (frame's thread), on the frame's device: an idle
     * queue of the frame, else a new lease. nullptr if none (then the device is disabled). Each non-null result needs
     * a release(api, queue) when the action ends. A new lease is taken without the mutex (it calls the driver), so that
     * the frame's other threads don't wait for it.
     **/
    GPUQueueLease* acquire(GPUApi api);
    /// the action that acquired queue ended; when no action of the frame uses a queue of api, they are given back
    void release(GPUApi api, GPUQueueLease* queue);
    /// the queues of api the frame holds (for the tests)
    int queueCount(GPUApi api);

private:
    GPUApiBackend* backend(GPUApi api) const;

    struct Lease
    {
        std::unique_ptr<GPUQueueLease> queue;
        bool busy = false; ///< an open action uses it
    };
    struct Slot
    {
        int device = -2; ///< -2: not chosen yet
        std::vector<Lease> leases;
        int busy = 0;
    };

    const Backends _backends;
    // protects _slots, for the frame's threads; never held while a lease is taken (the driver, see acquire())
    std::mutex _mutex;
    std::array<Slot, kGPUApiCount> _slots;
};

/**
 * @brief The session that OfxClipInstance::getImage() uses on this thread (find()): on the thread of a GPU render
 * action (the session is the HostSupport scope there), or on a thread of its multi-thread suite (spawned: then this
 * also opens HostSupport's GPURenderScope of the session, and the API's thread scope). Innermost first.
 **/
class GPURenderSessionThread
{
public:
    /// session may be null (nothing)
    GPURenderSessionThread(GPURenderSession* session, bool spawned);
    ~GPURenderSessionThread();
    GPURenderSessionThread(const GPURenderSessionThread&) = delete;
    GPURenderSessionThread& operator=(const GPURenderSessionThread&) = delete;

    /// the session of the innermost scope of this thread for effect, nullptr if none
    static GPURenderSession* find(const OFX::Host::ImageEffect::Instance& effect);
    /// the session of the innermost scope of this thread, nullptr if none
    static GPURenderSession* current();

    /// While it exists, find(effect) gives no session on this thread: the host's CPU images of effect (the output of
    /// a render action, before it is given to the session; an input, before the session copies it). The renders that
    /// the fetch starts upstream still find their own sessions.
    class CPUImages
    {
    public:
        explicit CPUImages(const OFX::Host::ImageEffect::Instance& effect)
            : _previous(tBypass)
            , _effect(&effect)
        {
            tBypass = this;
        }

        ~CPUImages() { tBypass = _previous; }

        CPUImages(const CPUImages&) = delete;
        CPUImages& operator=(const CPUImages&) = delete;

    private:
        friend class GPURenderSessionThread;
        CPUImages* const _previous;
        const OFX::Host::ImageEffect::Instance* const _effect;
    };

private:
    std::unique_ptr<GPUThreadScope> _threadScope; // (first: destroyed last)
    std::optional<OFX::Host::ImageEffect::GPURenderScope> _scope;
    GPURenderSession* const _session;
    GPURenderSessionThread* const _previous;
    static thread_local GPURenderSessionThread* tCurrent;
    static thread_local CPUImages* tBypass;
};

/// The backend of a buffer API that this build has on this OS, nullptr otherwise (OpenGL's is OpenGLBackend,
/// GPUContextPool.h). Each API adds its own (Engine/GPURender<API>.cpp).
std::unique_ptr<GPUBufferBackend> createGPUBufferBackend(GPUApi api);

/// The messages of HostSupport's GPU components: Error and Warning to the error log (and stderr), Info to stderr during
/// the probe at startup only (else qDebug), Debug to qDebug. The API's prefix ("OpenCL: ") is added once.
void logGPUMessage(GPUApi api, OFX::Host::LogLevel level, const std::string& message);
/// while true (the probe at startup), Info messages go to stderr
void setGPUStartupLogging(bool startup);

/// GPUApiBackend::probe(), and an Info message with the reason if the API has no usable device
bool probeGPUApi(GPUApiBackend& backend, std::string* why);

/// NATRON_GPU_RENDER_LOG=1 (or NATRON_OPENGL_RENDER_LOG=1 for OpenGL): a line per GPU render action, and one per GPU
/// render that failed, with what renders next: the choice of chooseGPUApi() without the API that failed, or nothing (null)
/// when the plug-in's error doesn't ask for another render. why: Failed, or NoContext or InputBusy, for a render that OpenGL
/// could not do now, without a failure
bool gpuRenderLogEnabled(GPUApi api);
void logGPURender(GPUApi api, const std::string& node, double time, const std::string& device);
void logGPURenderFailed(GPUApi api, const std::string& node, double time, const GPUApiChoice* next,
                        GPUChainBreak why = GPUChainBreak::Failed);
/// a node that could render with api, and renders on the CPU because it isn't between GPU nodes (GPUOnlyInChain.h)
void logCPURenderOutOfChain(GPUApi api, const std::string& node, double time);
/// The copies between RAM and the GPU, counted by HostSupport (a line per GPU render action, failed ones included). render:
/// one number per render of a frame by one root (OpenGLFrameLease::renderID()). attempt: 1, or more after renders of the
/// node that failed with other GPU APIs
void logGPUTransfers(GPUApi api, const std::string& node, double time, const OFX::Host::ImageEffect::GPUTransferCounts& counts,
                     int render, int attempt, bool ok, const OfxRectI& window, double scale, int view);
/// a read-back outside the render of the node that made the image (OpenGLFrameLease::ensureRAM())
void logLateGPUReadback(GPUApi api, const std::string& producer, double time, int render);
/// the sum of the lines above, for one render
void logGPUTransfersTotal(GPUApi api, double time, const OFX::Host::ImageEffect::GPUTransferCounts& counts, int render);
/// two connected nodes whose plug-ins have a GPU render, and between which the image isn't kept on the GPU
void logGPUChainBroken(const std::string& producer, const std::string& consumer, double time, GPUChainBreak reason, int render);
/// for the tests: as if NATRON_GPU_RENDER_LOG=1 was set when Natron started
void setGPURenderLogForTests(bool enabled);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPURENDER_H
