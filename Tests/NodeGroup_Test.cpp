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

// Regression tests for deadlocks between the main thread and render threads in groups (related to
// https://github.com/NatronGitHub/Natron/issues/814, "Application freeze when copying a node with enabled
// postage stamp").
//
// A render thread pulling an image through a GroupInput goes from the node connected to the GroupInput
// (Node::getInput(), which held that node's inputsMutex while applying the group redirections) to
// NodeGroup::getRealInputForInput() (which held the group's nodesLock while calling Node::getInput() on the
// group node, which takes the group node's inputsMutex). The main thread took the same locks in the other order:
// - Node::initializeInputs() held the group node's inputsMutex while calling NodeGroup::isInputMask(), which
//   takes nodesLock;
// - NodeGroup::notifyNodeDeactivated() (deleting or deactivating a GroupInput) held nodesLock while
//   disconnecting the group input, which recomputes the hash of the nodes connected to the GroupInputs and
//   takes their inputsMutex.
// Each thread then waited for a lock held by the other one, freezing the GUI.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <functional>
#include <limits>
#include <list>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/GroupInput.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoLayer.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// the tests make the Input nodes of their groups
const NatronTest::GroupInitialNodes kNoInitialNodes = NatronTest::GroupInitialNodes::eNone;

using NatronTest::Watchdog;

// Calls f() in a loop on another thread, as a render thread does, until destroyed (also when the test exits early).
class RenderThreadLoop
{
    std::atomic<bool> _stop;
    std::thread _thread;

public:
    explicit RenderThreadLoop(const std::function<void()>& f)
        : _stop(false)
    {
        _thread = std::thread([this, f]() {
            while (!_stop) {
                f();
            }
        });
    }

    ~RenderThreadLoop()
    {
        _stop = true;
        if ( _thread.joinable() ) {
            _thread.join();
        }
    }
};
} // anonymous namespace

TEST(NodeGroup, InitializeInputsDoesNotDeadlockWithRenderThread)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr inputNode = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
    ASSERT_TRUE( bool(inputNode) );
    ASSERT_EQ(1, groupNode->getNInputs());

    {
        Watchdog watchdog("NodeGroup.InitializeInputsDoesNotDeadlockWithRenderThread");
        // What a render thread does when it pulls an image through the GroupInput.
        RenderThreadLoop renderThread([&group, &inputNode]() {
            (void)group->getRealInputForInput(false, inputNode);
        });

        // What the main thread does when a GroupInput's mask/optional state or name changes.
        for (int i = 0; i < 20000; ++i) {
            groupNode->initializeInputs();
        }
    }

    EXPECT_EQ(1, groupNode->getNInputs());

    groupNode->destroyNode(true, false);
}

TEST(NodeGroup, DeactivateGroupInputDoesNotDeadlockWithRenderThread)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    // source -> [ group: inputA, inputB -> dot ]
    NodePtr source = NatronTest::createNode(PLUGINID_NATRON_DOT, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(source) );
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr inputA = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
    ASSERT_TRUE( bool(inputA) );
    NodePtr inputB = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
    ASSERT_TRUE( bool(inputB) );
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, group, kNoInitialNodes);
    ASSERT_TRUE( bool(dot) );
    ASSERT_TRUE( dot->connectInput(inputB, 0) );
    ASSERT_EQ(2, groupNode->getNInputs());

    // Connects the source to every input of the group, so that deactivating a GroupInput disconnects
    // the corresponding input of the group.
    const auto connectGroupInputs = [&groupNode, &source]() {
        for (int i = 0; i < groupNode->getNInputs(); ++i) {
            if ( !groupNode->getRealInput(i) ) {
                groupNode->connectInput(source, i);
            }
        }
    };
    connectGroupInputs();
    ASSERT_EQ( source, dot->getInput(0) ); // through inputB and the group

    std::atomic<bool> unexpectedInput(false);
    {
        Watchdog watchdog("NodeGroup.DeactivateGroupInputDoesNotDeadlockWithRenderThread");
        // What a render thread does when it pulls an image through inputB: it gets the source, or nothing
        // while the inputs of the group are being changed.
        RenderThreadLoop renderThread([&dot, &source, &unexpectedInput]() {
            NodePtr input = dot->getInput(0);
            if ( input && (input != source) ) {
                unexpectedInput = true;
            }
        });

        // What the main thread does when the user deletes inputA (and undoes it).
        for (int i = 0; i < 2000; ++i) {
            inputA->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, false /*hideGui*/,
                               false /*triggerRender*/, false /*unslaveKnobs*/);
            inputA->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
            connectGroupInputs();
        }
    }

    EXPECT_FALSE(unexpectedInput) << "The render thread got an input of the group that is not the source";
    EXPECT_EQ(2, groupNode->getNInputs());
    EXPECT_EQ( source, dot->getInput(0) );
    // Destroy the source first: removing a GroupInput loses the connections of the following inputs of the
    // group, which leaves stale outputs on the source (a separate, pre-existing bug), and destroying the source
    // after the group would then reach the destroyed group.
    source->destroyNode(true, false);
    groupNode->destroyNode(true, false);
}

// The header of an exported PyPlug links to the documentation of this Natron version, not to the "master"
// documentation of natron.readthedocs.org (#1272).
TEST(NodeGroup, ExportedPyPlugLinksToVersionDocumentation)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.ExportTest"), QString::fromUtf8("ExportTest"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    // the documentation that Natron's Help links (NATRON_DOCUMENTATION_ONLINE: 2.7 uses 2.6's)
    const QString docUrl = QString::fromUtf8("# See " NATRON_DOCUMENTATION_ONLINE "/devel/pyplug-writing.html#pyplugwriting-ext");
    EXPECT_TRUE( docUrl.contains( QString::fromUtf8("https://natron.readthedocs.io/en/rb-") ) ) << docUrl.toStdString();
    EXPECT_TRUE( output.contains(docUrl) ) << output.left(600).toStdString();
    EXPECT_FALSE( output.contains( QString::fromUtf8("/en/master/") ) );
    EXPECT_TRUE( output.contains( QString::fromUtf8("named ExportTestExt.py") ) );

    groupNode->destroyNode(true, false);
}

