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

// The parameters an expression reads are found from the arguments of its getValue(), getValueAtTime()... calls:
// the dimension is one of them. The arguments were split at the whitespace, and a parenthesis that follows an
// opening one was not counted, so that a time written as an operation, e.g.
// getValueAtTime(((frame - 1) * 2), 0) or getValueAtTime(frame - 1, 0), gave an operator as the dimension:
// the expression was refused. They are split at the commas outside parentheses, brackets, braces and strings
// (#2647).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
class ExpressionCallArgumentsTest
    : public NatronTestPlugin::ParamsNodeTest
{
protected:
    KnobDoublePtr knob(const std::string& name)
    {
        return std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(name) );
    }

    // doubleFrom is 10 x the frame, from frame 0 to frame 20
    void animateFrom()
    {
        KnobDoublePtr from = knob("doubleFrom");

        ASSERT_TRUE( bool(from) );
        from->setValueAtTime(0., 0., ViewSpec::all(), 0);
        from->setValueAtTime(20., 200., ViewSpec::all(), 0);
    }

    // true if the expression of dimension 0 of k reads the dimension dim of other (get() reads them all: -1)
    static bool dependsOn(const KnobIPtr& k,
                          const KnobIPtr& other,
                          int dim)
    {
        std::list<std::pair<KnobIWPtr, int> > deps;

        if ( !k->getExpressionDependencies(0, deps) ) {
            return false;
        }
        for (std::list<std::pair<KnobIWPtr, int> >::const_iterator it = deps.begin(); it != deps.end(); ++it) {
            if ( (it->first.lock() == other) && (it->second == dim) ) {
                return true;
            }
        }

        return false;
    }

    // sets the expression on doubleTo and returns whether it is valid and reads the dimension dim of other
    bool accepted(const std::string& expr,
                  const std::string& other,
                  int dim)
    {
        KnobDoublePtr to = knob("doubleTo");
        KnobIPtr otherKnob = _node->getKnobByName(other);

        EXPECT_TRUE(to && otherKnob);
        if (!to || !otherKnob) {
            return false;
        }
        to->clearExpression(0, true);
        try {
            to->setExpression(0, expr, false, true);
        } catch (const std::exception& e) {
            ADD_FAILURE() << expr << " was refused: " << e.what();

            return false;
        }
        EXPECT_TRUE( to->isExpressionValid(0, 0) ) << expr;
        EXPECT_TRUE( dependsOn(to, otherKnob, dim) ) << expr << ": the parameter it reads is not a dependency";

        return to->isExpressionValid(0, 0);
    }
};
} // anonymous namespace

TEST_F(ExpressionCallArgumentsTest, TimeThatStartsWithTwoParentheses)
{
    if ( skipped() ) {
        return;
    }
    animateFrom();
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE( bool(to) );

    ASSERT_TRUE( accepted("thisNode.doubleFrom.getValueAtTime(((frame - 1) * 2), 0)", "doubleFrom", 0) );
    EXPECT_DOUBLE_EQ( 80., to->getValueAtTime(5.) );
    ASSERT_TRUE( accepted("((thisNode.doubleFrom.getValueAtTime((((frame - 1)) * thisNode.intFrom.get()) + 1, 0)) * 2) + 1",
                          "doubleFrom", 0) );
    EXPECT_DOUBLE_EQ( 21., to->getValueAtTime(5.) ); // intFrom is 0: doubleFrom at frame 1, x 2, + 1
    EXPECT_TRUE( dependsOn( to, _node->getKnobByName("intFrom"), -1) );
    to->clearExpression(0, true);
}

TEST_F(ExpressionCallArgumentsTest, TimeWithSpacesAndNoParentheses)
{
    if ( skipped() ) {
        return;
    }
    animateFrom();
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE( bool(to) );

    ASSERT_TRUE( accepted("thisNode.doubleFrom.getValueAtTime(frame - 1, 0)", "doubleFrom", 0) );
    EXPECT_DOUBLE_EQ( 40., to->getValueAtTime(5.) );
    ASSERT_TRUE( accepted("thisNode.doubleFrom.getValueAtTime( frame * 2 , 0 )", "doubleFrom", 0) );
    EXPECT_DOUBLE_EQ( 100., to->getValueAtTime(5.) );
    to->clearExpression(0, true);
}

// a comma or a parenthesis in a string, or in the arguments of a call, does not end an argument
TEST_F(ExpressionCallArgumentsTest, CommasInsideAnArgument)
{
    if ( skipped() ) {
        return;
    }
    animateFrom();
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE( bool(to) );

    ASSERT_TRUE( accepted("thisNode.doubleFrom.getValueAtTime(len(\"a,b)\") + max(frame, 2), 0)", "doubleFrom", 0) );
    EXPECT_DOUBLE_EQ( 90., to->getValueAtTime(5.) );
    // the dimension is the second argument, whatever the time holds
    ASSERT_TRUE( accepted("thisNode.double2DFrom.getValueAtTime(max(frame, 2), min(1, 3))", "double2DFrom", 1) );
    ASSERT_TRUE( accepted("thisNode.double2DFrom.getValue( 1 )", "double2DFrom", 1) );
    to->clearExpression(0, true);
}
