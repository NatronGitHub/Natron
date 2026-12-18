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

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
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
               NewerMajorNode::describe(nodes).toStdString() );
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
    ASSERT_EQ( 1U, nodes.size() ) << NewerMajorNode::describe(nodes).toStdString() << "\n" << output;
    EXPECT_EQ( "pyplug", nodes.front().name );
    EXPECT_EQ( pluginID, nodes.front().pluginID );
    EXPECT_EQ( 1, nodes.front().major );
    EXPECT_EQ( 2, nodes.front().newestMajor );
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
    EXPECT_EQ( "old (net.natron.test.Majors): version 1; version 2 is installed.\n"
               "missing (net.natron.test.NotInstalled): uses version 3, saved in the project; the PyPlug is not installed or can't be imported.\n"
               "updated (net.natron.test.Updated): uses the installed version 2; the project, saved by a Natron older than 2.6, has version 1.",
               lines.join( QLatin1Char('\n') ).toStdString() );

    // a node whose version changed at load, of which a newer major is installed: its PyPlug line, which says so (the
    // project's Python script asked for version 3 and got 1, while 2 is installed)
    PyPlugVersionNode asked = alsoNewer;
    asked.savedVersion = 3;
    asked.installedVersion = 1;
    asked.askedByPythonScript = true;
    EXPECT_EQ( "old (net.natron.test.Majors): uses the installed version 1; the project's Python script asks for version 3, which is not installed.",
               project->getPluginVersionsReport({ asked }).join( QLatin1Char('\n') ).toStdString() );
    PyPlugVersionNode updatedOld = asked;
    updatedOld.askedByPythonScript = false;
    updatedOld.loadedFromProject = false;
    EXPECT_EQ( "old (net.natron.test.Majors): uses the installed version 1; the project, saved by a Natron older than 2.6, has version 3.",
               project->getPluginVersionsReport({ updatedOld }).join( QLatin1Char('\n') ).toStdString() );
    project->resetProject();
    EXPECT_TRUE( project->getPluginVersionsReport({}).empty() );
}
