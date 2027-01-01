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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Global/PythonUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/PythonUndoGroup.h"

#include "OfxTestPlugin.h"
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

// The same through a node X between A and B, where the walk downstream of A is the shorter one: X copies its GUI
// connections first, and its render outputs must still list B until B's render inputs are copied (#2186). Copying
// the GUI outputs of X to its render outputs dropped B: the walk downstream of A ended at X, and B -> A was accepted.
//
//    A --> X --> B (MaskIdentity: its first input X, its second one the end of a chain of Dots Z)
//
// Both inputs of B are disconnected during its render: the walk upstream of B goes through the Dots first, so that it
// is the longer one.
TEST(NodeInputs, CycleThroughARenderInputNotYetCopiedIsRefused)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMaskIdentity }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(kNatronTestPluginMaskIdentity);
    ASSERT_TRUE( a && x && b );
    ASSERT_EQ( 2, b->getNInputs() );
    ASSERT_TRUE( x->connectInput(a, 0) );
    ASSERT_TRUE( b->connectInput(x, 0) );
    NodePtr z;
    for (int i = 0; i < 10; ++i) {
        NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(dot) );
        if (z) {
            ASSERT_TRUE( dot->connectInput(z, 0) );
        }
        z = dot;
    }
    ASSERT_TRUE( b->connectInput(z, 1) );

    {
        const RenderingFlagSetter render(b); // B and the nodes upstream render
        ASSERT_EQ( 0, b->disconnectInput(0) );
        ASSERT_EQ( 1, b->disconnectInput(1) );
    }
    x->dequeueActions(); // X first: B still reads X in its render inputs
    ASSERT_EQ( x, b->getInput(0) );

    EXPECT_FALSE( a->checkIfConnectingInputIsOk( b.get() ) );

    b->dequeueActions();
    EXPECT_FALSE( b->getInput(0) );
    // B is no longer an output of X in either graph: B -> A is a valid connection
    EXPECT_TRUE( a->checkIfConnectingInputIsOk( b.get() ) );
}

// A deleted node (kept for undo) whose inputs change while it renders, as when a Python undo group is undone or
// redone while the deletion's abort has not stopped the render yet, goes to its GUI inputs; when the render ends,
// the copy to its render inputs does not add it to its new input's render outputs either: activate() does, once
// (#2552).
TEST(NodeInputs, DeletedNodeRenderInputChangeAddsNoOutput)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && x );
    ASSERT_TRUE( x->connectInput(a, 0) );
    const auto count = [&x](const NodesWList& outputs) {
        return std::count_if( outputs.begin(), outputs.end(), [&x](const NodeWPtr& o) { return o.lock() == x; } );
    };
    x->deactivate(std::list<NodePtr>(), true, false, true, true); // deleted, as the node graph and undo groups do
    {
        const Node::DeletedNodeChangesAllowed_RAII restoring;
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->replaceInput(b, 0) );
    }
    x->dequeueActions(); // the end of the render: the GUI inputs go to the render inputs
    EXPECT_EQ( 0, count( b->getOutputs() ) ) << "the deleted X is not a render output of B";
    EXPECT_EQ( 0, count( b->getGuiOutputs() ) );
    x->activate();
    EXPECT_EQ( b, x->getInput(0) );
    EXPECT_EQ( 1, count( b->getOutputs() ) ) << "X is a render output of B once";
    EXPECT_EQ( 1, count( b->getGuiOutputs() ) );
    EXPECT_EQ( 0, count( a->getOutputs() ) );
    EXPECT_EQ( 0, count( a->getGuiOutputs() ) );
}

// Deleting and restoring (undo) a node whose input was changed during a render, before the render ends: its render
// input is still the old one, its GUI input the new one. deactivate() took the node out of the GUI outputs of the GUI
// input only, and activate() put it back into both outputs of the render input, so that the old input listed it twice
// as a render output, and once as a GUI output, and the new one not at all; dequeueActions() then left one of each on
// the old input (#2586). Each list of outputs follows its own inputs, at every step.
TEST(NodeInputs, DeleteAndUndoDuringARenderKeepTheOutputsOfBothGraphs)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && x );
    ASSERT_TRUE( x->connectInput(a, 0) );
    const auto count = [&x](const NodesWList& outputs) {
        return std::count_if( outputs.begin(), outputs.end(), [&x](const NodeWPtr& o) { return o.lock() == x; } );
    };
    {
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->replaceInput(b, 0) ); // during the render: the GUI input only
        ASSERT_EQ( a, x->getInput(0) );
        ASSERT_EQ( b, x->getGuiInput(0) );
        EXPECT_EQ( 1, count( a->getOutputs() ) );
        EXPECT_EQ( 0, count( a->getGuiOutputs() ) );
        EXPECT_EQ( 0, count( b->getOutputs() ) );
        EXPECT_EQ( 1, count( b->getGuiOutputs() ) );

        x->deactivate(std::list<NodePtr>(), true, false, true, true); // deleted, as the node graph and undo groups do
        EXPECT_EQ( 0, count( a->getOutputs() ) ) << "the deleted X is a render output of A";
        EXPECT_EQ( 0, count( a->getGuiOutputs() ) );
        EXPECT_EQ( 0, count( b->getOutputs() ) );
        EXPECT_EQ( 0, count( b->getGuiOutputs() ) ) << "the deleted X is a GUI output of B";

        x->activate(); // undo, still during the render
        EXPECT_EQ( a, x->getInput(0) );
        EXPECT_EQ( b, x->getGuiInput(0) );
        EXPECT_EQ( 1, count( a->getOutputs() ) ) << "X reads A in its render inputs";
        EXPECT_EQ( 0, count( a->getGuiOutputs() ) ) << "X doesn't read A in its GUI inputs";
        EXPECT_EQ( 0, count( b->getOutputs() ) ) << "X doesn't read B in its render inputs";
        EXPECT_EQ( 1, count( b->getGuiOutputs() ) ) << "X reads B in its GUI inputs";
    }
    x->dequeueActions(); // the end of the render: the GUI inputs go to the render inputs
    EXPECT_EQ( b, x->getInput(0) );
    EXPECT_EQ( 0, count( a->getOutputs() ) );
    EXPECT_EQ( 0, count( a->getGuiOutputs() ) );
    EXPECT_EQ( 1, count( b->getOutputs() ) );
    EXPECT_EQ( 1, count( b->getGuiOutputs() ) );
}

