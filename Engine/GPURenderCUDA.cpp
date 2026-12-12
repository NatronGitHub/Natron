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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "GPURenderCUDA.h"

#ifdef NATRON_HAVE_CUDA

#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <ofxGPURender.h>
#include <ofxhCUDADevice.h>
#include <ofxhCUDARender.h>

#include "Global/FloatingPointExceptions.h"

NATRON_NAMESPACE_ENTER

namespace CU = OFX::Host::CUDA;

NATRON_NAMESPACE_ANONYMOUS_ENTER

std::mutex gTestProcAddressMutex;
std::function<void* (const char*)> gTestProcAddress;

std::string
megabytes(unsigned long long bytes)
{
    return std::to_string(bytes >> 20) + " MB";
}

GPUDeviceInfo
deviceInfo(const CU::DeviceInfo& d)
{
    GPUDeviceInfo info;

    // the UUID: stable across reboots, driver updates, CUDA_VISIBLE_DEVICES and CUDA_DEVICE_ORDER (the ordinals
    // aren't), and the one nvidia-smi -L prints (with "MIG-" for a MIG instance, which createDeviceWithUUID() accepts)
    info.key = d.uuid;
    info.label = d.name + " (PCI " + d.pciBusId + ")";
    std::ostringstream details;
    details << "<p><b>" << d.name << "</b><br/>"
            << "Compute capability " << d.computeMajor << '.' << d.computeMinor << ", " << megabytes(d.totalMem)
            << "<br/>PCI " << d.pciBusId << ", " << d.uuid
            << "<br/>CUDA driver " << d.driverVersion / 1000 << '.' << (d.driverVersion % 1000) / 10 << "</p>";
    info.details = details.str();
    info.memBytes = static_cast<std::int64_t>(d.totalMem);

    return info;
}

/// a frame's stream on one device; the device lives as long as its streams
class CUDAQueueLease
    : public GPUQueueLease
{
public:
    CUDAQueueLease(int index,
                   const std::shared_ptr<CU::Device>& device,
                   const std::string& error)
        : _index(index)
        , _device(device)
        , _error(error)
    {
        if (_device) {
            _stream.emplace(*_device);
        }
    }

    // (the stream, waited for and given back, before the device)
    ~CUDAQueueLease() override = default;

    int device() const override { return _index; }
    bool ok() const override { return _stream.has_value(); }
    std::string error() const override { return _error; }
    // no Device (it couldn't be created: cudaDevice() disabled it), or a sticky error on its context
    bool deviceLost() const override { return !_device || !_device->usable(); }

    CU::Device& cudaDevice() const { return *_device; }
    CU::Stream& stream() { return *_stream; }

private:
    const int _index;
    const std::shared_ptr<CU::Device> _device; // (first: destroyed last)
    std::optional<CU::Stream> _stream;
    const std::string _error;
};

/// the device's primary context current on a thread of the multi-thread suite, so that the plug-in's kernels run on
/// the render's device: "on a thread with no current context the CUDA runtime uses device 0" (ofxhCUDADevice.h)
class CUDAThreadScope
    : public GPUThreadScope
{
public:
    explicit CUDAThreadScope(const std::shared_ptr<CU::Device>& device)
        : _device(device)
        , _scope(*device)
    {
    }

private:
    const std::shared_ptr<CU::Device> _device; // (first: destroyed last)
    CU::ContextScope _scope;
};

