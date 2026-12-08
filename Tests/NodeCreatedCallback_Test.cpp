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

// Regression tests for https://github.com/NatronGitHub/Natron/issues/488: the project's afterNodeCreated callback
// (and beforeNodeRemoval) must be called once per node. On RB-2.6 before the fix, they were called twice for a node
// at the top level of the project that is not a Group (CalledOnceForTopLevelNode, and the Read node of the issue in
// CalledOnceForReadNode). CalledOnceForNodeInGroup, where a Group's own callbacks are
// also called, passed before the fix: it checks that the fix keeps them.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// Python callbacks that record the script name of each node they are called for, in the lists
// natronTest488<Name> of __main__.
const char* const kDefineCallbacks =
    "natronTest488Created = []\n"
    "natronTest488Removed = []\n"
    "natronTest488GroupCreated = []\n"
    "natronTest488GroupRemoved = []\n"
    "def natronTest488OnCreated(thisNode, app, userEdited):\n"
    "    natronTest488Created.append(thisNode.getScriptName())\n"
    "def natronTest488OnRemoved(thisNode, app):\n"
    "    natronTest488Removed.append(thisNode.getScriptName())\n"
    "def natronTest488OnGroupCreated(thisNode, app, userEdited):\n"
    "    natronTest488GroupCreated.append(thisNode.getScriptName())\n"
    "def natronTest488OnGroupRemoved(thisNode, app):\n"
    "    natronTest488GroupRemoved.append(thisNode.getScriptName())\n";

void
runPython(const std::string& script)
{
    std::string error;

    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0) ) << error;
}

// How many times the callback that records into the list natronTest488<name> was called for scriptName
int
callCount(const std::string& name,
          const std::string& scriptName)
{
    runPython("natronTestCount = natronTest488" + name + ".count('" + scriptName + "')\n");
    PythonGILLocker pgl;
    PyObject* count = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestCount"); // new ref
    EXPECT_TRUE(count != 0);
    int ret = count ? static_cast<int>( PyLong_AsLong(count) ) : -1;
    Py_XDECREF(count);
    PyErr_Clear();

    return ret;
}

void
setStringKnob(const KnobHolder* holder,
              const std::string& name,
              const std::string& value)
{
    KnobStringPtr knob = std::dynamic_pointer_cast<KnobString>( holder->getKnobByName(name) );

    ASSERT_TRUE( bool(knob) ) << name;
    knob->setValue(value);
}

// Sets the project's afterNodeCreated and beforeNodeRemoval callbacks for the life of the object.
class ProjectCallbacks
{
    ProjectPtr _project;

public:
    explicit ProjectCallbacks(const ProjectPtr& project)
        : _project(project)
    {
        runPython(kDefineCallbacks);
        setStringKnob(_project.get(), "afterNodeCreated", "natronTest488OnCreated");
        setStringKnob(_project.get(), "beforeNodeRemoval", "natronTest488OnRemoved");
    }

    ~ProjectCallbacks()
    {
        setStringKnob(_project.get(), "afterNodeCreated", "");
        setStringKnob(_project.get(), "beforeNodeRemoval", "");
        runPython("for natronTestName in [n for n in globals() if n.startswith('natronTest488')]:\n"
                  "    del globals()[natronTestName]\n"
                  "globals().pop('natronTestName', None)\n"
                  "globals().pop('natronTestCount', None)\n");
    }

    ProjectCallbacks(const ProjectCallbacks&) = delete;
    ProjectCallbacks& operator=(const ProjectCallbacks&) = delete;
};

NodePtr
createNodeIn(const AppInstancePtr& app,
             const std::string& pluginID,
             const NodeCollectionPtr& group)
{
    CreateNodeArgs args(pluginID, group);

    args.setProperty<bool>(kCreateNodeArgsPropNodeGroupDisableCreateInitialNodes, true);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);

    return app->createNode(args);
}

// Deletes the node as the GUI does: deactivate() runs beforeNodeRemoval (the NodeScope then destroys it).
void
deleteNode(const NodePtr& node)
{
    node->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
}
} // anonymous namespace

// A node at the top level of the project: the project's callbacks are called once.
TEST(NodeCreatedCallback, CalledOnceForTopLevelNode)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectCallbacks callbacks( app->getProject() );
    NatronTest::NodeScope nodes; // destroyed before callbacks

    NodePtr dot = createNodeIn(app, PLUGINID_NATRON_DOT, app->getProject() );
    ASSERT_TRUE( bool(dot) );
    nodes.add(dot);
    const std::string name = dot->getScriptName();
    EXPECT_EQ( 1, callCount("Created", name) );

    deleteNode(dot);
    EXPECT_EQ( 1, callCount("Removed", name) );

    // undoing the deletion (activate()) runs afterNodeCreated again, once
    dot->activate(std::list<NodePtr>(), false /*restoreAll*/, false /*triggerRender*/);
    EXPECT_EQ( 2, callCount("Created", name) );
    deleteNode(dot);
    EXPECT_EQ( 2, callCount("Removed", name) );
}