// The deletion of a node connects its readers to its input. One that refuses it (here a node without multi-resolution, and
// an input whose image doesn't start at 0) is disconnected, not left connected to the deleted node.
TEST(NodeInputs, DeletingANodeDisconnectsAReaderThatRefusesItsInput)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    const NodePtr a = nodes.create(kNatronTestPluginParamRoD);
    const NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    const NodePtr x = nodes.create(kNatronTestPluginPairFetcherNoMultiResolution);
    ASSERT_TRUE( a && b && x );
    ASSERT_TRUE( b->connectInput(a, 0) && x->connectInput(b, 0) );
    const KnobDoublePtr left = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("left") );
    ASSERT_TRUE( bool(left) );
    left->setValue(4.);

    b->deactivate(std::list<NodePtr>(), true, true, true, true);
    EXPECT_FALSE( x->getInput(0) );
    EXPECT_FALSE( x->getGuiInput(0) );
    EXPECT_TRUE( b->getGuiOutputs().empty() );
}

// The deletion of a node connects a reader without multi-resolution that reads it on both inputs to an input of another
// size, and its undo connects both inputs to the node again, also during a render: each input is compared with the other.
TEST(NodeInputs, DeletingANodeReconnectsBothInputsOfAReader)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    for (bool duringARender : { false, true }) {
        SCOPED_TRACE( ::testing::Message() << "duringARender " << duringARender );
        NatronTest::NodeScope nodes;
        const NodePtr a = nodes.create(kNatronTestPluginParamRoD);
        const NodePtr b = nodes.create(kNatronTestPluginMajors);
        const NodePtr x = nodes.create(kNatronTestPluginPairFetcherNoMultiResolution);
        ASSERT_TRUE( a && b && x );
        const KnobDoublePtr shared = std::dynamic_pointer_cast<KnobDouble>( b->getKnobByName("shared") );
        ASSERT_TRUE( bool(shared) );
        shared->setValue(32.); // 32x32, and a is 16x16
        ASSERT_TRUE( b->connectInput(a, 0) );
        const auto bothShow = [&x](const NodePtr& node) {
            return (x->getGuiInput(0) == node) && (x->getGuiInput(1) == node);
        };
        {
            std::unique_ptr<RenderingFlagSetter> render( duringARender ? new RenderingFlagSetter(x) : nullptr );
            ASSERT_TRUE( x->connectInput(b, 0) && x->connectInput(b, 1) );
            b->deactivate(std::list<NodePtr>(), true, true, true, true);
            EXPECT_TRUE( bothShow(a) );
            b->activate();
            EXPECT_TRUE( bothShow(b) );
        }
        x->dequeueActions(); // the end of the render
        EXPECT_TRUE( bothShow(b) );
        EXPECT_EQ( b, x->getInput(0) );
        EXPECT_EQ( b, x->getInput(1) );
    }
}

// The same with a reader that reads the node, and a Dot that reads the node too: the reader, first among the outputs of the
// node, is connected again whatever the Dot reads then, if the node has the size of its input (same) or another one.
TEST(NodeInputs, DeletingANodeKeepsAReaderAndTheDotThatItReads)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    for (bool same : { true, false }) {
        SCOPED_TRACE( ::testing::Message() << "same " << same );
        NatronTest::NodeScope nodes;
        const NodePtr a = nodes.create(kNatronTestPluginParamRoD);
        const NodePtr b = nodes.create(kNatronTestPluginMajors);
        const NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
        const NodePtr x = nodes.create(kNatronTestPluginPairFetcherNoMultiResolution);
        ASSERT_TRUE( a && b && dot && x );
        ASSERT_TRUE( b->connectInput(a, 0) && dot->connectInput(a, 0) && x->connectInput(b, 0) && x->connectInput(dot, 1) );
        ASSERT_TRUE( dot->replaceInput(b, 0) );
        ASSERT_EQ( x, b->getGuiOutputLinks().front().first );
        if (!same) {
            const KnobDoublePtr shared = std::dynamic_pointer_cast<KnobDouble>( b->getKnobByName("shared") );
            ASSERT_TRUE( bool(shared) );
            shared->setValue(32.); // 32x32, and a is 16x16
        }
        const auto read = [&](const NodePtr& node) {
            return (x->getInput(0) == node) && (x->getInput(1) == dot) && (dot->getInput(0) == node);
        };

        b->deactivate(std::list<NodePtr>(), true, true, true, true);
        EXPECT_TRUE( read(a) );
        b->activate();
        EXPECT_TRUE( read(b) );
    }
}

// Deleting a node that another one was connected to during a render, before the render ends: that reader is in the GUI
// outputs of the node, but its render input isn't the node yet. deactivate() looked for the node among the render
// inputs, so that the reader kept it as its GUI input, and read the deleted node once the render ended. The deletion
// disconnects the reader, or connects it to the input of the node, and its undo connects it to the node again.
TEST(NodeInputs, DeletingANodeDisconnectsItsReaderConnectedDuringARender)
{
    for (bool wasConnected : { false, true }) {
        for (bool reconnect : { false, true }) {
            for (bool undoDuringTheRender : { false, true }) {
                SCOPED_TRACE( ::testing::Message() << "wasConnected " << wasConnected << ", reconnect " << reconnect
                              << ", undoDuringTheRender " << undoDuringTheRender );
                NatronTest::NodeScope nodes;
                const NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
                const NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
                const NodePtr c = nodes.create(PLUGINID_NATRON_DOT);
                const NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
                ASSERT_TRUE( a && b && c && x );
                ASSERT_TRUE( b->connectInput(a, 0) );
                const NodePtr before = wasConnected ? c : NodePtr();
                if (before) {
                    ASSERT_TRUE( x->connectInput(before, 0) );
                }
                {
                    const RenderingFlagSetter render(x);
                    ASSERT_TRUE( x->replaceInput(b, 0) ); // the GUI input only
                    b->deactivate(std::list<NodePtr>(), true, reconnect, true, true);
                    EXPECT_EQ( reconnect ? a : NodePtr(), x->getGuiInput(0) );
                    EXPECT_EQ( before, x->getInput(0) ) << "the render keeps its input";
                    if (undoDuringTheRender) {
                        b->activate();
                        EXPECT_EQ( b, x->getGuiInput(0) );
                        EXPECT_EQ( before, x->getInput(0) );
                    }
                }
                x->dequeueActions(); // the end of the render
                if (!undoDuringTheRender) {
                    EXPECT_EQ( reconnect ? a : NodePtr(), x->getInput(0) );
                    b->activate();
                }
                EXPECT_EQ( b, x->getInput(0) );
                EXPECT_EQ( b, x->getGuiInput(0) );
                EXPECT_EQ( 1u, b->getOutputs().size() );
                EXPECT_EQ( 1u, b->getGuiOutputs().size() );
                EXPECT_TRUE( c->getOutputs().empty() && c->getGuiOutputs().empty() );
            }
        }
    }
}