// The PyPlug export writes the plug-in ID and grouping that the user typed as Python string literals (#2785): a
// double quote made the exported PyPlug a syntax error, which then never loaded, and a backslash changed the string.
TEST(NodeGroup, ExportedPyPlugEscapesIDAndGrouping)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );

    const QString pluginID = QString::fromUtf8("fr.inria.test.Quote\"d\\tID");
    const QString grouping = QString::fromUtf8("Other/My \"Keyers\"\\new");
    QString output;
    group->exportGroupToPython( pluginID, QString::fromUtf8("EscapeTest"), QString(), QString(), grouping, 1, output );
    // the exported functions return the strings as they were typed
    const std::string script = output.toStdString() + "\n"
                               "assert getPluginID() == " + NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(pluginID).toStdString() + ", getPluginID()\n"
                               "assert getGrouping() == " + NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(grouping).toStdString() + ", getGrouping()\n";
    PyObject* globals;
    {
        PythonGILLocker pgl;
        globals = PyDict_New(); // new reference: the PyPlug's functions must not go into __main__
    }
    ASSERT_TRUE(globals != NULL);
    std::string err;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0, globals, globals) ) << err << "\n" << output.left(1500).toStdString();
    {
        PythonGILLocker pgl;
        Py_DECREF(globals);
    }

    groupNode->destroyNode(true, false);
}

// The Python export writes the label of a child of a multi-instance node (the tracks of a tracker of a Natron 1
// project) as a Python string literal, as it does for the other nodes: a label with a double quote made the exported
// PyPlug or Python project a syntax error, which then never loaded.
TEST(NodeGroup, ExportedPyPlugEscapesMultiInstanceChildLabel)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRACKERPM }, "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    // TrackerPM is obsolete: not offered to the users, but created as in TrackMarkerPM
    const auto createTrackerPM = [&group](const std::string& parentName) {
        CreateNodeArgs args(PLUGINID_OFX_TRACKERPM, group);
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        if ( !parentName.empty() ) {
            args.setProperty<std::string>(kCreateNodeArgsPropMultiInstanceParentName, parentName);
        }

        return group->getApp()->createNode(args);
    };
    NodePtr tracker = createTrackerPM( std::string() );
    ASSERT_TRUE( tracker && tracker->isMultiInstance() );
    NodePtr child = createTrackerPM( tracker->getScriptName() );
    ASSERT_TRUE(child);
    ASSERT_EQ( tracker, child->getParentMultiInstance() );
    const QString label = QString::fromUtf8("Track \"eye\" \\ left");
    child->setLabel( label.toStdString() );

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.ChildLabel"), QString::fromUtf8("ChildLabel"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    const QString setLabel = QString::fromUtf8("lastNode.setLabel(") + NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(label) +
                             QString::fromUtf8(")");
    EXPECT_TRUE( output.contains(setLabel) ) << output.toStdString();
    // the exported file is valid Python
    {
        PythonGILLocker pgl;
        const QByteArray utf8 = output.toUtf8();
        PyObject* code = Py_CompileString(utf8.constData(), "ChildLabel.py", Py_file_input);
        EXPECT_TRUE(code != nullptr) << "the exported PyPlug is not valid Python:\n" << output.toStdString();
        if (code) {
            Py_DECREF(code);
        } else {
            PyErr_Clear();
        }
    }

    groupNode->destroyNode(true, false);
}

// The PyPlug export saves "Use Point Interact" of a 2D user parameter (#1526): before the fix, the exported PyPlug had no point
// overlay.
TEST(NodeGroup, ExportedPyPlugKeepsUsePointInteract)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );

    KnobPagePtr page = group->getOrCreateUserPageKnob();
    KnobDoublePtr withInteract = group->createDoubleKnob("withInteract", "With Interact", 2);
    KnobDoublePtr withoutInteract = group->createDoubleKnob("withoutInteract", "Without Interact", 2);
    ASSERT_TRUE(page && withInteract && withoutInteract);
    page->addKnob(withInteract);
    page->addKnob(withoutInteract);
    withInteract->setHasHostOverlayHandle(true);
    ASSERT_TRUE( withInteract->getHasHostOverlayHandle() );

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.PointInteract"), QString::fromUtf8("PointInteract"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    const QString create = QString::fromUtf8("param = lastNode.createDouble2DParam(\"withInteract\", \"With Interact\")\n"
                                             "    param.setUsePointInteract(True)\n");
    EXPECT_TRUE( output.contains(create) ) << output.toStdString();
    EXPECT_EQ( 1, output.count( QString::fromUtf8("setUsePointInteract") ) ) << output.toStdString();

    groupNode->destroyNode(true, false);
}

// The PyPlug export names the exported Group "group" (the argument of createInstance()) in the links that a node of a
// Group inside it has to its parameters: it named it by its script name, which the exported PyPlug doesn't define
// (NameError when it is created).
TEST(NodeGroup, ExportedPyPlugLinksFromSubGroupToTheGroup)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    KnobPagePtr page = group->getOrCreateUserPageKnob();
    KnobIntPtr amount = group->createIntKnob("amount", "Amount", 1);
    ASSERT_TRUE(page && amount);
    page->addKnob(amount);

    NodePtr subNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, group, kNoInitialNodes);
    ASSERT_TRUE( bool(subNode) );
    NodeGroupPtr sub = std::dynamic_pointer_cast<NodeGroup>( subNode->getEffectInstance() );
    ASSERT_TRUE( bool(sub) );
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, sub);
    ASSERT_TRUE( bool(dot) );
    KnobPagePtr dotPage = dot->getEffectInstance()->getOrCreateUserPageKnob();
    KnobIntPtr linked = dot->getEffectInstance()->createIntKnob("linked", "Linked", 1);
    ASSERT_TRUE(dotPage && linked);
    dotPage->addKnob(linked);
    ASSERT_TRUE( linked->slaveTo(0, amount, 0) );

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.SubGroupLink"), QString::fromUtf8("SubGroupLink"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    EXPECT_TRUE( output.contains( QString::fromUtf8("param.slaveTo(group.getParam(\"amount\"), 0, 0)") ) ) << output.toStdString();
    EXPECT_FALSE( output.contains( QString::fromUtf8( (groupNode->getScriptName() + ".getParam").c_str() ) ) ) << output.toStdString();

    groupNode->destroyNode(true, false);
}

