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

#include "GPURenderOpenCL.h"

#ifdef NATRON_HAVE_OPENCL

#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QString>

#include <ofxGPURender.h>
#include <ofxhOpenCLDevice.h>
#include <ofxhOpenCLRender.h>

#include "Global/FloatingPointExceptions.h"
#include "Engine/AppManager.h"
#include "Engine/MemoryInfo.h"
#include "Engine/StandardPaths.h"

NATRON_NAMESPACE_ENTER

namespace CL = OFX::Host::OpenCL;

namespace {
/// the program binaries of OfxOpenCLProgramSuiteV1 (Device::compileProgram()), under the per-user cache location
QString
programCacheDirectory()
{
    const QString base = StandardPaths::writableLocation(StandardPaths::eStandardLocationCache);

    if ( base.isEmpty() ) {
        return QString();
    }
    const QString dir = base + QString::fromUtf8("/OpenCL");
    if ( !QDir().mkpath(dir) ) {
        return QString();
    }
    // private to the user: a binary may carry native code (PoCL's CPU devices), see Hooks::programCacheDirectory
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    return dir;
}

std::string
openCLDetails(const CL::DeviceInfo& d)
{
    const auto tr = [](const char* s) { return QCoreApplication::translate("Settings", s); };
    const auto row = [](const QString& name, const std::string& value) {
        return QString::fromUtf8("<p><b>") + name + QString::fromUtf8("</b> ") + QString::fromUtf8( value.c_str() ).toHtmlEscaped() + QString::fromUtf8("</p>");
    };
    QString text = QString::fromUtf8("<p><h2>") + tr("OpenCL Device Infos:") + QString::fromUtf8("</h2></p>");
    text += row( tr("Platform:"), d.platformName + " (" + d.platformVersion + ")" );
    text += row( tr("Device:"), d.name );
    text += row( tr("Vendor:"), d.vendor );
    text += row( tr("Version:"), d.version );
    text += row( tr("Driver Version:"), d.driverVersion );
    text += row( tr("Type:"), d.gpu ? "GPU" : "CPU (or another non-GPU device)" );
    text += row( tr("Global Memory:"), d.globalMemSize ? printAsRAM(d.globalMemSize).toStdString() : tr("Unknown").toStdString() );
    text += row( tr("Max. Allocation:"), d.maxAllocSize ? printAsRAM(d.maxAllocSize).toStdString() : tr("Unknown").toStdString() );
    text += row( tr("Image Support:"), d.imageSupport ? "yes" : "no" );

    return text.toStdString();
}

/// the key without its "#n" (makeKeysUnique())
std::string
baseKey(const std::string& key)
{
    const std::size_t hash = key.rfind('#');

    if ( (hash == std::string::npos) || (hash + 1 >= key.size()) ||
         ( key.find_first_not_of("0123456789", hash + 1) != std::string::npos ) ) {
        return key;
    }

    return key.substr(0, hash);
}

class OpenCLQueueLease
    : public GPUQueueLease
{
public:
    OpenCLQueueLease(int device,
                     std::shared_ptr<CL::Device> clDevice,
                     const std::string& error)
        : _device(device)
        , _clDevice( std::move(clDevice) )
        , _error(error)
    {
        if (_clDevice) {
            _queue.emplace(*_clDevice);
            if ( !_queue->native() ) {
                _error = _queue->error();
            }
        }
    }

    virtual ~OpenCLQueueLease()
    {
        _queue.reset(); // waits for its commands, before the device may go (clearCaches())
    }

    virtual int device() const OVERRIDE { return _device; }

    virtual bool ok() const OVERRIDE { return _queue && _queue->native(); }

    virtual std::string error() const OVERRIDE { return _error; }

    // no Device: it couldn't be created (clDeviceFor())
    virtual bool deviceLost() const OVERRIDE { return !_clDevice; }

    CL::Queue& queue() { return *_queue; }

    CL::Device& clDevice() { return *_clDevice; }

private:
    const int _device;
    std::shared_ptr<CL::Device> _clDevice; // (first: destroyed after the queue)
    std::string _error;
    std::optional<CL::Queue> _queue;
};

class OpenCLSession
    : public GPURenderSession
{
public:
    OpenCLSession(OFX::Host::ImageEffect::Instance& effect,
                  OpenCLQueueLease& lease,
                  CL::RenderMode mode,
                  const std::string& deviceName)
        : GPURenderSession(GPUApi::OpenCL)
        , _effect(effect)
        , _lease(lease)
        , _deviceName(deviceName)
    {
        _session.emplace(effect, lease.queue(), mode);
    }

    virtual ~OpenCLSession()
    {
        _session.reset(); // HostSupport's session first: it needs the output image until it ends
        releaseOutput();
    }

    virtual bool ok() const OVERRIDE { return _session->ok(); }

    virtual OFX::Host::ImageEffect::Image* setOutput(OFX::Host::ImageEffect::ClipInstance& clip,
                                                     OFX::Host::ImageEffect::Image* image,
                                                     const OfxRectI& renderWindow) OVERRIDE
    {
        OFX::Host::ImageEffect::Image* ret = image ? _session->setOutput(clip, *image, renderWindow) : nullptr;
        keepOutput(image, ret != nullptr);

        return ret;
    }

    virtual OFX::Host::ImageEffect::Image* getImage(OFX::Host::ImageEffect::ClipInstance& clip,
                                                    OFX::Host::ImageEffect::Image* cpuImage) OVERRIDE
    {
        return _session->getImage(clip, cpuImage);
    }

    virtual bool readOutput() OVERRIDE { return _session->readOutput(); }

    virtual bool failed() const OVERRIDE { return _session->failed(); }

    virtual OFX::Host::ImageEffect::GPURenderScope::API scopeApi() const OVERRIDE
    {
        return _session->ok() ? OFX::Host::ImageEffect::GPURenderScope::API::OpenCL : OFX::Host::ImageEffect::GPURenderScope::API::CPU;
    }

    virtual void* nativeQueue() const OVERRIDE { return _session->ok() ? _lease.queue().native() : nullptr; }

    virtual int device() const OVERRIDE { return _lease.device(); }

    virtual std::string deviceName() const OVERRIDE { return _deviceName; }

    virtual const OFX::Host::ImageEffect::Instance& effect() const OVERRIDE { return _effect; }

    /// the Device of the session's queue (the lease keeps it while the session lives, also after clearCaches())
    CL::Device& clDevice() const { return _lease.clDevice(); }

private:
    OFX::Host::ImageEffect::Instance& _effect;
    OpenCLQueueLease& _lease;
    const std::string _deviceName;
    std::optional<CL::RenderSession> _session;
};

class OpenCLBackend
    : public OpenCLBackendBase
{
public:
    OpenCLBackend()
        : OpenCLBackendBase()
    {
        _hooks.log = [](OFX::Host::LogLevel level, const std::string& message) {
            logGPUMessage(GPUApi::OpenCL, level, message);
        };
#ifdef DEBUG
        // the render threads trap floating-point exceptions in debug builds; OpenCL drivers may raise them
        _hooks.driverCall = [](const std::function<void()>& call) {
            boost_adaptbx::floating_point::no_exception_trapping noTrap;
            call();
        };
#endif
        _hooks.acceptSoftware = softwareAllowed();
        _hooks.programCacheDirectory = programCacheDirectory().toStdString();
    }

    virtual bool probe(std::string* why) OVERRIDE
    {
        std::string error;
        std::vector<CL::DeviceInfo> infos = CL::listDevices(_hooks, &error);
        std::vector<GPUDeviceInfo> devices;
        for (const CL::DeviceInfo& i : infos) {
            GPUDeviceInfo d;
            d.key = "opencl:" + i.platformName + ":" + i.name;
            d.label = i.name + " (" + i.platformName + ")";
            d.details = openCLDetails(i);
            d.software = !i.gpu;
            d.memBytes = (std::int64_t)i.globalMemSize;
            devices.push_back(d);
            if (!i.gpu) {
                log( OFX::Host::LogLevel::Info, d.label + ": not a GPU, " +
                     ( softwareAllowed() ? std::string("used (NATRON_OPENCL_ALLOW_CPU_DEVICE=1)") : std::string("not used (NATRON_OPENCL_ALLOW_CPU_DEVICE=1 allows it)") ) );
            } else {
                log(OFX::Host::LogLevel::Info, d.label + ": found");
            }
        }
        GPUDevices::makeKeysUnique(&devices);
        {
            std::lock_guard<std::mutex> l(_mutex);
            _infos = infos;
            _clDevices.clear();
            _clDevices.resize( infos.size() );
        }
        setDevices(devices);
        if ( hasUsableDevice() ) {
            return true;
        }
        if (why) {
            if ( infos.empty() ) {
                *why = error.empty() ? std::string("no OpenCL device") : error;
            } else {
                *why = "no OpenCL GPU (NATRON_OPENCL_ALLOW_CPU_DEVICE=1 allows the CPU devices)";
            }
        }

        return false;
    }

    virtual bool matchesByFallback(const GPUDeviceInfo& device,
                                   const std::string& key) const OVERRIDE
    {
        // the same platform and device names (another "#n": a device of a pair is gone)
        return baseKey(device.key) == baseKey(key);
    }

    virtual bool softwareAllowed() const OVERRIDE
    {
        static const bool allowed = [] {
            const char* v = std::getenv("NATRON_OPENCL_ALLOW_CPU_DEVICE");

            return v && (std::string(v) == "1");
        }();

        return allowed;
    }

    virtual const char* softwareAllowedVariable() const OVERRIDE { return "NATRON_OPENCL_ALLOW_CPU_DEVICE"; }

    virtual void setHostProperties(OFX::Host::Property::Set& host) const OVERRIDE
    {
        const bool any = hasUsableDevice();
        bool images = false;
        {
            std::lock_guard<std::mutex> l(_mutex);
            for (std::size_t i = 0; i < _infos.size(); ++i) {
                if ( _infos[i].imageSupport && usableLocked( (int)i ) ) {
                    images = true;
                }
            }
        }
        host.setStringProperty(kOfxImageEffectPropOpenCLRenderSupported, any ? "true" : "false");
        host.setStringProperty(kOfxImageEffectPropOpenCLSupported, images ? "true" : "false");
    }

    virtual GPUSupport pluginSupport(const OFX::Host::ImageEffect::Instance& effect) const OVERRIDE
    {
        return bufferApiSupport( GPUApi::OpenCL, effect.getProps() );
    }

    virtual GPUSupport descriptorSupport(const OFX::Host::Property::Set& descriptor) const OVERRIDE
    {
        return bufferApiSupport(GPUApi::OpenCL, descriptor);
    }

    virtual void clearCaches() OVERRIDE
    {
        const QString dir = QString::fromUtf8( _hooks.programCacheDirectory.c_str() );
        if ( !dir.isEmpty() ) {
            QDir d(dir);
            const QStringList files = d.entryList(QStringList() << QString::fromUtf8("*.clbin") << QString::fromUtf8("*.clbin.tmp.*"), QDir::Files);
            for (const QString& f : files) {
                d.remove(f);
            }
        }
        // the Devices' memory caches: a Device in use by a queue goes when its last lease ends
        std::lock_guard<std::mutex> l(_mutex);
        for (std::shared_ptr<CL::Device>& d : _clDevices) {
            d.reset();
        }
    }

    virtual std::unique_ptr<GPUQueueLease> takeQueue(int device) OVERRIDE
    {
        std::string error;
        std::shared_ptr<CL::Device> clDevice = clDeviceFor(device, &error);

        return std::unique_ptr<GPUQueueLease>( new OpenCLQueueLease(device, clDevice, error) );
    }

    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& effect,
                                                          GPUQueueLease& queue,
                                                          const GPURenderGeometry& /*geometry*/) OVERRIDE
    {
        OpenCLQueueLease& lease = static_cast<OpenCLQueueLease&>(queue);
        const CL::DeviceInfo& info = lease.clDevice().info();
        // buffers when both are possible: no CL_RGBA restriction
        const CL::RenderMode mode = CL::chooseRenderMode(effect, true, info.imageSupport, false);
        if ( (mode != CL::RenderMode::Buffers) && (mode != CL::RenderMode::Images) ) {
            return nullptr;
        }

        return std::unique_ptr<GPURenderSession>( new OpenCLSession(effect, lease, mode, info.name) );
    }