// A Python undo group that deletes a node, during the render of a node that the user has just disconnected from it: the
// group recorded the input that the render still reads, so that its undo connected the two nodes again.
TEST(NodeInputs, UndoGroupThatDeletesANodeKeepsADisconnectionMadeDuringARender)
{
    NatronTest::NodeScope nodes;
    const NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    const NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( b && x );
    ASSERT_TRUE( x->connectInput(b, 0) );
    PythonUndoGroupCommand command("Delete");
    {
        const RenderingFlagSetter render(x);
        ASSERT_EQ( 0, x->disconnectInput(0) ); // the user, before the group
        command.deleteNode(b, false /*autoReconnect*/);
        command.finish();
        command.redo(); // the first redo does nothing: the edits are made
    }
    x->dequeueActions(); // the end of the render
    ASSERT_FALSE( x->getInput(0) );
    ASSERT_TRUE( b->isDeleted() );
    command.undo();
    EXPECT_FALSE( b->isDeleted() );
    EXPECT_FALSE( x->getInput(0) ) << "the undo connects X to B again";
    command.redo();
    EXPECT_TRUE( b->isDeleted() );
    EXPECT_FALSE( x->getInput(0) );
}

// A Python undo group that connects a node being rendered: the group recorded the inputs that the render reads, the
// same before and after it, so that its undo did nothing. Also with the undo before the end of the render.
TEST(NodeInputs, UndoGroupUndoesAConnectionMadeDuringARender)
{
    for (bool undoDuringTheRender : { false, true }) {
        SCOPED_TRACE(undoDuringTheRender);
        NatronTest::NodeScope nodes;
        const NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
        const NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( b && x );
        PythonUndoGroupCommand command("Connect");
        {
            const RenderingFlagSetter render(x);
            command.recordInputs(x, PythonUndoGroupCommands(), 0); // what Effect.connectInput() does in a group
            ASSERT_TRUE( x->connectInput(b, 0) );
            command.finish();
            command.redo(); // the first redo does nothing: the edits are made
            if (undoDuringTheRender) {
                command.undo();
                EXPECT_FALSE( x->getGuiInput(0) );
            }
        }
        x->dequeueActions(); // the end of the render
        if (!undoDuringTheRender) {
            ASSERT_EQ( b, x->getInput(0) );
            command.undo();
        }
        EXPECT_FALSE( x->getInput(0) );
        EXPECT_FALSE( x->getGuiInput(0) );
        command.redo();
        EXPECT_EQ( b, x->getInput(0) );
    }
}

// A connection made after a render ended, before its GUI inputs are dequeued (the node doesn't render: both inputs
// change): the GUI input that the render set, which differs from the render input, loses the node from its GUI
// outputs as well. A disconnection and a replacement then did not, so that it listed the node for good (#2586).
TEST(NodeInputs, ChangeAfterARenderBeforeTheDequeueKeepsTheOutputsOfBothGraphs)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr c = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && c && x );
    const auto count = [&x](const NodesWList& outputs) {
        return std::count_if( outputs.begin(), outputs.end(), [&x](const NodeWPtr& o) { return o.lock() == x; } );
    };
    const auto expectNoOutputs = [&count](const NodePtr& node, const char* what) {
        EXPECT_EQ( 0, count( node->getOutputs() ) ) << what << ": " << node->getScriptName();
        EXPECT_EQ( 0, count( node->getGuiOutputs() ) ) << what << ": " << node->getScriptName();
    };

    // replaceInput(): A in the render inputs, B in the GUI inputs, C replaces both
    ASSERT_TRUE( x->connectInput(a, 0) );
    {
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->replaceInput(b, 0) );
    }
    ASSERT_EQ( a, x->getInput(0) );
    ASSERT_EQ( b, x->getGuiInput(0) );
    ASSERT_TRUE( x->replaceInput(c, 0) );
    expectNoOutputs(a, "replaceInput()");
    expectNoOutputs(b, "replaceInput()");
    EXPECT_EQ( 1, count( c->getOutputs() ) );
    EXPECT_EQ( 1, count( c->getGuiOutputs() ) );

    // disconnectInput(int)
    {
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->replaceInput(b, 0) );
    }
    ASSERT_EQ( c, x->getInput(0) );
    ASSERT_EQ( 0, x->disconnectInput(0) );
    expectNoOutputs(b, "disconnectInput(int)");
    expectNoOutputs(c, "disconnectInput(int)");

    // disconnectInput(Node*)
    ASSERT_TRUE( x->connectInput(a, 0) );
    {
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->replaceInput(b, 0) );
    }
    ASSERT_EQ( 0, x->disconnectInput( a.get() ) );
    expectNoOutputs(a, "disconnectInput(Node*)");
    expectNoOutputs(b, "disconnectInput(Node*)");

    // connectInput() to an empty render input whose GUI input was set during a render
    ASSERT_FALSE( x->getInput(0) );
    ASSERT_FALSE( x->getGuiInput(0) );
    {
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->connectInput(b, 0) );
    }
    ASSERT_FALSE( x->getInput(0) );
    ASSERT_EQ( b, x->getGuiInput(0) );
    ASSERT_TRUE( x->connectInput(c, 0) );
    expectNoOutputs(b, "connectInput()");
    EXPECT_EQ( 1, count( c->getOutputs() ) );
    EXPECT_EQ( 1, count( c->getGuiOutputs() ) );

    x->dequeueActions();
    expectNoOutputs(a, "dequeueActions()");
    expectNoOutputs(b, "dequeueActions()");
    EXPECT_EQ( 1, count( c->getOutputs() ) );
    EXPECT_EQ( 1, count( c->getGuiOutputs() ) );
}

// replaceInput() refuses an input number past the last input (it wrote past the end of the inputs), and the node
// follows the label of its new input only: the one that it replaced was connected again instead of disconnected, so
// that each replacement added a connection, and a rename of a node that was replaced, then connected again, was
// reported once more each time.
TEST(NodeInputs, ReplaceInputChecksItsInputNumberAndFollowsTheLabelOfItsNewInputOnly)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && x );
    ASSERT_EQ( 1, x->getNInputs() );
    EXPECT_FALSE( x->replaceInput( a, x->getNInputs() ) ) << "no such input";
    EXPECT_FALSE( x->replaceInput(a, -1) ) << "no such input";

    ASSERT_TRUE( x->connectInput(a, 0) );
    int renamesOfA = 0;
    int renamesOfB = 0;
    const auto countRenames = [&](int inputNb, const QString& label) {
        EXPECT_EQ(0, inputNb);
        if ( label.startsWith( QString::fromUtf8("A") ) ) {
            ++renamesOfA;
        } else {
            ++renamesOfB;
        }
    };
    const QMetaObject::Connection counter = QObject::connect(x.get(), &Node::inputLabelChanged, countRenames);
    ASSERT_TRUE( x->replaceInput(b, 0) );
    ASSERT_TRUE( x->replaceInput(a, 0) );
    ASSERT_TRUE( x->replaceInput(b, 0) );
    ASSERT_TRUE( x->replaceInput(a, 0) );
    a->setLabel("A1");
    EXPECT_EQ(1, renamesOfA) << "reported once";
    b->setLabel("B1");
    EXPECT_EQ(0, renamesOfB) << "B is no longer an input";
    ASSERT_TRUE( x->replaceInput(b, 0) );
    b->setLabel("B2");
    EXPECT_EQ(1, renamesOfB) << "reported once";
    a->setLabel("A2");
    EXPECT_EQ(1, renamesOfA) << "A is no longer an input";
    QObject::disconnect(counter);
}

