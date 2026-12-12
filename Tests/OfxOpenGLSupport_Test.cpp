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

// OpenGL render support (#1384):
// - when kOfxActionOpenGLContextAttached returns kOfxStatFailed, "the host should not attempt to run the
//   plug-in in OpenGL render mode" (ofxGPURender.h): the frame is rendered on the CPU, and OpenGL is not
//   tried again; a plug-in that needs OpenGL fails, without attaching again;
// - a plug-in that needs OpenGL, rendered where OpenGL rendering is disabled or unavailable, fails with a
//   message saying why, without being called.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>

#include <ofxGPURender.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/GPUContextPool.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"

// Tests/OfxTestPlugin/NatronTestPluginOpenGL.cpp
#define kNatronTestPluginGLAttachFailed "net.natron.test.GLAttachFailed"
#define kNatronTestPluginGLAttachFailedNeeded "net.natron.test.GLAttachFailedNeeded"
#define kNatronTestPluginGLAttachFailedNeededCPU "net.natron.test.GLAttachFailedNeededCPU"

NATRON_NAMESPACE_USING

namespace {
// OpenGL first: without a usable OpenGL renderer at startup, the plug-in scan doesn't offer GLAttachFailedNeeded
// (HostSupport's ImageEffect::canRenderOnHost()), and the test is skipped rather than failed (TestsOpenGLSoftware runs
// it on Linux with a software renderer)
bool
canRunTest(const char* pluginID,
           bool needsOpenGL)
{
    if (needsOpenGL) {
        return NatronTest::requireOpenGLRendering() && NatronTestPlugin::requireTestPlugins({ pluginID });
    }

    return NatronTestPlugin::requireGPUOnlyTestPlugin( pluginID,
                                                       NatronTestPlugin::hostSupportsAnyGPUApi({ kOfxImageEffectPropOpenGLRenderSupported }) );
}

using NatronTest::createNode;

// Render the output of node at time, view 0 and scale 1, as an interactive render. Returns the rendered
// image, or a null image if the render failed.
ImagePtr
renderFrame(const NodePtr& node,
            double time)
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const unsigned int mipmapLevel = 0;
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    RectD rod;
    bool isProjectFormat;
    StatusEnum stat = effect->getRegionOfDefinition_public(node->getHashValue(), time, scale, view, &rod, &isProjectFormat);

    if ( (stat == eStatusFailed) || rod.isNull() ) {
        return ImagePtr();
    }
    const RectI renderWindow = rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) );
    RenderingFlagSetter flagIsRendering(node);
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameRenderArgs( time, view,
                                              true, // isRenderUserInteraction
                                              false, // isSequential
                                              abortInfo,
                                              node, // tree root
                                              0, // texture index
                                              node->getApp()->getTimeLine().get(),
                                              NodePtr(), // rotoPaint node
                                              false, // isAnalysis
                                              false, // isDraft
                                              RenderStatsPtr() );
    FrameRequestMap request;
    stat = EffectInstance::computeRequestPass(time, view, mipmapLevel, rod, node, request);
    if (stat == eStatusFailed) {
        return ImagePtr();
    }
    frameRenderArgs.updateNodesRequest(request);

    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs( time, scale, mipmapLevel, view,
                                                                                                  true, // byPassCache
                                                                                                  renderWindow, rod, planes,
                                                                                                  effect->getBitDepth(-1),
                                                                                                  false, // calledFromGetImage
                                                                                                  effect.get(),
                                                                                                  eStorageModeRAM, // returnStorage
                                                                                                  time ) ); // callerRenderTime
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;
    try {
        if ( (effect->renderRoI(*renderArgs, &outputPlanes) != EffectInstance::eRenderRoIRetCodeOk) || outputPlanes.empty() ) {
            return ImagePtr();
        }
    } catch (const std::exception& e) {
        std::cerr << "renderFrame: " << e.what() << std::endl;

        return ImagePtr();
    }

    return outputPlanes.begin()->second;
}
// Turns off the OpenGL switch of a plug-in (Preferences > Plug-ins) while it lives
class PluginOpenGLOff
{
public:
    explicit PluginOpenGLOff(const char* pluginID)
        : _plugin( appPTR->getPluginBinary(QString::fromUtf8(pluginID), -1, -1, false) )
    {
        if (_plugin) {
            _wasEnabled = _plugin->isOpenGLEnabled();
            _plugin->setOpenGLEnabled(false);
        }
    }

    ~PluginOpenGLOff()
    {
        if (_plugin) {
            _plugin->setOpenGLEnabled(_wasEnabled);
        }
    }

    PluginOpenGLOff(const PluginOpenGLOff&) = delete;
    PluginOpenGLOff& operator=(const PluginOpenGLOff&) = delete;

