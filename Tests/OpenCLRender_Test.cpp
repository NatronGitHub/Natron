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

// Functional tests of OpenCL renders, with net.natron.test.GPUApis and GPUApisNoCPU
// (Tests/OfxTestPlugin/NatronTestPluginGPUApis.cpp), whose pixels say which API rendered each node (RGB) and the node
// upstream of it (alpha): a node renders with OpenCL when every level allows it, and with the next API, or the CPU,
// when its node checkbox, the Preferences, the plug-in's switch or the project refuse it; a render that fails with
// OpenCL renders again without it, or fails if the plug-in can't render on the CPU; images go between OpenCL nodes,
// and between OpenCL and OpenGL nodes, through host memory; an OpenCL node rendered during the action of another one
// (nested) and a fetch on a thread of the multi-thread suite see their own OpenCL images; a node that can't render on
// the CPU, under a node that renders in tiles or fetches it from a thread function, renders with OpenCL on the frame's
// thread; an OpenCL action waits, with its queue, for an upstream render in progress on another thread, and compiles
// its kernel on the device of its queue after the caches were cleared during the action; an Unsafe plug-in's OpenCL
// action releases its plug-in lock for the renders upstream, as on the CPU; a stored device that is gone is reported,
// and the other devices chosen render; Clear all caches and a change of the OpenCL Preferences release the device memory
// that the Devices keep idle between renders; and projects
// saved before the per-API node checkboxes load with the same node settings. Each test checks that no OfxImage of
// its renders is left alive. They run on any OpenCL device (Apple's on macOS, PoCL
// on the Linux CI with NATRON_OPENCL_ALLOW_CPU_DEVICE=1), and are skipped without one.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <list>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <gtest/gtest.h>

#include <ofxhOpenCLDevice.h>

#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/GPURenderOpenCL.h"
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

NATRON_NAMESPACE_USING

#define kGPUApis "net.natron.test.GPUApis"
#define kGPUApisNoCPU "net.natron.test.GPUApisNoCPU"
#define kGPUApisInChain "net.natron.test.GPUApisInChain"
#define kGPUApisNoCPUTiles "net.natron.test.GPUApisNoCPUTiles"
#define kNatronTestPluginRamp "net.natron.test.Ramp"
#define kGPUApisNoCPUNoGL "net.natron.test.GPUApisNoCPUNoGL"
#define kTileFetcher "net.natron.test.TileFetcher"
#define kRenderLockInstanceSafe "net.natron.test.RenderLockInstanceSafe"
#define kRenderLockUnsafeCL "net.natron.test.RenderLockUnsafeCL"

namespace {
const double kTolerance = 1e-5;

bool
canRunTest()
{
    // the device first: without OpenCL or OpenGL at startup, the plug-in scan doesn't offer GPUApisNoCPU
    return NatronTest::requireOpenCLRendering() && NatronTestPlugin::requireTestPlugins({ kGPUApis, kGPUApisNoCPU });
}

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

// Metal and CUDA off in the Preferences (they come before OpenCL), for the lifetime of the object
struct NoMetalNorCUDA
{
    NatronTest::ScopedGPURendering metal{ Settings::eEnableOpenGLDisabled, GPUApi::Metal };
    NatronTest::ScopedGPURendering cuda{ Settings::eEnableOpenGLDisabled, GPUApi::CUDA };
};

// The buffer pools of the OpenCL Devices of the enabled devices (HostSupport's Device::bufferPoolStats()), each through
// a queue lease on it, which keeps the Device alive also when Clear all caches drops it from the backend
class EnabledDevicePools
{
public:
    EnabledDevicePools()
    {
        GPUBufferBackend* backend = dynamic_cast<GPUBufferBackend*>( appPTR->getGPUBackend(GPUApi::OpenCL) );
        if (!backend) {
            return;
        }
        for (int d : backend->enabledDevices()) {
            std::unique_ptr<GPUQueueLease> lease = backend->takeQueue(d);
            if ( dynamic_cast<Lease * >( lease.get() ) && lease->ok() ) {
                _leases.push_back( std::move(lease) );
            }
        }
    }

    bool empty() const { return _leases.empty(); }

    /// the idle buffers and Images kept by the Devices now
    int idle() const
    {
        int n = 0;
        for (const std::unique_ptr<GPUQueueLease>& l : _leases) {
            n += static_cast<const Lease&>(*l).apiDevice().bufferPoolStats().idle;
        }

        return n;
    }

    /// the Devices
    std::vector<const OFX::Host::OpenCL::Device*> devices() const
    {
        std::vector<const OFX::Host::OpenCL::Device*> d;
        for (const std::unique_ptr<GPUQueueLease>& l : _leases) {
            d.push_back( &static_cast<const Lease&>(*l).apiDevice() );
        }

        return d;
    }

private:
    typedef GPUDeviceQueueLease<OFX::Host::OpenCL::Device, OFX::Host::OpenCL::Queue> Lease;
    std::vector<std::unique_ptr<GPUQueueLease> > _leases;
};

// Disables the devices of an API, as after an error that broke them; enabled again at the end
class DisabledDevicesScope
{
public:
    DisabledDevicesScope() = default;
    ~DisabledDevicesScope()
    {
        for (GPUApi api : _apis) {
            appPTR->reprobeGPUApi(api);
        }
    }

    DisabledDevicesScope(const DisabledDevicesScope&) = delete;
    DisabledDevicesScope& operator=(const DisabledDevicesScope&) = delete;

    void disable(GPUApi api)
    {
        if ( GPUApiBackend* backend = appPTR->getGPUBackend(api) ) {
            _apis.push_back(api);
            for (int device : backend->enabledDevices()) {
                backend->disableDevice(device, "test");
            }
        }
    }

private:
    std::vector<GPUApi> _apis;
};

// OpenCL on, Metal, CUDA and OpenGL off in the Preferences (so that the next API is the CPU), for the lifetime of the
// object
struct OpenCLOnly
{
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL{ Settings::eEnableOpenGLEnabled, GPUApi::OpenCL };
    NatronTest::ScopedGPURendering openGL{ Settings::eEnableOpenGLDisabled, GPUApi::OpenGL };
};

// The OpenCL backend on the machine's driver, with a clFinish that fails on demand, for the lifetime of the object
class FailingFinishScope
{
public:
    FailingFinishScope()
    {
        setOpenCLProcAddressForTests(&procAddress);
        appPTR->reprobeGPUApi(GPUApi::OpenCL);
    }

    ~FailingFinishScope()
    {
        tFailures = 0;
        setOpenCLProcAddressForTests({});
        appPTR->reprobeGPUApi(GPUApi::OpenCL); // (the device enabled again)
    }

    FailingFinishScope(const FailingFinishScope&) = delete;
    FailingFinishScope& operator=(const FailingFinishScope&) = delete;

    bool ok() const { return symbol("clFinish") && appPTR->getGPUBackend(GPUApi::OpenCL)->hasUsableDevice(); }

    /// the next n calls of clFinish return CL_OUT_OF_RESOURCES, as after a faulty kernel
    static void failNext(int n) { tFailures = n; }

private:
#ifdef _WIN32
#  define NATRON_TEST_CL_CALL __stdcall
#else
#  define NATRON_TEST_CL_CALL
#endif
    using Finish = int (NATRON_TEST_CL_CALL*)(void*);

    static void* symbol(const char* name)
    {
#if defined(_WIN32)
        static const HMODULE library = LoadLibraryA("OpenCL.dll");

        return library ? reinterpret_cast<void*>( GetProcAddress(library, name) ) : nullptr;
#elif defined(__APPLE__)
        static void* const library = dlopen("/System/Library/Frameworks/OpenCL.framework/OpenCL", RTLD_NOW | RTLD_LOCAL);

        return library ? dlsym(library, name) : nullptr;
#else
        static void* const library = dlopen("libOpenCL.so.1", RTLD_NOW | RTLD_LOCAL);

        return library ? dlsym(library, name) : nullptr;
#endif
    }

    static int NATRON_TEST_CL_CALL finish(void* queue)
    {
        static const Finish realFinish = reinterpret_cast<Finish>( symbol("clFinish") );
        if (tFailures > 0) {
            --tFailures;

            return -5; // CL_OUT_OF_RESOURCES
        }

        return realFinish(queue);
    }

