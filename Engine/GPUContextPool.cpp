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

#include "GPUContextPool.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cassert>
#include <map>
#include <mutex>
#include <new>
#include <set>
#include <system_error>
#include <thread>
#include <vector>

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QThread>
#include <QtCore/QMetaObject>
#include <QtCore/QString>

#include <ofxGPURender.h>
#include <ofxhOpenGLTexture.h>

#include "Global/FloatingPointExceptions.h"
#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/MemoryInfo.h"
#include "Engine/Node.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/Settings.h"

#ifdef _WIN32
#define NATRON_GLAPIENTRY __stdcall
#else
#define NATRON_GLAPIENTRY
#endif

NATRON_NAMESPACE_ENTER

namespace GL = OFX::Host::OpenGL;

std::string
OpenGLRendererInfo::key() const
{
    return backend + ':' + std::to_string(id) + ':' + vendorName + ' ' + rendererName;
}

std::string
OpenGLRendererInfo::label() const
{
    return vendorName + ' ' + rendererName + ' ' + glVersionString;
}

namespace OpenGLRenderers {
std::vector<OpenGLRendererInfo>
usable(const std::vector<OpenGLRendererInfo>& listed,
       bool allowSoftware)
{
    std::vector<OpenGLRendererInfo> ret;
    std::map<std::string, std::string> backendOf; // label -> the first backend that lists it
    for (int pass = 0; pass < 2; ++pass) { // the hardware renderers first
        const bool software = (pass == 1);
        if ( software && !allowSoftware ) {
            break;
        }
        for (const OpenGLRendererInfo& r : listed) {
            if (r.software != software) {
                continue;
            }
            // a duplicate is the same renderer through another backend; two identical GPUs of one backend (two
            // EGL devices with the same name) are two devices
            std::map<std::string, std::string>::const_iterator found = backendOf.find( r.label() );
            if ( (found != backendOf.end()) && (found->second != r.backend) ) {
                continue;
            }
            backendOf.insert( std::make_pair( r.label(), r.backend ) );
            ret.push_back(r);
        }
    }

    return ret;
}

std::string
noUsableRendererReason(const std::vector<OpenGLRendererInfo>& listed,
                       bool allowSoftware)
{
    if ( listed.empty() ) {
        return "no OpenGL renderer was found";
    }
    if ( !allowSoftware && usable(listed, false).empty() && !usable(listed, true).empty() ) {
        // e.g. Mesa's llvmpipe, or Apple's software renderer in a macOS virtual machine, which the viewer may use
        return "the only OpenGL renderers are software renderers, which are slow (set NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1 to "
               "render with them)";
    }

    return "no OpenGL renderer has OpenGL 2.0 with framebuffer objects and float textures";
}

bool
softwareAllowed()
{
    const char* v = std::getenv("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER");

    return v && (std::string(v) == "1");
}

bool
isLlvmpipe(const std::string& renderer)
{
    return renderer.find("llvmpipe") != std::string::npos;
}

std::string
usedLlvmpipe(const std::vector<OpenGLRendererInfo>& listed,
             bool allowSoftware)
{
    for (const OpenGLRendererInfo& r : usable(listed, allowSoftware)) {
        if ( isLlvmpipe(r.rendererName) ) {
            return r.rendererName;
        }
    }
    const bool hardware = std::any_of(listed.begin(), listed.end(), [](const OpenGLRendererInfo& r) { return !r.software; });
    if (!hardware) {
        for (const OpenGLRendererInfo& r : listed) {
            if ( isLlvmpipe(r.rendererName) ) {
                return r.rendererName;
            }
        }
    }

    return std::string();
}

void
untrapForRenderer(const std::string& renderer)
{
#ifdef DEBUG
    if ( !isLlvmpipe(renderer) || boost_adaptbx::floating_point::trapping_disabled() ) {
        return;
    }
    boost_adaptbx::floating_point::trapping_disabled() = true;
    boost_adaptbx::floating_point::trap_exceptions(false, false, false);
    qWarning( "OpenGL renderer %s (Mesa llvmpipe): floating point exceptions are not trapped (debug build)", renderer.c_str() );
#else
    Q_UNUSED(renderer);
#endif
}
} // namespace OpenGLRenderers

namespace {
OpenGLRendererInfo
toNatron(const GL::RendererInfo& r)
{
    OpenGLRendererInfo ret;
    ret.backend = GL::backendName(r.backend);
    ret.id = r.id;
    ret.vendorName = r.vendor;
    ret.rendererName = r.renderer;
    ret.glVersionString = r.version;
    ret.glslVersionString = r.shadingLanguageVersion;
    ret.maxTextureSize = r.maxTextureSize;
    ret.maxMemBytes = r.videoMemoryBytes;
    ret.software = r.software;

    return ret;
}

} // anon namespace

typedef std::multimap<const GL::Context*, std::pair<const EffectInstance*, EffectInstancePtr> > DeferredMap;
typedef std::multimap<const EffectInstance*, EffectInstancePtr> DetachedMap; // by main instance

// Natron's OpenGL rendering needs OpenGL 2.0 with framebuffer objects and float textures (core in OpenGL 3.0): the
// textures of HostSupport's RenderSession
static const int kRequiredMajor = 2;
static const int kRequiredMinor = 0;

static bool
meetsRenderingRequirements(const GL::Hooks& hooks,
                           GL::Backend backend,
                           const OpenGLRendererInfo& r,
                           std::string* why)
{
    int major = 0, minor = 0;
    if ( (std::sscanf(r.glVersionString.c_str(), "%d.%d", &major, &minor) != 2) ||
         (major < kRequiredMajor) || ( (major == kRequiredMajor) && (minor < kRequiredMinor) ) ) {
        *why = "OpenGL version " + r.glVersionString + ", " + std::to_string(kRequiredMajor) + '.' + std::to_string(kRequiredMinor) + " needed";

        return false;
    }
    if (major >= 3) {
        return true;
    }
    // OpenGL 2.x: the extensions
    std::unique_ptr<GL::Context> context = GL::createContext(hooks, {backend}, r.id);
    if (!context) {
        *why = "no context";

        return false;
    }
    std::string extensions;
    {
        GL::CurrentContext current(*context);
        typedef const unsigned char* (NATRON_GLAPIENTRY *PFNGetString)(unsigned int name);
        PFNGetString getString = reinterpret_cast<PFNGetString>( context->getProcAddress("glGetString") );
        const unsigned int kGLExtensions = 0x1F03; // GL_EXTENSIONS
        context->driverCall([&]() {
            const unsigned char* e = ( current.ok() && getString ) ? getString(kGLExtensions) : nullptr;
            if (e) {
                extensions = reinterpret_cast<const char*>(e);
            }
        });
    }
    const auto has = [&extensions](const char* name) {
        const std::string n = std::string(" ") + name + ' ';

        return ( ' ' + extensions + ' ' ).find(n) != std::string::npos;
    };
    if ( !has("GL_ARB_framebuffer_object") && !has("GL_EXT_framebuffer_object") ) {
        *why = "no framebuffer objects";

        return false;
    }
    if ( !has("GL_ARB_texture_float") ) {
        *why = "no float textures";

        return false;
    }

    return true;
}

