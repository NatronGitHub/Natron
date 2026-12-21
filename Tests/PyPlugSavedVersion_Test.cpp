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

// A PyPlug node of a project keeps the version of the PyPlug that the project saved (#2950): a project saved by
// Natron 2.6 or later has the whole Group of each PyPlug node, so when the installed version of the PyPlug is another
// one, or the PyPlug is not installed, the node is that Group, with the saved PyPlug ID and version, and it is saved
// back as that PyPlug. NatronRenderer used the installed version without a word, so that an old project could render
// differently on a render farm (e.g. PIKColor 1 rendered as PIKColor 3, #2944), and the GUI asked at each load. A
// project saved by Natron 2.5, which didn't save the whole Group, uses the installed version, as 2.5 did. The load
// lists these nodes (NodesRestoreStatus::pyPlugVersions, printed in the Script Editor, stdout here).
// Each version N of a test PyPlug makes a Dot named "madeByVN": the nodes inside a loaded PyPlug node tell which
// version made them. It also has a user parameter "amount" of default N, and the Dot a parameter "linked", which the
// tests set to a value and to an expression: they are what a render depends on. A copy of such a node (a paste, a
// duplicate, a clone, Ctrl+G) and a project saved as a Python script keep the version too.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// Version `version` of the PyPlug pluginID: an Input, a Dot "madeByV<version>" with an Int parameter "linked", and an
// Output, and an Int parameter "amount" of default `version`; with innerID, also a node "inner" of that PyPlug. With
// links, the Dot also has "fromAmount", whose expression reads "amount", and "aliased", an alias of the PyPlug's
// parameter "shown", as the PyPlugs expose their nodes' parameters. With locked, the script hides the lock of its graph
// (Effect.setSubGraphEditable(False)).
std::string
pyPlugScript(const std::string& pluginID,
             int version,
             const std::string& innerID = std::string(),
             bool links = false,
             bool locked = false)
{
    std::string script = "from NatronEngine import *\n"
                         "def getPluginID():\n"
                         "    return '" + pluginID + "'\n"
                         "def getLabel():\n"
                         "    return 'SavedVersionTest'\n"
                         "def getVersion():\n"
                         "    return " + std::to_string(version) + "\n"
                         "def getGrouping():\n"
                         "    return 'Other/Test'\n"
                         "def createInstance(app, group):\n"
                         "    app.createNode('" + PLUGINID_NATRON_INPUT + "', -1, group)\n"
                         "    dot = app.createNode('" + PLUGINID_NATRON_DOT + "', -1, group)\n"
                         "    dot.setScriptName('madeByV" + std::to_string(version) + "')\n"
                         "    dot.createIntParam('linked', 'Linked')\n"
                         "    app.createNode('" + PLUGINID_NATRON_OUTPUT + "', -1, group)\n"
                         "    amount = group.createIntParam('amount', 'Amount')\n"
                         "    amount.setDefaultValue(" + std::to_string(version) + ")\n";
    if (links) {
        script += "    dot.createIntParam('fromAmount', 'From Amount').setExpression('thisGroup.amount.get()', False, 0)\n"
                  "    group.createIntParam('shown', 'Shown').setAsAlias( dot.createIntParam('aliased', 'Aliased') )\n";
    }
    if ( !innerID.empty() ) {
        script += "    inner = app.createNode('" + innerID + "', -1, group)\n"
                  "    inner.setScriptName('inner')\n";
    }
    if (locked) {
        script += "    group.setSubGraphEditable(False)\n";
    }

    return script;
}

class PyPlugSavedVersion
    : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE( _tmpDir.isValid() );
        _dir = _tmpDir.path() + QLatin1Char('/');
        _env.reset( new NatronTest::ScopedPyPlugTestEnv( _tmpDir.path() ) );
        ASSERT_TRUE( _env->isValid() );
        // the preference under which the load looks at the installed PyPlugs (#1646)
        _env->setLoadFromPyFile(true);
    }

    // Installs version `version` of the PyPlug pluginID as <module>.py, in place of the one that was imported
    [[nodiscard]] bool install(const std::string& pluginID,
                               const std::string& module,
                               int version,
                               const std::string& innerID = std::string(),
                               bool links = false,
                               bool locked = false)
    {
        if ( !NatronTest::writeFile( _dir + QString::fromUtf8( module.c_str() ) + QString::fromUtf8(".py"),
                                     QByteArray( pyPlugScript(pluginID, version, innerID, links, locked).c_str() ) ) ||
             !forget(module) ) {
            return false;
        }

        return _env->registerPyPlug(pluginID, module, false, version) != nullptr;
    }

    // Uninstalls the PyPlug of module: its script is gone, and so is the imported module
    [[nodiscard]] bool uninstall(const std::string& module)
    {
        return QFile::remove( _dir + QString::fromUtf8( module.c_str() ) + QString::fromUtf8(".py") ) && forget(module);
    }

    // A project with a node of the PyPlug pluginID, saved as text in name: its contents. With editedVersion, the
    // version of the PyPlug, its values are edited first (editValues()).
    QByteArray saveProjectWith(const std::string& pluginID,
                               const QString& name,
                               int editedVersion = 0)
    {
        const AppInstancePtr app = appPTR->getTopLevelInstance();
        const ProjectPtr project = app->getProject();
        project->resetProject();
        CreateNodeArgs args( pluginID, project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        const NodePtr node = app->createNode(args);
        if (!node) {
            ADD_FAILURE() << "could not create a node of " << pluginID;

            return QByteArray();
        }
        if ( (editedVersion > 0) && !editValues(node, editedVersion) ) {
            return QByteArray();
        }
        QString savedPath;
        if ( !project->saveProject(_dir, name, &savedPath, eProjectFileFormatText) ) {
            ADD_FAILURE() << "could not save " << name.toStdString();

            return QByteArray();
        }
        project->resetProject();

        return NatronTest::readFile(_dir + name);
    }

    // Loads the project of file name: its only node (null on failure), and the output of the load
    NodePtr load(const QString& name,
                 std::string* output)
    {
        const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        testing::internal::CaptureStdout();
        const bool loaded = project->loadProject(_dir, name);
        *output = testing::internal::GetCapturedStdout();
        if (!loaded) {
            ADD_FAILURE() << "could not load " << name.toStdString() << ": " << *output;

            return NodePtr();
        }
        const NodesList nodes = project->getNodes();
        if (nodes.size() != 1) {
            ADD_FAILURE() << name.toStdString() << " has " << nodes.size() << " nodes: " << *output;

            return NodePtr();
        }

        return nodes.front();
    }

    // Loads the project of file name: its nodes by script name (empty on failure), and the output of the load
    std::map<std::string, NodePtr> loadAll(const QString& name,
                                           std::string* output)
    {
        const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        testing::internal::CaptureStdout();
        const bool loaded = project->loadProject(_dir, name);
        *output = testing::internal::GetCapturedStdout();
        std::map<std::string, NodePtr> nodes;
        if (!loaded) {
            ADD_FAILURE() << "could not load " << name.toStdString() << ": " << *output;

            return nodes;
        }
        for (const NodePtr& node : project->getNodes()) {
            nodes[node->getScriptName()] = node;
        }

        return nodes;
    }

    // count new nodes of pluginID in group
    static std::vector<NodePtr> createNodes(const std::string& pluginID,
                                            int count,
                                            const NodeCollectionPtr& group)
    {
        std::vector<NodePtr> nodes;
        for (int i = 0; i < count; ++i) {
            CreateNodeArgs args(pluginID, group);
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            nodes.push_back( group->getApplication()->createNode(args) );
            if ( !nodes.back() ) {
                ADD_FAILURE() << "could not create a node of " << pluginID;
                nodes.clear();
                break;
            }
        }

        return nodes;
    }

    // Runs script, in which "app" is the application of the project
    [[nodiscard]] static bool runPython(const std::string& script)
    {
        std::string err;
        const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("app = " + appPTR->getTopLevelInstance()->getAppIDString() + "\n" + script, &err, 0);
        if (!ok) {
            ADD_FAILURE() << script << ": " << err;
        }

        return ok;
    }

    // The node of that name inside the Group node (null if none)
    static NodePtr child(const NodePtr& node,
                         const std::string& name)
    {
        NodeGroup* group = node ? node->isEffectGroup() : nullptr;

        return group ? group->getNodeByName(name) : NodePtr();
    }

    // Sets "amount" of the PyPlug node, of version `version`, to 7, and "linked" of its Dot to an expression of it
    [[nodiscard]] static bool editValues(const NodePtr& node,
                                         int version)
    {
        const std::string path = node->getApp()->getAppIDString() + '.' + node->getFullyQualifiedName();
        std::string err;
        const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(path + ".amount.setValue(7)\n" +
                                                                                         path + ".madeByV" + std::to_string(version) + ".linked.setExpression('thisGroup.amount.get() * 2', False)\n",
                                                                                         &err, 0);
        if (!ok) {
            ADD_FAILURE() << "editing the values of " << path << ": " << err;
        }

        return ok;
    }

    // The values that editValues() set, on the PyPlug node of version `version`
    static void expectEditedValues(const NodePtr& node,
                                   int version)
    {
        const KnobIntPtr amount = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName("amount") );
        ASSERT_TRUE( bool(amount) ) << node->getFullyQualifiedName();
        EXPECT_EQ( 7, amount->getValue() ) << node->getFullyQualifiedName();
        const NodePtr dot = child( node, "madeByV" + std::to_string(version) );
        ASSERT_TRUE( bool(dot) ) << node->getFullyQualifiedName();
        const KnobIntPtr linked = std::dynamic_pointer_cast<KnobInt>( dot->getKnobByName("linked") );
        ASSERT_TRUE( bool(linked) ) << dot->getFullyQualifiedName();
        EXPECT_EQ( "thisGroup.amount.get() * 2", linked->getExpression(0) ) << dot->getFullyQualifiedName();
        EXPECT_EQ( 14, linked->getValue() ) << dot->getFullyQualifiedName();
    }

    // A copy of node in the project, as NodeGraphPrivate::pasteNode() makes it for a paste, a duplicate, a clone or
    // Ctrl+G (without the connections and links, which the GUI restores)
    static NodePtr pasteCopy(const NodeSerializationPtr& serialization,
                             const NodeCollectionPtr& group)
    {
        bool madeByScript = false;
        CreateNodeArgs args(NodeCollectionSerialization::getPluginIDForCopy(*serialization, &madeByScript), group);
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<int>(kCreateNodeArgsPropPluginVersion, serialization->getPluginMajorVersion(), 0);
        args.setProperty<int>(kCreateNodeArgsPropPluginVersion, serialization->getPluginMinorVersion(), 1);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        const NodePtr node = group->getApplication()->createNode(args);
        const NodeGroupPtr isGroup = node ? std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance() ) : NodeGroupPtr();
        if (isGroup && !madeByScript) {
            for (const NodeSerializationPtr& child : serialization->getNodesCollection()) {
                pasteCopy(child, isGroup);
            }
        }

        return node;
    }

    // A copy of node, pasted in the project
    static NodePtr copyOf(const NodePtr& node)
    {
        const NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(node);

        return pasteCopy( serialization, appPTR->getTopLevelInstance()->getProject() );
    }

    // Saves the loaded project in name (as text, or as a Python script): its contents
    QByteArray saveAgain(const QString& name,
                         ProjectFileFormatEnum format = eProjectFileFormatText)
    {
        QString savedPath;
        if ( !appPTR->getTopLevelInstance()->getProject()->saveProject(_dir, name, &savedPath, format) ) {
            ADD_FAILURE() << "could not save " << name.toStdString();
        }

        return NatronTest::readFile(_dir + name);
    }

    QTemporaryDir _tmpDir; // destroyed after _env, which takes it off the Python path
    QString _dir;
    std::unique_ptr<NatronTest::ScopedPyPlugTestEnv> _env;
    NatronTest::ProjectResetScope _reset;

