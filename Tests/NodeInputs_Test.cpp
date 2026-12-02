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

#include <list>
#include <vector>

#include <gtest/gtest.h>

#include "Global/PythonUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"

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