    virtual OfxStatus compileProgram(const char* source,
                                     int optional,
                                     void* result) OVERRIDE
    {
        // the device of the OpenCL render of this thread (its scope also on the threads of the multi-thread suite):
        // the Device of its queue, not the one cached for that device, which clearCaches() may have reset or replaced
        // (a program built on another context than the queue's can't be enqueued on it)
        void* queue = CL::currentQueue();
        GPURenderSession* session = GPURenderSessionThread::current();
        CL::Device* clDevice = nullptr;
        if ( queue && session && (session->api() == GPUApi::OpenCL) ) {
            clDevice = &static_cast<OpenCLSession*>(session)->clDevice(); // the only OpenCL session
        }
        if (!clDevice) {
            // no OpenCL render on this thread: "if non-zero, host may skip compiling on this call"
            if (result) {
                *(void**)result = nullptr;
            }

            return optional ? kOfxStatReplyDefault : kOfxStatFailed;
        }

        return clDevice->compileProgram(queue, source, optional, result);
    }

private:
    bool usableLocked(int device) const
    {
        // (setHostProperties(): usable() takes the base class's lock, not this one)
        return (device >= 0) && ( device < (int)_infos.size() ) && (_infos[device].gpu || softwareAllowed());
    }

    std::shared_ptr<CL::Device> clDeviceFor(int device,
                                            std::string* error)
    {
        std::lock_guard<std::mutex> l(_mutex);
        if ( (device < 0) || ( device >= (int)_infos.size() ) ) {
            *error = "no such OpenCL device";

            return nullptr;
        }
        if (!_clDevices[device]) {
            std::unique_ptr<CL::Device> d = CL::createDevice(_hooks, _infos[device].platform, _infos[device].device, error);
            _clDevices[device] = std::shared_ptr<CL::Device>( std::move(d) );
        }

        return _clDevices[device];
    }

