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

// A node of a project keeps the major of its plug-in that it was created with when the project loads (e.g. Transform 1,
// CornerPin 1, the Tracker of Natron 2.5), and a PyPlug node keeps the version that the project saved (#2950): the
// GUI lists, in one dialog per project, the nodes whose plug-in has a newer major installed, and the PyPlug nodes of
// another version than the installed one that the load reported (#2951, Project::getPluginVersionsReport(), shown by
// GuiAppInstance::showPluginVersionsReport(), printed in test mode: see Tests/gui/test_newer_majors_report.py). The
// test plug-in net.natron.test.Majors has majors 1 and 2.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>

#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/Project.h"
#include "Engine/ProjectLoadReport.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// The nodes, one per line, by their script name and plug-in ID
std::string
describe(const std::list<NewerMajorNode>& nodes)
{
    QStringList lines;

    for (const NewerMajorNode& node : nodes) {
        lines.push_back( describeNewerMajorNode( node, QString::fromUtf8( node.name.c_str() ), QString::fromUtf8( node.pluginID.c_str() ) ) );
    }

    return lines.join( QLatin1Char('\n') ).toStdString();
}

// A node of pluginID, major (-1: the newest), named name, in group
NodePtr
createNamed(const std::string& pluginID,
            int major,
            const NodeCollectionPtr& group,
            const std::string& name)
{
    CreateNodeArgs args( pluginID, group );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major, 0);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    NodePtr node = appPTR->getTopLevelInstance()->createNode(args);
    if (node) {
        node->setScriptName(name);
        node->setLabel(name);
    }

    return node;
}

// Saves the project as text in dir/name, and loads it again
[[nodiscard]] bool
saveAndLoad(const QString& dir,
            const QString& name)
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    QString savedPath;
    if ( !project->saveProject(dir, name, &savedPath, eProjectFileFormatText) ) {
        return false;
    }
    project->resetProject();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject(dir, name);
    const std::string output = testing::internal::GetCapturedStdout();
    if (!loaded) {
        ADD_FAILURE() << output;
    }

    return loaded;
}
} // anonymous namespace

// The nodes of an older major than the newest one installed are listed, in a Group too, with both majors; a node of
// the newest major is not.
TEST(NewerMajorNodes, OlderMajorsAreListed)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 1, project, "old") ) );
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 2, project, "newest") ) );
    const NodePtr group = createNamed(PLUGINID_NATRON_GROUP, -1, project, "group");
    ASSERT_TRUE( group && group->isEffectGroup() );
    const NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeGroup>( group->getEffectInstance() );
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 1, collection, "oldInGroup") ) );
    ASSERT_TRUE( saveAndLoad( tmpDir.path() + QLatin1Char('/'), QString::fromUtf8("majors.ntp") ) );

    // the project keeps the major of each node
    const NodePtr old = project->getNodeByName("old");
    ASSERT_TRUE( bool(old) );
    EXPECT_EQ( 1, old->getMajorVersion() );
    const std::list<NewerMajorNode> nodes = project->getNodesWithNewerMajors();
    ASSERT_EQ( 2U, nodes.size() );
    EXPECT_EQ( "old", nodes.front().name );
    EXPECT_EQ( "group.oldInGroup", nodes.back().name );
    for (const NewerMajorNode& node : nodes) {
        EXPECT_EQ( kNatronTestPluginMajors, node.pluginID );
        EXPECT_EQ( 1, node.major );
        EXPECT_EQ( 2, node.newestMajor );
    }
    EXPECT_EQ( "old (net.natron.test.Majors): version 1; version 2 is installed.\n"
               "group.oldInGroup (net.natron.test.Majors): version 1; version 2 is installed.",
               describe(nodes) );
}

