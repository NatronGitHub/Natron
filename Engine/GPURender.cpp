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

#include "GPURender.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

#include <ofxGPURender.h>
#ifdef NATRON_HAVE_METAL
#include <ofxhMetalDevice.h> // (GPUAutoreleasePool)
#endif

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QString>

#include "Engine/AppManager.h"
#include "Engine/GPURenderCUDA.h"
#include "Engine/GPURenderMetal.h"
#include "Engine/GPURenderOpenCL.h"

NATRON_NAMESPACE_ENTER

GPUSupport
bufferApiSupport(GPUApi api,
                 const OFX::Host::Property::Set& props)
{
    // the buffer property: "false" or "true" (OFX 1.5.1's Valid Values). "needed" is a value of
    // kOfxImageEffectPropOpenGLRenderSupported only: "A host treats a plug-in's "needed" as "true"" (ofxGPURender.h),
    // and HostSupport warns once per plug-in (GPU::warnStrayNeeded()). The other mode is "false" or "true".
    // HostSupport declares all of them on every descriptor and instance, "false" by default.
    const char* buffers = nullptr;
    const char* other = nullptr;
    switch (api) {
    case GPUApi::OpenCL:
        buffers = kOfxImageEffectPropOpenCLRenderSupported;
        other = kOfxImageEffectPropOpenCLSupported; // Images
        break;
    case GPUApi::Metal:
        buffers = kOfxImageEffectPropMetalRenderSupported;
        other = kOfxImageEffectPropMetalTextureSupported;
        break;
    case GPUApi::CUDA:
        buffers = kOfxImageEffectPropCudaRenderSupported;
        break;
    case GPUApi::OpenGL:
        return GPUSupport::None;
    }
    const std::string b = props.getStringProperty(buffers);
    if ( (b == "true") || (b == "needed") || ( other && (props.getStringProperty(other) == "true") ) ) {
        return GPUSupport::Yes;
    }

    return GPUSupport::None;
}

GPUApiChoice
chooseGPUApi(const GPUApiOrder& order,
             const std::array<GPUApiLevels, kGPUApiCount>& levels,
             GPUApiSet excluded,
             bool canRenderOnCPU)
{
    GPUApiChoice ret;
    std::optional<GPUApi> firstSupported;
    for (GPUApi api : order.apis) {
        const GPUApiLevels& l = levels[static_cast<int>(api)];
        if (l.plugin == GPUSupport::None) {
            continue;
        }
        if (!firstSupported) {
            firstSupported = api;
        }
        if ( (excluded & gpuApiBit(api)) == 0 && order.allows(api) && l.preferences && l.project && l.node && l.device ) {
            ret.api = api;

            return ret;
        }
        if ( (l.plugin == GPUSupport::Needed) && !ret.refused ) {
            ret.refused = api;
        }
    }
    if (canRenderOnCPU) {
        ret.cpu = true;
        ret.refused.reset();
    } else if (!ret.refused) {
        // no OpenGL "needed", but no CPU render either (kOfxImageEffectPropCPURenderSupported "false"): the first API
        // the plug-in supports is the one it was refused
        ret.refused = firstSupported;
    }

    return ret;
}

namespace GPUDevices {
std::vector<int>
enabled(const std::vector<GPUDeviceInfo>& devices,
        const std::vector<std::string>& stored,
        const FallbackMatch& fallback,
        std::vector<std::string>* missing,
        const std::function<bool (const GPUDeviceInfo&)>& usable)
{
    std::vector<int> ret;
    const auto isUsable = [&](int i) {
        return !usable || usable(devices[i]);
    };
    const auto taken = [&ret](int i) {
        return std::find(ret.begin(), ret.end(), i) != ret.end();
    };
    std::vector<std::string> unmatched;
    for (const std::string& key : stored) {
        int found = -1;
        for (int i = 0; i < (int)devices.size() && found < 0; ++i) {
            if ( (devices[i].key == key) && isUsable(i) ) {
                found = i;
            }
        }
        if (found >= 0) {
            if ( !taken(found) ) {
                ret.push_back(found);
            }
        } else {
            unmatched.push_back(key);
        }
    }
    // the fallbacks, once the exact keys took their devices
    for (const std::string& key : unmatched) {
        int found = -1;
        if (fallback) {
            for (int i = 0; i < (int)devices.size() && found < 0; ++i) {
                if ( !taken(i) && isUsable(i) && fallback(devices[i], key) ) {
                    found = i;
                }
            }
        }
        if (found >= 0) {
            ret.push_back(found);
        } else if (missing) {
            missing->push_back(key);
        }
    }
    if ( ret.empty() ) {
        for (int i = 0; i < (int)devices.size(); ++i) {
            if ( isUsable(i) ) {
                ret.push_back(i);
                break;
            }
        }
    }

    return ret;
}

void
makeKeysUnique(std::vector<GPUDeviceInfo>* devices)
{
    std::map<std::string, int> count;
    for (GPUDeviceInfo& d : *devices) {
        const int n = ++count[d.key];
        if (n > 1) {
            d.key += '#' + std::to_string(n);
        }
    }
}
} // namespace GPUDevices

