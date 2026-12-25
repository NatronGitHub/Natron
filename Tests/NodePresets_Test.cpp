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

// Regression tests for https://github.com/NatronGitHub/Natron/issues/1247
// ("Loading a preset on Roto, RotoPaint or Tracker adds shapes/tracks instead of replacing them, and Undo
// duplicates them").
//
// Importing presets (and undoing it) goes through Node::loadKnobs() on an existing node, which loads the
// RotoContext and TrackerContext of the serialization: the items of the serialization must replace the
// current ones. Restoring a PyPlug from a project does the same on the children made by the PyPlug script
// (NodeCollectionSerialization::restoreFromSerialization() with createNodes == false). In both cases the
// node is already declared to Python: the loaded items must be declared, and the replaced ones removed.
// Undo of a preset restores the values that the node had before it (#2660).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <list>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // NATRON_PYTHON_NAMESPACE::interpretPythonScript
#include "Engine/Bezier.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoLayer.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
std::list<std::string>
shapeNames(const RotoContextPtr& context)
{
    std::list<std::string> names;
    std::list<RotoDrawableItemPtr> items = context->getCurvesByRenderOrder(false);

    for (std::list<RotoDrawableItemPtr>::iterator it = items.begin(); it != items.end(); ++it) {
        names.push_back( (*it)->getScriptName() );
    }

    return names;
}

std::list<std::string>
trackNames(const TrackerContextPtr& context)
{
    std::list<std::string> names;
    std::vector<TrackMarkerPtr> markers;

    context->getAllMarkers(&markers);
    for (std::size_t i = 0; i < markers.size(); ++i) {
        names.push_back( markers[i]->getScriptName_mt_safe() );
    }

    return names;
}

// Runs a Python script (made of asserts): it must not raise
void
checkPython(const std::string& script)
{
    std::string err, output;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output);

    EXPECT_TRUE(ok) << script << err;
    EXPECT_EQ(std::string(), err) << script;
}

// The Python name of a node, e.g. "app1.Roto1"
std::string
pythonName(const NodePtr& node)
{
    return node->getApp()->getAppIDString() + "." + node->getFullyQualifiedName();
}

void
checkRotoLoadReplacesShapes(const char* pluginID)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    RotoContextPtr context = node->getRotoContext();
    ASSERT_TRUE( bool(context) );

    // State A: one shape in a sub-layer (the "preset")
    RotoLayerPtr layer = context->addLayer();
    ASSERT_TRUE( bool(layer) );
    BezierPtr shapeA = context->makeBezier(0., 0., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(shapeA) );
    const std::string nameA = shapeA->getScriptName();
    NodeSerializationPtr stateA = std::make_shared<NodeSerialization>(node);

    // State B: the sub-layer and its shape are deleted, another shape is drawn
    context->removeItem(layer);
    BezierPtr shapeB = context->makeBezier(10., 10., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE( bool(shapeB) );
    // the name of the deleted shape is free again: give this one a name of its own
    ASSERT_TRUE( shapeB->setScriptName("OtherBezier") );
    const std::string nameB = shapeB->getScriptName();
    const std::string fullNameB = shapeB->getFullyQualifiedName(); // e.g. "Layer1.OtherBezier"
    ASSERT_NE(nameA, nameB);
    NodeSerializationPtr stateB = std::make_shared<NodeSerialization>(node);
    ASSERT_EQ( std::list<std::string>(1, nameB), shapeNames(context) );

    // Load the preset: the shapes of state A replace those of state B
    node->loadKnobs(*stateA);
    EXPECT_EQ( std::list<std::string>(1, nameA), shapeNames(context) );
    EXPECT_EQ( 2u, context->getLayers().size() ); // base layer + sub-layer
    // and Python sees the loaded shape, not the replaced one
    RotoItemPtr loadedA = context->getItemByName(nameA);
    ASSERT_TRUE( bool(loadedA) );
    const std::string roto = pythonName(node) + ".roto";
    checkPython("assert " + roto + "." + loadedA->getFullyQualifiedName() + ".getScriptName() == '" + nameA + "'\n"
                "assert not hasattr(" + roto + "." + fullNameB.substr(0, fullNameB.find('.')) + ", '" + nameB + "')\n");

    // Undo (LoadNodePresetsCommand::undo() loads the previous state the same way)
    node->loadKnobs(*stateB);
    EXPECT_EQ( std::list<std::string>(1, nameB), shapeNames(context) );
    EXPECT_EQ( 1u, context->getLayers().size() );
    checkPython("assert " + roto + "." + fullNameB + ".getScriptName() == '" + nameB + "'\n");

    // Redo
    node->loadKnobs(*stateA);
    EXPECT_EQ( std::list<std::string>(1, nameA), shapeNames(context) );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
} // anonymous namespace