    static void* procAddress(const char* name)
    {
        return (std::strcmp(name, "clFinish") == 0) ? reinterpret_cast<void*>(&finish) : symbol(name);
    }

    static std::atomic<int> tFailures;
};

std::atomic<int> FailingFinishScope::tFailures{0};
} // anon namespace

// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest), and see no memory pressure:
// the monitor would trim the GPU pools whose contents some of them check (MemoryPressureReleasesIdleDeviceMemory
// installs its own level)
class OpenCLRender
    : public NatronTestPlugin::NoImageLeftTest
{
private:
    NatronTest::ScopedMemoryPressure _noPressure{ eMemoryPressureLevelNormal };
};

// Every level allows OpenCL: the node renders with it; its GPU API order, the one of the Preferences or of the plug-in, and
// the project's GPU Rendering each refuse it: the CPU (OpenGL is off)
TEST_F(OpenCLRender, LevelsAllowOpenCL)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE( node->getKnobByName("enableGPURendering") );

    const int cl = counter("GPUApis.OpenCL");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( 1., value(image, 10, 10, 3), kTolerance ) << "no Source";

    // the node's GPU API order, without OpenCL
    ASSERT_TRUE( NatronTest::allowGPUApi(node, GPUApi::OpenCL, false) );
    image = NatronTestPlugin::renderFrame(node, 2.);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
    // (its own list would replace the two others)
    std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) )->setValue("");

    // the plug-in's (Preferences > Plug-ins)
    {
        NatronTest::ScopedPluginGPUApi off(kGPUApis, GPUApi::OpenCL, false);
        image = NatronTestPlugin::renderFrame(node, 3.);
    }
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the project (Project Settings > GPU Rendering: Disabled)
    KnobChoicePtr project = std::dynamic_pointer_cast<KnobChoice>( node->getApp()->getProject()->getKnobByName("gpuRendering") );
    ASSERT_TRUE(project);
    project->setValue(1);
    image = NatronTestPlugin::renderFrame(node, 4.);
    project->setValue(0);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the Preferences
    {
        NatronTest::ScopedGPURendering off(Settings::eEnableOpenGLDisabled, GPUApi::OpenCL);
        image = NatronTestPlugin::renderFrame(node, 5.);
    }
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // and OpenCL again
    image = NatronTestPlugin::renderFrame(node, 6.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
}

// OpenCL comes before OpenGL: a plug-in that supports both renders with OpenCL, and with OpenGL when the
// node's order has no OpenCL. Each level of the GPU API order can put OpenGL first: the first API is used, then
// the next one if it fails
TEST_F(OpenCLRender, OpenCLBeforeOpenGL)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    ASSERT_TRUE( NatronTest::allowGPUApi(node, GPUApi::OpenCL, false) );
    image = NatronTestPlugin::renderFrame(node, 2.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance );

    // OpenGL first: for the node
    KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(own);
    own->setValue("OpenGL,OpenCL,CPU");
    image = NatronTestPlugin::renderFrame(node, 3.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance ) << "the node's order";
    own->setValue("");
    image = NatronTestPlugin::renderFrame(node, 4.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );

    // for the plug-in
    const SettingsPtr settings = appPTR->getCurrentSettings();
    settings->setPluginGPUApiOrder(kGPUApis, "OpenGL,OpenCL,CPU");
    image = NatronTestPlugin::renderFrame(node, 5.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance ) << "the plug-in's order";
    settings->setPluginGPUApiOrder( kGPUApis, std::string() );

    // for all
    KnobStringPtr global = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(global);
    const std::string saved = global->getValue();
    global->setValue("OpenGL,OpenCL,CPU");
    image = NatronTestPlugin::renderFrame(node, 6.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance ) << "the order of the Preferences";

    // the OpenGL render fails: OpenCL, the next one, for a plug-in that can render on the CPU or not
    for (const char* id : { kGPUApis, kGPUApisNoCPU }) {
        SCOPED_TRACE(id);
        NodePtr failing = nodes.create(id);
        ASSERT_TRUE(failing);
        ASSERT_TRUE( setBool(failing, "failOpenGL", true) );
        image = NatronTestPlugin::renderFrame(failing, 7.);
        EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    }
    global->setValue(saved);
}

// OpenGL is the first API of the node and can't render it, for another reason than a failed render: OpenCL, the next one,
// renders, also for a plug-in that can't render on the CPU, and there is no error on the node
// - kOfxActionOpenGLContextAttached fails: OpenGL isn't tried again in the next frame;
// - the image is larger than the largest texture: OpenGL isn't tried.
TEST_F(OpenCLRender, NextApiWhenOpenGLCannotRender)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    for (const char* label : { "GPUApis", "GPUApisNoCPU" }) {
        for (const char* param : { "failAttach", "wide" }) {
            SCOPED_TRACE(std::string(label) + ", " + param);
            NodePtr node = nodes.create(std::string("net.natron.test.") + label);
            ASSERT_TRUE(node);
            KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
            ASSERT_TRUE(own);
            own->setValue("OpenGL,OpenCL,CPU");
            ASSERT_TRUE( setBool(node, param, true) );
            const int attach = counter(std::string(label) + ".attach");
            const int gl = counter(std::string(label) + ".OpenGL");
            const NatronTest::ScopedGPURenderLog log;
            testing::internal::CaptureStderr();
            for (double time : { 1., 2. }) {
                ImagePtr image = NatronTestPlugin::renderFrame(node, time);
                EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance ) << "frame " << time;
                EXPECT_FALSE( node->hasPersistentMessage() ) << "frame " << time;
            }
            // NATRON_GPU_RENDER_LOG=1: the failure of the first frame only, with the next API
            const std::string err = testing::internal::GetCapturedStderr();
            const std::size_t first = err.find("OpenGL render failed: ");
            if (param == std::string("failAttach")) {
                EXPECT_NE( std::string::npos, err.find("OpenGL render failed: " + node->getScriptName_mt_safe() + " frame 1, next: OpenCL\n") ) << err;
                EXPECT_EQ( first, err.rfind("OpenGL render failed: ") ) << err;
            } else {
                EXPECT_EQ(std::string::npos, first) << err;
            }
            EXPECT_EQ( (param == std::string("failAttach")) ? 1 : 0, counter(std::string(label) + ".attach") - attach );
            EXPECT_EQ( 0, counter(std::string(label) + ".OpenGL") - gl );
        }
    }
}

// A plug-in that can't render on the CPU also uses the GPU APIs below the CPU, whichever list puts them there
TEST_F(OpenCLRender, NoCPURendersWithAnApiBelowTheCPU)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApisNoCPU);
    NodePtr withCPU = nodes.create(kGPUApis);
    ASSERT_TRUE(node && withCPU);
    KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
    const SettingsPtr settings = appPTR->getCurrentSettings();
    KnobStringPtr global = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(own && global);
    const std::string saved = global->getValue();
    const char* const below = "CPU,OpenCL";
    const struct
    {
        const char* node;
        const char* plugin;
        const char* preferences;
    } cases[] = {
        { below, "", "CPU" },
        { "", below, "CPU" },
        { "", "", below },
    };
    double time = 1.;
    for (const auto& c : cases) {
        SCOPED_TRACE(std::string(c.node) + "; " + c.plugin + "; " + c.preferences);
        own->setValue(c.node);
        settings->setPluginGPUApiOrder(kGPUApisNoCPU, c.plugin);
        global->setValue(c.preferences);
        ImagePtr image = NatronTestPlugin::renderFrame(node, time++);
        EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
        EXPECT_FALSE( node->hasPersistentMessage() );
    }
    // (a plug-in that can render on the CPU does)
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(NatronTestPlugin::renderFrame(withCPU, 1.), 10, 10, 0), kTolerance );
    settings->setPluginGPUApiOrder( kGPUApisNoCPU, std::string() );
    global->setValue(saved);
}