// A node that is two inputs of a node (its Source and its Mask here; two inputs of a viewer, A and B of a Merge) stays
// followed while it holds one of them: the replacement or the disconnection of the other one stopped following it, so
// that a rename was no longer reported for the input that it still is; its rename is reported once, and no longer
// once it is in neither.
TEST(NodeInputs, NodeOnTwoInputsIsFollowedUntilItLeavesBoth)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMaskIdentity }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr x = nodes.create(kNatronTestPluginMaskIdentity);
    ASSERT_TRUE( a && b && x );
    const int source = NatronTest::inputNamed(x, "Source");
    const int mask = NatronTest::inputNamed(x, "Mask");
    ASSERT_TRUE(source >= 0 && mask >= 0);
    int renames = 0;
    const auto countRenames = [&renames](int, const QString&) { ++renames; };
    const QMetaObject::Connection counter = QObject::connect(x.get(), &Node::inputLabelChanged, countRenames);
    const auto renameA = [&a, &renames](const char* label) {
        renames = 0;
        a->setLabel(label);

        return renames;
    };

    ASSERT_TRUE( x->connectInput(a, source) );
    ASSERT_TRUE( x->connectInput(a, mask) );
    EXPECT_EQ( 1, renameA("A1") ) << "one report for a node on two inputs";
    ASSERT_TRUE( x->replaceInput(b, source) );
    EXPECT_EQ( 1, renameA("A2") ) << "still the Mask after the replacement of the Source";
    ASSERT_TRUE( x->replaceInput(a, source) );
    EXPECT_EQ( 1, renameA("A3") );
    EXPECT_EQ( source, x->disconnectInput(source) );
    EXPECT_EQ( 1, renameA("A4") ) << "still the Mask after the disconnection of the Source";
    EXPECT_EQ( mask, x->disconnectInput( a.get() ) );
    EXPECT_EQ( 0, renameA("A5") ) << "in neither input";
    QObject::disconnect(counter);
}

namespace {
bool
runPython(const std::string& script)
{
    std::string error;
    const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0);

    EXPECT_TRUE(ok) << script << ": " << error;

    return ok;
}

// repr() of the variable name of __main__
std::string
pythonValue(const std::string& name)
{
    if ( !runPython("natronTestRepr = repr(" + name + ")\n") ) {
        return std::string();
    }
    PythonGILLocker pgl;
    PyObject* value = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestRepr"); // new ref
    std::string ret;
    if ( value && PyUnicode_Check(value) ) {
        ret = PyUnicode_AsUTF8(value);
    }
    Py_XDECREF(value);
    PyErr_Clear();

    return ret;
}

// The nodes that the cycle checks visit while f runs
template <typename F>
unsigned long long
cycleCheckVisits(F f)
{
    const unsigned long long before = Node::getCycleCheckVisitsCount();

    f();

    return Node::getCycleCheckVisitsCount() - before;
}
}

// The cycle check of a connection walks upstream of the new input and downstream of the node in turn, and stops when
// either walk ends (#2186): connecting a node at either end of a chain visits no node, where the walk upstream visited
// the whole chain upstream of the new input, which made building a chain quadratic. A connection that closes a cycle
// is still refused, whichever walk is shorter.
TEST(NodeInputs, CycleCheckOfAConnectionAtTheEndOfAChainVisitsNoNode)
{
    // the count is exact at any length; each connection at the top of the chain computes the hashes of the chain
    // below, so a longer chain only takes longer
    const int kLength = 200;
    NatronTest::NodeScope nodes;
    std::vector<NodePtr> chain;

    for (int i = 0; i < kLength; ++i) {
        NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(dot) );
        chain.push_back(dot);
    }
    // the second half from its top, each node connected below the previous one
    unsigned long long visits = cycleCheckVisits( [&chain]() {
        for (int i = kLength / 2 + 1; i < kLength; ++i) {
            EXPECT_TRUE( chain[i]->connectInput(chain[i - 1], 0) );
        }
    } );
    EXPECT_EQ(0ULL, visits) << "appending to a chain";
    // the first half from its bottom, each node connected above the previous one, the last one joining both halves
    visits = cycleCheckVisits( [&chain]() {
        for (int i = kLength / 2; i > 0; --i) {
            EXPECT_TRUE( chain[i]->connectInput(chain[i - 1], 0) );
        }
    } );
    EXPECT_EQ(0ULL, visits) << "prepending to a chain";
    ASSERT_EQ( chain[0], chain[1]->getInput(0) );
    ASSERT_EQ( chain[kLength / 2 - 1], chain[kLength / 2]->getInput(0) );

    // a cycle, closed at the bottom or at the top of the chain, or in its middle
    EXPECT_FALSE( chain[0]->checkIfConnectingInputIsOk( chain[kLength - 1].get() ) );
    EXPECT_FALSE( chain[0]->checkIfConnectingInputIsOk( chain[1].get() ) );
    EXPECT_FALSE( chain[kLength - 2]->checkIfConnectingInputIsOk( chain[kLength - 1].get() ) );
    EXPECT_FALSE( chain[kLength / 2]->checkIfConnectingInputIsOk( chain[kLength / 2 + 1].get() ) );
    // a valid connection in the middle
    EXPECT_TRUE( chain[kLength / 2]->checkIfConnectingInputIsOk( chain[kLength / 4].get() ) );
}