    Plugin* plugin() const { return _plugin; }

private:
    Plugin* _plugin;
    bool _wasEnabled = true;
};
} // anonymous namespace

// ContextAttached fails: the frame is rendered on the CPU, and OpenGL is not tried again.
TEST(OfxOpenGLSupport, ContextAttachFailedRendersOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailed, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    ASSERT_TRUE( appPTR->getCurrentSettings()->isOpenGLRenderingEnabled() );
    NodePtr node = createNode(kNatronTestPluginGLAttachFailed);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, node->getCurrentOpenGLRenderSupport() );

    const int attach = NatronTestPlugin::counter("GLAttachFailed.attach");
    const int glRenders = NatronTestPlugin::counter("GLAttachFailed.glRenders");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailed.cpuRenders");
    EXPECT_TRUE( bool( renderFrame(node, 1.) ) ) << "the render failed instead of falling back to the CPU";
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("GLAttachFailed.attach") );
    EXPECT_EQ( glRenders, NatronTestPlugin::counter("GLAttachFailed.glRenders") );
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GLAttachFailed.cpuRenders") );
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );

    // the next render does not try OpenGL again
    EXPECT_TRUE( bool( renderFrame(node, 2.) ) );
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("GLAttachFailed.attach") );
    EXPECT_EQ( cpuRenders + 2, NatronTestPlugin::counter("GLAttachFailed.cpuRenders") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("GLAttachFailed.detach") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The same plug-in (OpenGL "true"), with its OpenGL switch off in Preferences > Plug-ins: it renders on the CPU
// without taking an OpenGL context (Node::getCurrentOpenGLRenderSupport()).
TEST(OfxOpenGLSupport, ContextAttachNotTriedWhenOpenGLIsOffForThePlugin)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailed, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    PluginOpenGLOff off(kNatronTestPluginGLAttachFailed);
    ASSERT_TRUE( off.plugin() );
    NodePtr node = createNode(kNatronTestPluginGLAttachFailed);
    ASSERT_TRUE( bool(node) );
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );

    const int attach = NatronTestPlugin::counter("GLAttachFailed.attach");
    const int glRenders = NatronTestPlugin::counter("GLAttachFailed.glRenders");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailed.cpuRenders");
    EXPECT_TRUE( bool( renderFrame(node, 1.) ) );
    EXPECT_EQ( attach, NatronTestPlugin::counter("GLAttachFailed.attach") ) << "no OpenGL context";
    EXPECT_EQ( glRenders, NatronTestPlugin::counter("GLAttachFailed.glRenders") );
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GLAttachFailed.cpuRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// ContextAttached fails for a plug-in that needs OpenGL: the render fails, and the next render does not
// attach again.
TEST(OfxOpenGLSupport, ContextAttachFailedNeeded)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeeded, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeeded);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );
    // OpenGL rendering is enabled: no "OpenGL unavailable" message
    EXPECT_TRUE( node->getOpenGLRenderUnavailableMessage().isEmpty() );

    const int attach = NatronTestPlugin::counter("GLAttachFailedNeeded.attach");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeeded.cpuRenders");
    EXPECT_FALSE( bool( renderFrame(node, 1.) ) );
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("GLAttachFailedNeeded.attach") );
    EXPECT_FALSE( bool( renderFrame(node, 2.) ) );
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("GLAttachFailedNeeded.attach") );
    EXPECT_EQ( cpuRenders, NatronTestPlugin::counter("GLAttachFailedNeeded.cpuRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// A plug-in that needs OpenGL, rendered where OpenGL rendering is disabled, fails with a message saying why.
TEST(OfxOpenGLSupport, NeededButDisabled)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeeded, false) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
    ASSERT_FALSE( appPTR->getCurrentSettings()->isOpenGLRenderingEnabled() );
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeeded);
    ASSERT_TRUE( bool(node) );
    // the reason (set as a persistent message when it renders, which is only printed in background mode)
    EXPECT_FALSE( node->getOpenGLRenderUnavailableMessage().isEmpty() );

    // the render fails without calling the plug-in
    const int attach = NatronTestPlugin::counter("GLAttachFailedNeeded.attach");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeeded.cpuRenders");
    EXPECT_FALSE( bool( renderFrame(node, 1.) ) );
    EXPECT_EQ( attach, NatronTestPlugin::counter("GLAttachFailedNeeded.attach") );
    EXPECT_EQ( cpuRenders, NatronTestPlugin::counter("GLAttachFailedNeeded.cpuRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// A plug-in that needs OpenGL, with its OpenGL switch off in Preferences > Plug-ins: the render fails without calling
// it, and its node says to turn the switch on, which the render reads each time (no restart).
TEST(OfxOpenGLSupport, NeededButDisabledForThePluginSaysSo)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeeded, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeeded);
    ASSERT_TRUE( bool(node) );
    PluginOpenGLOff off(kNatronTestPluginGLAttachFailedNeeded);
    ASSERT_TRUE( off.plugin() );

    const int attach = NatronTestPlugin::counter("GLAttachFailedNeeded.attach");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeeded.cpuRenders");
    // (in background mode, the persistent message goes to stdout)
    testing::internal::CaptureStdout();
    EXPECT_FALSE( bool( renderFrame(node, 1.) ) );
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ( attach, NatronTestPlugin::counter("GLAttachFailedNeeded.attach") );
    EXPECT_EQ( cpuRenders, NatronTestPlugin::counter("GLAttachFailedNeeded.cpuRenders") );
    EXPECT_NE( std::string::npos, output.find("needs OpenGL rendering, which is disabled in the Preferences for this plug-in: please enable it.") )
            << output;
    EXPECT_EQ( std::string::npos, output.find("restart") ) << output;

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// A plug-in that needs OpenGL but set kOfxImageEffectPropCPURenderSupported to "true" itself may render on the CPU
// (openfx HostSupport's ImageEffect::canRenderOnCPU()): when attaching the context fails, the frame is rendered again
// on the CPU (OpenGL::cpuRetryAllowed()), and OpenGL is not tried again. With the default "true", it fails
// (ContextAttachFailedNeeded).
TEST(OfxOpenGLSupport, ContextAttachFailedNeededWithCPURendersOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeededCPU, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeededCPU);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, node->getPlugin()->getPluginOpenGLRenderSupport() );
    EXPECT_TRUE( node->getEffectInstance()->canRenderOnCPU() );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, node->getCurrentOpenGLRenderSupport() ) << "renders as OpenGL \"true\"";

    const int attach = NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach");
    const int glRenders = NatronTestPlugin::counter("GLAttachFailedNeededCPU.glRenders");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders");
    EXPECT_TRUE( bool( renderFrame(node, 1.) ) ) << "the render failed instead of falling back to the CPU";
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach") );
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders") );
    EXPECT_TRUE( bool( renderFrame(node, 2.) ) );
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach") ) << "OpenGL is not tried again";
    EXPECT_EQ( cpuRenders + 2, NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders") );
    EXPECT_EQ( glRenders, NatronTestPlugin::counter("GLAttachFailedNeededCPU.glRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The same plug-in, rendered where OpenGL rendering is disabled: it renders on the CPU (NeededButDisabled: it fails
// with the default "true").
TEST(OfxOpenGLSupport, NeededButDisabledWithCPURendersOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeededCPU, false) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
    ASSERT_FALSE( appPTR->getCurrentSettings()->isOpenGLRenderingEnabled() );
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeededCPU);
    ASSERT_TRUE( bool(node) );

    const int attach = NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders");
    EXPECT_TRUE( bool( renderFrame(node, 1.) ) );
    EXPECT_EQ( attach, NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach") );
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The same plug-in, where OpenGL rendering is enabled but the node's GPU Rendering is Disabled: as a plug-in whose
// OpenGL is "true", it renders on the CPU without taking an OpenGL context (Node::getCurrentOpenGLRenderSupport()
// checks the node, the project and a failed attach for it too).
TEST(OfxOpenGLSupport, NeededButDisabledOnTheNodeWithCPURendersOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeededCPU, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeededCPU);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr nodeGPU = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("enableGPURendering") );
    ASSERT_TRUE(nodeGPU);
    nodeGPU->setValue(1); // Disabled
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );

    const int attach = NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders");
    EXPECT_TRUE( bool( renderFrame(node, 1.) ) );
    EXPECT_EQ( attach, NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach") ) << "no OpenGL context";
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The same plug-in, with its OpenGL switch off in Preferences > Plug-ins: it renders on the CPU without taking an
// OpenGL context, as a plug-in whose OpenGL is "true" (ContextAttachNotTriedWhenOpenGLIsOffForThePlugin). A plug-in
// that needs OpenGL without its own CPU "true" fails there, with the reason (renderRoI).
TEST(OfxOpenGLSupport, NeededButDisabledForThePluginWithCPURendersOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLAttachFailedNeededCPU, true) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    PluginOpenGLOff off(kNatronTestPluginGLAttachFailedNeededCPU);
    ASSERT_TRUE( off.plugin() );
    NodePtr node = createNode(kNatronTestPluginGLAttachFailedNeededCPU);
    ASSERT_TRUE( bool(node) );
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );

    const int attach = NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach");
    const int cpuRenders = NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders");
    EXPECT_TRUE( bool( renderFrame(node, 1.) ) );
    EXPECT_EQ( attach, NatronTestPlugin::counter("GLAttachFailedNeededCPU.attach") ) << "no OpenGL context";
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GLAttachFailedNeededCPU.cpuRenders") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
