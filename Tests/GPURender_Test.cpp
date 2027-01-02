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

// Unit tests of the API-agnostic GPU layer (Engine/GPURender.h), without a GPU: the order in which a node tries the
// GPU APIs and the levels that allow each one (chooseGPUApi()), the CPU when none is allowed or the plug-in can't
// render on the CPU; the devices enabled from the keys stored in the Preferences (GPUDevices::enabled()), with a stored
// device that is gone, the fallbacks, the software devices, and the keys of identical devices; the support of the
// buffer APIs read from a plug-in's properties (a stray "needed" is "true" for OpenCL, Metal and CUDA); a queue that can't be
// created, which disables its device only when the device is lost or after several failures in a row; the names
// and values of the OpenGL settings and node parameters, which the shared settings keep; and the node's GPU
// API order with an API that this build doesn't have, which a project keeps; the device table of the buffer APIs and its queue leases, with
// dummy types (one creation per device, also for concurrent frames; failed creations and queues; Clear all caches); and
// the queues of a frame, whose other threads don't wait while one of them takes a new one, and whose concurrent failures
// count once.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>

#include <ofxGPURender.h>
#include <ofxhPropertySuite.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/GPURender.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// every level allows api, and the plug-in supports it with support
GPUApiLevels
allowed(GPUSupport support = GPUSupport::Yes)
{
    GPUApiLevels l;
    l.plugin = support;
    l.preferences = l.project = l.node = l.device = true;

    return l;
}

std::array<GPUApiLevels, kGPUApiCount>
allAllowed()
{
    std::array<GPUApiLevels, kGPUApiCount> levels;
    for (GPUApi api : gpuApis()) {
        levels[static_cast<int>(api)] = allowed();
    }

    return levels;
}

GPUApiLevels&
at(std::array<GPUApiLevels, kGPUApiCount>& levels,
   GPUApi api)
{
    return levels[static_cast<int>(api)];
}

GPUDeviceInfo
device(const std::string& key,
       bool software = false)
{
    GPUDeviceInfo d;
    d.key = key;
    d.label = key;
    d.software = software;

    return d;
}
} // anon namespace

// The default order: Metal, CUDA, OpenCL, OpenGL
TEST(GPURender, ApiOrder)
{
    const std::array<GPUApi, kGPUApiCount>& apis = gpuApis();
    EXPECT_EQ(GPUApi::Metal, apis[0]);
    EXPECT_EQ(GPUApi::CUDA, apis[1]);
    EXPECT_EQ(GPUApi::OpenCL, apis[2]);
    EXPECT_EQ(GPUApi::OpenGL, apis[3]);
    EXPECT_STREQ( "OpenCL", gpuApiName(GPUApi::OpenCL) );
}

// The first API that the plug-in supports and that every level allows; each level refuses it on its own
TEST(GPURender, ChooseTheFirstAllowedApi)
{
    std::array<GPUApiLevels, kGPUApiCount> levels = allAllowed();
    GPUApiChoice c = chooseGPUApi(GPUApiOrder(), levels, 0, true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::Metal, *c.api);
    EXPECT_FALSE(c.cpu);

    // each level, on its own, refuses Metal: CUDA
    for (int level = 0; level < 5; ++level) {
        levels = allAllowed();
        GPUApiLevels& m = at(levels, GPUApi::Metal);
        switch (level) {
        case 0: m.plugin = GPUSupport::None; break;
        case 1: m.preferences = false; break;
        case 2: m.project = false; break;
        case 3: m.node = false; break;
        default: m.device = false; break;
        }
        c = chooseGPUApi(GPUApiOrder(), levels, 0, true);
        ASSERT_TRUE(c.api) << "level " << level;
        EXPECT_EQ(GPUApi::CUDA, *c.api) << "level " << level;
    }

    // only OpenCL and OpenGL supported: OpenCL; OpenCL off on the node: OpenGL
    levels = allAllowed();
    at(levels, GPUApi::Metal).plugin = GPUSupport::None;
    at(levels, GPUApi::CUDA).plugin = GPUSupport::None;
    c = chooseGPUApi(GPUApiOrder(), levels, 0, true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::OpenCL, *c.api);
    at(levels, GPUApi::OpenCL).node = false;
    c = chooseGPUApi(GPUApiOrder(), levels, 0, true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::OpenGL, *c.api);
}

// The APIs are tried in the given order, and never below the CPU, except if the plug-in can't render on the CPU: then those
// below it come after the others. An API that the list doesn't name is never tried
TEST(GPURender, ChooseInTheGivenOrder)
{
    std::array<GPUApiLevels, kGPUApiCount> levels = allAllowed();
    const GPUApiOrder order = GPUApiList::order("OpenCL,OpenGL,CPU,CUDA,Metal", true);
    GPUApiChoice c = chooseGPUApi(order, levels, 0, true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::OpenCL, *c.api);
    c = chooseGPUApi(order, levels, gpuApiBit(GPUApi::OpenCL), true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::OpenGL, *c.api);
    c = chooseGPUApi(order, levels, gpuApiBit(GPUApi::OpenCL) | gpuApiBit(GPUApi::OpenGL), true);
    EXPECT_FALSE(c.api) << "CUDA and Metal are below the CPU";
    EXPECT_TRUE(c.cpu);

    // OpenGL before OpenCL
    c = chooseGPUApi(GPUApiList::order("OpenGL,OpenCL,CPU", true), levels, 0, true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::OpenGL, *c.api);

    // the plug-in can't render on the CPU: OpenCL, OpenGL, CUDA, Metal
    const GPUApiOrder noCPU = GPUApiList::order("OpenCL,OpenGL,CPU,CUDA,Metal", false);
    GPUApiSet failed = 0;
    for (GPUApi api : { GPUApi::OpenCL, GPUApi::OpenGL, GPUApi::CUDA, GPUApi::Metal }) {
        c = chooseGPUApi(noCPU, levels, failed, false);
        ASSERT_TRUE(c.api) << gpuApiName(api);
        EXPECT_EQ(api, *c.api) << gpuApiName(api);
        failed |= gpuApiBit(api);
    }
    c = chooseGPUApi(noCPU, levels, failed, false);
    EXPECT_FALSE(c.api || c.cpu);

    // the list doesn't name the APIs of the plug-in
    at(levels, GPUApi::OpenCL).plugin = GPUSupport::None;
    at(levels, GPUApi::OpenGL).plugin = GPUSupport::None;
    c = chooseGPUApi(GPUApiList::order("OpenCL,CPU,OpenGL", false), levels, 0, false);
    EXPECT_FALSE(c.api);
    EXPECT_FALSE(c.cpu);
    ASSERT_TRUE(c.refused);
    EXPECT_EQ(GPUApi::Metal, *c.refused);
}

