/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// Setting and evaluating a parameter expression must not write into the __main__ namespace of the
// Python interpreter, which the user scripts share (Script Editor, -t scripts, startup scripts): the
// variables of the expression (ret, frame, thisNode, random, the expression's own variables...) would
// overwrite theirs (#1252). The expressions still see the global variables of __main__.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include "Global/PythonUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// the variables of __main__ that the expressions used to overwrite
const char* const kUserVariables[] = {
    "ret", "frame", "view", "thisNode", "thisParam", "thisGroup", "thisApp", "random", "randomInt", "curve", "dimension", "s", "expression0",
};

class PythonExpressionScopeTest
    : public ::testing::Test
{
protected:
    NodePtr _node;
    bool _variablesSet = false;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( kNatronTestPluginParams, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);

        // the variables of a user script; the names of __main__ before them, for TearDown
        std::string script = "natronTestGlobalsBefore = set( globals() )\n";
        for (std::size_t i = 0; i < sizeof(kUserVariables) / sizeof(kUserVariables[0]); ++i) {
            script += std::string(kUserVariables[i]) + " = 'user " + kUserVariables[i] + "'\n";
        }
        // the script name of the node, which the expressions declare as a variable
        if (_node) {
            script += _node->getScriptName_mt_safe() + " = 'user node'\n";
        }
        script += "def natronTestTwice(x):\n    return 2 * x\n";
        script += "natronTestAppId = id(app)\n";
        std::string error;
        _variablesSet = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0);
        EXPECT_TRUE(_variablesSet) << error;
    }

    virtual void TearDown() OVERRIDE
    {
        // the name of the node, which SetUp declared in __main__ too
        const std::string nodeName = _node ? _node->getScriptName_mt_safe() : std::string();

        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
        if (!_variablesSet) {
            return;
        }
        // remove the variables of SetUp, so that they don't stay in __main__ for the next tests
        std::string names;
        for (std::size_t i = 0; i < sizeof(kUserVariables) / sizeof(kUserVariables[0]); ++i) {
            names += std::string("'") + kUserVariables[i] + "', ";
        }
        if ( !nodeName.empty() ) {
            names += "'" + nodeName + "', ";
        }
        names += "'natronTestTwice', 'natronTestAppId'";
        const std::string script =
            "for natronTestName in (" + names + "):\n"
            "    globals().pop(natronTestName, None)\n"
            "natronTestLeft = set( globals() ) - natronTestGlobalsBefore - {'natronTestGlobalsBefore', 'natronTestName'}\n"
            "del natronTestGlobalsBefore, natronTestName\n"
            "if natronTestLeft:\n"
            "    raise AssertionError( 'variables of the test left in __main__: %s' % sorted(natronTestLeft) )\n"
            "del natronTestLeft\n";
        std::string error;
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0) ) << error;
    }

    bool skipped()
    {
        if (!_node) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }

    KnobDoublePtr knob(const std::string& name) const
    {
        return std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(name) );
    }

    // the user variables of __main__ were not changed, nor app
    void expectUserVariablesUnchanged() const
    {
        {
            std::string error;
            EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert id(app) == natronTestAppId, 'app was replaced'\n", &error, 0) ) << error;
        }
        PythonGILLocker pgl;
        PyObject* mainModule = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule();
        {
            PyObject* value = PyObject_GetAttrString( mainModule, _node->getScriptName_mt_safe().c_str() ); // new ref
            std::string str = ( value && PyUnicode_Check(value) ) ? NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::PyStringToStdString(value) : std::string("(not a string)");
            Py_XDECREF(value);
            PyErr_Clear();
            EXPECT_EQ(std::string("user node"), str) << "the node name was overwritten in __main__";
        }

        for (std::size_t i = 0; i < sizeof(kUserVariables) / sizeof(kUserVariables[0]); ++i) {
            PyObject* value = PyObject_GetAttrString(mainModule, kUserVariables[i]); // new ref
            if (!value) {
                PyErr_Clear();
                ADD_FAILURE() << kUserVariables[i] << " was removed from __main__";
                continue;
            }
            std::string str = PyUnicode_Check(value) ? NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::PyStringToStdString(value) : std::string("(not a string)");
            Py_DECREF(value);
            EXPECT_EQ(std::string("user ") + kUserVariables[i], str) << kUserVariables[i] << " was overwritten in __main__";
        }
    }
};
} // anonymous namespace

