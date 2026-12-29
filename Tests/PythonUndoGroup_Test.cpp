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

// The undo command of a Python undo group (App.undoGroup(), which only the GUI pushes on an undo stack) undoes and
// redoes an expression set in the group without running Python on its holder-less copies of the knob: the copies
// kept the text of the expression ("2 * 3"), which knobHasState() ran as a function, "2 * 3(time, view)", and printed
// a SyntaxWarning and a TypeError "'int' object is not callable" at each undo and redo (#1899).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/PythonUndoGroup.h"
#include "Engine/RotoContext.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

TEST(PythonUndoGroup, ExpressionUndoRunsNoPython)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    // a user parameter, which Python knows (the expression is a function of it)
    const std::string script =
        node->getApp()->getAppIDString() + ".getNode('" + node->getScriptName() + "').createDoubleParam('natronTestPar', 'Par').setValue(1.)\n";
    std::string error, pyOutput;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &pyOutput) ) << error << pyOutput;
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("natronTestPar") );
    ASSERT_TRUE( bool(knob) );

    // what the Python API does in "with app.undoGroup('Expression'): p.setExpression('2 * 3', False)"
    PythonUndoGroupCommand command("Expression");
    command.recordKnob(knob);
    knob->setExpression(0, "2 * 3", false, true);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    ASSERT_DOUBLE_EQ( 6., knob->getValue(0) );

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    command.redo(); // the first redo does nothing: the edits are made
    command.undo();
    const std::string undoneExpression = knob->getExpression(0);
    const double undoneValue = knob->getValue(0);
    command.redo();
    std::string output = testing::internal::GetCapturedStdout();
    output += testing::internal::GetCapturedStderr();

    EXPECT_EQ( std::string(), undoneExpression ) << "undo removes the expression";
    EXPECT_DOUBLE_EQ( 1., undoneValue ) << "undo gives back the value";
    EXPECT_EQ( std::string("2 * 3"), knob->getExpression(0) ) << "redo sets the expression again";
    EXPECT_DOUBLE_EQ( 6., knob->getValue(0) );
    EXPECT_EQ( std::string::npos, output.find("not callable") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Error") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Warning") ) << output;
}

// The reverse: undo of a group that removed an expression sets it back from its own record (the copies of the knob
// have no expressions), and redo removes it again, without Python output either (#1899)
TEST(PythonUndoGroup, ExpressionRemovalUndoRunsNoPython)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    const std::string script =
        node->getApp()->getAppIDString() + ".getNode('" + node->getScriptName() + "').createDoubleParam('natronTestPar', 'Par').setValue(1.)\n";
    std::string error, pyOutput;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &pyOutput) ) << error << pyOutput;
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("natronTestPar") );
    ASSERT_TRUE( bool(knob) );
    knob->setExpression(0, "2 * 3", false, true);
    ASSERT_DOUBLE_EQ( 6., knob->getValue(0) );

    // what "with app.undoGroup('Remove'): p.setExpression('', False)" does
    PythonUndoGroupCommand command("Remove");
    command.recordKnob(knob);
    knob->clearExpression(0, true);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    ASSERT_DOUBLE_EQ( 1., knob->getValue(0) );

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    command.redo(); // the first redo does nothing
    command.undo();
    const std::string undoneExpression = knob->getExpression(0);
    const double undoneValue = knob->getValue(0);
    command.redo();
    std::string output = testing::internal::GetCapturedStdout();
    output += testing::internal::GetCapturedStderr();

    EXPECT_EQ( std::string("2 * 3"), undoneExpression ) << "undo sets the expression back";
    EXPECT_DOUBLE_EQ( 6., undoneValue );
    EXPECT_EQ( std::string(), knob->getExpression(0) ) << "redo removes it again";
    EXPECT_DOUBLE_EQ( 1., knob->getValue(0) );
    EXPECT_EQ( std::string::npos, output.find("not callable") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Error") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Warning") ) << output;
}

// The steps that a callback run by a queued edit makes in its own undo group, while the script's group is set aside,
// are pushed after the script's step (#2550, #2568): S (the script's group), then C, C1, C2 (the callbacks'). Undo
// reverts the callbacks' steps first. Whatever order the script and the callbacks edit an item in, undoing all the
// steps gives back the state before the script's group, and redoing them all the state after the last edit:
// PythonUndoGroupCommand::finish() takes as the state after S the one that undoing the later steps gives (from the
// last to the first, as restoreKnobs() does), and when S first changes an item after a later step did, S takes that
// step's record of it (recordKnob(), recordInputs(), deleteNode() with the later steps; an input record stays in the
// later step, marked taken, which its redo applies, and alone leaves the step empty). The tests drive the commands
// as AppInstance does, and as the undo stack does: a push runs the first redo(), which does nothing.
namespace {
// a user parameter of node, which the Python API would record
KnobDoublePtr
createUserDouble(const NodePtr& node,
                 const std::string& name)
{
    const std::string script = node->getApp()->getAppIDString() + ".getNode('" + node->getScriptName() +
                               "').createDoubleParam('" + name + "', 'Par')\n";
    std::string error, pyOutput;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &pyOutput) )
        << error << pyOutput;

    return std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(name) );
}