struct GPUContextPoolPrivate
{
    GL::Hooks hooks;
    std::vector<OpenGLRendererInfo> renderers;
    std::vector<GL::Backend> rendererBackends; // the backend of each renderer

    mutable std::mutex mutex;
    // protected by mutex
    std::map<int, std::unique_ptr<GL::ContextPool> > pools; // per device (index in renderers)
    std::vector<int> devices;
    int maxContexts = 1;
    // the texture pool of the contexts created from now on (texturePoolBytesPerContext() of maxContexts), read by the
    // pools' factories without the mutex
    std::atomic<unsigned long long> texturePoolBytes{GPUContextPool::texturePoolBytesPerContext(1)};
    std::atomic<unsigned> next{0};
    // the images that the frames in flight keep on each device (addKeptImage()), and their budget for the tests
    std::multimap<int, std::weak_ptr<OFX::Host::ImageEffect::GPUImage> > keptImages;
    std::int64_t keptImagesBudgetForTests = -1;
    // render clones to detach from their context (deferDetach()), kept alive until then
    DeferredMap deferredDetach;
    // render clones detached by a render thread, to destroy on the main thread (destroyDetached())
    DetachedMap detached;
    // the main instances whose detached clones destroyDetached() is destroying (once per clone), with the thread
    // that destroys them: destroyDetached() calls nest on a thread (the event loop of a dialog that a clone's
    // destructor opens). destroyedCond is notified when it is done (detachDeferredClonesOf() waits for it).
    std::multimap<const EffectInstance*, std::thread::id> destroying;
    std::condition_variable destroyedCond;
    // held while deferred clones are detached, so that their main instance outlives the detach. Never held while a
    // clone is destroyed: its destructor locks it (detachDeferredClonesOf())
    std::mutex detachMutex;

    /// GPUContextPool::keptImageFits(), without the trim. withPendingDeletion: with the textures that wait for their deletion
    bool keptImageFits(int device, std::size_t bytes, bool withPendingDeletion) const;

    GL::ContextPool* pool(int device)
    {
        std::lock_guard<std::mutex> k(mutex);
        std::map<int, std::unique_ptr<GL::ContextPool> >::iterator found = pools.find(device);

        return (found == pools.end()) ? nullptr : found->second.get();
    }
};

GPUContextPool::GPUContextPool()
    : _imp( new GPUContextPoolPrivate() )
{
    _imp->hooks.log = [](OFX::Host::LogLevel level, const std::string& message) {
        logGPUMessage(GPUApi::OpenGL, level, message);
    };
#ifdef DEBUG
    // the render threads trap floating-point exceptions in debug builds; drivers raise them (e.g. Mesa's
    // llvmpipe while it creates a context)
    _imp->hooks.driverCall = [](const std::function<void()>& call) {
        boost_adaptbx::floating_point::no_exception_trapping noTrap;
        call();
    };
#endif
    // Hooks::getProcAddress stays the backend's loader: glad's loader is for the viewer's contexts (Qt's)
    _imp->hooks.acceptSoftware = OpenGLRenderers::softwareAllowed();
}

GPUContextPool::~GPUContextPool()
{
    clear();
}

const GL::Hooks&
GPUContextPool::hooks() const
{
    return _imp->hooks;
}

GL::Hooks
GPUContextPool::contextHooks() const
{
    GL::Hooks hooks = _imp->hooks;
    hooks.bufferPoolBytes = _imp->texturePoolBytes.load();

    return hooks;
}

unsigned long long
GPUContextPool::texturePoolBytesPerContext(int maxContextsPerDevice)
{
    return kTexturePoolBytesPerDevice / static_cast<unsigned long long>( std::max(maxContextsPerDevice, 1) );
}

std::vector<GL::ContextPool*>
GPUContextPool::pools() const
{
    std::vector<GL::ContextPool*> ret;
    std::lock_guard<std::mutex> k(_imp->mutex);
    for (std::map<int, std::unique_ptr<GL::ContextPool> >::const_iterator it = _imp->pools.begin(); it != _imp->pools.end(); ++it) {
        ret.push_back( it->second.get() );
    }

    return ret;
}

bool
GPUContextPool::trimTexturePools()
{
    // (without the mutex: driver calls)
    bool trimmed = false;
    for (GL::ContextPool* pool : pools()) {
        if ( pool->trimTexturePools() ) {
            trimmed = true;
        }
    }

    return trimmed;
}

bool
GPUContextPool::trimUnclaimedTexturePools()
{
    const std::vector<GL::ContextPool*> devicePools = pools();
    if ( devicePools.empty() ) {
        return false;
    }
    // (without the mutex: driver calls) On a new thread, which has no current context of any API (see the header)
    bool trimmed = false;
    try {
        std::thread trim([&devicePools, &trimmed]() {
            for (GL::ContextPool* pool : devicePools) {
                try {
                    if ( pool->trimUnclaimedTexturePools() ) {
                        trimmed = true;
                    }
                } catch (const std::exception& e) {
                    logGPUMessage(GPUApi::OpenGL, OFX::Host::LogLevel::Warning, std::string("the trim of the idle textures failed: ") + e.what());
                } catch (...) {
                    logGPUMessage(GPUApi::OpenGL, OFX::Host::LogLevel::Warning, "the trim of the idle textures failed");
                }
            }
        });
        trim.join();
    } catch (const std::system_error& e) {
        // no thread (no resources, e.g. under memory pressure): each context deletes its idle textures when it is next
        // current (no context is made current on this thread, which may have one of Qt's)
        logGPUMessage(GPUApi::OpenGL, OFX::Host::LogLevel::Warning,
                      std::string("the idle textures are deleted later: no thread for their trim (") + e.what() + ")");

        return trimTexturePools();
    }

    return trimmed;
}

