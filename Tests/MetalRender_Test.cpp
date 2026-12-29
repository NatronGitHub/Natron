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

// Functional tests of Metal renders (macOS), with net.natron.test.GPUApis and GPUApisNoCPU
// (Tests/OfxTestPlugin/NatronTestPluginGPUApis.cpp and its Metal part NatronTestPluginGPUApisMetal.mm), whose pixels
// say which API rendered each node (RGB: Metal buffers and Metal textures have their own values) and the node upstream
// of it (alpha): Metal comes first in the order of the APIs, and a node renders with it when every level allows it,
// else with the next API or the CPU; Metal buffers by default, textures with "Prefer Metal textures", except for an
// output larger than a Metal texture; a render that fails with Metal renders again without it, or fails if the plug-in
// can't render on the CPU; images go between Metal nodes, and between Metal and OpenGL nodes, through host memory; a
// Metal node rendered during the action of another one (nested, on its own queue) and a fetch on a thread of the
// multi-thread suite see their own images; a stored device that is gone gives the default device, with a warning, and
// one whose registryID changed is found by its name; what a GPU render (Metal, OpenCL or OpenGL) autoreleases on
// Natron's threads is released when the render ends. They are skipped without a Metal device (a CI virtual machine may
// have none), except the device-identity test, which needs none. Not compiled on the other OSes.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <iostream>
#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPURender.h"
#include "Engine/GPURenderMetal.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/RectI.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "OfxTestPlugin/NatronTestPluginGPUApis.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

#define kGPUApis "net.natron.test.GPUApis"
#define kGPUApisNoCPU "net.natron.test.GPUApisNoCPU"
#define kGPUApisNoCPUTiles "net.natron.test.GPUApisNoCPUTiles"
#define kNatronTestPluginRamp "net.natron.test.Ramp"
#define kParamRoD "net.natron.test.ParamRoD"

// (not compiled without Metal: on the other OSes, its tests could never run)
#ifdef NATRON_HAVE_METAL

namespace {
const double kTolerance = 1e-5;

// false, and the test is skipped, if Metal rendering can't be used (no Metal device, e.g. a virtual machine)
bool
requireMetalRendering()
{
    const GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::Metal);
    if (!backend) {
        NatronTest::skip("this build has no Metal rendering");

        return false;
    }
    if ( !backend->hasUsableDevice() ) {
        NatronTest::skip("no Metal device");

        return false;
    }

    return true;
}

bool
canRunTest()
{
    // the device first: without Metal or OpenGL at startup, the plug-in scan doesn't offer GPUApisNoCPU
    return requireMetalRendering() && NatronTestPlugin::requireTestPlugins({ kGPUApis, kGPUApisNoCPU });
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

// Metal on, the other APIs off in the Preferences (so that the next API is the CPU), for the lifetime of the object
struct MetalOnly
{
    NatronTest::ScopedGPURendering metal{ Settings::eEnableOpenGLEnabled, "enableMetalRendering" };
    NatronTest::ScopedGPURendering openCL{ Settings::eEnableOpenGLDisabled, "enableOpenCLRendering" };
    NatronTest::ScopedGPURendering openGL{ Settings::eEnableOpenGLDisabled, "enableOpenGLRendering" };
};

// a boolean Preference, set for the lifetime of the object
class ScopedBoolPreference
{
public:
    ScopedBoolPreference(const char* name,
                         bool value)
        : _knob( std::dynamic_pointer_cast<KnobBool>( appPTR->getCurrentSettings()->getKnobByName(name) ) )
    {
        if (_knob) {
            _saved = _knob->getValue();
            _knob->setValue(value);
        }
    }

    ~ScopedBoolPreference()
    {
        if (_knob) {
            _knob->setValue(_saved);
        }
    }

    ScopedBoolPreference(const ScopedBoolPreference&) = delete;
    ScopedBoolPreference& operator=(const ScopedBoolPreference&) = delete;

    bool ok() const { return (bool)_knob; }

private:
    KnobBoolPtr _knob;
    bool _saved = false;
};
} // anon namespace

// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest)
class MetalRender
    : public NatronTestPlugin::NoImageLeftTest
{
};