typedef std::shared_ptr<PythonUndoGroupCommand> CommandPtr;

// what the undo stack does when it pushes the steps, in order
void
push(const PythonUndoGroupCommands& steps)
{
    for (const CommandPtr& step : steps) {
        step->redo();
    }
}

// how many times node lists output in its outputs: once per input of output connected to it, none if output is
// deleted (Node::deactivate() takes it out of the outputs of its inputs)
int
countOutput(const NodePtr& node,
            const NodePtr& output)
{
    NodesWList outputs;
    node->getOutputs_mt_safe(outputs);

    return (int)std::count_if( outputs.begin(), outputs.end(),
                               [&output](const NodeWPtr& o) { return o.lock() == output; } );
}
}

// S: K 0 -> 1, then C: K 1 -> 2. Undo C gives the script's 1, undo S the 0 before the group.
TEST(PythonUndoGroup, LaterStepAfterScriptKnob)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    KnobDoublePtr k = createUserDouble(node, "natronTestK");
    ASSERT_TRUE( bool(k) );
    k->setValue(0.);
    CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
    CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
    PythonUndoGroupCommands later;

    s->recordKnob(k, later);
    k->setValue(1.);
    c->recordKnob(k);
    k->setValue(2.);
    c->finish();
    later.push_back(c);
    s->finish(later);
    push( {s, c} );

    c->undo();
    EXPECT_DOUBLE_EQ( 1., k->getValue() ) << "undo of the callback's step";
    s->undo();
    EXPECT_DOUBLE_EQ( 0., k->getValue() ) << "undo of both: as before the script's group";
    s->redo();
    EXPECT_DOUBLE_EQ( 1., k->getValue() ) << "redo of the script's step";
    c->redo();
    EXPECT_DOUBLE_EQ( 2., k->getValue() ) << "redo of both";
}

// The reverse: C: K 0 -> 2, then S: K 2 -> 3. S takes C's record: undo C leaves K, undo S gives 0.
TEST(PythonUndoGroup, LaterStepBeforeScriptKnob)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    KnobDoublePtr k = createUserDouble(node, "natronTestK");
    ASSERT_TRUE( bool(k) );
    k->setValue(0.);
    CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
    CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
    PythonUndoGroupCommands later;

    c->recordKnob(k);
    k->setValue(2.);
    c->finish();
    later.push_back(c);
    s->recordKnob(k, later);
    k->setValue(3.);
    s->finish(later);
    push( {s, c} );

    c->undo();
    EXPECT_DOUBLE_EQ( 3., k->getValue() ) << "undo of the callback's step: the script's change stays";
    s->undo();
    EXPECT_DOUBLE_EQ( 0., k->getValue() ) << "undo of both: as before the script's group";
    s->redo();
    EXPECT_DOUBLE_EQ( 3., k->getValue() ) << "redo of the script's step";
    c->redo();
    EXPECT_DOUBLE_EQ( 3., k->getValue() ) << "redo of both";
}

// S: K 0 -> 1, C: 1 -> 2, then K is changed outside the groups (3): undo C keeps 3 (changed since), and S, whose
// state after is then 3, gives 0.
TEST(PythonUndoGroup, LaterStepChangedSinceKnob)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    KnobDoublePtr k = createUserDouble(node, "natronTestK");
    ASSERT_TRUE( bool(k) );
    k->setValue(0.);
    CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
    CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
    PythonUndoGroupCommands later;

    s->recordKnob(k, later);
    k->setValue(1.);
    c->recordKnob(k);
    k->setValue(2.);
    c->finish();
    later.push_back(c);
    k->setValue(3.); // not recorded
    s->finish(later);
    push( {s, c} );

    c->undo();
    EXPECT_DOUBLE_EQ( 3., k->getValue() ) << "undo of the callback's step keeps the change made since";
    s->undo();
    EXPECT_DOUBLE_EQ( 0., k->getValue() ) << "undo of both: as before the script's group";
    s->redo();
    c->redo();
    EXPECT_DOUBLE_EQ( 3., k->getValue() ) << "redo of both";
}

