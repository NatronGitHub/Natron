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

// Regression test for https://github.com/NatronGitHub/Natron/issues/777: in Python, two Effect objects that refer
// to the same node (e.g. two calls to app.getNode()) were not equal, since each call creates a new Effect.
// They must be equal, and stay hashable (usable in sets and as dict keys), with equal hashes.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h" // PLUGINID_OFX_*
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/PyNode.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

TEST(PyEffect, EqualityAndHash)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NodePtr dot1 = NatronTest::createNode(PLUGINID_NATRON_DOT);
    NodePtr dot2 = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( dot1 && dot2 );

    // C++
    {
        typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Effect PyEffect;
        PyEffect a(dot1), aAgain(dot1), b(dot2);
        EXPECT_TRUE(a == aAgain);
        EXPECT_FALSE(a != aAgain);
        EXPECT_FALSE(a == b);
        EXPECT_TRUE(a != b);
        EXPECT_EQ( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::hashEffect(a), NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::hashEffect(aAgain) );
        EXPECT_NE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::hashEffect(a), NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::hashEffect(b) );
    }

    // Python
    const std::string app_ = app->getAppIDString();
    const std::string script =
        "a = " + app_ + ".getNode('" + dot1->getScriptName() + "')\n"
        "aAgain = " + app_ + ".getNode('" + dot1->getScriptName() + "')\n"
        "b = " + app_ + ".getNode('" + dot2->getScriptName() + "')\n"
        "assert a is not aAgain\n"
        "assert a == aAgain\n"
        "assert not (a != aAgain)\n"
        "assert a != b\n"
        "assert not (a == b)\n"
        "assert not (a == 3)\n"
        "assert a != None\n"
        "assert hash(a) == hash(aAgain)\n"
        "assert len(set([a, aAgain, b])) == 2\n"
        "assert {a: 1}[aAgain] == 1\n"
        "assert a in " + app_ + ".getChildren()\n"
        "del a, aAgain, b\n";
    std::string err, output;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output);
    EXPECT_TRUE(ok) << script << err;
    EXPECT_EQ(std::string(), err) << script;

    dot1->destroyNode(true, false);
    dot2->destroyNode(true, false);
}

// An Effect whose node is gone is only equal to itself (two null nodes would compare equal otherwise).
// Effect.destroy() frees the node before it returns (#1805).
TEST(PyEffect, NoNodeOnlyEqualsItself)
{
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Effect PyEffect;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    PyEffect dead1( NatronTest::createNode(PLUGINID_NATRON_DOT) ), dead2( NatronTest::createNode(PLUGINID_NATRON_DOT) );
    ASSERT_TRUE( dead1.getInternalNode() && dead2.getInternalNode() );
    dead1.destroy();
    dead2.destroy();
    ASSERT_FALSE( dead1.getInternalNode() );
    ASSERT_FALSE( dead2.getInternalNode() );

    EXPECT_TRUE(dead1 == dead1);
    EXPECT_FALSE(dead1 == dead2);
    EXPECT_TRUE(dead1 != dead2);

    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    {
        PyEffect alive(dot);
        EXPECT_FALSE(alive == dead1);
        EXPECT_FALSE(dead1 == alive);
    }
    dot->destroyNode(true, false);
}

// The hash of an Effect doesn't change when its node is destroyed, so it can still be found in a set or dict.
TEST(PyEffect, DestroyedNode)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NodePtr dot1 = NatronTest::createNode(PLUGINID_NATRON_DOT);
    NodePtr dot2 = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( dot1 && dot2 );
    const std::string name1 = dot1->getScriptName();
    const std::string name2 = dot2->getScriptName();
    // Only Python refers to the nodes: destroy() deletes them
    dot1.reset();
    dot2.reset();

    const std::string app_ = app->getAppIDString();
    const std::string script =
        "a = " + app_ + ".getNode('" + name1 + "')\n"
        "aAgain = " + app_ + ".getNode('" + name1 + "')\n"
        "b = " + app_ + ".getNode('" + name2 + "')\n"
        "h = hash(a)\n"
        "s = set([a, b])\n"
        "d = {a: 1}\n"
        "a.destroy()\n"
        "b.destroy()\n"
        "assert hash(a) == h\n"
        "assert a in s\n"
        "assert d[a] == 1\n"
        "assert a == a\n"
        "assert a != b\n"
        "s.remove(a)\n"
        "del a, aAgain, b, h, s, d\n";
    std::string err, output;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output);
    EXPECT_TRUE(ok) << script << err;
    EXPECT_EQ(std::string(), err) << script;
}