// The stored list: spaces and case don't matter, an entry that isn't known keeps its place and isn't used, the first of
// two equal entries counts, a missing CPU is after the last entry, and a missing API below the CPU;
// for a plug-in that can't render on the CPU, the APIs that the list names
TEST(GPURender, OrderFromTheList)
{
    EXPECT_EQ( "Metal,CUDA,OpenCL,OpenGL,CPU", GPUApiList::defaultList() );
    const struct
    {
        const char* list;
        const char* completed;
        int used;
        int usedWithoutCPU;
    } lists[] = {
        { "", "Metal,CUDA,OpenCL,OpenGL,CPU", 4, 4 },
        { "  ", "Metal,CUDA,OpenCL,OpenGL,CPU", 4, 4 },
        { "OpenCL,OpenGL,CPU,CUDA,Metal", "OpenCL,OpenGL,CPU,CUDA,Metal", 2, 4 },
        { " opengl , cpu,cuda,METAL,opencl", "OpenGL,CPU,CUDA,Metal,OpenCL", 1, 4 },
        { "CPU", "CPU,Metal,CUDA,OpenCL,OpenGL", 0, 0 },
        { "CPU,OpenGL", "CPU,OpenGL,Metal,CUDA,OpenCL", 0, 1 },
        { "OpenGL", "OpenGL,CPU,Metal,CUDA,OpenCL", 1, 1 },
        { "Vulkan,OpenCL,CPU", "Vulkan,OpenCL,CPU,Metal,CUDA,OpenGL", 1, 1 },
        { "OpenCL,CPU,OpenCL,CUDA,CPU", "OpenCL,CPU,CUDA,Metal,OpenGL", 1, 2 },
        { ",OpenCL,,CPU,", "OpenCL,CPU,Metal,CUDA,OpenGL", 1, 1 },
        { ",", "Metal,CUDA,OpenCL,OpenGL,CPU", 4, 4 },
    };
    for (const auto& l : lists) {
        SCOPED_TRACE(l.list);
        const std::string completed = GPUApiList::join( GPUApiList::entries(l.list) );
        EXPECT_EQ(l.completed, completed);
        EXPECT_EQ( completed, GPUApiList::join( GPUApiList::entries(completed) ) ) << "complete: unchanged";
        const GPUApiOrder order = GPUApiList::order(l.list, true);
        EXPECT_EQ(l.used, order.used);
        const GPUApiOrder withoutCPU = GPUApiList::order(l.list, false);
        EXPECT_EQ(l.usedWithoutCPU, withoutCPU.used);
        EXPECT_EQ(order.apis, withoutCPU.apis);
        for (GPUApi api : gpuApis()) {
            EXPECT_EQ( 1, std::count(order.apis.begin(), order.apis.end(), api) ) << gpuApiName(api);
            EXPECT_EQ( completed.find( gpuApiName(api) ) < completed.find("CPU"), order.allows(api) ) << gpuApiName(api);
        }
    }

    // what a script can't set
    for (const char* valid : { "", "CPU", "OpenCL,CPU", "Metal, CUDA, OpenCL, OpenGL, CPU" }) {
        EXPECT_EQ( "", GPUApiList::error(valid) ) << valid;
    }
    for (const char* invalid : { "OpenCL", " ", "Vulkan,CPU", "OpenCL,CPU,OpenCL", "OpenCL,,CPU" }) {
        EXPECT_NE( "", GPUApiList::error(invalid) ) << invalid;
    }
}

// The lists of the plug-ins, one per line
TEST(GPURender, ListsOfThePlugins)
{
    std::string lines = GPUApiList::withPlugin(std::string(), "net.b", "OpenGL,CPU");
    lines = GPUApiList::withPlugin(lines, "net.a", "CPU");
    EXPECT_EQ("net.a=CPU\nnet.b=OpenGL,CPU\n", lines);
    EXPECT_EQ( "OpenGL,CPU", GPUApiList::ofPlugin(lines, "net.b") );
    EXPECT_EQ( "", GPUApiList::ofPlugin(lines, "net") );
    EXPECT_EQ( "", GPUApiList::pluginsError(lines) );
    EXPECT_NE( "", GPUApiList::pluginsError("net.a") );
    EXPECT_NE( "", GPUApiList::pluginsError("net.a=CPU\nnet.b=Vulkan,CPU") );
    lines = GPUApiList::withPlugin( lines, "net.a", std::string() );
    EXPECT_EQ("net.b=OpenGL,CPU\n", lines);
}