bool
GPUContextPool::probe(std::string* error)
{
    std::vector<OpenGLRendererInfo> listed;
    std::vector<GL::Backend> listedBackends;
    for (const GL::RendererInfo& r : GL::listRenderers(_imp->hooks)) {
        listed.push_back( toNatron(r) );
        listedBackends.push_back(r.backend);
    }
    // At startup, on the main thread, before the viewer's context and the render threads, whose llvmpipe threads would
    // inherit the trapping (the listing's own contexts are made without it: Hooks::driverCall); only if llvmpipe is used
    OpenGLRenderers::untrapForRenderer( OpenGLRenderers::usedLlvmpipe(listed, _imp->hooks.acceptSoftware) );
    _imp->renderers.clear();
    _imp->rendererBackends.clear();
    for (const OpenGLRendererInfo& r : OpenGLRenderers::usable(listed, _imp->hooks.acceptSoftware)) {
        GL::Backend b = GL::Backend::EGLSurfaceless;
        GL::backendFromName(r.backend, b);
        std::string why;
        if ( !meetsRenderingRequirements(_imp->hooks, b, r, &why) ) {
            logGPUMessage( GPUApi::OpenGL, OFX::Host::LogLevel::Warning, r.label() + ": not used for OpenGL rendering (" + why + ")" );
            continue;
        }
        _imp->renderers.push_back(r);
        _imp->rendererBackends.push_back(b);
    }
    if ( _imp->renderers.empty() ) {
        if (error) {
            *error = OpenGLRenderers::noUsableRendererReason(listed, _imp->hooks.acceptSoftware);
        }

        return false;
    }
    // a context on the default device: the renderers listed may still fail to give one
    const std::unique_ptr<GL::Context> context = GL::createContext(_imp->hooks, {_imp->rendererBackends[0]}, _imp->renderers[0].id, error);

    return context != nullptr;
}

const std::vector<OpenGLRendererInfo>&
GPUContextPool::renderers() const
{
    return _imp->renderers;
}

void
GPUContextPool::setDevices(const std::vector<int>& enabled,
                           int maxContextsPerDevice)
{
    std::lock_guard<std::mutex> k(_imp->mutex);
    _imp->maxContexts = std::max(maxContextsPerDevice, 1);
    _imp->texturePoolBytes = texturePoolBytesPerContext(_imp->maxContexts);
    _imp->devices.clear();
    for (int d : enabled) {
        if ( (d < 0) || ( d >= (int)_imp->renderers.size() ) ) {
            continue;
        }
        _imp->devices.push_back(d);
        std::unique_ptr<GL::ContextPool>& pool = _imp->pools[d];
        if (pool) {
            pool->setMaxContexts(_imp->maxContexts);
        } else {
            const GL::Backend backend = _imp->rendererBackends[d];
            const int id = _imp->renderers[d].id;
            // (the hooks when the context is created: its texture pool is its share of the device's at that time)
            pool = std::make_unique<GL::ContextPool>( [this, backend, id]() {
                return GL::createContext(contextHooks(), {backend}, id);
            }, _imp->maxContexts );
        }
    }
    // the pools of the devices disabled now stay (instances may be attached to their contexts), unused
}

std::vector<int>
GPUContextPool::devices() const
{
    std::lock_guard<std::mutex> k(_imp->mutex);

    return _imp->devices;
}

GL::Context*
GPUContextPool::acquire(const void* key,
                        int* device,
                        bool wait,
                        const std::function<bool()>& abort)
{
    std::vector<int> order; // the devices, from the next one (round-robin)
    {
        std::lock_guard<std::mutex> k(_imp->mutex);
        if ( _imp->devices.empty() ) {
            return nullptr;
        }
        if ( (*device >= 0) && ( std::find(_imp->devices.begin(), _imp->devices.end(), *device) != _imp->devices.end() ) ) {
            // the frame's device
            order.push_back(*device);
        } else {
            const std::size_t n = _imp->devices.size();
            const std::size_t first = _imp->next++ % n;
            for (std::size_t i = 0; i < n; ++i) {
                order.push_back( _imp->devices[(first + i) % n] );
            }
        }
    }
    // one device per frame tree: preferably one with a free context, the frames spread across the devices
    for (int d : order) {
        GL::ContextPool* pool = _imp->pool(d);
        GL::Context* context = pool ? pool->tryAcquire(key) : nullptr;
        if (context) {
            *device = d;

            return context;
        }
    }
    if (!wait) {
        return nullptr;
    }
    GL::ContextPool* pool = _imp->pool( order.front() );
    GL::Context* context = pool ? pool->acquire(key, abort) : nullptr;
    if (context) {
        *device = order.front();
    }

    return context;
}

GL::Context*
GPUContextPool::acquireContext(const void* key,
                               int device,
                               const GL::Context* context,
                               const std::function<bool()>& abort)
{
    GL::ContextPool* pool = _imp->pool(device);

    return pool ? pool->acquireContext(key, *context, abort) : nullptr;
}

void
GPUContextPool::addKeptImage(int device,
                             const OFX::Host::ImageEffect::GPUImagePtr& image)
{
    std::lock_guard<std::mutex> k(_imp->mutex);
    for (auto it = _imp->keptImages.begin(); it != _imp->keptImages.end(); ) {
        it = it->second.expired() ? _imp->keptImages.erase(it) : std::next(it);
    }
    _imp->keptImages.emplace(device, image);
}

bool
GPUContextPool::keptImageFits(int device,
                              std::size_t bytes)
{
    if ( _imp->keptImageFits(device, bytes, true) ) {
        return true;
    }
    // The textures of the images that an aborted frame dropped stay until their context is next current: now, on the
    // contexts that no render uses, rather than wait for a render that may take another one
    if ( !_imp->keptImageFits(device, bytes, false) ) {
        return false; // the images in use take the room: the trim would only free textures that the next renders need
    }
    trimUnclaimedTexturePools();

    return _imp->keptImageFits(device, bytes, true);
}

std::size_t
GPUContextPool::pendingDeletionBytes(int device) const
{
    std::size_t ret = 0;
    for (int d : devices()) {
        GL::ContextPool* const pool = ( (device >= 0) && (d != device) ) ? nullptr : _imp->pool(d);
        ret += pool ? pool->pendingDeletionBytes() : 0;
    }

    return ret;
}

bool
GPUContextPoolPrivate::keptImageFits(int device,
                                     std::size_t bytes,
                                     bool withPendingDeletion) const
{
    // declared first: the last references to images, if their frames dropped theirs meanwhile, go without the mutex
    std::vector<OFX::Host::ImageEffect::GPUImagePtr> images;
    std::lock_guard<std::mutex> k(mutex);
    for (int d : devices) {
        if ( (device >= 0) && (d != device) ) {
            continue;
        }
        const std::int64_t memory = renderers[d].maxMemBytes;
        const std::int64_t budget = (keptImagesBudgetForTests >= 0) ? keptImagesBudgetForTests :
                                    (memory > 0) ? memory / 4 : std::int64_t(1) << 30;
        // with the textures of the images that are gone, until they are deleted
        const auto pool = pools.find(d);
        std::size_t used = bytes + ( withPendingDeletion && (pool != pools.end()) ? pool->second->pendingDeletionBytes() : 0 );
        const auto range = keptImages.equal_range(d);
        for (auto it = range.first; it != range.second; ++it) {
            images.push_back( it->second.lock() );
            if ( images.back() && images.back()->available() ) {
                used += images.back()->bytes();
            }
        }
        if (used > (std::size_t)budget) {
            return false;
        }
    }

    return true;
}

void
GPUContextPool::setKeptImagesBudgetForTests(std::int64_t bytes)
{
    std::lock_guard<std::mutex> k(_imp->mutex);
    _imp->keptImagesBudgetForTests = bytes;
}

