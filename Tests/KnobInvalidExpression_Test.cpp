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

// The app keeps the list of knobs with an invalid expression, which it re-checks when nodes
// are created, renamed or connected. A knob must stay in it while at least one of its
// dimensions has an invalid expression, and every such knob must be in it. The text of an invalid expression
// is not run (#2758), and checking an expression doesn't change the one that is set (#2840).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <limits>
#include <list>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
class KnobInvalidExpressionTest
    : public NatronTestPlugin::ParamsNodeTest
{
protected:
    KnobIPtr knob(const std::string& name) const
    {
        return _node->getKnobByName(name);
    }

    bool isListed(const KnobIPtr& k) const
    {
        return _node->getApp()->isInvalidExpressionKnob( k.get() );
    }
};
} // anonymous namespace

// Making one dimension valid again must not drop the knob while another dimension is still invalid.
TEST_F(KnobInvalidExpressionTest, KnobStaysListedWhileAnotherDimensionIsInvalid)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr k = knob("double2DFrom");
    ASSERT_TRUE(k != nullptr);
    ASSERT_EQ( 2, k->getDimension() );

    k->setExpressionInvalid(0, false, "error in x");
    k->setExpressionInvalid(1, false, "error in y");
    EXPECT_TRUE( isListed(k) );

    k->setExpressionInvalid(0, true, std::string());
    EXPECT_TRUE( isListed(k) ) << "y is still invalid";

    k->setExpressionInvalid(1, true, std::string());
    EXPECT_FALSE( isListed(k) );
}

// Every knob with an invalid expression is listed, not only the first one.
TEST_F(KnobInvalidExpressionTest, EveryInvalidKnobIsListed)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr a = knob("double2DFrom");
    KnobIPtr b = knob("rgbFrom");
    ASSERT_TRUE(a && b);

    a->setExpressionInvalid(0, false, "error in a");
    b->setExpressionInvalid(0, false, "error in b");
    EXPECT_TRUE( isListed(a) );
    EXPECT_TRUE( isListed(b) ) << "only the first knob with an invalid expression was listed";

    a->setExpressionInvalid(0, true, std::string());
    b->setExpressionInvalid(0, true, std::string());
    EXPECT_FALSE( isListed(a) );
    EXPECT_FALSE( isListed(b) );
}

// A knob whose expression becomes invalid while recheckInvalidExpressions() runs stays listed (#1542):
// re-checking doubleTo evaluates the expression of doubleFrom, which fails then and lists doubleFrom.
TEST_F(KnobInvalidExpressionTest, KnobInvalidatedDuringRecheckStaysListed)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr from = knob("doubleFrom");
    KnobIPtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);

    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestBroken = False\nnatronTestFrame = 1\n", &error, 0) ) << error;
    from->setExpression(0, "natronTestMissing if natronTestBroken else 1.", false, false);
    EXPECT_TRUE( from->isExpressionValid(0, 0) );
    // always invalid (NameError), after reading doubleFrom at a frame that is not in its cache yet
    to->setExpression(0, "thisNode.doubleFrom.getValueAtTime(natronTestFrame) + natronTestMissing", false, false);
    EXPECT_TRUE( isListed(to) );
    EXPECT_FALSE( isListed(from) );

    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestBroken = True\nnatronTestFrame = 2\n", &error, 0) ) << error;
    _node->getApp()->recheckInvalidExpressions();
    EXPECT_TRUE( isListed(to) );
    EXPECT_TRUE( isListed(from) ) << "the knob listed during the re-check was dropped";

    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestBroken, natronTestFrame\n", &error, 0);
}

// An expression that fails when it is evaluated, in a background session (NatronRenderer, and the Tests program:
// sys.stderr is not captured), is invalid, with the Python error as message (#1789). It was listed, but with an
// empty message, which means valid: isExpressionValid() returned true, and the next re-check dropped it.
TEST_F(KnobInvalidExpressionTest, FailedEvaluationIsInvalidWithMessage)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( appPTR->isBackground() );
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( knob("doubleFrom") );
    ASSERT_TRUE( bool(from) );

    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestBroken = False\n", &error, 0) ) << error;
    from->setExpression(0, "natronTestMissing if natronTestBroken else 1.", false, false);
    EXPECT_TRUE( from->isExpressionValid(0, &error) ) << error;
    EXPECT_FALSE( isListed(from) );

    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestBroken = True\n", &error, 0) ) << error;
    testing::internal::CaptureStderr();
    const double failedValue = from->getValueAtTime(2.); // a frame that is not in the expression cache
    Q_UNUSED(failedValue);
    const std::string errOutput = testing::internal::GetCapturedStderr();
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("natronTestMissing") ) << error;
    EXPECT_TRUE( isListed(from) );
    // still printed on the standard error, as before
    EXPECT_NE( std::string::npos, errOutput.find("natronTestMissing") ) << errOutput;

    // valid again once it evaluates
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestBroken = False\n", &error, 0) ) << error;
    EXPECT_EQ( 1., from->getValueAtTime(3.) );
    EXPECT_TRUE( from->isExpressionValid(0, &error) ) << error;
    EXPECT_FALSE( isListed(from) );

    from->clearExpression(0, true);
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestBroken\n", &error, 0);
}