// A PyPlug node that keeps its saved version, older than the installed one (#2950), is listed; the nodes inside it,
// which are the PyPlug's, are not, even of an older major.
TEST(NewerMajorNodes, PyPlugIsListedNotItsNodes)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string pluginID = "net.natron.test.NewerMajorPyPlug";
    const std::string module = "NatronTestNewerMajorPyPlug";
    const auto install = [&](int version) {
        const std::string script = "from NatronEngine import *\n"
                                   "def getPluginID():\n"
                                   "    return '" + pluginID + "'\n"
                                   "def getLabel():\n"
                                   "    return 'NewerMajorPyPlug'\n"
                                   "def getVersion():\n"
                                   "    return " + std::to_string(version) + "\n"
                                   "def createInstance(app, group):\n"
                                   "    app.createNode('" kNatronTestPluginMajors "', 1, group)\n";
        std::string err;
        return NatronTest::writeFile( dir + QString::fromUtf8( module.c_str() ) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) &&
               NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys, importlib\nsys.modules.pop('" + module + "', None)\n"
                                                                         "importlib.invalidate_caches()\n", &err, 0);
    };
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    env.setLoadFromPyFile(true);
    ASSERT_TRUE( install(1) );
    ASSERT_TRUE( env.registerPyPlug(pluginID, module, false, 1) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( bool( createNamed(pluginID, -1, project, "pyplug") ) );
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("pyplug.ntp"), &savedPath, eProjectFileFormatText) );
    ASSERT_TRUE( install(2) );
    ASSERT_TRUE( env.registerPyPlug(pluginID, module, false, 2) );
    project->resetProject();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("pyplug.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded) << output;
    // loaded from the Group saved with version 1, not made by the script, which is version 2
    const NodePtr pyPlug = project->getNodeByName("pyplug");
    ASSERT_TRUE( bool(pyPlug) );
    EXPECT_TRUE( pyPlug->isPyPlugFromSavedGroup() ) << output;

    const std::list<NewerMajorNode> nodes = project->getNodesWithNewerMajors();
    ASSERT_EQ( 1U, nodes.size() ) << describe(nodes) << "\n" << output;
    EXPECT_EQ( "pyplug", nodes.front().name );
    EXPECT_EQ( pluginID, nodes.front().pluginID );
    EXPECT_EQ( 1, nodes.front().major );
    EXPECT_EQ( 2, nodes.front().newestMajor );

    // a node inside the PyPlug is named after the PyPlug, which Find finds, with one script name, its own, where the
    // labels are not the script names (#3164)
    NodeGroup* group = pyPlug->isEffectGroup();
    ASSERT_TRUE(group);
    NodePtr inner;
    for (const NodePtr& node : group->getNodes()) {
        if (node->getPluginID() == kNatronTestPluginMajors) {
            inner = node;
        }
    }
    ASSERT_TRUE( bool(inner) );
    const std::string innerName = inner->getScriptName();
    inner->setLabel(innerName);
    pyPlug->setLabel("pyplug");
    EXPECT_EQ( innerName + " in the PyPlug pyplug",
               searchableNodeName( *project, inner->getFullyQualifiedName() ).toStdString() );
    pyPlug->setLabel("My plug");
    EXPECT_EQ( innerName + " in the PyPlug My plug, script name pyplug." + innerName,
               searchableNodeName( *project, inner->getFullyQualifiedName() ).toStdString() );
    inner->setLabel("Inner label");
    EXPECT_EQ( "Inner label in the PyPlug My plug, script name pyplug." + innerName,
               searchableNodeName( *project, inner->getFullyQualifiedName() ).toStdString() );
}