// Every level allows Metal: the node renders with it (buffers); its Metal checkbox, the Preferences, the plug-in's
// switch and the project's GPU Rendering each refuse it: the CPU (the other APIs are off)
TEST_F(MetalRender, LevelsAllowMetal)
{
    if ( !canRunTest() ) {
        return;
    }
    MetalOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->getKnobByName("enableMetalRendering") ) << "the node's Metal checkbox";
    {
        // no CUDA on macOS: the node has a GPU API, so the CUDA checkbox is kept for the projects of the other OSes,
        // hidden
        KnobIPtr cudaKnob = node->getKnobByName("enableCUDARendering");
        ASSERT_TRUE(cudaKnob) << "the node's CUDA checkbox, kept on macOS";
        EXPECT_TRUE( cudaKnob->getIsSecret() ) << "no CUDA on macOS: hidden";
    }

    const int metal = counter("GPUApis.Metal");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.Metal") - metal );
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance ) << "Metal buffers";
    EXPECT_NEAR( 1., value(image, 10, 10, 3), kTolerance ) << "no Source";

    // the node's checkbox
    ASSERT_TRUE( setBool(node, "enableMetalRendering", false) );
    image = NatronTestPlugin::renderFrame(node, 2.);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );
    ASSERT_TRUE( setBool(node, "enableMetalRendering", true) );

    // the plug-in's switch (Preferences > Plug-ins)
    Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(kGPUApis), -1, -1, false);
    ASSERT_TRUE(plugin);
    ASSERT_TRUE( plugin->isGPUApiEnabled(GPUApi::Metal) );
    plugin->setGPUApiEnabled(GPUApi::Metal, false);
    image = NatronTestPlugin::renderFrame(node, 3.);
    plugin->setGPUApiEnabled(GPUApi::Metal, true);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the project (Project Settings > GPU Rendering: Disabled)
    KnobChoicePtr project = std::dynamic_pointer_cast<KnobChoice>( node->getApp()->getProject()->getKnobByName("gpuRendering") );
    ASSERT_TRUE(project);
    project->setValue(1);
    image = NatronTestPlugin::renderFrame(node, 4.);
    project->setValue(0);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the node's GPU Rendering (Disabled)
    KnobChoicePtr nodeGPU = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("enableGPURendering") );
    ASSERT_TRUE(nodeGPU);
    nodeGPU->setValue(1);
    image = NatronTestPlugin::renderFrame(node, 5.);
    nodeGPU->setValue(0);
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // the Preferences
    {
        NatronTest::ScopedGPURendering off(Settings::eEnableOpenGLDisabled, "enableMetalRendering");
        image = NatronTestPlugin::renderFrame(node, 6.);
    }
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    // and Metal again
    image = NatronTestPlugin::renderFrame(node, 7.);
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance );
}

// Metal comes first: a plug-in that supports Metal, OpenCL and OpenGL renders with Metal; with its Metal checkbox off,
// with the next API (OpenCL if this Mac has an OpenCL GPU, else OpenGL); with OpenCL off too, with OpenGL
TEST_F(MetalRender, MetalFirst)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedGPURendering metal(Settings::eEnableOpenGLEnabled, "enableMetalRendering");
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLEnabled, "enableOpenCLRendering");
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, "enableOpenGLRendering");
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance );

    ASSERT_TRUE( setBool(node, "enableMetalRendering", false) );
    const GPUApiBackend* cl = appPTR->getGPUBackend(GPUApi::OpenCL);
    image = NatronTestPlugin::renderFrame(node, 2.);
    EXPECT_NEAR( (cl && cl->hasUsableDevice() ) ? kNatronTestGPUApisOpenCL : kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance );

    if ( node->getKnobByName("enableOpenCLRendering") ) {
        ASSERT_TRUE( setBool(node, "enableOpenCLRendering", false) );
    }
    image = NatronTestPlugin::renderFrame(node, 3.);
    EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance );
}