namespace {
// The value of a Python variable of __main__, as a double (NaN if it is not a number)
double
mainValue(const char* name)
{
    PythonGILLocker pgl;
    PyObject* v = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), name); // new reference
    const double d = v ? PyFloat_AsDouble(v) : std::numeric_limits<double>::quiet_NaN();
    Py_XDECREF(v);
    PyErr_Clear();

    return d;
}
} // anonymous namespace

// The text of an expression that can't be validated when it is set without failIfInvalid (a project load, a link to a
// deleted node) is not run when the parameter is evaluated (#2758): its text was run with "(time, view)" appended, so
// that an infix expression gave a SyntaxWarning. An expression that is defined but fails at the current frame is run as
// a valid one is: its function at the trial evaluation and at each evaluation, and its text once by the dependency scan
// (found by the week review of 2026-12-20, #2078); one that can't be defined (a SyntaxError) runs nothing.
TEST_F(KnobInvalidExpressionTest, InvalidExpressionIsNotRun)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( knob("doubleFrom") );
    ASSERT_TRUE( bool(from) );

    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2758Runs = []\n", &error, 0) ) << error;
    // NameError: the trial evaluation runs its function, and the dependency scan its text
    from->setExpression(0, "natronTest2758Runs.append(1) or natronTest2758Missing.x.get() * 2", false, false);
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("natronTest2758Missing") ) << error;
    EXPECT_TRUE( isListed(from) );
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2758Count = len(natronTest2758Runs)\n", &error, 0) ) << error;
    const double runsAfterSet = mainValue("natronTest2758Count");
    EXPECT_EQ( 2., runsAfterSet ) << "the trial evaluation and the dependency scan each run the expression once";

    testing::internal::CaptureStderr();
    const double value = from->getValueAtTime(2.);
    const std::string errOutput = testing::internal::GetCapturedStderr();
    Q_UNUSED(value);
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2758Count = len(natronTest2758Runs)\n", &error, 0) ) << error;
    EXPECT_EQ( runsAfterSet + 1, mainValue("natronTest2758Count") ) << "the expression's function did not run once at the evaluation";
    EXPECT_EQ( std::string::npos, errOutput.find("SyntaxWarning") ) << errOutput;
    // still invalid, with the evaluation's message
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("natronTest2758Missing") ) << error;
    EXPECT_EQ( "natronTest2758Runs.append(1) or natronTest2758Missing.x.get() * 2", from->getExpression(0) );

    // a SyntaxError, whose text runs (with its side effect) if "(time, view)" is appended: no function, nothing runs
    from->setExpression(0, "natronTest2758Runs.append(1) if True else", false, false);
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_TRUE( isListed(from) );
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2758Count = len(natronTest2758Runs)\n", &error, 0) ) << error;
    const double runsAfterSyntaxError = mainValue("natronTest2758Count");
    testing::internal::CaptureStderr();
    const double value3 = from->getValueAtTime(3.);
    Q_UNUSED(value3);
    const std::string syntaxErrOutput = testing::internal::GetCapturedStderr();
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2758Count = len(natronTest2758Runs)\n", &error, 0) ) << error;
    EXPECT_EQ( runsAfterSyntaxError, mainValue("natronTest2758Count") ) << "the text of an expression that has no function ran";
    EXPECT_EQ( std::string::npos, syntaxErrOutput.find("SyntaxWarning") ) << syntaxErrOutput;

    from->clearExpression(0, true);
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTest2758Runs, natronTest2758Count\n", &error, 0);
}