TEST(NodePresets, RotoLoadReplacesShapes)
{
    // Roto shapes are backed by OpenFX nodes (see RotoDrawableItem::createNodes())
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    checkRotoLoadReplacesShapes(PLUGINID_NATRON_ROTO);
}

TEST(NodePresets, RotoPaintLoadReplacesShapes)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    checkRotoLoadReplacesShapes(PLUGINID_NATRON_ROTOPAINT);
}

TEST(NodePresets, TrackerLoadReplacesTracks)
{
    // The Tracker node creates internal Transform and CornerPin nodes
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_TRACKER, app->getProject() );
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    TrackerContextPtr context = node->getTrackerContext();
    ASSERT_TRUE( bool(context) );

    // State A: two tracks (the "preset")
    TrackMarkerPtr trackA1 = context->createMarker();
    TrackMarkerPtr trackA2 = context->createMarker();
    std::list<std::string> namesA;
    namesA.push_back( trackA1->getScriptName_mt_safe() );
    namesA.push_back( trackA2->getScriptName_mt_safe() );
    NodeSerializationPtr stateA = std::make_shared<NodeSerialization>(node);

    // State B: those tracks are deleted, another one is created
    context->removeMarker(trackA1);
    context->removeMarker(trackA2);
    TrackMarkerPtr trackB = context->createMarker();
    std::list<std::string> namesB( 1, trackB->getScriptName_mt_safe() );
    NodeSerializationPtr stateB = std::make_shared<NodeSerialization>(node);
    ASSERT_EQ( namesB, trackNames(context) );

    // Load the preset
    node->loadKnobs(*stateA);
    EXPECT_EQ( namesA, trackNames(context) );
    // and Python sees the loaded tracks
    const std::string tracker = pythonName(node) + ".tracker";
    checkPython("assert " + tracker + "." + namesA.front() + ".getScriptName() == '" + namesA.front() + "'\n"
                "assert " + tracker + "." + namesA.back() + ".getScriptName() == '" + namesA.back() + "'\n");

    // Undo
    node->loadKnobs(*stateB);
    EXPECT_EQ( namesB, trackNames(context) );

    // Redo
    node->loadKnobs(*stateA);
    EXPECT_EQ( namesA, trackNames(context) );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// A pattern-matching track (the Tracker's "usePatternMatching") creates an internal TrackerPM node, which is
// obsolete (kOfxImageEffectPluginPropObsolete) and so not user-creatable: its creation was refused, and creating
// or loading such a track threw (#1513).
// The parameter exists only in DEBUG builds (NATRON_TRACKER_ENABLE_TRACKER_PM in Engine/TrackerContextPrivate.h);
// the others make the track as Tracker.createTrack(True) does, which crashed them (#1949).
TEST(NodePresets, TrackerLoadPatternMatchingTracks)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN, PLUGINID_OFX_TRACKERPM }, "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_TRACKER, app->getProject() );
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.add( app->createNode(args) );
    ASSERT_TRUE( bool(node) );
    TrackerContextPtr context = node->getTrackerContext();
    ASSERT_TRUE( bool(context) );
#ifdef DEBUG
    KnobBoolPtr usePM = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("usePatternMatching") );
    ASSERT_TRUE( bool(usePM) );
    usePM->setValue(true);
    ASSERT_TRUE( context->isTrackerPMEnabled() );

    TrackMarkerPtr track = context->createMarker();
#else
    TrackMarkerPtr track = context->createMarker(true);
#endif
    ASSERT_TRUE( bool(track) );
    EXPECT_TRUE( dynamic_cast<TrackMarkerPM*>( track.get() ) != NULL );
    const std::list<std::string> names( 1, track->getScriptName_mt_safe() );
    NodeSerializationPtr saved = std::make_shared<NodeSerialization>(node);

    // load it, as a project with that track does
    node->loadKnobs(*saved);
    EXPECT_EQ( names, trackNames(context) );
    std::vector<TrackMarkerPtr> markers;
    context->getAllMarkers(&markers);
    ASSERT_EQ( 1u, markers.size() );
    EXPECT_TRUE( dynamic_cast<TrackMarkerPM*>( markers[0].get() ) != NULL );
}

