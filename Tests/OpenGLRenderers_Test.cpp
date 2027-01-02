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

// Functional tests of Natron's OpenGL renderers and contexts on openfx HostSupport (#1984): the choice of renderers
// (software ones refused by default, #2083; the stored devices; a device that is gone), and the contexts of a frame
// render (the lease of the frame; a render on another thread never waits for a context); the textures that the contexts
// keep for later renders (their bound, and the trims of flushResources and of the GPU APIs); the Windows advice of the
// viewer's OpenGL requirements message, which matches what the package contains (#2876).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cfenv>
#include <chrono>
#include <cstdlib>
#include <future>
#include <thread>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxGPURender.h>
#include <ofxhImageEffect.h>
#include <ofxhOpenGLTexture.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppManager.h"
#include "Engine/AppManagerPrivate.h"
#include "Engine/KnobTypes.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Settings.h"
#include "Global/FloatingPointExceptions.h"

#include "TestUtils.h"

#ifdef __NATRON_OSX__
#include <OpenGL/CGLRenderers.h>
#endif

NATRON_NAMESPACE_USING

namespace {
OpenGLRendererInfo
renderer(const std::string& backend,
         int id,
         const std::string& name,
         bool software = false)
{
    OpenGLRendererInfo r;
    r.backend = backend;
    r.id = id;
    r.vendorName = "Vendor";
    r.rendererName = name;
    r.glVersionString = "4.1";
    r.software = software;

    return r;
}

// The enabled devices among usable, from the stored keys, as Settings::restoreGPUDevices() chooses the OpenGL ones:
// GPUDevices::enabled() on the devices of OpenGLBackend::probe(), with OpenGLBackend::matchesByFallback() and
// GPUApiBackend::canRender()
std::vector<int>
enabled(const std::vector<OpenGLRendererInfo>& usable,
        const std::vector<std::string>& stored,
        std::vector<std::string>* missing)
{
    const OpenGLBackend backend(nullptr); // (matchesByFallback() doesn't use the pool)
    std::vector<GPUDeviceInfo> devices;
    for (const OpenGLRendererInfo& r : usable) {
        GPUDeviceInfo d;
        d.key = r.key();
        d.label = r.label();
        d.software = r.software;
        devices.push_back(d);
    }

    return GPUDevices::enabled(devices, stored, [&backend](const GPUDeviceInfo& d, const std::string& key) {
        return backend.matchesByFallback(d, key);
    }, missing, [&backend](const GPUDeviceInfo& d) {
        return backend.canRender(d);
    });
}
} // anon namespace

using NatronTest::ScopedEnv;

// The software renderers (llvmpipe, the Apple Software Renderer) are refused unless asked for; the hardware ones come
// first, so that the default device is a GPU.
TEST(OpenGLRenderers, SoftwareRefusedByDefault)
{
    const std::vector<OpenGLRendererInfo> listed = {
        renderer("egl-device", 0, "llvmpipe", true), renderer("egl-device", 1, "GPU")
    };
    std::vector<OpenGLRendererInfo> usable = OpenGLRenderers::usable(listed, false);
    ASSERT_EQ(1u, usable.size());
    EXPECT_EQ("GPU", usable[0].rendererName);

    usable = OpenGLRenderers::usable(listed, true);
    ASSERT_EQ(2u, usable.size());
    EXPECT_EQ("GPU", usable[0].rendererName);
    EXPECT_EQ("llvmpipe", usable[1].rendererName);
}

// Mesa's llvmpipe, by its GL_RENDERER string: debug builds don't trap floating-point exceptions on it, whose threads
// inherit the trapping and whose shaders raise them (#1537); real GPUs and the other software renderers keep it.
TEST(OpenGLRenderers, LlvmpipeIsDetected)
{
    EXPECT_TRUE( OpenGLRenderers::isLlvmpipe("llvmpipe (LLVM 15.0.7, 256 bits)") );
    EXPECT_TRUE( OpenGLRenderers::isLlvmpipe("llvmpipe") );
    EXPECT_FALSE( OpenGLRenderers::isLlvmpipe("NVIDIA GeForce RTX 3080/PCIe/SSE2") );
    EXPECT_FALSE( OpenGLRenderers::isLlvmpipe("AMD Radeon Pro 5500M OpenGL Engine") );
    EXPECT_FALSE( OpenGLRenderers::isLlvmpipe("Apple Software Renderer") );
    EXPECT_FALSE( OpenGLRenderers::isLlvmpipe("softpipe") );
    EXPECT_FALSE( OpenGLRenderers::isLlvmpipe("") );
}