// A node in a Group: the project's callbacks and the Group's own callbacks are each called once.
TEST(NodeCreatedCallback, CalledOnceForNodeInGroup)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectCallbacks callbacks( app->getProject() );
    NatronTest::NodeScope nodes; // destroyed before callbacks

    NodePtr groupNode = createNodeIn(app, PLUGINID_NATRON_GROUP, app->getProject() );
    ASSERT_TRUE( bool(groupNode) );
    nodes.add(groupNode);
    EXPECT_EQ( 1, callCount("Created", groupNode->getScriptName() ) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    setStringKnob(group.get(), "afterNodeCreated", "natronTest488OnGroupCreated");
    setStringKnob(group.get(), "beforeNodeRemoval", "natronTest488OnGroupRemoved");

    NodePtr dot = createNodeIn(app, PLUGINID_NATRON_DOT, group);
    ASSERT_TRUE( bool(dot) );
    nodes.add(dot);
    const std::string name = dot->getScriptName();
    EXPECT_EQ( 1, callCount("Created", name) );
    EXPECT_EQ( 1, callCount("GroupCreated", name) );

    deleteNode(dot);
    EXPECT_EQ( 1, callCount("Removed", name) );
    EXPECT_EQ( 1, callCount("GroupRemoved", name) );
}

// The Read node of the issue (its decoder is openfx-io's ReadOIIO)
TEST(NodeCreatedCallback, CalledOnceForReadNode)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO }, "openfx-io") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectCallbacks callbacks( app->getProject() );
    NatronTest::NodeScope nodes; // destroyed before callbacks

    NodePtr reader = createNodeIn(app, PLUGINID_NATRON_READ, app->getProject() );
    ASSERT_TRUE( bool(reader) );
    nodes.add(reader);
    const std::string name = reader->getScriptName();
    EXPECT_EQ( 1, callCount("Created", name) );

    deleteNode(reader);
    EXPECT_EQ( 1, callCount("Removed", name) );
}

namespace {
// repr() of the variable name of __main__
std::string
pythonRepr(const std::string& name)
{
    runPython("natronTest488Repr = repr(" + name + ")\n");
    PythonGILLocker pgl;
    PyObject* value = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTest488Repr"); // new ref
    std::string ret;
    if ( value && PyUnicode_Check(value) ) {
        ret = PyUnicode_AsUTF8(value);
    }
    Py_XDECREF(value);
    PyErr_Clear();

    return ret;
}
} // anonymous namespace

// The beforeNodeRemoval callback gets the node about to be deleted (thisNode), which it can still read: a parameter, its
// input and its outputs. deactivate() runs it once the node is out of the graph, where the Python API of a deleted node
// raises RuntimeError("Node X was deleted"); the callback's own node is not checked, but it can't be renamed (the
// Engine refuses it), and any other deleted node raises in the callback too: here B, deleted before, can't be connected
// above A (undo would then drop B's input).
TEST(NodeCreatedCallback, RemovalCallbackUsesItsNode)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectCallbacks callbacks( app->getProject() );
    NatronTest::NodeScope nodes; // destroyed before callbacks

    NodePtr a = createNodeIn(app, PLUGINID_NATRON_DOT, app->getProject() );
    NodePtr b = createNodeIn(app, PLUGINID_NATRON_DOT, app->getProject() );
    NodePtr d = createNodeIn(app, PLUGINID_NATRON_DOT, app->getProject() );
    ASSERT_TRUE( a && b && d );
    nodes.add(a);
    nodes.add(b);
    nodes.add(d);
    ASSERT_TRUE( d->connectInput(a, 0) );
    const std::string appID = app->getAppIDString();
    runPython( appID + ".getNode('" + d->getScriptName() + "').createDoubleParam('natronTestPar', 'Par').setValue(2.5)\n"
               "natronTest488A = " + appID + ".getNode('" + a->getScriptName() + "')\n"
               "natronTest488B = " + appID + ".getNode('" + b->getScriptName() + "')\n"
               "natronTest488Reads = []\n"
               "def natronTest488OnRemovedReads(thisNode, app):\n"
               "    try:\n"
               "        natronTest488Reads.append((thisNode.getParam('natronTestPar').getValue(), thisNode.getInput(0).getScriptName(),\n"
               "                                   len(thisNode.getOutputs()), thisNode.setScriptName('natronTestRenamed')))\n"
               "    except RuntimeError as e:\n"
               "        natronTest488Reads.append(str(e))\n"
               "    try:\n"
               "        natronTest488Reads.append(natronTest488B.connectInput(0, natronTest488A))\n"
               "    except RuntimeError as e:\n"
               "        natronTest488Reads.append(str(e))\n" );
    deleteNode(b); // B is deleted before the callback is set
    ASSERT_TRUE( b->isDeleted() );
    setStringKnob(app->getProject().get(), "beforeNodeRemoval", "natronTest488OnRemovedReads");

    deleteNode(d);
    // reset at once: the callback must not run for the other nodes of the test
    setStringKnob(app->getProject().get(), "beforeNodeRemoval", "");
    ASSERT_TRUE( d->isDeleted() );
    EXPECT_EQ( "[(2.5, '" + a->getScriptName() + "', 0, False), 'Node " + b->getScriptName() + " was deleted']",
               pythonRepr("natronTest488Reads") );
    EXPECT_FALSE( b->getInput(0) ) << "B, deleted, was connected by the callback";
    EXPECT_NE( std::string("natronTestRenamed"), d->getScriptName() );
    d->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    b->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
}