GPUApiBackend::GPUApiBackend(GPUApi api)
    : _api(api)
{
}

GPUApiBackend::~GPUApiBackend()
{
}

std::vector<GPUDeviceInfo>
GPUApiBackend::devices() const
{
    std::lock_guard<std::mutex> l(_mutex);

    return _devices;
}

bool
GPUApiBackend::usable(int device) const
{
    std::lock_guard<std::mutex> l(_mutex);

    return usableLocked(device);
}

bool
GPUApiBackend::usableLocked(int device) const
{
    if ( (device < 0) || ( device >= (int)_devices.size() ) ) {
        return false;
    }

    return canRender(_devices[device]);
}

bool
GPUApiBackend::hasUsableDevice() const
{
    const int n = (int)devices().size();
    for (int i = 0; i < n; ++i) {
        if ( usable(i) ) {
            return true;
        }
    }

    return false;
}

bool
GPUApiBackend::matchesByFallback(const GPUDeviceInfo& /*device*/,
                                 const std::string& /*key*/) const
{
    return false;
}

void
GPUApiBackend::setDevices(std::vector<GPUDeviceInfo> devices)
{
    std::lock_guard<std::mutex> l(_mutex);
    _devices = std::move(devices);
    _enabled.clear();
    _disabled.assign(_devices.size(), false);
    _queueFailures.assign(_devices.size(), 0);
    _next = 0;
}

void
GPUApiBackend::setEnabledDevices(const std::vector<int>& enabled)
{
    std::lock_guard<std::mutex> l(_mutex);
    _enabled.clear();
    for (int d : enabled) {
        if ( usableLocked(d) ) {
            _enabled.push_back(d);
        }
    }
}

std::vector<int>
GPUApiBackend::enabledDevices() const
{
    std::lock_guard<std::mutex> l(_mutex);

    return _enabled;
}

int
GPUApiBackend::nextFrameDevice()
{
    std::lock_guard<std::mutex> l(_mutex);
    const std::size_t n = _enabled.size();
    for (std::size_t i = 0; i < n; ++i) {
        const int d = _enabled[(_next + i) % n];
        if ( !_disabled[d] ) {
            _next = (unsigned int)( (_next + i + 1) % n );

            return d;
        }
    }

    return -1;
}

bool
GPUApiBackend::hasFrameDevice() const
{
    std::lock_guard<std::mutex> l(_mutex);

    return std::any_of( _enabled.begin(), _enabled.end(), [this](int d) { return !_disabled[d]; } );
}

void
GPUApiBackend::disableDevice(int device,
                             const std::string& why)
{
    std::string label;
    {
        std::lock_guard<std::mutex> l(_mutex);
        if ( (device < 0) || ( device >= (int)_disabled.size() ) || _disabled[device] ) {
            return;
        }
        _disabled[device] = true;
        label = _devices[device].label;
    }
    log(OFX::Host::LogLevel::Warning, label + ": disabled for this session (" + why + ")");
}

void
GPUApiBackend::queueFailed(int device,
                           const std::string& why,
                           bool deviceLost)
{
    int failures = 0;
    std::string label;
    {
        std::lock_guard<std::mutex> l(_mutex);
        if ( (device < 0) || ( device >= (int)_queueFailures.size() ) ) {
            return;
        }
        failures = ++_queueFailures[device];
        label = _devices[device].label;
    }
    // the idle memory of the API's Devices: the failure may come from memory that is short (and if the device is
    // disabled, it renders no more frames that would reuse it)
    trimBufferPools();
    if ( deviceLost || (failures >= kMaxQueueFailures) ) {
        disableDevice(device, why);
    } else {
        log(OFX::Host::LogLevel::Warning, label + ": no queue for a render, which renders without " + gpuApiName(_api) + " (" + why + ")");
    }
}