// The PyPlug export writes an infinite parameter range as float("inf"): it wrote "inf", which a PyPlug (a module of
// its own, without the "from math import *" of __main__) doesn't define, so the exported PyPlug didn't load
// (NameError). Found by the week review of 2026-11-29 (#2078).
TEST(NodeGroup, ExportedPyPlugWritesInfiniteRangeAsFloat)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );

    KnobPagePtr page = group->getOrCreateUserPageKnob();
    KnobDoublePtr unbounded = group->createDoubleKnob("unbounded", "Unbounded", 1);
    ASSERT_TRUE(page && unbounded);
    page->addKnob(unbounded);
    unbounded->setMinimum( -std::numeric_limits<double>::infinity() );
    unbounded->setMaximum( std::numeric_limits<double>::infinity() );

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.Unbounded"), QString::fromUtf8("Unbounded"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    EXPECT_TRUE( output.contains( QString::fromUtf8("param.setMinimum(-float(\"inf\"), 0)") ) ) << output.toStdString();
    EXPECT_TRUE( output.contains( QString::fromUtf8("param.setMaximum(float(\"inf\"), 0)") ) ) << output.toStdString();
    EXPECT_FALSE( output.contains( QString::fromUtf8("(inf,") ) || output.contains( QString::fromUtf8("(-inf,") ) ) << output.toStdString();

    groupNode->destroyNode(true, false);
}

// A user parameter of four dimensions (a rectangle) is created with its dimension, and the lines of each dimension are
// written as for the other parameters. A PyPlug exported by Natron 2.6 needs Natron 2.6 (#3163): the export no longer
// has a fallback for Natron 2.5, which created the parameter with one value, and which still failed at its values.
TEST(NodeGroup, ExportedPyPlugCreates4DUserParameterWithItsDimension)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );

    KnobPagePtr page = group->getOrCreateUserPageKnob();
    KnobDoublePtr rect = group->createDoubleKnob("rect", "Rect", 4);
    ASSERT_TRUE(page && rect);
    page->addKnob(rect);
    rect->setMinimum(-5., 1);
    rect->setDefaultValue(20., 3);

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.Rect4D"), QString::fromUtf8("Rect4D"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    const QString create4D = QString::fromUtf8(".createDoubleParam(") +
                             NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral( QString::fromUtf8("rect") ) +
                             QString::fromUtf8(", ") +
                             NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral( QString::fromUtf8("Rect") ) +
                             QString::fromUtf8(", 4)");
    EXPECT_TRUE( output.contains(create4D) ) << output.toStdString();
    EXPECT_FALSE( output.contains( QString::fromUtf8("except TypeError") ) ) << output.toStdString();
    EXPECT_FALSE( output.contains( QString::fromUtf8("getNumDimensions()") ) ) << output.toStdString();
    // each at the indentation of the parameter's creation, not under a test of its dimension
    const QRegularExpression create( QString::fromUtf8("\n( *)param = [^\n]*") + QRegularExpression::escape(create4D) );
    const QRegularExpressionMatch match = create.match(output);
    ASSERT_TRUE( match.hasMatch() ) << output.toStdString();
    const QString indent = QString::fromUtf8("\n") + match.captured(1);
    EXPECT_TRUE( output.contains( QRegularExpression( QRegularExpression::escape(indent) + QString::fromUtf8("param\\.setMinimum\\(-5(\\.0*)?, 1\\)") ) ) )
        << output.toStdString();
    EXPECT_TRUE( output.contains( QRegularExpression( QRegularExpression::escape(indent) + QString::fromUtf8("param\\.setDefaultValue\\(20(\\.0*)?, 3\\)") ) ) )
        << output.toStdString();
    {
        PythonGILLocker pgl;
        const QByteArray utf8 = output.toUtf8();
        PyObject* code = Py_CompileString(utf8.constData(), "Rect4D.py", Py_file_input);
        EXPECT_TRUE(code != nullptr) << "the exported PyPlug is not valid Python:\n" << output.toStdString();
        if (code) {
            Py_DECREF(code);
        } else {
            PyErr_Clear();
        }
    }

    groupNode->destroyNode(true, false);
}

// Activating a group again (undoing its deletion) activates only the nodes that were active when the group was
// deactivated: a node deleted inside the group before the group stays deleted, also in a nested group (#1456).
TEST(NodeGroup, ActivateGroupKeepsNodesDeletedBeforeTheGroupDeactivated)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );

    // group: [ kept, deleted, deletedInput, inner group: [ innerKept, innerDeleted ] ]
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr kept = NatronTest::createNode(PLUGINID_NATRON_DOT, group, kNoInitialNodes);
    NodePtr deleted = NatronTest::createNode(PLUGINID_NATRON_DOT, group, kNoInitialNodes);
    NodePtr deletedInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
    ASSERT_TRUE( bool(deletedInput) );
    ASSERT_EQ(1, groupNode->getNInputs());
    NodePtr innerGroupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, group, kNoInitialNodes);
    ASSERT_TRUE( kept && deleted && innerGroupNode );
    NodeGroupPtr innerGroup = std::dynamic_pointer_cast<NodeGroup>( innerGroupNode->getEffectInstance() );
    ASSERT_TRUE( bool(innerGroup) );
    NodePtr innerKept = NatronTest::createNode(PLUGINID_NATRON_DOT, innerGroup, kNoInitialNodes);
    NodePtr innerDeleted = NatronTest::createNode(PLUGINID_NATRON_DOT, innerGroup, kNoInitialNodes);
    ASSERT_TRUE( innerKept && innerDeleted );
    ASSERT_TRUE( deleted->connectInput(kept, 0) );

    // What deleting a node does (like PythonUndoGroupCommand::deleteNode(), without a render), and undoing it.
    const auto deleteNode = [](const NodePtr& node) {
        node->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/,
                         false /*triggerRender*/, true /*unslaveKnobs*/);
    };
    const auto undeleteNode = [](const NodePtr& node) {
        node->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    };

    deleteNode(deleted);
    deleteNode(deletedInput);
    deleteNode(innerDeleted);
    ASSERT_EQ(0, groupNode->getNInputs());
    for (int i = 0; i < 2; ++i) { // delete the group, undo; then redo, undo
        deleteNode(groupNode);
        EXPECT_FALSE( kept->isActivated() );
        EXPECT_FALSE( innerGroupNode->isActivated() );
        EXPECT_FALSE( innerKept->isActivated() );
        undeleteNode(groupNode);
        EXPECT_TRUE( groupNode->isActivated() );
        EXPECT_TRUE( kept->isActivated() );
        EXPECT_TRUE( innerGroupNode->isActivated() );
        EXPECT_TRUE( innerKept->isActivated() );
        EXPECT_FALSE( deleted->isActivated() ) << "a node deleted inside the group was activated with the group";
        EXPECT_FALSE( innerDeleted->isActivated() ) << "a node deleted inside a nested group was activated with the group";
        EXPECT_FALSE( deletedInput->isActivated() );
        EXPECT_EQ(0, groupNode->getNInputs());
    }

    // Undoing the deletion of the nodes in the group still works.
    undeleteNode(innerDeleted);
    undeleteNode(deletedInput);
    undeleteNode(deleted);
    EXPECT_EQ(1, groupNode->getNInputs()) << "the Input deleted inside the group is not an input of the group again";
    EXPECT_TRUE( innerDeleted->isActivated() );
    EXPECT_TRUE( deleted->isActivated() );
    EXPECT_EQ( kept, deleted->getInput(0) );

    // A nested group deleted before its parent group stays deleted, with its nodes.
    deleteNode(innerGroupNode);
    deleteNode(groupNode);
    undeleteNode(groupNode);
    EXPECT_TRUE( kept->isActivated() );
    EXPECT_FALSE( innerGroupNode->isActivated() );
    EXPECT_FALSE( innerKept->isActivated() );
    undeleteNode(innerGroupNode);
    EXPECT_TRUE( innerKept->isActivated() );
    EXPECT_TRUE( innerDeleted->isActivated() );

    groupNode->destroyNode(true, false);
}