// The GPU APIs of a plug-in that can't render on the CPU are on both sides of the CPU: the one above first, then, when its
// render fails, the one below. A plug-in that can render on the CPU goes on with the CPU
TEST_F(OpenCLRender, NoCPUTriesTheApisAboveTheCPUThenBelow)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    const struct
    {
        const char* order;
        const char* first;
        double firstValue;
        double secondValue;
    } cases[] = {
        { "OpenCL,CPU,OpenGL", "OpenCL", kNatronTestGPUApisOpenCL, kNatronTestGPUApisOpenGL },
        { "OpenGL,CPU,OpenCL", "OpenGL", kNatronTestGPUApisOpenGL, kNatronTestGPUApisOpenCL },
        { "CPU,OpenGL,OpenCL", "OpenGL", kNatronTestGPUApisOpenGL, kNatronTestGPUApisOpenCL },
    };
    for (const auto& c : cases) {
        for (const char* label : { "GPUApisNoCPU", "GPUApis" }) {
            SCOPED_TRACE(std::string(label) + ", " + c.order);
            const bool canCPU = label == std::string("GPUApis");
            const bool firstIsUsed = !canCPU || (c.order[0] != 'C');
            NodePtr node = nodes.create(std::string("net.natron.test.") + label);
            ASSERT_TRUE(node);
            KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
            ASSERT_TRUE(own);
            own->setValue(c.order);
            ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
            EXPECT_NEAR( firstIsUsed ? c.firstValue : kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
            ASSERT_TRUE( setBool(node, ( std::string("fail") + c.first ).c_str(), true) );
            const int failed = counter(std::string(label) + ".failed." + c.first);
            image = NatronTestPlugin::renderFrame(node, 2.);
            EXPECT_EQ( firstIsUsed ? 1 : 0, counter(std::string(label) + ".failed." + c.first) - failed );
            EXPECT_NEAR( canCPU ? kNatronTestGPUApisCPU : c.secondValue, value(image, 10, 10, 0), kTolerance );
            EXPECT_FALSE( node->hasPersistentMessage() );
        }
    }
}

// A plug-in that can't render on the CPU fails when its GPU API order names none of its APIs, and the message says which
// list it is; and when GPU rendering is disabled, whatever the order
TEST_F(OpenCLRender, NoCPUAndNoApiInTheOrder)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApisNoCPU);
    ASSERT_TRUE(node);
    KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
    const SettingsPtr settings = appPTR->getCurrentSettings();
    KnobStringPtr global = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName(kGPUApiOrderKnobName) );
    KnobChoicePtr rendering = std::dynamic_pointer_cast<KnobChoice>( settings->getKnobByName("enableGPURendering") );
    ASSERT_TRUE(own && global && rendering);
    const std::string saved = global->getValue();
    const struct
    {
        const char* node;
        const char* plugin;
        const char* preferences;
        bool enabled;
        const char* message; // nullptr: it renders
    } cases[] = {
        { "CPU", "", "OpenCL,CPU", true, "cannot render on the CPU, and the GPU API Order of the node has no GPU API that it supports: add " },
        { "", "CPU", "OpenCL,CPU", true, "cannot render on the CPU, and the GPU API order of the plug-in (Preferences > Plug-ins) has no GPU API that it supports: add " },
        { "", "", "CPU", true, "cannot render on the CPU, and the GPU API Order of Preferences > GPU Rendering has no GPU API that it supports: add " },
        { "OpenCL,CPU", "CPU", "CPU", true, nullptr },
        { "CPU,OpenCL", "", "OpenCL,CPU", false, "cannot render on the CPU, and none of the GPU APIs it supports (" },
    };
    double time = 1.;
    for (const auto& c : cases) {
        SCOPED_TRACE(c.message ? c.message : "renders");
        own->setValue(c.node);
        settings->setPluginGPUApiOrder(kGPUApisNoCPU, c.plugin);
        global->setValue(c.preferences);
        rendering->setValue(c.enabled ? (int)Settings::eEnableOpenGLEnabled : (int)Settings::eEnableOpenGLDisabled);
        node->clearPersistentMessage(false);
        testing::internal::CaptureStdout();
        ImagePtr image = NatronTestPlugin::renderFrame(node, time++);
        const std::string out = testing::internal::GetCapturedStdout();
        if (c.message) {
            EXPECT_FALSE(image);
            EXPECT_NE( std::string::npos, out.find(c.message) ) << out;
        } else {
            EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance ) << out;
        }
    }
    rendering->setValue( (int)Settings::eEnableOpenGLEnabled );
    settings->setPluginGPUApiOrder( kGPUApisNoCPU, std::string() );
    global->setValue(saved);
}

// kOfxStatGPURenderFailed from the OpenCL render: the node renders again without OpenCL (the CPU); a plug-in that
// can't render on the CPU fails, and so does its render
TEST_F(OpenCLRender, FailedRenderIsRetriedWithoutOpenCL)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE( setBool(node, "failOpenCL", true) );
    const int failed = counter("GPUApis.failed.OpenCL");
    const int cpu = counter("GPUApis.CPU");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.failed.OpenCL") - failed );
    EXPECT_EQ( 1, counter("GPUApis.CPU") - cpu );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    NodePtr noCPU = nodes.create(kGPUApisNoCPU);
    ASSERT_TRUE(noCPU);
    image = NatronTestPlugin::renderFrame(noCPU, 1.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance ) << "renders with OpenCL";
    ASSERT_TRUE( setBool(noCPU, "failOpenCL", true) );
    const int noCPUFailed = counter("GPUApisNoCPU.failed.OpenCL");
    // (in the background, the persistent message is printed: Node::setPersistentMessage())
    testing::internal::CaptureStdout();
    image = NatronTestPlugin::renderFrame(noCPU, 2.);
    const std::string out = testing::internal::GetCapturedStdout();
    EXPECT_EQ( 1, counter("GPUApisNoCPU.failed.OpenCL") - noCPUFailed );
    // it can't render on the CPU, and the APIs it supports are off or failed: the message says that OpenCL failed,
    // and names them all (not only OpenGL, which its CPU "false" makes "needed")
    EXPECT_NE( std::string::npos, out.find("The OpenCL render failed. ") ) << out;
    EXPECT_NE( std::string::npos, out.find("cannot render on the CPU, and none of the GPU APIs it supports (") ) << out;
    EXPECT_NE( std::string::npos, out.find("OpenCL, OpenGL)") ) << out;
    EXPECT_EQ( 0, counter("GPUApisNoCPU.CPU") ) << "never on the CPU";
    EXPECT_FALSE(image) << "no CPU render: the render fails";
}

// Images between nodes go through host memory: OpenCL -> OpenCL, CPU -> OpenCL, OpenCL -> CPU (alpha is the red of
// the node upstream)
TEST_F(OpenCLRender, ChainThroughHostMemory)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );

    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance ) << "the OpenCL node upstream";

    ASSERT_TRUE( NatronTest::allowGPUApi(up, GPUApi::OpenCL, false) );
    image = NatronTestPlugin::renderFrame(down, 2.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 3), kTolerance ) << "the CPU node upstream";

    ASSERT_TRUE( NatronTest::allowGPUApi(up, GPUApi::OpenCL, true) );
    ASSERT_TRUE( NatronTest::allowGPUApi(down, GPUApi::OpenCL, false) );
    image = NatronTestPlugin::renderFrame(down, 3.);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance ) << "the OpenCL node upstream";
}