// Reconnecting an input that is already connected (dragging its arrow in the Node Graph onto another node) to a node
// downstream of it closes a cycle: canConnectInput() says so, as for an unconnected input, instead of
// eCanConnectInput_inputAlreadyConnected, which the Node Graph accepts (replaceInput() then refused it silently).
// A reconnection without a cycle is still eCanConnectInput_inputAlreadyConnected.
TEST(NodeInputs, ReconnectionClosingACycleIsRefused)
{
    NatronTest::NodeScope nodes;
    NodePtr top = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr other = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( top && a && b && other );
    ASSERT_TRUE( a->connectInput(top, 0) );
    ASSERT_TRUE( b->connectInput(a, 0) );

    EXPECT_EQ( Node::eCanConnectInput_graphCycles, a->canConnectInput(b, 0) ) << "A's input replaced by B, below A";
    EXPECT_EQ( Node::eCanConnectInput_graphCycles, a->canConnectInput(a, 0) ) << "A's input replaced by A itself";
    EXPECT_EQ( Node::eCanConnectInput_inputAlreadyConnected, a->canConnectInput(other, 0) );
    EXPECT_EQ( Node::eCanConnectInput_inputAlreadyConnected, a->canConnectInput(top, 0) ) << "the same input again";
    // unconnected: the cycle was already refused
    ASSERT_EQ( 0, a->disconnectInput(0) );
    EXPECT_EQ( Node::eCanConnectInput_graphCycles, a->canConnectInput(b, 0) );
}

// A path through a node that deactivate() took out of the graph (deleted, kept for undo) doesn't count: A -> D -> B,
// with D deactivated and B still connected to it, as Python can leave them (a GUI deletion also deletes or
// disconnects the outputs of a deleted node). The render outputs of A no longer list D, so that the walk downstream
// of A can't see the path, and the walk upstream of B must not see it either: whichever walk ends first, the result is
// the same. A multi-instance node deactivated without hiding its GUI (a legacy tracker, MultiInstancePanel) stays in the
// outputs of its inputs, and in the graph for the cycle check; no test plug-in is a multi-instance one.
TEST(NodeInputs, PathThroughADeactivatedNodeDoesNotCount)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr d = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && d && b );
    ASSERT_TRUE( d->connectInput(a, 0) );
    ASSERT_TRUE( b->connectInput(d, 0) );
    // nodes upstream of A, so that the walk upstream of B is the shorter one when B -> A is checked from below
    NodePtr top = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(top) );
    ASSERT_TRUE( a->connectInput(top, 0) );

    d->deactivate(std::list<NodePtr>(), false /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    ASSERT_EQ( d, b->getGuiInput(0) );
    ASSERT_EQ( a, d->getGuiInput(0) );
    EXPECT_TRUE( top->checkIfConnectingInputIsOk( b.get() ) );
    EXPECT_TRUE( a->checkIfConnectingInputIsOk( b.get() ) );

    // activated again, D is in the graph: the same connections close a cycle
    d->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    EXPECT_FALSE( top->checkIfConnectingInputIsOk( b.get() ) );
    EXPECT_FALSE( a->checkIfConnectingInputIsOk( b.get() ) );
}

// The undo of a deletion can't make a cycle: A -> D -> C -> B, C and D deleted together (RemoveMultipleNodesCommand:
// D keeps its input A, C keeps D, B is disconnected from C), then B connected as the input of A outside of the undo
// stack (a script), which is valid. The undo activates C and D again, in either order: the first restored link that
// would close the cycle A -> D -> C -> B -> A is refused (an output of C through connectInput(), or an input of D
// that activate() checks, and disconnects as disconnectInput() does).
TEST(NodeInputs, UndoOfADeletionDoesNotMakeACycle)
{
    // D has an inputChanged callback: a Params test plug-in (a Dot has no callbacks)
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    for (int dFirst = 0; dFirst < 2; ++dFirst) {
        NatronTest::NodeScope nodes;
        NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
        NodePtr d = nodes.create(kNatronTestPluginParams);
        NodePtr c = nodes.create(PLUGINID_NATRON_DOT);
        NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( a && d && c && b );
        // D's Python inputChanged callback records the inputs it is called for (set first: it changes D's hash)
        ASSERT_TRUE( runPython("def natronTestRecordInputChanged(inputIndex, thisNode, thisGroup, app):\n"
                               "    natronTestInputsChanged.append(inputIndex)\n"
                               "natronTestInputsChanged = []\n") );
        KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( d->getKnobByName("onInputChanged") );
        ASSERT_TRUE( bool(callback) );
        callback->setValue("natronTestRecordInputChanged");
        const U64 hashOfDAlone = d->getHashValue();
        ASSERT_TRUE( d->connectInput(a, 0) );
        const U64 hashOfDAfterA = d->getHashValue();
        ASSERT_NE(hashOfDAlone, hashOfDAfterA);
        ASSERT_TRUE( c->connectInput(d, 0) );
        ASSERT_TRUE( b->connectInput(c, 0) );

        // RemoveMultipleNodesCommand::redo(): the outputs outside of the deleted nodes are disconnected
        const std::list<NodePtr> outputsOfC(1, b);
        c->deactivate(outputsOfC, false /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
        d->deactivate(std::list<NodePtr>(), false, false, true, false);
        ASSERT_FALSE( b->getInput(0) );
        ASSERT_EQ( d, c->getInput(0) );
        ASSERT_EQ( a, d->getInput(0) );
        ASSERT_TRUE( a->connectInput(b, 0) );

        // the calls of D's callback, from here
        ASSERT_TRUE( runPython("natronTestInputsChanged = []\n") );

        // RemoveMultipleNodesCommand::undo()
        if (dFirst) {
            d->activate(std::list<NodePtr>(), false, false);
            c->activate(outputsOfC, false, false);
        } else {
            c->activate(outputsOfC, false, false);
            d->activate(std::list<NodePtr>(), false, false);
        }
        const bool cycle = (d->getInput(0) == a) && (c->getInput(0) == d) && (b->getInput(0) == c) && (a->getInput(0) == b);
        EXPECT_FALSE(cycle) << (dFirst ? "D" : "C") << " activated first";
        EXPECT_EQ( b, a->getInput(0) ) << "the connection made after the deletion is kept";
        if (dFirst) {
            EXPECT_EQ( a, d->getInput(0) );
            EXPECT_FALSE( b->getInput(0) ) << "B -> C would close the cycle";
        } else {
            EXPECT_EQ( c, b->getInput(0) );
            EXPECT_FALSE( d->getInput(0) ) << "A -> D would close the cycle";
            EXPECT_FALSE( d->getGuiInput(0) );
            // disconnected as by disconnectInput(): the hash of D is that of D without an input again, and its
            // callback was called for input 0, once its Python variable was declared again
            EXPECT_EQ( hashOfDAlone, d->getHashValue() );
            EXPECT_EQ( "[0]", pythonValue("natronTestInputsChanged") );
        }
        // a Dot's only output is listed once per link: none is left for a dropped input
        EXPECT_EQ( (std::size_t)(dFirst ? 1 : 0), a->getOutputs().size() ) << "outputs of A";
        a->disconnectInput(0); // not left in the graph
    }
}

// A deleted node (deactivated and out of the graph, kept for undo) refuses every change to its inputs and its
// script-name, and can't be connected as the input of another node; each refusal is written to the error log. Undo
// (activate()) is not refused: it restores the node with its input. A -> B, B deleted: connecting B above A would close
// the cycle A -> B -> A on the undo of the deletion (the cycle check ignores B while it is out of the graph).
TEST(NodeInputs, DeletedNodeRefusesChanges)
{
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr c = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && c );
    ASSERT_TRUE( b->connectInput(a, 0) );
    const std::string nameOfB = b->getScriptName_mt_safe();
    EXPECT_FALSE( b->isDeleted() );

    b->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    ASSERT_TRUE( b->isDeleted() );
    ASSERT_EQ( a, b->getInput(0) );
    const auto refusals = [&nameOfB]() { return NatronTest::errorLogCount("Node " + nameOfB + " was deleted"); };
    const int before = refusals();

    EXPECT_FALSE( a->connectInput(b, 0) ) << "a deleted node as an input";
    EXPECT_FALSE( a->replaceInput(b, 0) );
    EXPECT_EQ( -1, b->disconnectInput(0) );
    EXPECT_EQ( -1, b->disconnectInput( a.get() ) );
    EXPECT_FALSE( b->replaceInput(c, 0) );
    EXPECT_THROW( b->setScriptName("Renamed"), std::runtime_error );
    EXPECT_FALSE( a->getInput(0) );
    EXPECT_EQ( a, b->getInput(0) );
    EXPECT_EQ( nameOfB, b->getScriptName_mt_safe() );
    EXPECT_EQ( 6, refusals() - before ) << "each refusal is logged";
    // the other nodes are not deleted
    EXPECT_TRUE( c->connectInput(a, 0) );
    EXPECT_EQ( 0, c->disconnectInput(0) );

    // undo of the deletion: B is restored with its input, and accepts changes again
    b->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    EXPECT_FALSE( b->isDeleted() );
    EXPECT_EQ( a, b->getInput(0) );
    EXPECT_FALSE( a->getInput(0) );
    EXPECT_FALSE( a->connectInput(b, 0) ) << "a cycle, refused by the cycle check";
    EXPECT_EQ( 0, b->disconnectInput(0) );
    EXPECT_TRUE( a->connectInput(b, 0) );
}