// The report of the load: the nodes of an older major, then the PyPlug nodes that the load reported and that these
// lines don't name (a PyPlug that is not installed, or updated to the installed version in a project saved by Natron
// 2.5), each node once; a node whose version changed at load gets its PyPlug line.
TEST(NewerMajorNodes, ReportListsEachNodeOnce)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 1, project, "old") ) );
    // what NodeCollectionSerialization::restoreFromSerialization() reports
    PyPlugVersionNode alsoNewer; // a PyPlug of an older version than the installed one: named by the first lines
    alsoNewer.name = "old";
    alsoNewer.pyPlugID = kNatronTestPluginMajors;
    alsoNewer.savedVersion = 1;
    alsoNewer.installedVersion = 2;
    alsoNewer.loadedFromProject = true;
    PyPlugVersionNode missing;
    missing.name = "missing";
    missing.pyPlugID = "net.natron.test.NotInstalled";
    missing.savedVersion = 3;
    missing.loadedFromProject = true;
    PyPlugVersionNode updated;
    updated.name = "updated";
    updated.pyPlugID = "net.natron.test.Updated";
    updated.savedVersion = 1;
    updated.installedVersion = 2;

    const QStringList lines = project->getPluginVersionsReport({ alsoNewer, missing, updated });
    EXPECT_EQ( "old (Majors, net.natron.test.Majors): version 1; version 2 is installed.\n"
               "missing (net.natron.test.NotInstalled): uses version 3, saved in the project; the PyPlug is not installed or can't be imported.\n"
               "updated (net.natron.test.Updated): uses the installed version 2; the project, saved by a Natron older than 2.6, has version 1.",
               lines.join( QLatin1Char('\n') ).toStdString() );

    // a node whose version changed at load, of which a newer major is installed: its PyPlug line, which says so (the
    // project's Python script asked for version 3 and got 1, while 2 is installed)
    PyPlugVersionNode asked = alsoNewer;
    asked.savedVersion = 3;
    asked.installedVersion = 1;
    asked.askedByPythonScript = true;
    EXPECT_EQ( "old (Majors, net.natron.test.Majors): uses the installed version 1; the project's Python script asks for version 3, which is not installed.",
               project->getPluginVersionsReport({ asked }).join( QLatin1Char('\n') ).toStdString() );
    PyPlugVersionNode updatedOld = asked;
    updatedOld.askedByPythonScript = false;
    updatedOld.loadedFromProject = false;
    EXPECT_EQ( "old (Majors, net.natron.test.Majors): uses the installed version 1; the project, saved by a Natron older than 2.6, has version 3.",
               project->getPluginVersionsReport({ updatedOld }).join( QLatin1Char('\n') ).toStdString() );
    project->resetProject();
    EXPECT_TRUE( project->getPluginVersionsReport({}).empty() );
}

// The report names each node as Find in the Node Graph finds it (#3164): its label, in the graph of its group (the
// labels of the groups), and its script name when the labels are not the same as the script names.
TEST(NewerMajorNodes, ReportNamesNodesAsFindFindsThem)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr group = createNamed(PLUGINID_NATRON_GROUP, -1, project, "group");
    ASSERT_TRUE( group && group->isEffectGroup() );
    const NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeGroup>( group->getEffectInstance() );
    const NodePtr inner = createNamed(PLUGINID_NATRON_GROUP, -1, collection, "inner");
    ASSERT_TRUE( inner && inner->isEffectGroup() );
    const NodeCollectionPtr innerCollection = std::dynamic_pointer_cast<NodeGroup>( inner->getEffectInstance() );
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 1, project, "old") ) );
    const NodePtr deep = createNamed(kNatronTestPluginMajors, 1, innerCollection, "deep");
    ASSERT_TRUE( bool(deep) );

    EXPECT_EQ( "old", searchableNodeName(*project, "old").toStdString() );
    EXPECT_EQ( "deep in group > inner", searchableNodeName(*project, "group.inner.deep").toStdString() );
    EXPECT_EQ( "nothing.here", searchableNodeName(*project, "nothing.here").toStdString() );
    deep->setLabel("Deep node");
    EXPECT_EQ( "Deep node in group > inner, script name group.inner.deep",
               searchableNodeName(*project, "group.inner.deep").toStdString() );
    group->setLabel("Outer");
    EXPECT_EQ( "Deep node in Outer > inner, script name group.inner.deep",
               searchableNodeName(*project, "group.inner.deep").toStdString() );
    const QStringList lines = project->getPluginVersionsReport({});
    // in the order of the nodes
    EXPECT_EQ( "Deep node in Outer > inner, script name group.inner.deep (Majors, net.natron.test.Majors): version 1; "
               "version 2 is installed.\n"
               "old (Majors, net.natron.test.Majors): version 1; version 2 is installed.",
               lines.join( QLatin1Char('\n') ).toStdString() );
}
