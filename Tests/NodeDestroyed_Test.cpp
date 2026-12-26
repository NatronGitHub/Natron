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

#include <algorithm>
#include <chrono>
#include <memory>
#include <thread>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QEvent>
#include <QTemporaryDir>

#include <ofxGPURender.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/GPURender.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Plugin.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"
#include "Engine/WriteNode.h"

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

namespace {
// Whether node is among the nodes of its project
bool
isInProject(const ProjectPtr& project,
            const NodePtr& node)
{
    const NodesList nodes = project->getNodes();

    return std::find(nodes.begin(), nodes.end(), node) != nodes.end();
}
} // anonymous namespace

// A destruction that doesn't block (Effect.destroy()) is deferred while the node processes or a Python callback runs
// (Node::destroyNode()): a watcher thread waits for the processing to quit, and its queued signal ends the destruction
// on the main thread. When no event loop delivers it (NatronRenderer -t, whose script ends with natron.quit(): the
// project closes at exit, #2623), the blocking destruction of the project's close ends it. It left the watcher: the node
// and the watcher held each other, so neither was deleted, and the watcher's thread still ran at exit. The signal that
// the watcher had queued, delivered after the blocking destruction, then ended the destruction a second time.
TEST(NodeDestroyed, BlockingDestroyEndsADeferredDestruction)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const ProjectPtr project = app->getProject();
    for (int signalQueued = 0; signalQueued < 2; ++signalQueued) {
        NodePtr node = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(node) );
        const std::weak_ptr<Node> weakNode = node;
        {
            Node::PythonCallbackScope callback; // as from a Python callback: the destruction is deferred
            node->destroyNode(false /*blockingDestroy*/, false /*autoReconnect*/);
        }
        ASSERT_TRUE( node->getEffectInstance() ) << "the destruction was not deferred";
        EXPECT_TRUE( isInProject(project, node) );
        if (signalQueued) {
            // the watcher's task (a Dot doesn't process) ends at once: let it queue its signal. Nothing outside the
            // node shows that it did: on a host so loaded that the watcher's thread didn't run within 200 ms, the
            // blocking destruction drops the task, and this case tests what the first one does.
            std::this_thread::sleep_for( std::chrono::milliseconds(200) );
        }
        // as the close of the project, with no event loop meanwhile
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        EXPECT_FALSE( node->getEffectInstance() );
        EXPECT_FALSE( isInProject(project, node) );
        if (signalQueued) {
            // the node is still alive: its slot gets the signal, and finds the destruction ended
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            EXPECT_FALSE( node->getEffectInstance() );
        }
        node.reset();
        EXPECT_TRUE( weakNode.expired() ) << "the node and its watcher still hold each other (signal queued: " << signalQueued << ")";
    }
}

// The same for a group: the watcher of its deferred destruction also quits the nodes in it, which the close of the
// project destroys before the group (NodeCollection::clearNodesInternal()): it stops the watcher first, so that no
// thread quits a node while the main thread destroys it.
TEST(NodeDestroyed, ProjectCloseEndsADeferredDestructionOfAGroup)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const ProjectPtr project = app->getProject();
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr inner = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
    ASSERT_TRUE( bool(inner) );
    const std::weak_ptr<Node> weakGroupNode = groupNode;
    const std::weak_ptr<Node> weakInner = inner;
    group.reset();
    inner.reset();
    {
        Node::PythonCallbackScope callback; // as from a Python callback: the destruction is deferred
        groupNode->destroyNode(false /*blockingDestroy*/, false /*autoReconnect*/);
    }
    ASSERT_TRUE( groupNode->getEffectInstance() ) << "the destruction was not deferred";
    EXPECT_TRUE( isInProject(project, groupNode) );
    // as the close of the project at the exit of NatronRenderer -t (Project::reset(true, true)), with no event loop
    // meanwhile, so that no signal of the watcher is delivered: the blocking destruction of all the nodes
    project->clearNodesBlocking();
    EXPECT_FALSE( groupNode->getEffectInstance() );
    EXPECT_FALSE( isInProject(project, groupNode) );
    groupNode.reset();
    EXPECT_TRUE( weakGroupNode.expired() ) << "the group and its watcher still hold each other";
    EXPECT_TRUE( weakInner.expired() ) << "the node in the group is still alive";
    // a signal that the watcher queued meanwhile went with the group
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
}