// Metal buffers by default; "Prefer Metal textures": textures, except for an output wider than a Metal texture
// (16384), which renders with buffers rather than on the CPU (HostSupport refuses a larger texture, and the render
// would be retried without Metal)
TEST_F(MetalRender, BuffersOrTextures)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kParamRoD }) ) {
        return;
    }
    MetalOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE(node);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance ) << "buffers by default";

    ScopedBoolPreference textures("preferMetalTextures", true);
    ASSERT_TRUE( textures.ok() );
    const int t = counter("GPUApis.MetalTextures");
    image = NatronTestPlugin::renderFrame(node, 2.);
    EXPECT_EQ( 1, counter("GPUApis.MetalTextures") - t );
    EXPECT_NEAR( kNatronTestGPUApisMetalTextures, value(image, 10, 10, 0), kTolerance ) << "textures";
    EXPECT_NEAR( 1., value(image, 10, 10, 3), kTolerance );

    // a Source, and so an output, of 16400 x 2 pixels (the plug-in renders without tiles: its whole region of
    // definition)
    NodePtr big = nodes.create(kParamRoD);
    ASSERT_TRUE(big);
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( big->getKnobByName("size") );
    KnobDoublePtr height = std::dynamic_pointer_cast<KnobDouble>( big->getKnobByName("height") );
    ASSERT_TRUE(size && height);
    size->setValue(16400.);
    height->setValue(2.);
    ASSERT_TRUE( connect(big, node) );
    const int cpu = counter("GPUApis.CPU");
    image = NatronTestPlugin::renderFrame(node, 3.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 0, counter("GPUApis.CPU") - cpu ) << "not on the CPU";
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 16390, 1, 0), kTolerance ) << "buffers for a texture too large";
    EXPECT_NEAR( 0., value(image, 16390, 1, 3), kTolerance ) << "the red of Source";

    // 16384 pixels: textures again
    size->setValue(16384.);
    image = NatronTestPlugin::renderFrame(node, 4.);
    EXPECT_NEAR( kNatronTestGPUApisMetalTextures, value(image, 16380, 1, 0), kTolerance ) << "the largest texture";
}

// The pixels of the render window that the plug-in doesn't write are 0 in every channel, with Metal buffers and
// textures: HostSupport clears the output on the device (a clear pass of the texture, or a clear of the shared
// buffer) instead of uploading Natron's output image (https://github.com/NatronGitHub/openfx/pull/635). The plug-in
// writes only the left half of the window (leftHalfOnly).
TEST_F(MetalRender, UnwrittenOutputPixelsAreZero)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kGPUApisNoCPUTiles, kNatronTestPluginRamp }) ) {
        return;
    }
    MetalOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr ramp = nodes.create(kNatronTestPluginRamp);
    NodePtr gpu = nodes.create(kGPUApisNoCPUTiles);
    ASSERT_TRUE( connect(ramp, gpu) ) << "Source gives the plug-in its region of definition";
    ASSERT_TRUE( setBool(gpu, "leftHalfOnly", true) );
    const RectI window(100, 50, 300, 150);
    for (int textures = 0; textures < 2; ++textures) {
        SCOPED_TRACE(textures ? "textures" : "buffers");
        ScopedBoolPreference prefer("preferMetalTextures", textures != 0);
        ASSERT_TRUE( prefer.ok() );
        appPTR->clearAllCaches();
        ImagePtr image = NatronTestPlugin::renderFrame(gpu, 1. + textures, true, AbortableRenderInfoPtr(), &window);
        ASSERT_TRUE(image) << "the render failed";
        const float api = textures ? kNatronTestGPUApisMetalTextures : kNatronTestGPUApisMetal;
        const int written[][2] = { { 100, 50 }, { 150, 100 }, { 199, 149 } };
        for (const int (&p)[2] : written) {
            EXPECT_NEAR( api, value(image, p[0], p[1], 0), kTolerance ) << "(" << p[0] << ", " << p[1] << ")";
        }
        const int unwritten[][2] = { { 200, 50 }, { 250, 100 }, { 299, 149 } };
        for (const int (&p)[2] : unwritten) {
            for (int c = 0; c < 4; ++c) {
                EXPECT_EQ( 0.f, value(image, p[0], p[1], c) ) << "(" << p[0] << ", " << p[1] << ") channel " << c;
            }
        }
    }
}