// Two callbacks: S: K 0 -> 1, C1: 1 -> 2, S: 2 -> 5, C2: 5 -> 6 (S takes C1's record), and S: K 0 -> 1, C1: 1 -> 2,
// a change outside the groups (3), C2: 3 -> 4 (the state after S is 3: undo C2 gives 3, undo C1 keeps it).
TEST(PythonUndoGroup, TwoLaterStepsKnob)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    KnobDoublePtr k = createUserDouble(node, "natronTestK");
    ASSERT_TRUE( bool(k) );
    for (int unrecorded = 0; unrecorded < 2; ++unrecorded) {
        SCOPED_TRACE(unrecorded ? "a change outside the groups between the callbacks" : "the script between them");
        k->setValue(0.);
        CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
        CommandPtr c1 = std::make_shared<PythonUndoGroupCommand>("C1");
        CommandPtr c2 = std::make_shared<PythonUndoGroupCommand>("C2");
        PythonUndoGroupCommands later;

        s->recordKnob(k, later);
        k->setValue(1.);
        c1->recordKnob(k);
        k->setValue(2.);
        c1->finish();
        later.push_back(c1);
        if (unrecorded) {
            k->setValue(3.);
        } else {
            s->recordKnob(k, later);
            k->setValue(5.);
        }
        c2->recordKnob(k);
        k->setValue(unrecorded ? 4. : 6.);
        c2->finish();
        later.push_back(c2);
        s->finish(later);
        push( {s, c1, c2} );

        c2->undo();
        c1->undo();
        EXPECT_DOUBLE_EQ( unrecorded ? 3. : 5., k->getValue() ) << "undo of the callbacks' steps";
        s->undo();
        EXPECT_DOUBLE_EQ( 0., k->getValue() ) << "undo of all: as before the script's group";
        s->redo();
        c1->redo();
        c2->redo();
        EXPECT_DOUBLE_EQ( unrecorded ? 4. : 6., k->getValue() ) << "redo of all";
    }
}

// The inputs, in both orders: S connects A, C replaces it with B; then C connects A, S replaces it with B.
TEST(PythonUndoGroup, LaterStepInputs)
{
    NatronTest::NodeScope nodes;
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(x && a && b);
    for (int callbackFirst = 0; callbackFirst < 2; ++callbackFirst) {
        SCOPED_TRACE(callbackFirst ? "the callback first" : "the script first");
        x->disconnectInput(0);
        ASSERT_FALSE( x->getInput(0) );
        CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
        CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
        PythonUndoGroupCommands later;
        CommandPtr first = callbackFirst ? c : s;
        CommandPtr second = callbackFirst ? s : c;

        first->recordInputs(x);
        x->connectInput(a, 0);
        if (callbackFirst) {
            c->finish();
            later.push_back(c);
        }
        second->recordInputs(x, later);
        x->replaceInput(b, 0);
        if (!callbackFirst) {
            c->finish();
            later.push_back(c);
        }
        s->finish(later);
        // the callback first: its only record is taken, so its step is empty and AppInstance does not push it
        EXPECT_EQ( bool(callbackFirst), c->isEmpty() );
        push( {s, c} );

        c->undo();
        EXPECT_EQ( (callbackFirst ? b : a).get(), x->getInput(0).get() ) << "undo of the callback's step";
        s->undo();
        EXPECT_FALSE( x->getInput(0) ) << "undo of both: as before the script's group";
        s->redo();
        EXPECT_EQ( (callbackFirst ? b : a).get(), x->getInput(0).get() ) << "redo of the script's step";
        c->redo();
        EXPECT_EQ( b.get(), x->getInput(0).get() ) << "redo of both";
    }
}

// #2551: undo and redo of a group restore only the inputs that the group changed, and keep an input changed since, as
// they keep a knob changed since (restoreKnobs()). They set every input of the node back to its value from before
// the group (undo) or after it (redo), which reverted a connection made outside the group: on another input of the
// node, after the group ("after"), or while it was open, as a queued edit of a *Later() function makes it
// ("queued"), and on the input that the group changed, after it ("changed since"). The group connects input 0 of a
// Merge X to A; the other connection is made to input 1 (B), or to input 0 (C) for "changed since". "later step":
// a callback's step C connects input 1 to B, then the script's S connects input 0 to A; S takes C's record, and
// undoing both still gives back the state before both (S restores the inputs that C changed too).
TEST(PythonUndoGroup, UndoRestoresOnlyTheInputsTheGroupChanged)
{
    NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    NodePtr x = nodes.create(PLUGINID_OFX_MERGE);
    NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr c = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(x && a && b && c);
    ASSERT_GE(x->getNInputs(), 2);
    const auto disconnectAll = [&]() {
        x->disconnectInput(0);
        x->disconnectInput(1);
        ASSERT_FALSE( x->getInput(0) || x->getInput(1) );
    };
    const auto expectInputs = [&](const NodePtr & in0, const NodePtr & in1, const char* when) {
        EXPECT_EQ( in0.get(), x->getInput(0).get() ) << "input 0, " << when;
        EXPECT_EQ( in1.get(), x->getInput(1).get() ) << "input 1, " << when;
    };

    for (const char * when : { "after", "queued" }) {
        SCOPED_TRACE(when);
        disconnectAll();
        CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
        s->recordInputs(x, PythonUndoGroupCommands(), 0);
        x->connectInput(a, 0);
        const bool queued = std::string(when) == "queued";
        if (queued) {
            x->connectInput(b, 1); // not recorded: a queued edit while the group is open
        }
        s->finish();
        push( {s} );
        if (!queued) {
            x->connectInput(b, 1); // outside any group
        }
        s->undo();
        expectInputs(NodePtr(), b, "the undo");
        s->redo();
        expectInputs(a, b, "the redo");
    }

    {
        SCOPED_TRACE("changed since");
        disconnectAll();
        CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
        s->recordInputs(x, PythonUndoGroupCommands(), 0);
        x->connectInput(a, 0);
        s->finish();
        push( {s} );
        x->replaceInput(c, 0); // outside any group
        s->undo();
        expectInputs(c, NodePtr(), "the undo");
        s->redo();
        expectInputs(c, NodePtr(), "the redo");
    }

    {
        SCOPED_TRACE("later step");
        disconnectAll();
        CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
        CommandPtr cb = std::make_shared<PythonUndoGroupCommand>("C");
        cb->recordInputs(x, PythonUndoGroupCommands(), 1);
        x->connectInput(b, 1);
        cb->finish();
        const PythonUndoGroupCommands later = { cb };
        s->recordInputs(x, later, 0);
        x->connectInput(a, 0);
        s->finish(later);
        EXPECT_TRUE( cb->isEmpty() ) << "its only record is taken";
        push( {s, cb} );
        cb->undo();
        s->undo();
        expectInputs(NodePtr(), NodePtr(), "the undo of both");
        s->redo();
        cb->redo();
        expectInputs(a, b, "the redo of both");
    }
}