namespace {
// Grp [ Child ], with the Group's parameters natronTestAlias (an alias of Child.frameRate, which is 0.3) and
// natronTestLink (linked to Child.derived, 0.5); and Top, outside the Group: Top.derived is linked to Child.derived,
// Top.premult is an alias of Child.premult.
struct GroupWithLinkedChild
{
    NodePtr groupNode, child, top;
    KnobIPtr alias, link, topDerived, topPremult, childFrameRate, childDerived, childPremult;

    void build(const AppInstancePtr& app)
    {
        ProjectPtr project = app->getProject();
        groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project);
        top = NatronTest::createNode("net.natron.test.ProjectLoad");
        ASSERT_TRUE(groupNode && top);
        groupNode->setScriptName("Grp");
        top->setScriptName("Top");
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
        ASSERT_TRUE( bool(group) );
        child = NatronTest::createNode("net.natron.test.ProjectLoad", group, kNoInitialNodes);
        ASSERT_TRUE( bool(child) );
        child->setScriptName("Child");
        const std::string a = app->getAppIDString();
        std::string err, output;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                         "g = " + a + ".Grp\n"
                         "c = " + a + ".Grp.Child\n"
                         "t = " + a + ".Top\n"
                         "alias = g.createDoubleParam('natronTestAlias', 'Alias')\n"
                         // the Group's parameter is controlled by the child's
                         "c.getParam('frameRate').setAsAlias(alias)\n"
                         "link = g.createDoubleParam('natronTestLink', 'Link')\n"
                         "link.slaveTo(c.getParam('derived'), 0, 0)\n"
                         "g.refreshUserParamsGUI()\n"
                         // a value set on the alias (#2280), then on the child's parameter, which the alias shows
                         "alias.set(0.2)\n"
                         "c.getParam('frameRate').set(0.3)\n"
                         "c.getParam('derived').set(0.5)\n"
                         "t.getParam('derived').slaveTo(c.getParam('derived'), 0, 0)\n"
                         "c.getParam('premult').setAsAlias(t.getParam('premult'))\n"
                         "del g, c, t, alias, link\n", &err, &output) ) << err << output;
        alias = groupNode->getKnobByName("natronTestAlias");
        link = groupNode->getKnobByName("natronTestLink");
        topDerived = top->getKnobByName("derived");
        topPremult = top->getKnobByName("premult");
        childFrameRate = child->getKnobByName("frameRate");
        childDerived = child->getKnobByName("derived");
        childPremult = child->getKnobByName("premult");
        ASSERT_TRUE(alias && link && topDerived && topPremult && childFrameRate && childDerived && childPremult);
        ASSERT_EQ( childFrameRate, alias->getAliasMaster() );
        ASSERT_EQ( childDerived, link->getMaster(0).second );
        ASSERT_EQ( childDerived, topDerived->getMaster(0).second );
        ASSERT_EQ( childPremult, topPremult->getAliasMaster() );
        ASSERT_EQ( 0.3, std::dynamic_pointer_cast<KnobDouble>(alias)->getValue() );
        ASSERT_EQ( 0.5, std::dynamic_pointer_cast<KnobDouble>(link)->getValue() );
    }

    void reset()
    {
        *this = GroupWithLinkedChild();
    }
};

// What deleting a node does (like PythonUndoGroupCommand::deleteNode(), without a render), and undoing it.
void
deleteNode(const NodePtr& node)
{
    node->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/,
                     false /*triggerRender*/, true /*unslaveKnobs*/);
}

void
undeleteNode(const NodePtr& node)
{
    node->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
}