// Every function of an Effect whose node destroy() freed (NatronRenderer and these tests have no undo, which would
// keep it) raises RuntimeError("The node was destroyed"): getScriptName() read the null node, the create*Param()
// functions passed the freed EffectInstance to the deleted-node check, and most others read the null node after the
// check, which only caught a deleted node (#2371). So do the Roto and Tracker objects of a destroyed node (createBezier()
// crashed), and App.render() of a destroyed node (it printed "Invalid write node"). destroy() still does nothing, and
// == still works. The getters that return an enum raise the RuntimeError itself: with PySide6, whose enums are Python
// enums, converting the result while the error was set raised SystemError, with the RuntimeError as its cause (#2589).
// PySide2 does not call Python to convert an enum, so this test only fails without the fix with PySide6.
TEST(PyEffect, DestroyedNodeRaises)
{
    // RotoPaint needs openfx-misc's Roto and Merge; the Tracker creates internal Transform and CornerPin nodes
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE, PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN },
                                     "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const std::string app_ = app->getAppIDString();
    const std::string script =
        "dead = " + app_ + ".createNode('fr.inria.built-in.Group')\n"
        "other = " + app_ + ".createNode('fr.inria.built-in.Dot')\n"
        "deadParam = dead.createIntParam('natronTestDeadParam', 'P')\n"
        "deadCurve = dead.createParametricParam('natronTestDeadCurve', 'C', 1)\n"
        "roto = " + app_ + ".createNode('fr.inria.built-in.RotoPaint')\n"
        "rotoContext = roto.getRotoContext()\n"
        "layer = rotoContext.getBaseLayer()\n"
        "bezier = rotoContext.createBezier(0, 0, 1)\n"
        "import NatronEngine\n"
        "stroke = rotoContext.createStroke(NatronEngine.Natron.RotoStrokeType.eRotoStrokeTypeSolid)\n"
        "tracker = " + app_ + ".createNode('fr.inria.built-in.Tracker')\n"
        "trackerContext = tracker.getTrackerContext()\n"
        "dead.destroy()\n"
        "roto.destroy()\n"
        "tracker.destroy()\n"
        "calls = {\n"
        "    'isReaderNode': lambda: dead.isReaderNode(),\n"
        "    'isWriterNode': lambda: dead.isWriterNode(),\n"
        "    'isOutputNode': lambda: dead.isOutputNode(),\n"
        "    'getMaxInputCount': lambda: dead.getMaxInputCount(),\n"
        "    'canConnectInput': lambda: dead.canConnectInput(0, other),\n"
        "    'connectInput': lambda: dead.connectInput(0, other),\n"
        "    'connectInput(dead)': lambda: other.connectInput(0, dead),\n"
        "    'disconnectInput': lambda: dead.disconnectInput(0),\n"
        "    'getInput': lambda: dead.getInput(0),\n"
        "    'getInput(label)': lambda: dead.getInput('Source'),\n"
        "    'getOutputs': lambda: dead.getOutputs(),\n"
        "    'getContainerGroup': lambda: dead.getContainerGroup(),\n"
        "    'setCloneOf': lambda: dead.setCloneOf(other),\n"
        "    'setCloneOf(dead)': lambda: other.setCloneOf(dead),\n"
        "    'getCloneOf': lambda: dead.getCloneOf(),\n"
        "    'getScriptName': lambda: dead.getScriptName(),\n"
        "    'setScriptName': lambda: dead.setScriptName('natronTestDead'),\n"
        "    'getLabel': lambda: dead.getLabel(),\n"
        "    'setLabel': lambda: dead.setLabel('Dead'),\n"
        "    'getInputLabel': lambda: dead.getInputLabel(0),\n"
        "    'getPluginID': lambda: dead.getPluginID(),\n"
        "    'getParams': lambda: dead.getParams(),\n"
        "    'getParam': lambda: dead.getParam('onParamChanged'),\n"
        "    'getCurrentTime': lambda: dead.getCurrentTime(),\n"
        "    'setPosition': lambda: dead.setPosition(0, 0),\n"
        "    'getPosition': lambda: dead.getPosition(),\n"
        "    'setSize': lambda: dead.setSize(10, 10),\n"
        "    'getSize': lambda: dead.getSize(),\n"
        "    'getColor': lambda: dead.getColor(),\n"
        "    'setColor': lambda: dead.setColor(1, 0, 0),\n"
        "    'isNodeSelected': lambda: dead.isNodeSelected(),\n"
        "    'beginChanges': lambda: dead.beginChanges(),\n"
        "    'endChanges': lambda: dead.endChanges(),\n"
        "    'getUserPageParam': lambda: dead.getUserPageParam(),\n"
        "    'getRotoContext': lambda: dead.getRotoContext(),\n"
        "    'getTrackerContext': lambda: dead.getTrackerContext(),\n"
        "    'getRegionOfDefinition': lambda: dead.getRegionOfDefinition(0, 0),\n"
        "    'setSubGraphEditable': lambda: dead.setSubGraphEditable(True),\n"
        "    'addUserPlane': lambda: dead.addUserPlane('natronTestPlane', ['R']),\n"
        "    'getAvailableLayers': lambda: dead.getAvailableLayers(-1),\n"
        "    'getFrameRange': lambda: dead.getFrameRange(),\n"
        "    'getOutputFormat': lambda: dead.getOutputFormat(),\n"
        "    'getFrameRate': lambda: dead.getFrameRate(),\n"
        "    'getPixelAspectRatio': lambda: dead.getPixelAspectRatio(),\n"
        "    'getBitDepth': lambda: dead.getBitDepth(),\n"
        "    'getPremult': lambda: dead.getPremult(),\n"
        "    'setPagesOrder': lambda: dead.setPagesOrder([]),\n"
        "    'createIntParam': lambda: dead.createIntParam('natronTestI', 'I'),\n"
        "    'createInt2DParam': lambda: dead.createInt2DParam('natronTestI2', 'I'),\n"
        "    'createInt3DParam': lambda: dead.createInt3DParam('natronTestI3', 'I'),\n"
        "    'createDoubleParam': lambda: dead.createDoubleParam('natronTestD', 'D'),\n"
        "    'createDouble2DParam': lambda: dead.createDouble2DParam('natronTestD2', 'D'),\n"
        "    'createDouble3DParam': lambda: dead.createDouble3DParam('natronTestD3', 'D'),\n"
        "    'createBooleanParam': lambda: dead.createBooleanParam('natronTestB', 'B'),\n"
        "    'createChoiceParam': lambda: dead.createChoiceParam('natronTestC', 'C'),\n"
        "    'createColorParam': lambda: dead.createColorParam('natronTestCol', 'C', False),\n"
        "    'createStringParam': lambda: dead.createStringParam('natronTestS', 'S'),\n"
        "    'createFileParam': lambda: dead.createFileParam('natronTestF', 'F'),\n"
        "    'createOutputFileParam': lambda: dead.createOutputFileParam('natronTestO', 'O'),\n"
        "    'createPathParam': lambda: dead.createPathParam('natronTestP', 'P'),\n"
        "    'createButtonParam': lambda: dead.createButtonParam('natronTestBu', 'B'),\n"
        "    'createSeparatorParam': lambda: dead.createSeparatorParam('natronTestSep', 'S'),\n"
        "    'createGroupParam': lambda: dead.createGroupParam('natronTestG', 'G'),\n"
        "    'createPageParam': lambda: dead.createPageParam('natronTestPage', 'P'),\n"
        "    'createParametricParam': lambda: dead.createParametricParam('natronTestPa', 'P', 1),\n"
        "    'removeParam': lambda: dead.removeParam(None),\n"
        "    'refreshUserParamsGUI': lambda: dead.refreshUserParamsGUI(),\n"
        "    'getNode': lambda: dead.getNode('Output1'),\n"
        "    'getChildren': lambda: dead.getChildren(),\n"
        "    'createNode(group)': lambda: " + app_ + ".createNode('fr.inria.built-in.Dot', -1, dead),\n"
        "    'Bezier.getCompositingOperator': lambda: bezier.getCompositingOperator(),\n"
        "    'Bezier.getKeyframeInterpolation': lambda: bezier.getKeyframeInterpolation(0),\n"
        "    'Roto.createBezier': lambda: rotoContext.createBezier(0, 0, 1),\n"
        "    'Roto.createLayer': lambda: rotoContext.createLayer(),\n"
        "    'Roto.getBaseLayer': lambda: rotoContext.getBaseLayer(),\n"
        "    'Stroke.getBrushType': lambda: stroke.getBrushType(),\n"
        "    'Layer.getChildren': lambda: layer.getChildren(),\n"
        "    'Tracker.createTrack': lambda: trackerContext.createTrack(),\n"
        "    'Tracker.getAllTracks': lambda: trackerContext.getAllTracks(),\n"
        "    'App.render': lambda: " + app_ + ".render(dead, 1, 1),\n"
        "    'App.render(list)': lambda: " + app_ + ".render([(dead, 1, 1, 1)]),\n"
        "}\n"
        "wrong = []\n"
        "def check(name, call, message):\n"
        "    try:\n"
        "        call()\n"
        "        wrong.append(name + ': no exception')\n"
        "    except Exception as e:\n"
        "        # only the RuntimeError: no SystemError caused by it\n"
        "        if type(e) is not RuntimeError or e.__cause__ is not None or not str(e).startswith(message):\n"
        "            wrong.append(name + ': ' + type(e).__name__ + ': ' + str(e))\n"
        "for name, call in sorted(calls.items()):\n"
        "    check(name, call, 'The node was destroyed')\n"
        "# Param.getParent() of a parameter of a destroyed node, or removed by removeParam(), returned None\n"
        "removed = other.createIntParam('natronTestRemoved', 'R')\n"
        "assert other.removeParam(removed)\n"
        "paramCalls = {\n"
        "    'getParent(destroyed)': lambda: deadParam.getParent(),\n"
        "    'getParent(removed)': lambda: removed.getParent(),\n"
        "    'getInterpolationAtTime': lambda: deadParam.getInterpolationAtTime(0),\n"
        "    'addControlPoint': lambda: deadCurve.addControlPoint(0, 0.5, 0.5),\n"
        "    'addControlPoint(derivatives)': lambda: deadCurve.addControlPoint(0, 0.5, 0.5, 0, 0),\n"
        "    'setNthControlPoint': lambda: deadCurve.setNthControlPoint(0, 0, 0.5, 0.5, 0, 0),\n"
        "    'setNthControlPointInterpolation': lambda: deadCurve.setNthControlPointInterpolation(0, 0, NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeLinear),\n"
        "    'deleteControlPoint': lambda: deadCurve.deleteControlPoint(0, 0),\n"
        "    'deleteAllControlPoints': lambda: deadCurve.deleteAllControlPoints(0),\n"
        "}\n"
        "for name, call in sorted(paramCalls.items()):\n"
        "    check(name, call, 'The parameter was deleted')\n"
        "assert not wrong, wrong\n"
        "dead.destroy()\n"
        "assert dead == dead and dead != other\n"
        "other.destroy()\n"
        "del deadParam, deadCurve, removed, dead, other, roto, rotoContext, layer, bezier, stroke, tracker, trackerContext\n"
        "del calls, paramCalls, wrong, check, name, call\n";
    std::string err, output;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output);
    EXPECT_TRUE(ok) << err;
    EXPECT_EQ(std::string(), err);
}