int
GPUContextPool::maxTextureSize(int device) const
{
    std::lock_guard<std::mutex> k(_imp->mutex);
    const std::vector<OpenGLRendererInfo>& r = _imp->renderers;
    int ret = 0;
    const auto consider = [&r, &ret](int d) {
        if ( (d >= 0) && ( d < (int)r.size() ) && ( (ret == 0) || (r[d].maxTextureSize < ret) ) ) {
            ret = r[d].maxTextureSize;
        }
    };
    if (device >= 0) {
        consider(device);
    } else {
        for (int d : _imp->devices) {
            consider(d);
        }
    }

    return ret;
}

void
GPUContextPool::wake()
{
    std::lock_guard<std::mutex> k(_imp->mutex);
    for (std::map<int, std::unique_ptr<GL::ContextPool> >::iterator it = _imp->pools.begin(); it != _imp->pools.end(); ++it) {
        it->second->wake();
    }
}

int
GPUContextPool::maxContexts() const
{
    std::lock_guard<std::mutex> k(_imp->mutex);

    return _imp->maxContexts * (int)_imp->devices.size();
}

void
GPUContextPool::deferDetach(const EffectInstance* mainInstance,
                            const EffectInstancePtr& instance)
{
    const GL::Context* context = instance->getAttachedOpenGLContext();
    if (!context) {
        return; // nothing to detach: destroyed with the last reference
    }
    std::lock_guard<std::mutex> k(_imp->mutex);
    _imp->deferredDetach.insert( std::make_pair( context, std::make_pair(mainInstance, instance) ) );
}

void
GPUContextPool::detachDeferredClonesOf(const EffectInstance* mainInstance)
{
    // without the GIL: a render thread may hold detachMutex while it detaches, and that may need the GIL
    PythonGILUnlocker gilUnlocker;
    MainThreadOpenGLGuard mainThreadContext;
    // declared before the locks: the clones are destroyed after they are released (their destructors call the
    // plug-in, CP.22), but still before their main instance (they share its parameters, #1801)
    std::vector<EffectInstancePtr> toDetach, detached;
    {
        std::lock_guard<std::mutex> detaching(_imp->detachMutex);
        {
            std::lock_guard<std::mutex> k(_imp->mutex);
            for (DeferredMap::iterator it = _imp->deferredDetach.begin(); it != _imp->deferredDetach.end(); ) {
                if (it->second.first == mainInstance) {
                    toDetach.push_back( std::move(it->second.second) );
                    it = _imp->deferredDetach.erase(it);
                } else {
                    ++it;
                }
            }
            std::pair<DetachedMap::iterator, DetachedMap::iterator> range = _imp->detached.equal_range(mainInstance);
            for (DetachedMap::iterator it = range.first; it != range.second; ++it) {
                detached.push_back( std::move(it->second) );
            }
            _imp->detached.erase(range.first, range.second);
        }
        for (const EffectInstancePtr& instance : toDetach) {
            instance->dettachAllOpenGLContexts();
        }
    }
    {
        // the clones of this instance that destroyDetached() took before are destroyed first: this instance may be
        // destroyed on another thread (its last reference dropped there before destroyDetached() could keep it), and
        // they share its parameters (#1801). Not those that this thread destroys: it would wait for itself (#2133).
        std::unique_lock<std::mutex> k(_imp->mutex);
        const std::thread::id self = std::this_thread::get_id();
        _imp->destroyedCond.wait( k, [this, mainInstance, self]() {
            std::pair<std::multimap<const EffectInstance*, std::thread::id>::const_iterator,
                      std::multimap<const EffectInstance*, std::thread::id>::const_iterator> range = _imp->destroying.equal_range(mainInstance);

            return std::find_if( range.first, range.second, [self](const std::pair<const EffectInstance* const, std::thread::id>& d) {
                return d.second != self;
            } ) == range.second;
        } );
    }
    // all destroyed here, without a lock (their destructors call the plug-in, CP.22)
}

void
GPUContextPool::detachDeferred(const GL::Context* context) noexcept
{
    // noexcept: the detach errors are logged below; a std::bad_alloc of the vector or of the map (or a failed
    // mutex lock) terminates, which is accepted, rather than leaking the caller's lease (E.12)
    PythonGILUnlocker gilUnlocker;
    std::lock_guard<std::mutex> detaching(_imp->detachMutex);
    std::vector<std::pair<const EffectInstance*, EffectInstancePtr> > instances;
    {
        std::lock_guard<std::mutex> k(_imp->mutex);
        std::pair<DeferredMap::iterator, DeferredMap::iterator> range = _imp->deferredDetach.equal_range(context);
        for (DeferredMap::iterator it = range.first; it != range.second; ++it) {
            instances.push_back( std::move(it->second) );
        }
        _imp->deferredDetach.erase(range.first, range.second);
    }
    if ( instances.empty() ) {
        return;
    }
    for (const std::pair<const EffectInstance*, EffectInstancePtr>& instance : instances) {
        try {
            // on this render thread, which holds no context: kOfxActionOpenGLContextDetached on the leased context
            instance.second->dettachAllOpenGLContexts();
        } catch (const std::exception& e) {
            logGPUMessage( GPUApi::OpenGL, OFX::Host::LogLevel::Error, std::string("detaching a render clone: ") + e.what() );
        } catch (...) {
            logGPUMessage( GPUApi::OpenGL, OFX::Host::LogLevel::Error, "detaching a render clone failed" );
        }
    }
    // destroyed on the main thread, which destroys the effects (kOfxActionDestroyInstance): moved, so that this
    // thread holds no reference once they are in the map, even if a destroyDetached() posted earlier runs now
    {
        std::lock_guard<std::mutex> k(_imp->mutex);
        for (std::pair<const EffectInstance*, EffectInstancePtr>& instance : instances) {
            _imp->detached.emplace( instance.first, std::move(instance.second) );
        }
    }
    postDestroyDetached();
}

void
GPUContextPool::postDestroyDetached()
{
    if (qApp) {
        QMetaObject::invokeMethod( qApp, []() {
            if ( appPTR && appPTR->getGPUContextPool() ) {
                appPTR->getGPUContextPool()->destroyDetached();
            }
        }, Qt::QueuedConnection );
    }
}

