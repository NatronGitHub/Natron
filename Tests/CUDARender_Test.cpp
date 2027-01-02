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

// Functional tests of CUDA renders (Linux and Windows), with net.natron.test.GPUApis, GPUApisNoCPU and
// GPUApisNoCUDAStream (Tests/OfxTestPlugin/NatronTestPluginGPUApis.cpp and NatronTestPluginGPUApisCUDA.cpp), whose
// pixels say which API rendered each node (RGB) and the node upstream of it (alpha): CUDA comes before OpenCL and
// OpenGL; each level (the node's checkbox, its GPU Rendering, the Preferences, the plug-in's switch, the project)
// refuses it; a failed CUDA render renders again without CUDA, or fails if the plug-in can't render on the CPU; the
// render's stream is given only to a plug-in that supports streams, and the nodes of a frame share the stream of the
// frame's device; the device is the one chosen by its UUID, and a UUID that is gone gives the default device; a sticky
// CUDA error disables its device for the session, and the frames then render on the other device; the threads of the
// multi-thread suite have the device's context; CUDA, OpenGL and CPU nodes in one tree; a re-probe that finds or loses
// the devices changes the plug-ins offered (net.natron.test.GPUApisCUDAOnly).
// They run on the tests' fake CUDA driver (Tests/FakeCUDA/NatronFakeCUDA.h), on any Linux or Windows machine, or with
// NATRON_TESTS_CUDA_REAL=1 on the CUDA driver of the machine (skipped without a device; the checks that need the fake
// driver's control are skipped then). macOS has no CUDA: not compiled there.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <new>
#include <string>

#include <gtest/gtest.h>

#include <ofxGPURender.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPURender.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "OfxTestPlugin/NatronTestPluginGPUApis.h"
#include "TestUtils.h"

// (not compiled without CUDA: on macOS, its tests could never run)
#ifdef NATRON_HAVE_CUDA

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include "Engine/GPURenderCUDA.h"
#include "NatronFakeCUDA.h"

NATRON_NAMESPACE_USING

#define kGPUApis "net.natron.test.GPUApis"
#define kGPUApisInChain "net.natron.test.GPUApisInChain"
#define kGPUApisNoCPU "net.natron.test.GPUApisNoCPU"
#define kGPUApisNoCPUTiles "net.natron.test.GPUApisNoCPUTiles"
#define kNatronTestPluginRamp "net.natron.test.Ramp"
#define kGPUApisNoCUDAStream "net.natron.test.GPUApisNoCUDAStream"
#define kGPUApisCUDAOnly "net.natron.test.GPUApisCUDAOnly"
#define kTileFetcher "net.natron.test.TileFetcher"

namespace {
const double kTolerance = 1e-5;

int
counter(const std::string& name)
{
    return NatronTestPlugin::counter(name);
}

bool
connect(const NodePtr& input,
        const NodePtr& output)
{
    return input && output && output->getApp()->getProject()->connectNodes(0, input, output);
}

bool
setBool(const NodePtr& node,
        const char* name,
        bool value)
{
    KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) );
    if (!knob) {
        return false;
    }
    knob->setValue(value);

    return true;
}

// the value of component c at (x, y), NaN outside the image
float
value(const ImagePtr& image,
      int x,
      int y,
      int c)
{
    if ( !image || !image->getBounds().contains(x, y) ) {
        return std::nanf("");
    }
    Image::ReadAccess acc( image.get() );

    return ( (const float*)acc.pixelAt(x, y) )[c];
}

GPUApiBackend*
cudaBackend()
{
    return appPTR->getGPUBackend(GPUApi::CUDA);
}

// the fake driver's control functions (NatronFakeCUDA.h), from the library the plug-in loads too
struct FakeCUDA
{
    void* (*getProcAddress)(const char*) = nullptr;
    void (*reset)() = nullptr;
    void (*setDeviceCount)(int) = nullptr;
    void (*getUuid)(int, unsigned char*) = nullptr;
    void (*setStickyError)(int, int) = nullptr;
    void (*setFailAlloc)(bool) = nullptr;
    NatronFakeCudaStats (*stats)() = nullptr;
    bool ok = false;
};

const FakeCUDA&
fake()
{
    static FakeCUDA f;
    static bool loaded = false;

    if (!loaded) {
        loaded = true;
#if defined(_WIN32)
        void* library = (void*)LoadLibraryA(NATRON_TESTS_FAKE_CUDA_LIBRARY);
        const auto get = [&](const char* name) { return library ? (void*)GetProcAddress( (HMODULE)library, name ) : nullptr; };
#else
        void* library = dlopen(NATRON_TESTS_FAKE_CUDA_LIBRARY, RTLD_NOW | RTLD_LOCAL);
        const auto get = [&](const char* name) { return library ? dlsym(library, name) : nullptr; };
#endif
        f.getProcAddress = (void* (*)(const char*))get("natronFakeCudaGetProcAddress");
        f.reset = (void (*)())get("natronFakeCudaReset");
        f.setDeviceCount = (void (*)(int))get("natronFakeCudaSetDeviceCount");
        f.getUuid = (void (*)(int, unsigned char*))get("natronFakeCudaGetUuid");
        f.setStickyError = (void (*)(int, int))get("natronFakeCudaSetStickyError");
        f.setFailAlloc = (void (*)(bool))get("natronFakeCudaSetFailAlloc");
        f.stats = (NatronFakeCudaStats (*)())get("natronFakeCudaGetStats");
        f.ok = f.getProcAddress && f.reset && f.setDeviceCount && f.getUuid && f.setStickyError && f.setFailAlloc && f.stats;
    }

    return f;
}