// In background mode (NatronRenderer), a destruction that doesn't block, deferred only because the node processes, is
// done at once: no event loop would deliver the signal of the watcher that ends it. Effect.destroy() just after
// app.render() deferred the destruction of each Write (its scheduler thread is still there after the render): the Write
// stayed in the project, and its watcher thread ran, until the project closed at exit, where the eight Writes of
// headless.roto_shape_after_render raced its close (#2623). A Write is a group that renders with its own engine, with its
// writer inside: the third case; the first two are an output alone and an output inside a group that doesn't render.
TEST(NodeDestroyed, DestroyAfterARenderInBackgroundIsImmediate)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    ASSERT_TRUE( appPTR->isBackground() );
    const NatronTest::SmallProjectScope smallProject("NodeDestroyed");
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    enum class Case
    {
        eOutput,
        eOutputInGroup,
        eWrite
    };
    for ( Case c : { Case::eOutput, Case::eOutputInGroup, Case::eWrite } ) {
        SCOPED_TRACE(c == Case::eOutput ? "an output" : c == Case::eOutputInGroup ? "an output in a group" : "a Write");
        if ( (c == Case::eWrite) && !NatronTest::isPluginAvailable(PLUGINID_OFX_WRITEOIIO) ) {
            NatronTest::skipPart("the Write case: plug-in " PLUGINID_OFX_WRITEOIIO " not found (needs openfx-io in OFX_PLUGIN_PATH)");
            continue;
        }
        NodePtr groupNode;
        NodeCollectionPtr collection = project;
        if (c == Case::eOutputInGroup) {
            groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
            ASSERT_TRUE( bool(groupNode) );
            collection = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
            ASSERT_TRUE( bool(collection) );
        }
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator, collection);
        NodePtr output;
        NodePtr inner; // the node inside the destroyed one, if any
        if (c == Case::eWrite) {
            CreateNodeArgs args( PLUGINID_NATRON_WRITE, project );
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
            args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, tmpDir.path().toStdString() + "/out.####.exr" );
            output = appPTR->getTopLevelInstance()->createNode(args);
            ASSERT_TRUE( bool(output) );
            WriteNode* write = dynamic_cast<WriteNode*>( output->getEffectInstance().get() );
            ASSERT_TRUE(write != NULL);
            inner = write->getEmbeddedWriter();
            ASSERT_TRUE( bool(inner) );
        } else {
            output = NatronTest::createNode(PLUGINID_NATRON_DISKCACHE, collection);
        }
        ASSERT_TRUE( generator && output );
        ASSERT_TRUE( NodeCollection::connectNodes(0, generator, output) );
        NatronTestPlugin::renderSequence(output, 1, 1);
        ASSERT_FALSE( output->areAllProcessingThreadsQuit() ) << "nothing processes after the render: the destruction isn't deferred";

        // what Effect.destroy() does
        NodePtr destroyed = (c == Case::eOutputInGroup) ? groupNode : output;
        if (c == Case::eOutputInGroup) {
            inner = output;
        }
        const std::weak_ptr<Node> weakDestroyed = destroyed;
        const std::weak_ptr<Node> weakInner = inner;
        destroyed->destroyNode(false /*blockingDestroy*/, false /*autoReconnect*/);
        EXPECT_FALSE( destroyed->getEffectInstance() ) << "the destruction was deferred";
        EXPECT_FALSE( isInProject(project, destroyed) );
        if (c != Case::eOutputInGroup) {
            generator->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        destroyed.reset();
        generator.reset();
        output.reset();
        inner.reset();
        groupNode.reset();
        collection.reset();
        EXPECT_TRUE( weakDestroyed.expired() ) << "the node and its watcher still hold each other";
        EXPECT_TRUE( weakInner.expired() ) << "the node inside is still alive";
    }
}