/// a CUDA render: HostSupport's session, which makes the context current, passes the stream (if the plug-in and the
/// host both support streams) and copies the images
class CUDARenderSession
    : public GPURenderSession
{
public:
    CUDARenderSession(OFX::Host::ImageEffect::Instance& effect,
                      CUDAQueueLease& queue)
        : GPURenderSession(GPUApi::CUDA)
        , _effect(effect)
        , _queue(queue)
    {
        _session.emplace( effect, queue.stream() );
    }

    ~CUDARenderSession() override
    {
        _session.reset(); // HostSupport's session first: it needs the output image until it ends
        releaseOutput();
    }

    bool ok() const override { return _session->ok(); }

    OFX::Host::ImageEffect::Image* setOutput(OFX::Host::ImageEffect::ClipInstance& clip,
                                             OFX::Host::ImageEffect::Image* image,
                                             const OfxRectI& renderWindow) override
    {
        OFX::Host::ImageEffect::Image* output = image ? _session->setOutput(clip, *image, renderWindow) : nullptr;

        keepOutput(image, output != nullptr);

        return output;
    }

    OFX::Host::ImageEffect::Image* getImage(OFX::Host::ImageEffect::ClipInstance& clip,
                                            OFX::Host::ImageEffect::Image* cpuImage) override
    {
        return _session->getImage(clip, cpuImage);
    }

    bool readOutput() override { return _session->readOutput(); }
    bool failed() const override { return _session->failed(); }
    OFX::Host::ImageEffect::GPURenderScope::API scopeApi() const override { return OFX::Host::ImageEffect::GPURenderScope::API::CUDA; }
    // the CUstream, nullptr if the plug-in or the host doesn't support streams (then the session opened none)
    void* nativeQueue() const override { return _session->stream().native(); }
    int device() const override { return _queue.device(); }
    std::string deviceName() const override { return _queue.cudaDevice().info().name; }
    const OFX::Host::ImageEffect::Instance& effect() const override { return _effect; }

private:
    OFX::Host::ImageEffect::Instance& _effect;
    CUDAQueueLease& _queue;
    std::optional<CU::RenderSession> _session;
};

class CUDABackend
    : public GPUBufferBackend
{
public:
    CUDABackend()
        : GPUBufferBackend(GPUApi::CUDA)
    {
    }

    bool probe(std::string* why) override
    {
        std::vector<std::shared_ptr<CU::Device> > old;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _hooks = makeHooks();
            old.swap(_devices); // (no render runs: no stream uses them)
        }
        old.clear();
        std::string error;
        const std::vector<CU::DeviceInfo> listed = CU::listDevices(_hooks, &error);
        std::vector<GPUDeviceInfo> devices;
        for (const CU::DeviceInfo& d : listed) {
            devices.push_back( deviceInfo(d) );
        }
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _infos = listed;
            _devices.assign( listed.size(), std::shared_ptr<CU::Device>() );
        }
        setDevices(devices);
        if ( listed.empty() ) {
            if (why) {
                *why = error.empty() ? std::string("no CUDA device") : error;
            }

            return false;
        }

        return true;
    }

    void setHostProperties(OFX::Host::Property::Set& host) const override
    {
        // "true" once a device can render, whatever the Preferences say (a plug-in may read it in its describe
        // action); HostSupport's sessions check it ("If a plug-in and host have both set
        // kOfxImageEffectPropCudaRenderSupported="true" then the host MAY set" kOfxImageEffectPropCudaEnabled).
        // kOfxImageEffectPropCudaStream "will only be set if the host and plug-in both support CUDA streams":
        // HostSupport's sessions give each render a stream.
        const char* supported = hasUsableDevice() ? "true" : "false";

        host.setStringProperty(kOfxImageEffectPropCudaRenderSupported, supported);
        host.setStringProperty(kOfxImageEffectPropCudaStreamSupported, supported);
    }

    GPUSupport pluginSupport(const OFX::Host::ImageEffect::Instance& effect) const override
    {
        return bufferApiSupport( GPUApi::CUDA, effect.getProps() );
    }

    GPUSupport descriptorSupport(const OFX::Host::Property::Set& descriptor) const override
    {
        return bufferApiSupport(GPUApi::CUDA, descriptor);
    }

    std::unique_ptr<GPUQueueLease> takeQueue(int device) override
    {
        std::string error;
        const std::shared_ptr<CU::Device> d = cudaDevice(device, &error);

        return std::unique_ptr<GPUQueueLease>( new CUDAQueueLease(device, d, error) );
    }

    std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& effect,
                                                  GPUQueueLease& queue,
                                                  const GPURenderGeometry& /*geometry*/) override
    {
        CUDAQueueLease& q = static_cast<CUDAQueueLease&>(queue);

        if ( !q.ok() ) {
            return nullptr;
        }

        return std::unique_ptr<GPURenderSession>( new CUDARenderSession(effect, q) );
    }

    std::unique_ptr<GPUThreadScope> threadScope(int device) const override
    {
        std::shared_ptr<CU::Device> d;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if ( (device >= 0) && ( device < static_cast<int>( _devices.size() ) ) ) {
                d = _devices[device];
            }
        }

        return d ? std::unique_ptr<GPUThreadScope>( new CUDAThreadScope(d) ) : nullptr;
    }

    bool deviceFailed(const GPUQueueLease& queue,
                      std::string* why) const override
    {
        const CUDAQueueLease& q = static_cast<const CUDAQueueLease&>(queue);

        // a sticky error: "every later call fails" on the device's primary context, for the whole process
        // (ofxhCUDADevice.h); HostSupport logged the error itself
        if ( q.ok() && !q.cudaDevice().usable() ) {
            if (why) {
                *why = "a CUDA error made its context unusable";
            }

            return true;
        }

        return false;
    }