// Mixed OpenCL and OpenGL trees: OpenCL -> OpenGL and OpenGL -> OpenCL, through host memory
TEST_F(OpenCLRender, MixedOpenCLAndOpenGL)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );

    ASSERT_TRUE( NatronTest::allowGPUApi(down, GPUApi::OpenCL, false) );
    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance ) << "OpenCL upstream of OpenGL";

    ASSERT_TRUE( NatronTest::allowGPUApi(down, GPUApi::OpenCL, true) );
    ASSERT_TRUE( NatronTest::allowGPUApi(up, GPUApi::OpenCL, false) );
    image = NatronTestPlugin::renderFrame(down, 2.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 3), kTolerance ) << "OpenGL upstream of OpenCL";

    // both fetched during the action of the node downstream (nested renders)
    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    image = NatronTestPlugin::renderFrame(down, 3.);
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 3), kTolerance ) << "OpenGL nested in OpenCL";
    ASSERT_TRUE( NatronTest::allowGPUApi(up, GPUApi::OpenCL, true) );
    ASSERT_TRUE( NatronTest::allowGPUApi(down, GPUApi::OpenCL, false) );
    image = NatronTestPlugin::renderFrame(down, 4.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance ) << "OpenCL nested in OpenGL";

    // nothing held after the frames: no context on this thread, and every context of the pool is free
    EXPECT_EQ( nullptr, OpenGLFrameLease::contextOfThisThread() );
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    std::vector<int> keys( pool->maxContexts() );
    std::vector<int> taken;
    for (int& key : keys) {
        int device = -1;
        if ( pool->acquire(&key, &device, false) ) {
            taken.push_back(device);
        } else {
            taken.push_back(-1);
        }
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        EXPECT_GE(taken[i], 0) << "context " << i << " of " << keys.size() << " is free";
        if (taken[i] >= 0) {
            pool->release(&keys[i], taken[i]);
        }
    }
}

// An OpenCL node rendered during the OpenCL action of the node downstream (lateFetch: nested, on its own queue of the
// frame's device), and Source fetched on a thread of the multi-thread suite: no GPU API renders there (as with
// OpenGL), so the node upstream renders on the CPU, and the OpenCL render downstream gets its image in host memory;
// an image rendered before the action (with OpenCL) is the one fetched there
TEST_F(OpenCLRender, NestedAndThreadedFetches)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) );

    const int cl = counter("GPUApis.OpenCL");
    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    EXPECT_EQ( 2, counter("GPUApis.OpenCL") - cl ) << "both with OpenCL";
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance );

    ASSERT_TRUE( setBool(down, "threadedFetch", true) );
    const int fetchFailed = counter("GPUApis.fetchFailed");
    image = NatronTestPlugin::renderFrame(down, 2.);
    EXPECT_EQ( 0, counter("GPUApis.fetchFailed") - fetchFailed );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 3), kTolerance ) << "rendered on a thread of the multi-thread suite";

    ASSERT_TRUE( setBool(down, "lateFetch", false) );
    // (a new hash upstream, so that its CPU image of frame 2 isn't in the cache: it has no Source, the parameter does
    // nothing else)
    ASSERT_TRUE( setBool(up, "threadedFetch", true) );
    const int cl3 = counter("GPUApis.OpenCL");
    const int cpu3 = counter("GPUApis.CPU");
    image = NatronTestPlugin::renderFrame(down, 3.);
    EXPECT_EQ( 2, counter("GPUApis.OpenCL") - cl3 ) << "the node upstream before the action, and the one downstream";
    EXPECT_EQ( 0, counter("GPUApis.CPU") - cpu3 ) << "the image rendered before the action, fetched on the thread of the multi-thread suite";
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance ) << "pre-rendered with OpenCL";
}

// A plug-in that can't render on the CPU, upstream of an effect rendered in tiles (TileFetcher, which fetches its
// Source in its render action): only the frame's thread may render it with OpenCL, so the tiles render on that thread,
// one after the other, and it renders with OpenCL there, without a message. With the tiles in parallel, it got no
// OpenCL on their threads and failed with "needs OpenCL rendering, which is disabled or not available" (the frame
// wanted no OpenGL: the plug-ins upstream that can't render on the CPU were not looked for). Two plug-ins:
// GPUApisNoCPU declares OpenGL too, which makes it need OpenGL; GPUApisNoCPUNoGL declares no OpenGL, as most
// GPU-only plug-ins (found only because it can't render on the CPU). Each tile fetches Source, and GPU results aren't
// cached: the plug-in renders with OpenCL once per tile, which, with the first build of its program, takes a few
// seconds on Apple's OpenCL.
TEST_F(OpenCLRender, NoCPUPluginUnderTilesRendersOnTheFrameThread)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() ||
         !NatronTestPlugin::requireTestPlugins({ kTileFetcher, kNatronTestPluginGenerator, kGPUApisNoCPUNoGL }) ) {
        return;
    }
    OpenCLOnly prefs;
    for (const char * id : { kGPUApisNoCPU, kGPUApisNoCPUNoGL }) {
        SCOPED_TRACE(id);
        const std::string label = std::string(id).substr( std::string("net.natron.test.").size() );
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr noCPU = nodes.create(id);
        NodePtr tiles = nodes.create(kTileFetcher);
        ASSERT_TRUE( connect(generator, noCPU) );
        ASSERT_TRUE( connect(noCPU, tiles) );
        // the middle first, cached: the rest are several rectangles, which would be tiles rendered in parallel
        KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( tiles->getKnobByName("forceCaching") );
        ASSERT_TRUE(forceCaching);
        forceCaching->setValue(true);
        NatronTest::ScopedMemoryPressure noEviction(eMemoryPressureLevelNormal);
        ASSERT_TRUE( noEviction.isValid() );
        appPTR->waitForCacheThreads();
        const RectI middle(400, 200, 600, 300);
        ASSERT_TRUE( NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &middle) );
        NatronTestPlugin::setCounter("TileFetcher.threads", 0);
        const int renders = counter("TileFetcher.renders");
        const int cl = counter(label + ".OpenCL");
        const int cpu = counter(label + ".CPU");
        const RectI window(0, 0, 1024, 512);
        ImagePtr image = NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &window);
        ASSERT_TRUE(image) << "the render failed";
        EXPECT_LE( 2, counter("TileFetcher.renders") - renders ) << "not several tiles";
        EXPECT_EQ( 1, counter("TileFetcher.threads") ) << "the tiles were rendered on several threads";
        EXPECT_LE( 1, counter(label + ".OpenCL") - cl );
        EXPECT_EQ( 0, counter(label + ".CPU") - cpu );
        EXPECT_FALSE( printed.hasPersistentMessage(noCPU) );
        EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 20, 0), kTolerance );
        EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 1000, 500, 1), kTolerance );
    }
}

// The padded rows of a CPU image, uploaded in place: the Ramp is rendered whole (cached), then a plug-in that supports
// tiles renders a window of it and fetches Source with that window as its region (fetchWindow). Natron gives it that
// part of the cached ramp, whose row bytes (kOfxImagePropRowBytes) are a row of the whole ramp, larger than a row of
// the window, and the OpenCL upload reads those rows in place, with the row bytes as the host pitch. The output's alpha
// is Source's red, x / 512 at the pixel centre: with a wrong pitch, most rows of the window above the first one would
// get the red of other columns (the sampled rows are not among those that land on the same columns).
TEST_F(OpenCLRender, PaddedInputRowsAreUploadedInPlace)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPUTiles, kNatronTestPluginRamp }) ) {
        return;
    }
    OpenCLOnly prefs;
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
        EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, p[0], p[1], 0), kTolerance )
                << "(" << p[0] << ", " << p[1] << ")";
        EXPECT_NEAR( (p[0] + 0.5) / 512., value(image, p[0], p[1], 3), kTolerance )
                << "(" << p[0] << ", " << p[1] << ") alpha, the input's red";
    }
}

// The pixels of the render window that the plug-in doesn't write are 0 in every channel: HostSupport clears the
// output buffer on the device (clEnqueueFillBuffer) instead of uploading Natron's output image
// (https://github.com/NatronGitHub/openfx/pull/635 and https://github.com/NatronGitHub/openfx/pull/637). The plug-in
// writes only the left half of the window (leftHalfOnly).
TEST_F(OpenCLRender, UnwrittenOutputPixelsAreZero)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPUTiles, kNatronTestPluginRamp }) ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr ramp = nodes.create(kNatronTestPluginRamp);
    NodePtr gpu = nodes.create(kGPUApisNoCPUTiles);
    ASSERT_TRUE( connect(ramp, gpu) ) << "Source gives the plug-in its region of definition";
    ASSERT_TRUE( setBool(gpu, "leftHalfOnly", true) );
    const RectI window(100, 50, 300, 150);
    ImagePtr image = NatronTestPlugin::renderFrame(gpu, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(image) << "the render failed";
    const int written[][2] = { { 100, 50 }, { 150, 100 }, { 199, 149 } };
    for (const int (&p)[2] : written) {
        EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, p[0], p[1], 0), kTolerance )
                << "(" << p[0] << ", " << p[1] << ")";
    }
    const int unwritten[][2] = { { 200, 50 }, { 250, 100 }, { 299, 149 } };
    for (const int (&p)[2] : unwritten) {
        for (int c = 0; c < 4; ++c) {
            EXPECT_EQ( 0.f, value(image, p[0], p[1], c) ) << "(" << p[0] << ", " << p[1] << ") channel " << c;
        }
    }
}

