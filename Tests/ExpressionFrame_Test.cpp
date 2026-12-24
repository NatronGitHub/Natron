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

// The frame variable of the parameter expressions, as Natron 2.5 gave it: an int at a whole frame, so that
// "F" + str(frame), list[frame] and range(frame) work, also within a few ulp of it, and the exact time at a sub-frame
// (Natron 2.5 rounded it to 6 significant digits: 1001.125 reached the expression as 1001.12, and the whole frame
// 1234567 as the float 1.23457e+06). The function of an expression stays where Natron 2.5 put it, an attribute of the
// parameter (app1.Node.param.expression0), for the scripts that call it. The parameters that the tests create have
// their Python attributes, as in Natron, so that the expressions also work as Natron 2.5 ran them.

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
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// Runs the Python condition in __main__, and returns whether it is true
bool
pythonIsTrue(const std::string& condition)
{
    std::string error;
    const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestResult = bool(" + condition + ")\n", &error, 0);

    EXPECT_TRUE(ok) << condition << ": " << error;
    bool result = false;
    {
        PythonGILLocker pgl;
        PyObject* value = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestResult"); // new ref
        result = value && (PyObject_IsTrue(value) == 1);
        Py_XDECREF(value);
        PyErr_Clear();
    }
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestResult\n", &error, 0) ) << error;

    return result;
}

// A node of the test plug-in, with a string and an int user parameter, and the Python attributes of its parameters
struct FrameNode
{
    NatronTest::NodeScope nodes;
    NodePtr node;
    KnobStringPtr text;
    KnobIntPtr index;
    KnobDoublePtr to;

    bool create()
    {
        node = nodes.create(kNatronTestPluginParams);
        if (!node) {
            return false;
        }
        text = node->getEffectInstance()->createStringKnob("frameText", "Frame Text", true);
        index = node->getEffectInstance()->createIntKnob("frameIndex", "Frame Index", 1, true);
        to = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("doubleTo") );
        node->declarePythonFields(); // as the parameter dialog and Effect.createStringParam() do

        return text && index && to;
    }
};
} // anonymous namespace

// At a whole frame, frame is an int: in a string, as an index, as a range
TEST(ExpressionFrame, FrameIsAnIntAtAWholeFrame)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    FrameNode f;
    ASSERT_TRUE( f.create() );
    const KnobStringPtr& text = f.text;
    const KnobIntPtr& index = f.index;
    std::string error;

    text->setExpression(0, "\"F\" + str(frame)", false, true);
    EXPECT_TRUE( text->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( std::string("F1"), text->getValueAtTime(1.) );
    EXPECT_EQ( std::string("F1001"), text->getValueAtTime(1001.) );
    EXPECT_EQ( std::string("F-3"), text->getValueAtTime(-3.) );

    // the expression is checked as it is run, with an int (a float index would be refused)
    index->setExpression(0, "[10, 20, 30][frame % 3] + len( range(frame) ) * 0", false, true);
    EXPECT_TRUE( index->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 20, index->getValueAtTime(1.) );
    EXPECT_EQ( 30, index->getValueAtTime(5.) );
    EXPECT_TRUE( index->isExpressionValid(0, &error) ) << error;

    text->clearExpression(0, true);
    index->clearExpression(0, true);
}

// At a sub-frame, frame is the exact time, not the time rounded to 6 significant digits
TEST(ExpressionFrame, FrameIsTheExactTimeAtASubFrame)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    FrameNode f;
    ASSERT_TRUE( f.create() );
    const KnobDoublePtr& to = f.to;
    const KnobStringPtr& text = f.text;
    std::string error;

    to->setExpression(0, "frame", false, true);
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 1001.125, to->getValueAtTime(1001.125) );
    EXPECT_EQ( 1000.0625, to->getValueAtTime(1000.0625) );
    EXPECT_EQ( 0.5, to->getValueAtTime(0.5) );
    EXPECT_EQ( 3.000001, to->getValueAtTime(3.000001) ); // not within a few ulp of 3

    text->setExpression(0, "type(frame).__name__", false, true);
    EXPECT_EQ( std::string("float"), text->getValueAtTime(2.5) );
    EXPECT_EQ( std::string("int"), text->getValueAtTime(2.) );

    to->clearExpression(0, true);
    text->clearExpression(0, true);
}