// "GPU-xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx", the UUID of fake device d as HostSupport formats it
std::string
fakeUuid(int d)
{
    unsigned char u[16];

    fake().getUuid(d, u);
    char s[64];
    std::snprintf(s, sizeof(s), "GPU-%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);

    return s;
}

// NATRON_TESTS_FAKE_CUDA_AT_STARTUP=1: Tests/wmain.cpp installed the fake driver before the plug-in scan (TestsCUDAFake)
bool
fakeAtStartup()
{
    const char* v = std::getenv("NATRON_TESTS_FAKE_CUDA_AT_STARTUP");

    return v && (std::string(v) == "1");
}

bool
realDriver()
{
    const char* v = std::getenv("NATRON_TESTS_CUDA_REAL");

    return v && (std::string(v) == "1");
}

/**
 * @brief The CUDA backend on the fake driver (2 devices, the first enabled), or with NATRON_TESTS_CUDA_REAL=1 on the
 * machine's driver, for the lifetime of the object; CUDA on and OpenCL and OpenGL off in the Preferences, so that the
 * next API is the CPU. ok() false, and the test skipped, if CUDA can't run. On the fake driver, at the end of the test
 * (after its nodes and images, declared after it, are gone): no bad driver call, and no device memory left, unless
 * the test made a sticky error (setStickyError(): that context's memory can't be freed).
 **/
class CUDAScope
{
public:
    explicit CUDAScope(int fakeDevices = 2)
    {
        // GPUApisNoCPU (CPU "false") is offered once the re-probe below found the devices, whatever the host had at
        // startup (AppManager::refreshOfferedPlugins())
        if ( !NatronTestPlugin::requireTestPlugins({ kGPUApis, kGPUApisNoCUDAStream }) ) {
            return;
        }
        if ( !cudaBackend() ) {
            NatronTest::skip("this build has no CUDA backend");

            return;
        }
        if ( !realDriver() ) {
            if ( !fake().ok ) {
                ADD_FAILURE() << "the fake CUDA driver " NATRON_TESTS_FAKE_CUDA_LIBRARY " can't be loaded";

                return;
            }
            // the plug-in's CUDA render loads the same library (once: every CUDA test of this process uses the fake)
            qputenv("NATRON_TEST_CUDA_LIBRARY", NATRON_TESTS_FAKE_CUDA_LIBRARY);
            fake().reset();
            fake().setDeviceCount(fakeDevices);
            setCUDAProcAddressForTests(fake().getProcAddress);
            _fake = true;
        }
        appPTR->reprobeGPUApi(GPUApi::CUDA);
        if ( !cudaBackend()->hasUsableDevice() ) {
            NatronTest::skip(_fake ? "the fake CUDA driver lists no device" : "no CUDA device (NATRON_TESTS_CUDA_REAL=1)");

            return;
        }
        cudaBackend()->setEnabledDevices({ 0 });
        _prefs.reset(new Prefs);
        _ok = true;
    }

    ~CUDAScope()
    {
        _prefs.reset();
        if (_fake && _ok && !_stickyError) {
            const NatronFakeCudaStats s = fake().stats();
            EXPECT_EQ(0, s.badCalls) << "every driver call had its context, every copy stayed in its allocation";
            EXPECT_EQ(0, s.liveAllocs) << "the sessions freed their device memory";
        }
        if ( _fake && fakeAtStartup() ) {
            // back to the fake driver of the startup (Tests/wmain.cpp), with its two devices, for the other tests
            fake().reset();
            appPTR->reprobeGPUApi(GPUApi::CUDA);
        } else if (_fake) {
            // back to the machine's CUDA driver for the other tests
            setCUDAProcAddressForTests({});
            appPTR->reprobeGPUApi(GPUApi::CUDA);
        }
    }

    CUDAScope(const CUDAScope&) = delete;
    CUDAScope& operator=(const CUDAScope&) = delete;

    bool ok() const { return _ok; }
    /// on the fake driver (its control functions can be used)
    bool isFake() const { return _fake; }
    /// the fake driver's sticky error on device (natronFakeCudaSetStickyError()); no memory check at the end
    void setStickyError(int device,
                        int error)
    {
        _stickyError = true;
        fake().setStickyError(device, error);
    }

private:
    struct Prefs
    {
        NatronTest::ScopedGPURendering cuda{ Settings::eEnableOpenGLEnabled, GPUApi::CUDA };
        NatronTest::ScopedGPURendering openCL{ Settings::eEnableOpenGLDisabled, GPUApi::OpenCL };
        NatronTest::ScopedGPURendering openGL{ Settings::eEnableOpenGLDisabled, GPUApi::OpenGL };
    };

    std::unique_ptr<Prefs> _prefs;
    bool _ok = false;
    bool _fake = false;
    bool _stickyError = false;
};

// The fake driver with a copy that throws std::bad_alloc, as HostSupport's session does when it has no host memory for
// a staging buffer or a new image: the first call of the entry point that a scope names (cuMemsetD8Async: the clear of
// the output; cuMemcpy2DAsync_v2: the upload of an input, the first copy of a render with no other). The calls of both
// are counted, those that don't throw included (the copies: the uploads and the read-backs), so that a test checks that
// the throw came from the copy it meant, and that no output was read back. Declared after the CUDAScope (destroyed
// first), on the fake driver only.
class ThrowingCopyScope
{
public:
    enum class At
    {
        clear, ///< cuMemsetD8Async
        copy   ///< cuMemcpy2DAsync_v2
    };

    explicit ThrowingCopyScope(At at)
    {
        tClears = 0;
        tCopies = 0;
        tThrowAt = static_cast<int>(at);
        setCUDAProcAddressForTests(&procAddress);
        appPTR->reprobeGPUApi(GPUApi::CUDA);
        cudaBackend()->setEnabledDevices({ 0 });
    }

    ~ThrowingCopyScope()
    {
        tThrowAt = -1;
        setCUDAProcAddressForTests(fake().getProcAddress);
        appPTR->reprobeGPUApi(GPUApi::CUDA);
    }

    ThrowingCopyScope(const ThrowingCopyScope&) = delete;
    ThrowingCopyScope& operator=(const ThrowingCopyScope&) = delete;

    /// the calls of cuMemsetD8Async and of cuMemcpy2DAsync_v2, the one that threw included
    static int clears() { return tClears; }
    static int copies() { return tCopies; }

private:
    using Memcpy2DAsync = int (*)(const void*, void*);
    using MemsetD8Async = int (*)(unsigned long long, unsigned char, size_t, void*);

    static void count(std::atomic<int>& calls,
                      At at)
    {
        if ( (++calls == 1) && ( tThrowAt == static_cast<int>(at) ) ) {
            throw std::bad_alloc();
        }
    }

    static int memcpy2DAsync(const void* copy,
                             void* stream)
    {
        count(tCopies, At::copy);

        return reinterpret_cast<Memcpy2DAsync>( fake().getProcAddress("cuMemcpy2DAsync_v2") )(copy, stream);
    }

    static int memsetD8Async(unsigned long long dst,
                             unsigned char value,
                             size_t n,
                             void* stream)
    {
        count(tClears, At::clear);

        return reinterpret_cast<MemsetD8Async>( fake().getProcAddress("cuMemsetD8Async") )(dst, value, n, stream);
    }

    static void* procAddress(const char* name)
    {
        if (std::strcmp(name, "cuMemcpy2DAsync_v2") == 0) {
            return reinterpret_cast<void*>(&memcpy2DAsync);
        }
        if (std::strcmp(name, "cuMemsetD8Async") == 0) {
            return reinterpret_cast<void*>(&memsetD8Async);
        }

        return fake().getProcAddress(name);
    }

    static std::atomic<int> tClears;
    static std::atomic<int> tCopies;
    static std::atomic<int> tThrowAt;
};

std::atomic<int> ThrowingCopyScope::tClears{0};
std::atomic<int> ThrowingCopyScope::tCopies{0};
std::atomic<int> ThrowingCopyScope::tThrowAt{-1};
} // anon namespace

// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest)
class CUDARender
    : public NatronTestPlugin::NoImageLeftTest
{
};

// Every level allows CUDA: the node renders with it, on the enabled device, with the frame's stream; its CUDA
// checkbox, its GPU Rendering, the Preferences, the plug-in's switch and the project's GPU Rendering each refuse it:
// the CPU (OpenCL and OpenGL are off)
TEST_F(CUDARender, LevelsAllowCUDA)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->getKnobByName(kGPUApiOrderKnobName) );

    const int renders = counter("GPUApis.CUDA");
    const int streams = counter("GPUApisCUDA.streamRenders");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.CUDA") - renders );
    EXPECT_EQ( 1, counter("GPUApisCUDA.streamRenders") - streams ) << "the plug-in and the host support streams";
    EXPECT_EQ( 0, counter("GPUApisCUDA.device") ) << "the enabled device's context is current in the action";
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( 1., value(image, 10, 10, 3), kTolerance ) << "no Source";
    if ( cuda.isFake() ) {
        const NatronFakeCudaStats s = fake().stats();
        EXPECT_GE(s.syncs, 1) << "the host waited for the stream before reading the output back";
    }

    // the node's GPU API order, without CUDA
    ASSERT_TRUE( NatronTest::allowGPUApi(node, GPUApi::CUDA, false) );
    image = NatronTestPlugin::renderFrame(node, 2.);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
    // (its own list would replace the two others)
    std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) )->setValue("");

    // the node's GPU Rendering: Disabled
    KnobChoicePtr nodeGPU = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("enableGPURendering") );
    ASSERT_TRUE(nodeGPU);
    nodeGPU->setValue(1);
    image = NatronTestPlugin::renderFrame(node, 3.);
    nodeGPU->setValue(0);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the plug-in's (Preferences > Plug-ins)
    {
        NatronTest::ScopedPluginGPUApi off(kGPUApis, GPUApi::CUDA, false);
        image = NatronTestPlugin::renderFrame(node, 4.);
    }
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the project (Project Settings > GPU Rendering: Disabled)
    KnobChoicePtr project = std::dynamic_pointer_cast<KnobChoice>( node->getApp()->getProject()->getKnobByName("gpuRendering") );
    ASSERT_TRUE(project);
    project->setValue(1);
    image = NatronTestPlugin::renderFrame(node, 5.);
    project->setValue(0);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the Preferences
    {
        NatronTest::ScopedGPURendering off(Settings::eEnableOpenGLDisabled, GPUApi::CUDA);
        image = NatronTestPlugin::renderFrame(node, 6.);
    }
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // and CUDA again
    image = NatronTestPlugin::renderFrame(node, 7.);
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
}

// A node that renders on the GPU only between GPU nodes (GPUOnlyInChain_Test.cpp), with CUDA: between two CUDA nodes, not
// after one only, and on the CPU when the project has no other
TEST_F(CUDARender, OnlyBetweenCUDANodes)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kGPUApisInChain }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr input = nodes.create(kGPUApis);
    NodePtr first = nodes.create(kGPUApisInChain);
    NodePtr second = nodes.create(kGPUApisInChain);
    NodePtr root = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(input, first) && connect(first, second) && connect(second, root) );
    const auto expectRenders = [](const NodePtr& node, int onCUDA, int onCPU) {
        appPTR->clearAllCaches();
        const int cudaRenders = counter("GPUApisInChain.CUDA");
        const int cpuRenders = counter("GPUApisInChain.CPU");
        EXPECT_TRUE( NatronTestPlugin::renderFrame(node, 1.) );
        EXPECT_EQ( onCUDA, counter("GPUApisInChain.CUDA") - cudaRenders );
        EXPECT_EQ( onCPU, counter("GPUApisInChain.CPU") - cpuRenders );
    };
    expectRenders(root, 2, 0);
    expectRenders(second, 0, 2);
    ASSERT_TRUE( NatronTest::allowGPUApi(input, GPUApi::CUDA, false) );
    expectRenders(root, 0, 2);
}

// CUDA comes before OpenCL and OpenGL (the order Metal, CUDA, OpenCL, OpenGL): a plug-in that supports all three
// renders with CUDA, and with the next one available when the node's CUDA checkbox is off
TEST_F(CUDARender, CUDABeforeOpenCLAndOpenGL)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    ASSERT_TRUE( NatronTest::allowGPUApi(node, GPUApi::CUDA, false) );
    image = NatronTestPlugin::renderFrame(node, 2.);
    const GPUApiBackend* cl = appPTR->getGPUBackend(GPUApi::OpenCL);
    const float next = (cl && cl->hasUsableDevice()) ? kNatronTestGPUApisOpenCL
                       : appPTR->getOpenGLRenderers().empty() ? kNatronTestGPUApisCPU : kNatronTestGPUApisOpenGL;
    EXPECT_NEAR( next, value(image, 10, 10, 0), kTolerance ) << "the next API after CUDA";
}