// The same plug-in fetched by a thread function of the multi-thread suite, in the OpenCL action of the node downstream
// (threadedFetch, and lateFetch: it is not rendered before the action): the thread functions run on the frame's
// thread, where it renders with OpenCL (nested, on its own queue). On a spawned thread it failed with a message.
TEST_F(OpenCLRender, NoCPUPluginFetchedByAThreadFunctionRendersOnTheFrameThread)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApisNoCPU);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );
    ASSERT_TRUE( setBool(down, "threadedFetch", true) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    NatronTestPlugin::setCounter("GPUApis.fetchOnSpawnedThread", -1);
    const int fetchFailed = counter("GPUApis.fetchFailed");
    const int cl = counter("GPUApisNoCPU.OpenCL");
    const int cpu = counter("GPUApis.CPU");
    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    ASSERT_TRUE(image) << "the render failed";
    EXPECT_EQ( 0, counter("GPUApis.fetchOnSpawnedThread") ) << "the thread function ran on a spawned thread";
    EXPECT_EQ( 0, counter("GPUApis.fetchFailed") - fetchFailed );
    EXPECT_EQ( 1, counter("GPUApisNoCPU.OpenCL") - cl );
    EXPECT_EQ( 0, counter("GPUApis.CPU") - cpu );
    EXPECT_FALSE( printed.hasPersistentMessage(up) );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisOpenCL, value(image, 10, 10, 3), kTolerance ) << "Source, rendered with OpenCL";
}

// An OpenCL action holds a queue, which nobody waits for: the renders upstream of it may wait, as on the CPU (only a
// thread that holds an OpenGL context must wait for nothing). Generator -> X (Instance-safe) -> GPUApis (lateFetch):
// another thread renders X (its node lock held, its pixels marked) and waits in X's action; the OpenCL action of the
// node downstream fetches the same frame of X, waits for that render, and renders with OpenCL. When it refused to
// wait, the node rendered the frame again on the CPU.
TEST_F(OpenCLRender, ActionWaitsUpstreamWithItsQueue)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kRenderLockInstanceSafe, kNatronTestPluginGenerator }) ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr x = nodes.create(kRenderLockInstanceSafe);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(generator, x) );
    ASSERT_TRUE( connect(x, down) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    KnobDoublePtr fetchTime = std::dynamic_pointer_cast<KnobDouble>( x->getKnobByName("fetchTime") );
    KnobStringPtr waitFor = std::dynamic_pointer_cast<KnobString>( x->getKnobByName("waitFor") );
    ASSERT_TRUE(fetchTime && waitFor);
    // X's action at frame 1 waits until the test sets "RenderLock.Test.inRender" (10 s at most)
    fetchTime->setValue(1.);
    waitFor->setValue("Test");
    for (const char * c : { "RenderLock.InstanceSafe.inRender", "RenderLock.Test.inRender", "RenderLock.InstanceSafe.waitTimeout" }) {
        NatronTestPlugin::setCounter(c, 0);
    }
    const int cl = counter("GPUApis.OpenCL");
    const int cpu = counter("GPUApis.CPU");
    const int fetchFailed = counter("GPUApis.fetchFailed");
    NatronTest::Watchdog watchdog("OpenCLRender.ActionWaitsUpstreamWithItsQueue");
    std::atomic<bool> renderedX(false), renderedDown(false);
    {
        NatronTest::JoiningThread renderX([&]() {
            renderedX = bool( NatronTestPlugin::renderFrame(x, 1., false /*allowGPURendering*/) );
        });
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while ( (counter("RenderLock.InstanceSafe.inRender") == 0) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }
        ASSERT_EQ( 1, counter("RenderLock.InstanceSafe.inRender") ) << "X's action didn't start";
        NatronTest::JoiningThread renderDown([&]() {
            renderedDown = bool( NatronTestPlugin::renderFrame(down, 1.) );
        });
        // (time for the OpenCL action to fetch X and wait)
        std::this_thread::sleep_for( std::chrono::seconds(1) );
        NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    }
    EXPECT_TRUE(renderedX);
    EXPECT_TRUE(renderedDown);
    EXPECT_EQ( 0, counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    EXPECT_EQ( 0, counter("GPUApis.fetchFailed") - fetchFailed ) << "the fetch refused to wait";
    EXPECT_EQ( 0, counter("GPUApis.CPU") - cpu ) << "rendered again on the CPU";
}

// The same tree, with GPUApisNoCPU and OpenGL before OpenCL: its OpenGL action holds a context, so its fetch of X, which
// another thread renders, refuses to wait. The OpenCL render, which may wait, renders the frame, which isn't lost.
TEST_F(OpenCLRender, NextApiWhenAnInputOfTheOpenGLActionIsBusy)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ||
         !NatronTestPlugin::requireTestPlugins({ kRenderLockInstanceSafe, kNatronTestPluginGenerator }) ) {
        return;
    }
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr x = nodes.create(kRenderLockInstanceSafe);
    NodePtr down = nodes.create(kGPUApisNoCPU);
    ASSERT_TRUE( connect(generator, x) );
    ASSERT_TRUE( connect(x, down) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( down->getKnobByName(kGPUApiOrderKnobName) );
    KnobDoublePtr fetchTime = std::dynamic_pointer_cast<KnobDouble>( x->getKnobByName("fetchTime") );
    KnobStringPtr waitFor = std::dynamic_pointer_cast<KnobString>( x->getKnobByName("waitFor") );
    ASSERT_TRUE(own && fetchTime && waitFor);
    own->setValue("OpenGL,OpenCL,CPU");
    fetchTime->setValue(1.);
    waitFor->setValue("Test");
    for (const char * c : { "RenderLock.InstanceSafe.inRender", "RenderLock.Test.inRender", "RenderLock.InstanceSafe.waitTimeout" }) {
        NatronTestPlugin::setCounter(c, 0);
    }
    const int gl = counter("GPUApisNoCPU.OpenGL");
    const int cl = counter("GPUApisNoCPU.OpenCL");
    const int fetchFailed = counter("GPUApisNoCPU.fetchFailed");
    const auto waitUntilCounted = [](const char* name, int n) {
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while ( (counter(name) < n) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }

        return counter(name) >= n;
    };
    NatronTest::Watchdog watchdog("OpenCLRender.NextApiWhenAnInputOfTheOpenGLActionIsBusy");
    const NatronTest::ScopedGPURenderLog log;
    testing::internal::CaptureStderr();
    std::atomic<bool> renderedX(false), renderedDown(false);
    {
        NatronTest::JoiningThread renderX([&]() {
            renderedX = bool( NatronTestPlugin::renderFrame(x, 1., false /*allowGPURendering*/) );
        });
        ASSERT_TRUE( waitUntilCounted("RenderLock.InstanceSafe.inRender", 1) ) << "X's action didn't start";
        NatronTest::JoiningThread renderDown([&]() {
            renderedDown = bool( NatronTestPlugin::renderFrame(down, 1.) );
        });
        EXPECT_TRUE( waitUntilCounted("GPUApisNoCPU.fetchFailed", fetchFailed + 1) ) << "the OpenGL action waited for X";
        NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    }
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_EQ( std::string::npos, err.find(" render failed: ") ) << "busy, not failed: " << err;
    EXPECT_NE( std::string::npos, err.find("OpenGL render not possible (input-busy): " + down->getScriptName_mt_safe() + " frame 1, next: OpenCL\n") ) << err;
    EXPECT_TRUE(renderedX);
    EXPECT_TRUE(renderedDown);
    EXPECT_EQ( 0, counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 1, counter("GPUApisNoCPU.OpenGL") - gl );
    EXPECT_EQ( 1, counter("GPUApisNoCPU.OpenCL") - cl );
    EXPECT_FALSE( down->hasPersistentMessage() );
}