// An expression loaded with a project (set without failIfInvalid) that is defined but raises at the current frame gets
// its function all the same: it evaluates at the other frames, and is valid again once it does. It had no function, so
// that the parameter kept its own value at every frame, until a node was created, connected or renamed at a frame where
// it evaluated (found by the week review of 2026-12-20, #2078).
TEST_F(KnobInvalidExpressionTest, ExpressionFailingAtLoadFrameEvaluatesAtOtherFrames)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( knob("doubleFrom") );
    ASSERT_TRUE( bool(from) );
    const double loadFrame = from->getCurrentTime();

    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest201Frame = " + std::to_string(loadFrame) + "\n",
                                                                                  &error, 0) ) << error;
    // ZeroDivisionError at the current frame only
    from->setExpression(0, "1. / (frame - natronTest201Frame)", false, false);
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("ZeroDivisionError") ) << error;
    EXPECT_TRUE( isListed(from) );

    EXPECT_EQ( 0.5, from->getValueAtTime(loadFrame + 2.) ) << "the expression did not evaluate at a frame where it is defined";
    EXPECT_TRUE( from->isExpressionValid(0, &error) ) << error;
    EXPECT_FALSE( isListed(from) );

    // Python's setExpression() outside a load (failIfInvalid) still refuses a text that fails at the current frame
    EXPECT_THROW( from->setExpression(0, "2. / (frame - natronTest201Frame)", false, true), std::exception );

    from->clearExpression(0, true);
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTest201Frame\n", &error, 0);
}

// validateExpression() checks a text without setting it (the Edit Expression dialog at each keystroke, a formula typed
// in a field, the Curve Editor): the parameter's expression keeps its function (#2840). The validation installed the
// function of the text it checked, so that the expression, with its text unchanged, evaluated the checked text. The
// error of a text that fails is not printed: the Edit Expression dialog shows it (a numeric field refuses the text).
TEST_F(KnobInvalidExpressionTest, ValidationKeepsTheExpression)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( knob("doubleFrom") );
    ASSERT_TRUE( bool(from) );

    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2840 = 3.\n", &error, 0) ) << error;
    from->setExpression(0, "natronTest2840 * 2", false, true);
    EXPECT_EQ( 6., from->getValueAtTime(1.) );

    // each check on a frame that is not in the expression cache yet
    std::string result;
    const auto validate = [&](const char* text) {
        const std::string script = from->validateExpression(text, 0, false, &result);

        return script;
    };
    testing::internal::CaptureStderr();
    EXPECT_THROW( validate("natronTest2840NoSuch.get()"), std::exception );
    const std::string errOutput = testing::internal::GetCapturedStderr();
    // the dialog shows the error, at each keystroke: it is not printed
    EXPECT_EQ( std::string::npos, errOutput.find("natronTest2840NoSuch") ) << errOutput;
    EXPECT_EQ( 6., from->getValueAtTime(2.) ) << "an invalid text that was checked replaced the expression";
    EXPECT_TRUE( from->isExpressionValid(0, &error) ) << error;

    EXPECT_NO_THROW( validate("42") );
    EXPECT_EQ( "42", result );
    EXPECT_EQ( 6., from->getValueAtTime(3.) ) << "a valid text that was checked replaced the expression";
    EXPECT_EQ( "natronTest2840 * 2", from->getExpression(0) );

    // setting it installs it
    from->setExpression(0, "42", false, true);
    EXPECT_EQ( 42., from->getValueAtTime(4.) );

    from->clearExpression(0, true);
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTest2840\n", &error, 0);
}

// An expression runs after its node is deleted and restored, as by an undo (#3130). Its function was found through
// an attribute of the parameter's Python object ("app1.Node.param.expression0"), which went away with the node's
// Python variable when the node was deleted: the Python variable of the restored node is a new object, without the
// attribute, and the first evaluation failed with an AttributeError (the expression was then invalid until a re-check
// validated it again, which printed the expression's own error a second time when it failed). The knob now keeps the
// function and calls it. It also gets a whole frame as an int.
TEST_F(KnobInvalidExpressionTest, ExpressionRunsAfterTheNodeIsRestored)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( knob("doubleFrom") );
    KnobDoublePtr to = std::dynamic_pointer_cast<KnobDouble>( knob("doubleTo") );
    ASSERT_TRUE(from && to);
    from->setValue(4.);
    to->setExpression(0, "2. / (thisNode.doubleFrom.getValueAtTime(frame) - 2) + (10 if isinstance(frame, int) else 0)", false, true);
    std::string error;
    EXPECT_EQ( 11., to->getValueAtTime(1.) );
    EXPECT_EQ( 1., to->getValueAtTime(1.5) ) << "a fractional frame is a float";
    ASSERT_TRUE( to->isExpressionValid(0, &error) ) << error;

    // deleted and restored, as by Delete and Undo in the node graph
    _node->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    _node->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    from->setValue(3.); // not in the expression cache
    testing::internal::CaptureStderr();
    const double restored = to->getValueAtTime(2.);
    const std::string errOutput = testing::internal::GetCapturedStderr();
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 12., restored );
    EXPECT_EQ( std::string::npos, errOutput.find("AttributeError") ) << errOutput;

    // its own error, once
    from->setValue(2.);
    testing::internal::CaptureStderr();
    const double failed = to->getValueAtTime(3.);
    Q_UNUSED(failed);
    const std::string failure = testing::internal::GetCapturedStderr();
    EXPECT_FALSE( to->isExpressionValid(0, &error) );
    std::size_t errors = 0;
    for (std::size_t pos = failure.find("ZeroDivisionError"); pos != std::string::npos; pos = failure.find("ZeroDivisionError", pos + 1)) {
        ++errors;
    }
    EXPECT_EQ(1u, errors) << failure;
    EXPECT_EQ( std::string::npos, failure.find("AttributeError") ) << failure;

    to->clearExpression(0, true);
}

