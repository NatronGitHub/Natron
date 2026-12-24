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

// A render thread keeps the effect of a node while the main thread destroys the node (Node::destroyNode() removes the
// effect from it), and it still calls the Node methods of its render paths. Those methods read the effect through
// Node::getEffectInstance(), under its mutex, and give a neutral answer for a destroyed node. They read the member
// directly and dereferenced the null effect: a crash on the render thread (RendererDeleteDuringRenderTest), here
// deterministic on the main thread.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <ofxGPURender.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/EffectInstance.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/GPURender.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"

// Tests/OfxTestPlugin/NatronTestPluginGPUApis.cpp, NatronTestPluginOpenGL.cpp
#define kNatronTestPluginGPUApis "net.natron.test.GPUApis"
#define kNatronTestPluginGLAttachFailedNeededCPU "net.natron.test.GLAttachFailedNeededCPU"

NATRON_NAMESPACE_USING

TEST(NodeDestroyed, RenderPathMethodsGiveNeutralAnswers)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus }) ) {
        return;
    }
    NodePtr node = NatronTest::createNode(kNatronTestPluginActionStatus);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->getEffectInstance() );
    ASSERT_EQ( 1, node->getNInputs() );
    // the NodePtr and the EffectInstancePtr that a render holds
    EffectInstancePtr effect = node->getEffectInstance();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_FALSE( node->getEffectInstance() );
    EXPECT_EQ( 0, node->getNInputs() );
    EXPECT_EQ( -1, node->getPreferredInput() );
    EXPECT_FALSE( node->isNodeDisabled() );
    EXPECT_TRUE( node->aborted() );
    EXPECT_FALSE( node->message(eMessageTypeError, "a message of a destroyed node") );
    EXPECT_FALSE( node->hasMandatoryInputDisconnected() );
    EXPECT_FALSE( node->isInputNode() );
    EXPECT_FALSE( node->isOutputNode() );
    EXPECT_FALSE( node->isOpenFXNode() );
    EXPECT_FALSE( node->isRotoPaintingNode() );
    EXPECT_FALSE( node->isTrackerNodePlugin() );
    EXPECT_FALSE( node->isEffectGroup() );
    EXPECT_FALSE( node->isEffectViewer() );
    EXPECT_FALSE( node->makePreviewByDefault() );
    EXPECT_EQ( eSequentialPreferenceNotSequential, node->getCurrentSequentialRenderSupport() );
    EXPECT_FALSE( node->shouldCacheOutput(false, 1., ViewIdx(0), 1) );
    EXPECT_FALSE( node->getKnobByName("disableNode") );
    EXPECT_TRUE( node->getKnobs().empty() );
    (void)node->findClosestSupportedComponents( -1, ImagePlaneDesc::getRGBAComponents() );
    EXPECT_FALSE( node->getPreferredInputNode() );
    node->clearLastRenderedImage();
    EXPECT_FALSE( effect->getNearestNonDisabled() );
}

// The GPU questions of the render path read the effect only for a plug-in that declares the API, or whose OpenGL is
// "needed": asked of a destroyed node of such a plug-in, they read the null effect (under its mutex) and give the
// plug-in's answer without the instance. That is the null path only: no test runs the race (a render thread that asks
// while destroyNode() runs); the fix reads the effect as getEffectInstance() does, under its mutex.
TEST(NodeDestroyed, GPUQuestionsOfADestroyedGPUNode)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGPUApis }) ) {
        return;
    }
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginGPUApis);
        ASSERT_TRUE(node);
        ASSERT_NE( GPUSupport::None, node->getPlugin()->getGPUSupport(GPUApi::OpenCL) ) << "the plug-in declares OpenCL";
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        EXPECT_FALSE( node->getEffectInstance() );
        EXPECT_EQ( GPUSupport::None, node->getGPUApiLevels(GPUApi::OpenCL).plugin );
    }
    // OpenGL "needed", CPU "true" set by the plug-in (offered only where the host has OpenGL)
    if ( !NatronTestPlugin::requireGPUOnlyTestPluginPart( kNatronTestPluginGLAttachFailedNeededCPU,
                                                          NatronTestPlugin::hostSupportsAnyGPUApi({ kOfxImageEffectPropOpenGLRenderSupported }) ) ) {
        return;
    }
    NodePtr node = NatronTest::createNode(kNatronTestPluginGLAttachFailedNeededCPU);
    ASSERT_TRUE(node);
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, node->getPlugin()->getPluginOpenGLRenderSupport() );
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    EXPECT_FALSE( node->getEffectInstance() );
    // without the instance, the plug-in's "needed" (not "true": the CPU support is the instance's)
    EXPECT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );
}

// A frame whose tree root was destroyed before its render arguments are set: the setter sets none, instead of
// dereferencing the null effect, whether its tree is set up at once (the walk of the expression dependencies) or when
// it is used (the root's arguments). updateNodesRequest() then has nothing to set: the call only shows that the setter
// survives it.
TEST(NodeDestroyed, RenderArgsSetterOnADestroyedRoot)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus }) ) {
        return;
    }
    const ParallelRenderArgsSetter::TreeSetupEnum treeSetups[] = {
        ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupNow, ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed
    };
    for (ParallelRenderArgsSetter::TreeSetupEnum treeSetup : treeSetups) {
        NodePtr node = NatronTest::createNode(kNatronTestPluginActionStatus);
        ASSERT_TRUE(node);
        AppInstancePtr app = node->getApp();
        ASSERT_TRUE(app);
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        ASSERT_FALSE( node->getEffectInstance() );

        ParallelRenderArgsSetter frameRenderArgs( 1., ViewIdx(0),
                                                  true, // isRenderUserInteraction
                                                  false, // isSequential
                                                  AbortableRenderInfo::create(false, 0),
                                                  node, // tree root
                                                  0, // texture index
                                                  app->getTimeLine().get(),
                                                  NodePtr(), // rotoPaint node
                                                  false, // isAnalysis
                                                  false, // isDraft
                                                  RenderStatsPtr(),
                                                  FrameOrderRenderPtr(),
                                                  false, // isFrameRender
                                                  treeSetup );
        frameRenderArgs.updateNodesRequest( FrameRequestMap() );
    }
}