// A PyPlug script makes a shape on a Roto node inside the PyPlug; the project saved the node with that
// shape. When the project is loaded, the script runs again (the node gets its shape), then the node is
// restored from the project with Node::loadKnobs(): the node must have the shape once, and Python must
// see it.
TEST(NodePresets, ScriptMadeRotoRestoredFromProject)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_ROTO, app->getProject() );
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    RotoContextPtr context = node->getRotoContext();
    ASSERT_TRUE( bool(context) );
    const std::string roto = pythonName(node) + ".roto";

    // The "PyPlug script" makes the shape
    checkPython("b = " + roto + ".createBezier(0., 0., 1.)\n"
                "assert b is not None\n");
    std::list<std::string> names = shapeNames(context);
    ASSERT_EQ( 1u, names.size() );
    const std::string shapeName = names.front();
    NodeSerializationPtr saved = std::make_shared<NodeSerialization>(node);

    // The project restores the node
    node->loadKnobs(*saved);
    EXPECT_EQ( std::list<std::string>(1, shapeName), shapeNames(context) );
    RotoItemPtr loaded = context->getItemByName(shapeName);
    ASSERT_TRUE( bool(loaded) );
    checkPython("assert " + roto + "." + loaded->getFullyQualifiedName() + ".getScriptName() == '" + shapeName + "'\n");

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// LoadNodePresetsCommand::redo() keeps the state of the node before the preset, which undo() loads again. It kept a
// NodeSerialization of the node, which reads the values of its knobs when it is loaded: the undo loaded the preset's
// values, and the node kept them (#2660). The command now keeps makeDetachedNodeSerialization(), with the knobs at their
// defaults, which a NodeSerialization doesn't save: "wide" is at its default before the preset, which sets it. The
// undo also gives the knobs their expressions back, and removes those that the preset added: "fps" has an expression
// that the preset replaces, "par" has none, and the preset gives it one. The test calls the Engine functions that the
// command calls (Node::loadPreset(), Node::loadStateBeforePreset()).
TEST(NodePresets, UndoRestoresParameterValues)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    // the preset, saved from another node
    NodePtr presetNode = nodes.create(kNatronTestPluginGenerator);
    NodePtr node = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE(presetNode && node);
    KnobDoublePtr presetPar = std::dynamic_pointer_cast<KnobDouble>( presetNode->getKnobByName("par") );
    KnobDoublePtr presetFps = std::dynamic_pointer_cast<KnobDouble>( presetNode->getKnobByName("fps") );
    KnobDoublePtr par = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("par") );
    KnobDoublePtr fps = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("fps") );
    KnobBoolPtr presetWide = std::dynamic_pointer_cast<KnobBool>( presetNode->getKnobByName("wide") );
    KnobBoolPtr wide = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("wide") );
    ASSERT_TRUE(presetPar && presetFps && par && fps && presetWide && wide);
    presetPar->setExpression(0, "3", false, true);
    presetFps->setExpression(0, "25", false, true);
    presetWide->setValue(true);
    const NodeSerializationPtr preset = std::make_shared<NodeSerialization>(presetNode);
    par->setValue(2.);
    fps->setExpression(0, "12", false, true);
    ASSERT_FALSE( wide->getValue() ); // the default

    // as LoadNodePresetsCommand::redo()
    const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
    ASSERT_TRUE(before);
    node->loadPreset(*preset);
    EXPECT_EQ( 3., par->getValue() );
    EXPECT_EQ( "3", par->getExpression(0) );
    EXPECT_EQ( "25", fps->getExpression(0) );
    EXPECT_TRUE( wide->getValue() );

    // as LoadNodePresetsCommand::undo()
    node->loadStateBeforePreset(*before);
    EXPECT_EQ( 2., par->getValue() );
    EXPECT_EQ( "", par->getExpression(0) );
    EXPECT_EQ( "12", fps->getExpression(0) );
    EXPECT_EQ( 12., fps->getValue() );
    EXPECT_FALSE( wide->getValue() );
}