// A node created then deleted, in both orders: S creates it and C deletes it, then C creates it and S deletes it
// (S takes C's record). After undoing both, and after redoing both, the node is not there; it is freed once, when the
// commands go, in both states (the commands destroy what the current state does not have).
TEST(PythonUndoGroup, LaterStepNodeCreatedThenDeleted)
{
    for (int callbackFirst = 0; callbackFirst < 2; ++callbackFirst) {
        for (int undoneAtEnd = 0; undoneAtEnd < 2; ++undoneAtEnd) {
            SCOPED_TRACE(callbackFirst ? "the callback creates it" : "the script creates it");
            SCOPED_TRACE(undoneAtEnd ? "freed undone" : "freed done");
            NodeWPtr freed;
            {
                NodePtr n = NatronTest::createNode(PLUGINID_NATRON_DOT); // freed by the commands
                ASSERT_TRUE( bool(n) );
                freed = n;
                CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
                CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
                PythonUndoGroupCommands later;

                (callbackFirst ? c : s)->recordNodeCreated(n);
                if (callbackFirst) {
                    c->finish();
                    later.push_back(c);
                    s->deleteNode(n, false, later);
                } else {
                    c->deleteNode(n, false);
                    c->finish();
                    later.push_back(c);
                }
                ASSERT_FALSE( n->isActivated() );
                s->finish(later);
                push( {s, c} );

                c->undo();
                EXPECT_EQ( !callbackFirst, n->isActivated() ) << "undo of the callback's step";
                s->undo();
                EXPECT_FALSE( n->isActivated() ) << "undo of both: not there before the script's group";
                s->redo();
                EXPECT_EQ( !callbackFirst, n->isActivated() ) << "redo of the script's step";
                c->redo();
                EXPECT_FALSE( n->isActivated() ) << "redo of both";
                if (undoneAtEnd) {
                    c->undo();
                    s->undo();
                }
            }
            EXPECT_TRUE( freed.expired() ) << "the commands free the node";
        }
    }
}