// Saves the project in each format (.ntp text and binary, Python script) in dir: deleted.ntp, deleted-binary.ntp and
// deleted.py, with no link to Child, and loads each file, which has the Group's parameters and Top's without links,
// with their values (#2450).
void
checkSavedWithoutTheLinksToChild(const ProjectPtr& project,
                                 const QString& dir)
{
    struct Saved
    {
        const char* name;
        ProjectFileFormatEnum format;
    };
    const Saved saved[] = {
        { "deleted.ntp", eProjectFileFormatText }, { "deleted-binary.ntp", eProjectFileFormatBinary },
        { "deleted.py", eProjectFileFormatPython },
    };
    for (const Saved& file : saved) {
        SCOPED_TRACE(file.name);
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(file.name), &savedPath, file.format ) );
    }
    const QByteArray text = NatronTest::readFile( dir + QString::fromUtf8("deleted.ntp") );
    EXPECT_FALSE( text.contains("<HasMaster>1</HasMaster>") ) << text.constData();
    EXPECT_FALSE( text.contains("<MasterIsAlias>1</MasterIsAlias>") ) << text.constData();
    const QByteArray script = NatronTest::readFile( dir + QString::fromUtf8("deleted.py") );
    EXPECT_FALSE( script.contains("Child") ) << script.constData();

    for (const Saved& file : saved) {
        SCOPED_TRACE(file.name);
        project->resetProject();
        testing::internal::CaptureStderr();
        const bool loaded = project->loadProject(dir, QString::fromUtf8(file.name), false, false, eMissingPluginsActionFail);
        const std::string output = testing::internal::GetCapturedStderr();
        EXPECT_TRUE(loaded) << output;
        if (!loaded) {
            continue;
        }
        EXPECT_EQ( std::string::npos, output.find("Could not restore") ) << output;
        EXPECT_EQ( std::string::npos, output.find("no node Child") ) << output;
        EXPECT_FALSE( project->getNodeByFullySpecifiedName("Grp.Child") );
        NodePtr loadedGroup = project->getNodeByName("Grp");
        ASSERT_TRUE( bool(loadedGroup) );
        for (const char * knobName : { "natronTestAlias", "natronTestLink" }) {
            SCOPED_TRACE(knobName);
            KnobIPtr knob = loadedGroup->getKnobByName(knobName);
            ASSERT_TRUE( bool(knob) );
            EXPECT_FALSE( knob->getMaster(0).second );
            EXPECT_FALSE( knob->getAliasMaster() );
        }
        EXPECT_EQ( 0.3, std::dynamic_pointer_cast<KnobDouble>( loadedGroup->getKnobByName("natronTestAlias") )->getValue() );
        EXPECT_EQ( 0.5, std::dynamic_pointer_cast<KnobDouble>( loadedGroup->getKnobByName("natronTestLink") )->getValue() );
        NodePtr loadedTop = project->getNodeByName("Top");
        ASSERT_TRUE( bool(loadedTop) );
        EXPECT_FALSE( loadedTop->getKnobByName("derived")->getMaster(0).second );
        EXPECT_EQ( 0.5, std::dynamic_pointer_cast<KnobDouble>( loadedTop->getKnobByName("derived") )->getValue() );
    }
}
} // anon namespace

// A parameter of a Group that is linked to, or an alias of, a parameter of a node inside it (an exposed parameter) keeps
// its link when that node is deleted (it is unlinked only when a project load deletes the node for good, see
// MissingPlugins.DeleteDropsTheLinksAndExpressionsToDeletedNodes), so that undoing the deletion gives it back, as when
// the Group is deleted with its nodes and the deletion is undone. A project reset after a value was set on such a
// parameter clears the Group's nodes with the links in place: unlinking them there crashed (#2280). A node outside the
// Group that is linked to the deleted node gets its links back with the undo, and again after a redo and an undo: the
// deletion removed them for good (#2450).
TEST(NodeGroup, DeletingAChildKeepsTheGroupParametersForUndo)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    // the Group's nodes are cleared with the links in place, as at quit
    GroupWithLinkedChild nodes;
    nodes.build(app);
    ASSERT_FALSE( HasFatalFailure() );
    nodes.reset();
    project->resetProject();
    EXPECT_TRUE( project->getNodes().empty() );

    // a deletion of the child, or of the Group, then undone, twice (undo, redo, undo)
    nodes.build(app);
    ASSERT_FALSE( HasFatalFailure() );
    for (const NodePtr& deleted : { nodes.child, nodes.groupNode }) {
        for (int round = 0; round < 2; ++round) {
            SCOPED_TRACE( deleted->getScriptName() + " round " + std::to_string(round) );
            deleteNode(deleted);
            undeleteNode(deleted);
            EXPECT_EQ( nodes.childFrameRate, nodes.alias->getAliasMaster() );
            EXPECT_EQ( nodes.childFrameRate, nodes.alias->getMaster(0).second );
            EXPECT_EQ( nodes.childDerived, nodes.link->getMaster(0).second );
            EXPECT_EQ( nodes.childDerived, nodes.topDerived->getMaster(0).second );
            EXPECT_EQ( nodes.childPremult, nodes.topPremult->getAliasMaster() );
        }
    }
    // the links follow the child again
    std::dynamic_pointer_cast<KnobDouble>(nodes.childDerived)->setValue(5.);
    EXPECT_EQ( 5., std::dynamic_pointer_cast<KnobDouble>(nodes.link)->getValue() );
    EXPECT_EQ( 5., std::dynamic_pointer_cast<KnobDouble>(nodes.topDerived)->getValue() );
}

// A project saved while a node inside a Group is deleted (kept for undo), with the Group's parameters linked to it, is
// saved without those links, with their values, in each format (.ntp text and binary, Python script), and loads again:
// the save wrote the links to a node that the file doesn't have, which made the next load fail as a damaged file
// (#2450).
TEST(NodeGroup, DeletedChildIsSavedWithoutTheLinksToIt)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    GroupWithLinkedChild nodes;
    nodes.build(app);
    ASSERT_FALSE( HasFatalFailure() );
    deleteNode(nodes.child);
    EXPECT_EQ( nodes.childFrameRate, nodes.alias->getAliasMaster() ) << "kept for undo";
    nodes.reset();
    checkSavedWithoutTheLinksToChild( project, tmpDir.path() + QLatin1Char('/') );
}

// The same, after the child was destroyed (Effect.destroy() in Python, no undo): the Group's parameters keep their
// links to its knobs, which have no node any more. The save wrote those links with no node name, and asserted in a
// Debug build (#2450).
TEST(NodeGroup, DestroyedChildIsSavedWithoutTheLinksToIt)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    GroupWithLinkedChild nodes;
    nodes.build(app);
    ASSERT_FALSE( HasFatalFailure() );
    nodes.child->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    EXPECT_FALSE( project->getNodeByFullySpecifiedName("Grp.Child") );
    nodes.reset();
    checkSavedWithoutTheLinksToChild( project, tmpDir.path() + QLatin1Char('/') );
}