// When a Group is deleted, the beforeNodeRemoval callback of the Group runs for each of its nodes, which the Group's
// deletion deactivates one by one: the callback can read the Group and the other nodes in it, deleted before or after
// (e.g. a parameter of a PyPlug). It then runs for the Group itself, and can read the nodes inside it. What is being
// removed (the deleted Group and every node inside it) is not checked, whatever the order.
TEST(NodeCreatedCallback, RemovalCallbackOfAGroupNodeReadsTheGroup)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    ProjectCallbacks callbacks( app->getProject() );
    NatronTest::NodeScope nodes; // destroyed before callbacks

    NodePtr groupNode = createNodeIn(app, PLUGINID_NATRON_GROUP, app->getProject() );
    ASSERT_TRUE( bool(groupNode) );
    nodes.add(groupNode);
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr dot1 = createNodeIn(app, PLUGINID_NATRON_DOT, group);
    NodePtr dot2 = createNodeIn(app, PLUGINID_NATRON_DOT, group);
    ASSERT_TRUE( dot1 && dot2 );
    const std::string groupPath = app->getAppIDString() + ".getNode('" + groupNode->getScriptName() + ".";
    runPython( app->getAppIDString() + ".getNode('" + groupNode->getScriptName() + "').createDoubleParam('natronTestPar', 'Par').setValue(3.5)\n"
               "natronTest488Dots = {'" + dot1->getScriptName() + "': " + groupPath + dot1->getScriptName() + "'),\n"
               "                     '" + dot2->getScriptName() + "': " + groupPath + dot2->getScriptName() + "')}\n"
               "natronTest488Dots['" + dot1->getScriptName() + "'].createDoubleParam('natronTestDotPar', 'Par').setValue(1.25)\n"
               "natronTest488Dots['" + dot2->getScriptName() + "'].createDoubleParam('natronTestDotPar', 'Par').setValue(2.75)\n"
               "natronTest488GroupReads = []\n"
               "def natronTest488OnGroupRemovedReads(thisNode, app):\n"
               "    try:\n"
               "        name = thisNode.getScriptName()\n"
               "        if thisNode.getPluginID() == 'fr.inria.built-in.Dot':  # the Group and the other Dot\n"
               "            other = [d for n, d in natronTest488Dots.items() if n != name][0]\n"
               "            natronTest488GroupReads.append((name, thisNode.getContainerGroup().getParam('natronTestPar').getValue(),\n"
               "                                            other.getParam('natronTestDotPar').getValue()))\n"
               "        else:  # the Group itself: its nodes, kept by the script\n"
               "            natronTest488GroupReads.append((name, sum(d.getParam('natronTestDotPar').getValue() for d in natronTest488Dots.values())))\n"
               "    except RuntimeError as e:\n"
               "        natronTest488GroupReads.append(str(e))\n" );
    setStringKnob(group.get(), "beforeNodeRemoval", "natronTest488OnGroupRemovedReads");

    deleteNode(groupNode);
    setStringKnob(group.get(), "beforeNodeRemoval", "");
    ASSERT_TRUE( groupNode->isDeleted() );
    EXPECT_EQ( "[('" + dot1->getScriptName() + "', 3.5, 2.75), ('" + dot2->getScriptName() + "', 3.5, 1.25), ('" + groupNode->getScriptName() + "', 4.0)]",
               pythonRepr("sorted(natronTest488GroupReads, key=str)") );
    groupNode->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
}