// The Python API of a node deleted in an undo group ("with app.undoGroup(...): b.destroy()", kept for undo): every
// function of its Effect and of its parameters raises RuntimeError, connecting it as an input raises too, and the
// undo of the group restores it with its inputs, outputs and values. getScriptName(), getLabel() and getPluginID()
// still answer, destroy() does nothing, and canConnectInput() of another node returns False. Undo groups do nothing
// in background mode (NatronRenderer, these tests): the test runs the command of the group itself, as
// AppInstance::deleteNodeInUndoGroup() does.
TEST(NodeInputs, DeletedNodeRaisesInPython)
{
    // the globals of this test are deleted at its end, also when an ASSERT fails
    struct PythonGlobals_RAII
    {
        ~PythonGlobals_RAII()
        {
            std::string error;
            ignore_result( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                               "for natronTestName in [n for n in globals() if n.startswith('natronTestDeleted')]:\n"
                               "    del globals()[natronTestName]\n"
                               "globals().pop('natronTestName', None)\n", &error, 0) );
        }
    } pythonGlobals;
    // B has an onParamChanged callback: a Params test plug-in (a Dot has no callbacks)
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(kNatronTestPluginParams);
    NodePtr c = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && c );
    ASSERT_TRUE( b->connectInput(a, 0) );
    ASSERT_TRUE( c->connectInput(b, 0) );
    const std::string app = b->getApp()->getAppIDString();
    ASSERT_TRUE( runPython("natronTestDeletedA = " + app + ".getNode('" + a->getScriptName() + "')\n"
                           "natronTestDeletedB = " + app + ".getNode('" + b->getScriptName() + "')\n"
                           "natronTestDeletedP = natronTestDeletedB.createDoubleParam('natronTestPar', 'Par')\n"
                           "natronTestDeletedP.setValue(1.5)\n"
                           "natronTestDeletedB.setLabel('Label of B')\n") );
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( b->getKnobByName("natronTestPar") );
    ASSERT_TRUE( bool(knob) );
    const std::string nameOfB = b->getScriptName();

    // B's onParamChanged callback reads its node. The undo of the group restores the values before it activates the
    // nodes, while B is still deleted: no callback may get a deleted B there (today it copies the values back without
    // running the callback)
    ASSERT_TRUE( runPython("natronTestDeletedParamChanges = []\n"
                           "def natronTestDeletedOnParam(thisParam, thisNode, thisGroup, app, userEdited):\n"
                           "    if thisParam.getScriptName() != 'natronTestPar':\n"
                           "        return\n"
                           "    try:\n"
                           "        natronTestDeletedParamChanges.append((thisParam.getValue(), thisNode.getInput(0).getScriptName()))\n"
                           "    except RuntimeError as e:\n"
                           "        natronTestDeletedParamChanges.append(str(e))\n"
                           "natronTestDeletedB.getParam('onParamChanged').setValue('natronTestDeletedOnParam')\n") );

    // what "with app.undoGroup('Delete'): natronTestDeletedP.setValue(4.); natronTestDeletedB.destroy()" does in the GUI
    PythonUndoGroupCommand command("Delete");
    command.recordKnob(knob);
    knob->setValue(4.);
    EXPECT_EQ( "[(4.0, '" + a->getScriptName() + "')]", pythonValue("natronTestDeletedParamChanges") ) << "the callback runs";
    command.deleteNode(b, false /*autoReconnect*/);
    command.finish();
    ASSERT_TRUE( b->isDeleted() );
    ASSERT_FALSE( c->getInput(0) );

    ASSERT_TRUE( runPython(
                     "natronTestDeletedRaised = []\n"
                     "natronTestDeletedNotRaised = []\n"
                     "def natronTestDeletedCall(name, f):\n"
                     "    try:\n"
                     "        f()\n"
                     "    except RuntimeError as e:\n"
                     "        natronTestDeletedRaised.append((name, str(e)))\n"
                     "    else:\n"
                     "        natronTestDeletedNotRaised.append(name)\n"
                     "natronTestDeletedCall('connectInput', lambda: natronTestDeletedB.connectInput(0, natronTestDeletedA))\n"
                     "natronTestDeletedCall('disconnectInput', lambda: natronTestDeletedB.disconnectInput(0))\n"
                     "natronTestDeletedCall('setScriptName', lambda: natronTestDeletedB.setScriptName('Renamed'))\n"
                     "natronTestDeletedCall('setLabel', lambda: natronTestDeletedB.setLabel('Other'))\n"
                     "natronTestDeletedCall('setValue', lambda: natronTestDeletedP.setValue(3.))\n"
                     "natronTestDeletedCall('getValue', lambda: natronTestDeletedP.getValue())\n"
                     "natronTestDeletedCall('getParam', lambda: natronTestDeletedB.getParam('natronTestPar'))\n"
                     "natronTestDeletedCall('getInput', lambda: natronTestDeletedB.getInput(0))\n"
                     "natronTestDeletedCall('getPosition', lambda: natronTestDeletedB.getPosition())\n"
                     "natronTestDeletedCall('getChildren', lambda: natronTestDeletedB.getChildren())\n"
                     "natronTestDeletedCall('a.connectInput', lambda: natronTestDeletedA.connectInput(0, natronTestDeletedB))\n"
                     "natronTestDeletedCall('createDoubleParam', lambda: natronTestDeletedB.createDoubleParam('natronTestNew', 'New'))\n"
                     "natronTestDeletedCall('render', lambda: " + app + ".render(natronTestDeletedB, 1, 1))\n"
                     "natronTestDeletedCanConnect = natronTestDeletedA.canConnectInput(0, natronTestDeletedB)\n"
                     "natronTestDeletedIdentity = (natronTestDeletedB.getScriptName(), natronTestDeletedB.getLabel(), natronTestDeletedB.getPluginID(),\n"
                     "                             natronTestDeletedP.getScriptName(), natronTestDeletedP.getLabel())\n"
                     "natronTestDeletedB.destroy()\n") );
    EXPECT_EQ( "[('connectInput', 'Node " + nameOfB + " was deleted'), ('disconnectInput', 'Node " + nameOfB + " was deleted'), "
               "('setScriptName', 'Node " + nameOfB + " was deleted'), ('setLabel', 'Node " + nameOfB + " was deleted'), "
               "('setValue', 'Node " + nameOfB + " was deleted'), ('getValue', 'Node " + nameOfB + " was deleted'), "
               "('getParam', 'Node " + nameOfB + " was deleted'), ('getInput', 'Node " + nameOfB + " was deleted'), "
               "('getPosition', 'Node " + nameOfB + " was deleted'), ('getChildren', 'Node " + nameOfB + " was deleted'), "
               "('a.connectInput', 'Node " + nameOfB + " was deleted'), ('createDoubleParam', 'Node " + nameOfB + " was deleted'), "
               "('render', 'Node " + nameOfB + " was deleted')]",
               pythonValue("natronTestDeletedRaised") );
    EXPECT_EQ( "[]", pythonValue("natronTestDeletedNotRaised") );
    EXPECT_EQ( "False", pythonValue("natronTestDeletedCanConnect") );
    EXPECT_EQ( "('" + nameOfB + "', 'Label of B', '" + b->getPluginID() + "', 'natronTestPar', 'Par')", pythonValue("natronTestDeletedIdentity") );
    EXPECT_FALSE( b->getKnobByName("natronTestNew") ) << "no parameter is created on a deleted node";
    EXPECT_TRUE( b->isDeleted() ) << "destroy() of a deleted node does nothing";
    EXPECT_FALSE( a->getInput(0) );

    // undo of the group: B is restored intact
    command.redo(); // the first redo does nothing: the edits are made
    ASSERT_TRUE( runPython("natronTestDeletedParamChanges = []\n") );
    command.undo();
    EXPECT_FALSE( b->isDeleted() );
    EXPECT_EQ( std::string::npos, pythonValue("natronTestDeletedParamChanges").find("was deleted") )
        << "a callback run by the undo got the deleted B: " << pythonValue("natronTestDeletedParamChanges");
    EXPECT_EQ( nameOfB, b->getScriptName() );
    EXPECT_EQ( "Label of B", b->getLabel() );
    EXPECT_EQ( a, b->getInput(0) );
    EXPECT_EQ( b, c->getInput(0) );
    EXPECT_FALSE( a->getInput(0) );
    EXPECT_DOUBLE_EQ( 1.5, knob->getValue(0) );
    // and usable from Python again
    ASSERT_TRUE( runPython("natronTestDeletedP.setValue(2.5)\n"
                           "natronTestDeletedDisconnected = natronTestDeletedB.disconnectInput(0)\n") );
    EXPECT_DOUBLE_EQ( 2.5, knob->getValue(0) );
    EXPECT_FALSE( b->getInput(0) );
}