// A project saved so by Natron 2.5.0, with the Group's parameters linked to a node that the file doesn't have
// (Tests/data/GroupLinkToDeletedChild-2.5.ntp: saved by Natron 2.5.0, then GroupLinkToDeletedChild-2.5.py removed the
// node from it, as the save after a deletion leaves it out), loads, with the parameters unlinked, their saved values and
// a warning for each. Natron 2.5.0 doesn't load it: the load failed as a damaged file (#2450).
TEST(NodeGroup, LinkToAMissingNodeLoadsWithAWarning)
{
#ifdef NATRON_TESTS_DATA_DIR
    const QString data = QString::fromUtf8(NATRON_TESTS_DATA_DIR "/GroupLinkToDeletedChild-2.5.ntp");
#else
    const QString data;
#endif
    if ( data.isEmpty() || !QFile::exists(data) ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const NatronTest::ProjectResetScope resetProject;
    const QString name = QString::fromUtf8("GroupLinkToDeletedChild-2.5.ntp");
    ASSERT_TRUE( QFile::copy( data, dir + name ) );
    project->resetProject();
    testing::internal::CaptureStderr();
    const bool loaded = project->loadProject(dir, name, false, false, eMissingPluginsActionFail);
    const std::string output = testing::internal::GetCapturedStderr();
    ASSERT_TRUE(loaded) << output;
    EXPECT_EQ( std::string::npos, output.find("Could not restore") ) << output;
    NodePtr loadedGroup = project->getNodeByName("Grp");
    ASSERT_TRUE( bool(loadedGroup) );
    for (const char * knobName : { "natronTestAlias", "natronTestLink" }) {
        SCOPED_TRACE(knobName);
        KnobIPtr knob = loadedGroup->getKnobByName(knobName);
        ASSERT_TRUE( bool(knob) );
        EXPECT_FALSE( knob->getMaster(0).second );
        EXPECT_FALSE( knob->getAliasMaster() );
        EXPECT_EQ( 0.3, std::dynamic_pointer_cast<KnobDouble>(knob)->getValue() );
        EXPECT_NE( std::string::npos, output.find( std::string("Grp/") + knobName + " was linked to Kid.natronTestValue, but the project has no node Kid" ) ) << output;
    }
}

// Node::forceRefreshAllInputRelatedData() on a Group refreshed the nodes after its Input nodes, and the nodes
// downstream, but not the Group node itself, which it had marked dirty, nor its Input nodes, which the walk
// upstream skips: they kept stale input-related data (metadata, layer menus...). Both the refresh on project
// load (NodeCollection::forceComputeInputDependentDataOnAllTrees(), from the output of each tree, here the
// Group) and the one after a connection (Node::endInputEdition()) go through it (#1989).
//
//  Generator --> Group [ Input --> Dot --> Output ]
TEST(NodeGroup, ForceRefreshAllInputRelatedDataRefreshesTheGroup)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginGenerator) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginGenerator);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();

    // destroys the Group (and the nodes inside it) and the Generator, also when an ASSERT fails
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator, project);
    ASSERT_TRUE( bool(generator) );
    NodePtr groupNode = nodes.add( NatronTest::createNode(PLUGINID_NATRON_GROUP, project, kNoInitialNodes) );
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr input = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, group, kNoInitialNodes);
    NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group, kNoInitialNodes);
    ASSERT_TRUE( input && dot && output );
    ASSERT_TRUE( dot->connectInput(input, 0) );
    ASSERT_TRUE( output->connectInput(dot, 0) );
    ASSERT_EQ( 1, groupNode->getNInputs() );
    ASSERT_TRUE( groupNode->connectInput(generator, 0) );
    ASSERT_EQ( generator, dot->getInput(0) ); // through the Input node and the Group

    // the script names of the dirty nodes, so that a failure says which ones
    const auto dirtyNodes = [&generator, &groupNode, &input, &dot, &output]() {
        std::string dirty;
        for (const NodePtr& node : {generator, groupNode, input, dot, output}) {
            if ( node->isInputRelatedDataDirty() ) {
                dirty += node->getScriptName_mt_safe() + " ";
            }
        }

        return dirty;
    };

    // as on project load
    project->forceComputeInputDependentDataOnAllTrees();
    EXPECT_EQ( "", dirtyNodes() );

    // as after a change of the input of the Group
    groupNode->forceRefreshAllInputRelatedData();
    EXPECT_EQ( "", dirtyNodes() );
}

namespace {
// The nodes (by fully qualified name) whose input-related data is dirty, or whose frame rate is not fps (except the
// Input nodes, which have no input and keep the frame rate of the project), so that a failure says which ones.
std::string
staleNodes(const std::vector<NodePtr>& nodes,
           double fps)
{
    std::string stale;

    for (const NodePtr& node : nodes) {
        if ( node->isInputRelatedDataDirty() ) {
            stale += node->getFullyQualifiedName() + " (dirty) ";
        } else if ( !dynamic_cast<GroupInput*>( node->getEffectInstance().get() ) &&
                    (node->getEffectInstance()->getFrameRate() != fps) ) {
            stale += node->getFullyQualifiedName() + " (" +
                     std::to_string( node->getEffectInstance()->getFrameRate() ) + " fps) ";
        }
    }

    return stale;
}

// The nodes of the loaded project with these fully qualified names, or an empty vector if one is missing
std::vector<NodePtr>
loadedNodes(const AppInstancePtr& app,
            const std::vector<std::string>& names)
{
    std::vector<NodePtr> nodes;

    for (const std::string& name : names) {
        NodePtr node = app->getNodeByFullySpecifiedName(name);
        if (!node) {
            ADD_FAILURE() << name << " not found in the loaded project";

            return std::vector<NodePtr>();
        }
        nodes.push_back(node);
    }

    return nodes;
}

std::vector<std::string>
fullyQualifiedNames(const std::vector<NodePtr>& nodes)
{
    std::vector<std::string> names;

    for (const NodePtr& node : nodes) {
        names.push_back( node->getFullyQualifiedName() );
    }

    return names;
}

// Sets the frame rate of a test Generator (its "fps" parameter)
bool
setGeneratorFrameRate(const NodePtr& generator,
                      double fps)
{
    KnobDouble* fpsKnob = dynamic_cast<KnobDouble*>( generator->getKnobByName("fps").get() );

    if (!fpsKnob) {
        return false;
    }
    fpsKnob->setValue(fps);

    return true;
}
} // anonymous namespace