// The connections that a deletion changes compose too (S records them): C creates M and connects X to M, then S
// deletes M (redo of both leaves X unconnected); C creates M and connects it to Y, then S deletes M (Y does not list
// the deleted M in its outputs); X is connected to N before the group, C deletes N, then S connects X to D (undo of
// both connects X to N again; undoing only C and redoing it gives back X -> D).
TEST(PythonUndoGroup, LaterStepDeletionInputs)
{
    NatronTest::NodeScope nodes;
    NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr d = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(x && d);
    {
        SCOPED_TRACE("the callback creates and connects the node, the script deletes it");
        NodeWPtr freed;
        {
            NodePtr m = NatronTest::createNode(PLUGINID_NATRON_DOT); // freed by the commands
            ASSERT_TRUE( bool(m) );
            freed = m;
            CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
            CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
            PythonUndoGroupCommands later;
            c->recordNodeCreated(m);
            c->recordInputs(x);
            x->connectInput(m, 0);
            c->finish();
            later.push_back(c);
            s->deleteNode(m, false, later);
            s->finish(later);
            push( {s, c} );
            ASSERT_FALSE( x->getInput(0) );

            c->undo();
            s->undo();
            EXPECT_FALSE( x->getInput(0) ) << "undo of both";
            EXPECT_FALSE( m->isActivated() );
            s->redo();
            c->redo();
            EXPECT_EQ( nullptr, x->getInput(0).get() ) << "redo of both: X is not connected to the deleted node";
            EXPECT_FALSE( m->isActivated() );
        }
        EXPECT_TRUE( freed.expired() ) << "the commands free the node";
    }
    {
        SCOPED_TRACE("the callback creates the node and connects it to Y, the script deletes it");
        NodeWPtr freed;
        {
            NodePtr m = NatronTest::createNode(PLUGINID_NATRON_DOT); // freed by the commands
            ASSERT_TRUE( bool(m) );
            freed = m;
            CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
            CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
            PythonUndoGroupCommands later;
            c->recordNodeCreated(m);
            c->recordInputs(m);
            ASSERT_TRUE( m->connectInput(d, 0) );
            c->finish();
            later.push_back(c);
            s->deleteNode(m, false, later);
            s->finish(later);
            push( {s, c} );
            ASSERT_EQ( 0, countOutput(d, m) );

            for (int cycle = 0; cycle < 2; ++cycle) {
                SCOPED_TRACE(cycle);
                c->undo();
                s->undo();
                EXPECT_FALSE( m->isActivated() ) << "undo of both";
                EXPECT_EQ( 0, countOutput(d, m) ) << "undo of both: Y does not list the node";
                s->redo();
                c->redo();
                EXPECT_FALSE( m->isActivated() ) << "redo of both";
                EXPECT_EQ( 0, countOutput(d, m) ) << "redo of both: Y does not list the deleted node";
            }
        }
        EXPECT_TRUE( freed.expired() ) << "the commands free the node";
    }
    {
        SCOPED_TRACE("the callback deletes a connected node, the script connects another one");
        NodeWPtr freed;
        {
            NodePtr n = NatronTest::createNode(PLUGINID_NATRON_DOT); // freed by the commands (deleted at the end)
            ASSERT_TRUE( bool(n) );
            freed = n;
            x->disconnectInput(0);
            ASSERT_TRUE( x->connectInput(n, 0) );
            CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
            CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
            PythonUndoGroupCommands later;
            c->deleteNode(n, false);
            c->finish();
            later.push_back(c);
            ASSERT_FALSE( x->getInput(0) );
            s->recordInputs(x, later);
            ASSERT_TRUE( x->connectInput(d, 0) );
            s->finish(later);
            push( {s, c} );

            c->undo();
            EXPECT_TRUE( n->isActivated() ) << "undo of the callback's step";
            c->redo();
            EXPECT_EQ( d.get(), x->getInput(0).get() )
                << "undo then redo of the callback's step: X -> D, as after both";
            EXPECT_FALSE( n->isActivated() );
            EXPECT_EQ( 0, countOutput(n, x) );
            c->undo();
            s->undo();
            EXPECT_EQ( n.get(), x->getInput(0).get() )
                << "undo of both: X is connected to N, as before the script's group";
            EXPECT_TRUE( n->isActivated() );
            EXPECT_EQ( 1, countOutput(n, x) ) << "undo of both: N lists X once";
            EXPECT_EQ( 0, countOutput(d, x) );
            s->redo();
            c->redo();
            EXPECT_EQ( d.get(), x->getInput(0).get() ) << "redo of both: X is connected to D";
            EXPECT_FALSE( n->isActivated() );
            EXPECT_EQ( 1, countOutput(d, x) ) << "redo of both: D lists X once";
        }
        EXPECT_TRUE( freed.expired() ) << "the commands free the node";
    }
}