// A whole frame of 7 digits or more is that int, exactly: Natron 2.5 printed 1234567 as 1.23457e+06
TEST(ExpressionFrame, ALargeWholeFrameIsExact)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    FrameNode f;
    ASSERT_TRUE( f.create() );
    std::string error;

    f.text->setExpression(0, "\"F\" + str(frame)", false, true);
    EXPECT_TRUE( f.text->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( std::string("F1234567"), f.text->getValueAtTime(1234567.) );
    EXPECT_EQ( std::string("F-1234567"), f.text->getValueAtTime(-1234567.) );
    f.to->setExpression(0, "frame", false, true);
    EXPECT_EQ( 1234567., f.to->getValueAtTime(1234567.) );

    f.text->clearExpression(0, true);
    f.to->clearExpression(0, true);
}

// A time within a few ulp of a whole frame (a rounding error: (0.1 + 0.2) * 10 is 3.0000000000000004) is that frame,
// an int, as in Natron 2.5; a time further from it is the exact time (FrameIsTheExactTimeAtASubFrame)
TEST(ExpressionFrame, ATimeWithinAFewUlpOfAWholeFrameIsThatFrame)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    FrameNode f;
    ASSERT_TRUE( f.create() );
    std::string error;

    f.text->setExpression(0, "\"F\" + str(frame)", false, true);
    EXPECT_TRUE( f.text->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( std::string("F3"), f.text->getValueAtTime(2.9999999999999996) );
    EXPECT_EQ( std::string("F3"), f.text->getValueAtTime(3.0000000000000004) );
    EXPECT_EQ( std::string("F1001"), f.text->getValueAtTime(1000.9999999999999) );
    // 2 ulp on each side of a power of two, at negative frames as at positive ones
    EXPECT_EQ( std::string("F-1024"), f.text->getValueAtTime(-1024.0000000000005) );
    EXPECT_EQ( std::string("F-1024"), f.text->getValueAtTime(-1023.9999999999998) );
    EXPECT_EQ( std::string("F1024"), f.text->getValueAtTime(1024.0000000000005) );
    EXPECT_EQ( std::string("F1024"), f.text->getValueAtTime(1023.9999999999998) );
    f.index->setExpression(0, "[10, 20, 30, 40][frame]", false, true);
    EXPECT_EQ( 40, f.index->getValueAtTime(2.9999999999999996) );
    f.to->setExpression(0, "frame", false, true);
    EXPECT_EQ( 3., f.to->getValueAtTime(2.9999999999999996) );

    f.text->clearExpression(0, true);
    f.index->clearExpression(0, true);
    f.to->clearExpression(0, true);
}

// The function of the expression of a dimension is an attribute of the parameter's Python attribute, expressionN, as
// in Natron 2.5 (KnobRename_Test.cpp: not on another object of that name)
TEST(ExpressionFrame, TheFunctionOfTheExpressionIsAnAttributeOfTheParameter)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    FrameNode f;
    ASSERT_TRUE( f.create() );
    const NodePtr& node = f.node;
    const KnobDoublePtr& to = f.to;
    std::string error;

    to->setExpression(0, "frame * 2", false, true);
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    const std::string param = node->getApp()->getAppIDString() + '.' + node->getFullyQualifiedName() + ".doubleTo";
    EXPECT_TRUE( pythonIsTrue( "callable( getattr(" + param + ", 'expression0', None) )" ) );
    EXPECT_TRUE( pythonIsTrue(param + ".expression0(3, 0) == 6") );

    to->clearExpression(0, true);
}