// After a project load, every node gets its input-related data (metadata, layer menus...) from the refresh of each
// tree from its output (NodeCollection::forceComputeInputDependentDataOnAllTrees()). The walk upstream from the
// node after a Group went through the redirected inputs (Node::getInput()), which skip the Group node, its Output
// node and its Input nodes: the Group node and its Input nodes kept stale data, here the frame rate of the Group
// (#2100). The second Input node of the Group is connected to nothing, inside and outside.
//
//  Generator --> Group [ Input --> Dot --> Output ] --> Dot
//                      [ Input2 ]
TEST(NodeGroup, GroupInTheMiddleOfATreeIsRefreshedAfterLoad)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginGenerator) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginGenerator);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    const double fps = app->getProjectFrameRate() * 2.;

    std::vector<std::string> names;
    {
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator, project);
        NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, kNoInitialNodes);
        ASSERT_TRUE(generator && groupNode);
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
        ASSERT_TRUE( bool(group) );
        NodePtr input = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
        NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, group, kNoInitialNodes);
        NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group, kNoInitialNodes);
        NodePtr unconnectedInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, kNoInitialNodes);
        NodePtr downstream = NatronTest::createNode(PLUGINID_NATRON_DOT, project);
        ASSERT_TRUE(input && dot && output && unconnectedInput && downstream);
        ASSERT_EQ( 2, groupNode->getNInputs() );
        ASSERT_TRUE( dot->connectInput(input, 0) );
        ASSERT_TRUE( output->connectInput(dot, 0) );
        ASSERT_TRUE( groupNode->connectInput(generator, 0) );
        ASSERT_TRUE( downstream->connectInput(groupNode, 0) );
        ASSERT_EQ( dot, downstream->getInput(0) ); // through the Group and its Output node
        ASSERT_TRUE( setGeneratorFrameRate(generator, fps) );
        names = fullyQualifiedNames({generator, groupNode, input, unconnectedInput, dot, output, downstream});
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( tmpDir.path() + QLatin1Char('/'), QString::fromUtf8("GroupInTheMiddle.ntp"),
                                       &savedPath ) );

    ASSERT_TRUE( project->loadProject( tmpDir.path() + QLatin1Char('/'), QString::fromUtf8("GroupInTheMiddle.ntp") ) );
    const std::vector<NodePtr> nodes = loadedNodes(app, names);
    ASSERT_FALSE( nodes.empty() );
    EXPECT_EQ( "", staleNodes(nodes, fps) );
}

// The walks downstream (Node::getOutputsWithGroupRedirection()) jumped from a Group to the nodes after its Input
// nodes, and from an Output node to the nodes after its Group, recursively: from the inner Output node, they jumped
// over the outer Output node, which kept the frame rate it had before the outer Group was connected, and from the
// outer Group over the Input nodes and the inner Group, which stayed dirty after a project load (#2100).
//
//  Generator --> Outer [ Input --> Inner [ Input --> Dot --> Output ] --> Output ] --> Dot
TEST(NodeGroup, NestedGroupsAreRefreshed)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginGenerator) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginGenerator);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    const double fps = app->getProjectFrameRate() * 2.;
    const double otherFps = app->getProjectFrameRate() * 3.;

    std::vector<std::string> names;
    {
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator, project);
        NodePtr otherGenerator = NatronTest::createNode(kNatronTestPluginGenerator, project);
        NodePtr outerNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, kNoInitialNodes);
        ASSERT_TRUE(generator && otherGenerator && outerNode);
        ASSERT_TRUE( setGeneratorFrameRate(generator, fps) );
        ASSERT_TRUE( setGeneratorFrameRate(otherGenerator, otherFps) );
        NodeGroupPtr outer = std::dynamic_pointer_cast<NodeGroup>( outerNode->getEffectInstance() );
        ASSERT_TRUE( bool(outer) );
        NodePtr outerInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, outer, kNoInitialNodes);
        NodePtr innerNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, outer, kNoInitialNodes);
        NodePtr outerOutput = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, outer, kNoInitialNodes);
        ASSERT_TRUE(outerInput && innerNode && outerOutput);
        NodeGroupPtr inner = std::dynamic_pointer_cast<NodeGroup>( innerNode->getEffectInstance() );
        ASSERT_TRUE( bool(inner) );
        NodePtr innerInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, inner, kNoInitialNodes);
        NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, inner, kNoInitialNodes);
        NodePtr innerOutput = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, inner, kNoInitialNodes);
        NodePtr downstream = NatronTest::createNode(PLUGINID_NATRON_DOT, project);
        ASSERT_TRUE(innerInput && dot && innerOutput && downstream);
        ASSERT_TRUE( dot->connectInput(innerInput, 0) );
        ASSERT_TRUE( innerOutput->connectInput(dot, 0) );
        ASSERT_TRUE( innerNode->connectInput(outerInput, 0) );
        ASSERT_TRUE( outerOutput->connectInput(innerNode, 0) );
        ASSERT_TRUE( downstream->connectInput(outerNode, 0) );
        ASSERT_TRUE( outerNode->connectInput(generator, 0) );
        ASSERT_EQ( generator, dot->getInput(0) ); // through both Groups
        ASSERT_EQ( dot, downstream->getInput(0) );
        const std::vector<NodePtr> nodes = {
            generator, outerNode, outerInput, innerNode, innerInput, dot, innerOutput, outerOutput, downstream
        };
        EXPECT_EQ( "", staleNodes(nodes, fps) ) << "after the connection of the outer Group";

        // a change of the input of the outer Group (Node::endInputEdition())
        ASSERT_TRUE( outerNode->replaceInput(otherGenerator, 0) );
        ASSERT_EQ( otherGenerator, dot->getInput(0) );
        std::vector<NodePtr> otherNodes = nodes;
        otherNodes.front() = otherGenerator;
        EXPECT_EQ( "", staleNodes(otherNodes, otherFps) ) << "after the change of the input of the outer Group";
        names = fullyQualifiedNames(otherNodes);
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( tmpDir.path() + QLatin1Char('/'), QString::fromUtf8("NestedGroups.ntp"),
                                       &savedPath ) );

    ASSERT_TRUE( project->loadProject( tmpDir.path() + QLatin1Char('/'), QString::fromUtf8("NestedGroups.ntp") ) );
    const std::vector<NodePtr> nodes = loadedNodes(app, names);
    ASSERT_FALSE( nodes.empty() );
    EXPECT_EQ( "", staleNodes(nodes, otherFps) ) << "after the load";
}

