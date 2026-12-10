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

#include "GPURenderMetal.h"

#ifdef NATRON_HAVE_METAL

#include <algorithm>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>

#include <QtCore/QCoreApplication>
#include <QtCore/QString>

#include <ofxGPURender.h>
#include <ofxhMetalDevice.h>
#include <ofxhMetalRender.h>

#include "Engine/AppManager.h"
#include "Engine/MemoryInfo.h"
#include "Engine/Settings.h"

NATRON_NAMESPACE_ENTER

namespace MTL = OFX::Host::Metal;

std::string
metalDeviceKey(unsigned long long registryID,
               const std::string& name)
{
    char id[32];
    std::snprintf(id, sizeof(id), "%llx", registryID);

    return std::string("metal:") + id + ":" + name;
}

bool
metalKeyMatchesByName(const std::string& deviceName,
                      const std::string& key)
{
    // "metal:<registryID>:<name>": the name is everything after the second ':' (a name may have ':' in it)
    if (key.compare(0, 6, "metal:") != 0) {
        return false;
    }
    const std::size_t colon = key.find(':', 6);

    return (colon != std::string::npos) && (key.compare(colon + 1, std::string::npos, deviceName) == 0);
}

namespace {
std::string
metalDetails(const MTL::DeviceInfo& d)
{
    const auto tr = [](const char* s) { return QCoreApplication::translate("Settings", s); };
    const auto row = [](const QString & name, const QString & value) {
        return QString::fromUtf8("<p><b>") + name + QString::fromUtf8("</b> ") + value.toHtmlEscaped() + QString::fromUtf8("</p>");
    };
    QString text = QString::fromUtf8("<p><h2>") + tr("Metal Device Infos:") + QString::fromUtf8("</h2></p>");
    text += row( tr("Device:"), QString::fromUtf8( d.name.c_str() ) );
    text += row( tr("Registry ID:"), QString::number(d.registryID, 16) );
    text += row( tr("System Default:"), d.systemDefault ? tr("yes") : tr("no") );
    text += row( tr("Unified Memory:"), d.unifiedMemory ? tr("yes") : tr("no") );
    text += row( tr("Recommended Working Set:"), d.recommendedMaxWorkingSetSize ? printAsRAM(d.recommendedMaxWorkingSetSize) : tr("Unknown") );
    text += row( tr("Max. Buffer Length:"), d.maxBufferLength ? printAsRAM(d.maxBufferLength) : tr("Unknown") );

    return text.toStdString();
}

class MetalQueueLease
    : public GPUQueueLease
{
public:
    MetalQueueLease(int device,
                    std::shared_ptr<MTL::Device> mtlDevice,
                    const std::string& error)
        : _device(device)
        , _mtlDevice( std::move(mtlDevice) )
        , _error(error)
    {
        if (_mtlDevice) {
            _queue.emplace(*_mtlDevice);
            if ( !_queue->native() ) {
                _error = _queue->error();
            }
        }
    }

    virtual ~MetalQueueLease()
    {
        _queue.reset(); // back to the Device's pool, before the Device may go
    }

    virtual int device() const OVERRIDE { return _device; }

    virtual bool ok() const OVERRIDE { return _queue && _queue->native(); }

    virtual std::string error() const OVERRIDE { return _error; }

    // no Device: it couldn't be created (mtlDeviceFor())
    virtual bool deviceLost() const OVERRIDE { return !_mtlDevice; }

    MTL::Queue& queue() { return *_queue; }

    const MTL::DeviceInfo& info() const { return _mtlDevice->info(); }

private:
    const int _device;
    std::shared_ptr<MTL::Device> _mtlDevice; // (first: destroyed after the queue)
    std::string _error;
    std::optional<MTL::Queue> _queue;
};

class MetalSession
    : public GPURenderSession
{
public:
    MetalSession(OFX::Host::ImageEffect::Instance& effect,
                 MetalQueueLease& lease,
                 MTL::RenderMode mode)
        : GPURenderSession(GPUApi::Metal)
        , _effect(effect)
        , _lease(lease)
    {
        _session.emplace(effect, lease.queue(), mode);
    }

    virtual ~MetalSession()
    {
        _session.reset(); // HostSupport's session first: it waits for the plug-in's work and needs the output image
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
        if ( !_session->ok() ) {
            return OFX::Host::ImageEffect::GPURenderScope::API::CPU;
        }

        return (_session->mode() == MTL::RenderMode::Textures) ? OFX::Host::ImageEffect::GPURenderScope::API::MetalTextures
               : OFX::Host::ImageEffect::GPURenderScope::API::Metal;
    }

    virtual void* nativeQueue() const OVERRIDE { return _session->ok() ? _lease.queue().native() : nullptr; }

    virtual int device() const OVERRIDE { return _lease.device(); }

    virtual std::string deviceName() const OVERRIDE
    {
        return _lease.info().name + ( (_session->mode() == MTL::RenderMode::Textures) ? ", textures" : ", buffers" );
    }

    virtual const OFX::Host::ImageEffect::Instance& effect() const OVERRIDE { return _effect; }

private:
    OFX::Host::ImageEffect::Instance& _effect;
    MetalQueueLease& _lease;
    std::optional<MTL::RenderSession> _session;
};

/// the autorelease pool of a thread that renders with Metal: the plug-in's Metal calls autorelease objects on the
/// calling thread, and Natron's threads have no pool of their own (they would keep them until they end)
class MetalThreadScope
    : public GPUThreadScope
{
private:
    MTL::AutoreleasePool _pool;
};

class MetalBackend
    : public GPUBufferBackend
{
public:
    MetalBackend()
        : GPUBufferBackend(GPUApi::Metal)
    {
        _hooks.log = [](OFX::Host::LogLevel level, const std::string & message) {
            logGPUMessage(GPUApi::Metal, level, message);
        };
    }

    virtual bool probe(std::string* why) OVERRIDE
    {
        std::string error;
        std::vector<MTL::DeviceInfo> infos;
        {
            // (listDevices() autoreleases the array of MTLCopyAllDevices() on the main thread)
            MTL::AutoreleasePool pool;
            infos = MTL::listDevices(_hooks, &error);
        }
        // the system default device first: it is the default device of the Preferences (the first one)
        std::stable_partition(infos.begin(), infos.end(), [](const MTL::DeviceInfo & i) { return i.systemDefault; });
        std::vector<GPUDeviceInfo> devices;
        for (const MTL::DeviceInfo& i : infos) {
            GPUDeviceInfo d;
            d.key = metalDeviceKey(i.registryID, i.name);
            d.label = i.name;
            d.details = metalDetails(i);
            d.memBytes = (std::int64_t)i.recommendedMaxWorkingSetSize;
            devices.push_back(d);
            log(OFX::Host::LogLevel::Info, i.name + ": found");
        }
        GPUDevices::makeKeysUnique(&devices); // (two devices with the same registryID don't exist: no "#n" in practice)
        {
            std::lock_guard<std::mutex> l(_mutex);
            _infos = infos;
            _mtlDevices.clear();
            _mtlDevices.resize( infos.size() );
        }
        setDevices(devices);
        if ( hasUsableDevice() ) {
            return true;
        }
        if (why) {
            *why = error.empty() ? std::string("no Metal device") : error;
        }

        return false;
    }

    virtual bool matchesByFallback(const GPUDeviceInfo& device,
                                   const std::string& key) const OVERRIDE
    {
        return metalKeyMatchesByName(device.label, key);
    }

    virtual void setHostProperties(OFX::Host::Property::Set& host) const OVERRIDE
    {
        // both ways of passing images: buffers by default, textures when the plug-in only has those, or when "Prefer
        // Metal textures" is on (the Preferences may change it at any time: the host descriptor can't)
        const char* const any = hasUsableDevice() ? "true" : "false";
        host.setStringProperty(kOfxImageEffectPropMetalRenderSupported, any);
        host.setStringProperty(kOfxImageEffectPropMetalTextureSupported, any);
    }

    virtual GPUSupport pluginSupport(const OFX::Host::ImageEffect::Instance& effect) const OVERRIDE
    {
        return bufferApiSupport( GPUApi::Metal, effect.getProps() );
    }

    virtual GPUSupport descriptorSupport(const OFX::Host::Property::Set& descriptor) const OVERRIDE
    {
        return bufferApiSupport(GPUApi::Metal, descriptor);
    }

    virtual void clearCaches() OVERRIDE
    {
        // the Devices and their idle queues: a Device in use by a queue goes when its last lease ends
        std::lock_guard<std::mutex> l(_mutex);
        for (std::shared_ptr<MTL::Device>& d : _mtlDevices) {
            d.reset();
        }
    }

    virtual std::unique_ptr<GPUQueueLease> takeQueue(int device) OVERRIDE
    {
        std::string error;
        std::shared_ptr<MTL::Device> mtlDevice = mtlDeviceFor(device, &error);

        return std::unique_ptr<GPUQueueLease>( new MetalQueueLease(device, mtlDevice, error) );
    }

    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& effect,
                                                          GPUQueueLease& queue,
                                                          const GPURenderGeometry& geometry) OVERRIDE
    {
        MetalQueueLease& lease = static_cast<MetalQueueLease&>(queue);
        // textures only up to the GPUs' size, for the output and the inputs that the session copies (HostSupport fails
        // a larger one): buffers then, if the plug-in has them
        const OfxRectI& b = geometry.outputBounds;
        const bool texturesFit = (b.x2 - b.x1 <= kMetalMaxTextureSize) && (b.y2 - b.y1 <= kMetalMaxTextureSize) &&
        (geometry.maxInputSize <= kMetalMaxTextureSize);
        const bool preferTextures = appPTR->getCurrentSettings()->isMetalTexturesPreferred();
        const MTL::RenderMode mode = MTL::chooseRenderMode(effect, true, texturesFit, preferTextures);
        if ( (mode != MTL::RenderMode::Buffers) && (mode != MTL::RenderMode::Textures) ) {
            return nullptr;
        }

        return std::unique_ptr<GPURenderSession>( new MetalSession(effect, lease, mode) );
    }