// At startup, a line says which CUDA devices were found, as for the other APIs, or that CUDA isn't available, and why:
// it used to say nothing, whether CUDA was found or not.
TEST_F(CUDARender, StartupSaysWhetherCUDAIsFound)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    const auto probeAtStartup = [] {
        testing::internal::CaptureStderr();
        setGPUStartupLogging(true);
        appPTR->reprobeGPUApi(GPUApi::CUDA);
        setGPUStartupLogging(false);

        return testing::internal::GetCapturedStderr();
    };
    const std::string found = probeAtStartup();
    EXPECT_NE( std::string::npos, found.find("CUDA: ") ) << found;
    EXPECT_NE( std::string::npos, found.find(": found (CUDA driver ") ) << found;
    EXPECT_EQ( std::string::npos, found.find("not available") ) << found;
    if ( cuda.isFake() ) {
        fake().setDeviceCount(0);
        const std::string none = probeAtStartup();
        EXPECT_NE( std::string::npos, none.find("CUDA: not available: no CUDA device\n") ) << none;
        EXPECT_EQ( std::string::npos, none.find("found (") ) << none;
        setCUDAProcAddressForTests([](const char*) -> void* { return nullptr; });
        const std::string noDriver = probeAtStartup();
        EXPECT_NE( std::string::npos, noDriver.find("CUDA: not available: cuInit not found\n") ) << noDriver;
        setCUDAProcAddressForTests(fake().getProcAddress); // (CUDAScope's end probes again)
    }
}

// kOfxStatGPURenderFailed from the CUDA render: the node renders again without CUDA (the CPU); a plug-in that can't
// render on the CPU fails, with a message that says so. With NATRON_GPU_RENDER_LOG=1, a line names the node, the API and
// what renders next.
TEST_F(CUDARender, FailedRenderIsRetriedWithoutCUDA)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ASSERT_TRUE( setBool(node, "failCUDA", true) );
    const int failed = counter("GPUApis.failed.CUDA");
    const int cpu = counter("GPUApis.CPU");
    const NatronTest::ScopedGPURenderLog log;
    testing::internal::CaptureStderr();
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    std::string err = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, err.find("CUDA render failed: " + node->getScriptName_mt_safe() + " frame 1, next: CPU\n") ) << err;
    EXPECT_EQ( std::string::npos, err.find("CUDA render: ") ) << err;
    EXPECT_EQ( 1, counter("GPUApis.failed.CUDA") - failed );
    EXPECT_EQ( 1, counter("GPUApis.CPU") - cpu );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance ) << "rendered again on the CPU";

    if ( !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPU }) ) {
        return;
    }
    NodePtr noCPU = nodes.create(kGPUApisNoCPU);
    ASSERT_TRUE(noCPU);
    ASSERT_TRUE( setBool(noCPU, "failCUDA", true) );
    const int noCPUFailed = counter("GPUApisNoCPU.failed.CUDA");
    // (in the background, the persistent message is printed: Node::setPersistentMessage())
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    image = NatronTestPlugin::renderFrame(noCPU, 1.);
    err = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, err.find("CUDA render failed: " + noCPU->getScriptName_mt_safe() +
                                           " frame 1, next: none (this plug-in cannot render on the CPU)\n") ) << err;
    const std::string out = testing::internal::GetCapturedStdout();
    EXPECT_EQ( 1, counter("GPUApisNoCPU.failed.CUDA") - noCPUFailed );
    // its CPU "false" with OpenGL makes it need OpenGL, which is off: the message says that CUDA failed first
    EXPECT_NE( std::string::npos, out.find("The CUDA render failed. ") ) << out;
    EXPECT_EQ( 0, counter("GPUApisNoCPU.CPU") ) << "kOfxImageEffectPropCPURenderSupported is false";
    EXPECT_FALSE(image) << "the plug-in can't render on the CPU: the render fails";
}

// The device has no memory left (cuMemAlloc returns CUDA_ERROR_OUT_OF_MEMORY): the render renders again without CUDA
// (the CPU), with no message for a plug-in that can render on the CPU, and the device stays enabled (it isn't lost)
TEST_F(CUDARender, AllocationFailureRendersWithoutCUDA)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (it makes the allocation fail)");

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    const int cudaRenders = counter("GPUApis.CUDA");
    const int cpu = counter("GPUApis.CPU");
    fake().setFailAlloc(true);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    fake().setFailAlloc(false);
    ASSERT_TRUE(image);
    EXPECT_EQ( 0, counter("GPUApis.CUDA") - cudaRenders ) << "the session couldn't give the plug-in its output";
    EXPECT_EQ( 1, counter("GPUApis.CPU") - cpu );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance ) << "rendered again on the CPU";
    EXPECT_FALSE( printed.hasPersistentMessage(node) );
    EXPECT_FALSE( cudaBackend()->isDisabled(0) ) << "an allocation failure doesn't disable the device";

    // the next frame renders with CUDA again
    image = NatronTestPlugin::renderFrame(node, 2.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.CUDA") - cudaRenders );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
}

// kOfxImageEffectPropCudaStream "will only be set if the host and plug-in both support CUDA streams": a plug-in that
// doesn't gets none, and waits for its own work; its output is still right
TEST_F(CUDARender, StreamOnlyIfThePluginSupportsStreams)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApisNoCUDAStream);
    ASSERT_TRUE(node);
    const int renders = counter("GPUApisNoCUDAStream.CUDA");
    const int streams = counter("GPUApisCUDA.streamRenders");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_EQ( 1, counter("GPUApisNoCUDAStream.CUDA") - renders );
    EXPECT_EQ( 0, counter("GPUApisCUDA.streamRenders") - streams ) << "no kOfxImageEffectPropCudaStream";
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
}

// CUDA -> CUDA: the images go between the nodes through host memory (the alpha of the second one is the red of the
// first one), and the actions of one frame share its device's stream; a CUDA node rendered during the action of the
// other one (lateFetch: nested) gets a stream of its own, and both are right
TEST_F(CUDARender, NodesOfAFrameShareTheStream)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );
    const int created = cuda.isFake() ? fake().stats().streamsCreated : 0;
    const int renders = counter("GPUApis.CUDA");
    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    EXPECT_EQ( 2, counter("GPUApis.CUDA") - renders );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 3), kTolerance ) << "the upstream node rendered with CUDA";
    if ( cuda.isFake() ) {
        EXPECT_LE(fake().stats().streamsCreated - created, 1) << "one stream for the frame (the device's idle one, or a new one)";
    }

    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    image = NatronTestPlugin::renderFrame(down, 2.);
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 3), kTolerance ) << "the nested CUDA render";
}