// Undoing a group that deletes nodes lists each node once in the outputs of its inputs, and redoing it lists the
// deleted nodes in none (#2552; already wrong on RB-2.6 for a group that changes a node's input, then deletes it,
// which recording the connections that a deletion changes, #2550, made common). Undo restored the inputs of a node
// while it was still deleted, and Node::connectInput() / replaceInput() then added it to its input's outputs, which
// activate() did once more. Cases: one group deletes N, then its output X (upstream first, as
// `for n in group.getChildren(): n.destroy()` may), with and without autoReconnect (Y -> N -> X); a group that
// changes the input of a node, then deletes it; a group that deletes a node inside a Group, then the Group (the
// Group's deactivate() deactivates the nodes in it).
TEST(PythonUndoGroup, DeletionUndoListsOutputsOnce)
{
    for (int autoReconnect = 0; autoReconnect < 2; ++autoReconnect) {
        SCOPED_TRACE(autoReconnect ? "deletion with autoReconnect" : "deletion");
        NatronTest::NodeScope nodes;
        NodePtr y = nodes.create(PLUGINID_NATRON_DOT);
        NodePtr n = nodes.create(PLUGINID_NATRON_DOT);
        NodePtr x = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE(y && n && x);
        ASSERT_TRUE( n->connectInput(y, 0) );
        ASSERT_TRUE( x->connectInput(n, 0) );
        PythonUndoGroupCommand s("S");
        s.deleteNode(n, autoReconnect);
        s.deleteNode(x, false);
        s.finish();
        s.redo(); // the push
        for (int cycle = 0; cycle < 3; ++cycle) {
            SCOPED_TRACE(cycle);
            s.undo();
            EXPECT_TRUE( n->isActivated() && x->isActivated() );
            EXPECT_EQ( n.get(), x->getInput(0).get() );
            EXPECT_EQ( 1, countOutput(n, x) ) << "undo: N lists X once";
            EXPECT_EQ( 0, countOutput(y, x) );
            EXPECT_EQ( 1, countOutput(y, n) );
            s.redo();
            EXPECT_EQ( 0, countOutput(n, x) ) << "redo: N lists X no more";
            EXPECT_EQ( 0, countOutput(y, x) );
            EXPECT_EQ( 0, countOutput(y, n) );
        }
        s.undo(); // the nodes are destroyed by the scope, X first (deleting N then reads X)
    }
    {
        SCOPED_TRACE("input changed, then the node deleted");
        NatronTest::NodeScope nodes;
        NodePtr a = nodes.create(PLUGINID_NATRON_DOT);
        NodePtr b = nodes.create(PLUGINID_NATRON_DOT);
        NodePtr n = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE(a && b && n);
        ASSERT_TRUE( n->connectInput(a, 0) );
        PythonUndoGroupCommand s("S");
        s.recordInputs(n);
        ASSERT_TRUE( n->replaceInput(b, 0) );
        s.deleteNode(n, false);
        s.finish();
        s.redo();
        for (int cycle = 0; cycle < 2; ++cycle) {
            SCOPED_TRACE(cycle);
            s.undo();
            EXPECT_EQ( a.get(), n->getInput(0).get() );
            EXPECT_EQ( 1, countOutput(a, n) ) << "undo: A lists N once";
            EXPECT_EQ( 0, countOutput(b, n) ) << "undo: B does not list N";
            s.redo();
            EXPECT_EQ( 0, countOutput(a, n) );
            EXPECT_EQ( 0, countOutput(b, n) ) << "redo: the deleted N is in no outputs";
        }
        s.undo();
    }
    for (int undoneAtEnd = 0; undoneAtEnd < 2; ++undoneAtEnd) {
        SCOPED_TRACE("a node inside a Group deleted, then the Group");
        SCOPED_TRACE(undoneAtEnd ? "undone at the end" : "done at the end");
        NatronTest::NodeScope nodes;
        NodePtr o = nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(o) );
        NodeWPtr freedGroup, freedI, freedJ;
        {
            NodePtr g = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(),
                                               NatronTest::GroupInitialNodes::eNone); // freed by the commands
            ASSERT_TRUE( bool(g) );
            NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( g->getEffectInstance() );
            ASSERT_TRUE( bool(group) );
            NodePtr i = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
            NodePtr j = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
            ASSERT_TRUE(i && j);
            freedGroup = g;
            freedI = i;
            freedJ = j;
            ASSERT_TRUE( i->connectInput(o, 0) ); // O -> I -> J
            ASSERT_TRUE( j->connectInput(i, 0) );
            PythonUndoGroupCommand s("S");
            s.deleteNode(i, false);
            s.deleteNode(g, false);
            s.finish();
            s.redo();
            for (int cycle = 0; cycle < 3; ++cycle) {
                SCOPED_TRACE(cycle);
                s.undo();
                EXPECT_TRUE( g->isActivated() && i->isActivated() && j->isActivated() );
                EXPECT_EQ( o.get(), i->getInput(0).get() );
                EXPECT_EQ( i.get(), j->getInput(0).get() );
                EXPECT_EQ( 1, countOutput(o, i) ) << "undo: O lists I once";
                EXPECT_EQ( 1, countOutput(i, j) ) << "undo: I lists J once";
                s.redo();
                EXPECT_FALSE( g->isActivated() || i->isActivated() || j->isActivated() );
                EXPECT_EQ( 0, countOutput(o, i) ) << "redo: O does not list the deleted I";
                EXPECT_EQ( 0, countOutput(i, j) ) << "redo: I does not list the deleted J";
            }
            if (undoneAtEnd) {
                s.undo();
                g->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/); // the project would
            }
        }
        EXPECT_TRUE( freedGroup.expired() ) << "the Group is freed";
        EXPECT_TRUE( freedI.expired() && freedJ.expired() ) << "and the nodes in it";
    }
}

