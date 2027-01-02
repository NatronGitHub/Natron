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

/// the CUDA version of the driver, e.g. "12.4"
std::string
driverVersion(const CU::DeviceInfo& d)
{
    return std::to_string(d.driverVersion / 1000) + '.' + std::to_string( (d.driverVersion % 1000) / 10 );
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
            << "<br/>CUDA driver " << driverVersion(d) << "</p>";
    info.details = details.str();
    info.memBytes = static_cast<std::int64_t>(d.totalMem);

    return info;
}

/// a frame's stream on one device; the device lives as long as its streams
class CUDAQueueLease
    : public GPUDeviceLease<CU::Device>
{
public:
    CUDAQueueLease(int index,
                   std::shared_ptr<CU::Device> device,
                   const std::string& error)
        : GPUDeviceLease<CU::Device>(index, std::move(device), error)
    {
        if ( sharedDevice() ) {
            _stream.emplace( *sharedDevice() );
        }
    }

    bool ok() const override { return _stream.has_value(); }
    // no Device (it couldn't be created), or a sticky error on its context
    bool deviceLost() const override { return !sharedDevice() || !sharedDevice()->usable(); }

    CU::Device& cudaDevice() const { return *sharedDevice(); }
    CU::Stream& stream() { return *_stream; }

private:
    std::optional<CU::Stream> _stream; // (waited for and given back before the Device may go)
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
        : GPURenderSession(GPUApi::CUDA, queue)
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
        return setOutputKept(image, [&](OFX::Host::ImageEffect::Image & i) {
            return _session->setOutput(clip, i, renderWindow);
        });
    }

    OFX::Host::ImageEffect::Image* getImage(OFX::Host::ImageEffect::ClipInstance& clip,
                                            OFX::Host::ImageEffect::Image* cpuImage) override
    {
        return _session->getImage(clip, cpuImage);
    }

    bool readOutput() override { return _session->readOutput(); }
    bool apiFailed() const override { return _session->failed(); }
    OFX::Host::ImageEffect::GPURenderScope::API scopeApi() const override { return OFX::Host::ImageEffect::GPURenderScope::API::CUDA; }
    // the CUstream, nullptr if the plug-in or the host doesn't support streams (then the session opened none)
    void* nativeQueue() const override { return _session->stream().native(); }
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
        , _devices([this](const CU::DeviceInfo& info, std::string* error) {
            // by its UUID (the ordinals change with CUDA_VISIBLE_DEVICES and CUDA_DEVICE_ORDER)
            return CU::createDeviceWithUUID(_hooks, info.uuid, error);
        })
    {
    }

    bool probe(std::string* why) override
    {
        _devices.reset({}); // (no render runs: no stream uses them)
        _hooks = makeHooks();
        std::string error;
        const std::vector<CU::DeviceInfo> listed = CU::listDevices(_hooks, &error);
        std::vector<GPUDeviceInfo> devices;
        for (const CU::DeviceInfo& d : listed) {
            devices.push_back( deviceInfo(d) );
            log( OFX::Host::LogLevel::Info, d.name + ": found (CUDA driver " + driverVersion(d) + ")" );
        }
        _devices.reset(listed);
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

    void trimBufferPools() override
    {
        // the reserved memory of each Device's pool (cuMemPoolTrimTo; nothing for a Device without a pool)
        _devices.trimBufferPools();
    }

    void dropDevices() override
    {
        // (the primary context of a Device is released when it goes, and retained again by the next one)
        _devices.clearDevices();
    }

    std::unique_ptr<GPUQueueLease> takeQueue(int device) override
    {
        std::string error;
        // (a Device that can't be created disables its device: the lease's deviceLost(), GPUFrameResources::acquire())
        std::shared_ptr<CU::Device> d = _devices.device(device, &error);

        return std::unique_ptr<GPUQueueLease>( new CUDAQueueLease( device, std::move(d), error ) );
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

    std::unique_ptr<GPUThreadScope> threadScope(const GPUQueueLease& queue) const override
    {
        // the Device of the queue, which the lease keeps (not looked up again in the table)
        const std::shared_ptr<CU::Device>& d = static_cast<const CUDAQueueLease&>(queue).sharedDevice();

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

    CU::Hooks _hooks;  // (set by probe(), while no render runs)
    GPUDeviceTable<CU::DeviceInfo, CU::Device> _devices; // (after _hooks, which its Create uses)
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