private:
    [[nodiscard]] static bool forget(const std::string& module)
    {
        std::string err;
        const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys, importlib\n"
                                                                                         "sys.modules.pop('" + module + "', None)\n"
                                                                                         "importlib.invalidate_caches()\n", &err, 0);
        if (!ok) {
            ADD_FAILURE() << "forgetting the module " << module << ": " << err;
        }

        return ok;
    }
};

QByteArray
savedVersion(int version)
{
    return "<PythonModuleVersion>" + QByteArray::number(version) + "</PythonModuleVersion>";
}

QByteArray
savedPluginID(const std::string& pluginID)
{
    return "<Plugin_id>" + QByteArray( pluginID.c_str() ) + "</Plugin_id>";
}
} // anonymous namespace

// A project saved by this Natron with version 1 of a PyPlug, loaded where version 2 is installed: the node is the
// Group saved in the project, PyPlug version 1, which the load lists, and it is saved again as version 1.
TEST_F(PyPlugSavedVersion, NewerInstalledVersionKeepsSavedVersion)
{
    const std::string id = "net.natron.test.SavedVersionNewer";
    const std::string module = "NatronTestSavedVersionNewer";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("newer.ntp");
    const QByteArray contents = saveProjectWith(id, name, 1);
    ASSERT_EQ( 1, contents.count( savedVersion(1) ) ) << contents.constData();
    ASSERT_TRUE( install(id, module, 2) );

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_EQ( id, node->getPluginID() );
    EXPECT_EQ( 1, node->getMajorVersion() );
    EXPECT_TRUE( node->isPyPlugFromSavedGroup() );
    EXPECT_TRUE( bool( child(node, "madeByV1") ) ) << output;
    EXPECT_FALSE( bool( child(node, "madeByV2") ) ) << output;
    expectEditedValues(node, 1);
    const std::string listed = node->getFullyQualifiedName() + " (" + id + "): uses version 1, saved in the project; version 2 is installed.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;
    // nothing was updated: no question either (the background app answered yes to it, and the project changed)
    EXPECT_EQ( std::string::npos, output.find("QUESTION ASKED") ) << output;
    EXPECT_EQ( std::string::npos, output.find("the project uses the updated PyPlugs") ) << output;

    const QByteArray saved = saveAgain( QString::fromUtf8("newer-saved.ntp") );
    EXPECT_EQ( 1, saved.count( savedVersion(1) ) ) << saved.constData();
    EXPECT_EQ( 1, saved.count( savedPluginID(id) ) ) << saved.constData();
    // and loaded again the same way
    const NodePtr reloaded = load(QString::fromUtf8("newer-saved.ntp"), &output);
    ASSERT_TRUE( bool(reloaded) );
    EXPECT_EQ( 1, reloaded->getMajorVersion() );
    EXPECT_TRUE( bool( child(reloaded, "madeByV1") ) ) << output;
    expectEditedValues(reloaded, 1);
}