bool
GPUContextPool::destroyLater(EffectInstance* effect) noexcept
{
    // (the main thread processes the posted destroyDetached(): without an application, now)
    if (!qApp) {
        return false;
    }
    QThread* const mainThread = qApp->thread();
    QThread* const thisThread = QThread::currentThread();
    if ( (thisThread == mainThread) && !OpenGLFrameLease::thisThreadHasAContext() ) {
        return false;
    }
    // The events posted to it (queued signals, the changes of a parameter set by another thread: KnobHolder::endChanges())
    // would reach it after its node is gone: they are removed now, as its destructor would (QObject::~QObject()).
    QCoreApplication::removePostedEvents(effect);
    // A render clone made on a render thread belongs to it (QObject::thread()), which may have ended when the main
    // thread destroys it: it belongs to the main thread from now on (moveToThread() only works from the thread it
    // belongs to).
    if (effect->thread() == thisThread) {
        effect->moveToThread(mainThread);
    }
    // by its main instance, if it is a clone, which destroyDetached() keeps until its clones are destroyed
    const EffectInstance* const key = effect->getMainInstance() ? effect->getMainInstance() : effect;
    bool kept = false;
    {
        // Under the lock: the new owner writes the effect's weak reference, which destroyDetached() reads for the main
        // instances of the clones (CP.2)
        std::lock_guard<std::mutex> k(_imp->mutex);
        try {
            DetachedMap::iterator it = _imp->detached.emplace( key, EffectInstancePtr() );
            try {
                // A new owner (shared_from_this() works again: its weak reference had expired, but the references that
                // expired stay so), with this deleter too: a reference revived through shared_from_this() may drop on
                // a render thread again. If its control block can't be allocated, the constructor calls the deleter,
                // which then leaves effect to the caller (it may not be destroyed under this lock).
                bool ownerFailed = false;
                EffectInstancePtr owner( effect, EffectDeleter{&ownerFailed} );
                std::get_deleter<EffectDeleter>(owner)->ownerFailed = nullptr;
                it->second = std::move(owner);
                kept = true;
            } catch (...) {
                _imp->detached.erase(it);
            }
        } catch (...) {
            // (std::bad_alloc) destroyed now by the caller, with the log of a failed detach
        }
    }
    if (kept) {
        try {
            postDestroyDetached();
        } catch (...) {
            // the next destroyDetached() destroys it, at the latest the one of ~AppManager()
        }
    }

    return kept;
}

void
GPUContextPool::EffectDeleter::operator()(EffectInstance* effect) const noexcept
{
    if (ownerFailed) {
        // the owner of destroyLater() could not be made: it destroys effect
        *ownerFailed = true;

        return;
    }
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;

    if ( !pool || !pool->destroyLater(effect) ) {
        delete effect;
    }
}

bool
GPUContextPool::destroyDetached()
{
    // declared first, destroyed last: the main instances, kept until their clones are destroyed (they share its
    // parameters, #1801), even if their last reference drops meanwhile (on this thread, e.g. their node deleted in a
    // dialog that a clone's destructor opens, or on another one, #2133)
    std::vector<EffectInstancePtr> mainInstancesKept;
    DetachedMap detached;
    const std::thread::id self = std::this_thread::get_id();
    std::vector<std::multimap<const EffectInstance*, std::thread::id>::iterator> destroying;
    {
        std::lock_guard<std::mutex> k(_imp->mutex);
        // Not the effects of a main instance whose clones an outer call on this thread (in a dialog that a clone's
        // destructor opens) is destroying: that instance (given to destroyLater() since) must outlive them. That
        // outer call posts the next call once it is done; this one doesn't (in the dialog's event loop, a posted call
        // would find them again and post again, without end).
        for (DetachedMap::iterator it = _imp->detached.begin(); it != _imp->detached.end(); ) {
            if ( _imp->destroying.count(it->first) ) {
                ++it;
            } else {
                detached.insert( _imp->detached.extract(it++) );
            }
        }
        for (DetachedMap::iterator it = detached.begin(); it != detached.end(); it = detached.upper_bound(it->first)) {
            // alive: a main instance whose destructor runs takes its clones from the map (detachDeferredClonesOf())
            // before it is freed, under this lock, and destroyLater() gives it a new owner under this lock. If its
            // destructor runs already (no reference left), it waits for them below.
            EffectInstancePtr mainInstance = const_cast<EffectInstance*>(it->first)->weak_from_this().lock();
            if (mainInstance) {
                mainInstancesKept.push_back( std::move(mainInstance) );
            }
        }
        for (const DetachedMap::value_type& clone : detached) {
            destroying.push_back( _imp->destroying.emplace(clone.first, self) );
        }
    }
    // destroyed here, on the main thread, without a lock (their destructors call the plug-in, CP.22)
    detached.clear();
    bool left = false;
    {
        std::lock_guard<std::mutex> k(_imp->mutex);
        // only the entries of this call (std::multimap: its iterators stay valid)
        for (std::multimap<const EffectInstance*, std::thread::id>::iterator it : destroying) {
            _imp->destroying.erase(it);
        }
        // the effects that nested calls left (or that arrived meanwhile, which have their own post)
        left = !_imp->detached.empty();
    }
    _imp->destroyedCond.notify_all();
    if ( left && !destroying.empty() ) {
        postDestroyDetached();
    }

    return left;
}

void
GPUContextPool::release(const void* key,
                        int device)
{
    GL::ContextPool* pool = _imp->pool(device);
    assert(pool);
    if (pool) {
        pool->release(key);
    }
}

void
GPUContextPool::clear()
{
    std::map<int, std::unique_ptr<GL::ContextPool> > pools;
    DeferredMap deferred;
    DetachedMap detached;
    {
        std::lock_guard<std::mutex> k(_imp->mutex);
        pools.swap(_imp->pools);
        deferred.swap(_imp->deferredDetach);
        detached.swap(_imp->detached);
        _imp->devices.clear();
    }
    // every effect, destroyed before (at exit), destroyed its deferred render clones first (detachDeferredClonesOf()),
    // and ~AppManager() destroyed the detached ones before the plug-ins were unloaded (destroyDetached())
    assert( deferred.empty() && detached.empty() );
    deferred.clear();
    detached.clear();
#ifdef DEBUG
    // the contexts are destroyed after the event loop, where main() traps floating-point exceptions
    boost_adaptbx::floating_point::no_exception_trapping noTrap;
#endif
    pools.clear();
}

thread_local OpenGLFrameLease* OpenGLFrameLease::tCurrent = nullptr;
thread_local OpenGLActionContext::Held OpenGLActionContext::tHeld;

OpenGLFrameLease::OpenGLFrameLease(bool needed,
                                   bool isFrameRender,
                                   const AbortableRenderInfoPtr& abortInfo,
                                   double time)
    : _abortInfo(abortInfo)
    , _owner( std::this_thread::get_id() )
    , _previous(tCurrent)
    , _time(time)
{
    static std::atomic<int> renders{0};
    _renderID = ++renders;
    _wanted = needed && appPTR && appPTR->getGPUContextPool() && appPTR->getCurrentSettings()->isOpenGLRenderingEnabled();
    _chains = _wanted && appPTR->getCurrentSettings()->isGPURenderChainingEnabled();
    // Only the render of a frame by a render thread may wait for a context in its OpenGL actions: never the main
    // thread (the render args of actions, of a preview, of a project load), and never a frame render nested in another
    // one of this thread (in an action of an outer render)
    const bool mainThread = qApp && ( QThread::currentThread() == qApp->thread() );
    _mayWait = _wanted && isFrameRender && !_previous && !mainThread;
    if (_previous) {
        // nested: the outer frame's device
        _device = _previous->_device;
    }
    tCurrent = this; // last: no thread-local state if the constructor throws
}