// The nodes inside a deleted Group: C creates a node in a Group, then S deletes the Group (undo of both: the node is
// not there; the Group is); C creates a Group and a node in it, then S deletes the Group (redo of both: neither is).
// The commands free both, whether they end done or undone.
TEST(PythonUndoGroup, LaterStepNodeInDeletedGroup)
{
    for (int callbackCreatesGroup = 0; callbackCreatesGroup < 2; ++callbackCreatesGroup) {
        for (int undoneAtEnd = 0; undoneAtEnd < 2; ++undoneAtEnd) {
            SCOPED_TRACE(callbackCreatesGroup ? "the callback creates the Group" : "the Group was there");
            SCOPED_TRACE(undoneAtEnd ? "undone at the end" : "done at the end");
            NodeWPtr freedGroup, freedInner;
            {
                NodePtr g = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(),
                                                   NatronTest::GroupInitialNodes::eNone); // freed by the commands
                ASSERT_TRUE( bool(g) );
                NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( g->getEffectInstance() );
                ASSERT_TRUE( bool(group) );
                NodePtr inner = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
                ASSERT_TRUE( bool(inner) );
                freedGroup = g;
                freedInner = inner;
                CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
                CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
                PythonUndoGroupCommands later;
                if (callbackCreatesGroup) {
                    c->recordNodeCreated(g);
                }
                c->recordNodeCreated(inner);
                c->finish();
                later.push_back(c);
                s->deleteNode(g, false, later);
                s->finish(later);
                push( {s, c} );
                ASSERT_FALSE( g->isActivated() );
                ASSERT_FALSE( inner->isActivated() );

                c->undo();
                s->undo();
                EXPECT_EQ( !callbackCreatesGroup, g->isActivated() ) << "undo of both: the Group as before";
                EXPECT_FALSE( inner->isActivated() ) << "undo of both: the callback's node is not there";
                s->redo();
                c->redo();
                EXPECT_FALSE( g->isActivated() ) << "redo of both: the Group is deleted";
                EXPECT_FALSE( inner->isActivated() ) << "redo of both: the node in it too";
                if (undoneAtEnd) {
                    c->undo();
                    s->undo();
                }
            }
            if (!callbackCreatesGroup && undoneAtEnd) {
                // the Group is there again, with its node: the commands free neither (the project would)
                NodePtr g = freedGroup.lock();
                ASSERT_TRUE( bool(g) );
                EXPECT_TRUE( g->isActivated() );
                EXPECT_TRUE( freedInner.expired() ) << "the commands free the callback's node";
                g->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
                g.reset();
            }
            EXPECT_TRUE( freedGroup.expired() ) << "the commands free the Group";
            EXPECT_TRUE( freedInner.expired() ) << "and the node in it";
        }
    }
}

