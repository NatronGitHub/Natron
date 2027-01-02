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

NATRON_NAMESPACE_ENTER

namespace CL = OFX::Host::OpenCL;

namespace {
std::mutex gTestProcAddressMutex; // protects gTestProcAddress
std::function<void* (const char* name)> gTestProcAddress; // setOpenCLProcAddressForTests()

/// the program binaries of OfxOpenCLProgramSuiteV1 (Device::compileProgram()), in the folder of the disk caches (the
/// per-user cache location by default; --cache-dir, NATRON_DISK_CACHE_PATH or the preference otherwise), so that a test
/// or a script with caches of its own neither reads nor clears the user's binaries. Read when a Device is created and
/// when the caches are cleared: the backend is made before the folder is chosen (AppManager::loadInternal()).
QString
programCacheDirectory()
{
    const QString base = appPTR ? appPTR->getDiskCacheLocation() : QString();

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
    : public GPUDeviceQueueLease<CL::Device, CL::Queue>
{
public:
    using GPUDeviceQueueLease<CL::Device, CL::Queue>::GPUDeviceQueueLease;

    // no Device (it couldn't be created), or OpenCL broken by a faulty kernel
    virtual bool deviceLost() const OVERRIDE { return !sharedDevice() || !sharedDevice()->usable(); }
};

class OpenCLSession
    : public GPURenderSession
{
public:
    OpenCLSession(OFX::Host::ImageEffect::Instance& effect,
                  OpenCLQueueLease& lease,
                  CL::RenderMode mode,
                  const std::string& deviceName)
        : GPURenderSession(GPUApi::OpenCL, lease)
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
        return setOutputKept(image, [&](OFX::Host::ImageEffect::Image & i) {
            return _session->setOutput(clip, i, renderWindow);
        });
    }

    virtual OFX::Host::ImageEffect::Image* getImage(OFX::Host::ImageEffect::ClipInstance& clip,
                                                    OFX::Host::ImageEffect::Image* cpuImage) OVERRIDE
    {
        return _session->getImage(clip, cpuImage);
    }

    virtual bool readOutput() OVERRIDE { return _session->readOutput(); }

    virtual bool apiFailed() const OVERRIDE { return _session->failed(); }

    virtual OFX::Host::ImageEffect::GPURenderScope::API scopeApi() const OVERRIDE
    {
        return _session->ok() ? OFX::Host::ImageEffect::GPURenderScope::API::OpenCL : OFX::Host::ImageEffect::GPURenderScope::API::CPU;
    }

    virtual void* nativeQueue() const OVERRIDE { return _session->ok() ? _lease.queue().native() : nullptr; }

    virtual std::string deviceName() const OVERRIDE { return _deviceName; }

    virtual const OFX::Host::ImageEffect::Instance& effect() const OVERRIDE { return _effect; }

    /// the Device of the session's queue (the lease keeps it while the session lives, also after clearCaches())
    CL::Device& clDevice() const { return _lease.apiDevice(); }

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
        , _devices([this](const CL::DeviceInfo& info, std::string* error) {
            return createDevice(info, error);
        })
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
    }

    virtual bool probe(std::string* why) OVERRIDE
    {
        {
            std::lock_guard<std::mutex> lock(gTestProcAddressMutex);
            _hooks.getProcAddress = gTestProcAddress; // (empty: the OpenCL loader)
        }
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
        _devices.reset(infos);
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
        // the devices of probe(), in the order of setDevices()
        const std::vector<CL::DeviceInfo> infos = _devices.infos();
        for (std::size_t i = 0; i < infos.size(); ++i) {
            if ( infos[i].imageSupport && usable( (int)i ) ) {
                images = true;
            }
        }
        host.setStringProperty(kOfxImageEffectPropOpenCLRenderSupported, any ? "true" : "false");
        host.setStringProperty(kOfxImageEffectPropOpenCLSupported, images ? "true" : "false");
    }