// When a Group loses an input, the node connected to the input that initializeInputs() drops no longer lists the Group
// as an output, in either graph. Here the first GroupInput is deactivated (the Group disconnects its own input, which
// is empty) and the inputs of the Group shrink by one: the last one, where the Dot is, is dropped. Its outputs kept the
// Group.
TEST(NodeInputs, RemovedGroupInputIsNoLongerAnOutput)
{
    NatronTest::NodeScope nodes;
    NodePtr group = nodes.add( NatronTest::createNode( PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone ) );
    ASSERT_TRUE( bool(group) );
    NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
    ASSERT_TRUE( bool(collection) );
    NodePtr input1 = NatronTest::createNode(PLUGINID_NATRON_INPUT, collection);
    NodePtr input2 = NatronTest::createNode(PLUGINID_NATRON_INPUT, collection);
    ASSERT_TRUE( input1 && input2 );
    const int count = group->getNInputs();
    ASSERT_EQ(2, count);
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(x) );
    ASSERT_TRUE( group->connectInput(x, count - 1) );
    ASSERT_EQ( 1u, x->getOutputs().size() );

    input1->deactivate(std::list<NodePtr>(), true, false, true, false);
    ASSERT_EQ( count - 1, group->getNInputs() );
    EXPECT_TRUE( x->getOutputs().empty() ) << "render outputs";
    EXPECT_TRUE( x->getGuiOutputs().empty() ) << "GUI outputs";
    EXPECT_TRUE( group->checkIfConnectingInputIsOk( x.get() ) );
}