void
GPUApiBackend::queueCreated(int device)
{
    std::lock_guard<std::mutex> l(_mutex);
    if ( (device >= 0) && ( device < (int)_queueFailures.size() ) ) {
        _queueFailures[device] = 0;
    }
}

bool
GPUApiBackend::isDisabled(int device) const
{
    std::lock_guard<std::mutex> l(_mutex);

    return (device >= 0) && ( device < (int)_disabled.size() ) && _disabled[device];
}

void
GPUApiBackend::log(OFX::Host::LogLevel level,
                   const std::string& message) const
{
    logGPUMessage(_api, level, message);
}

GPUQueueLease::~GPUQueueLease()
{
}

GPUThreadScope::~GPUThreadScope()
{
}

#ifdef NATRON_HAVE_METAL
struct GPUAutoreleasePool::Impl
{
    OFX::Host::Metal::AutoreleasePool pool;
};

GPUAutoreleasePool::GPUAutoreleasePool()
    : _imp(new Impl)
{
}

#else
struct GPUAutoreleasePool::Impl
{
};

GPUAutoreleasePool::GPUAutoreleasePool()
{
}

#endif

GPUAutoreleasePool::~GPUAutoreleasePool()
{
}

GPURenderSession::GPURenderSession(GPUApi api,
                                   GPUQueueLease& queue)
    : _api(api)
    , _queue(queue)
{
}

void
ImageReferenceRelease::operator()(OFX::Host::ImageEffect::Image* image) const
{
    image->releaseReference();
}

GPURenderSession::~GPURenderSession()
{
    // (a derived class releases it after its HostSupport session: this is a backstop)
    releaseOutput();
}

void
GPURenderSession::releaseOutput()
{
    _hasOutput = false;
    _output.reset();
}

GPUFrameResources::GPUFrameResources(Backends backends)
    : _backends( std::move(backends) )
{
}

GPUFrameResources::~GPUFrameResources()
{
#ifndef NDEBUG
    for (const Slot& s : _slots) {
        assert(s.busy == 0);
    }
#endif
}

GPUApiBackend*
GPUFrameResources::backend(GPUApi api) const
{
    if (_backends) {
        return _backends(api);
    }

    return appPTR ? appPTR->getGPUBackend(api) : nullptr;
}

int
GPUFrameResources::device(GPUApi api)
{
    std::lock_guard<std::mutex> l(_mutex);
    Slot& s = _slots[static_cast<int>(api)];
    if (s.device == -2) {
        GPUApiBackend* b = backend(api);
        s.device = b ? b->nextFrameDevice() : -1;
    }

    return s.device;
}

GPUQueueLease*
GPUFrameResources::acquire(GPUApi api)
{
    const int dev = device(api);
    if (dev < 0) {
        return nullptr;
    }
    {
        std::lock_guard<std::mutex> l(_mutex);
        Slot& s = _slots[static_cast<int>(api)];
        if (s.device < 0) {
            // another thread of the frame couldn't get a queue meanwhile
            return nullptr;
        }
        for (Lease& lease : s.leases) {
            if (!lease.busy) {
                lease.busy = true;
                ++s.busy;

                return lease.queue.get();
            }
        }
    }
    GPUBufferBackend* buffers = dynamic_cast<GPUBufferBackend*>( backend(api) );
    if (!buffers) {
        return nullptr;
    }
    // An unbounded pool: never waits. A second queue only for an action nested in an open one of the same API, or for
    // another thread of the frame. Without the mutex: the lease may create the device's HostSupport Device and creates
    // the queue (driver calls), and the backend logs; the frame's other threads acquire and release meanwhile (C++ Core
    // Guidelines CP.22). The frame's leases may then all have been given back (release()): this one starts a new set.
    std::unique_ptr<GPUQueueLease> queue = buffers->takeQueue(dev);
    if ( !queue || !queue->ok() ) {
        // this render without the API (the next one, or the CPU), and so are the frame's next actions: the failures
        // are counted per frame, by the thread that ends the frame's use of the device (other threads of the frame
        // may fail at the same time). The device is disabled only if it is lost, or after several frames in a row
        // failed.
        bool first;
        {
            std::lock_guard<std::mutex> l(_mutex);
            Slot& s = _slots[static_cast<int>(api)];
            first = (s.device >= 0);
            s.device = -1;
        }
        if (first) {
            const std::string why = queue ? queue->error() : std::string("no queue");
            buffers->queueFailed(dev, why, !queue || queue->deviceLost() );
        }

        return nullptr;
    }
    buffers->queueCreated(dev);
    {
        std::lock_guard<std::mutex> l(_mutex);
        Slot& s = _slots[static_cast<int>(api)];
        if (s.device >= 0) {
            s.leases.push_back( Lease{std::move(queue), true} );
            ++s.busy;

            return s.leases.back().queue.get();
        }
    }

    // another thread of the frame couldn't get a queue meanwhile: the frame renders without the API, and this queue
    // is given back here, without the mutex
    return nullptr;
}