// The order of a node: its own, else that of its plug-in, else that of the Preferences
TEST(GPURender, NodeThenPluginThenPreferences)
{
    const char* const id = "net.natron.test.GPUApis";
    if ( !NatronTestPlugin::requireTestPlugins({ id }) ) {
        return;
    }
    const SettingsPtr settings = appPTR->getCurrentSettings();
    KnobStringPtr global = std::dynamic_pointer_cast<KnobString>( settings->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(global);
    EXPECT_EQ( GPUApiList::defaultList(), global->getValue() );
    NodePtr node = NatronTest::createNode(id);
    ASSERT_TRUE(node);
    KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(own);
    EXPECT_EQ( "", own->getValue() ) << "same as above";

    GPUApiOrderLevel level = GPUApiOrderLevel::Node;
    EXPECT_EQ( global->getValue(), node->getGPUApiOrderList(&level) );
    EXPECT_EQ(GPUApiOrderLevel::Preferences, level);
    settings->setPluginGPUApiOrder(id, "OpenGL,CPU");
    EXPECT_EQ( "OpenGL,CPU", node->getGPUApiOrderList(&level) );
    EXPECT_EQ(GPUApiOrderLevel::Plugin, level);
    own->setValue("OpenCL,CPU");
    EXPECT_EQ( "OpenCL,CPU", node->getGPUApiOrderList(&level) );
    EXPECT_EQ(GPUApiOrderLevel::Node, level);
    EXPECT_TRUE( node->getGPUApiOrder().allows(GPUApi::OpenCL) );
    EXPECT_FALSE( node->getGPUApiOrder().allows(GPUApi::OpenGL) ) << "its list replaces the one of the plug-in";
    EXPECT_EQ( "OpenGL,CPU", node->getGPUApiOrderList(&level, true /*inherited*/) );
    own->setValue("");
    EXPECT_EQ( "OpenGL,CPU", node->getGPUApiOrderList() );
    settings->setPluginGPUApiOrder( id, std::string() );
    EXPECT_EQ( global->getValue(), node->getGPUApiOrderList() );
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The CPU retry excludes the API whose render failed: the next one, then the CPU; without a CPU render, the render
// fails with the API that was refused
TEST(GPURender, CPURetryExcludesTheFailedApi)
{
    std::array<GPUApiLevels, kGPUApiCount> levels = allAllowed();
    at(levels, GPUApi::Metal).plugin = GPUSupport::None;
    at(levels, GPUApi::CUDA).plugin = GPUSupport::None;

    GPUApiChoice c = chooseGPUApi(GPUApiOrder(), levels, gpuApiBit(GPUApi::OpenCL), true);
    ASSERT_TRUE(c.api);
    EXPECT_EQ(GPUApi::OpenGL, *c.api);

    c = chooseGPUApi(GPUApiOrder(), levels, gpuApiBit(GPUApi::OpenCL) | gpuApiBit(GPUApi::OpenGL), true);
    EXPECT_FALSE(c.api);
    EXPECT_TRUE(c.cpu);
    EXPECT_FALSE(c.refused);

    // kOfxImageEffectPropCPURenderSupported "false": no CPU, the first supported API is the refused one
    c = chooseGPUApi(GPUApiOrder(), levels, gpuApiBit(GPUApi::OpenCL) | gpuApiBit(GPUApi::OpenGL), false);
    EXPECT_FALSE(c.api);
    EXPECT_FALSE(c.cpu);
    ASSERT_TRUE(c.refused);
    EXPECT_EQ(GPUApi::OpenCL, *c.refused);

    // OpenGL "needed" and disabled in the Preferences: it is the refused one
    at(levels, GPUApi::OpenCL).plugin = GPUSupport::None;
    at(levels, GPUApi::OpenGL) = allowed(GPUSupport::Needed);
    at(levels, GPUApi::OpenGL).preferences = false;
    c = chooseGPUApi(GPUApiOrder(), levels, 0, false);
    EXPECT_FALSE(c.api);
    EXPECT_FALSE(c.cpu);
    ASSERT_TRUE(c.refused);
    EXPECT_EQ(GPUApi::OpenGL, *c.refused);

    // a plug-in that supports no API renders on the CPU
    std::array<GPUApiLevels, kGPUApiCount> none;
    c = chooseGPUApi(GPUApiOrder(), none, 0, true);
    EXPECT_FALSE(c.api);
    EXPECT_TRUE(c.cpu);
}

// The stored keys give their devices; a key of a device that is gone is reported, and the others still render; with
// no key that matches, the default device (the first usable one)
TEST(GPURender, DeviceIdentityFromTheStoredKeys)
{
    const std::vector<GPUDeviceInfo> devices = { device("opencl:A:gpu0"), device("opencl:A:gpu1"), device("opencl:B:cpu", true) };
    std::vector<std::string> missing;

    std::vector<int> e = GPUDevices::enabled(devices, { "opencl:A:gpu1" }, GPUDevices::FallbackMatch(), &missing);
    EXPECT_EQ( std::vector<int>({ 1 }), e );
    EXPECT_TRUE( missing.empty() );

    // a stored device that is gone
    missing.clear();
    e = GPUDevices::enabled(devices, { "opencl:A:gpu1", "opencl:C:gone" }, GPUDevices::FallbackMatch(), &missing);
    EXPECT_EQ( std::vector<int>({ 1 }), e );
    EXPECT_EQ( std::vector<std::string>({ "opencl:C:gone" }), missing );

    // only devices that are gone: the default device
    missing.clear();
    e = GPUDevices::enabled(devices, { "opencl:C:gone" }, GPUDevices::FallbackMatch(), &missing);
    EXPECT_EQ( std::vector<int>({ 0 }), e );
    EXPECT_EQ( std::vector<std::string>({ "opencl:C:gone" }), missing );

    // no key: the default device; a software device is not usable unless allowed
    const auto gpusOnly = [](const GPUDeviceInfo& d) { return !d.software; };
    const std::vector<GPUDeviceInfo> cpuFirst = { device("opencl:B:cpu", true), device("opencl:A:gpu0") };
    e = GPUDevices::enabled(cpuFirst, {}, GPUDevices::FallbackMatch(), nullptr, gpusOnly);
    EXPECT_EQ( std::vector<int>({ 1 }), e );
    e = GPUDevices::enabled(cpuFirst, { "opencl:B:cpu" }, GPUDevices::FallbackMatch(), nullptr, gpusOnly);
    EXPECT_EQ( std::vector<int>({ 1 }), e ) << "a stored software device is refused";
    e = GPUDevices::enabled(cpuFirst, { "opencl:B:cpu" }, GPUDevices::FallbackMatch(), nullptr);
    EXPECT_EQ( std::vector<int>({ 0 }), e ) << "and accepted when software devices are allowed";

    // no usable device at all
    e = GPUDevices::enabled( { device("opencl:B:cpu", true) }, {}, GPUDevices::FallbackMatch(), nullptr, gpusOnly );
    EXPECT_TRUE( e.empty() );
}

// Identical devices get distinct keys (key, key#2, ...), and a fallback takes a stored key that matches no device
// exactly, once the exact keys took theirs
TEST(GPURender, IdenticalDevicesAndFallbacks)
{
    std::vector<GPUDeviceInfo> devices = { device("opencl:P:D"), device("opencl:P:D"), device("opencl:P:E") };
    GPUDevices::makeKeysUnique(&devices);
    EXPECT_EQ( "opencl:P:D", devices[0].key );
    EXPECT_EQ( "opencl:P:D#2", devices[1].key );
    EXPECT_EQ( "opencl:P:E", devices[2].key );

    // "same name": the key without its "#n"
    const GPUDevices::FallbackMatch sameName = [](const GPUDeviceInfo& d, const std::string& key) {
        const auto base = [](const std::string& k) { return k.substr( 0, k.find('#') ); };

        return base(d.key) == base(key);
    };
    std::vector<std::string> missing;
    // the second of the pair is gone: its key falls back to the first, which no exact key took
    const std::vector<GPUDeviceInfo> one = { device("opencl:P:D") };
    std::vector<int> e = GPUDevices::enabled(one, { "opencl:P:D#2" }, sameName, &missing);
    EXPECT_EQ( std::vector<int>({ 0 }), e );
    EXPECT_TRUE( missing.empty() );
    // both stored, one device left: the exact key takes it, the other is missing
    e = GPUDevices::enabled(one, { "opencl:P:D#2", "opencl:P:D" }, sameName, &missing);
    EXPECT_EQ( std::vector<int>({ 0 }), e );
    EXPECT_EQ( std::vector<std::string>({ "opencl:P:D#2" }), missing );

    // OpenCL's own fallback, when this build has OpenCL
    if (const GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::OpenCL)) {
        EXPECT_TRUE( backend->matchesByFallback( device("opencl:P:D"), "opencl:P:D#2" ) );
        EXPECT_FALSE( backend->matchesByFallback( device("opencl:P:D"), "opencl:Q:D" ) );
        EXPECT_STREQ( "NATRON_OPENCL_ALLOW_CPU_DEVICE", backend->softwareAllowedVariable() );
    }
}

// The GPU Preferences, with the names that Natron 2.5 had for OpenGL (scripts use them), and the option ids of the
// choices
TEST(GPURender, SettingsNamesAndValues)
{
    const SettingsPtr settings = appPTR->getCurrentSettings();
    for (const char* name : { "openGLDevices", "activeOpenGLRenderer", "maxOpenGLContexts",
                              "chooseOpenGLRenderer",
                              "enableGPURendering", "gpuAPIOrder", "pluginGPUAPIOrder",
                              "openCLDevices", "activeOpenCLDevice",
                              "metalDevices", "activeMetalDevice",
                              "cudaDevices", "activeCUDADevice" }) {
        EXPECT_TRUE( bool( settings->getKnobByName(name) ) ) << name;
    }
    KnobChoicePtr enable = std::dynamic_pointer_cast<KnobChoice>( settings->getKnobByName("enableGPURendering") );
    ASSERT_TRUE(enable);
    const std::vector<ChoiceOption> options = enable->getEntries_mt_safe();
    ASSERT_EQ( 3u, options.size() );
    // the values of Settings::EnableOpenGLEnum, saved in the settings
    EXPECT_EQ( "enabled", options[Settings::eEnableOpenGLEnabled].id );
    EXPECT_EQ( "disabled", options[Settings::eEnableOpenGLDisabled].id );
    EXPECT_EQ( "foreground", options[Settings::eEnableOpenGLDisabledIfBackground].id );
}

// "true" or the other mode (OpenCL Images, Metal textures) is Yes for the three buffer APIs, and so is "needed", a value
// of kOfxImageEffectPropOpenGLRenderSupported only ("A host treats a plug-in's "needed" as "true"", ofxGPURender.h):
// never Needed. Read whether the build has the API
TEST(GPURender, BufferApiSupportFromProperties)
{
    static const OFX::Host::Property::PropSpec specs[] = {
        { kOfxImageEffectPropOpenCLRenderSupported, OFX::Host::Property::eString, 1, false, "false" },
        { kOfxImageEffectPropOpenCLSupported, OFX::Host::Property::eString, 1, false, "false" },
        { kOfxImageEffectPropMetalRenderSupported, OFX::Host::Property::eString, 1, false, "false" },
        { kOfxImageEffectPropMetalTextureSupported, OFX::Host::Property::eString, 1, false, "false" },
        { kOfxImageEffectPropCudaRenderSupported, OFX::Host::Property::eString, 1, false, "false" },
        OFX::Host::Property::propSpecEnd
    };
    const struct
    {
        GPUApi api;
        const char* buffers;
        const char* other; ///< nullptr for CUDA
    } apis[] = {
        { GPUApi::OpenCL, kOfxImageEffectPropOpenCLRenderSupported, kOfxImageEffectPropOpenCLSupported },
        { GPUApi::Metal, kOfxImageEffectPropMetalRenderSupported, kOfxImageEffectPropMetalTextureSupported },
        { GPUApi::CUDA, kOfxImageEffectPropCudaRenderSupported, nullptr },
    };
    for (const auto& a : apis) {
        OFX::Host::Property::Set props(specs);
        EXPECT_EQ( GPUSupport::None, bufferApiSupport(a.api, props) ) << gpuApiName(a.api);
        props.setStringProperty(a.buffers, "true");
        EXPECT_EQ( GPUSupport::Yes, bufferApiSupport(a.api, props) ) << gpuApiName(a.api);
        props.setStringProperty(a.buffers, "needed");
        EXPECT_EQ( GPUSupport::Yes, bufferApiSupport(a.api, props) ) << gpuApiName(a.api);
        if (a.other) {
            props.setStringProperty(a.other, "true");
            EXPECT_EQ( GPUSupport::Yes, bufferApiSupport(a.api, props) ) << gpuApiName(a.api);
            props.setStringProperty(a.buffers, "false");
            EXPECT_EQ( GPUSupport::Yes, bufferApiSupport(a.api, props) ) << gpuApiName(a.api);
        }
    }
    OFX::Host::Property::Set props(specs);
    props.setStringProperty(kOfxImageEffectPropCudaRenderSupported, "needed");
    EXPECT_EQ( GPUSupport::None, bufferApiSupport(GPUApi::OpenGL, props) );
    // a plug-in that can't render on the CPU and needs OpenGL, with Metal "true" first in the order: OpenGL is the API
    // the message names when neither may render
    std::array<GPUApiLevels, kGPUApiCount> levels;
    at(levels, GPUApi::Metal).plugin = GPUSupport::Yes;
    at(levels, GPUApi::OpenGL).plugin = GPUSupport::Needed;
    const GPUApiChoice choice = chooseGPUApi(GPUApiOrder(), levels, 0, false);
    EXPECT_FALSE(choice.api);
    EXPECT_FALSE(choice.cpu);
    ASSERT_TRUE(choice.refused);
    EXPECT_EQ(GPUApi::OpenGL, *choice.refused);
}

namespace {
// a backend with two devices and no API behind it, for queueFailed()
class TwoDevicesBackend
    : public GPUApiBackend
{
public:
    TwoDevicesBackend()
        : GPUApiBackend(GPUApi::OpenCL)
    {
        GPUDeviceInfo d;
        d.key = "test:0";
        d.label = "test device 0";
        std::vector<GPUDeviceInfo> devices(2, d);
        devices[1].key = "test:1";
        devices[1].label = "test device 1";
        setDevices(devices);
        setEnabledDevices({ 0, 1 });
    }

    virtual bool probe(std::string* /*why*/) OVERRIDE { return true; }
    virtual void setHostProperties(OFX::Host::Property::Set& /*host*/) const OVERRIDE {}
    virtual void trimBufferPools() OVERRIDE { ++trims; }

    int trims = 0;
};
} // anon namespace

// A queue that can't be created fails only the render that wanted it (it renders without the API): the device is
// disabled for the session when it is lost, or after kMaxQueueFailures failures in a row; a queue created in between
// starts the count again. Each failure trims the API's buffer pools: memory may be short, and a disabled device renders
// no more frames that would reuse it.
TEST(GPURender, QueueFailureDisablesTheDeviceOnlyWhenLostOrRepeated)
{
    TwoDevicesBackend backend;
    for (int i = 0; i < GPUApiBackend::kMaxQueueFailures - 1; ++i) {
        backend.queueFailed(0, "CL_OUT_OF_RESOURCES", false);
        EXPECT_FALSE( backend.isDisabled(0) ) << i + 1 << " failures";
        EXPECT_EQ(i + 1, backend.trims);
    }
    backend.queueCreated(0);
    for (int i = 0; i < GPUApiBackend::kMaxQueueFailures - 1; ++i) {
        backend.queueFailed(0, "CL_OUT_OF_RESOURCES", false);
    }
    EXPECT_FALSE( backend.isDisabled(0) ) << "the count starts again after a queue was created";
    backend.queueFailed(0, "CL_OUT_OF_RESOURCES", false);
    EXPECT_TRUE( backend.isDisabled(0) ) << GPUApiBackend::kMaxQueueFailures << " failures in a row";
    EXPECT_FALSE( backend.isDisabled(1) );
    EXPECT_EQ( 1, backend.nextFrameDevice() );

    backend.queueFailed(1, "the device is lost", true);
    EXPECT_TRUE( backend.isDisabled(1) ) << "a lost device at once";
    EXPECT_EQ( -1, backend.nextFrameDevice() );
    EXPECT_EQ(2 * GPUApiBackend::kMaxQueueFailures, backend.trims);
}

namespace {
// the dummy types of a buffer API's device table: a Device, and a queue on it that can fail
struct FakeInfo
{
    std::string name;
};

struct FakeDevice
{
    explicit FakeDevice(const FakeInfo& i) : info(i) {}

    void trimBufferPool() {} // (GPUDeviceLease::trimBufferPool())

    FakeInfo info;
    bool queuesFail = false;
};

class FakeQueue
{
public:
    explicit FakeQueue(FakeDevice& device) : _device(device) {}

    void* native() const { return _device.queuesFail ? nullptr : &_device; }
    std::string error() const { return "no queue on " + _device.info.name; }

private:
    FakeDevice& _device;
};

using FakeTable = GPUDeviceTable<FakeInfo, FakeDevice>;
using FakeLease = GPUDeviceQueueLease<FakeDevice, FakeQueue>;

// a lease as the backends' takeQueue() makes one
std::unique_ptr<FakeLease>
takeFakeQueue(FakeTable& table,
              int device)
{
    std::string error;
    std::shared_ptr<FakeDevice> d = table.device(device, &error);

    return std::unique_ptr<FakeLease>( new FakeLease(device, d, error) );
}
} // anon namespace

// The device table of the buffer APIs (GPUDeviceTable) creates a device's Device once, on first use, also when frames
// ask for it at once (a frame that waits gets the Device created by the other); a Device that can't be created gives
// a lease without a Device (deviceLost(), which disables the device), without storing anything, so that the next
// lease tries again; a queue that can't be created on a Device is not a lost device; Clear all caches
// (clearDevices()) drops the Devices, and a Device in use stays with its lease until it is released; and a device
// that the table doesn't list has no Device
TEST(GPURender, DeviceTableAndLease)
{
    std::atomic<int> created(0);
    std::atomic<bool> failCreate(false);
    FakeTable table([&](const FakeInfo& info, std::string* error) -> std::unique_ptr<FakeDevice> {
        if (failCreate) {
            *error = "can't create " + info.name;

            return nullptr;
        }
        ++created;
        std::this_thread::sleep_for( std::chrono::milliseconds(20) ); // (the driver: other frames ask meanwhile)

        return std::unique_ptr<FakeDevice>( new FakeDevice(info) );
    });
    table.reset({ FakeInfo{ "gpu0" }, FakeInfo{ "gpu1" } });

    {
        // two frames at once: one creation, the same Device
        std::shared_ptr<FakeDevice> d[2];
        std::string errors[2];
        std::thread t0([&] { d[0] = table.device(0, &errors[0]); });
        std::thread t1([&] { d[1] = table.device(0, &errors[1]); });
        t0.join();
        t1.join();
        ASSERT_TRUE(d[0] && d[1]) << errors[0] << errors[1];
        EXPECT_EQ(d[0], d[1]);
        EXPECT_EQ(1, created);
        EXPECT_EQ( d[0], table.cached(0) );
    }

    std::unique_ptr<FakeLease> lease = takeFakeQueue(table, 0);
    EXPECT_TRUE( lease->ok() );
    EXPECT_FALSE( lease->deviceLost() );
    EXPECT_EQ( 0, lease->device() );
    EXPECT_EQ( "gpu0", lease->apiDevice().info.name );
    EXPECT_EQ(1, created) << "the lease shares the table's Device";

    // a queue that can't be created on a Device: the queue failed, the device isn't lost
    lease->apiDevice().queuesFail = true;
    {
        std::unique_ptr<FakeLease> failed = takeFakeQueue(table, 0);
        EXPECT_FALSE( failed->ok() );
        EXPECT_FALSE( failed->deviceLost() );
        EXPECT_EQ( "no queue on gpu0", failed->error() );
    }
    lease->apiDevice().queuesFail = false;

    // Clear all caches: the leased Device stays with its lease; the next lease creates a new one
    const std::weak_ptr<FakeDevice> old = lease->sharedDevice();
    table.clearDevices();
    EXPECT_FALSE( table.cached(0) );
    EXPECT_FALSE( old.expired() ) << "in use by the lease";
    EXPECT_EQ( "gpu0", lease->apiDevice().info.name );
    {
        std::unique_ptr<FakeLease> next = takeFakeQueue(table, 0);
        EXPECT_TRUE( next->ok() );
        EXPECT_NE( old.lock(), next->sharedDevice() );
        EXPECT_EQ(2, created);
    }
    lease.reset();
    EXPECT_TRUE( old.expired() ) << "gone with its last lease";

    // a Device that can't be created: a lost device, nothing stored, the next lease tries again
    failCreate = true;
    {
        std::unique_ptr<FakeLease> failed = takeFakeQueue(table, 1);
        EXPECT_FALSE( failed->ok() );
        EXPECT_TRUE( failed->deviceLost() );
        EXPECT_EQ( "can't create gpu1", failed->error() );
        EXPECT_FALSE( table.cached(1) );
    }
    failCreate = false;
    EXPECT_TRUE( takeFakeQueue(table, 1)->ok() );
    EXPECT_EQ(3, created);

    // a device that the table doesn't list
    for (int device : { -1, 2 }) {
        std::unique_ptr<FakeLease> none = takeFakeQueue(table, device);
        EXPECT_FALSE( none->ok() );
        EXPECT_TRUE( none->deviceLost() );
        EXPECT_EQ( "no device " + std::to_string(device), none->error() );
    }
    EXPECT_EQ(3, created);
}

namespace {
class TestQueue
    : public GPUQueueLease
{
public:
    virtual int device() const OVERRIDE { return 0; }
    virtual bool ok() const OVERRIDE { return true; }
    virtual std::string error() const OVERRIDE { return std::string(); }
};

// a buffer API with one device, whose second takeQueue() waits (for at most kWait) until the test lets it return
class WaitingQueueBackend
    : public GPUBufferBackend
{
public:
    static constexpr std::chrono::seconds kWait{5};

    WaitingQueueBackend()
        : GPUBufferBackend(GPUApi::OpenCL)
    {
        GPUDeviceInfo d;
        d.key = "test:0";
        d.label = "test device 0";
        setDevices({ d });
        setEnabledDevices({ 0 });
    }

    virtual bool probe(std::string* /*why*/) OVERRIDE { return true; }
    virtual void setHostProperties(OFX::Host::Property::Set& /*host*/) const OVERRIDE {}
    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& /*effect*/,
                                                          GPUQueueLease& /*queue*/,
                                                          const GPURenderGeometry& /*geometry*/) OVERRIDE
    {
        return nullptr;
    }

    virtual std::unique_ptr<GPUQueueLease> takeQueue(int /*device*/) OVERRIDE
    {
        std::unique_lock<std::mutex> l(mutex);
        if (++taken == 2) {
            changed.notify_all();
            waitTimedOut = !changed.wait_for(l, kWait, [this] { return mayReturn; });
        }

        return std::unique_ptr<GPUQueueLease>( new TestQueue() );
    }

    std::mutex mutex;
    std::condition_variable changed;
    int taken = 0;
    bool mayReturn = false;
    bool waitTimedOut = false;
};
} // anon namespace

