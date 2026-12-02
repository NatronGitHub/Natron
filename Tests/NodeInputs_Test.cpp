/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

// While a node renders, a connection to one of its inputs goes to its GUI inputs only, and reaches the inputs that the
// render reads when the render ends. The check that refuses a connection closing a cycle must see it: it walked the
// render inputs only (https://github.com/NatronGitHub/Natron/issues/2233).
TEST(NodeInputs, CycleThroughAnInputConnectedDuringARenderIsRefused)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b );

    {
        const RenderingFlagSetter bRenders(b);
        ASSERT_TRUE( b->isNodeRendering() );
        ASSERT_FALSE( a->isNodeRendering() );

        // A -> B during the render of B: in the GUI inputs of B, not yet in its render inputs
        ASSERT_TRUE( b->connectInput(a, 0) );
        ASSERT_EQ( a, b->getGuiInput(0) );
        ASSERT_FALSE( b->getInput(0) );

        // B -> A would close the cycle A -> B -> A
        EXPECT_EQ( Node::eCanConnectInput_graphCycles, a->canConnectInput(b, 0) );
        EXPECT_FALSE( a->connectInput(b, 0) );
        EXPECT_FALSE( a->getGuiInput(0) );
        if ( a->getGuiInput(0) ) {
            a->disconnectInput(0); // not left in the graph: the cycle would be endless for the code that follows
        }
    }
    // the end of the render: the GUI inputs go to the render inputs
    b->dequeueActions();
    EXPECT_EQ( a, b->getInput(0) );
    EXPECT_FALSE( a->getInput(0) );
}

// The render inputs are checked as well: a connection to a node that doesn't render goes to its render inputs at once,
// while the render inputs of another node may still differ from its GUI inputs, e.g. after its render ended and
// before the main thread copies them (Node::dequeueActions()). Here B -> A would make the render graph A -> B -> A.
TEST(NodeInputs, CycleThroughAnInputDisconnectedDuringARenderIsRefused)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b );
    ASSERT_TRUE( b->connectInput(a, 0) );

    {
        const RenderingFlagSetter render(b); // B and A, upstream, render
        ASSERT_TRUE( a->isNodeRendering() );
        // A -> B disconnected during the render: in the GUI inputs of B, not yet in its render inputs
        ASSERT_EQ( 0, b->disconnectInput(0) );
    }
    // the render ended, its inputs are not copied yet
    ASSERT_FALSE( a->isNodeRendering() );
    ASSERT_FALSE( b->isNodeRendering() );
    ASSERT_FALSE( b->getGuiInput(0) );
    ASSERT_EQ( a, b->getInput(0) );

    EXPECT_EQ( Node::eCanConnectInput_graphCycles, a->canConnectInput(b, 0) );
    EXPECT_FALSE( a->connectInput(b, 0) );
    if ( a->getInput(0) ) {
        a->disconnectInput(0); // not left in the graph: the cycle would be endless for the code that follows
    }

    b->dequeueActions();
    EXPECT_FALSE( b->getInput(0) );
    EXPECT_FALSE( a->getInput(0) );
}