OpenGLFrameLease::~OpenGLFrameLease()
{
    assert(tCurrent == this);
    tCurrent = _previous;
    if (_hasTransfers) {
        logGPUTransfersTotal(GPUApi::OpenGL, _time, _transfers, _renderID);
    }
    if (_previous) {
        // the outer frame keeps the device that this one chose
        _previous->_device = _device;
        _previous->_usedContext = _previous->_usedContext || _usedContext;

        return;
    }
    // The render clones waiting to be detached from a context of the frame's device (GPUContextPool::deferDetach()):
    // at the end of a top-level frame render of a render thread (one that may wait, never the main thread, which
    // deferred them) that rendered with OpenGL, this thread holds no context nor render lock, so it takes a free one
    // and detaches them (their Detached action runs here, CP.21). The others wait for the next frame.
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;
    if ( _mayWait && _usedContext && pool && !OpenGLActionContext::tHeld.context && !EffectInstance::isRenderLockHeldByThisThread() ) {
        int device = _device;
        GL::Context* context = pool->acquire(this, &device, false);
        if (context) {
            // (macOS: the OpenGL calls of the Detached actions autorelease objects on this thread)
            const GPUAutoreleasePool autoreleasePool;
            pool->detachDeferred(context);
            pool->release(this, device);
        }
    }
}

bool
OpenGLFrameLease::mayUseOpenGLOnThisThread() const
{
    // the frame's thread only, and never in a parallel work, which may run on it (a tile of QtConcurrent): the
    // threads that render a frame's tiles never take a context, nor make it current on two threads (#1927)
    return _wanted && (std::this_thread::get_id() == _owner) && !OpenGLParallelWork::isRunning();
}

int
OpenGLFrameLease::maxTextureSize() const
{
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;

    return pool ? pool->maxTextureSize(_device) : 0;
}

OpenGLActionContext::OpenGLActionContext(const OpenGLFrameLease& lease)
{
    if ( !lease.mayUseOpenGLOnThisThread() ) {
        return;
    }
    if (tHeld.count > 0) {
        // an action nested in an OpenGL action of this thread (or in a frame render nested in one): its context
        ++tHeld.count;
        _counted = true;

        return;
    }
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;
    if (!pool) {
        return;
    }
    int device = lease._device;
    GL::Context* context = nullptr;
    if (lease._mayWait) {
        // after the action's render locks: the thread waits with them held, and no context (the threads that hold one
        // wait for nothing, so they release it). Without the GIL: the renders that hold the contexts may need it (a
        // Python expression).
        PythonGILUnlocker gilUnlocker;
        AbortableRenderInfoWPtr weakAbort = lease._abortInfo;
        const auto aborted = [weakAbort]() {
            AbortableRenderInfoPtr a = weakAbort.lock();

            // As EffectInstance::aborted(): a render that can't be aborted goes on when its viewer aborts its renders (the other
            // viewers' renders during a playback, Gui::renderViewersAndRefreshKnobsAfterTimelineTimeChange()), so it waits
            return a && a->canAbort() && a->isAborted();
        };
        if (lease._chainContext) {
            // The images that this frame keeps are on that context. The thread holds no context here, and the thread that
            // holds this one waits for nothing, as above: this wait is no longer than the OpenGL actions of the other
            // frames that use it
            context = pool->acquireContext(&lease, device, lease._chainContext, aborted);
            if ( !context && !aborted() ) {
                // destroyed since: no image is left on it
                lease._chainContext = nullptr;
            }
        }
        if (!context && !lease._chainContext) {
            context = pool->acquire(&lease, &device, true, aborted);
        }
    } else {
        context = pool->acquire(&lease, &device, false);
    }
    if (!context) {
        return;
    }
    lease._device = device;
    lease._usedContext = true;
    tHeld.context = context;
    tHeld.device = device;
    tHeld.key = &lease;
    tHeld.count = 1;
    _counted = true;
}

OpenGLActionContext::~OpenGLActionContext()
{
    if (!_counted) {
        return;
    }
    assert(tHeld.count > 0);
    if (--tHeld.count == 0) {
        const int device = tHeld.device;
        const void* key = tHeld.key;
        tHeld = Held();
        appPTR->getGPUContextPool()->release(key, device);
    }
}

bool
OpenGLFrameLease::keptImageFits(std::size_t bytes) const
{
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;

    return pool && pool->keptImageFits(_device, bytes);
}

void
OpenGLFrameLease::imageKept(const OFX::Host::ImageEffect::GPUImagePtr& image) const
{
    assert( image && GL::contextOf(*image) && (GL::contextOf(*image) == contextOfThisThread()) );
    _chainContext = GL::contextOf(*image);
    appPTR->getGPUContextPool()->addKeptImage(_device, image);
}

void
OpenGLFrameLease::addTransfers(const OFX::Host::ImageEffect::GPUTransferCounts& counts) const
{
    _hasTransfers = true;
    _transfers.uploads += counts.uploads;
    _transfers.readbacks += counts.readbacks;
    _transfers.reused += counts.reused;
    _transfers.kept += counts.kept;
    _transfers.copies += counts.copies;
}

void
OpenGLFrameLease::ensureRAM(const ImagePtr& image)
{
    if ( !image || image->isRAMValid() ) {
        return;
    }
    const EffectInstancePtr producer = image->getGPUProducer();
    const RectI bounds = image->getBounds();
    const Image::GPUImagePtr gpuImage = image->getGPUImage();
    std::string why = "no context";
    bool ok = false;
    if (tCurrent) {
        // The context that this thread holds in an OpenGL action, also in a parallel work that runs on it (a function of
        // multiThread(), OfxHost.cpp), which may not take a context; else the one of the images of the frame
        std::optional<OpenGLActionContext> action;
        GL::Context* context = contextOfThisThread();
        if (!context) {
            action.emplace(*tCurrent);
            context = action->context();
        }
        if ( context && gpuImage && (GL::contextOf(*gpuImage) == context) ) {
            try {
                image->allocateRAM();
            } catch (const std::bad_alloc&) {
                // as a failed read-back: the callers render again without the GPU
                qDebug() << "OpenGL read-back: no memory for the image";
                throw OpenGLTextureAllocationError();
            }
            GL::CurrentContext current(*context);
            if ( current.ok() ) {
                const OfxRectI r = { bounds.x1, bounds.y1, bounds.x2, bounds.y2 };
                OfxImage ram( image, OfxImageCommon::eAccessWrite, bounds, Transform::Matrix3x3Ptr(), 0,
                              gpuImage->components(), image->getComponentsCount(), image->getPixelAspectRatio() );
                ok = GL::readBack(current, *gpuImage, ram, r, &why);
            }
            if (!ok) {
                image->releaseRAM();
            }
        }
    }
    const std::string name = producer ? producer->getNode()->getFullyQualifiedName() : std::string();
    if (!ok) {
        qDebug() << name.c_str() << "OpenGL read-back:" << why.c_str() << "- rendering again";
        throw OpenGLTextureAllocationError();
    }
    OFX::Host::ImageEffect::GPUTransferCounts counts;
    counts.readbacks = 1;
    tCurrent->addTransfers(counts);
    logLateGPUReadback(GPUApi::OpenGL, name, image->getKey().getTime(), tCurrent->_renderID);
    if ( producer && image->mustFixGPUNaNs() ) {
        producer->convertNaNs(image, bounds);
    }
}