// kOfxStatGPURenderFailed from the Metal render: the node renders again without Metal, with the next API (OpenGL),
// or the CPU when OpenGL is off; a plug-in that can't render on the CPU fails, and so does its render
TEST_F(MetalRender, FailedRenderIsRetriedWithoutMetal)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    if ( appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering) && !appPTR->getOpenGLRenderers().empty() ) {
        NatronTest::ScopedGPURendering metal(Settings::eEnableOpenGLEnabled, "enableMetalRendering");
        NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLDisabled, "enableOpenCLRendering");
        NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, "enableOpenGLRendering");
        NodePtr node = nodes.create(kGPUApis);
        ASSERT_TRUE( setBool(node, "failMetal", true) );
        const int failed = counter("GPUApis.failed.Metal");
        ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
        EXPECT_EQ( 1, counter("GPUApis.failed.Metal") - failed );
        EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance ) << "the next API";
    } else {
        NatronTest::skipPart("no OpenGL renderer: the retry with the next API");
    }

    MetalOnly prefs;
    NodePtr node = nodes.create(kGPUApis);
    ASSERT_TRUE( setBool(node, "failMetal", true) );
    const int failed = counter("GPUApis.failed.Metal");
    const int cpu = counter("GPUApis.CPU");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    ASSERT_TRUE(image);
    EXPECT_EQ( 1, counter("GPUApis.failed.Metal") - failed );
    EXPECT_EQ( 1, counter("GPUApis.CPU") - cpu );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 0), kTolerance );

    NodePtr noCPU = nodes.create(kGPUApisNoCPU);
    ASSERT_TRUE(noCPU);
    image = NatronTestPlugin::renderFrame(noCPU, 1.);
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance ) << "renders with Metal";
    ASSERT_TRUE( setBool(noCPU, "failMetal", true) );
    const int noCPUFailed = counter("GPUApisNoCPU.failed.Metal");
    const int noCPUCPU = counter("GPUApisNoCPU.CPU");
    image = NatronTestPlugin::renderFrame(noCPU, 2.);
    EXPECT_EQ( 1, counter("GPUApisNoCPU.failed.Metal") - noCPUFailed );
    EXPECT_EQ( 0, counter("GPUApisNoCPU.CPU") - noCPUCPU ) << "never on the CPU";
    EXPECT_FALSE(image) << "no CPU render: the render fails";
}

// Mixed Metal and OpenGL trees, through host memory: Metal -> OpenGL and OpenGL -> Metal, the node upstream rendered
// before the action of the one downstream, then during it (nested: an OpenGL context taken while the thread holds a
// Metal queue, and a Metal queue taken while it holds an OpenGL context); and Metal -> Metal, nested (the node upstream
// on a second queue of the frame's device)
TEST_F(MetalRender, MixedMetalAndOpenGL)
{
    if ( !canRunTest() || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedGPURendering metal(Settings::eEnableOpenGLEnabled, "enableMetalRendering");
    NatronTest::ScopedGPURendering openCL(Settings::eEnableOpenGLDisabled, "enableOpenCLRendering");
    NatronTest::ScopedGPURendering openGL(Settings::eEnableOpenGLEnabled, "enableOpenGLRendering");
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );

    for (int late = 0; late < 2; ++late) {
        const double t = 1. + 10. * late;
        ASSERT_TRUE( setBool(down, "lateFetch", late != 0) );
        ASSERT_TRUE( setBool(up, "enableMetalRendering", true) );
        ASSERT_TRUE( setBool(down, "enableMetalRendering", false) );
        ImagePtr image = NatronTestPlugin::renderFrame(down, t);
        EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 0), kTolerance ) << late;
        EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 3), kTolerance ) << "Metal upstream of OpenGL " << late;

        ASSERT_TRUE( setBool(up, "enableMetalRendering", false) );
        ASSERT_TRUE( setBool(down, "enableMetalRendering", true) );
        image = NatronTestPlugin::renderFrame(down, t + 1.);
        EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance ) << late;
        EXPECT_NEAR( kNatronTestGPUApisOpenGL, value(image, 10, 10, 3), kTolerance ) << "OpenGL upstream of Metal " << late;

        ASSERT_TRUE( setBool(up, "enableMetalRendering", true) );
        const int m = counter("GPUApis.Metal");
        image = NatronTestPlugin::renderFrame(down, t + 2.);
        EXPECT_EQ( 2, counter("GPUApis.Metal") - m ) << "both with Metal " << late;
        EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance ) << late;
        EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 3), kTolerance ) << "Metal upstream of Metal " << late;
    }
}