void
GPUFrameResources::release(GPUApi api,
                           GPUQueueLease* queue)
{
    std::vector<Lease> released;
    {
        std::lock_guard<std::mutex> l(_mutex);
        Slot& s = _slots[static_cast<int>(api)];
        for (Lease& lease : s.leases) {
            if ( (lease.queue.get() == queue) && lease.busy ) {
                lease.busy = false;
                --s.busy;
                break;
            }
        }
        assert(s.busy >= 0);
        if (s.busy == 0) {
            // the outermost GPU render action of the frame that used them ended: give them back (each waits for its
            // commands)
            released = std::move(s.leases);
            s.leases.clear();
        }
    }
    if ( released.empty() ) {
        return;
    }
    GPUBufferBackend* buffers = dynamic_cast<GPUBufferBackend*>( backend(api) );
    for (Lease& lease : released) {
        std::string why;
        if ( buffers && buffers->deviceFailed(*lease.queue, &why) ) {
            buffers->disableDevice(lease.queue->device(), why);
            {
                // the frame's next actions don't try it
                std::lock_guard<std::mutex> l(_mutex);
                _slots[static_cast<int>(api)].device = -1;
            }
            // it renders no more frames that would reuse its idle memory
            lease.queue->trimBufferPool();
        }
    }
}

int
GPUFrameResources::queueCount(GPUApi api)
{
    std::lock_guard<std::mutex> l(_mutex);

    return (int)_slots[static_cast<int>(api)].leases.size();
}

thread_local GPURenderSessionThread* GPURenderSessionThread::tCurrent = nullptr;
thread_local GPURenderSessionThread::CPUImages* GPURenderSessionThread::tBypass = nullptr;

GPURenderSessionThread::GPURenderSessionThread(GPURenderSession* session,
                                               bool spawned)
    : _session(session)
    , _previous(tCurrent)
{
    if (!session) {
        return;
    }
    if (spawned) {
        // the thread scope of the API first (destroyed last), then HostSupport's scope: what the plug-in does on this
        // thread sees the render's queue (OpenCL's program suite, ofxhImageEffect.h)
        GPUBufferBackend* backend = appPTR ? dynamic_cast<GPUBufferBackend*>( appPTR->getGPUBackend( session->api() ) ) : nullptr;
        if (backend) {
            _threadScope = backend->threadScope( session->queue() );
        }
        _scope.emplace( session->effect(), session->scopeApi(), session->nativeQueue() );
    }
    tCurrent = this;
}

GPURenderSessionThread::~GPURenderSessionThread()
{
    if (!_session) {
        return;
    }
    assert(tCurrent == this);
    tCurrent = _previous;
}

GPURenderSession*
GPURenderSessionThread::find(const OFX::Host::ImageEffect::Instance& effect)
{
    for (const CPUImages* b = tBypass; b; b = b->_previous) {
        if (b->_effect == &effect) {
            return nullptr;
        }
    }
    for (GPURenderSessionThread* t = tCurrent; t; t = t->_previous) {
        if ( &t->_session->effect() == &effect ) {
            return t->_session;
        }
    }

    return nullptr;
}

GPURenderSession*
GPURenderSessionThread::current()
{
    return tCurrent ? tCurrent->_session : nullptr;
}