// C connects a node I inside Group G to an outside node O, then S deletes G: the redo of both restores I's input while
// I is deleted, and O does not list the deleted I in its outputs, as after the script (Node::connectInput() and
// replaceInput() leave a node out of the graph out of the outputs of its inputs).
TEST(PythonUndoGroup, LaterStepInnerInputsInDeletedGroup)
{
    NatronTest::NodeScope nodes;
    NodePtr o = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr g = nodes.create(PLUGINID_NATRON_GROUP);
    ASSERT_TRUE(o && g);
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( g->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr inner = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
    ASSERT_TRUE( bool(inner) );
    CommandPtr s = std::make_shared<PythonUndoGroupCommand>("S");
    CommandPtr c = std::make_shared<PythonUndoGroupCommand>("C");
    PythonUndoGroupCommands later;
    c->recordInputs(inner);
    ASSERT_TRUE( inner->connectInput(o, 0) );
    c->finish();
    later.push_back(c);
    s->deleteNode(g, false, later);
    s->finish(later);
    push( {s, c} );
    ASSERT_EQ( 0, countOutput(o, inner) ) << "after the script: the deleted I is in no outputs";
    for (int cycle = 0; cycle < 2; ++cycle) {
        SCOPED_TRACE(cycle);
        c->undo();
        s->undo();
        EXPECT_TRUE( inner->isActivated() );
        EXPECT_EQ( nullptr, inner->getInput(0).get() ) << "undo of both: I is not connected";
        EXPECT_EQ( 0, countOutput(o, inner) ) << "undo of both";
        s->redo();
        c->redo();
        EXPECT_FALSE( inner->isActivated() );
        EXPECT_EQ( o.get(), inner->getInput(0).get() ) << "redo of both: I keeps its input, as after the script";
        EXPECT_EQ( 0, countOutput(o, inner) ) << "redo of both: as after the script";
    }
    c->undo();
    s->undo();
}

// #2533: the links of the parameters of selected Roto shapes to the node's (RotoContext::selectInternal()) are the
// selection's: an undo group doesn't record or restore them. Shapes A and B selected, A's opacity set to 0.25 in a
// group (A then keeps its own value), the selection cleared, then Undo: A gets its former opacity back, without
// following the node's Opacity, which it did; Redo gives it 0.25 again (it got the node's value).
TEST(PythonUndoGroup, RotoSelectionLinksAreNotRestored)
{
    NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( roto && roto->getRotoContext() );
    const RotoContextPtr context = roto->getRotoContext();
    BezierPtr a = context->makeBezier(10., 10., kRotoBezierBaseName, 1., false);
    BezierPtr b = context->makeBezier(20., 20., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE(a && b);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    context->select(a, RotoItem::eSelectionReasonOther);
    context->select(b, RotoItem::eSelectionReasonOther);
    const KnobIPtr opacity = a->getOpacityKnob();
    const KnobIPtr nodeOpacity = roto->getKnobByName( opacity->getName() );
    ASSERT_TRUE( bool(nodeOpacity) );
    ASSERT_EQ( nodeOpacity, opacity->getMaster(0).second ) << "A follows the node's Opacity";

    PythonUndoGroupCommand command("set A");
    command.recordKnob(opacity);
    a->getOpacityKnob()->setValue(0.25, ViewSpec::current(), 0);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    ASSERT_DOUBLE_EQ( 0.25, a->getOpacity(1.) );
    context->clearSelection(RotoItem::eSelectionReasonOther);

    command.redo(); // the first redo does nothing: the edits are made
    command.undo();
    EXPECT_FALSE( opacity->isSlave(0) ) << "A doesn't follow the node's Opacity, not selected";
    EXPECT_DOUBLE_EQ( 1., a->getOpacity(1.) );
    command.redo();
    EXPECT_FALSE( opacity->isSlave(0) );
    EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(1.) );
}

// #2533: a script that sets a parameter of a Roto node in an undo group sets it on every selected shape, also on
// those that kept their own value; the undo of the group gives each its own value back. A and B have opacities 0.3
// and 0.7, the node's Opacity is set to 0.6 in a group, Undo: 0.3 and 0.7; Redo: 0.6 for both.
TEST(PythonUndoGroup, RotoNodeEditUndoGivesTheShapesTheirOwnValues)
{
    NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( roto && roto->getRotoContext() );
    const RotoContextPtr context = roto->getRotoContext();
    BezierPtr a = context->makeBezier(10., 10., kRotoBezierBaseName, 1., false);
    BezierPtr b = context->makeBezier(20., 20., kRotoBezierBaseName, 1., false);
    ASSERT_TRUE(a && b);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    a->getOpacityKnob()->setValue(0.3);
    b->getOpacityKnob()->setValue(0.7);
    context->select(a, RotoItem::eSelectionReasonOther);
    context->select(b, RotoItem::eSelectionReasonOther);
    const KnobDoublePtr nodeOpacity = std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName( a->getOpacityKnob()->getName() ) );
    ASSERT_TRUE( bool(nodeOpacity) );

    PythonUndoGroupCommand command("set the node's Opacity");
    command.recordKnob(nodeOpacity);
    nodeOpacity->setValue(0.6, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    ASSERT_DOUBLE_EQ( 0.6, a->getOpacity(1.) );
    ASSERT_DOUBLE_EQ( 0.6, b->getOpacity(1.) );

    command.redo(); // the first redo does nothing: the edits are made
    command.undo();
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(1.) ) << "after the undo";
    EXPECT_DOUBLE_EQ( 0.7, b->getOpacity(1.) ) << "after the undo";
    command.redo();
    EXPECT_DOUBLE_EQ( 0.6, a->getOpacity(1.) ) << "after the redo";
    EXPECT_DOUBLE_EQ( 0.6, b->getOpacity(1.) ) << "after the redo";
}

// The undo of a group that set a menu that was never set gives back a menu that was never set: the copy of the knob
// that the group records got the option that the menu showed, which the undo made its active entry. A layer menu whose
// first option is "none" until its inputs are connected (the test plug-in's firstLayer, as Shuffle's output layer was)
// then kept "none" as a missing option once its inputs were connected, which the project files save as a chosen
// option (#2744, as #2729).
TEST(PythonUndoGroup, UndoGivesBackAMenuThatWasNeverSet)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE(node && generator);
    KnobChoicePtr layer = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("firstLayer") );
    ASSERT_TRUE( bool(layer) );
    ASSERT_EQ( std::string("none"), layer->getEntryID_mt_safe(0) ); // the options without the inputs
    ASSERT_GE( layer->getNumEntries(), 2 );
    ASSERT_EQ( std::string(), layer->getActiveEntryIfSet().id ); // never set

    // what "with app.undoGroup('Layer'): p.setValue(1)" does
    PythonUndoGroupCommand command("Layer");
    command.recordKnob(layer);
    layer->setValue(1);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    EXPECT_EQ( layer->getEntryID_mt_safe(1), layer->getActiveEntryIfSet().id );

    command.redo(); // the first redo does nothing
    command.undo();
    EXPECT_EQ( 0, layer->getValue() );
    EXPECT_EQ( std::string(), layer->getActiveEntryIfSet().id ) << "the undo gives back a menu that was never set";
    command.redo();
    EXPECT_EQ( layer->getEntryID_mt_safe(1), layer->getActiveEntryIfSet().id ) << "the redo sets it again";
    command.undo();

    for (int i = 0; i < node->getNInputs(); ++i) {
        ASSERT_TRUE( node->connectInput(generator, i) );
    }
    ASSERT_EQ( std::string("x"), layer->getEntryID_mt_safe(0) );
    EXPECT_EQ( std::string(), layer->getPendingOptionID() );
    EXPECT_EQ( std::string("x"), layer->getActiveEntry().id );
}