// A thread of a frame that takes a new queue (which calls the driver) doesn't hold the frame's mutex meanwhile: another
// thread of the frame releases its queue at once. The queue taken then is the frame's, and goes with its release.
// Before, the release waited for the new queue (a backend whose queue waits for that release waited for kWait).
TEST(GPURender, FrameQueueTakenWithoutTheFrameMutex)
{
    WaitingQueueBackend backend;
    GPUFrameResources frame([&backend](GPUApi api) -> GPUApiBackend* {
        return (api == GPUApi::OpenCL) ? &backend : nullptr;
    });
    GPUQueueLease* first = frame.acquire(GPUApi::OpenCL);
    ASSERT_TRUE(first);
    EXPECT_EQ( 1, frame.queueCount(GPUApi::OpenCL) );

    GPUQueueLease* second = nullptr;
    std::thread other([&] { second = frame.acquire(GPUApi::OpenCL); });
    {
        std::unique_lock<std::mutex> l(backend.mutex);
        // (no ASSERT before the join)
        EXPECT_TRUE( backend.changed.wait_for(l, WaitingQueueBackend::kWait, [&backend] { return backend.taken == 2; }) );
    }
    const auto start = std::chrono::steady_clock::now();
    frame.release(GPUApi::OpenCL, first);
    const auto released = std::chrono::steady_clock::now() - start;
    {
        std::lock_guard<std::mutex> l(backend.mutex);
        backend.mayReturn = true;
    }
    backend.changed.notify_all();
    other.join();

    EXPECT_FALSE(backend.waitTimedOut) << "the release waited for the queue that the other thread took";
    EXPECT_LT( released, std::chrono::seconds(2) );
    ASSERT_TRUE(second);
    EXPECT_EQ( 1, frame.queueCount(GPUApi::OpenCL) ) << "the first queue was given back, the second one is the frame's";
    frame.release(GPUApi::OpenCL, second);
    EXPECT_EQ( 0, frame.queueCount(GPUApi::OpenCL) );
}