// The same project and PyPlugs with "Load PyPlugs in projects from .py if possible" off: the Group saved in the
// project, with its saved version (it got the installed one)
TEST_F(PyPlugSavedVersion, PreferenceOffKeepsSavedVersion)
{
    const std::string id = "net.natron.test.SavedVersionPreferenceOff";
    const std::string module = "NatronTestSavedVersionPreferenceOff";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("preference-off.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name, 1).count( savedVersion(1) ) );
    ASSERT_TRUE( install(id, module, 2) );
    _env->setLoadFromPyFile(false);

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_EQ( id, node->getPluginID() );
    EXPECT_EQ( 1, node->getMajorVersion() );
    EXPECT_TRUE( bool( child(node, "madeByV1") ) ) << output;
    expectEditedValues(node, 1);
    EXPECT_EQ( 1, saveAgain( QString::fromUtf8("preference-off-saved.ntp") ).count( savedVersion(1) ) );
}

// A project saved with version 2 of a PyPlug, loaded where version 1 is installed: the Group saved in the project,
// version 2, which the load lists
TEST_F(PyPlugSavedVersion, OlderInstalledVersionKeepsSavedVersion)
{
    const std::string id = "net.natron.test.SavedVersionOlder";
    const std::string module = "NatronTestSavedVersionOlder";
    ASSERT_TRUE( install(id, module, 2) );
    const QString name = QString::fromUtf8("older.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name, 2).count( savedVersion(2) ) );
    ASSERT_TRUE( install(id, module, 1) );

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_EQ( id, node->getPluginID() );
    EXPECT_EQ( 2, node->getMajorVersion() );
    EXPECT_TRUE( bool( child(node, "madeByV2") ) ) << output;
    EXPECT_FALSE( bool( child(node, "madeByV1") ) ) << output;
    expectEditedValues(node, 2);
    const std::string listed = node->getFullyQualifiedName() + " (" + id + "): uses version 2, saved in the project; version 1 is installed.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;
}

// Regression test (#2993): a copy of a PyPlug node made by Natron 2.5 (through the system clipboard, as a version 15
// NodeSerialization), which didn't save the whole Group of a PyPlug, is pasted as 2.5 pasted it: made by the installed
// script, here version 2, not as the copied Group of version 1.
TEST_F(PyPlugSavedVersion, CopyFromNatron25IsMadeByTheInstalledScript)
{
    const std::string id = "net.natron.test.SavedVersionCopy25";
    const std::string module = "NatronTestSavedVersionCopy25";
    ASSERT_TRUE( install(id, module, 1) );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    const ProjectPtr project = app->getProject();
    project->resetProject();
    CreateNodeArgs args( id, project );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    const NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    std::stringstream saved;
    {
        NodeSerialization serialization(node);
        boost::archive::xml_oarchive archive(saved);
        archive << boost::serialization::make_nvp("Node", serialization);
    }
    // the copy as 2.5 wrote it: version 15, without the fields of the later versions
    std::string copied = saved.str();
    const std::string version = "version=\"" + std::to_string(NODE_SERIALIZATION_CURRENT_VERSION) + "\"";
    const std::string::size_type at = copied.find(version, copied.find("<Node "));
    ASSERT_NE(std::string::npos, at) << copied;
    copied.replace( at, version.size(), "version=\"15\"" );
    copied = std::regex_replace( copied, std::regex("<(ConvertedPyPlug[A-Za-z]*|SubGraphEditable)>[^<]*</\\1>|<(ConvertedPyPlug[A-Za-z]*|SubGraphEditable)/>"), std::string() );
    ASSERT_EQ(std::string::npos, copied.find("ConvertedPyPlug")) << copied;

    ASSERT_TRUE( install(id, module, 2) );
    const NodeSerializationPtr serialization = std::make_shared<NodeSerialization>();
    {
        std::stringstream in(copied);
        boost::archive::xml_iarchive archive(in);
        archive >> boost::serialization::make_nvp("Node", *serialization);
    }
    EXPECT_FALSE( serialization->isSavedByNatron26OrLater() );
    const NodePtr copy = pasteCopy(serialization, project);
    ASSERT_TRUE( bool(copy) );
    EXPECT_TRUE( copy->isPyPlug() );
    EXPECT_FALSE( copy->isPyPlugFromSavedGroup() );
    EXPECT_EQ( 2, copy->getMajorVersion() );
    EXPECT_TRUE( bool( child(copy, "madeByV2") ) );
    EXPECT_FALSE( bool( child(copy, "madeByV1") ) );
}

// A copy of a PyPlug node loaded from its saved Group, version 1, where version 2 is installed: the copy is that
// Group too, with the copied nodes and values, not the installed version (#2950)
TEST_F(PyPlugSavedVersion, CopyKeepsVersionOfCopiedNode)
{
    const std::string id = "net.natron.test.SavedVersionCopy";
    const std::string module = "NatronTestSavedVersionCopy";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("copy.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name, 1).count( savedVersion(1) ) );
    ASSERT_TRUE( install(id, module, 2) );

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    const NodePtr copy = copyOf(node);
    ASSERT_TRUE( bool(copy) );
    EXPECT_TRUE( copy->isPyPlug() );
    EXPECT_TRUE( copy->isPyPlugFromSavedGroup() );
    EXPECT_EQ( id, copy->getPluginID() );
    EXPECT_EQ( 1, copy->getMajorVersion() );
    EXPECT_TRUE( bool( child(copy, "madeByV1") ) );
    EXPECT_FALSE( bool( child(copy, "madeByV2") ) );
    const KnobIntPtr amount = std::dynamic_pointer_cast<KnobInt>( copy->getKnobByName("amount") );
    ASSERT_TRUE( bool(amount) );
    EXPECT_EQ( 7, amount->getValue() );

    // a node of the installed version is copied by the installed script, which makes its nodes
    CreateNodeArgs args( id, appPTR->getTopLevelInstance()->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    const NodePtr fresh = appPTR->getTopLevelInstance()->createNode(args);
    ASSERT_TRUE( bool(fresh) );
    EXPECT_EQ( 2, fresh->getMajorVersion() );
    const NodePtr freshCopy = copyOf(fresh);
    ASSERT_TRUE( bool(freshCopy) );
    EXPECT_TRUE( freshCopy->isPyPlug() );
    EXPECT_FALSE( freshCopy->isPyPlugFromSavedGroup() );
    EXPECT_EQ( 2, freshCopy->getMajorVersion() );
    NodeGroup* freshGroup = freshCopy->isEffectGroup();
    ASSERT_TRUE(freshGroup);
    // made once, by the script: the copied nodes are not created again on top of them
    EXPECT_EQ( 3u, freshGroup->getNodes().size() );
    EXPECT_TRUE( bool( child(freshCopy, "madeByV2") ) );
}

// A copy of a PyPlug node that is no longer installed: the copied Group, still that PyPlug (the paste failed)
TEST_F(PyPlugSavedVersion, CopyOfUninstalledPyPlugKeepsIt)
{
    const std::string id = "net.natron.test.SavedVersionCopyUninstalled";
    const std::string module = "NatronTestSavedVersionCopyUninstalled";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("copy-uninstalled.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name, 1).count( savedVersion(1) ) );
    ASSERT_TRUE( uninstall(module) );

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    const NodePtr copy = copyOf(node);
    ASSERT_TRUE( bool(copy) );
    EXPECT_TRUE( copy->isPyPlug() );
    EXPECT_EQ( id, copy->getPluginID() );
    EXPECT_EQ( 1, copy->getMajorVersion() );
    EXPECT_TRUE( bool( child(copy, "madeByV1") ) );
}

// A project saved as a Python script with a PyPlug node loaded from its saved Group (another version installed, or
// none): the script makes it as a Group with its nodes, then that PyPlug, and the load keeps its version and values
// (it created the installed version, or failed when none was installed)
TEST_F(PyPlugSavedVersion, PythonProjectKeepsSavedVersion)
{
    const std::string id = "net.natron.test.SavedVersionPython";
    const std::string module = "NatronTestSavedVersionPython";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("python.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name, 1).count( savedVersion(1) ) );
    ASSERT_TRUE( install(id, module, 2) );

    std::string output;
    ASSERT_TRUE( bool( load(name, &output) ) );
    const QByteArray script = saveAgain(QString::fromUtf8("python.py"), eProjectFileFormatPython);
    EXPECT_NE( -1, script.indexOf("setSavedGroupPyPlug(") ) << script.constData();

    for (bool installed : { true, false }) {
        if (!installed) {
            ASSERT_TRUE( uninstall(module) );
        }
        const NodePtr node = load(QString::fromUtf8("python.py"), &output);
        ASSERT_TRUE( bool(node) ) << (installed ? "installed" : "not installed");
        EXPECT_TRUE( node->isPyPlug() ) << output;
        EXPECT_TRUE( node->isPyPlugFromSavedGroup() ) << output;
        EXPECT_EQ( id, node->getPluginID() );
        EXPECT_EQ( 1, node->getMajorVersion() );
        EXPECT_FALSE( bool( child(node, "madeByV2") ) ) << output;
        expectEditedValues(node, 1);
        const QByteArray saved = saveAgain( QString::fromUtf8("python-saved.ntp") );
        EXPECT_EQ( 1, saved.count( savedVersion(1) ) ) << saved.constData();
        EXPECT_EQ( 1, saved.count( savedPluginID(id) ) ) << saved.constData();
    }
}

// A project saved by this Natron with a PyPlug that is no longer installed: the node is the Group saved in the
// project, still that PyPlug (it was a Group that the next save wrote without its PyPlug, with an error).
TEST_F(PyPlugSavedVersion, UninstalledPyPlugKeepsSavedVersion)
{
    const std::string id = "net.natron.test.SavedVersionUninstalled";
    const std::string module = "NatronTestSavedVersionUninstalled";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("uninstalled.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name).count( savedVersion(1) ) );
    ASSERT_TRUE( uninstall(module) );

    const int dropErrors = NatronTest::errorLogCount("saving the project would drop the PyPlug");
    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_EQ( id, node->getPluginID() );
    EXPECT_EQ( 1, node->getMajorVersion() );
    EXPECT_TRUE( bool( child(node, "madeByV1") ) ) << output;
    EXPECT_EQ( dropErrors, NatronTest::errorLogCount("saving the project would drop the PyPlug") ) << output;
    const std::string listed = node->getFullyQualifiedName() + " (" + id + "): uses version 1, saved in the project; the PyPlug is not installed or can't be imported.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;

    const QByteArray saved = saveAgain( QString::fromUtf8("uninstalled-saved.ntp") );
    EXPECT_EQ( 1, saved.count( savedVersion(1) ) ) << saved.constData();
    EXPECT_EQ( 1, saved.count( savedPluginID(id) ) ) << saved.constData();
}

// A PyPlug inside a PyPlug, whose installed version is not the saved one: the script of the outer one, installed with
// the saved version, would make the installed version of the inner one, so the outer node is the Group saved in the
// project too, which has the inner node of the saved version.
TEST_F(PyPlugSavedVersion, NestedPyPlugKeepsSavedVersion)
{
    const std::string innerID = "net.natron.test.SavedVersionInner";
    const std::string innerModule = "NatronTestSavedVersionInner";
    const std::string outerID = "net.natron.test.SavedVersionOuter";
    const std::string outerModule = "NatronTestSavedVersionOuter";
    ASSERT_TRUE( install(innerID, innerModule, 1) );
    ASSERT_TRUE( install(outerID, outerModule, 1, innerID) );
    const QString name = QString::fromUtf8("nested.ntp");
    ASSERT_EQ( 2, saveProjectWith(outerID, name).count( savedVersion(1) ) );
    ASSERT_TRUE( install(innerID, innerModule, 2) );

    std::string output;
    const NodePtr outer = load(name, &output);
    ASSERT_TRUE( bool(outer) );
    EXPECT_EQ( outerID, outer->getPluginID() );
    EXPECT_EQ( 1, outer->getMajorVersion() );
    const NodePtr inner = child(outer, "inner");
    ASSERT_TRUE( bool(inner) ) << output;
    EXPECT_TRUE( inner->isPyPlug() ) << output;
    EXPECT_EQ( innerID, inner->getPluginID() );
    EXPECT_EQ( 1, inner->getMajorVersion() );
    EXPECT_TRUE( bool( child(inner, "madeByV1") ) ) << output;
    EXPECT_FALSE( bool( child(inner, "madeByV2") ) ) << output;
    // only the inner one has another installed version
    const std::string listed = inner->getFullyQualifiedName() + " (" + innerID + "): uses version 1, saved in the project; version 2 is installed.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;
    EXPECT_EQ( std::string::npos, output.find(" (" + outerID + "): ") ) << output;
}

// A project saved by Natron 2.5, which didn't save the whole Group of a PyPlug node: the installed version, as 2.5
// loaded it, which the load lists; the project is modified, for the user to save it with that version (#2424).
TEST_F(PyPlugSavedVersion, ProjectSavedBy25UsesInstalledVersion)
{
    const std::string id = "net.natron.test.SavedVersion25";
    const std::string module = "NatronTestSavedVersion25";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("natron25.ntp");
    QByteArray contents = saveProjectWith(id, name);
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&contents) ) << contents.constData();
    ASSERT_TRUE( NatronTest::writeFile(_dir + name, contents) );
    ASSERT_TRUE( install(id, module, 2) );

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_EQ( 2, node->getMajorVersion() );
    EXPECT_TRUE( bool( child(node, "madeByV2") ) ) << output;
    EXPECT_FALSE( bool( child(node, "madeByV1") ) ) << output;
    const std::string listed = node->getFullyQualifiedName() + " (" + id + "): uses the installed version 2; the project, saved by a Natron older than 2.6, has version 1.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;
    EXPECT_EQ( std::string::npos, output.find("QUESTION ASKED") ) << output;
    EXPECT_FALSE( appPTR->getTopLevelInstance()->getProject()->isSaveUpToDate() );
}

// Whether a project has the whole Group of a PyPlug node is told by the node's archive, as for a copy
// (getPluginIDForCopy()), not by the version in the project's header: nodes that Natron 2.6 saved, under a header that
// says 2.5, keep their saved Group and version. The load took the header's version, so that the node silently became
// the installed version (found by the week review of 2026-12-20, #2078).
TEST_F(PyPlugSavedVersion, NodesSavedBy26KeepTheirGroupWhateverTheHeader)
{
    const std::string id = "net.natron.test.SavedVersionHeader";
    const std::string module = "NatronTestSavedVersionHeader";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("header25.ntp");
    QByteArray contents = saveProjectWith(id, name, 1);
    ASSERT_TRUE( NatronTest::markHeaderSavedByNatron25(&contents) ) << contents.constData();
    ASSERT_TRUE( NatronTest::writeFile(_dir + name, contents) );
    ASSERT_TRUE( install(id, module, 2) );

    std::string output;
    const NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_EQ( 1, node->getMajorVersion() ) << output;
    EXPECT_TRUE( node->isPyPlugFromSavedGroup() );
    EXPECT_TRUE( bool( child(node, "madeByV1") ) ) << output;
    EXPECT_FALSE( bool( child(node, "madeByV2") ) ) << output;
    expectEditedValues(node, 1);
}

// A project saved as a Python script with a PyPlug node made by its installed script: the script writes it as its
// Group, with its nodes and values, so that the project loads with the saved version whether that version, another one
// or none is installed; the load lists the node when the saved version is not installed. So does a PyPlug inside it.
TEST_F(PyPlugSavedVersion, PythonProjectKeepsVersionOfScriptMadePyPlug)
{
    const std::string id = "net.natron.test.SavedVersionPythonScript";
    const std::string module = "NatronTestSavedVersionPythonScript";
    ASSERT_TRUE( install(id, module, 1) );
    const QString name = QString::fromUtf8("python-script.ntp");
    ASSERT_EQ( 1, saveProjectWith(id, name, 1).count( savedVersion(1) ) );
    std::string output;
    const NodePtr made = load(name, &output);
    ASSERT_TRUE( bool(made) );
    ASSERT_FALSE( made->isPyPlugFromSavedGroup() ) << output;
    const QString pyName = QString::fromUtf8("python-script.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);
    EXPECT_EQ( 1, script.count("setSavedGroupPyPlug(") ) << script.constData();
    EXPECT_EQ( -1, script.indexOf( QByteArray("createNode(\"") + id.c_str() ) ) << script.constData();

    for (int installed : { 1, 2, -1 }) {
        if (installed == 2) {
            ASSERT_TRUE( install(id, module, 2) );
        } else if (installed == -1) {
            ASSERT_TRUE( uninstall(module) );
        }
        const NodePtr node = load(pyName, &output);
        ASSERT_TRUE( bool(node) ) << installed;
        EXPECT_TRUE( node->isPyPlug() ) << output;
        EXPECT_EQ( id, node->getPluginID() );
        EXPECT_EQ( 1, node->getMajorVersion() );
        EXPECT_FALSE( bool( child(node, "madeByV2") ) ) << output;
        expectEditedValues(node, 1);
        const std::string listedAs = node->getFullyQualifiedName() + " (" + id + "): ";
        if (installed == 1) {
            EXPECT_EQ( std::string::npos, output.find(listedAs) ) << output;
            // the reloaded node is written as the node that its script made was
            EXPECT_EQ( script, saveAgain(pyName, eProjectFileFormatPython) );
        } else if (installed == 2) {
            EXPECT_NE( std::string::npos, output.find(listedAs + "uses version 1, saved in the project; version 2 is installed.") ) << output;
        } else {
            EXPECT_NE( std::string::npos, output.find(listedAs + "uses version 1, saved in the project; the PyPlug is not installed or can't be imported.") ) << output;
        }
        const QByteArray saved = saveAgain( QString::fromUtf8("python-script-saved.ntp") );
        EXPECT_EQ( 1, saved.count( savedVersion(1) ) ) << saved.constData();
        EXPECT_EQ( 1, saved.count( savedPluginID(id) ) ) << saved.constData();
    }
}

// A PyPlug inside a PyPlug, both made by their installed scripts, in a project saved as a Python script: both are
// written as their Groups, so the inner one keeps its version when another one is installed.
TEST_F(PyPlugSavedVersion, PythonProjectKeepsVersionOfNestedPyPlug)
{
    const std::string innerID = "net.natron.test.SavedVersionPythonInner";
    const std::string innerModule = "NatronTestSavedVersionPythonInner";
    const std::string outerID = "net.natron.test.SavedVersionPythonOuter";
    const std::string outerModule = "NatronTestSavedVersionPythonOuter";
    ASSERT_TRUE( install(innerID, innerModule, 1) );
    ASSERT_TRUE( install(outerID, outerModule, 1, innerID) );
    const QString name = QString::fromUtf8("python-nested.ntp");
    ASSERT_EQ( 2, saveProjectWith(outerID, name).count( savedVersion(1) ) );
    std::string output;
    ASSERT_TRUE( bool( load(name, &output) ) );
    const QString pyName = QString::fromUtf8("python-nested.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);
    EXPECT_EQ( 2, script.count("setSavedGroupPyPlug(") ) << script.constData();
    ASSERT_TRUE( install(innerID, innerModule, 2) );

    const NodePtr outer = load(pyName, &output);
    ASSERT_TRUE( bool(outer) );
    EXPECT_EQ( outerID, outer->getPluginID() );
    EXPECT_EQ( 1, outer->getMajorVersion() );
    const NodePtr inner = child(outer, "inner");
    ASSERT_TRUE( bool(inner) ) << output;
    EXPECT_EQ( innerID, inner->getPluginID() );
    EXPECT_EQ( 1, inner->getMajorVersion() );
    EXPECT_TRUE( bool( child(inner, "madeByV1") ) ) << output;
    EXPECT_FALSE( bool( child(inner, "madeByV2") ) ) << output;
    // only the inner one has another installed version
    const std::string listed = inner->getFullyQualifiedName() + " (" + innerID + "): uses version 1, saved in the project; version 2 is installed.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;
    EXPECT_EQ( std::string::npos, output.find(" (" + outerID + "): ") ) << output;
}

// The name of the function of a PyPlug in a script, per saved version (see Project::exportToPython())
static QByteArray
pyPlugFunction(const std::string& pluginID,
               int version)
{
    return "_natronPyPlug_" + QByteArray( pluginID.c_str() ).replace('.', '_') + "_v" + QByteArray::number(version);
}

// The Int parameter of node (null if none)
static KnobIntPtr
intKnob(const NodePtr& node,
        const std::string& name)
{
    return node ? std::dynamic_pointer_cast<KnobInt>( node->getKnobByName(name) ) : KnobIntPtr();
}

// A project saved as a Python script writes the Group of a PyPlug once per saved version and graph, in a function that
// each node of that PyPlug with that graph calls before it sets its own values: 20 nodes, of which the first one has
// other values in its graph (its own function, the first one defined) and the 6th one has a parameter that an alias
// outside it follows (its own function too); the other functions' nodes share one. A node whose own parameter gives
// values inside it, through an expression or an alias, calls it too. A node whose graph links to a node outside it, and
// an edited one, are written in full. The links and aliases to the nodes inside the Groups that the functions make are
// kept, and so is the saved version, whatever version is installed; the script saved again is the same.
TEST_F(PyPlugSavedVersion, PythonProjectWritesEachPyPlugVersionOnce)
{
    const std::string id = "net.natron.test.SavedVersionOnce";
    const std::string module = "NatronTestSavedVersionOnce";
    ASSERT_TRUE( install(id, module, 1, std::string(), true) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    // a Dot outside them, created first, with parameters linked to and from nodes in them
    const std::vector<NodePtr> dots = createNodes(PLUGINID_NATRON_DOT, 1, project);
    const std::vector<NodePtr> nodes = createNodes(id, 20, project);
    ASSERT_EQ( 1U, dots.size() );
    ASSERT_EQ( 20U, nodes.size() );
    const std::string dot = "app." + dots[0]->getScriptName();
    const auto node = [&](int i) {
        return "app." + nodes[i - 1]->getScriptName();
    };
    ASSERT_TRUE( runPython(dot + ".createIntParam('fromInside', 'From Inside').setValue(3)\n" +
                           dot + ".createIntParam('toInside', 'To Inside').slaveTo(" + node(2) + ".madeByV1.linked, 0, 0)\n" +
                           dot + ".createIntParam('aliasInside', 'Alias Inside')\n" +
                           node(1) + ".madeByV1.linked.setValue(5)\n" + // another value in its graph
                           node(4) + ".madeByV1.linked.slaveTo(" + dot + ".fromInside, 0, 0)\n" + // a link out of it
                           node(5) + ".amount.setValue(9)\n" + // its own value, which an expression reads inside it
                           node(6) + ".madeByV1.linked.setAsAlias(" + dot + ".aliasInside)\n" +
                           node(8) + ".shown.setValue(6)\n") ); // its own value, which an alias inside it has
    nodes[6]->setPyPlugEdited(true); // node 7: an edited Group
    const QString pyName = QString::fromUtf8("once.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);
    const QByteArray function = pyPlugFunction(id, 1);
    const QByteArray function2 = function + "_2";
    const QByteArray function3 = function + "_3";
    for (const QByteArray& f : { function, function2, function3 }) {
        EXPECT_EQ( 1, script.count("\ndef " + f + "(app, group):\n") ) << f.constData() << "\n" << script.constData();
    }
    EXPECT_EQ( 0, script.count("\ndef " + function + "_4(app, group):\n") ) << script.constData();
    // node 1, then the 16 nodes with the common graph, then node 6 (the alias changes how its parameter is written);
    // nodes 4 and 7 written in full
    EXPECT_EQ( 1, script.count("    " + function + "(app, lastNode)\n") ) << script.constData();
    EXPECT_EQ( 16, script.count("    " + function2 + "(app, lastNode)\n") ) << script.constData();
    EXPECT_EQ( 1, script.count("    " + function3 + "(app, lastNode)\n") ) << script.constData();
    EXPECT_EQ( 19, script.count("setSavedGroupPyPlug(") ) << script.constData();
    // in the three functions, and in nodes 4 and 7
    EXPECT_EQ( 5, script.count("lastNode.createIntParam(\"amount\", ") ) << script.constData();

    for (int installed : { 1, 2, -1 }) {
        if (installed == 2) {
            ASSERT_TRUE( install(id, module, 2) );
        } else if (installed == -1) {
            ASSERT_TRUE( uninstall(module) );
        }
        std::string output;
        std::map<std::string, NodePtr> loaded = loadAll(pyName, &output);
        ASSERT_EQ( 21U, loaded.size() ) << installed << output;
        const auto loadedNode = [&](int i) {
            return loaded[nodes[i - 1]->getScriptName()];
        };
        for (int i = 1; i <= 20; ++i) {
            const NodePtr n = loadedNode(i);
            ASSERT_TRUE( bool(n) ) << i;
            EXPECT_EQ( i != 7, n->isPyPlug() ) << i << output;
            EXPECT_EQ( id, (i != 7) ? n->getPluginID() : n->getPyPlugID() ) << i;
            EXPECT_EQ( 1, (i != 7) ? static_cast<int>( n->getMajorVersion() ) : n->getPyPlugMajorVersion() ) << i;
            EXPECT_TRUE( bool( child(n, "madeByV1") ) ) << i << output;
            EXPECT_FALSE( bool( child(n, "madeByV2") ) ) << i << output;
            const KnobIntPtr amount = intKnob(n, "amount");
            ASSERT_TRUE( bool(amount) ) << i;
            // (the PyPlug sets the default of "amount" after creating it: its value stays 0)
            EXPECT_EQ( (i == 5) ? 9 : 0, amount->getValue() ) << i;
            EXPECT_EQ( 1, amount->getDefaultValue(0) ) << i;
            const KnobIntPtr fromAmount = intKnob( child(n, "madeByV1"), "fromAmount" );
            const KnobIntPtr aliased = intKnob( child(n, "madeByV1"), "aliased" );
            ASSERT_TRUE(fromAmount && aliased) << i;
            EXPECT_EQ( (i == 5) ? 9 : 0, fromAmount->getValue() ) << i;
            EXPECT_EQ( (i == 8) ? 6 : 0, aliased->getValue() ) << i;
            EXPECT_EQ( intKnob(n, "shown"), aliased->getAliasMaster() ) << i;
        }
        const NodePtr loadedDot = loaded[dots[0]->getScriptName()];
        const KnobIntPtr linked2 = intKnob( child(loadedNode(2), "madeByV1"), "linked" );
        const KnobIntPtr linked1 = intKnob( child(loadedNode(1), "madeByV1"), "linked" );
        const KnobIntPtr linked4 = intKnob( child(loadedNode(4), "madeByV1"), "linked" );
        const KnobIntPtr linked6 = intKnob( child(loadedNode(6), "madeByV1"), "linked" );
        ASSERT_TRUE(loadedDot && linked1 && linked2 && linked4 && linked6);
        EXPECT_EQ( 5, linked1->getValue() );
        EXPECT_EQ( intKnob(loadedDot, "fromInside"), linked4->getMaster(0).second );
        EXPECT_EQ( 3, linked4->getValue() );
        EXPECT_EQ( linked2, intKnob(loadedDot, "toInside")->getMaster(0).second );
        EXPECT_EQ( linked6, intKnob(loadedDot, "aliasInside")->getAliasMaster() );
        // the saved version of each, whatever is installed
        EXPECT_EQ( script, saveAgain(pyName, eProjectFileFormatPython) ) << installed;
    }
}

// The function of a PyPlug inside another PyPlug's is written once too: the outer functions call it. An outer node
// whose inner PyPlug node has other values (the first one) has its own outer function, which calls the same inner
// function.
TEST_F(PyPlugSavedVersion, PythonProjectWritesNestedPyPlugVersionsOnce)
{
    const std::string innerID = "net.natron.test.SavedVersionOnceInner";
    const std::string innerModule = "NatronTestSavedVersionOnceInner";
    const std::string outerID = "net.natron.test.SavedVersionOnceOuter";
    const std::string outerModule = "NatronTestSavedVersionOnceOuter";
    ASSERT_TRUE( install(innerID, innerModule, 1) );
    ASSERT_TRUE( install(outerID, outerModule, 1, innerID) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const std::vector<NodePtr> nodes = createNodes(outerID, 3, project);
    ASSERT_EQ( 3U, nodes.size() );
    // the first one has another graph
    ASSERT_TRUE( runPython("app." + nodes[0]->getScriptName() + ".inner.amount.setValue(4)\n") );
    const QString pyName = QString::fromUtf8("once-nested.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);
    const QByteArray innerFunction = pyPlugFunction(innerID, 1);
    const QByteArray outerFunction = pyPlugFunction(outerID, 1);
    EXPECT_EQ( 1, script.count("\ndef " + innerFunction + "(app, group):\n") ) << script.constData();
    EXPECT_EQ( 1, script.count("\ndef " + outerFunction + "(app, group):\n") ) << script.constData();
    EXPECT_EQ( 1, script.count("\ndef " + outerFunction + "_2(app, group):\n") ) << script.constData();
    EXPECT_EQ( 0, script.count("\ndef " + innerFunction + "_2(app, group):\n") ) << script.constData();
    EXPECT_EQ( 1, script.count("    " + outerFunction + "(app, lastNode)\n") ) << script.constData();
    EXPECT_EQ( 2, script.count("    " + outerFunction + "_2(app, lastNode)\n") ) << script.constData();
    // in the two outer functions
    EXPECT_EQ( 2, script.count("    " + innerFunction + "(app, lastNode)\n") ) << script.constData();
    EXPECT_EQ( 5, script.count("setSavedGroupPyPlug(") ) << script.constData();
    ASSERT_TRUE( install(innerID, innerModule, 2) );

    std::string output;
    std::map<std::string, NodePtr> loaded = loadAll(pyName, &output);
    ASSERT_EQ( 3U, loaded.size() ) << output;
    for (int i = 0; i < 3; ++i) {
        const NodePtr outer = loaded[nodes[i]->getScriptName()];
        ASSERT_TRUE( bool(outer) ) << i;
        EXPECT_EQ( outerID, outer->getPluginID() );
        EXPECT_EQ( 1, outer->getMajorVersion() );
        const NodePtr inner = child(outer, "inner");
        ASSERT_TRUE( bool(inner) ) << i << output;
        EXPECT_TRUE( inner->isPyPlug() ) << i;
        EXPECT_EQ( innerID, inner->getPluginID() );
        EXPECT_EQ( 1, inner->getMajorVersion() ) << i;
        EXPECT_TRUE( bool( child(inner, "madeByV1") ) ) << i << output;
        EXPECT_FALSE( bool( child(inner, "madeByV2") ) ) << i << output;
        ASSERT_TRUE( bool( intKnob(inner, "amount") ) ) << i;
        EXPECT_EQ( (i == 0) ? 4 : 0, intKnob(inner, "amount")->getValue() ) << i;
    }
    EXPECT_EQ( script, saveAgain(pyName, eProjectFileFormatPython) );
}

// A project saved as a Python script writes the links after all its nodes, naming them by their paths: the links from
// nodes inside PyPlug nodes to a node that the script creates after them, and to nodes in an earlier and in a later
// Group, are kept (the script failed with UnboundLocalError, or NameError, and the project didn't load).
TEST_F(PyPlugSavedVersion, PythonProjectLinksToNodesCreatedLater)
{
    const std::string id = "net.natron.test.SavedVersionLater";
    const std::string module = "NatronTestSavedVersionLater";
    ASSERT_TRUE( install(id, module, 1) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const std::string groupID = PLUGINID_NATRON_GROUP;
    const std::string dotID = PLUGINID_NATRON_DOT;
    ASSERT_TRUE( runPython("def make(pluginID, name, group=app):\n"
                           "    node = app.createNode(pluginID, -1, group)\n"
                           "    node.setScriptName(name)\n"
                           "    return node\n"
                           "earlier = make('" + groupID + "', 'Earlier')\n"
                           "inEarlier = make('" + dotID + "', 'Target', earlier)\n"
                           "pyPlugs = [make('" + id + "', 'P%d' % i) for i in (1, 2, 3)]\n"
                           "later = make('" + groupID + "', 'Later')\n"
                           "inLater = make('" + dotID + "', 'Target', later)\n"
                           "last = make('" + dotID + "', 'T')\n"
                           "for node, value in ((inEarlier, 1), (inLater, 2), (last, 3)):\n"
                           "    node.createIntParam('target', 'Target').setValue(value)\n"
                           "for pyPlug, target in zip(pyPlugs, (last, inEarlier, inLater)):\n"
                           "    assert pyPlug.getNode('madeByV1').getParam('linked').slaveTo(target.getParam('target'), 0, 0)\n") );
    const QString pyName = QString::fromUtf8("later.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);

    std::string output;
    std::map<std::string, NodePtr> loaded = loadAll(pyName, &output);
    ASSERT_EQ( 6U, loaded.size() ) << output << script.constData();
    const KnobIntPtr last = intKnob(loaded["T"], "target");
    const KnobIntPtr inEarlier = intKnob( child(loaded["Earlier"], "Target"), "target" );
    const KnobIntPtr inLater = intKnob( child(loaded["Later"], "Target"), "target" );
    ASSERT_TRUE(last && inEarlier && inLater) << output;
    const std::pair<std::string, KnobIntPtr> links[] = { { "P1", last }, { "P2", inEarlier }, { "P3", inLater } };
    for (const std::pair<std::string, KnobIntPtr>& link : links) {
        ASSERT_TRUE( bool(loaded[link.first]) ) << link.first;
        EXPECT_TRUE( loaded[link.first]->isPyPlug() ) << link.first;
        const KnobIntPtr linked = intKnob( child(loaded[link.first], "madeByV1"), "linked" );
        ASSERT_TRUE( bool(linked) ) << link.first;
        EXPECT_EQ( link.second, linked->getMaster(0).second ) << link.first;
        EXPECT_EQ( link.second->getValue(), linked->getValue() ) << link.first;
    }
    EXPECT_EQ( script, saveAgain(pyName, eProjectFileFormatPython) );
}

// A Python project writes the Roto nodes after the other nodes (they may use the tracks of a Tracker): a link from a
// node of a Group created before the Roto node to a parameter of that Roto node, which the script creates later, is
// kept (the script failed with NameError, #3001). The Roto node needs openfx-misc's Roto plug-in.
TEST_F(PyPlugSavedVersion, PythonProjectLinksToRotoNode)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO }, "openfx-misc") ) {
        return;
    }
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const std::string groupID = PLUGINID_NATRON_GROUP;
    const std::string dotID = PLUGINID_NATRON_DOT;
    const std::string rotoID = PLUGINID_NATRON_ROTO;
    ASSERT_TRUE( runPython("roto = app.createNode('" + rotoID + "')\n"
                           "assert roto is not None and roto.setScriptName('Roto')\n"
                           "group = app.createNode('" + groupID + "')\n"
                           "assert group.setScriptName('G')\n"
                           "source = app.createNode('" + dotID + "', -1, group)\n"
                           "assert source.setScriptName('Source')\n"
                           "source.createIntParam('linked', 'Linked')\n"
                           "roto.createIntParam('amount', 'Amount').setValue(4)\n"
                           "assert source.getParam('linked').slaveTo(roto.getParam('amount'), 0, 0)\n") );
    const QString pyName = QString::fromUtf8("roto-link.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);
    ASSERT_LT( script.indexOf("\"Source\""), script.indexOf("\"Roto\"") ) << "the script must create the Roto node last: " << script.constData();

    std::string output;
    std::map<std::string, NodePtr> loaded = loadAll(pyName, &output);
    ASSERT_EQ( 2U, loaded.size() ) << output << script.constData();
    const KnobIntPtr amount = intKnob(loaded["Roto"], "amount");
    const KnobIntPtr source = intKnob( child(loaded["G"], "Source"), "linked" );
    ASSERT_TRUE(amount && source) << output;
    EXPECT_EQ( amount, source->getMaster(0).second );
    EXPECT_EQ( 4, source->getValue() );
    EXPECT_EQ( script, saveAgain(pyName, eProjectFileFormatPython) );
}

// The variables of a Python project don't collide with the script names of its nodes: nodes named group and groupTb
// at the top level, and group inside the Group GA, which has a Group GA2 inside it, keep their connections and the
// links to them, with the node Tb inside the Group GB (groupgroup, groupgroupTb and groupgroupgroup in the variable
// names of the scripts of earlier builds)
TEST_F(PyPlugSavedVersion, PythonProjectNodesNamedGroup)
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const std::string groupID = PLUGINID_NATRON_GROUP;
    const std::string dotID = PLUGINID_NATRON_DOT;
    ASSERT_TRUE( runPython("def make(pluginID, name, group=app, value=None):\n"
                           "    node = app.createNode(pluginID, -1, group)\n"
                           "    node.setScriptName(name)\n"
                           "    if value is not None:\n"
                           "        node.createIntParam('target', 'Target').setValue(value)\n"
                           "    return node\n"
                           "top = make('" + dotID + "', 'group', value=21)\n"
                           "topTb = make('" + dotID + "', 'groupTb', value=7)\n"
                           "ga = make('" + groupID + "', 'GA')\n"
                           "inGa = make('" + dotID + "', 'group', ga, 5)\n"
                           "ga2 = make('" + groupID + "', 'GA2', ga)\n"
                           "deep = make('" + dotID + "', 'Tdeep', ga2, 0)\n"
                           "sinkGa = make('" + dotID + "', 'Sink', ga)\n"
                           "assert sinkGa.connectInput(0, inGa)\n"
                           "gb = make('" + groupID + "', 'GB')\n"
                           "make('" + dotID + "', 'Tb', gb, 99)\n"
                           "sinkA = make('" + dotID + "', 'SinkA')\n"
                           "assert sinkA.connectInput(0, top)\n"
                           "sinkB = make('" + dotID + "', 'SinkB')\n"
                           "assert sinkB.connectInput(0, topTb)\n"
                           "links = make('" + dotID + "', 'L')\n"
                           "for name, target in (('l1', top), ('l2', topTb)):\n"
                           "    assert links.createIntParam(name, name).slaveTo(target.getParam('target'), 0, 0)\n"
                           "assert deep.getParam('target').slaveTo(top.getParam('target'), 0, 0)\n") );
    const QString pyName = QString::fromUtf8("named-group.py");
    const QByteArray script = saveAgain(pyName, eProjectFileFormatPython);

    std::string output;
    std::map<std::string, NodePtr> loaded = loadAll(pyName, &output);
    ASSERT_EQ( 7U, loaded.size() ) << output << script.constData();
    const NodePtr top = loaded["group"];
    const NodePtr topTb = loaded["groupTb"];
    const NodePtr inGa = child(loaded["GA"], "group");
    ASSERT_TRUE(top && topTb && inGa && loaded["SinkA"] && loaded["SinkB"] && loaded["L"]) << output << script.constData();
    EXPECT_EQ( top, loaded["SinkA"]->getInput(0) ) << script.constData();
    EXPECT_EQ( topTb, loaded["SinkB"]->getInput(0) ) << script.constData();
    const NodePtr sinkGa = child(loaded["GA"], "Sink");
    ASSERT_TRUE( bool(sinkGa) );
    EXPECT_EQ( inGa, sinkGa->getInput(0) ) << script.constData();
    const KnobIntPtr target = intKnob(top, "target");
    const KnobIntPtr targetTb = intKnob(topTb, "target");
    const KnobIntPtr l1 = intKnob(loaded["L"], "l1");
    const KnobIntPtr l2 = intKnob(loaded["L"], "l2");
    const KnobIntPtr deep = intKnob( child(child(loaded["GA"], "GA2"), "Tdeep"), "target" );
    ASSERT_TRUE(target && targetTb && l1 && l2 && deep) << script.constData();
    EXPECT_EQ( target, l1->getMaster(0).second ) << script.constData();
    EXPECT_EQ( 21, l1->getValue() );
    EXPECT_EQ( targetTb, l2->getMaster(0).second ) << script.constData();
    EXPECT_EQ( 7, l2->getValue() );
    EXPECT_EQ( target, deep->getMaster(0).second ) << script.constData();
    const KnobIntPtr inGb = intKnob( child(loaded["GB"], "Tb"), "target" );
    ASSERT_TRUE( bool(inGb) ) << script.constData();
    EXPECT_EQ( 99, inGb->getValue() );
    EXPECT_EQ( script, saveAgain(pyName, eProjectFileFormatPython) );
}

// A project saved with a PyPlug, loaded where its script's file name is another PyPlug (another ID): that PyPlug is
// not installed, which the load lists, and the node keeps the saved script, not the other PyPlug's (a .ntp project,
// saved on another machine, the Python project saved from it, and the .ntp project saved here, which has the file
// name of the script only)
TEST_F(PyPlugSavedVersion, OtherPyPlugOfTheSameFileNameIsNotInstalled)
{
    const std::string id = "net.natron.test.SavedVersionSameFile";
    const std::string otherID = "net.natron.test.SavedVersionSameFileOther";
    const std::string module = "NatronTestSavedVersionSameFile";
    ASSERT_TRUE( install(id, module, 1) );
    const QByteArray scriptPath = ( _dir + QString::fromUtf8( module.c_str() ) + QString::fromUtf8(".py") ).toUtf8();
    const QByteArray otherMachinePath = "/natron-test-other-machine/" + QByteArray( module.c_str() ) + ".py";
    QByteArray ntp = saveProjectWith( id, QString::fromUtf8("same.ntp") );
    // this machine's script, saved by its file name (pyPlugModuleToSave()): kept as same-name.ntp
    const QByteArray savedName = "<PythonModule>" + QByteArray( module.c_str() ) + ".py</PythonModule>";
    ASSERT_EQ( 1, ntp.count(savedName) ) << ntp.constData();
    EXPECT_EQ( -1, ntp.indexOf(scriptPath) ) << ntp.constData();
    ASSERT_TRUE( NatronTest::writeFile(_dir + QString::fromUtf8("same-name.ntp"), ntp) );
    ntp.replace(savedName, "<PythonModule>" + otherMachinePath + "</PythonModule>");
    ASSERT_TRUE( NatronTest::writeFile(_dir + QString::fromUtf8("same.ntp"), ntp) );
    std::string output;
    ASSERT_TRUE( bool( load(QString::fromUtf8("same.ntp"), &output) ) );
    saveAgain(QString::fromUtf8("same.py"), eProjectFileFormatPython);
    ASSERT_TRUE( install(otherID, module, 2) );

    for (const char * name : { "same.ntp", "same.py", "same-name.ntp" }) {
        const NodePtr node = load(QString::fromUtf8(name), &output);
        ASSERT_TRUE( bool(node) ) << name;
        EXPECT_TRUE( node->isPyPlug() ) << name << output;
        EXPECT_EQ( id, node->getPluginID() ) << name;
        EXPECT_EQ( 1, node->getMajorVersion() ) << name;
        EXPECT_TRUE( bool( child(node, "madeByV1") ) ) << name << output;
        const std::string listed = node->getFullyQualifiedName() + " (" + id + "): uses version 1, saved in the project; the PyPlug is not installed or can't be imported.";
        EXPECT_NE( std::string::npos, output.find(listed) ) << name << output;
        const QByteArray saved = saveAgain( QString::fromUtf8("same-saved.ntp") );
        EXPECT_EQ( 1, saved.count( savedPluginID(id) ) ) << name << saved.constData();
        EXPECT_EQ( -1, saved.indexOf(scriptPath) ) << name << saved.constData();
    }
}

// Export as PyPlug writes the PyPlug nodes of the exported Group as the project does: one function per saved version,
// which the nodes that the exported PyPlug creates call, and they keep that version when another one is installed.
TEST_F(PyPlugSavedVersion, ExportedPyPlugWritesEachPyPlugVersionOnce)
{
    const std::string id = "net.natron.test.SavedVersionOnceExported";
    const std::string module = "NatronTestSavedVersionOnceExported";
    const std::string exportedID = "net.natron.test.SavedVersionOnceExport";
    const std::string exportedModule = "NatronTestSavedVersionOnceExport";
    ASSERT_TRUE( install(id, module, 1) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const std::vector<NodePtr> groups = createNodes(PLUGINID_NATRON_GROUP, 1, project);
    ASSERT_EQ( 1U, groups.size() );
    const NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groups[0]->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    const std::vector<NodePtr> nodes = createNodes(id, 3, group);
    ASSERT_EQ( 3U, nodes.size() );
    QString output;
    group->exportGroupToPython( QString::fromUtf8( exportedID.c_str() ), QString::fromUtf8( exportedModule.c_str() ), QString(), QString(),
                                QString::fromUtf8("Other/Test"), 1, output );
    const QByteArray script = output.toUtf8();
    const QByteArray function = pyPlugFunction(id, 1);
    EXPECT_EQ( 1, script.count("\ndef " + function + "(app, group):\n") ) << script.constData();
    EXPECT_EQ( 3, script.count("    " + function + "(app, lastNode)\n") ) << script.constData();
    ASSERT_TRUE( NatronTest::writeFile(_dir + QString::fromUtf8( exportedModule.c_str() ) + QString::fromUtf8(".py"), script) );
    ASSERT_TRUE( _env->registerPyPlug(exportedID, exportedModule, false, 1) != nullptr );
    ASSERT_TRUE( install(id, module, 2) );

    const std::vector<NodePtr> exported = createNodes(exportedID, 1, project);
    ASSERT_EQ( 1U, exported.size() );
    for (const NodePtr& n : nodes) {
        const NodePtr made = child( exported[0], n->getScriptName() );
        ASSERT_TRUE( bool(made) ) << n->getScriptName() << script.constData();
        EXPECT_TRUE( made->isPyPlug() );
        EXPECT_EQ( id, made->getPluginID() );
        EXPECT_EQ( 1, made->getMajorVersion() );
        EXPECT_TRUE( bool( child(made, "madeByV1") ) );
        EXPECT_FALSE( bool( child(made, "madeByV2") ) );
    }
}

// A Python project that creates a PyPlug with app.createNode(id, version), as earlier builds of Natron wrote them, or
// another program: with another version installed, createNode() makes that one, which the load lists.
TEST_F(PyPlugSavedVersion, PythonProjectCreateNodeListsOtherInstalledVersion)
{
    const std::string id = "net.natron.test.SavedVersionPythonOther";
    const std::string module = "NatronTestSavedVersionPythonOther";
    const QString pyName = QString::fromUtf8("python-other.py");
    ASSERT_TRUE( NatronTest::writeFile( _dir + pyName, QByteArray( ( std::string(NATRON_PROJECT_PYTHON_MAGIC "\n"
                                                                                 "lastNode = app.createNode('") + id + "', 1)\n"
                                                                     "lastNode.setScriptName('Old')\n" ).c_str() ) ) );
    // the version asked for installed: nothing to list
    ASSERT_TRUE( install(id, module, 1) );
    std::string output;
    ASSERT_TRUE( bool( load(pyName, &output) ) );
    EXPECT_EQ( std::string::npos, output.find(" (" + id + "): ") ) << output;
    ASSERT_TRUE( install(id, module, 2) );

    const NodePtr node = load(pyName, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlug() ) << output;
    EXPECT_FALSE( node->isPyPlugFromSavedGroup() ) << output;
    EXPECT_EQ( 2, node->getMajorVersion() );
    EXPECT_TRUE( bool( child(node, "madeByV2") ) ) << output;
    const std::string listed = "Old (" + id + "): uses the installed version 2; the project's Python script asks for version 1, which is not installed.";
    EXPECT_NE( std::string::npos, output.find(listed) ) << output;
}

// Effect.setSavedGroupPyPlug(), which the Python projects call: it makes a Group that PyPlug, of that version, and
// raises a ValueError for each of the five wrong calls (another node, or wrong arguments)
TEST_F(PyPlugSavedVersion, SetSavedGroupPyPlug)
{
    const std::string id = "net.natron.test.SavedVersionSetter";
    const std::string module = "NatronTestSavedVersionSetter";
    ASSERT_TRUE( install(id, module, 1) );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    const ProjectPtr project = app->getProject();
    project->resetProject();
    std::map<std::string, NodePtr> nodes;
    for (const std::string& pluginID : { std::string(PLUGINID_NATRON_GROUP), std::string(PLUGINID_NATRON_DOT), id }) {
        CreateNodeArgs args( pluginID, project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        nodes[pluginID] = app->createNode(args);
        ASSERT_TRUE( bool(nodes[pluginID]) ) << pluginID;
    }
    const NodePtr group = nodes[PLUGINID_NATRON_GROUP];
    const auto path = [&](const NodePtr& node) {
        return app->getAppIDString() + '.' + node->getFullyQualifiedName();
    };
    std::string err;
    const std::string script =
        "def expectValueError(call, text):\n"
        "    try:\n"
        "        call()\n"
        "    except ValueError as e:\n"
        "        if text not in str(e):\n"
        "            raise AssertionError(str(e))\n"
        "    else:\n"
        "        raise AssertionError('no ValueError: ' + text)\n"
        "expectValueError(lambda: " + path(nodes[PLUGINID_NATRON_DOT]) + ".setSavedGroupPyPlug('" + id + "', 3, '" + module + ".py'), 'not a Group')\n"
        "expectValueError(lambda: " + path(nodes[id]) + ".setSavedGroupPyPlug('" + id + "', 3, '" + module + ".py'), 'already a PyPlug')\n"
        "expectValueError(lambda: " + path(group) + ".setSavedGroupPyPlug('', 3, '" + module + ".py'), 'must be given')\n"
        "expectValueError(lambda: " + path(group) + ".setSavedGroupPyPlug('" + id + "', -1, '" + module + ".py'), 'must be given')\n"
        "expectValueError(lambda: " + path(group) + ".setSavedGroupPyPlug('" + id + "', 3, ''), 'must be given')\n"
        + path(group) + ".setSavedGroupPyPlug('" + id + "', 3, '" + module + ".py')\n";
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) << err;
    EXPECT_TRUE( group->isPyPlug() );
    EXPECT_TRUE( group->isPyPlugFromSavedGroup() );
    EXPECT_EQ( id, group->getPluginID() );
    EXPECT_EQ( 3, group->getMajorVersion() );
}

// Regression test (#3006): a PyPlug whose script hides the lock of its graph (Effect.setSubGraphEditable(False)) keeps
// it hidden when the node is loaded from the Group saved in the project, not made by the script: with "Load PyPlugs in
// projects from .py if possible" off, with the PyPlug uninstalled, in a copy of such a node, and in a Python project. The
// project didn't save it, so the lock came back, and clicking it made the node editable.
TEST_F(PyPlugSavedVersion, SubGraphLockIsKept)
{
    const std::string id = "net.natron.test.SavedVersionLocked";
    const std::string module = "NatronTestSavedVersionLocked";
    ASSERT_TRUE( install(id, module, 1, std::string(), false, true) );
    const QString name = QString::fromUtf8("locked.ntp");
    const QByteArray contents = saveProjectWith(id, name);
    EXPECT_EQ( 1, contents.count("<SubGraphEditable>0</SubGraphEditable>") ) << contents.constData();
    const auto expectLocked = [](const NodePtr& node, const std::string& output) {
        ASSERT_TRUE( bool(node) ) << output;
        EXPECT_TRUE( node->isPyPlug() ) << output;
        const NodeGroup* group = node->isEffectGroup();
        ASSERT_TRUE(group);
        EXPECT_FALSE( group->isSubGraphEditable() ) << output;
    };

    std::string output;
    // made by the script
    NodePtr node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_FALSE( node->isPyPlugFromSavedGroup() );
    expectLocked(node, output);

    // the preference off: the saved Group
    _env->setLoadFromPyFile(false);
    node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlugFromSavedGroup() );
    expectLocked(node, output);
    _env->setLoadFromPyFile(true);

    // not installed: the saved Group, its copy, and a Python project of it
    ASSERT_TRUE( uninstall(module) );
    node = load(name, &output);
    ASSERT_TRUE( bool(node) );
    EXPECT_TRUE( node->isPyPlugFromSavedGroup() );
    expectLocked(node, output);
    // (the Python project first: the copy is pasted into the project)
    const QByteArray script = saveAgain(QString::fromUtf8("locked.py"), eProjectFileFormatPython);
    EXPECT_NE( -1, script.indexOf(".setSubGraphEditable(False)") ) << script.constData();
    expectLocked(copyOf(node), output);
    expectLocked(load(QString::fromUtf8("locked.py"), &output), output);
}
