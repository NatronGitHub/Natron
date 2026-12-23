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

// Loading a project with a Precomp node whose project has nodes inside a group (#1501).
//
// A Precomp node loads its project in its own (background) AppInstance. In background mode,
// AppInstance::getAppIDString() returned "app", an alias of app1, for every instance, so the
// Python variables of the nodes of the Precomp's project were declared on app1, which doesn't
// have them. Creating a node inside a group of that project then failed in
// Node::declarePythonFields() ("attribute app.Write1.Output1 is not defined"): a Group lost its
// children, and a Write node crashed, since WriteNodePrivate::createWriteNode() called
// setScriptName() on the null Output node.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include <ofxNatron.h> // kNatronOfxParamStringSublabelName

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Plugin.h"
#include "Engine/PrecompNode.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"
#include "Engine/WriteNode.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// What Python says of the attribute: "node" (a Natron node), "None", or "undefined".
std::string
pythonAttribute(const std::string& appVar,
                const std::string& attr)
{
    std::string script = "natronTestResult = ('node' if getattr(" + appVar + ", '" + attr + "', None) is not None else "
                         "('None' if hasattr(" + appVar + ", '" + attr + "') else 'undefined'))\n";
    std::string err;

    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) << err;

    std::string result;
    {
        PythonGILLocker pgl;
        PyObject* ret = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestResult"); // new ref
        const char* str = ret ? PyUnicode_AsUTF8(ret) : 0;
        if (str) {
            result = str;
        }
        Py_XDECREF(ret);
        PyErr_Clear();
    }
    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestResult = None\n", &err, 0);

    return result;
}
} // anonymous namespace

class PrecompLoadTest
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        _app = appPTR->getTopLevelInstance();
        ASSERT_TRUE( bool(_app) );
        ASSERT_TRUE( _tmpDir.isValid() );
        _dir = _tmpDir.path() + QLatin1Char('/');
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        // Leave the shared app with an untitled empty project, as the other tests find it,
        // before the temporary directory of the saved projects is removed.
        _app->getProject()->resetProject();
    }

    NodePtr createNode(const std::string& pluginID,
                       const NodeCollectionPtr& group)
    {
        CreateNodeArgs args(pluginID, group);

        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

        return _app->createNode(args);
    }

    void saveProject(const QString& name)
    {
        QString savedPath;

        ASSERT_TRUE( _app->getProject()->saveProject(_dir, name, &savedPath) );
    }

    // Creates a Precomp node that uses the project sub.ntp.
    void createPrecomp(PrecompNodePtr* precomp)
    {
        _app->getProject()->resetProject();
        NodePtr precompNode = createNode( PLUGINID_NATRON_PRECOMP, _app->getProject() );
        ASSERT_TRUE( bool(precompNode) );
        KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( precompNode->getKnobByName("projectFilename") );
        ASSERT_TRUE( bool(file) );
        file->setValue( (_dir + QString::fromUtf8("sub.ntp")).toStdString() );
        *precomp = std::dynamic_pointer_cast<PrecompNode>( precompNode->getEffectInstance() );
        ASSERT_TRUE( bool(*precomp) );
        _precompName = precompNode->getScriptName_mt_safe();
    }

    // Saves the project with the Precomp node in main.ntp and loads main.ntp. sub.ntp is in the folder of main.ntp:
    // the save writes it through [Project] (#3097), which the Precomp node expands.
    void saveAndLoadPrecomp(PrecompNodePtr* precomp)
    {
        saveProject( QString::fromUtf8("main.ntp") );
        ASSERT_TRUE( _app->getProject()->loadProject( _dir, QString::fromUtf8("main.ntp") ) );
        NodePtr precompNode = _app->getProject()->getNodeByName(_precompName);
        ASSERT_TRUE( bool(precompNode) );
        KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( precompNode->getKnobByName("projectFilename") );
        ASSERT_TRUE( bool(file) );
        EXPECT_EQ( std::string("[Project]/sub.ntp"), file->getValue() );
        *precomp = std::dynamic_pointer_cast<PrecompNode>( precompNode->getEffectInstance() );
        ASSERT_TRUE( bool(*precomp) );
    }

    // The node of the project of the Precomp node with this fully specified name.
    NodePtr precompProjectNode(const PrecompNodePtr& precomp,
                                      const std::string& name)
    {
        AppInstancePtr precompApp = precomp->getPrecompApp();

        EXPECT_TRUE( bool(precompApp) );
        if (!precompApp) {
            return NodePtr();
        }
        // The Precomp's project is loaded in its own app, with its own Python variable.
        EXPECT_NE( precompApp.get(), _app.get() );
        EXPECT_NE( precompApp->getAppIDString(), _app->getAppIDString() );
        // and it does not replace the app the user works in.
        EXPECT_EQ( appPTR->getTopLevelInstance().get(), _app.get() );

        return precompApp->getProject()->getNodeByFullySpecifiedName(name);
    }

    AppInstancePtr _app;
    QTemporaryDir _tmpDir; // removed with the test fixture
    QString _dir;
    std::string _precompName;
};