// A re-check of the invalid expressions (when a node is created, connected, renamed or destroyed) keeps the error of an
// expression that still fails as its state, without printing it: since the trial evaluation calls the expression's
// function, each re-check printed the error again (in a GUI test, in the terminal), as many times as nodes were
// created or destroyed. An evaluation still prints it (FailedEvaluationIsInvalidWithMessage).
TEST_F(KnobInvalidExpressionTest, ReCheckKeepsTheErrorWithoutPrintingIt)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr from = knob("doubleFrom");
    ASSERT_TRUE( bool(from) );
    std::string error;
    from->setExpression(0, "natronTestRecheckMissing * 2", false, false);
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_TRUE( isListed(from) );

    testing::internal::CaptureStderr();
    _node->getApp()->recheckInvalidExpressions();
    const std::string errOutput = testing::internal::GetCapturedStderr();
    EXPECT_EQ( std::string::npos, errOutput.find("natronTestRecheckMissing") ) << errOutput;
    EXPECT_EQ( std::string::npos, errOutput.find("Traceback") ) << errOutput;
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("natronTestRecheckMissing") ) << error;
    EXPECT_TRUE( isListed(from) );

    // valid at the next re-check once it evaluates
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestRecheckMissing = 2.\n", &error, 0) ) << error;
    _node->getApp()->recheckInvalidExpressions();
    EXPECT_TRUE( from->isExpressionValid(0, &error) ) << error;
    EXPECT_FALSE( isListed(from) );

    from->clearExpression(0, true);
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestRecheckMissing\n", &error, 0);
}

// The re-check leaves out the parameters of a deleted node and of the nodes inside a deleted Group: the Python
// variable of the node is gone, so that their expressions failed with an AttributeError, printed at each re-check,
// which replaced their own error. Node::activate() checks them again when an undo restores the node. Then the destroy
// of a node that an expression names, and of a Group with an inner expression, prints nothing.
TEST(KnobInvalidExpressionRecheck, DeletedNodesAreNotReChecked)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    AppInstancePtr app = appPTR->getTopLevelInstance();
    NodePtr ref = NatronTest::createNode(kNatronTestPluginParams);
    NodePtr follower = NatronTest::createNode(kNatronTestPluginParams);
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(ref && follower && groupNode);
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr inner = NatronTest::createNode(kNatronTestPluginParams, group);
    ASSERT_TRUE( bool(inner) );

    std::string error;
    // inner: invalid (a NameError); follower: valid until ref goes
    KnobIPtr innerKnob = inner->getKnobByName("doubleFrom");
    KnobIPtr followerKnob = follower->getKnobByName("doubleFrom");
    ASSERT_TRUE(innerKnob && followerKnob);
    innerKnob->setExpression(0, "thisNode.doubleTo.get() + natronTestRecheckGroup", false, false);
    EXPECT_FALSE( innerKnob->isExpressionValid(0, &error) );
    EXPECT_TRUE( app->isInvalidExpressionKnob( innerKnob.get() ) );
    followerKnob->setExpression(0, "app." + ref->getScriptName() + ".doubleTo.get()", false, true);
    ASSERT_TRUE( followerKnob->isExpressionValid(0, &error) ) << error;

    // the Group deleted, as by Delete in the node graph: its inner expression is not re-checked, and keeps its error
    groupNode->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    testing::internal::CaptureStderr();
    app->recheckInvalidExpressions();
    std::string errOutput = testing::internal::GetCapturedStderr();
    EXPECT_EQ( std::string::npos, errOutput.find("Traceback") ) << errOutput;
    EXPECT_FALSE( innerKnob->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("natronTestRecheckGroup") ) << "the re-check evaluated the expression of a node of a deleted Group: " << error;
    EXPECT_TRUE( app->isInvalidExpressionKnob( innerKnob.get() ) );

    // the undo: the Group and its nodes are back, and the expression is checked again
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestRecheckGroup = 1.\n", &error, 0) ) << error;
    groupNode->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    EXPECT_TRUE( innerKnob->isExpressionValid(0, &error) ) << error;
    EXPECT_FALSE( app->isInvalidExpressionKnob( innerKnob.get() ) );

    // the destroys: of ref, which the follower's expression names, then of the Group, whose inner expression fails again
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestRecheckGroup\n", &error, 0) ) << error;
    innerKnob->setExpression(0, "thisNode.doubleTo.get() + natronTestRecheckGroup", false, false);
    EXPECT_TRUE( app->isInvalidExpressionKnob( innerKnob.get() ) );
    testing::internal::CaptureStderr();
    ref->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    EXPECT_FALSE( followerKnob->isExpressionValid(0, &error) ) << "an expression that names a destroyed node is valid";
    EXPECT_TRUE( app->isInvalidExpressionKnob( followerKnob.get() ) );
    groupNode->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    errOutput = testing::internal::GetCapturedStderr();
    for (const char * printed : { "Traceback", "NameError", "AttributeError" }) {
        EXPECT_EQ( std::string::npos, errOutput.find(printed) ) << errOutput;
    }
}