// The threads of the multi-thread suite have the render's device current (the plug-in's runtime-API kernels would run
// on device 0 otherwise), here the second device
TEST_F(CUDARender, ThreadFunctionsHaveTheDeviceContext)
{
    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    if ( cuda.isFake() ) {
        cudaBackend()->setEnabledDevices({ 1 });
    }
    const int device = cudaBackend()->enabledDevices().front();
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );
    ASSERT_TRUE( setBool(down, "threadedFetch", true) );
    NatronTestPlugin::setCounter("GPUApisCUDA.fetchThreadDevice", -2);
    NatronTestPlugin::setCounter("GPUApis.fetchOnSpawnedThread", -1);
    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    if (counter("GPUApis.fetchOnSpawnedThread") == 0) {
        NatronTest::skip("the multi-thread suite ran the thread function on the calling thread (one CPU or one thread)");

        return;
    }
    EXPECT_EQ( 1, counter("GPUApis.fetchOnSpawnedThread") ) << "Source fetched on a spawned thread";
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 3), kTolerance ) << "Source, fetched on the thread";
    EXPECT_EQ( device, counter("GPUApisCUDA.device") );
    EXPECT_EQ( device, counter("GPUApisCUDA.fetchThreadDevice") ) << "the thread function's current context";
}

// The devices are stored by UUID: the stored one renders; one that is gone (e.g. the GPU was replaced) gives the
// default device, the first in CUDA's order, with a warning
TEST_F(CUDARender, DeviceChosenByUUID)
{
    CUDAScope cuda(2);
    if ( !cuda.ok() ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (two devices)");

        return;
    }
    const std::vector<GPUDeviceInfo> devices = cudaBackend()->devices();
    ASSERT_EQ( 2u, devices.size() );
    EXPECT_EQ( fakeUuid(0), devices[0].key );
    EXPECT_EQ( fakeUuid(1), devices[1].key );
    std::vector<std::string> missing;
    const GPUDevices::FallbackMatch byFallback = [](const GPUDeviceInfo & d, const std::string & key) {
        return cudaBackend()->matchesByFallback(d, key);
    };
    EXPECT_EQ( std::vector<int> { 1 }, GPUDevices::enabled(devices, { fakeUuid(1) }, byFallback, &missing) );
    EXPECT_TRUE( missing.empty() );
    // a UUID that is gone, and a device of the same name ("Fake CUDA device 1" is listed): no fallback by name
    EXPECT_EQ( std::vector<int> { 0 }, GPUDevices::enabled(devices, { fakeUuid(3) }, byFallback, &missing) );
    EXPECT_EQ( std::vector<std::string> { fakeUuid(3) }, missing );

    // the second device renders
    cudaBackend()->setEnabledDevices({ 1 });
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    EXPECT_EQ( 1, counter("GPUApisCUDA.device") );
}

// The checkbox of a single device is hidden (the device always renders), also after Preferences > Restore Defaults,
// which resets the hidden state of each preference to its default one; with two devices, both checkboxes stay shown
TEST_F(CUDARender, SingleDeviceCheckboxStaysHiddenAfterRestoreDefaults)
{
    CUDAScope cuda(1);
    if ( !cuda.ok() ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (one device)");

        return;
    }
    const SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_FALSE( settings->getSaveSettings() ); // Restore Defaults below changes the settings in memory only
    const KnobIPtr checkbox = settings->getKnobByName("cudaDevice0");
    ASSERT_TRUE( bool(checkbox) );
    EXPECT_TRUE( checkbox->getIsSecret() );
    settings->restoreDefault();
    EXPECT_TRUE( checkbox->getIsSecret() ) << "Restore Defaults showed the checkbox of the single device";
}

TEST_F(CUDARender, TwoDeviceCheckboxesStayShownAfterRestoreDefaults)
{
    CUDAScope cuda(2);
    if ( !cuda.ok() ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (two devices)");

        return;
    }
    const SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_FALSE( settings->getSaveSettings() ); // Restore Defaults below changes the settings in memory only
    const KnobIPtr checkboxes[] = { settings->getKnobByName("cudaDevice0"), settings->getKnobByName("cudaDevice1") };
    for (const KnobIPtr& k : checkboxes) {
        ASSERT_TRUE( bool(k) );
        EXPECT_FALSE( k->getIsSecret() ) << k->getName();
    }
    settings->restoreDefault();
    for (const KnobIPtr& k : checkboxes) {
        EXPECT_FALSE( k->getIsSecret() ) << k->getName() << " hidden by Restore Defaults";
    }
}

// A sticky CUDA error (CUDA_ERROR_ILLEGAL_ADDRESS from a kernel) breaks the device's context for the process: the
// render that got it renders again on the CPU, the device is disabled for the session, and the next frames render with
// CUDA on the other enabled device
TEST_F(CUDARender, StickyErrorDisablesTheDevice)
{
    CUDAScope cuda(2);
    if ( !cuda.ok() ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (it makes the error)");

        return;
    }
    cudaBackend()->setEnabledDevices({ 0, 1 });
    cuda.setStickyError(0, 700); // CUDA_ERROR_ILLEGAL_ADDRESS, at the next synchronization of device 0's work
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    int cpuFrames = 0;
    for (int t = 1; t <= 6; ++t) {
        ImagePtr image = NatronTestPlugin::renderFrame(node, t);
        ASSERT_TRUE(image) << "frame " << t;
        const float v = value(image, 10, 10, 0);
        if (std::fabs(v - kNatronTestGPUApisCPU) < kTolerance) {
            ++cpuFrames;
        } else {
            EXPECT_NEAR(kNatronTestGPUApisCUDA, v, kTolerance) << "frame " << t;
        }
    }
    EXPECT_EQ(1, cpuFrames) << "the render that got the error, rendered again on the CPU";
    EXPECT_TRUE( cudaBackend()->isDisabled(0) );
    EXPECT_FALSE( cudaBackend()->isDisabled(1) );
    EXPECT_EQ( 1, counter("GPUApisCUDA.device") ) << "the last frames on the other device";
}

// CUDA -> OpenGL -> CPU in one tree: each node renders with its API, and the images go between them through host
// memory (each node's alpha is the red of the one upstream)
TEST_F(CUDARender, MixedTreeWithOpenGLAndCPU)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    NodePtr cudaNode = nodes.create(kGPUApis);
    NodePtr glNode = nodes.create(kGPUApis);
    NodePtr cpuNode = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(cudaNode, glNode) );
    ASSERT_TRUE( connect(glNode, cpuNode) );
    ASSERT_TRUE( NatronTest::allowGPUApi(glNode, GPUApi::CUDA, false) );
    ASSERT_TRUE( NatronTest::allowGPUApi(cpuNode, GPUApi::CUDA, false) );
    ASSERT_TRUE( NatronTest::allowGPUApi(cpuNode, GPUApi::OpenGL, false) );
    ImagePtr gl = NatronTestPlugin::renderFrame(glNode, 1.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(gl, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(gl, 10, 10, 3), kTolerance ) << "from the CUDA node";
    ImagePtr image = NatronTestPlugin::renderFrame(cpuNode, 2.);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 3), kTolerance ) << "from the OpenGL node";
}