// The caches are cleared (Clear All Caches, which aborts only the viewers' renders) during an OpenCL action, before it
// compiles its kernel with OfxOpenCLProgramSuiteV1 (its Source, rendered in the action, waits for the test): the kernel
// is built on the device of the action's queue. It failed, as the program suite looked for a device that clearCaches()
// had just reset: compileProgram returned kOfxStatFailed to the plug-in, and the frame failed.
TEST_F(OpenCLRender, CachesClearedDuringAnActionKeepItsDevice)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kRenderLockInstanceSafe, kNatronTestPluginGenerator }) ) {
        return;
    }
    GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::OpenCL);
    ASSERT_TRUE(backend);
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr x = nodes.create(kRenderLockInstanceSafe);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(generator, x) );
    ASSERT_TRUE( connect(x, down) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) ); // X renders in the OpenCL action of down, before its kernel
    KnobDoublePtr fetchTime = std::dynamic_pointer_cast<KnobDouble>( x->getKnobByName("fetchTime") );
    KnobStringPtr waitFor = std::dynamic_pointer_cast<KnobString>( x->getKnobByName("waitFor") );
    ASSERT_TRUE(fetchTime && waitFor);
    // X's action at frame 1 waits until the test sets "RenderLock.Test.inRender" (10 s at most)
    fetchTime->setValue(1.);
    waitFor->setValue("Test");
    for (const char * c : { "RenderLock.InstanceSafe.inRender", "RenderLock.Test.inRender", "RenderLock.InstanceSafe.waitTimeout" }) {
        NatronTestPlugin::setCounter(c, 0);
    }
    const int cl = counter("GPUApis.OpenCL");
    const int cpu = counter("GPUApis.CPU");
    NatronTest::Watchdog watchdog("OpenCLRender.CachesClearedDuringAnActionKeepItsDevice");
    std::atomic<bool> renderedDown(false);
    {
        NatronTest::JoiningThread renderDown([&]() {
            renderedDown = bool( NatronTestPlugin::renderFrame(down, 1.) );
        });
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while ( (counter("RenderLock.InstanceSafe.inRender") == 0) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }
        EXPECT_EQ( 1, counter("RenderLock.InstanceSafe.inRender") ) << "X's action didn't start";
        backend->clearCaches();
        NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    }
    EXPECT_TRUE(renderedDown);
    EXPECT_EQ( 0, counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 1, counter("GPUApis.OpenCL") - cl ) << "the OpenCL action";
    EXPECT_EQ( 0, counter("GPUApis.CPU") - cpu ) << "rendered again on the CPU";
}

// Clear all caches releases the device memory that the OpenCL Devices keep idle between renders (HostSupport's buffer
// pools), also that of a Device a queue still uses: the Device was dropped from the backend, and kept its idle buffers
// until its last queue was given back.
TEST_F(OpenCLRender, ClearAllCachesReleasesIdleDeviceMemory)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    const int cl = counter("GPUApis.OpenCL");
    ASSERT_TRUE( NatronTestPlugin::renderFrame(node, 1.) );
    ASSERT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    EnabledDevicePools pools; // (after the render: the queues of its frame were given back)
    ASSERT_FALSE( pools.empty() );
    ASSERT_GT( pools.idle(), 0 ) << "the render's buffers are kept for the next renders";
    appPTR->clearAllCaches();
    EXPECT_EQ( 0, pools.idle() );
}

// The binaries of the programs that the plug-ins compile with OfxOpenCLProgramSuiteV1 are kept in the "OpenCL" folder
// of the disk caches (here the tests' own, given with --cache-dir), which Clear all caches empties. They were always in
// the user's cache location, whatever --cache-dir said, so that a test run read the user's binaries and its Clear all
// caches deleted them.
TEST_F(OpenCLRender, ProgramBinariesAreInTheDiskCacheFolder)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    // new Devices, which compile the kernel again (not from their memory), and no binary in the folder
    appPTR->clearAllCaches();
    const QDir dir( appPTR->getDiskCacheLocation() + QString::fromUtf8("/OpenCL") );
    const QStringList binaries = QStringList() << QString::fromUtf8("*.clbin");
    EXPECT_TRUE( dir.entryList(binaries, QDir::Files).isEmpty() ) << dir.path().toStdString();
    const int cl = counter("GPUApis.OpenCL");
    ASSERT_TRUE( NatronTestPlugin::renderFrame(node, 1.) );
    ASSERT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    EXPECT_FALSE( dir.entryList(binaries, QDir::Files).isEmpty() ) << "no program binary in " << dir.path().toStdString();
    appPTR->clearAllCaches();
    EXPECT_TRUE( dir.entryList(binaries, QDir::Files).isEmpty() ) << "Clear all caches left binaries in " << dir.path().toStdString();
}

// An OpenCL render that runs out of GPU memory (kOfxStatGPUOutOfMemory) renders again on the CPU, and its device gives
// back the memory it keeps idle, so that the next renders, the plug-in's own allocations included, get it (ofxGPURender.h:
// "the host may choose to free resources on the GPU"). Before, the failed render gave its buffers back to the pool,
// which kept them.
TEST_F(OpenCLRender, OutOfMemoryReleasesIdleDeviceMemory)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    const int cl = counter("GPUApis.OpenCL");
    ASSERT_TRUE( NatronTestPlugin::renderFrame(node, 1.) );
    ASSERT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    EnabledDevicePools pools;
    ASSERT_GT( pools.idle(), 0 ) << "the render's buffers are kept for the next renders";

    ASSERT_TRUE( setBool(node, "outOfMemory", true) );
    const int outOfMemory = counter("GPUApis.outOfMemory.OpenCL");
    const int cpu = counter("GPUApis.CPU");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 2.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.outOfMemory.OpenCL") - outOfMemory );
    EXPECT_EQ( 1, counter("GPUApis.CPU") - cpu );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
    EXPECT_EQ( 0, pools.idle() );
}

// When the system is short of memory, the memory pressure monitor also releases the device memory that the OpenCL
// Devices keep idle (system RAM on Apple silicon, integrated GPUs and CPU devices such as PoCL's). It trimmed only the
// node cache.
TEST_F(OpenCLRender, MemoryPressureReleasesIdleDeviceMemory)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    const int cl = counter("GPUApis.OpenCL");
    ASSERT_TRUE( NatronTestPlugin::renderFrame(node, 1.) );
    ASSERT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    EnabledDevicePools pools;
    ASSERT_GT( pools.idle(), 0 ) << "the render's buffers are kept for the next renders";
    {
        // (the monitor's thread looks at its source every second, and trims at most every kTrimInterval)
        NatronTest::ScopedMemoryPressure warn(eMemoryPressureLevelWarn);
        ASSERT_TRUE( warn.isValid() ) << "the node cache has a memory pressure monitor";
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + 3 * MemoryPressureMonitor::kTrimInterval;
        while ( (pools.idle() > 0) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(10) );
        }
    }
    EXPECT_EQ( 0, pools.idle() );
}