TEST_F(PythonExpressionScopeTest, ExpressionDoesNotWriteIntoMain)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    from->setValue(5.);

    to->setExpression(0, "s = thisNode.doubleFrom.get() * 2\nret = s + frame + random(0, 0.1) * 0", true /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    std::string error;
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    expectUserVariablesUnchanged();

    EXPECT_EQ( 13., to->getValueAtTime(3.) );
    expectUserVariablesUnchanged();

    // the dependency on doubleFrom is still registered: a change of doubleFrom gives a new result
    from->setValue(6.);
    EXPECT_EQ( 15., to->getValueAtTime(3.) );
    expectUserVariablesUnchanged();

    to->clearExpression(0, true);
}

TEST_F(PythonExpressionScopeTest, SingleLineExpressionDoesNotWriteIntoMain)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    from->setValue(2.);

    to->setExpression(0, "thisNode.doubleFrom.get() + frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    EXPECT_EQ( 6., to->getValueAtTime(4.) );
    expectUserVariablesUnchanged();

    to->clearExpression(0, true);
}

// The expressions still see the globals of __main__ (here a function of a user script), and their own
// variables in nested scopes (comprehensions, lambdas)
TEST_F(PythonExpressionScopeTest, ExpressionSeesGlobalsAndItsOwnVariables)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    from->setValue(3.);

    to->setExpression(0, "natronTestTwice(frame)", false /*hasRetVariable*/, false /*failIfInvalid*/);
    std::string error;
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 10., to->getValueAtTime(5.) );

    to->setExpression(0, "v = thisNode.doubleFrom.get()\nf = lambda x: x + v\nret = sum([f(i) for i in range(2)]) + sum([thisParam.curve(frame) * 0 + v for i in range(2)])",
                      true /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    // (0 + 3) + (1 + 3) + 3 + 3
    EXPECT_EQ( 13., to->getValueAtTime(1.) );

    expectUserVariablesUnchanged();

    to->clearExpression(0, true);
}

// The static evaluation used by the curve import/export dialog: ret is read from the expression's own
// variables, not from __main__ (a stale __main__.ret must not be returned)
TEST_F(PythonExpressionScopeTest, StaticEvaluationDoesNotUseMain)
{
    if ( skipped() ) {
        return;
    }
    double v = 0.;
    std::string error;
    EXPECT_TRUE( KnobDoubleBase::evaluateExpression("ret = float(2 + 3)", &v, &error) ) << error;
    EXPECT_EQ(5., v);
    expectUserVariablesUnchanged();

    // no ret: an error, even though __main__ has a ret
    v = -1.;
    EXPECT_FALSE( KnobDoubleBase::evaluateExpression("x = 1", &v, &error) );
    EXPECT_EQ(-1., v);
    expectUserVariablesUnchanged();
}

// An expression sees the nodes of its group that it names by their bare script-name, in its code or in a string (an
// eval()), and its own node as thisNode; it sees the others through thisGroup. One that may build a name at run time
// (eval(), exec(), locals()...) sees every node of its group by its bare name. Declaring every node in the scope of
// every expression made each evaluation linear in the number of nodes of the group (#2215).
TEST(PythonExpressionScope, ExpressionSeesTheNodesItNames)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(kNatronTestPluginParams);
    NodePtr b = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE( a && b );
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("doubleFrom") );
    KnobDoublePtr to = std::dynamic_pointer_cast<KnobDouble>( b->getKnobByName("doubleTo") );
    KnobDoublePtr ownFrom = std::dynamic_pointer_cast<KnobDouble>( b->getKnobByName("doubleFrom") );
    ASSERT_TRUE( from && to && ownFrom );
    from->setValue(3.);
    ownFrom->setValue(1.);
    std::string error;

    to->setExpression(0, a->getScriptName() + ".doubleFrom.get() * 2 + thisNode.doubleFrom.get()", false, true);
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 7., to->getValueAtTime(1.) );

    to->setExpression(0, "ret = eval('" + a->getScriptName() + "').doubleFrom.get() + 1", true, true);
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 4., to->getValueAtTime(1.) );

    // a name built at run time: through the Group (the top-level app here), which has every node...
    const std::string name = a->getScriptName();
    const std::string head = name.substr(0, 2);
    const std::string tail = name.substr(2);
    to->setExpression(0, "getattr(thisGroup, '" + head + "' + '" + tail + "').doubleFrom.get() + 2", false, true);
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 5., to->getValueAtTime(1.) );
    // ...or by its bare name: an expression with eval() (or exec(), locals(), vars()...) gets every node of its group
    to->setExpression(0, "ret = eval('" + head + "' + '" + tail + "').doubleFrom.get() + 3", true, true);
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 6., to->getValueAtTime(1.) );

    to->clearExpression(0, true);
}