// A plug-in that can't render on the CPU (GPUApisNoCPU) renders with CUDA on the frame's thread only: upstream of an
// effect rendered in tiles (TileFetcher, which fetches Source in its action), the tiles render on that thread, and
// fetched by a thread function of the multi-thread suite in a CUDA action (threadedFetch, lateFetch), the thread
// function runs on that thread. On the tile threads and the spawned threads it failed with "needs CUDA rendering,
// which is disabled or not available" (the frame wanted no OpenGL: these plug-ins were not looked for).
TEST_F(CUDARender, NoCPUPluginUnderTilesAndThreadFunctions)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPU }) ||
         !NatronTestPlugin::requireTestPlugins({ kTileFetcher, kNatronTestPluginGenerator }) ) {
        return;
    }
    // the generator's RoD is the project format, which the windows rendered below fit in, whatever the tests before
    // this one left; destroyed last, the scope resets the project after the nodes
    NatronTest::ProjectResetScope resetProject;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    project->setAutoSetProjectFormatEnabled(true); // setOrAddProjectFormat() only changes a format that may be auto-set
    project->setOrAddProjectFormat( Format(0, 0, 1024, 512, "CUDARender", 1.) );
    Format format;
    project->getProjectDefaultFormat(&format);
    ASSERT_TRUE( (format.width() == 1024) && (format.height() == 512) ) << format.width() << "x" << format.height();
    {
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr noCPU = nodes.create(kGPUApisNoCPU);
        NodePtr tiles = nodes.create(kTileFetcher);
        ASSERT_TRUE( connect(generator, noCPU) );
        ASSERT_TRUE( connect(noCPU, tiles) );
        // the middle first, cached: the rest are several rectangles, which would be tiles rendered in parallel
        ASSERT_TRUE( setBool(tiles, "forceCaching", true) );
        NatronTest::ScopedMemoryPressure noEviction(eMemoryPressureLevelNormal);
        ASSERT_TRUE( noEviction.isValid() );
        appPTR->waitForCacheThreads();
        const RectI middle(400, 200, 600, 300);
        ASSERT_TRUE( NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &middle) );
        NatronTestPlugin::setCounter("TileFetcher.threads", 0);
        const int renders = counter("TileFetcher.renders");
        const int cpu = counter("GPUApisNoCPU.CPU");
        const RectI window(0, 0, 1024, 512);
        ImagePtr image = NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &window);
        ASSERT_TRUE(image) << "the render failed";
        EXPECT_LE( 2, counter("TileFetcher.renders") - renders ) << "not several tiles";
        EXPECT_EQ( 1, counter("TileFetcher.threads") ) << "the tiles were rendered on several threads";
        EXPECT_EQ( 0, counter("GPUApisNoCPU.CPU") - cpu );
        EXPECT_FALSE( printed.hasPersistentMessage(noCPU) );
        EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 20, 0), kTolerance );
        EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 1000, 500, 1), kTolerance );
    }

    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApisNoCPU);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );
    ASSERT_TRUE( setBool(down, "threadedFetch", true) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    NatronTestPlugin::setCounter("GPUApis.fetchOnSpawnedThread", -1);
    const int fetchFailed = counter("GPUApis.fetchFailed");
    const int cudaRenders = counter("GPUApisNoCPU.CUDA");
    ImagePtr image = NatronTestPlugin::renderFrame(down, 2.);
    ASSERT_TRUE(image) << "the render failed";
    EXPECT_EQ( 0, counter("GPUApis.fetchOnSpawnedThread") ) << "the thread function ran on a spawned thread";
    EXPECT_EQ( 0, counter("GPUApis.fetchFailed") - fetchFailed );
    EXPECT_EQ( 1, counter("GPUApisNoCPU.CUDA") - cudaRenders );
    EXPECT_FALSE( printed.hasPersistentMessage(up) );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 3), kTolerance ) << "Source, rendered with CUDA";
}

// The padded rows of a CPU image, uploaded in place: the Ramp is rendered whole (cached), then a plug-in that supports
// tiles renders a window of it and fetches Source with that window as its region (fetchWindow). Natron gives it that
// part of the cached ramp, whose row bytes (kOfxImagePropRowBytes) are a row of the whole ramp, larger than a row of
// the window, and the CUDA upload reads those rows in place, with the row bytes as the host pitch. The output's alpha
// is Source's red, x / 512 at the pixel centre: with a wrong pitch, most rows of the window above the first one would
// get the red of other columns (the sampled rows are not among those that land on the same columns).
TEST_F(CUDARender, PaddedInputRowsAreUploadedInPlace)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPUTiles, kNatronTestPluginRamp }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr ramp = nodes.create(kNatronTestPluginRamp);
    NodePtr gpu = nodes.create(kGPUApisNoCPUTiles);
    ASSERT_TRUE( connect(ramp, gpu) );
    ASSERT_TRUE( setBool(gpu, "fetchWindow", true) );
    ASSERT_TRUE( NatronTestPlugin::renderFrame(ramp, 1.) ) << "the render of the whole ramp failed";
    const RectI window(100, 50, 300, 150);
    ImagePtr image = NatronTestPlugin::renderFrame(gpu, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(image) << "the render failed";
    const int pixels[][2] = {
        { 100, 50 }, { 299, 51 }, { 150, 100 }, { 211, 120 }, { 100, 149 }, { 299, 149 },
    };
    for (const int (&p)[2] : pixels) {
        EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, p[0], p[1], 0), kTolerance )
                << "(" << p[0] << ", " << p[1] << ")";
        EXPECT_NEAR( (p[0] + 0.5) / 512., value(image, p[0], p[1], 3), kTolerance )
                << "(" << p[0] << ", " << p[1] << ") alpha, the input's red";
    }
}