    virtual std::unique_ptr<GPUThreadScope> threadScope(int /*device*/) const OVERRIDE
    {
        return std::unique_ptr<GPUThreadScope>( new MetalThreadScope() );
    }

private:
    std::shared_ptr<MTL::Device> mtlDeviceFor(int device,
                                              std::string* error)
    {
        std::lock_guard<std::mutex> l(_mutex);
        if ( (device < 0) || ( device >= (int)_infos.size() ) ) {
            *error = "no such Metal device";

            return nullptr;
        }
        if (!_mtlDevices[device]) {
            // by its registryID: the index of MTLCopyAllDevices() changes when a removable GPU comes or goes
            MTL::AutoreleasePool pool;
            std::unique_ptr<MTL::Device> d = MTL::createDeviceWithRegistryID(_hooks, _infos[device].registryID, error);
            _mtlDevices[device] = std::shared_ptr<MTL::Device>( std::move(d) );
        }

        return _mtlDevices[device];
    }

    MTL::Hooks _hooks;
    mutable std::mutex _mutex;
    std::vector<MTL::DeviceInfo> _infos;
    /// the Devices, created on first use, shared with the queues leased on them
    std::vector<std::shared_ptr<MTL::Device>> _mtlDevices;
};
} // anon namespace

std::unique_ptr<GPUBufferBackend>
createMetalBackend()
{
    return std::unique_ptr<GPUBufferBackend>( new MetalBackend() );
}

NATRON_NAMESPACE_EXIT

#endif // NATRON_HAVE_METAL