// Source fetched on a thread of the multi-thread suite during a Metal render: the fetch gets the session's Metal
// image (no failed fetch), the node upstream rendering there on the CPU (no GPU API renders on those threads)
TEST_F(MetalRender, ThreadedFetch)
{
    if ( !canRunTest() ) {
        return;
    }
    MetalOnly prefs;
    NatronTest::NodeScope nodes;
    NodePtr up = nodes.create(kGPUApis);
    NodePtr down = nodes.create(kGPUApis);
    ASSERT_TRUE( connect(up, down) );
    ASSERT_TRUE( setBool(down, "lateFetch", true) );
    ASSERT_TRUE( setBool(down, "threadedFetch", true) );
    const int fetchFailed = counter("GPUApis.fetchFailed");
    ImagePtr image = NatronTestPlugin::renderFrame(down, 1.);
    EXPECT_EQ( 0, counter("GPUApis.fetchFailed") - fetchFailed );
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance );
    EXPECT_NEAR( kNatronTestGPUApisCPU, value(image, 10, 10, 3), kTolerance ) << "rendered on a thread of the multi-thread suite";
}

// Metal, and Apple's OpenCL and OpenGL drivers, which run on Metal, autorelease objects on the calling thread, and
// Natron's threads have no autorelease pool of their own: each GPU render runs in one (GPUAutoreleasePool; openfx
// HostSupport's guide: "a host keeps one around each render on its render threads, for its OpenCL and OpenGL renders
// too"), so that what it autoreleases, on its thread and on the threads of the multi-thread suite (threadedFetch), is
// released when it ends rather than when the thread ends. The plug-in autoreleases an object at the start of each GPU
// render action, outside any pool of its own (natronTestGPUApisAutorelease). Each API is tested if it has a device.
TEST_F(MetalRender, AutoreleasedObjectsReleasedWhenTheGPURenderEnds)
{
    if ( !canRunTest() ) {
        return;
    }
    struct Api
    {
        GPUApi api;
        const char* name; // the counter of the plug-in's render actions with the API
    };
    const Api apis[] = { { GPUApi::Metal, "Metal" }, { GPUApi::OpenCL, "OpenCL" }, { GPUApi::OpenGL, "OpenGL" } };
    double t = 1.;
    int tested = 0;
    for (const Api& a : apis) {
        const GPUApiBackend* backend = appPTR->getGPUBackend(a.api);
        if ( !backend || !backend->hasUsableDevice() ) {
            std::cout << "(" << a.name << ": no device, not tested)" << std::endl;
            continue;
        }
        ++tested;
        const Settings::EnableOpenGLEnum on = Settings::eEnableOpenGLEnabled, off = Settings::eEnableOpenGLDisabled;
        NatronTest::ScopedGPURendering metal( (a.api == GPUApi::Metal) ? on : off, "enableMetalRendering" );
        NatronTest::ScopedGPURendering openCL( (a.api == GPUApi::OpenCL) ? on : off, "enableOpenCLRendering" );
        NatronTest::ScopedGPURendering openGL( (a.api == GPUApi::OpenGL) ? on : off, "enableOpenGLRendering" );
        NatronTest::NodeScope nodes;
        NodePtr up = nodes.create(kGPUApis);
        NodePtr down = nodes.create(kGPUApis);
        ASSERT_TRUE( connect(up, down) );
        for (int threaded = 0; threaded < 2; ++threaded) {
            ASSERT_TRUE( setBool(down, "lateFetch", threaded != 0) );
            ASSERT_TRUE( setBool(down, "threadedFetch", threaded != 0) );
            const int renders = counter( std::string("GPUApis.") + a.name );
            const int autoreleased = counter("GPUApis.autoreleased");
            const int drained = counter("GPUApis.autoreleaseDrained");
            ImagePtr image = NatronTestPlugin::renderFrame(down, t);
            t += 1.;
            ASSERT_TRUE(image) << a.name << " " << threaded;
            // (both nodes, or with threadedFetch, down only where up renders on the CPU on the fetch thread)
            const int gpuRenders = counter( std::string("GPUApis.") + a.name ) - renders;
            EXPECT_GE(gpuRenders, 1) << a.name << " " << threaded;
            const int n = counter("GPUApis.autoreleased") - autoreleased;
            EXPECT_EQ(gpuRenders + threaded, n) << a.name << " " << threaded << ": an object per render, and one on the fetch thread";
            EXPECT_EQ( n, counter("GPUApis.autoreleaseDrained") - drained ) << a.name << " " << threaded << ": released";
        }
    }
    EXPECT_GT(tested, 0);
}