// The pixels of the render window that the plug-in doesn't write are 0 in every channel: HostSupport clears the
// output on the device (cuMemsetD8Async) instead of uploading Natron's output image
// (https://github.com/NatronGitHub/openfx/pull/635). The plug-in writes only the left half of the window
// (leftHalfOnly). With the fake driver, the clear ran on the device.
TEST_F(CUDARender, UnwrittenOutputPixelsAreZero)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPUTiles, kNatronTestPluginRamp }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr ramp = nodes.create(kNatronTestPluginRamp);
    NodePtr gpu = nodes.create(kGPUApisNoCPUTiles);
    ASSERT_TRUE( connect(ramp, gpu) ) << "Source gives the plug-in its region of definition";
    ASSERT_TRUE( setBool(gpu, "leftHalfOnly", true) );
    const int clears = cuda.isFake() ? fake().stats().clears : 0;
    const RectI window(100, 50, 300, 150);
    ImagePtr image = NatronTestPlugin::renderFrame(gpu, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(image) << "the render failed";
    const int written[][2] = { { 100, 50 }, { 150, 100 }, { 199, 149 } };
    for (const int (&p)[2] : written) {
        EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, p[0], p[1], 0), kTolerance )
                << "(" << p[0] << ", " << p[1] << ")";
    }
    const int unwritten[][2] = { { 200, 50 }, { 250, 100 }, { 299, 149 } };
    for (const int (&p)[2] : unwritten) {
        for (int c = 0; c < 4; ++c) {
            EXPECT_EQ( 0.f, value(image, p[0], p[1], c) ) << "(" << p[0] << ", " << p[1] << ") channel " << c;
        }
    }
    if ( cuda.isFake() ) {
        EXPECT_LE( clears + 1, fake().stats().clears ) << "the output was cleared on the device";
    }
}

// The host doesn't offer a plug-in that can't render on the CPU and shares no GPU API with it ("A host SHOULD NOT offer
// a plug-in that sets this property to "false" if none of these GPU APIs is supported by both the host (on its
// descriptor) and the plug-in", ofxGPURender.h): a re-probe that changes the host's CUDA properties changes the
// plug-ins offered (#2688). GPUApisCUDAOnly (CPU "false", CUDA only) is offered while the host has a CUDA device: a
// device found later offers it again, and when the last one is gone, its node stays, disabled (it passes its input
// through, #2800), but no new node is made. In Tests the scan ran without CUDA (unless the machine has a device), so
// the re-probe of CUDAScope offers it; in TestsCUDAFake the scan had the fake devices. OpenGL "needed" (GLDrawNeeded)
// follows the host's OpenGL, which a CUDA re-probe doesn't change.
TEST_F(CUDARender, ReprobeChangesThePluginsOffered)
{
    Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(kGPUApisCUDAOnly), -1, -1, false);
    ASSERT_TRUE(plugin) << "registered, offered or not";
    const auto hostHasCUDA = [] {
        return NatronTestPlugin::hostSupportsAnyGPUApi({ kOfxImageEffectPropCudaRenderSupported });
    };
    const bool openGL = NatronTestPlugin::hostSupportsAnyGPUApi({ kOfxImageEffectPropOpenGLRenderSupported });
    const bool glNeededOffered = NatronTest::isPluginAvailable("net.natron.test.GLDrawNeeded");
    EXPECT_EQ( hostHasCUDA(), plugin->isOffered() ) << "at startup";

    CUDAScope cuda;
    if ( !cuda.ok() ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver, whose devices the test removes");

        return;
    }
    EXPECT_TRUE( hostHasCUDA() );
    EXPECT_TRUE( plugin->isOffered() ) << "the re-probe found the devices";
    EXPECT_TRUE( plugin->getIsUserCreatable() ) << "listed in the plug-in menus";
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApisCUDAOnly);
    ASSERT_TRUE(node);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance );

    // the last device is gone
    appPTR->clearErrorLog_mt_safe();
    fake().setDeviceCount(0);
    EXPECT_FALSE( appPTR->reprobeGPUApi(GPUApi::CUDA) );
    EXPECT_FALSE( hostHasCUDA() );
    EXPECT_FALSE( plugin->isOffered() );
    EXPECT_FALSE( plugin->getIsUserCreatable() ) << "no longer in the plug-in menus";
    EXPECT_NE( std::string::npos, NatronTest::notOfferedReason(*plugin).find("none of its GPU APIs") ) << NatronTest::notOfferedReason(*plugin);
    {
        std::list<LogEntry> entries;
        appPTR->getErrorLog_mt_safe(&entries);
        bool logged = false;
        for (const LogEntry& e : entries) {
            logged = logged || ( e.message.contains( QString::fromUtf8(kGPUApisCUDAOnly) ) && e.message.contains( QString::fromUtf8("no longer offered") ) );
        }
        EXPECT_TRUE(logged) << "the error log says so";
    }
    testing::internal::CaptureStderr();
    EXPECT_FALSE( NatronTest::createNode(kGPUApisCUDAOnly) ) << "no new node";
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, err.find("none of its GPU APIs") ) << err;
    EXPECT_TRUE( node->isActivated() ) << "its node stays";
    // disabled by the re-probe (Node::refreshPluginAvailability(), #2800), with the reason as its message
    EXPECT_TRUE( node->isPluginUnavailable() );
    EXPECT_TRUE( node->isNodeDisabled() );
    {
        QString message;
        int type = 0;
        node->getPersistentMessage(&message, &type, false);
        EXPECT_EQ( (int)eMessageTypeError, type );
        EXPECT_TRUE( message.startsWith( QString::fromUtf8("This node is disabled, and passes its input through: ") ) )
            << message.toStdString();
        EXPECT_TRUE( message.contains( QString::fromUtf8("it can't render on the CPU, and it needs CUDA,") ) )
            << message.toStdString();
    }
    testing::internal::CaptureStdout();
    image = NatronTestPlugin::renderFrame(node, 2.);
    const std::string renderOutput = testing::internal::GetCapturedStdout();
    EXPECT_FALSE(image) << "disabled, with no input: it outputs nothing";
    EXPECT_EQ( std::string::npos, renderOutput.find("cannot render on the CPU") ) << "no render, no error: " << renderOutput;
    EXPECT_TRUE( NatronTest::isPluginAvailable(kGPUApis) ) << "a plug-in that renders on the CPU stays offered";
    EXPECT_EQ( openGL, NatronTest::isPluginAvailable("net.natron.test.GLDrawNeeded") ) << "OpenGL \"needed\"";
    EXPECT_EQ( glNeededOffered, NatronTest::isPluginAvailable("net.natron.test.GLDrawNeeded") );

    // a device is found again
    fake().setDeviceCount(2);
    EXPECT_TRUE( appPTR->reprobeGPUApi(GPUApi::CUDA) );
    cudaBackend()->setEnabledDevices({ 0 });
    EXPECT_TRUE( plugin->isOffered() );
    EXPECT_TRUE( plugin->getIsUserCreatable() );
    EXPECT_TRUE( NatronTest::notOfferedReason(*plugin).empty() );
    EXPECT_FALSE( node->isPluginUnavailable() ) << "enabled again";
    EXPECT_FALSE( node->isNodeDisabled() );
    EXPECT_FALSE( node->hasPersistentMessage() );
    NodePtr again = nodes.create(kGPUApisCUDAOnly);
    EXPECT_TRUE(again) << "offered again";
    image = NatronTestPlugin::renderFrame(node, 3.);
    EXPECT_NEAR( kNatronTestGPUApisCUDA, value(image, 10, 10, 0), kTolerance ) << "the node that stayed renders with CUDA again";
    EXPECT_EQ( glNeededOffered, NatronTest::isPluginAvailable("net.natron.test.GLDrawNeeded") );
}