// Only an llvmpipe that Natron uses turns the trapping off: one listed next to a GPU and refused (the software device
// that GLVND's EGL lists on a desktop with a GPU) is not used, and the GPU keeps the trapping
TEST(OpenGLRenderers, OnlyAUsedLlvmpipeIsReported)
{
    OpenGLRendererInfo gpu;
    gpu.backend = "egl-device";
    gpu.id = 0;
    gpu.vendorName = "NVIDIA Corporation";
    gpu.rendererName = "NVIDIA GeForce RTX 3080/PCIe/SSE2";
    OpenGLRendererInfo mesa;
    mesa.backend = "egl-device";
    mesa.id = 1;
    mesa.vendorName = "Mesa";
    mesa.rendererName = "llvmpipe (LLVM 15.0.7, 256 bits)";
    mesa.software = true;
    OpenGLRendererInfo apple;
    apple.backend = "cgl";
    apple.vendorName = "Apple Computer, Inc.";
    apple.rendererName = "Apple Software Renderer";
    apple.software = true;

    // a GPU, and llvmpipe refused: the GPU is used
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({gpu, mesa}, false), std::string() );
    // a GPU, and llvmpipe accepted: llvmpipe may render
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({gpu, mesa}, true), mesa.rendererName );
    // llvmpipe alone, refused or not: no OpenGL rendering when refused, but the viewer's context is llvmpipe
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({mesa}, false), mesa.rendererName );
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({mesa}, true), mesa.rendererName );
    // GPUs only, another software renderer, or nothing listed
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({gpu}, true), std::string() );
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({apple}, true), std::string() );
    EXPECT_EQ( OpenGLRenderers::usedLlvmpipe({}, false), std::string() );
}

// Once llvmpipe turned the trapping off (OpenGLRenderers::untrapForRenderer()), a trapping scope that ends restores no
// trapping, nor does one that starts trap: else the scope of the thread that saw the renderer (initGl()'s
// no_exception_trapping) turned it on again. Another renderer changes nothing. (The trapping itself is Linux's,
// where the machine has it: most aarch64 processors can't trap, and valgrind doesn't emulate it.)
TEST(OpenGLRenderers, LlvmpipeLeavesTheTrappingOff)
{
    using boost_adaptbx::floating_point::exception_trapping;
    using boost_adaptbx::floating_point::is_division_by_zero_trapped;
    using boost_adaptbx::floating_point::trapping_disabled;
    const bool disabledBefore = trapping_disabled();
    trapping_disabled() = false;
#ifdef __linux
    // whether this machine can trap, asked from the C library
    const int trappedBefore = fegetexcept();
    feenableexcept(FE_DIVBYZERO);
    const bool canTrap = (fegetexcept() & FE_DIVBYZERO) != 0;
    fedisableexcept(FE_ALL_EXCEPT);
    feenableexcept(trappedBefore);
#endif
    {
        exception_trapping trap(exception_trapping::division_by_zero);
#ifdef __linux
        EXPECT_EQ( canTrap, is_division_by_zero_trapped() );
#endif
        OpenGLRenderers::untrapForRenderer("NVIDIA GeForce RTX 3080/PCIe/SSE2");
        EXPECT_FALSE( trapping_disabled() );
        {
            boost_adaptbx::floating_point::no_exception_trapping noTrap;
#ifdef DEBUG
            OpenGLRenderers::untrapForRenderer("llvmpipe (LLVM 15.0.7, 256 bits)");
            EXPECT_TRUE( trapping_disabled() );
#else
            trapping_disabled() = true; // what untrapForRenderer() does in a debug build
#endif
        }
        EXPECT_FALSE( is_division_by_zero_trapped() );
        {
            exception_trapping inner(exception_trapping::division_by_zero);
            EXPECT_FALSE( is_division_by_zero_trapped() );
        }
        trapping_disabled() = false; // trap restores the trapping that the test started with
    }
    trapping_disabled() = disabledBefore;
}

// Why no renderer is usable, which the GPU Rendering preferences and the plug-ins that need OpenGL say (#2151): not
// "enable it in the Preferences", whose GPU settings are hidden then, but the reason, with the environment variable
// that accepts a software renderer when there are only such renderers.
TEST(OpenGLRenderers, NoUsableRendererReason)
{
    const std::string::size_type npos = std::string::npos;
    EXPECT_NE( npos, OpenGLRenderers::noUsableRendererReason({}, false).find("no OpenGL renderer was found") );

    const std::vector<OpenGLRendererInfo> software = { renderer("egl-device", 0, "llvmpipe", true) };
    std::string reason = OpenGLRenderers::noUsableRendererReason(software, false);
    EXPECT_NE( npos, reason.find("software renderers") ) << reason;
    EXPECT_NE( npos, reason.find("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1") ) << reason;
    EXPECT_EQ( npos, reason.find("Preferences") ) << reason;

    // accepted, or with a hardware renderer, but they don't meet the requirements
    reason = OpenGLRenderers::noUsableRendererReason(software, true);
    EXPECT_NE( npos, reason.find("framebuffer objects") ) << reason;
    EXPECT_EQ( npos, reason.find("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER") ) << reason;
    reason = OpenGLRenderers::noUsableRendererReason( { renderer("egl-device", 0, "llvmpipe", true), renderer("egl-device", 1, "GPU") }, false );
    EXPECT_NE( npos, reason.find("framebuffer objects") ) << reason;
}

// NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1, and only that value, accepts the software renderers (#2083)
TEST(OpenGLRenderers, AllowSoftwareRendererEnv)
{
    {
        ScopedEnv env("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER", nullptr);
        EXPECT_FALSE( OpenGLRenderers::softwareAllowed() );
    }
    {
        ScopedEnv env("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER", "0");
        EXPECT_FALSE( OpenGLRenderers::softwareAllowed() );
    }
    {
        ScopedEnv env("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER", "1");
        EXPECT_TRUE( OpenGLRenderers::softwareAllowed() );
    }
}

// A renderer that several backends list (e.g. a GPU through an EGL device and through GLX) is listed once, from the
// first backend
TEST(OpenGLRenderers, DuplicatesAcrossBackends)
{
    const std::vector<OpenGLRendererInfo> usable = OpenGLRenderers::usable( {
        renderer("egl-device", 0, "GPU"), renderer("glx", -1, "GPU"), renderer("egl-device", 1, "Other GPU")
    }, false );
    ASSERT_EQ(2u, usable.size());
    EXPECT_EQ("egl-device", usable[0].backend);
    EXPECT_EQ("GPU", usable[0].rendererName);
    EXPECT_EQ("Other GPU", usable[1].rendererName);
}

// Two identical GPUs (two EGL devices with the same name) are two devices: only the duplicates across backends go
TEST(OpenGLRenderers, IdenticalDevicesOfOneBackend)
{
    const std::vector<OpenGLRendererInfo> usable = OpenGLRenderers::usable( {
        renderer("egl-device", 0, "GPU"), renderer("egl-device", 1, "GPU"), renderer("glx", -1, "GPU")
    }, false );
    ASSERT_EQ(2u, usable.size());
    EXPECT_EQ(0, usable[0].id);
    EXPECT_EQ(1, usable[1].id);
    // each stored by its id
    std::vector<std::string> missing;
    EXPECT_EQ( ( std::vector<int>{ 1 } ), enabled(usable, { usable[1].key() }, &missing) );
}

// The devices stored in the Preferences (OpenGLRendererInfo::key()) are enabled again, several at once; without any,
// the default device (the first one)
TEST(OpenGLRenderers, StoredChoiceRestored)
{
    const std::vector<OpenGLRendererInfo> usable = {
        renderer("egl-device", 0, "GPU A"), renderer("egl-device", 1, "GPU B"), renderer("egl-device", 2, "GPU C")
    };
    std::vector<std::string> missing;
    EXPECT_EQ( ( std::vector<int>{ 2, 0 } ), enabled(usable, { usable[2].key(), usable[0].key() }, &missing) );
    EXPECT_TRUE( missing.empty() );
    EXPECT_EQ( ( std::vector<int>{ 0 } ), enabled(usable, {}, &missing) );
    EXPECT_TRUE( missing.empty() );
    // a device whose id changed (the devices in another order) is found by its backend and name
    EXPECT_EQ( ( std::vector<int>{ 1 } ), enabled(usable, { "egl-device:7:Vendor GPU B" }, &missing) );
    EXPECT_TRUE( missing.empty() );
    // Natron 2.5's choice: the label of the renderer
    EXPECT_EQ( ( std::vector<int>{ 2 } ), enabled(usable, { usable[2].label() }, &missing) );
    EXPECT_TRUE( missing.empty() );
}

// A stored device that is gone (another GPU, a driver update) gives the default device, and is reported (Settings
// warns about it)
TEST(OpenGLRenderers, MissingStoredDeviceGivesDefault)
{
    const std::vector<OpenGLRendererInfo> usable = { renderer("cgl", 1, "GPU A"), renderer("cgl", 2, "GPU B") };
    std::vector<std::string> missing;
    EXPECT_EQ( ( std::vector<int>{ 0 } ), enabled(usable, { "cgl:9:Vendor Gone GPU" }, &missing) );
    ASSERT_EQ(1u, missing.size());
    EXPECT_EQ("cgl:9:Vendor Gone GPU", missing[0]);
    // with another stored device that is there: only that one
    missing.clear();
    EXPECT_EQ( ( std::vector<int>{ 1 } ), enabled(usable, { "cgl:9:Vendor Gone GPU", usable[1].key() }, &missing) );
    EXPECT_EQ(1u, missing.size());
    EXPECT_TRUE( enabled( {}, { usable[0].key() }, nullptr ).empty() );
}