// An input changed while its node renders is told to the plug-in when the render ends (Node::dequeueActions()): as an
// input that the user connects (major 2 of the test plug-in then sets centre to 100), unless a node tree creation made
// the change, as an upgrade or a paste does (centre keeps its value). The user's change prevails if both changed the
// input, and a call that is refused, and so changes nothing, doesn't count.
TEST(NodeInputs, ChangeDuringARenderIsToldAsTheUsersOrNot)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    NatronTest::NodeScope nodes;
    const NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    const NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    const NodePtr x = nodes.create(kNatronTestPluginMajors);
    ASSERT_TRUE( a && b && x );
    ASSERT_EQ( 2, x->getMajorVersion() );
    const KnobDoublePtr centre = std::dynamic_pointer_cast<KnobDouble>( x->getKnobByName("centre") );
    ASSERT_TRUE( bool(centre) );

    const auto inNodeTree = [&app](const std::function<void()>& change) {
        const InputsConnectedInNodeTree_RAII inputsConnected( app.get() ); // the end of the creation tells nothing here
        const CreatingNodeTreeFlag_RAII createNodeTree(app);
        change();
    };
    // centre after the end of a render of X during which changes() ran, with A as the input of X before (or none)
    const auto centreAfter = [&](bool connected, const std::function<void()>& changes) {
        x->disconnectInput(0);
        if (connected) {
            EXPECT_TRUE( x->connectInput(a, 0) );
        }
        centre->setValue(7.);
        {
            const RenderingFlagSetter render(x);
            changes();
        }
        x->dequeueActions();

        return centre->getValue();
    };
    const auto replace = [&]() {
        EXPECT_TRUE( x->replaceInput(b, 0) );
    };
    const auto connect = [&]() {
        EXPECT_TRUE( x->connectInput(b, 0) );
    };
    const auto disconnect = [&]() {
        EXPECT_EQ( 0, x->disconnectInput(0) );
    };

    EXPECT_EQ( 100., centreAfter(false, connect) ) << "the user connects B";
    EXPECT_EQ( b, x->getInput(0) );
    EXPECT_EQ( 100., centreAfter(true, replace) ) << "the user replaces A with B";
    EXPECT_EQ( 7., centreAfter(false, [&]() { inNodeTree(connect); }) ) << "a node tree creation connects B";
    EXPECT_EQ( b, x->getInput(0) );
    EXPECT_EQ( 7., centreAfter(true, [&]() { inNodeTree(replace); }) ) << "a node tree creation replaces A with B";

    // both, in either order
    EXPECT_EQ( 100., centreAfter(false, [&]() {
        EXPECT_TRUE( x->connectInput(a, 0) );
        inNodeTree(replace);
    }) ) << "the user, then a node tree creation";
    EXPECT_EQ( b, x->getInput(0) );
    EXPECT_EQ( 100., centreAfter(true, [&]() {
        inNodeTree(disconnect);
        connect();
    }) ) << "a node tree creation, then the user";

    // refused calls after the change of a node tree creation: to an input that is connected, or that isn't
    EXPECT_EQ( 7., centreAfter(true, [&]() {
        inNodeTree(replace);
        EXPECT_FALSE( x->connectInput(a, 0) );
    }) ) << "a connection refused";
    EXPECT_EQ( b, x->getInput(0) );
    EXPECT_EQ( 7., centreAfter(true, [&]() {
        inNodeTree(disconnect);
        EXPECT_EQ( -1, x->disconnectInput(0) );
    }) ) << "a disconnection refused";
    EXPECT_FALSE( x->getInput(0) );
}

// A project saved, nodes copied or a PyPlug exported while a node renders have the connections that the graph shows, not
// those that the render still reads: here X, in a Group, was disconnected from A and connected to B.
TEST(NodeInputs, ConnectionsMadeDuringARenderAreSaved)
{
    NatronTest::NodeScope nodes;
    const NodePtr groupNode = nodes.add( NatronTest::createNode( PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone ) );
    ASSERT_TRUE( bool(groupNode) );
    const NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    const NodePtr a = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
    const NodePtr b = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
    const NodePtr x = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
    ASSERT_TRUE( a && b && x );
    ASSERT_TRUE( x->connectInput(a, 0) );

    std::map<std::string, std::string> saved;
    QString exported;
    {
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->replaceInput(b, 0) );
        ASSERT_EQ( a, x->getInput(0) );
        saved = NodeSerialization(x).getInputs();
        group->exportGroupToPython( QString::fromUtf8("fr.inria.test.DuringARender"), QString::fromUtf8("DuringARender"), QString(),
                                    QString(), QString::fromUtf8("Other"), 1, exported );
    }
    x->dequeueActions();

    ASSERT_EQ( 1u, saved.size() );
    EXPECT_EQ( b->getScriptName_mt_safe(), saved.begin()->second );
    const auto connection = [&x](const NodePtr& input) {
        return QString::fromUtf8( ( x->getScriptName_mt_safe() + ".connectInput(0, group" + input->getScriptName_mt_safe() + ")" ).c_str() );
    };
    EXPECT_TRUE( exported.contains( connection(b) ) ) << exported.toStdString();
    EXPECT_FALSE( exported.contains( connection(a) ) );
}

// The edits of the graph during a render choose, find and replace the inputs that the graph shows; the render keeps
// its own (getPreferredInput()).
TEST(NodeInputs, EditsDuringARenderUseTheInputsOfTheGraph)
{
    NatronTest::NodeScope nodes;
    const NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    const NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    const NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( a && b && x );

    { // A just connected to X, then B inserted between them
        const RenderingFlagSetter render(x);
        ASSERT_TRUE( x->connectInput(a, 0) );
        EXPECT_EQ( -1, x->getPreferredInputForConnection() );
        EXPECT_EQ( -1, x->getPreferredInput() ) << "the render has no input yet";
        EXPECT_EQ( 0, x->inputIndex(a) );
        EXPECT_TRUE( NodeCollection::connectNodes(0, b, x, true) );
        EXPECT_EQ( b, x->getGuiInput(0) );
        EXPECT_EQ( a, b->getGuiInput(0) );
        // and B just connected, disconnected
        EXPECT_TRUE( NodeCollection::disconnectNodes(b, x) );
        EXPECT_FALSE( x->getGuiInput(0) );
    }
    x->dequeueActions();
    b->dequeueActions();
    ASSERT_FALSE( x->getInput(0) );
    b->disconnectInput(0);

    // A just disconnected from X, then B connected
    ASSERT_TRUE( x->connectInput(a, 0) );
    {
        const RenderingFlagSetter render(x);
        ASSERT_EQ( 0, x->disconnectInput(0) );
        EXPECT_EQ( 0, x->getPreferredInputForConnection() );
        EXPECT_EQ( 0, x->getPreferredInput() ) << "the render still reads A";
        EXPECT_EQ( -1, x->inputIndex(a) );
        EXPECT_TRUE( NodeCollection::connectNodes(0, b, x, true) );
        EXPECT_EQ( b, x->getGuiInput(0) );
        EXPECT_FALSE( b->getGuiInput(0) );
    }
    x->dequeueActions();
    EXPECT_EQ( b, x->getInput(0) );
}