namespace {
class FailedQueue
    : public GPUQueueLease
{
public:
    virtual int device() const OVERRIDE { return 0; }
    virtual bool ok() const OVERRIDE { return false; }
    virtual std::string error() const OVERRIDE { return std::string("CL_OUT_OF_RESOURCES"); }
};

// a buffer API with one device, whose queues all fail, and whose takeQueue() returns only when two threads are in it
// (or after kWait)
class FailingQueueBackend
    : public GPUBufferBackend
{
public:
    static constexpr std::chrono::seconds kWait{5};

    FailingQueueBackend()
        : GPUBufferBackend(GPUApi::OpenCL)
    {
        GPUDeviceInfo d;
        d.key = "test:0";
        d.label = "test device 0";
        setDevices({ d });
        setEnabledDevices({ 0 });
    }

    virtual bool probe(std::string* /*why*/) OVERRIDE { return true; }
    virtual void setHostProperties(OFX::Host::Property::Set& /*host*/) const OVERRIDE {}
    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& /*effect*/,
                                                          GPUQueueLease& /*queue*/,
                                                          const GPURenderGeometry& /*geometry*/) OVERRIDE
    {
        return nullptr;
    }

    virtual std::unique_ptr<GPUQueueLease> takeQueue(int /*device*/) OVERRIDE
    {
        std::unique_lock<std::mutex> l(mutex);
        ++inside;
        changed.notify_all();
        if ( !changed.wait_for(l, kWait, [this] { return inside >= together; }) ) {
            waitTimedOut = true;
        }

        return std::unique_ptr<GPUQueueLease>( new FailedQueue() );
    }