// A preset that gives a user parameter an expression, undone (#2539): the state before the preset, whose user
// parameter has no expression, is loaded over the preset's values (Node::loadKnobs() with overScriptValues), and the
// user parameters that it saves get their saved state whole, without the preset's expression. Before, the undo kept
// it: the user parameters, which a node saves whole, were not among the knobs whose expressions the load removes.
TEST(NodePresets, UndoRemovesTheExpressionOfAUserParameter)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr presetNode = nodes.create(kNatronTestPluginGenerator);
    NodePtr node = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE(presetNode && node);
    KnobDoublePtr gains[2];
    const NodePtr both[2] = { presetNode, node };
    for (int i = 0; i < 2; ++i) {
        const EffectInstancePtr effect = both[i]->getEffectInstance();
        const KnobPagePtr page = effect->getOrCreateUserPageKnob();
        gains[i] = effect->createDoubleKnob("gain", "Gain", 1, true);
        ASSERT_TRUE(page && gains[i]);
        page->addKnob(gains[i]);
    }
    gains[0]->setExpression(0, "3", false, true);
    const NodeSerializationPtr preset = std::make_shared<NodeSerialization>(presetNode);
    gains[1]->setValue(2.);

    // as LoadNodePresetsCommand::redo()
    const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
    ASSERT_TRUE(before);
    node->loadPreset(*preset);
    KnobDoublePtr gain = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("gain") );
    ASSERT_TRUE( bool(gain) );
    EXPECT_EQ( "3", gain->getExpression(0) );
    EXPECT_EQ( 3., gain->getValue() );

    // as LoadNodePresetsCommand::undo()
    node->loadStateBeforePreset(*before);
    gain = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("gain") );
    ASSERT_TRUE( bool(gain) );
    EXPECT_EQ( "", gain->getExpression(0) );
    EXPECT_EQ( 2., gain->getValue() );
}

// A preset saved by Natron 2.6 (the knob serialization version of 2.6, read back from the XML archive) gives its
// callbacks the rule of a 2.6 file: a text that is not a function name doesn't run (KnobString::isCallbackNameOnly()).
// A Write node tells its encoder of the values that the preset changed, as user edits (Node::notifyKnobChanges()), and
// each of those changes ran the node's onParamChanged: the change of the callback knob itself cleared the rule, and the
// preset's expression ran during the load.
TEST(NodePresets, WritePresetCallbackIsNameOnly)
{
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr presetNode = nodes.create(PLUGINID_NATRON_WRITE);
    NodePtr node = nodes.create(PLUGINID_NATRON_WRITE);
    const WriteNode* write = node ? dynamic_cast<const WriteNode*>( node->getEffectInstance().get() ) : 0;
    if ( !presetNode || !write ) {
        NatronTest::skip("no Write node");

        return;
    }
    KnobStringPtr presetCallback = std::dynamic_pointer_cast<KnobString>( presetNode->getKnobByName("onParamChanged") );
    KnobIntPtr presetStep = std::dynamic_pointer_cast<KnobInt>( presetNode->getKnobByName(kNatronWriteParamFrameStep) );
    KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( node->getKnobByName("onParamChanged") );
    ASSERT_TRUE(presetCallback && presetStep && callback);
    checkPython("import builtins\nbuiltins.natronTestPresetRan = []\n");
    // an expression with a side effect, which evaluates to a function
    presetCallback->setValue("(__import__('builtins').natronTestPresetRan.append(1), print)[1]");
    presetStep->setValue(3);
    // the setup ran the expression (onParamChanged of the step, set from C++ as in 2.5): start over
    checkPython("import builtins\nbuiltins.natronTestPresetRan = []\n");
    std::string xml;
    {
        const NodeSerialization saved(presetNode);
        std::ostringstream os;
        {
            boost::archive::xml_oarchive oa(os);
            oa << boost::serialization::make_nvp("Node", saved);
        }
        xml = os.str();
    }
    NodeSerialization preset;
    {
        std::istringstream is(xml);
        boost::archive::xml_iarchive ia(is);
        ia >> boost::serialization::make_nvp("Node", preset);
    }

    // as LoadNodePresetsCommand::redo() and undo()
    const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
    ASSERT_TRUE(before);
    node->loadPreset(preset);
    EXPECT_EQ( presetCallback->getValue(), callback->getValue() );
    EXPECT_TRUE( callback->isCallbackNameOnly() );
    // the Write node is told of the loaded values as of a user edit (as after a preset or a PyPlug's script): the
    // callback stays name-only, and the step's change doesn't run it
    KnobIPtr step = node->getKnobByName(kNatronWriteParamFrameStep);
    ASSERT_TRUE(step);
    node->notifyKnobChanges( std::vector<KnobIPtr> {callback, step} );
    EXPECT_TRUE( callback->isCallbackNameOnly() );
    checkPython("import builtins\nassert builtins.natronTestPresetRan == [], builtins.natronTestPresetRan\n");
    node->loadStateBeforePreset(*before);
    EXPECT_EQ( std::string(), callback->getValue() );
    checkPython("import builtins\nassert builtins.natronTestPresetRan == [], builtins.natronTestPresetRan\n"
                "del builtins.natronTestPresetRan\n");
}