// The parameters of the tracks of a deleted Tracker are left out of the re-check too (their holder is the track, not
// the node): the re-check evaluated them, which could make the expression of a deleted node valid, or replace its error.
TEST(KnobInvalidExpressionRecheck, TracksOfADeletedTrackerAreNotReChecked)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    AppInstancePtr app = appPTR->getTopLevelInstance();
    const NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( tracker && tracker->getTrackerContext() );
    const TrackMarkerPtr track = tracker->getTrackerContext()->createMarker();
    ASSERT_TRUE( bool(track) );
    const KnobDoublePtr offset = track->getOffsetKnob();
    ASSERT_TRUE( bool(offset) );

    std::string error;
    offset->setExpression(0, "natronTestRecheckTrack * 2", false, false);
    EXPECT_FALSE( offset->isExpressionValid(0, &error) );
    EXPECT_TRUE( app->isInvalidExpressionKnob( offset.get() ) );

    tracker->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    // the expression would evaluate now: a re-check that evaluated it would make it valid
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestRecheckTrack = 0.5\n", &error, 0) ) << error;
    app->recheckInvalidExpressions();
    EXPECT_FALSE( offset->isExpressionValid(0, &error) ) << "the re-check evaluated the expression of a track of a deleted Tracker";
    EXPECT_NE( std::string::npos, error.find("natronTestRecheckTrack") ) << error;
    EXPECT_TRUE( app->isInvalidExpressionKnob( offset.get() ) );

    // the undo: checked again, and valid now that it evaluates
    tracker->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    EXPECT_TRUE( offset->isExpressionValid(0, &error) ) << error;
    EXPECT_FALSE( app->isInvalidExpressionKnob( offset.get() ) );

    offset->clearExpression(0, true);
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestRecheckTrack\n", &error, 0);
}

// sys.exit() in an expression that Natron checks (typed in the Edit Expression dialog, which checks the text at each
// keystroke, or in a numeric field as =sys.exit()), sets (a load, a paste) or re-checks is an error of the expression:
// it quit Natron, without a save prompt, since the trial evaluation reported the SystemExit through PyErr_Print().
TEST_F(KnobInvalidExpressionTest, SysExitInAnExpressionDoesNotQuit)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( knob("doubleFrom") );
    ASSERT_TRUE( bool(from) );
    std::string result;
    try {
        const std::string ret = from->validateExpression("sys.exit(3)", 0, false, &result);
        ADD_FAILURE() << "validateExpression(\"sys.exit(3)\") did not throw: " << ret;
    } catch (const std::exception& e) {
        EXPECT_NE( std::string::npos, std::string( e.what() ).find("SystemExit") ) << e.what();
    }
    // set without failIfInvalid, as a load sets it, and re-checked
    std::string error;
    from->setExpression(0, "sys.exit(4)", false, false);
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    EXPECT_NE( std::string::npos, error.find("SystemExit") ) << error;
    _node->getApp()->recheckInvalidExpressions();
    EXPECT_FALSE( from->isExpressionValid(0, &error) );
    // still running
    from->clearExpression(0, true);
    EXPECT_TRUE( from->getExpression(0).empty() );
}