    std::mutex mutex;
    std::condition_variable changed;
    int inside = 0;
    int together = 2;
    bool waitTimedOut = false;
};
} // anon namespace

namespace {
// a queue that counts its trims
class TrimCountingQueue
    : public TestQueue
{
public:
    explicit TrimCountingQueue(int* trims) : _trims(trims) {}
    virtual void trimBufferPool() OVERRIDE { ++*_trims; }

private:
    int* const _trims;
};

// a buffer API with one device, whose sessions leave a sticky error (deviceFailed())
class StickyErrorBackend
    : public GPUBufferBackend
{
public:
    StickyErrorBackend()
        : GPUBufferBackend(GPUApi::CUDA)
    {
        GPUDeviceInfo d;
        d.key = "test:0";
        d.label = "test device 0";
        setDevices({ d });
        setEnabledDevices({ 0 });
    }

    virtual bool probe(std::string* /*why*/) OVERRIDE { return true; }
    virtual void setHostProperties(OFX::Host::Property::Set& /*host*/) const OVERRIDE {}
    virtual std::unique_ptr<GPURenderSession> openSession(OFX::Host::ImageEffect::Instance& /*effect*/,
                                                          GPUQueueLease& /*queue*/,
                                                          const GPURenderGeometry& /*geometry*/) OVERRIDE
    {
        return nullptr;
    }

    virtual std::unique_ptr<GPUQueueLease> takeQueue(int /*device*/) OVERRIDE
    {
        return std::unique_ptr<GPUQueueLease>( new TrimCountingQueue(&trims) );
    }

    virtual bool deviceFailed(const GPUQueueLease& /*queue*/,
                              std::string* why) const OVERRIDE
    {
        *why = "a sticky error";

        return true;
    }

    int trims = 0;
};
} // anon namespace