std::unique_ptr<GPUBufferBackend>
createGPUBufferBackend(GPUApi api)
{
    switch (api) {
    case GPUApi::OpenCL:
#ifdef NATRON_HAVE_OPENCL
        return createOpenCLBackend();
#else
        break;
#endif
    case GPUApi::Metal:
#ifdef NATRON_HAVE_METAL
        return createMetalBackend();
#else
        break;
#endif
    case GPUApi::CUDA:
#ifdef NATRON_HAVE_CUDA
        return createCUDABackend();
#else
        break;
#endif
    case GPUApi::OpenGL:
        break;
    }

    return nullptr;
}

namespace {
std::atomic<bool> gStartupLogging(false);
std::atomic<bool> gRenderLogForTests(false);
}

void
setGPUStartupLogging(bool startup)
{
    gStartupLogging = startup;
}

void
logGPUMessage(GPUApi api,
              OFX::Host::LogLevel level,
              const std::string& message)
{
    // HostSupport's messages start with "<API>: ", Natron's don't: one prefix for both
    const std::string prefix = std::string( gpuApiName(api) ) + ": ";
    const std::string text = (message.compare(0, prefix.size(), prefix) == 0) ? message.substr( prefix.size() ) : message;

    switch (level) {
    case OFX::Host::LogLevel::Error:
    case OFX::Host::LogLevel::Warning:
        if (appPTR) {
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( gpuApiName(api) ), QDateTime::currentDateTime(), QString::fromUtf8( text.c_str() ), false,
                                             LogEntry::LogEntryColor(), true /*printed*/ );
        }
        std::cerr << prefix << text << std::endl;
        break;
    case OFX::Host::LogLevel::Info:
        if (gStartupLogging) {
            // once, at startup: the devices found
            std::cerr << prefix << text << std::endl;
        } else {
            qDebug().noquote() << QString::fromUtf8( ( prefix + text ).c_str() );
        }
        break;
    case OFX::Host::LogLevel::Debug:
        qDebug().noquote() << QString::fromUtf8( ( prefix + text ).c_str() );
        break;
    }
}

bool
probeGPUApi(GPUApiBackend& backend,
            std::string* why)
{
    std::string reason;
    const bool ok = backend.probe(&reason);

    if (!ok) {
        // (probe() logs the devices that it finds)
        logGPUMessage( backend.api(), OFX::Host::LogLevel::Info, "not available: " + (reason.empty() ? std::string("no device") : reason) );
    }
    if (why) {
        *why = reason;
    }

    return ok;
}

bool
gpuRenderLogEnabled(GPUApi api)
{
    static const bool all = [] {
        const char* v = std::getenv("NATRON_GPU_RENDER_LOG");

        return v && (std::string(v) == "1");
    }();
    static const bool gl = [] {
        const char* v = std::getenv("NATRON_OPENGL_RENDER_LOG");

        return v && (std::string(v) == "1");
    }();

    return all || gRenderLogForTests || ( (api == GPUApi::OpenGL) && gl );
}

void
setGPURenderLogForTests(bool enabled)
{
    gRenderLogForTests = enabled;
}

const char*
gpuChainBreakName(GPUChainBreak reason)
{
    switch (reason) {
    case GPUChainBreak::OtherAPI:
        return "other-api";
    case GPUChainBreak::APINotChainedYet:
        return "api-not-chained-yet";
    case GPUChainBreak::PlannedCPU:
        return "planned-cpu";
    case GPUChainBreak::Declined:
        return "declined";
    case GPUChainBreak::Failed:
        return "failed";
    case GPUChainBreak::NoContext:
        return "no-context";
    case GPUChainBreak::InputBusy:
        return "input-busy";
    case GPUChainBreak::ForceCaching:
        return "force-caching";
    case GPUChainBreak::SeveralReaders:
        return "several-readers";
    case GPUChainBreak::NotBetweenGPUNodes:
        return "not-between-gpu-nodes";
    case GPUChainBreak::OtherTime:
        return "other-time";
    case GPUChainBreak::HostMask:
        return "host-mask";
    case GPUChainBreak::HostMix:
        return "host-mix";
    case GPUChainBreak::HostChannels:
        return "host-channels";
    case GPUChainBreak::Planes:
        return "planes";
    case GPUChainBreak::Components:
        return "components";
    case GPUChainBreak::Depth:
        return "depth";
    case GPUChainBreak::PaintStroke:
        return "paint-stroke";
    case GPUChainBreak::NoWait:
        return "no-wait";
    case GPUChainBreak::Budget:
        return "budget";
    case GPUChainBreak::Cached:
        return "cached";
    }

    return "";
}