namespace {
/// A render of GPUApis on the Ramp, with ThrowingCopyScope(at): rendered again on the CPU (its value, and the Ramp's red
/// in alpha), and no OfxImage of the render left (NoImageLeftTest checks it at the end of the test too). With
/// threadedFetch, the plug-in fetches the Ramp on a thread of the multi-thread suite (skipped if that runs on the calling
/// thread).
void
expectRenderedAgainOnTheCPU(ThrowingCopyScope::At at,
                            bool ignoreFetchFailure,
                            bool threadedFetch = false)
{
    const int liveImages = OfxImageCommon::liveCount();
    {
        ThrowingCopyScope throwing(at);
        NatronTest::NodeScope nodes;
        NodePtr ramp = nodes.create(kNatronTestPluginRamp);
        NodePtr node = nodes.create(kGPUApis);
        ASSERT_TRUE( connect(ramp, node) );
        ASSERT_TRUE( setBool(node, "ignoreFetchFailure", ignoreFetchFailure) );
        ASSERT_TRUE( setBool(node, "threadedFetch", threadedFetch) );
        const int cpu = counter("GPUApis.CPU");
        const int cuda = counter("GPUApis.CUDA");
        NatronTestPlugin::setCounter("GPUApis.fetchOnSpawnedThread", -1);
        ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
        if ( threadedFetch && (counter("GPUApis.fetchOnSpawnedThread") == 0) ) {
            NatronTest::skip("the multi-thread suite ran the thread function on the calling thread (one CPU or one thread)");

            return;
        }
        if (at == ThrowingCopyScope::At::clear) {
            EXPECT_EQ( 1, ThrowingCopyScope::clears() ) << "the output's clear threw";
            EXPECT_EQ( 0, counter("GPUApis.CUDA") - cuda ) << "no CUDA render action without an output";
        } else {
            EXPECT_EQ( 1, ThrowingCopyScope::copies() ) << "the input's upload threw";
            EXPECT_LE( 1, ThrowingCopyScope::clears() ) << "the output's clear, before the upload, succeeded";
            EXPECT_EQ( 1, counter("GPUApis.CUDA") - cuda ) << "the CUDA render action, which fetched the input";
        }
        ASSERT_TRUE(image) << "the render failed";
        EXPECT_EQ( 1, counter("GPUApis.CPU") - cpu );
        EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance ) << "rendered again on the CPU";
        EXPECT_NEAR( 10.5 / 512., value(image, 10, 10, 3), kTolerance ) << "alpha, the input's red";
    }
    EXPECT_EQ( liveImages, OfxImageCommon::liveCount() ) << "an OfxImage of the render is left";
}
} // anon namespace

// The clear of the output on the device throws std::bad_alloc (no host memory for a staging buffer or a new image):
// the render renders again on the CPU, and the session keeps the reference to the host's output image, which
// HostSupport's session refers to, until it ends (GPURenderSession::setOutputKept()); it was neither kept nor released,
// and its OfxImage pinned the image for good (#2676)
TEST_F(CUDARender, ThrownOutputClearLeavesNoImage)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginRamp }) ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (its copies throw)");

        return;
    }
    expectRenderedAgainOnTheCPU(ThrowingCopyScope::At::clear, false);
}

// The upload of an input to the device throws std::bad_alloc: the plug-in's fetch fails (kOfxStatErrMemory), the render
// renders again on the CPU, and the host's reference to the input image is released (OfxClipInstance); it was not, and
// its OfxImage pinned the image for good (#2676)
TEST_F(CUDARender, ThrownInputUploadLeavesNoImage)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginRamp }) ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (its copies throw)");

        return;
    }
    expectRenderedAgainOnTheCPU(ThrowingCopyScope::At::copy, false);
}

// The same, with a plug-in that ignores the failed fetch and renders without the input (kOfxStatOK): the session failed
// (GPURenderSession::setInputFailed()), so that render is not accepted and the CPU renders again with the input, as
// OpenGL does after a failed texture (inputFailed())
TEST_F(CUDARender, ThrownInputUploadFailsTheRender)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginRamp }) ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (its copies throw)");

        return;
    }
    expectRenderedAgainOnTheCPU(ThrowingCopyScope::At::copy, true);
}

// The same, with the input fetched on a thread of the multi-thread suite (threadedFetch): the session's flag, which that
// thread sets, fails the render (the thread's render args are a copy of the action thread's, which the action never
// reads). A std::bad_alloc from the render of the input upstream is handled the same way
// (OfxClipInstance::getImagePlaneInternal()), but no test can make one there: a failed upstream render returns no image,
// and the one hook that throws, the refused wait of #1998, is for OpenGL renders only.
TEST_F(CUDARender, ThrownInputUploadOnASpawnedThreadFailsTheRender)
{
    CUDAScope cuda;
    if ( !cuda.ok() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginRamp }) ) {
        return;
    }
    if ( !cuda.isFake() ) {
        NatronTest::skip("needs the fake CUDA driver (its copies throw)");

        return;
    }
    expectRenderedAgainOnTheCPU(ThrowingCopyScope::At::copy, true, true);
}

#endif // NATRON_HAVE_CUDA