// A stored device that is gone: the default device renders, with a warning in the error log; a stored device whose
// registryID changed (after a restart) but whose name is this Mac's device: that device, without a warning
TEST_F(MetalRender, StoredDeviceGone)
{
    if ( !canRunTest() ) {
        return;
    }
    MetalOnly prefs;
    Settings* settings = appPTR->getCurrentSettings().get();
    KnobStringPtr stored = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName("metalDevices") );
    ASSERT_TRUE(stored);
    GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::Metal);
    ASSERT_TRUE(backend);
    const std::vector<GPUDeviceInfo> devices = backend->devices();
    ASSERT_FALSE( devices.empty() );
    const std::string saved = stored->getValue();
    const std::vector<int> savedEnabled = backend->enabledDevices();

    const auto warnings = [] { return NatronTest::errorLogCount("metal:deadbeef:"); };
    const int before = warnings();
    stored->setValue("metal:deadbeef:Missing GPU");
    settings->restoreGPUDevices(GPUApi::Metal);
    EXPECT_EQ( std::vector<int> {0}, backend->enabledDevices() ) << "the default device";
    EXPECT_EQ( 1, warnings() - before ) << "a warning";

    stored->setValue( "metal:deadbeef:" + devices[0].label );
    settings->restoreGPUDevices(GPUApi::Metal);
    EXPECT_EQ( std::vector<int> {0}, backend->enabledDevices() ) << "found by its name";
    EXPECT_EQ( 1, warnings() - before ) << "no warning: the device is found by its name";

    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kGPUApis);
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_NEAR( kNatronTestGPUApisMetal, value(image, 10, 10, 0), kTolerance );

    stored->setValue(saved);
    settings->restoreGPUDevices(GPUApi::Metal);
    EXPECT_EQ( savedEnabled, backend->enabledDevices() );
}

// The identity of Metal devices (no device needed): the key "metal:<registryID>:<name>"; a stored key matches its
// device, else a device of the same name (registryID isn't documented as kept across a restart), each stored key one
// device (two identical GPUs of a Mac Pro), else it is missing and the default device renders
TEST_F(MetalRender, DeviceIdentity)
{
    EXPECT_EQ( std::string("metal:100000a2c:Apple M5 Pro"), metalDeviceKey(0x100000a2cULL, "Apple M5 Pro") );
    EXPECT_TRUE( metalKeyMatchesByName( "AMD Radeon Pro W6800X", metalDeviceKey(0x1234, "AMD Radeon Pro W6800X") ) );
    EXPECT_TRUE( metalKeyMatchesByName("A:B", "metal:1:A:B") ) << "a name with ':'";
    EXPECT_FALSE( metalKeyMatchesByName("AMD Radeon Pro W6800X", "metal:1234:AMD Radeon Pro") );
    EXPECT_FALSE( metalKeyMatchesByName("Apple M5 Pro", "opencl:Apple:Apple M5 Pro") );

    std::vector<GPUDeviceInfo> devices(3);
    devices[0].key = metalDeviceKey(0x10, "W6800X");
    devices[0].label = "W6800X";
    devices[1].key = metalDeviceKey(0x20, "W6800X");
    devices[1].label = "W6800X";
    devices[2].key = metalDeviceKey(0x30, "Intel UHD Graphics 630");
    devices[2].label = "Intel UHD Graphics 630";
    const GPUDevices::FallbackMatch byName = [](const GPUDeviceInfo & d, const std::string & key) {
        return metalKeyMatchesByName(d.label, key);
    };
    std::vector<std::string> missing;
    // after a restart: other registryIDs, the same GPUs
    EXPECT_EQ( (std::vector<int> {0, 1}), GPUDevices::enabled(devices, { "metal:a:W6800X", "metal:b:W6800X" }, byName, &missing) );
    EXPECT_TRUE( missing.empty() );
    EXPECT_EQ( (std::vector<int> {2}), GPUDevices::enabled(devices, { devices[2].key }, byName, &missing) );
    // the eGPU that is gone
    EXPECT_EQ( (std::vector<int> {0}), GPUDevices::enabled(devices, { "metal:40:AMD Radeon RX 6900 XT" }, byName, &missing) );
    EXPECT_EQ( (std::vector<std::string> { "metal:40:AMD Radeon RX 6900 XT" }), missing );
}

#endif // NATRON_HAVE_METAL