private:
    static CU::Hooks makeHooks()
    {
        CU::Hooks hooks;

        hooks.log = [](OFX::Host::LogLevel level, const std::string & message) {
            logGPUMessage(GPUApi::CUDA, level, message);
        };
#ifdef DEBUG
        // the render threads trap floating-point exceptions in debug builds; drivers may raise them
        hooks.driverCall = [](const std::function<void()>& call) {
            boost_adaptbx::floating_point::no_exception_trapping noTrap;
            call();
        };
#endif
        std::lock_guard<std::mutex> lock(gTestProcAddressMutex);
        if (gTestProcAddress) {
            hooks.getProcAddress = gTestProcAddress;
        }

        return hooks;
    }

    /// the Device of index device (created on first use, by its UUID), nullptr if it can't be created (then *error)
    std::shared_ptr<CU::Device> cudaDevice(int device,
                                           std::string* error)
    {
        CU::Hooks hooks;
        std::string uuid;
        {
            std::lock_guard<std::mutex> lock(_mutex);
            if ( (device < 0) || ( device >= static_cast<int>( _devices.size() ) ) ) {
                *error = "no CUDA device " + std::to_string(device);

                return nullptr;
            }
            if (_devices[device]) {
                return _devices[device];
            }
            hooks = _hooks;
            uuid = _infos[device].uuid;
        }
        // (created without the lock: it calls the driver; two frames may create it at once, the first one is kept)
        std::shared_ptr<CU::Device> created( CU::createDeviceWithUUID(hooks, uuid, error).release() );
        if (!created) {
            disableDevice(device, *error);

            return nullptr;
        }
        std::lock_guard<std::mutex> lock(_mutex);
        if (!_devices[device]) {
            _devices[device] = created;
        }

        return _devices[device];
    }

    mutable std::mutex _mutex;
    CU::Hooks _hooks;
    std::vector<CU::DeviceInfo> _infos;                  // the devices listed by probe()
    std::vector<std::shared_ptr<CU::Device> > _devices;  // their Device, once created
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

std::unique_ptr<GPUBufferBackend>
createCUDABackend()
{
    return std::unique_ptr<GPUBufferBackend>( new CUDABackend() );
}

void
setCUDAProcAddressForTests(const std::function<void* (const char* name)>& getProcAddress)
{
    std::lock_guard<std::mutex> lock(gTestProcAddressMutex);
    gTestProcAddress = getProcAddress;
}

NATRON_NAMESPACE_EXIT

#endif // NATRON_HAVE_CUDA