thread_local OpenGLFrameLease::NodeRenderScope* OpenGLFrameLease::NodeRenderScope::tCurrent = nullptr;

OpenGLFrameLease::NodeRenderScope::NodeRenderScope()
    : _previous(tCurrent)
{
    tCurrent = this;
}

OpenGLFrameLease::NodeRenderScope::~NodeRenderScope()
{
    assert(tCurrent == this);
    tCurrent = _previous;
}

void
OpenGLFrameLease::setNeededRenderGotNoContext()
{
    // the renders downstream fail too: those that this one is nested in, also across the frame renders nested in their
    // actions. Not the renders that are not nested in it, such as another input of a node downstream, rendered after
    // it: they are not downstream of it.
    for (NodeRenderScope * scope = NodeRenderScope::tCurrent; scope; scope = scope->_previous) {
        scope->_neededRenderGotNoContext = true;
    }
}

bool
OpenGLFrameLease::neededRenderGotNoContext()
{
    // (set on every enclosing scope: the innermost one says it for the node that renders now)
    const NodeRenderScope* scope = NodeRenderScope::tCurrent;

    return scope && scope->_neededRenderGotNoContext;
}

GL::Context*
OpenGLFrameLease::contextOfThisThread()
{
    return OpenGLActionContext::tHeld.context;
}

bool
OpenGLFrameLease::thisThreadHasAContext()
{
    return GL::heldContext() || GL::reservedContext() || contextOfThisThread();
}

bool
OpenGLFrameLease::messageMustBeLogged()
{
    // A dialog from another thread waits for the main thread. On the main thread, a modal dialog runs its event loop,
    // which must not run while this thread has an OpenGL context: in an OpenGL render action on the main thread (e.g.
    // in a render of an action), or while it sends kOfxActionOpenGLContextDetached (detachDeferredClonesOf(), with
    // detachMutex locked, CP.22). What the event loop runs may wait for the render locks of a frame render that waits
    // for that context, with its locks held, or lock detachMutex again (a deadlock: a thread that has a context waits
    // for nothing), and may make another context current (a viewer's), where the host makes the plug-in's context
    // current for the whole action (ofxGPURender.h, "OpenGL Current Context").
    return !qApp || ( QThread::currentThread() != qApp->thread() ) || thisThreadHasAContext();
}

thread_local int OpenGLParallelWork::tDepth = 0;

MainThreadOpenGLGuard::MainThreadOpenGLGuard()
{
    if ( appPTR && qApp && ( QThread::currentThread() == qApp->thread() ) ) {
        _restore = appPTR->saveOpenGLContext();
    }
}

MainThreadOpenGLGuard::~MainThreadOpenGLGuard()
{
    if (_restore) {
        _restore();
    }
}

GPUFrameResources*
OpenGLFrameLease::gpuResourcesForThisThread() const
{
    if ( (std::this_thread::get_id() != _owner) || OpenGLParallelWork::isRunning() ) {
        return nullptr;
    }

    return &_gpuResources;
}

thread_local OpenGLRenderScope* OpenGLRenderScope::tCurrent = nullptr;

OpenGLRenderScope::OpenGLRenderScope(GL::Attachment& attachment,
                                     GL::Context& context)
    : _mainThreadContext()
    , _current(context)
    , _session()
    , _previous(tCurrent)
{
    if ( _current.ok() ) {
        _session.emplace(attachment, _current);
    }
    tCurrent = this;
}

OpenGLRenderScope::~OpenGLRenderScope()
{
    assert(tCurrent == this);
    tCurrent = _previous;
    _session.reset(); // before the CurrentContext
    if ( _outOfMemory && _current.ok() ) {
        // out of OpenGL memory: the idle textures of the context, those that the session just gave back included,
        // deleted now that the context is still current here (after the scope, the frame's lease keeps it, but it
        // is current nowhere), before the CPU render
        _current.context().trimTexturePool();
    }
}

bool
OpenGLRenderScope::ok() const
{
    return _session && _session->ok();
}

OfxStatus
OpenGLRenderScope::status() const
{
    return _session ? _session->status() : kOfxStatFailed;
}

namespace {
// the OpenGL 1.1 functions of Natron's projection setup, from the context (not glad's: those are the viewer's)
typedef unsigned int GLenumT;
typedef void (NATRON_GLAPIENTRY *PFNMatrixMode)(GLenumT mode);
typedef void (NATRON_GLAPIENTRY *PFNLoadIdentity)();
typedef void (NATRON_GLAPIENTRY *PFNOrtho)(double left, double right, double bottom, double top, double zNear, double zFar);
typedef void (NATRON_GLAPIENTRY *PFNFinish)();
typedef void (NATRON_GLAPIENTRY *PFNViewport)(int x, int y, int width, int height);
const GLenumT kGLModelView = 0x1700;  // GL_MODELVIEW
const GLenumT kGLProjection = 0x1701; // GL_PROJECTION
} // anon namespace

void
OpenGLRenderScope::setOutput(OFX::Host::ImageEffect::Image& image,
                             const OfxRectI& renderWindow,
                             bool finishFirst)
{
    assert( ok() );
    GL::Context& context = _session->context();
    // the render target, and the viewport on it
    try {
        _session->setOutput(image, renderWindow);
    } catch (const GL::Texture::TooLarge&) {
        _outOfMemory = true;
        throw;
    } catch (const std::bad_alloc&) {
        // out of OpenGL memory: once more without the context's idle textures (as HostSupport's buffer pools do when a
        // buffer can't be made), if it had some
        if ( !context.trimTexturePool() ) {
            _outOfMemory = true;
            throw;
        }
        try {
            _session->setOutput(image, renderWindow);
        } catch (const std::bad_alloc&) {
            _outOfMemory = true;
            throw;
        }
    }
    PFNMatrixMode matrixMode = reinterpret_cast<PFNMatrixMode>( context.getProcAddress("glMatrixMode") );
    PFNLoadIdentity loadIdentity = reinterpret_cast<PFNLoadIdentity>( context.getProcAddress("glLoadIdentity") );
    PFNOrtho ortho = reinterpret_cast<PFNOrtho>( context.getProcAddress("glOrtho") );
    PFNFinish finish = reinterpret_cast<PFNFinish>( context.getProcAddress("glFinish") );
    context.driverCall([&]() {
        if (finishFirst && finish) {
            // previous asynchronous operations done: some plug-ins need it (Hitfilm Ignite plug-ins)
            finish();
        }
        // The projection of the render window, which third-party plug-ins expect (OFX leaves the matrices to
        // the plug-in; HostSupport sets the framebuffer and the viewport only)
        if (matrixMode && loadIdentity && ortho) {
            matrixMode(kGLProjection);
            loadIdentity();
            ortho(renderWindow.x1, renderWindow.x2, renderWindow.y1, renderWindow.y2, -1, 1);
            matrixMode(kGLModelView);
            loadIdentity();
        }
    });
}