namespace {
// one write per line: the renders of several frames write at the same time
void
writeGPULogLine(const std::ostringstream& line)
{
    std::cerr << line.str() + '\n' << std::flush;
}

void
addCounts(std::ostringstream& line,
          const OFX::Host::ImageEffect::GPUTransferCounts& counts)
{
    line << " uploads=" << counts.uploads << " readbacks=" << counts.readbacks << " reused=" << counts.reused << " kept=" << counts.kept
         << " copies=" << counts.copies;
}
} // anon namespace

void
logGPUTransfers(GPUApi api,
                const std::string& node,
                double time,
                const OFX::Host::ImageEffect::GPUTransferCounts& counts,
                int render,
                int attempt,
                bool ok,
                const OfxRectI& window,
                double scale,
                int view)
{
    if ( !gpuRenderLogEnabled(api) ) {
        return;
    }
    std::ostringstream line;
    line << "GPU transfers: " << gpuApiName(api) << ' ' << node << " frame " << time;
    addCounts(line, counts);
    line << " render=" << render << " attempt=" << attempt << " status=" << (ok ? "ok" : "failed") << " window=" << window.x1 << ','
         << window.y1 << ',' << window.x2 << ',' << window.y2 << " scale=" << scale << " view=" << view;
    writeGPULogLine(line);
}

void
logLateGPUReadback(GPUApi api,
                   const std::string& producer,
                   double time,
                   int render)
{
    if ( !gpuRenderLogEnabled(api) ) {
        return;
    }
    std::ostringstream line;
    line << "GPU transfers: late " << gpuApiName(api) << ' ' << producer << " frame " << time << " readbacks=1 render=" << render;
    writeGPULogLine(line);
}

void
logGPUTransfersTotal(GPUApi api,
                     double time,
                     const OFX::Host::ImageEffect::GPUTransferCounts& counts,
                     int render)
{
    if ( !gpuRenderLogEnabled(api) ) {
        return;
    }
    std::ostringstream line;
    line << "GPU transfers: total " << gpuApiName(api) << " frame " << time;
    addCounts(line, counts);
    line << " render=" << render;
    writeGPULogLine(line);
}

void
logGPUChainBroken(const std::string& producer,
                  const std::string& consumer,
                  double time,
                  GPUChainBreak reason,
                  int render)
{
    std::ostringstream line;
    line << "GPU chain broken: " << producer << " -> " << consumer << " frame " << time << " reason=" << gpuChainBreakName(reason)
         << " render=" << render;
    writeGPULogLine(line);
}

void
logGPURender(GPUApi api,
             const std::string& node,
             double time,
             const std::string& device)
{
    if ( !gpuRenderLogEnabled(api) ) {
        return;
    }
    std::ostringstream line;
    line << gpuApiName(api) << " render: " << node << " frame " << time << " (" << device << ")";
    writeGPULogLine(line);
}

void
logGPURenderFailed(GPUApi api,
                   const std::string& node,
                   double time,
                   const GPUApiChoice* next,
                   GPUChainBreak why)
{
    if ( !gpuRenderLogEnabled(api) ) {
        return;
    }
    std::ostringstream line;
    line << gpuApiName(api) << " render " << (why == GPUChainBreak::Failed ? "failed" : "not possible")
         << ( why == GPUChainBreak::Failed ? std::string() : std::string(" (") + gpuChainBreakName(why) + ")" )
         << ": " << node << " frame " << time << ", next: "
         << (!next ? "none (the plug-in failed)" :
             next->api ? gpuApiName(*next->api) :
             next->cpu ? "CPU" : "none (this plug-in cannot render on the CPU)");
    writeGPULogLine(line);
}

void
logCPURenderOutOfChain(GPUApi api,
                       const std::string& node,
                       double time)
{
    if ( !gpuRenderLogEnabled(api) ) {
        return;
    }
    // (one write: the lines of the frames rendered at the same time don't mix)
    std::ostringstream line;
    line << "CPU render: " << node << " frame " << time << " (not between GPU nodes, else " << gpuApiName(api) << ")\n";
    std::cerr << line.str() << std::flush;
}

NATRON_NAMESPACE_EXIT