// The renderers listed at startup obey the same rule: no software renderer unless NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1
TEST(OpenGLRenderers, ProbedRenderersAreUsable)
{
    if ( !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    const std::vector<OpenGLRendererInfo>& renderers = appPTR->getOpenGLRenderers();
    ASSERT_FALSE( renderers.empty() );
    for (const OpenGLRendererInfo& r : renderers) {
        EXPECT_TRUE( !r.software || OpenGLRenderers::softwareAllowed() ) << r.label();
        EXPECT_GT(r.maxTextureSize, 0) << r.label();
    }
    EXPECT_FALSE( appPTR->getGPUContextPool()->devices().empty() );
}

namespace {
// The devices of the pool for the lifetime of the object, with maxContexts contexts each
class ScopedDevices
{
public:
    explicit ScopedDevices(int maxContexts)
        : _pool( *appPTR->getGPUContextPool() )
        , _devices( _pool.devices() )
        , _max( appPTR->getCurrentSettings()->getMaxOpenGLContexts() )
    {
        _pool.setDevices(_devices, maxContexts);
    }

    ~ScopedDevices()
    {
        _pool.setDevices(_devices, _max);
    }

    ScopedDevices(const ScopedDevices&) = delete;
    ScopedDevices& operator=(const ScopedDevices&) = delete;

private:
    GPUContextPool& _pool;
    std::vector<int> _devices;
    int _max;
};
} // anon namespace

// A frame render holds no context outside its OpenGL actions; an action takes one, an action nested in it (or in a
// frame render nested in it) on the same thread reuses it, and the outermost one gives it back.
TEST(OpenGLRenderers, ContextTakenOnlyDuringTheGLActions)
{
    if ( !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ScopedDevices devices(1);
    GPUContextPool* pool = appPTR->getGPUContextPool();
    const char otherFrame = 0;
    const auto contextIsFree = [pool, &otherFrame]() {
        int device = -1;
        OFX::Host::OpenGL::Context* c = pool->acquire(&otherFrame, &device, false);
        if (c) {
            pool->release(&otherFrame, device);
        }

        return c != nullptr;
    };
    OFX::Host::OpenGL::Context* context = nullptr;
    {
        OpenGLFrameLease frame(true, false, AbortableRenderInfo::create(false, 0));
        EXPECT_TRUE( frame.wanted() );
        EXPECT_TRUE( frame.mayUseOpenGLOnThisThread() );
        EXPECT_EQ( nullptr, OpenGLFrameLease::contextOfThisThread() ) << "before its first OpenGL action";
        EXPECT_TRUE( contextIsFree() );
        {
            OpenGLActionContext action(frame);
            ASSERT_NE( nullptr, action.context() );
            context = action.context();
            EXPECT_EQ( context, OpenGLFrameLease::contextOfThisThread() );
            EXPECT_FALSE( contextIsFree() ) << "the only context is the action's";
            {
                OpenGLActionContext nested(frame);
                EXPECT_EQ( context, nested.context() );
                OpenGLFrameLease nestedFrame(true, false, AbortableRenderInfo::create(false, 0));
                OpenGLActionContext inNestedFrame(nestedFrame);
                EXPECT_EQ( context, inNestedFrame.context() );
            }
            EXPECT_EQ( context, OpenGLFrameLease::contextOfThisThread() ) << "the outer action still holds it";
            // not in a tile or a thread function, even on the frame's thread (#1927)
            const OpenGLParallelWork parallelWork;
            EXPECT_FALSE( frame.mayUseOpenGLOnThisThread() );
            OpenGLActionContext inParallelWork(frame);
            EXPECT_EQ( nullptr, inParallelWork.context() );
        }
        EXPECT_EQ( nullptr, OpenGLFrameLease::contextOfThisThread() ) << "between two OpenGL actions";
        EXPECT_TRUE( contextIsFree() );
        OpenGLActionContext next(frame);
        EXPECT_EQ( context, next.context() ) << "the frame's device";
    }
    EXPECT_TRUE( contextIsFree() );
    // a frame whose tree has no node that renders with OpenGL never takes one
    OpenGLFrameLease cpuFrame(false, false, AbortableRenderInfo::create(false, 0));
    EXPECT_FALSE( cpuFrame.mayUseOpenGLOnThisThread() );
    OpenGLActionContext none(cpuFrame);
    EXPECT_EQ( nullptr, none.context() );
}

// A render on another thread on behalf of a frame (a tile, a thread of the multi-thread suite) takes no context: only
// the frame's thread renders with OpenGL (#1927), so that the result doesn't depend on the free contexts.
TEST(OpenGLRenderers, OtherThreadRendersOnTheCPU)
{
    if ( !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ScopedDevices devices(2); // even with a free context
    OpenGLFrameLease frame(true, false, AbortableRenderInfo::create(false, 0));
    OpenGLActionContext action(frame);
    ASSERT_NE( nullptr, action.context() );
    std::future<bool> f = std::async(std::launch::async, [&frame]() {
        OpenGLActionContext other(frame);

        return frame.mayUseOpenGLOnThisThread() || other.context();
    });
    ASSERT_EQ( std::future_status::ready, f.wait_for( std::chrono::seconds(30) ) );
    EXPECT_FALSE( f.get() );
    EXPECT_TRUE( frame.mayUseOpenGLOnThisThread() );
}

// An OpenGL action that can't wait for a context (the main thread, e.g. the render args of an action or of a project
// load) gets none at once while all the contexts are held; an action of a render thread's frame render waits, and stops
// waiting when its render is aborted (ContextPool's abort callback, woken by AbortableRenderInfo::setAborted())
TEST(OpenGLRenderers, ActionNeverWaitsOnTheMainThreadAndHonoursAbort)
{
    if ( !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ScopedDevices devices(1);
    const AbortableRenderInfoPtr noAbort = AbortableRenderInfo::create(false, 0);
    // the only context, held by an OpenGL action of a frame render on another thread until the test ends
    std::promise<bool> held;
    std::promise<void> done;
    std::shared_future<void> doneFuture = done.get_future().share();
    std::thread holder([&held, doneFuture, noAbort]() {
        OpenGLFrameLease frame(true, false, noAbort);
        OpenGLActionContext action(frame);
        held.set_value(action.context() != nullptr);
        doneFuture.wait();
    });
    struct Join
    {
        std::promise<void>& done;
        std::thread& thread;
        ~Join() { done.set_value(); thread.join(); }
    } join{done, holder};
    ASSERT_TRUE( held.get_future().get() );
    {
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        OpenGLFrameLease mainThread(true, true /*isFrameRender*/, noAbort);
        OpenGLActionContext action(mainThread);
        EXPECT_EQ( nullptr, action.context() );
        EXPECT_LT( std::chrono::steady_clock::now() - start, std::chrono::seconds(5) );
    }
    // a render thread waits, until its render is aborted
    const AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
    std::future<OFX::Host::OpenGL::Context*> f = std::async(std::launch::async, [abortInfo]() {
        OpenGLFrameLease frame(true, true, abortInfo);
        EXPECT_EQ( nullptr, OpenGLFrameLease::contextOfThisThread() ) << "the frame waits for nothing before its action";
        OpenGLActionContext action(frame);

        return action.context();
    });
    EXPECT_EQ( std::future_status::timeout, f.wait_for( std::chrono::milliseconds(200) ) ) << "it didn't wait";
    abortInfo->setAborted();
    if ( f.wait_for( std::chrono::seconds(30) ) != std::future_status::ready ) {
        ADD_FAILURE() << "an aborted frame render still waits for an OpenGL context";
        std::abort(); // the thread can't be stopped
    }
    EXPECT_EQ( nullptr, f.get() );
}

// The contexts of a device share 512 MiB of idle textures (HostSupport's Hooks::bufferPoolBytes per context), and give
// them back to flushResources ("request the host to flush its GPU resources if it holds any", ofxGPURender.h) at once
// when the plug-in's context holds some: kOfxStatOK, so that the plug-in retries its allocation, else
// kOfxStatReplyDefault. The trims of the GPU APIs (GPUApiBackend::trimBufferPools(): Clear All Caches, the
// Preferences, memory pressure) delete at once the idle textures of the contexts that no render is lent and no thread
// holds (HostSupport's ContextPool::trimUnclaimedTexturePools()), on a thread of their own, instances attached or not
// (OpenGLRender.TrimFreesTheIdleTexturesOfAttachedContexts); the other contexts delete them when they are next made
// current. Before, every context waited until it was next made current.
TEST(OpenGLRenderers, TexturePoolSharedByTheContextsAndTrimmed)
{
    if ( !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    namespace GL = OFX::Host::OpenGL;
    const unsigned long long MiB = 1ull << 20;
    EXPECT_EQ( 512 * MiB, GPUContextPool::texturePoolBytesPerContext(1) );
    EXPECT_EQ( 256 * MiB, GPUContextPool::texturePoolBytesPerContext(2) );
    EXPECT_EQ( 64 * MiB, GPUContextPool::texturePoolBytesPerContext(8) );
    EXPECT_EQ( 512 * MiB, GPUContextPool::texturePoolBytesPerContext(0) );
    GPUContextPool* pool = appPTR->getGPUContextPool();
    {
        ScopedDevices devices(4);
        EXPECT_EQ( 128 * MiB, pool->contextHooks().bufferPoolBytes ) << "the contexts created now";
    }
    EXPECT_EQ( GPUContextPool::texturePoolBytesPerContext( appPTR->getCurrentSettings()->getMaxOpenGLContexts() ),
               pool->contextHooks().bufferPoolBytes );

    const OfxImageEffectOpenGLRenderSuiteV1* suite = (const OfxImageEffectOpenGLRenderSuiteV1*)
        OFX::Host::ImageEffect::gImageEffectHost->getHandle()->fetchSuite(OFX::Host::ImageEffect::gImageEffectHost->getHandle()->host,
                                                                         kOfxOpenGLRenderSuite, 1);
    ASSERT_TRUE(suite);
    const char key = 0;
    int device = -1;
    GL::Context* context = pool->acquire(&key, &device, false);
    ASSERT_NE( nullptr, context );
    const OfxRectI bounds = {0, 0, 64, 64};
    // a texture that a render gives back stays idle on its context
    const auto giveBackATexture = [&]() {
        GL::Texture texture(*context, bounds, GL::PixelDepth::Float, GL::Components::RGBA);
    };
    {
        GL::CurrentContext current(*context);
        ASSERT_TRUE( current.ok() );
        giveBackATexture();
        EXPECT_GE(context->texturePoolStats().idle, 1);
    }
    // a trim of the GPU APIs, on a thread without a context
    appPTR->getGPUBackend(GPUApi::OpenGL)->trimBufferPools();
    EXPECT_GE(context->texturePoolStats().idle, 1) << "lent to a render (acquire()): not deleted yet";
    {
        GL::CurrentContext current(*context);
        ASSERT_TRUE( current.ok() );
        EXPECT_EQ(0, context->texturePoolStats().idle) << "deleted when the context is made current";
        EXPECT_EQ(0, context->texturePoolStats().idleBytes);

        // flushResources, from a plug-in whose context is current
        giveBackATexture();
        EXPECT_GE(context->texturePoolStats().idle, 1);
        EXPECT_EQ( kOfxStatOK, suite->flushResources() );
        EXPECT_EQ(0, context->texturePoolStats().idle);
        EXPECT_EQ( kOfxStatReplyDefault, suite->flushResources() ) << "nothing left to release";

        giveBackATexture();
        EXPECT_GE(context->texturePoolStats().idle, 1);
    }
    // a context that no render is lent and no thread holds: deleted by the trim
    pool->release(&key, device);
    appPTR->getGPUBackend(GPUApi::OpenGL)->trimBufferPools();
    EXPECT_EQ(0, context->texturePoolStats().idle) << "the trim deletes the textures of a context that no render is lent and no thread holds";
    EXPECT_EQ(0, context->texturePoolStats().idleBytes);
}

// The choice of Natron 2.5 (chooseOpenGLRenderer, the label of one renderer), read from settings without
// openGLDevices, enables that device
TEST(OpenGLRenderers, Natron25ChoiceRestored)
{
    if ( !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    SettingsPtr settings = appPTR->getCurrentSettings();
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( settings->getKnobByName("chooseOpenGLRenderer") );
    KnobStringPtr devicesKnob = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName("openGLDevices") );
    ASSERT_TRUE(choice);
    ASSERT_TRUE(devicesKnob);
    const std::vector<OpenGLRendererInfo>& renderers = appPTR->getOpenGLRenderers();
    ASSERT_FALSE( renderers.empty() );
    const int savedChoice = choice->getValue();
    const std::string savedDevices = devicesKnob->getValue();
    const std::vector<int> savedPoolDevices = appPTR->getGPUContextPool()->devices();

    // as Settings::restoreKnobsFromSettings() sets it from a 2.5 settings file: the entry whose id is the stored label
    const int last = (int)renderers.size() - 1;
    ASSERT_EQ( renderers[last].label(), choice->getEntries_mt_safe()[last].id );
    choice->setValue(last);
    devicesKnob->setValue("");
    settings->restoreOpenGLDevices();
    EXPECT_EQ( ( std::vector<int>{ last } ), appPTR->getGPUContextPool()->devices() );
    KnobBoolPtr checkbox = std::dynamic_pointer_cast<KnobBool>( settings->getKnobByName( "openGLDevice" + std::to_string(last) ) );
    ASSERT_TRUE(checkbox);
    EXPECT_TRUE( checkbox->getValue() );

    choice->setValue(savedChoice);
    devicesKnob->setValue(savedDevices);
    settings->restoreOpenGLDevices();
    EXPECT_EQ( savedPoolDevices, appPTR->getGPUContextPool()->devices() );
}

#ifdef __NATRON_OSX__
// HostSupport's CGL backend makes a context on Apple's software renderer (on a Mac without a hardware-accelerated
// renderer, e.g. a macOS virtual machine or GitHub's macOS runners, CGL has only that one), flags it software, and
// honours acceptSoftware: the render side of #2128 (the viewer runs on a context of Qt's, #2171). The renderer is
// asked for by its ID, so this runs on any Mac. With the hooks of the renders (GPUContextPool), which accept software
// renderers here only.
TEST(OpenGLRenderers, CGLSoftwareRendererWithoutAcceleratedRenderer)
{
    OFX::Host::OpenGL::Hooks hooks = appPTR->getGPUContextPool()->hooks();
    hooks.acceptSoftware = true;
    std::string error;
    const auto context = OFX::Host::OpenGL::createContext(hooks, {OFX::Host::OpenGL::Backend::CGL}, kCGLRendererGenericFloatID, &error);
    ASSERT_NE(context, nullptr) << error;
    EXPECT_TRUE( context->info().software ) << context->info().renderer;
    // OpenGL 2.0 with VBO and PBO (the requirements of the viewer, AppManagerPrivate::initGl()), as #2152 checked
    {
        OFX::Host::OpenGL::CurrentContext current(*context);
        ASSERT_TRUE( current.ok() );
        typedef const unsigned char* (*GetStringFunction)(unsigned int);
        const GetStringFunction getString = reinterpret_cast<GetStringFunction>( context->getProcAddress("glGetString") );
        ASSERT_NE(getString, nullptr);
        const unsigned int kGLVersion = 0x1F02, kGLExtensions = 0x1F03;
        const char* version = reinterpret_cast<const char*>( getString(kGLVersion) );
        ASSERT_NE(version, nullptr);
        EXPECT_LE( 2, std::atoi(version) ) << "GL_VERSION: " << version;
        const char* extensionsString = reinterpret_cast<const char*>( getString(kGLExtensions) );
        ASSERT_NE(extensionsString, nullptr);
        const std::string extensions = std::string(" ") + extensionsString + ' ';
        EXPECT_NE(extensions.find(" GL_ARB_vertex_buffer_object "), std::string::npos);
        EXPECT_NE(extensions.find(" GL_ARB_pixel_buffer_object "), std::string::npos);
    }
    // refused by default
    hooks.acceptSoftware = false;
    EXPECT_EQ(OFX::Host::OpenGL::createContext(hooks, {OFX::Host::OpenGL::Backend::CGL}, kCGLRendererGenericFloatID), nullptr);
}
#endif // __NATRON_OSX__

namespace {
void
touch(const QString& path)
{
    QFile f(path);
    ASSERT_TRUE( f.open(QIODevice::WriteOnly) ) << path.toStdString();
}

// the text of a file of the source tree, from Tests/data
QString
sourceFile(const char* path)
{
    QFile f( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/../../") + QString::fromUtf8(path) );
    if ( !f.open(QIODevice::ReadOnly) ) {
        return QString();
    }

    return QString::fromUtf8( f.readAll() );
}
} // namespace

// The software-renderer advice names what the Natron folder has (#2876), in the layouts that the packages have:
// build-Windows-installer.sh puts Mesa's DLLs in bin\mesa of the portable tree (osmesa-install's opengl32.dll and
// libgallium_wgl.dll), the portable zip is that tree, and Setup.exe installs all of bin, bin\mesa included, plus its
// uninstaller unins000.exe; its component, whose name the advice quotes, copies the DLLs of bin\mesa to bin.
TEST(OpenGLRenderers, SoftwareOpenGLAdviceMatchesThePackage)
{
    // the packaging facts that the advice relies on
    const QString iss = sourceFile("tools/jenkins/include/natron-setup/Natron.iss");
    ASSERT_FALSE( iss.isEmpty() );
    EXPECT_TRUE( iss.contains( QLatin1String("Source: \"{#Src}\\bin\\*\"; DestDir: \"{app}\\bin\\\"; Components: natron; Flags: ignoreversion recursesubdirs") ) )
            << "Setup.exe no longer installs bin\\mesa with the rest of bin";
    const QRegularExpression componentRe( QLatin1String("Name: \"sgl\"; Description: \"([^\"]*)\"") );
    const QRegularExpressionMatch component = componentRe.match(iss);
    ASSERT_TRUE( component.hasMatch() ) << "no sgl component in Natron.iss";
    const QString componentName = QLatin1Char('"') + component.captured(1) + QLatin1String("\" component");
    const QString installer = sourceFile("tools/jenkins/build-Windows-installer.sh");
    EXPECT_TRUE( installer.contains( QLatin1String("cp \"$mesa_wgl_dir/opengl32.dll\" \"$mesa_wgl_dir/libgallium_wgl.dll\" \"${TMP_PORTABLE_DIR}/bin/mesa/\"") ) )
            << "build-Windows-installer.sh no longer copies osmesa-install's opengl32.dll and libgallium_wgl.dll to bin/mesa";

    // what build-Windows-installer.sh puts there, on x86-64 and ARM64 alike (osmesa-install's Mesa WGL build)
    QStringList mesa;
    mesa << QLatin1String("libgallium_wgl.dll") << QLatin1String("opengl32.dll");
    mesa.sort(Qt::CaseSensitive); // the order of the advice's lists (QDir::Name)
    for (int installed = 0; installed < 2; ++installed) {
        SCOPED_TRACE( installed ? "Setup.exe" : "portable zip" );
        QTemporaryDir tmp;
        ASSERT_TRUE( tmp.isValid() );
        QDir dir( tmp.path() );
        ASSERT_TRUE( dir.mkpath( QLatin1String("bin") ) );
        touch( dir.filePath( QLatin1String("bin/Natron.exe") ) );
        if (installed) {
            touch( dir.filePath( QLatin1String("unins000.exe") ) );
        }

        // bin\mesa missing (e.g. deleted by the user): no renderer, nothing to copy or select
        QString advice = AppManagerPrivate::softwareOpenGLAdvice( tmp.path() );
        EXPECT_TRUE( advice.contains( QLatin1String("no software OpenGL renderer") ) ) << advice.toStdString();
        EXPECT_TRUE( advice.contains( QLatin1String("update the graphics driver") ) ) << advice.toStdString();
        EXPECT_FALSE( advice.contains(componentName) ) << advice.toStdString();
        EXPECT_FALSE( advice.contains( QLatin1String("Package manager") ) ) << advice.toStdString();

        // with Mesa in bin\mesa (its licences go to docs/licenses/mesa-wgl)
        ASSERT_TRUE( dir.mkpath( QLatin1String("bin/mesa") ) );
        for (const QString& dll : mesa) {
            touch( dir.filePath(QLatin1String("bin/mesa/") + dll) );
        }
        touch( dir.filePath( QLatin1String("bin/mesa/README.txt") ) );
        advice = AppManagerPrivate::softwareOpenGLAdvice( tmp.path() );
        // the variable that Natron.exe reads as it starts (OpenGLStartup::choose())
        EXPECT_TRUE( advice.contains( QLatin1String("NATRON_OPENGL to \"software\"") ) ) << advice.toStdString();
        if (installed) {
            EXPECT_TRUE( advice.contains( QLatin1String("Setup.exe again and select the ") + componentName ) ) << advice.toStdString();
        } else {
            EXPECT_TRUE( advice.contains( QLatin1String("copy ") + mesa.join( QLatin1String(", ") ) + QLatin1String(" from the \"bin\\mesa\" folder") ) )
                    << advice.toStdString();
            EXPECT_FALSE( advice.contains(componentName) ) << advice.toStdString();
        }
        EXPECT_FALSE( advice.contains( QLatin1String("README") ) ) << advice.toStdString();

        // opengl32.dll copied alone: name the DLLs that it still needs, and only those
        touch( dir.filePath( QLatin1String("bin/opengl32.dll") ) );
        QStringList needed = mesa;
        needed.removeAll( QLatin1String("opengl32.dll") );
        advice = AppManagerPrivate::softwareOpenGLAdvice( tmp.path() );
        EXPECT_TRUE( advice.contains( QLatin1String("also copy ") + needed.join( QLatin1String(", ") ) + QLatin1String(" from") ) )
                << advice.toStdString();
        EXPECT_FALSE( advice.contains( QLatin1String("already uses") ) ) << advice.toStdString();

        // the whole renderer in bin: it is in use, and the advice says how to go back to the graphics card
        for (const QString& dll : mesa) {
            touch( dir.filePath(QLatin1String("bin/") + dll) );
        }
        advice = AppManagerPrivate::softwareOpenGLAdvice( tmp.path() );
        EXPECT_TRUE( advice.contains( QLatin1String("already uses its software OpenGL renderer") ) ) << advice.toStdString();
        if (installed) {
            EXPECT_TRUE( advice.contains( QLatin1String("Setup.exe again without the ") + componentName ) ) << advice.toStdString();
        } else {
            EXPECT_TRUE( advice.contains( QLatin1String("delete ") + mesa.join( QLatin1String(", ") ) + QLatin1String(" from its \"bin\" folder") ) )
                    << advice.toStdString();
        }
    }
}