OFX::Host::ImageEffect::Texture*
OpenGLRenderScope::loadTexture(OFX::Host::ImageEffect::ClipInstance& clip,
                               OfxTime time,
                               const char* format,
                               const OfxRectD* region)
{
    assert( ok() && !_fetching );
    struct Fetching
    {
        OpenGLRenderScope& scope;
        Fetching(OpenGLRenderScope& s, const OFX::Host::ImageEffect::ClipInstance& clip)
            : scope(s) { scope._fetching = true; scope._loadingClip = &clip; }
        ~Fetching() { scope._fetching = false; scope._loadingClip = nullptr; }
    } fetching(*this, clip);

    try {
        return _session->loadTexture(clip, time, format, region);
    } catch (const std::bad_alloc&) {
        // kOfxStatErrMemory (out of OpenGL or host memory, or larger than GL_MAX_TEXTURE_SIZE)
        _outOfMemory = true;
        throw;
    }
}

bool
OpenGLRenderScope::gaveTexture(const OFX::Host::ImageEffect::ClipInstance& clip,
                               const ImageKey& key) const
{
    return std::any_of(_gaveTexture.begin(), _gaveTexture.end(), [&](const auto& gave) {
        return gave.first == &clip && gave.second == key;
    });
}

OpenGLRenderScope::Fetch::Fetch(OpenGLRenderScope* scope)
    : _scope( (scope && scope->ok() && !scope->_fetching && (scope == tCurrent)) ? scope : nullptr )
{
    if (_scope) {
        _scope->_fetching = true;
        _scope->_current.suspend();
    }
}

OpenGLRenderScope::Fetch::~Fetch()
{
    if (!_scope) {
        return;
    }
    if ( !_scope->_current.resume() ) {
        _scope->_lost = true;
    } else if ( OFX::Host::OpenGL::Texture* output = _scope->_session->output() ) {
        // A render nested on this thread during the fetch may have used the context: the framebuffer and the
        // viewport of the action again, as RenderSession::loadTexture() does (its other GL state is the plug-in's)
        GL::Context& context = _scope->_session->context();
        PFNViewport viewport = reinterpret_cast<PFNViewport>( context.getProcAddress("glViewport") );
        context.driverCall([&]() {
            output->bindAsRenderTarget();
            if (viewport) {
                const OfxRectI& b = output->bounds();
                viewport(0, 0, b.x2 - b.x1, b.y2 - b.y1);
            }
        });
    }
    _scope->_fetching = false;
}

OpenGLRenderScope*
OpenGLRenderScope::current()
{
    return tCurrent;
}

OpenGLBackend::OpenGLBackend(GPUContextPool* pool)
    : GPUApiBackend(GPUApi::OpenGL)
    , _pool(pool)
{
}

namespace {
std::string
openGLDetails(const OpenGLRendererInfo& r)
{
    const QString maxMemoryString = (r.maxMemBytes <= 0) ? QCoreApplication::translate("Settings", "Unknown") : printAsRAM(r.maxMemBytes);
    const auto tr = [](const char* s) { return QCoreApplication::translate("Settings", s); };
    const QString text = QString::fromUtf8("<p><h2>") +
                         tr("OpenGL Renderer Infos:") +
                         QString::fromUtf8("</h2></p><p><b>") +
                         tr("Vendor:") +
                         QString::fromUtf8("</b> %1</p><p><b>").arg( QString::fromUtf8( r.vendorName.c_str() ) ) +
                         tr("Renderer:") +
                         QString::fromUtf8("</b> %1</p><p><b>").arg( QString::fromUtf8( r.rendererName.c_str() ) ) +
                         tr("OpenGL Version:") +
                         QString::fromUtf8("</b> %1</p><p><b>").arg( QString::fromUtf8( r.glVersionString.c_str() ) ) +
                         tr("GLSL Version:") +
                         QString::fromUtf8("</b> %1</p><p><b>").arg( QString::fromUtf8( r.glslVersionString.c_str() ) ) +
                         tr("Max. Memory:") +
                         QString::fromUtf8("</b> %1</p><p><b>").arg(maxMemoryString) +
                         tr("Max. Texture Size (px):") +
                         QString::fromUtf8("</b> %1</p>").arg(r.maxTextureSize);

    return text.toStdString();
}
} // anon namespace

bool
OpenGLBackend::probe(std::string* why)
{
    const bool ok = _pool->probe(why);
    std::vector<GPUDeviceInfo> devices;
    for (const OpenGLRendererInfo& r : _pool->renderers()) {
        GPUDeviceInfo d;
        d.key = r.key();
        d.label = r.label();
        d.details = openGLDetails(r);
        d.software = r.software;
        d.memBytes = r.maxMemBytes;
        devices.push_back(d);
    }
    setDevices(devices);

    return ok;
}

bool
OpenGLBackend::matchesByFallback(const GPUDeviceInfo& device,
                                 const std::string& key) const
{
    // the same renderer of the backend with another id: "backend:<id>:name"
    const std::size_t c1 = key.find(':');
    const std::size_t c2 = (c1 == std::string::npos) ? std::string::npos : key.find(':', c1 + 1);
    if (c2 != std::string::npos) {
        const std::size_t d1 = device.key.find(':');
        const std::size_t d2 = (d1 == std::string::npos) ? std::string::npos : device.key.find(':', d1 + 1);
        if ( (d2 != std::string::npos) && (device.key.substr(0, d1) == key.substr(0, c1)) &&
             (device.key.substr(d2 + 1) == key.substr(c2 + 1)) ) {
            return true;
        }
    }

    // Natron 2.5's choice: the label of the renderer
    return device.label == key;
}

bool
OpenGLBackend::softwareAllowed() const
{
    return OpenGLRenderers::softwareAllowed();
}

void
OpenGLBackend::trimBufferPools()
{
    if (_pool) {
        _pool->trimUnclaimedTexturePools();
    }
}

void
OpenGLBackend::setEnabledDevices(const std::vector<int>& enabled)
{
    GPUApiBackend::setEnabledDevices(enabled);
    const int maxContexts = (appPTR && appPTR->getCurrentSettings()) ? appPTR->getCurrentSettings()->getMaxOpenGLContexts() : 1;
    _pool->setDevices(enabled, maxContexts);
}

NATRON_NAMESPACE_EXIT