// Turning GPU Rendering off in the Preferences, or changing its devices, releases the device memory that its Devices keep
// idle between renders. They kept it until Clear all caches or the end of the session. Turning it off also drops its
// Devices, so that the buffers of the renders still running go with them: the next leases are on new Devices.
TEST_F(OpenCLRender, GPUPreferencesReleaseIdleDeviceMemory)
{
    if ( !canRunTest() ) {
        return;
    }
    Settings* settings = appPTR->getCurrentSettings().get();
    GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::OpenCL);
    ASSERT_TRUE(backend);
    const std::vector<int> savedEnabled = backend->enabledDevices();
    ASSERT_FALSE( savedEnabled.empty() );
    KnobStringPtr stored = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName("openCLDevices") );
    KnobChoicePtr enable = std::dynamic_pointer_cast<KnobChoice>( settings->getKnobByName("enableGPURendering") );
    KnobBoolPtr device = std::dynamic_pointer_cast<KnobBool>( settings->getKnobByName( "openCLDevice" + std::to_string(savedEnabled[0]) ) );
    ASSERT_TRUE(stored && enable && device);
    const std::string saved = stored->getValue();
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    const int cl = counter("GPUApis.OpenCL");

    // GPU Rendering: Disabled
    ASSERT_TRUE( NatronTestPlugin::renderFrame(node, 1.) );
    ASSERT_EQ( 1, counter("GPUApis.OpenCL") - cl );
    {
        EnabledDevicePools pools;
        ASSERT_GT( pools.idle(), 0 ) << "the render's buffers are kept for the next renders";
        enable->setValue( (int)Settings::eEnableOpenGLDisabled );
        EXPECT_EQ( 0, pools.idle() ) << "GPU Rendering turned off";
        const EnabledDevicePools after;
        EXPECT_FALSE( after.empty() );
        for (const OFX::Host::OpenCL::Device * d : after.devices() ) {
            const std::vector<const OFX::Host::OpenCL::Device*> before = pools.devices();
            EXPECT_EQ( before.end(), std::find(before.begin(), before.end(), d) ) << "the Devices were dropped";
        }
        enable->setValue( (int)Settings::eEnableOpenGLEnabled );
    }

    // a device checkbox
    ASSERT_TRUE( NatronTestPlugin::renderFrame(node, 2.) );
    ASSERT_EQ( 2, counter("GPUApis.OpenCL") - cl );
    {
        EnabledDevicePools pools;
        ASSERT_GT( pools.idle(), 0 );
        // (none checked: the default device, the same one on a single-device machine such as the CI's: any device
        // change trims)
        device->setValue(false);
        EXPECT_EQ( 0, pools.idle() ) << "a device unchecked";
    }
    stored->setValue(saved);
    settings->restoreGPUDevices(GPUApi::OpenCL);
    EXPECT_EQ( savedEnabled, backend->enabledDevices() );
}

// A stored device that is gone is reported in the error log: the other devices chosen render, or the default device
// (the first usable one) when none of them is left. The report said "the default device" in both cases.
TEST_F(OpenCLRender, StoredDeviceGone)
{
    if ( !canRunTest() ) {
        return;
    }
    Settings* settings = appPTR->getCurrentSettings().get();
    KnobStringPtr stored = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName("openCLDevices") );
    ASSERT_TRUE(stored);
    GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::OpenCL);
    ASSERT_TRUE(backend);
    const std::vector<int> savedEnabled = backend->enabledDevices();
    ASSERT_FALSE( savedEnabled.empty() );
    const std::string saved = stored->getValue();
    const std::string key = backend->devices()[savedEnabled[0]].key;
    // the error-log reports of the missing device, ending with the given text
    const auto reports = [](const char* end) {
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        int n = 0;
        for (const LogEntry& e : log) {
            n += ( e.message.contains( QString::fromUtf8("opencl:Gone:Missing device") ) && e.message.endsWith( QString::fromUtf8(end) ) ) ? 1 : 0;
        }

        return n;
    };
    const int others = reports("rendering on the other devices chosen.");
    const int defaults = reports("rendering on the default device.");

    stored->setValue(key + "\nopencl:Gone:Missing device");
    settings->restoreGPUDevices(GPUApi::OpenCL);
    EXPECT_EQ( std::vector<int> { savedEnabled[0] }, backend->enabledDevices() ) << "the other device chosen";
    EXPECT_EQ( 1, reports("rendering on the other devices chosen.") - others );
    EXPECT_EQ( 0, reports("rendering on the default device.") - defaults );

    stored->setValue("opencl:Gone:Missing device");
    settings->restoreGPUDevices(GPUApi::OpenCL);
    EXPECT_EQ( 1u, backend->enabledDevices().size() ) << "the default device";
    EXPECT_EQ( 1, reports("rendering on the default device.") - defaults );

    stored->setValue(saved);
    settings->restoreGPUDevices(GPUApi::OpenCL);
    EXPECT_EQ( savedEnabled, backend->enabledDevices() );
}

// A plug-in that can't render on the CPU, when the devices of its APIs are disabled after an error: the message says to
// restart Natron, not to look in the Preferences, where the API is still on
TEST_F(OpenCLRender, NoCPUAndDisabledDeviceSaysToRestart)
{
    if (!canRunTest() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPUNoGL })) {
        return;
    }
    OpenCLOnly prefs;
    DisabledDevicesScope devices;
    for (GPUApi api : { GPUApi::OpenCL, GPUApi::Metal, GPUApi::CUDA }) {
        devices.disable(api);
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApisNoCPUNoGL);
    ASSERT_TRUE(node);
    testing::internal::CaptureStdout();
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    const std::string out = testing::internal::GetCapturedStdout();
    EXPECT_NE( std::string::npos, out.find("needs OpenCL rendering, which Natron stopped using after an error") ) << out;
}

// A device disabled after an error doesn't count in the choice of the nodes that render on the GPU only between GPU nodes
// (GPUOnlyInChain.h): their neighbours render with the next API from the next frame on, and so do they. They used to
// render on the CPU until Natron restarted, between two OpenGL nodes
TEST_F(OpenCLRender, OnlyBetweenNodesOfTheNextAPIOnceTheDeviceIsDisabled)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() || !NatronTestPlugin::requireTestPlugins({ kGPUApisInChain }) ) {
        return;
    }
    NoMetalNorCUDA before;
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, GPUApi::OpenCL);
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, GPUApi::OpenGL);
    NatronTest::NodeScope nodes;
    NodePtr input = nodes.create(kGPUApis);
    NodePtr light = nodes.create(kGPUApisInChain);
    NodePtr root = nodes.create(kGPUApis);
    ASSERT_TRUE( input && light && root && light->connectInput(input, 0) && root->connectInput(light, 0) );
    DisabledDevicesScope devices;
    for (const char* api : { "OpenCL", "OpenGL" }) {
        SCOPED_TRACE(api);
        appPTR->clearAllCaches();
        const std::string name = std::string("GPUApisInChain.") + api;
        const int onGPU = counter(name), onCPU = counter("GPUApisInChain.CPU");
        EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(root, 1.) ) );
        EXPECT_EQ( 1, counter(name) - onGPU );
        EXPECT_EQ( 0, counter("GPUApisInChain.CPU") - onCPU );
        devices.disable(GPUApi::OpenCL);
    }
}

// A faulty kernel can break OpenCL for the whole process: every later command fails (Device::usable(), ofxhOpenCLDevice.h).
// The render that got the error renders again on the CPU, the device is disabled for the session, and the next renders
// don't try it. One clFinish that fails alone (a passing shortage of memory) doesn't disable it
TEST_F(OpenCLRender, BrokenOpenCLDisablesTheDevice)
{
    if ( !canRunTest() ) {
        return;
    }
    OpenCLOnly prefs;
    GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::OpenCL);
    ASSERT_TRUE(backend);
    const std::vector<int> savedEnabled = backend->enabledDevices();
    ASSERT_FALSE( savedEnabled.empty() );
    {
        FailingFinishScope driver; // (the machine's driver, with a clFinish that fails on demand)
        ASSERT_TRUE( driver.ok() );
        backend->setEnabledDevices({ savedEnabled[0] });
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(kGPUApis);
        ASSERT_TRUE(node);
        // the OpenCL and the CPU renders of frame t
        const auto renders = [&node](double t) {
            const int openCL = counter("GPUApis.OpenCL"), cpu = counter("GPUApis.CPU");
            EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(node, t) ) ) << "frame " << t;

            return std::make_pair(counter("GPUApis.OpenCL") - openCL, counter("GPUApis.CPU") - cpu);
        };
        EXPECT_EQ( std::make_pair(1, 0), renders(1.) );

        FailingFinishScope::failNext(1);
        EXPECT_EQ( std::make_pair(1, 1), renders(2.) ) << "rendered again on the CPU";
        EXPECT_FALSE( backend->isDisabled(savedEnabled[0]) );
        EXPECT_EQ( std::make_pair(1, 0), renders(3.) ) << "the device still renders";

        FailingFinishScope::failNext(1000);
        EXPECT_EQ( std::make_pair(1, 1), renders(4.) );
        EXPECT_TRUE( backend->isDisabled(savedEnabled[0]) );
        EXPECT_EQ( std::make_pair(0, 1), renders(5.) ) << "OpenCL isn't tried again";
    }
    backend->setEnabledDevices(savedEnabled);
}