// A metadata-changing edit upstream of nested Groups (the frame rate of the generator, a clip preferences slave
// parameter) refreshes the metadata of every node downstream: the refresh (EffectInstance::refreshMetadata_recursive())
// followed getOutputsWithGroupRedirection(), which jumps over the Groups, their Input nodes and their Output nodes, so
// that the inner Group and the outer Output node kept the frame rate they had before the edit (#1988). A Viewer inside the
// outer Group connected to its Output node rendered with that metadata.
//
//  Generator --> Outer [ Input --> Inner [ Input --> Dot --> Output ] --> Output ] --> Dot
TEST(NodeGroup, NestedGroupsMetadataRefreshedAfterAnEdit)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginGenerator) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginGenerator);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    const double fps = app->getProjectFrameRate() * 2.;
    const double otherFps = app->getProjectFrameRate() * 3.;

    NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator, project);
    NodePtr outerNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, kNoInitialNodes);
    ASSERT_TRUE(generator && outerNode);
    ASSERT_TRUE( setGeneratorFrameRate(generator, fps) );
    NodeGroupPtr outer = std::dynamic_pointer_cast<NodeGroup>( outerNode->getEffectInstance() );
    ASSERT_TRUE( bool(outer) );
    NodePtr outerInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, outer, kNoInitialNodes);
    NodePtr innerNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, outer, kNoInitialNodes);
    NodePtr outerOutput = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, outer, kNoInitialNodes);
    ASSERT_TRUE(outerInput && innerNode && outerOutput);
    NodeGroupPtr inner = std::dynamic_pointer_cast<NodeGroup>( innerNode->getEffectInstance() );
    ASSERT_TRUE( bool(inner) );
    NodePtr innerInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, inner, kNoInitialNodes);
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, inner, kNoInitialNodes);
    NodePtr innerOutput = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, inner, kNoInitialNodes);
    NodePtr downstream = NatronTest::createNode(PLUGINID_NATRON_DOT, project);
    ASSERT_TRUE(innerInput && dot && innerOutput && downstream);
    ASSERT_TRUE( dot->connectInput(innerInput, 0) );
    ASSERT_TRUE( innerOutput->connectInput(dot, 0) );
    ASSERT_TRUE( innerNode->connectInput(outerInput, 0) );
    ASSERT_TRUE( outerOutput->connectInput(innerNode, 0) );
    ASSERT_TRUE( downstream->connectInput(outerNode, 0) );
    ASSERT_TRUE( outerNode->connectInput(generator, 0) );
    const std::vector<NodePtr> nodes = {
        generator, outerNode, outerInput, innerNode, innerInput, dot, innerOutput, outerOutput, downstream
    };
    ASSERT_EQ( "", staleNodes(nodes, fps) ) << "after the connection of the outer Group";

    ASSERT_TRUE( setGeneratorFrameRate(generator, otherFps) );
    EXPECT_EQ( "", staleNodes(nodes, otherFps) ) << "after the change of the frame rate of the generator";
}

// #3156: a PyPlug made of a group with a Roto node writes the expressions of its shapes, also those of a shape in a
// deactivated layer, and not the copy that the node's parameter shows of the expression of a selected shape. It
// doesn't write the selection, which only a Python project keeps (#2455).
TEST(NodeGroup, ExportedPyPlugWritesTheExpressionsOfRotoShapes)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), kNoInitialNodes);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO, group);
    ASSERT_TRUE( roto && roto->getRotoContext() );
    RotoContextPtr context = roto->getRotoContext();
    context->clearSelection(RotoItem::eSelectionReasonOther);
    BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
    RotoLayerPtr layer = context->addLayer();
    ASSERT_TRUE(shape && layer);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    context->select(layer, RotoItem::eSelectionReasonOther);
    BezierPtr hidden = context->makeBezier(10., 10., "Bezier", 0., false);
    ASSERT_TRUE(hidden);
    ASSERT_EQ( layer, hidden->getParentLayer() );
    context->clearSelection(RotoItem::eSelectionReasonOther);
    shape->getOpacityKnob()->setExpression(0, "0.25 + 0 * 7", false, true);
    hidden->getOpacityKnob()->setExpression(0, "0.45", false, true);
    layer->setGloballyActivated(false, true);
    context->select(shape, RotoItem::eSelectionReasonOther);
    ASSERT_EQ( "0.25 + 0 * 7", roto->getKnobByName("opacity")->getExpression(0) ) << "the node shows the shape's";

    QString output;
    group->exportGroupToPython( QString::fromUtf8("fr.inria.test.RotoExpressions"), QString::fromUtf8("RotoExpressions"), QString(),
                                QString(), QString::fromUtf8("Other"), 1, output );
    const std::string text = output.toStdString();
    const auto count = [&text](const std::string & what) {
        int n = 0;
        for (std::size_t i = text.find(what); i != std::string::npos; i = text.find(what, i + 1)) {
            ++n;
        }

        return n;
    };
    EXPECT_EQ( 1, count("getItemByName(\"" + shape->getScriptName() + "\").getParam(\"opacity\")") ) << text;
    EXPECT_EQ( 1, count("param.setExpression(\"0.25 + 0 * 7\", False, 0)") ) << "the shape's, not the node's copy: " << text;
    EXPECT_EQ( 1, count("getItemByName(\"" + hidden->getScriptName() + "\").getParam(\"opacity\")") ) << text;
    EXPECT_EQ( 1, count("param.setExpression(\"0.45\", False, 0)") ) << "the deactivated layer: " << text;
    EXPECT_EQ( 0, count("selectItem(") ) << "a PyPlug's nodes are made with nothing selected (#2455): " << text;

    shape.reset();
    hidden.reset();
    layer.reset();
    context.reset();
    roto.reset();
    groupNode->destroyNode(true, false);
}