// A device that a render left unusable (deviceFailed(), e.g. a sticky CUDA error) is disabled when the frame gives its
// queues back, and its Device gives back its idle memory: it renders no more frames that would reuse it.
TEST(GPURender, FailedDeviceIsDisabledAndTrimmed)
{
    StickyErrorBackend backend;
    {
        GPUFrameResources frame([&backend](GPUApi api) -> GPUApiBackend* {
            return (api == GPUApi::CUDA) ? &backend : nullptr;
        });
        GPUQueueLease* lease = frame.acquire(GPUApi::CUDA);
        ASSERT_TRUE(lease);
        EXPECT_EQ(0, backend.trims);
        frame.release(GPUApi::CUDA, lease);
        EXPECT_EQ( -1, frame.device(GPUApi::CUDA) );
    }
    EXPECT_TRUE( backend.isDisabled(0) );
    EXPECT_EQ(1, backend.trims);
}

// A frame whose threads fail to take a queue at the same time counts one failure of its device, as a frame doesn't try
// the API again (GPUApiBackend::kMaxQueueFailures): two such frames leave the device enabled, a third one disables it.
// Before, each thread counted a failure, and the second frame disabled the device.
TEST(GPURender, ConcurrentQueueFailuresOfAFrameCountOnce)
{
    FailingQueueBackend backend;
    for (int frameIndex = 0; frameIndex < 2; ++frameIndex) {
        {
            std::lock_guard<std::mutex> l(backend.mutex);
            backend.inside = 0;
        }
        GPUFrameResources frame([&backend](GPUApi api) -> GPUApiBackend* {
            return (api == GPUApi::OpenCL) ? &backend : nullptr;
        });
        GPUQueueLease* leases[2] = { nullptr, nullptr };
        std::thread a([&] { leases[0] = frame.acquire(GPUApi::OpenCL); });
        std::thread b([&] { leases[1] = frame.acquire(GPUApi::OpenCL); });
        a.join();
        b.join();
        EXPECT_FALSE(leases[0]);
        EXPECT_FALSE(leases[1]);
        EXPECT_FALSE(backend.waitTimedOut) << "frame " << frameIndex << ": the two threads didn't take a queue together";
        EXPECT_FALSE( backend.isDisabled(0) ) << "after frame " << frameIndex;
    }
    {
        std::lock_guard<std::mutex> l(backend.mutex);
        backend.together = 1;
    }
    GPUFrameResources frame([&backend](GPUApi api) -> GPUApiBackend* {
        return (api == GPUApi::OpenCL) ? &backend : nullptr;
    });
    EXPECT_FALSE( frame.acquire(GPUApi::OpenCL) );
    EXPECT_TRUE( backend.isDisabled(0) ) << GPUApiBackend::kMaxQueueFailures << " frames failed in a row";
}

