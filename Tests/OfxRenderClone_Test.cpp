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

// When two renders of an instance-safe plug-in run at the same time, Natron renders the second one with a
// render clone of the effect (EffectInstance::getOrCreateRenderInstance()), and keeps the clone for the
// next renders. The clones share the parameter and clip instances of their main instance. They were
// destroyed by ~EffectInstance() of the main instance, after ~OfxEffectInstance() had destroyed its
// parameters, so that the destructor of a clone went through dangling parameters: Natron crashed on quit
// in OfxEffectInstance::destroyInteracts() (#1801).
// A render clone is a new instance of the plug-in: in its kOfxActionCreateInstance, kOfxPropInstanceData is
// NULL (its default, "unique to each plug-in instance", ofxCore.h), not the main instance's pointer (#1385).
// A render clone reports the extra planes of its node (kNatronOfxExtraCreatedPlanes: the project's default planes
// and the node's user-created ones), as the main instance does: the property is computed by a get hook, which the
// copied property set didn't have (#2023). Its values stay valid when the plug-in reads the property again: each
// read replaced the strings that the previous read had returned (#2030). When the user adds a plane to the node, the
// next read reports it: the strings are kept only while the planes don't change (#2192).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <QtCore/QElapsedTimer>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginRenderClone "net.natron.test.RenderClone"

NATRON_NAMESPACE_USING

namespace {
// Wait (5 s at most) until the counter of the test plug-in has the value
bool
waitForCounter(const char* name,
               int value)
{
    QElapsedTimer timer;

    timer.start();
    while ( (NatronTestPlugin::counter(name) != value) && (timer.elapsed() < 5000) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }

    return NatronTestPlugin::counter(name) == value;
}
} // anonymous namespace

TEST(OfxRenderClone, DestroyedBeforeMainInstance)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginRenderClone) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginRenderClone);

        return;
    }
    const int created = NatronTestPlugin::counter("RenderClone.created");
    const int destroyedBeforeLater = NatronTestPlugin::counter("RenderClone.destroyedBeforeLater");
    const int instanceDataAtCreate = NatronTestPlugin::counter("RenderClone.instanceDataAtCreate");
    const int renderWithExtraPlanes = NatronTestPlugin::counter("RenderClone.renderWithExtraPlanes");
    const int renderWithoutExtraPlanes = NatronTestPlugin::counter("RenderClone.renderWithoutExtraPlanes");
    const int renderWithMovedExtraPlane = NatronTestPlugin::counter("RenderClone.renderWithMovedExtraPlane");
    const int renderWithProjectInfo = NatronTestPlugin::counter("RenderClone.renderWithProjectInfo");
    const int renderWithoutProjectInfo = NatronTestPlugin::counter("RenderClone.renderWithoutProjectInfo");
    ASSERT_EQ( 0, NatronTestPlugin::counter("RenderClone.live") );

    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginRenderClone);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( created + 1, NatronTestPlugin::counter("RenderClone.created") );

    // A render of frame 1 on the main instance blocks in the plug-in; meanwhile, a render of frame 2 needs a
    // render clone.
    NatronTestPlugin::setCounter("RenderClone.blockRender", 1);
    bool rendered1 = false;
    bool rendered2 = false;
    std::thread render1([&node, &rendered1]() {
        rendered1 = bool( NatronTestPlugin::renderFrame(node, 1.) );
    });
    EXPECT_TRUE( waitForCounter("RenderClone.inRender", 1) );
    std::thread render2([&node, &rendered2]() {
        rendered2 = bool( NatronTestPlugin::renderFrame(node, 2.) );
    });
    EXPECT_TRUE( waitForCounter("RenderClone.created", created + 2) );
    NatronTestPlugin::setCounter("RenderClone.blockRender", 0);
    render1.join();
    render2.join();
    EXPECT_TRUE(rendered1);
    EXPECT_TRUE(rendered2);
    // the main instance and its clone, which the effect keeps for the next renders
    EXPECT_EQ( 2, NatronTestPlugin::counter("RenderClone.live") );
    // the clone started with no instance data, although the main instance had set its own
    EXPECT_EQ( instanceDataAtCreate, NatronTestPlugin::counter("RenderClone.instanceDataAtCreate") );
    // both renders, on the main instance and on the clone, saw the extra planes (the project has five by default)
    EXPECT_EQ( renderWithExtraPlanes + 2, NatronTestPlugin::counter("RenderClone.renderWithExtraPlanes") );
    EXPECT_EQ( renderWithoutExtraPlanes, NatronTestPlugin::counter("RenderClone.renderWithoutExtraPlanes") );
    // and the string of the first extra plane stayed valid while they read the property again
    EXPECT_EQ( renderWithMovedExtraPlane, NatronTestPlugin::counter("RenderClone.renderWithMovedExtraPlane") );
    // and the project size and frame rate: HostSupport's copy constructor reinstalls their get hooks on the clone
    // (openfx#384), without which the clone read 0
    EXPECT_EQ( renderWithProjectInfo + 2, NatronTestPlugin::counter("RenderClone.renderWithProjectInfo") );
    EXPECT_EQ( renderWithoutProjectInfo, NatronTestPlugin::counter("RenderClone.renderWithoutProjectInfo") );

    // as on quit (Project::reset(), Node::doDestroyNodeInternalEnd()), where the crash was seen; this also
    // destroys any node that an earlier test left in the project, as DeepGraphRender_Test.cpp does
    node.reset();
    appPTR->getTopLevelInstance()->getProject()->reset(false /*aboutToQuit*/, true /*blocking*/);
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderClone.live") );
    EXPECT_EQ( destroyedBeforeLater, NatronTestPlugin::counter("RenderClone.destroyedBeforeLater") );
}