    virtual void trimBufferPools() OVERRIDE
    {
        _devices.trimBufferPools();
    }

    virtual void dropDevices() OVERRIDE
    {
        _devices.clearDevices();
    }

    virtual void clearCaches() OVERRIDE
    {
        const QString dir = programCacheDirectory();
        if ( !dir.isEmpty() ) {
            QDir d(dir);
            const QStringList files = d.entryList(QStringList() << QString::fromUtf8("*.clbin") << QString::fromUtf8("*.clbin.tmp.*"), QDir::Files);
            for (const QString& f : files) {
                d.remove(f);
            }
        }
        // the Devices' memory caches: a Device in use by a queue goes when its last lease ends
        _devices.clearDevices();
    }

    virtual std::unique_ptr<GPUQueueLease> takeQueue(int device) OVERRIDE
    {
        std::string error;
        std::shared_ptr<CL::Device> clDevice = _devices.device(device, &error);

        return std::unique_ptr<GPUQueueLease>( new OpenCLQueueLease(device, clDevice, error) );
    }

    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& effect,
                                                          GPUQueueLease& queue,
                                                          const GPURenderGeometry& /*geometry*/) OVERRIDE
    {
        OpenCLQueueLease& lease = static_cast<OpenCLQueueLease&>(queue);
        const CL::DeviceInfo& info = lease.apiDevice().info();
        const bool deviceUsable = lease.apiDevice().usable();
        // buffers when both are possible: no CL_RGBA restriction
        const CL::RenderMode mode = CL::chooseRenderMode(effect, deviceUsable, deviceUsable && info.imageSupport, false);
        if ( (mode != CL::RenderMode::Buffers) && (mode != CL::RenderMode::Images) ) {
            return nullptr;
        }

        return std::unique_ptr<GPURenderSession>( new OpenCLSession(effect, lease, mode, info.name) );
    }

    virtual bool deviceFailed(const GPUQueueLease& queue,
                              std::string* why) const OVERRIDE
    {
        // "every later command fails, on new queues and contexts too" (ofxhOpenCLDevice.h), for the whole process;
        // HostSupport logged the error itself
        const OpenCLQueueLease& lease = static_cast<const OpenCLQueueLease&>(queue);
        if ( !lease.ok() || lease.apiDevice().usable() ) {
            return false;
        }
        if (why) {
            *why = "a failed render made OpenCL unusable";
        }

        return true;
    }

    /// macOS: the autorelease pool of a thread that renders with OpenCL (Apple's OpenCL runs on Metal and autoreleases
    /// objects on the calling thread, see GPUAutoreleasePool); nothing elsewhere
    virtual std::unique_ptr<GPUThreadScope> threadScope(const GPUQueueLease& /*queue*/) const OVERRIDE
    {
#ifdef NATRON_HAVE_METAL
        return std::unique_ptr<GPUThreadScope>( new GPUAutoreleasePool() );
#else

        return nullptr;
#endif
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
    // a Device, with the program cache directory of the disk caches' folder at its creation (it keeps a copy of the
    // hooks)
    std::unique_ptr<CL::Device> createDevice(const CL::DeviceInfo& info,
                                             std::string* error) const
    {
        CL::Hooks hooks = _hooks;

        hooks.programCacheDirectory = programCacheDirectory().toStdString();

        return CL::createDevice(hooks, info.platform, info.device, error);
    }

    CL::Hooks _hooks; // (getProcAddress set by probe(), while no render runs)
    GPUDeviceTable<CL::DeviceInfo, CL::Device> _devices; // (after _hooks, which its Create uses)
};
} // anon namespace

std::unique_ptr<GPUBufferBackend>
createOpenCLBackend()
{
    return std::unique_ptr<GPUBufferBackend>( new OpenCLBackend() );
}

void
setOpenCLProcAddressForTests(const std::function<void* (const char* name)>& getProcAddress)
{
    std::lock_guard<std::mutex> lock(gTestProcAddressMutex);
    gTestProcAddress = getProcAddress;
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