    CL::Hooks _hooks;
    mutable std::mutex _mutex;
    std::vector<CL::DeviceInfo> _infos;
    /// the Devices, created on first use (a context per device), shared with the queues leased on them
    std::vector<std::shared_ptr<CL::Device>> _clDevices;
};
} // anon namespace

std::unique_ptr<GPUBufferBackend>
createOpenCLBackend()
{
    return std::unique_ptr<GPUBufferBackend>( new OpenCLBackend() );
}

OfxStatus
compileOpenCLProgram(const char* source,
                     int optional,
                     void* result)
{
    OpenCLBackendBase* backend = appPTR ? dynamic_cast<OpenCLBackendBase*>( appPTR->getGPUBackend(GPUApi::OpenCL) ) : nullptr;

    if (!backend) {
        return optional ? kOfxStatReplyDefault : kOfxStatFailed;
    }

    return backend->compileProgram(source, optional, result);
}

NATRON_NAMESPACE_EXIT

#else // !NATRON_HAVE_OPENCL

NATRON_NAMESPACE_ENTER

OfxStatus
compileOpenCLProgram(const char* /*source*/,
                     int optional,
                     void* result)
{
    if (result) {
        *(void**)result = nullptr;
    }

    return optional ? kOfxStatReplyDefault : kOfxStatFailed;
}

NATRON_NAMESPACE_EXIT

#endif // NATRON_HAVE_OPENCL