// A plane that the user adds to the node (Node::addUserComponents(), the "New..." entry of the output layer menu)
// shows up in kNatronOfxExtraCreatedPlanes at the next read, which must not keep the strings of the previous one (#2192).
TEST(OfxRenderClone, NewUserPlaneInExtraPlanes)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginRenderClone) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginRenderClone);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginRenderClone);
    ASSERT_TRUE( bool(node) );
    const int renderWithUserPlane = NatronTestPlugin::counter("RenderClone.renderWithUserPlane");

    // two different frames (the plug-in is frame varying), so that the second one is not taken from the cache
    ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    const int planesBefore = NatronTestPlugin::counter("RenderClone.lastExtraPlanes");
    EXPECT_LT(0, planesBefore); // the project's default planes
    EXPECT_EQ( renderWithUserPlane, NatronTestPlugin::counter("RenderClone.renderWithUserPlane") );

    // the name the plug-in looks for (Tests/OfxTestPlugin/NatronTestPluginRenderClone.cpp)
    const std::vector<std::string> channels = { "U", "V" };
    // adding a plane also selects it as the output layer, which the plug-in doesn't render: select the colour plane again
    KnobChoicePtr outputLayer = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(kOutputChannelsKnobName) );
    ASSERT_TRUE( bool(outputLayer) );
    const int colourPlane = outputLayer->getValue();
    ASSERT_TRUE( node->addUserComponents( ImagePlaneDesc("RenderCloneUserPlane", "RenderCloneUserPlane", "UV", channels) ) );
    // without a menu (Effect.addUserPlane()), the plane is selected in the output layer menu, as before #2617
    EXPECT_EQ( "RenderCloneUserPlane", outputLayer->getActiveEntry().id );
    outputLayer->setValue(colourPlane);
    ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(node, 2.) ) );
    EXPECT_EQ( planesBefore + 1, NatronTestPlugin::counter("RenderClone.lastExtraPlanes") );
    EXPECT_EQ( renderWithUserPlane + 1, NatronTestPlugin::counter("RenderClone.renderWithUserPlane") );

    node.reset();
    appPTR->getTopLevelInstance()->getProject()->reset(false /*aboutToQuit*/, true /*blocking*/);
}

// A Python project creates the user planes of a node (lastNode.addUserPlane()), which selects each of them in the
// output layer menu, before it sets the parameters: the menu set back to its default after the plane was created is
// written too, and reloads at its default, not with the plane selected (#2873). The .ntp format restores it anyway.
TEST(OfxRenderClone, PythonProjectKeepsTheOutputLayerAtItsDefault)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginRenderClone) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginRenderClone);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginRenderClone);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr outputLayer = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(kOutputChannelsKnobName) );
    ASSERT_TRUE( bool(outputLayer) );
    EXPECT_EQ( outputLayer, node->getOutputPlaneMenu() );
    const int colourPlane = outputLayer->getValue();
    const std::string colourPlaneID = outputLayer->getActiveEntry().id;
    const std::vector<std::string> channels = { "U", "V" };
    ASSERT_TRUE( node->addUserComponents( ImagePlaneDesc("RenderCloneUserPlane", "RenderCloneUserPlane", "UV", channels) ) );
    ASSERT_EQ( "RenderCloneUserPlane", outputLayer->getActiveEntry().id );
    outputLayer->setValue(colourPlane);
    ASSERT_EQ( colourPlaneID, outputLayer->getActiveEntry().id );
    const std::string name = node->getScriptName();
    outputLayer.reset();
    node.reset();

    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("OutputLayer.py"), &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("OutputLayer.py") ) );
    node = project->getNodeByName(name);
    ASSERT_TRUE( bool(node) );
    std::list<ImagePlaneDesc> created;
    node->getUserCreatedComponents(&created);
    ASSERT_EQ( 1u, created.size() );
    outputLayer = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(kOutputChannelsKnobName) );
    ASSERT_TRUE( bool(outputLayer) );
    EXPECT_EQ( colourPlaneID, outputLayer->getActiveEntry().id );
}