// The plug-in lock of an Unsafe plug-in is released while its OpenCL action waits for a render upstream, as on the CPU
// (only an OpenGL action keeps it: it holds a context). Generator -> U1 (Unsafe plug-in P, OpenCL) -> S (Instance-safe,
// CPU) -> U2 (P, OpenCL), with two frames rendered at the same time (OfxRenderLock.LockOfInstanceSafeNode, with
// OpenCL):
// - the render of frame 2 holds the lock of S in the action of S, which fetches a frame of U1: that needs P's lock;
// - the render of frame 1 holds P's lock in the OpenCL action of U2, which fetches a frame of S: that needs the lock
//   of S.
// U1(102), a frame at another time than the one rendered, must be cached, so it renders on the CPU (GPU outputs aren't
// cached): the render of frame 2 needs P's lock on the CPU while the render of frame 1 is in the OpenCL action of U2.
// With P's lock kept in the OpenCL action, the two renders waited for each other; when the OpenCL action refused to
// wait, U2 rendered frame 1 again on the CPU.
TEST_F(OpenCLRender, UnsafePluginLockReleasedInItsAction)
{
    if ( !canRunTest() ||
         !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kRenderLockUnsafeCL, kRenderLockInstanceSafe }) ) {
        return;
    }
    for (const char * label : { "UnsafeCL", "InstanceSafe" }) {
        for (const char * c : { ".inRender", ".waitTimeout", ".fetched", ".overlap", ".concurrent" }) {
            NatronTestPlugin::setCounter(std::string("RenderLock.") + label + c, 0);
        }
    }
    OpenCLOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr u1 = nodes.create(kRenderLockUnsafeCL);
    NodePtr s = nodes.create(kRenderLockInstanceSafe);
    NodePtr u2 = nodes.create(kRenderLockUnsafeCL);
    ASSERT_TRUE( connect(generator, u1) );
    ASSERT_TRUE( connect(u1, s) );
    ASSERT_TRUE( connect(s, u2) );
    KnobDoublePtr sFetchTime = std::dynamic_pointer_cast<KnobDouble>( s->getKnobByName("fetchTime") );
    KnobStringPtr sWaitFor = std::dynamic_pointer_cast<KnobString>( s->getKnobByName("waitFor") );
    KnobDoublePtr u2FetchTime = std::dynamic_pointer_cast<KnobDouble>( u2->getKnobByName("fetchTime") );
    ASSERT_TRUE(sFetchTime && sWaitFor && u2FetchTime);
    sFetchTime->setValue(2.);
    sWaitFor->setValue("UnsafeCL");
    u2FetchTime->setValue(1.);

    // the images that the two renders need before they take the lock of S and P's lock, in the cache (S(1), on the
    // CPU) or rendered by the first render before the second one starts (U1(2): an OpenCL output isn't cached); the
    // cache sees no memory pressure, so that it keeps S(1)
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    ImagePtr sFrame1 = NatronTestPlugin::renderFrame(s, 1.);
    ASSERT_TRUE( bool(sFrame1) );
    // the OpenCL and CPU renders of P by frame, from here
    const auto clRenders = [](int time) {
        return counter( "RenderLock.UnsafeCL.clRenders." + std::to_string(time) );
    };
    const auto cpuRenders = [](int time) {
        return counter( "RenderLock.UnsafeCL.cpuRenders." + std::to_string(time) );
    };
    for (int time : { 1, 2, 101, 102 }) {
        for (const char * c : { ".clRenders.", ".cpuRenders." }) {
            NatronTestPlugin::setCounter("RenderLock.UnsafeCL" + std::string(c) + std::to_string(time), 0);
        }
    }

    NatronTest::Watchdog watchdog("OpenCLRender.UnsafePluginLockReleasedInItsAction");
    std::atomic<bool> rendered1(false), rendered2(false);
    {
        // frame 2: holds the lock of S in the action of S, until the render of frame 1 is in the action of U2
        NatronTest::JoiningThread render2([&]() {
            rendered2 = bool( NatronTestPlugin::renderFrame(u2, 2.) );
        });
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while ( (counter("RenderLock.InstanceSafe.inRender") == 0) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }
        ASSERT_EQ( 1, counter("RenderLock.InstanceSafe.inRender") ) << "the action of S didn't start";
        // frame 1: holds P's lock in the OpenCL action of U2
        NatronTest::JoiningThread render1([&]() {
            rendered1 = bool( NatronTestPlugin::renderFrame(u2, 1.) );
        });
    }
    std::string byFrame; // for the failure messages
    for (int time : { 1, 2, 101, 102 }) {
        byFrame += " " + std::to_string(time) + ":" + std::to_string( clRenders(time) ) + "/" + std::to_string( cpuRenders(time) );
    }
    SCOPED_TRACE("OpenCL/CPU renders of P by frame:" + byFrame);
    EXPECT_TRUE(rendered1);
    EXPECT_TRUE(rendered2);
    EXPECT_EQ( 0, counter("RenderLock.UnsafeCL.waitTimeout") );
    EXPECT_EQ( 0, counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 1, counter("RenderLock.UnsafeCL.fetched") ) << "U2(1) fetched S(101)";
    EXPECT_EQ( 1, counter("RenderLock.InstanceSafe.fetched") ) << "S(2) fetched U1(102)";
    EXPECT_EQ( 1, clRenders(1) ) << "U2(1) with OpenCL";
    EXPECT_EQ( 0, cpuRenders(1) ) << "U2(1) rendered again on the CPU";
    EXPECT_LE( 1, clRenders(2) ) << "U2(2) (and U1(2)) with OpenCL";
    EXPECT_EQ( 0, cpuRenders(2) );
    EXPECT_EQ( 1, cpuRenders(102) ) << "U1(102), cached, on the CPU";
    // the code of the Unsafe plug-in never ran on two threads at the same time, and no instance rendered twice at once
    EXPECT_EQ( 0, counter("RenderLock.UnsafeCL.concurrent") );
    EXPECT_EQ( 0, counter("RenderLock.UnsafeCL.overlap") );
    EXPECT_EQ( 0, counter("RenderLock.InstanceSafe.overlap") );
}

// A project of Natron 2.5 has only the node's enableGPURendering (the GPU API order is saved only when the node has its
// own): each of its values loads as saved, and allows or refuses the GPU as before.
TEST_F(OpenCLRender, OldProjectsKeepTheirNodeSetting)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kGPUApis }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (int v = 0; v < 3; ++v) {
        project->resetProject();
        NodePtr node = NatronTest::createNode(kGPUApis);
        ASSERT_TRUE(node);
        const std::string name = node->getScriptName_mt_safe();
        KnobChoicePtr gpu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("enableGPURendering") );
        ASSERT_TRUE(gpu);
        gpu->setValue(v);
        const QString file = QString::fromUtf8("old%1.ntp").arg(v);
        ASSERT_TRUE( project->saveProject_imp(dir, file, false, false, 0, 0, eProjectFileFormatText) );

        project->resetProject();
        ASSERT_TRUE( project->loadProject(dir, file) );
        NodePtr loaded = project->getNodeByName(name);
        ASSERT_TRUE(loaded) << v;
        gpu = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("enableGPURendering") );
        ASSERT_TRUE(gpu);
        EXPECT_EQ( v, gpu->getValue() );
        KnobStringPtr order = std::dynamic_pointer_cast<KnobString>( loaded->getKnobByName(kGPUApiOrderKnobName) );
        ASSERT_TRUE(order);
        EXPECT_EQ( "", order->getValue() );
        // Enabled (0), Disabled (1), Disabled If Background (2): the node allows the APIs as before
        const bool allowed = (v == 0) || ( (v == 2) && !appPTR->isBackground() );
        EXPECT_EQ( allowed, loaded->isGPURenderingAllowedByNode() ) << v;
    }
    project->resetProject();
}