// The GPU API order of a node is the same on every OS: an API that this build doesn't have (CUDA on macOS, Metal on the
// others) keeps its place in the list, in the saved project too, and so does an API that this version doesn't know.
// The visibility of GPU Rendering is the one of this build, not the saved one
TEST(GPURender, ProjectKeepsTheOrderOfANode)
{
    const char* const id = "net.natron.test.GPUApis";
    if ( !NatronTestPlugin::requireTestPlugins({ id }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString file = QString::fromUtf8("order.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (const char* list : { "", "OpenCL,CPU,Metal,OpenGL,CUDA", "Vulkan,OpenGL,CPU" }) {
        SCOPED_TRACE(list);
        project->resetProject();
        NodePtr node = NatronTest::createNode(id);
        ASSERT_TRUE(node);
        KnobStringPtr own = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
        ASSERT_TRUE(own);
        EXPECT_FALSE( own->getIsSecret() ) << "also when this computer can use no GPU API";
        own->setValue(list);
        // as on a computer whose Natron has none of the APIs of the plug-in
        node->getKnobByName("enableGPURendering")->setSecret(true);
        const std::string script = node->getScriptName_mt_safe();
        ASSERT_TRUE( project->saveProject_imp(dir, file, false, false, 0, 0, eProjectFileFormatText) );

        project->resetProject();
        ASSERT_TRUE( project->loadProject(dir, file) );
        NodePtr loaded = project->getNodeByName(script);
        ASSERT_TRUE(loaded);
        own = std::dynamic_pointer_cast<KnobString>( loaded->getKnobByName(kGPUApiOrderKnobName) );
        ASSERT_TRUE(own);
        EXPECT_EQ( list, own->getValue() );
        EXPECT_FALSE( own->getIsSecret() );
        EXPECT_FALSE( loaded->getKnobByName("enableGPURendering")->getIsSecret() ) << "this build has an API of the plug-in";
    }
    project->resetProject();
}

// A node that renders on the GPU only between GPU nodes (GPUOnlyInChain_Test.cpp), with two APIs: the first API of the
// order that renders on both sides of it, whatever the first of the order is, and the CPU if the APIs of both sides differ
TEST(GPURender, OnlyInChainTakesTheAPIOfItsNeighbours)
{
    const char* const kGPUApis = "net.natron.test.GPUApis";
    const char* const kInChain = "net.natron.test.GPUApisInChain";
    if ( !NatronTest::requireOpenGLRendering() || !NatronTestPlugin::requireTestPlugins({ kGPUApis, kInChain }) ) {
        return;
    }
    std::optional<GPUApi> other;
    for (GPUApi api : { GPUApi::Metal, GPUApi::CUDA, GPUApi::OpenCL }) {
        const GPUApiBackend* backend = appPTR->getGPUBackend(api);
        if ( !other && backend && backend->hasUsableDevice() ) {
            other = api;
        }
    }
    if (!other) {
        NatronTest::skip("no device of another API than OpenGL");

        return;
    }
    NatronTest::ScopedGPURendering openGL;
    NatronTest::ScopedGPURendering otherApi(Settings::eEnableOpenGLEnabled, *other);
    KnobStringPtr order = std::dynamic_pointer_cast<KnobString>( appPTR->getCurrentSettings()->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(order); // (restored by the objects above)

    // input -> node with the property -> root
    NatronTest::NodeScope nodes;
    NodePtr input = nodes.create(kGPUApis);
    NodePtr inChain = nodes.create(kInChain);
    NodePtr root = nodes.create(kGPUApis);
    ASSERT_TRUE(input && inChain && root);
    ASSERT_TRUE( inChain->connectInput(input, 0) && root->connectInput(inChain, 0) );
    const std::string a = gpuApiName(*other), b = gpuApiName(GPUApi::OpenGL);
    const auto setList = [](const NodePtr& node, const std::string& list) {
        std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) )->setValue(list);
    };
    const auto rendersWith = [&](const std::string& inputApi, const std::string& rootApi) -> std::string {
        setList(input, inputApi + ",CPU");
        setList(root, rootApi + ",CPU");
        appPTR->clearAllCaches();
        const std::string label = "GPUApisInChain.";
        // what rendered it, once per render
        const std::vector<std::pair<std::string, std::string> > counters = { { "OpenGL", b }, { "CPU", "CPU" }, { a, a }, { a + "Textures", a } };
        std::vector<int> before;
        for (const auto& c : counters) {
            before.push_back( NatronTestPlugin::counter(label + c.first) );
        }
        if ( !NatronTestPlugin::renderFrame(root, 0.) ) {
            return "failed";
        }
        std::string ret;
        for (std::size_t i = 0; i < counters.size(); ++i) {
            for (int n = NatronTestPlugin::counter(label + counters[i].first) - before[i]; n > 0; --n) {
                ret += (ret.empty() ? "" : "+") + counters[i].second;
            }
        }

        return ret.empty() ? "no render" : ret;
    };

    for (const std::string& list : { a + "," + b + ",CPU", b + "," + a + ",CPU" }) {
        SCOPED_TRACE(list);
        order->setValue(list);
        EXPECT_EQ( a, rendersWith(a, a) );
        EXPECT_EQ( b, rendersWith(b, b) );
        EXPECT_EQ( "CPU", rendersWith(a, b) );
        EXPECT_EQ( "CPU", rendersWith(b, a) );
    }
    // the input renders with both: a second one, as another image input
    NodePtr second = nodes.create(kGPUApis);
    ASSERT_TRUE( second && inChain->connectInput(second, 1) );
    setList(second, b + ",CPU");
    EXPECT_EQ( a, rendersWith(a, a) );
    EXPECT_EQ( b, rendersWith(a, b) );
    // the API that satisfies the rule fails: the CPU, the other one doesn't satisfy it
    setList(second, a + ",CPU");
    KnobBoolPtr fail = std::dynamic_pointer_cast<KnobBool>( inChain->getKnobByName("failOpenGL") );
    ASSERT_TRUE(fail);
    fail->setValue(true);
    appPTR->clearAllCaches();
    setList(input, b + ",CPU");
    setList(root, b + ",CPU");
    const int cpuRenders = NatronTestPlugin::counter("GPUApisInChain.CPU");
    EXPECT_TRUE( NatronTestPlugin::renderFrame(root, 0.) );
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GPUApisInChain.CPU") );
}