// Built-in nodes only: always runs. The Dot inside the Group of the Precomp's project was not
// created (the Python variable of the Group was declared on app1).
TEST_F(PrecompLoadTest, GroupChildren)
{
    {
        NodePtr group = createNode( PLUGINID_NATRON_GROUP, _app->getProject() );
        ASSERT_TRUE( bool(group) );
        NodeGroupPtr isGroup = std::dynamic_pointer_cast<NodeGroup>( group->getEffectInstance() );
        ASSERT_TRUE( bool(isGroup) );
        NodePtr dot = createNode(PLUGINID_NATRON_DOT, isGroup);
        ASSERT_TRUE( bool(dot) );
        ASSERT_EQ( group->getScriptName_mt_safe(), std::string("Group1") );
        ASSERT_EQ( dot->getScriptName_mt_safe(), std::string("Dot1") );
    }
    saveProject( QString::fromUtf8("sub.ntp") );

    PrecompNodePtr precomp;
    createPrecomp(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    EXPECT_TRUE( bool( precompProjectNode(precomp, "Group1") ) );
    EXPECT_TRUE( bool( precompProjectNode(precomp, "Group1.Dot1") ) );
    precomp.reset();

    saveAndLoadPrecomp(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    EXPECT_TRUE( bool( precompProjectNode(precomp, "Group1") ) );
    EXPECT_TRUE( bool( precompProjectNode(precomp, "Group1.Dot1") ) );
}

// The case of #1501: a Write node in the Precomp's project crashed while its Output node was created.
TEST_F(PrecompLoadTest, WriteNode)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    {
        CreateNodeArgs args( PLUGINID_NATRON_WRITE, _app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, (_dir + QString::fromUtf8("out.####.exr")).toStdString() );
        NodePtr write = _app->createNode(args);
        ASSERT_TRUE( bool(write) );
        ASSERT_EQ( write->getScriptName_mt_safe(), std::string("Write1") );
    }
    saveProject( QString::fromUtf8("sub.ntp") );

    // Created, then saved and loaded (the case of the issue).
    for (int i = 0; i < 2; ++i) {
        PrecompNodePtr precomp;
        if (i == 0) {
            createPrecomp(&precomp);
        } else {
            saveAndLoadPrecomp(&precomp);
        }
        if ( HasFatalFailure() ) {
            return;
        }
        NodePtr write = precompProjectNode(precomp, "Write1");
        ASSERT_TRUE( bool(write) );
        // Its Python variable is on the Precomp's app (app2, app3...), not on app1, the app the user
        // works in, which has no Write1.
        const std::string precompAppVar = precomp->getPrecompApp()->getAppIDString();
        ASSERT_NE( precompAppVar, std::string("app") );
        EXPECT_EQ( pythonAttribute(precompAppVar, "Write1"), std::string("node") );
        EXPECT_EQ( pythonAttribute("app1", "Write1"), std::string("undefined") );
        WriteNode* isWrite = dynamic_cast<WriteNode*>( write->getEffectInstance().get() );
        ASSERT_TRUE(isWrite != NULL);
        NodePtr writer = isWrite->getEmbeddedWriter();
        ASSERT_TRUE( bool(writer) );
        EXPECT_EQ( writer->getPluginID(), std::string(PLUGINID_OFX_WRITEOIIO) );
    }
}

#ifndef __NATRON_WIN32__
// A Precomp whose project file is a symbolic link loads it through the link, as Natron 2.5 did: the link's folder is
// the [Project] of the Precomp's project, and the sublabel shows the link's name. The expansion of the project paths
// (#3097) resolved the link (QFileInfo::canonicalFilePath()). A path with ".." after a link to a folder names the
// file that the system finds, as in 2.5, not the one that removing "link/.." as text would give (QDir::cleanPath()).
// POSIX only: QFile::link() makes a .lnk file on Windows.
TEST_F(PrecompLoadTest, SymbolicLinkIsNotResolved)
{
    NodePtr dot = createNode( PLUGINID_NATRON_DOT, _app->getProject() );
    ASSERT_TRUE(dot);
    ASSERT_TRUE( QDir(_dir).mkdir( QString::fromUtf8("v") ) );
    ASSERT_TRUE( QDir(_dir).mkpath( QString::fromUtf8("a/b") ) );
    QString savedPath;
    ASSERT_TRUE( _app->getProject()->saveProject( _dir + QString::fromUtf8("v/"), QString::fromUtf8("v012.ntp"), &savedPath ) );
    // latest/../x.ntp, with latest -> a/b, is a/x.ntp for the system, and x.ntp once ".." removes "latest" as text
    dot->setScriptName("SystemDot");
    ASSERT_TRUE( _app->getProject()->saveProject( _dir + QString::fromUtf8("a/"), QString::fromUtf8("x.ntp"), &savedPath ) );
    dot->setScriptName("TextDot");
    ASSERT_TRUE( _app->getProject()->saveProject( _dir, QString::fromUtf8("x.ntp"), &savedPath ) );
    dot.reset();
    // sub.ntp, which createPrecomp() uses, -> v/v012.ntp
    ASSERT_TRUE( QFile::link( _dir + QString::fromUtf8("v/v012.ntp"), _dir + QString::fromUtf8("sub.ntp") ) );
    ASSERT_TRUE( QFile::link( _dir + QString::fromUtf8("a/b"), _dir + QString::fromUtf8("latest") ) );

    PrecompNodePtr precomp;
    createPrecomp(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    ASSERT_TRUE( bool( precompProjectNode(precomp, "Dot1") ) );
    EXPECT_EQ( QDir::cleanPath(_dir).toStdString(), QDir::cleanPath( precomp->getPrecompApp()->getProject()->getProjectPath() ).toStdString() );
    KnobStringPtr sublabel = std::dynamic_pointer_cast<KnobString>( precomp->getKnobByName(kNatronOfxParamStringSublabelName) );
    ASSERT_TRUE( bool(sublabel) );
    EXPECT_EQ( std::string("sub.ntp"), sublabel->getValue() );

    NodePtr precompNode = _app->getProject()->getNodeByName(_precompName);
    ASSERT_TRUE(precompNode);
    KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( precompNode->getKnobByName("projectFilename") );
    ASSERT_TRUE(file);
    file->setValue( (_dir + QString::fromUtf8("latest/../x.ntp")).toStdString() );
    EXPECT_TRUE( bool( precompProjectNode(precomp, "SystemDot") ) ) << "a/x.ntp was not loaded";
    EXPECT_FALSE( bool( precompProjectNode(precomp, "TextDot") ) ) << "x.ntp was loaded";
}
#endif // __NATRON_WIN32__

// A Precomp whose project has a node whose plug-in is missing (#2134): the project loads with a placeholder for that
// node (see PlaceholderNode), so the rest of the Precomp's project is there, and what reads the node fails to render
// with a message that names the plug-in. Without --missing-plugins, the Precomp's background app would fail the load.
TEST_F(PrecompLoadTest, MissingPluginIsAPlaceholder)
{
    {
        NodePtr missing = createNode( PLUGINID_NATRON_DOT, _app->getProject() );
        NodePtr kept = createNode( PLUGINID_NATRON_DOT, _app->getProject() );
        ASSERT_TRUE(missing && kept);
        missing->setScriptName("Missing");
        kept->setScriptName("Kept");
        ASSERT_TRUE( kept->connectInput(missing, 0) );
    }
    QString savedPath;
    ASSERT_TRUE( _app->getProject()->saveProject( _dir, QString::fromUtf8("sub.ntp"), &savedPath, eProjectFileFormatText ) );
    QByteArray contents = NatronTest::readFile( _dir + QString::fromUtf8("sub.ntp") );
    const QByteArray name("<Plugin_script_name>Missing</Plugin_script_name>");
    const QByteArray id = QByteArray("<Plugin_id>") + PLUGINID_NATRON_DOT + "</Plugin_id>";
    const int at = contents.indexOf( id, contents.indexOf(name) );
    ASSERT_GE(at, 0);
    contents.replace( at, id.size(), QByteArray("<Plugin_id>net.natron.test.NoSuchPlugin</Plugin_id>") );
    ASSERT_TRUE( NatronTest::writeFile(_dir + QString::fromUtf8("sub.ntp"), contents) );

    PrecompNodePtr precomp;
    createPrecomp(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    NodePtr kept = precompProjectNode(precomp, "Kept");
    NodePtr missing = precompProjectNode(precomp, "Missing");
    ASSERT_TRUE(kept && missing);
    EXPECT_EQ( std::string(PLUGINID_NATRON_PLACEHOLDER), missing->getPluginID() );
    EXPECT_EQ( missing, kept->getInput(0) );
}

// Loading another project in a Precomp resets the Precomp's project, whose timeline, once a project was loaded, is the
// one of the app the user works in: the reset, which puts the timeline back at the first frame (#2355), moved it.
TEST_F(PrecompLoadTest, ReloadKeepsTheFrameOfTheApp)
{
    NodePtr dot = createNode( PLUGINID_NATRON_DOT, _app->getProject() );
    ASSERT_TRUE(dot);
    saveProject( QString::fromUtf8("sub.ntp") );
    // another project, to tell that it was loaded
    dot->setScriptName("Sub2Dot");
    saveProject( QString::fromUtf8("sub2.ntp") );
    dot.reset();

    PrecompNodePtr precomp;
    createPrecomp(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    ASSERT_TRUE( bool( precompProjectNode(precomp, "Dot1") ) );
    const TimeLinePtr timeline = _app->getTimeLine();
    timeline->seekFrame(42, false, NULL, eTimelineChangeReasonOtherSeek);
    NodePtr precompNode = _app->getProject()->getNodeByName(_precompName);
    ASSERT_TRUE(precompNode);
    KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( precompNode->getKnobByName("projectFilename") );
    ASSERT_TRUE(file);
    file->setValue( (_dir + QString::fromUtf8("sub2.ntp")).toStdString() );
    EXPECT_TRUE( bool( precompProjectNode(precomp, "Sub2Dot") ) ) << "sub2.ntp was not loaded";
    EXPECT_FALSE( bool( precompProjectNode(precomp, "Dot1") ) );
    EXPECT_EQ( 42, timeline->currentFrame() );
}
