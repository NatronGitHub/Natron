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

// Export as PyPlug over the PyPlug file of another version (#3008) writes <Label><version>.py next to it, with its own
// Ext file, a copy of the old one in which the callback names name the new module, and keeps the old files: the
// nodes of the old version, such as those that a project keeps at its saved version (#2950), keep calling the old
// version's callbacks, which Python finds by the module name. Exporting it over itself replaced the old version.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <set>
#include <stdexcept>
#include <string>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/PyPlugExport.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kPluginID = "net.natron.test.ExportVersion";

// The Ext file of the PyPlug SoftGlow: its callback, set by name on the group, writes the name of the module that
// defines it into "who" when "trigger" changes; 'SoftGlow.png' is not a callback name
const char* const kExt = "def paramChanged(thisParam, thisNode, thisGroup, app, userEdited):\n"
                         "    if thisParam.getScriptName() == 'trigger':\n"
                         "        thisNode.getParam('who').setValue(__name__)\n"
                         "\n"
                         "def createInstanceExt(app, group):\n"
                         "    if group.getParam('who') is None:\n"
                         "        group.createStringParam('who', 'Who')\n"
                         "        group.createIntParam('trigger', 'Trigger')\n"
                         "    group.getParam('onParamChanged').setValue('SoftGlow.paramChanged')\n"
                         "    icon = 'SoftGlow.png'\n";

class PyPlugExportVersion
    : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE( _tmpDir.isValid() );
        // canonical, as the export writes the paths (the temporary directory of macOS is a symbolic link)
        _dir = QFileInfo( _tmpDir.path() ).canonicalFilePath() + QLatin1Char('/');
        _env.reset( new NatronTest::ScopedPyPlugTestEnv( _tmpDir.path() ) );
        ASSERT_TRUE( _env->isValid() );
        appPTR->getTopLevelInstance()->getProject()->resetProject();
    }

    // Exports collection as version `version` of the PyPlug SoftGlow in the test directory, as Export as PyPlug does,
    // the collection having been made from fromFile, of version fromVersion
    PyPlugExportTarget exportVersion(NodeCollection* collection,
                                     int version,
                                     const QString& fromFile,
                                     int fromVersion,
                                     PyPlugExportReport* report)
    {
        PyPlugExportTarget target;
        try {
            target = getTarget(version, fromFile, fromVersion);
            *report = exportGroupToPyPlugFile( collection, target, QString::fromUtf8(kPluginID), QString::fromUtf8("SoftGlow"), QString(), QString(),
                                               QString::fromUtf8("Other/Test"), version );
        } catch (const std::exception& e) {
            ADD_FAILURE() << "exporting version " << version << ": " << e.what();
        }

        return target;
    }

    PyPlugExportTarget getTarget(int version,
                                 const QString& fromFile,
                                 int fromVersion) const
    {
        return PyPlugExportTarget::get(_tmpDir.path(), QString::fromUtf8(kPluginID), QString::fromUtf8("SoftGlow"), version, fromFile, fromVersion);
    }

    // A PyPlug file that isn't registered, with the plug-in ID and the version that an export writes
    bool writePyPlug(const char* name,
                     const char* pluginID,
                     int version) const
    {
        const std::string content = std::string("def getPluginID():\n    return \"") + pluginID + "\"\n\ndef getVersion():\n    return " +
                                    std::to_string(version) + "\n";

        return NatronTest::writeFile( _dir + QString::fromUtf8(name), QByteArray( content.c_str() ) );
    }

    // A node of version `version` of the PyPlug, in the project
    static NodePtr create(int version)
    {
        const AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( kPluginID, app->getProject() );
        args.setProperty<int>(kCreateNodeArgsPropPluginVersion, version, 0);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        const NodePtr node = app->createNode(args);
        EXPECT_TRUE( node && (node->getMajorVersion() == version) ) << "a node of version " << version;

        return node;
    }

    // The module whose callback the node calls: the "who" that it writes when "trigger" changes
    static std::string callbackModule(const NodePtr& node,
                                      int trigger)
    {
        const std::string path = node->getApp()->getAppIDString() + '.' + node->getFullyQualifiedName();
        std::string err;
        if ( !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(path + ".getParam('trigger').setValue(" + std::to_string(trigger) + ")\n", &err, 0) ) {
            ADD_FAILURE() << err;

            return std::string();
        }
        const KnobStringPtr who = std::dynamic_pointer_cast<KnobString>( node->getKnobByName("who") );

        return who ? who->getValue() : std::string("(no who)");
    }

    QString read(const char* name) const
    {
        return QString::fromUtf8( NatronTest::readFile( _dir + QString::fromUtf8(name) ) );
    }

    QTemporaryDir _tmpDir; // destroyed after _env, which takes it off the Python path
    QString _dir;
    std::unique_ptr<NatronTest::ScopedPyPlugTestEnv> _env;
    NatronTest::ProjectResetScope _reset;
};
} // anonymous namespace

// In string constants only, the module name followed by a function of the old files, as whole identifiers
TEST(PyPlugExportRename, OnlyCallbackNamesInStrings)
{
    const std::set<QString> names = PyPlugExport::moduleLevelFunctions( QString::fromUtf8("def paramChanged(a):\n    def inner():\n        pass\nasync def helper():\n    pass\nclass C:\n    pass\n") );
    EXPECT_EQ( (std::set<QString> { QString::fromUtf8("paramChanged"), QString::fromUtf8("helper") }), names );

    const QString source = QString::fromUtf8(
                               "a = 'SoftGlow.paramChanged'\n"
                               "b = \"SoftGlow.helper(thisGroup) + SoftGlow.helper(1)\"\n"
                               "c = 'SoftGlow.png'\n"
                               "d = 'x.SoftGlow.paramChanged'\n"
                               "e = 'SoftGlowX.paramChanged'\n"
                               "f = 'SoftGlow.paramChangedX'\n"
                               "g = SoftGlow.paramChanged # 'SoftGlow.paramChanged'\n"
                               "h = '''it\\'s\n SoftGlow.paramChanged'''\n"
                               "i = r'\\'' + 'SoftGlow.paramChanged'\n"
                               "j = 'SoftGlowExt.paramChanged'\n");
    std::set<QString> renamed;
    const QString result = PyPlugExport::renameModuleInStrings(source, QString::fromUtf8("SoftGlow"), QString::fromUtf8("SoftGlow_v2"), names, &renamed);
    EXPECT_EQ( QString::fromUtf8(
                   "a = 'SoftGlow_v2.paramChanged'\n"
                   "b = \"SoftGlow_v2.helper(thisGroup) + SoftGlow_v2.helper(1)\"\n"
                   "c = 'SoftGlow.png'\n"
                   "d = 'x.SoftGlow.paramChanged'\n"
                   "e = 'SoftGlowX.paramChanged'\n"
                   "f = 'SoftGlow.paramChangedX'\n"
                   "g = SoftGlow.paramChanged # 'SoftGlow.paramChanged'\n"
                   "h = '''it\\'s\n SoftGlow_v2.paramChanged'''\n"
                   "i = r'\\'' + 'SoftGlow_v2.paramChanged'\n"
                   "j = 'SoftGlow_v2Ext.paramChanged'\n").toStdString(), result.toStdString() );
    // each renamed name once
    EXPECT_EQ( (std::set<QString> { QString::fromUtf8("SoftGlow.helper -> SoftGlow_v2.helper"),
                                    QString::fromUtf8("SoftGlow.paramChanged -> SoftGlow_v2.paramChanged"),
                                    QString::fromUtf8("SoftGlowExt.paramChanged -> SoftGlow_v2Ext.paramChanged")
                                  }), renamed );
}

// The version of a file that isn't registered: the integer that its getVersion() returns, 1 without one, -1 if it is
// computed, 0 if there is no file
TEST_F(PyPlugExportVersion, FileVersion)
{
    ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("A.py"), "def getVersion():\n    return 3\n" ) );
    ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("B.py"), "def getLabel():\n    return 'B'\n" ) );
    ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("C.py"), "def getVersion():\n    return 1 + 1\n" ) );
    EXPECT_EQ( 3, PyPlugExport::fileVersion( _dir + QString::fromUtf8("A.py") ) );
    EXPECT_EQ( 1, PyPlugExport::fileVersion( _dir + QString::fromUtf8("B.py") ) );
    EXPECT_EQ( -1, PyPlugExport::fileVersion( _dir + QString::fromUtf8("C.py") ) );
    EXPECT_EQ( 0, PyPlugExport::fileVersion( _dir + QString::fromUtf8("D.py") ) );
}

// Version 2, exported from a node of version 1, goes to SoftGlow_v2.py with SoftGlow_v2Ext.py: nodes of either version
// call their own version's callback. Exporting version 2 again replaces SoftGlow_v2.py and keeps SoftGlow_v2Ext.py;
// version 3, exported from a node of version 2, goes to SoftGlow_v3.py, with a copy of SoftGlow_v2Ext.py.
TEST_F(PyPlugExportVersion, AnotherVersionIsWrittenNextToTheOldOne)
{
    // version 1, exported from a Group, and its Ext file
    {
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eCreate);
        ASSERT_TRUE( groupNode && groupNode->isEffectGroup() );
        PyPlugExportReport report;
        const PyPlugExportTarget target = exportVersion(groupNode->isEffectGroup(), 1, QString(), 0, &report);
        EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow.py")).toStdString(), target.filePath.toStdString() );
        EXPECT_TRUE( target.previousFilePath.isEmpty() );
        ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("SoftGlowExt.py"), kExt ) );
        appPTR->getTopLevelInstance()->getProject()->resetProject();
    }
    ASSERT_TRUE( _env->registerPyPlug(kPluginID, "SoftGlow", false, 1) );
    const QString version1 = read("SoftGlow.py");
    const QString ext1 = read("SoftGlowExt.py");

    // version 2, from a node of version 1
    {
        const NodePtr node = create(1);
        ASSERT_TRUE(node);
        EXPECT_EQ( "SoftGlowExt", callbackModule(node, 1) );
        PyPlugExportReport report;
        const PyPlugExportTarget target = exportVersion(node->isEffectGroup(), 2, QString::fromUtf8( node->getPluginPythonModule().c_str() ),
                                                        node->getPyPlugMajorVersion(), &report);
        EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v2.py")).toStdString(), target.filePath.toStdString() );
        EXPECT_EQ( "SoftGlow_v2", target.moduleName.toStdString() );
        EXPECT_EQ( "SoftGlow", target.previousModuleName.toStdString() );
        EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v2Ext.py")).toStdString(), report.extCopiedTo.toStdString() );
        appPTR->getTopLevelInstance()->getProject()->resetProject();
    }
    // the old files are kept as they were
    EXPECT_EQ( version1.toStdString(), read("SoftGlow.py").toStdString() );
    EXPECT_EQ( ext1.toStdString(), read("SoftGlowExt.py").toStdString() );
    // the new ones import their own Ext file, whose callback names name the new module
    const QString version2 = read("SoftGlow_v2.py");
    EXPECT_TRUE( version2.contains( QString::fromUtf8("from SoftGlow_v2Ext import *") ) ) << version2.toStdString();
    EXPECT_TRUE( version2.contains( QString::fromUtf8("sys.modules[\"SoftGlow_v2Ext\"]") ) ) << version2.toStdString();
    EXPECT_TRUE( version2.contains( QString::fromUtf8("def getVersion():\n    return 2\n") ) ) << version2.toStdString();
    EXPECT_FALSE( version2.contains( QString::fromUtf8("SoftGlow.paramChanged") ) ) << version2.toStdString();
    const QString ext2 = read("SoftGlow_v2Ext.py");
    EXPECT_TRUE( ext2.contains( QString::fromUtf8("'SoftGlow_v2.paramChanged'") ) ) << ext2.toStdString();
    EXPECT_TRUE( ext2.contains( QString::fromUtf8("'SoftGlow.png'") ) ) << ext2.toStdString();

    // each version's nodes call their own version's callback
    ASSERT_TRUE( _env->registerPyPlug(kPluginID, "SoftGlow_v2", false, 2) );
    {
        const NodePtr node1 = create(1);
        const NodePtr node2 = create(2);
        ASSERT_TRUE(node1 && node2);
        EXPECT_EQ( "SoftGlowExt", callbackModule(node1, 2) );
        EXPECT_EQ( "SoftGlow_v2Ext", callbackModule(node2, 2) );

        // version 2 again: replaces SoftGlow_v2.py in place, with no other version kept, and leaves SoftGlow_v2Ext.py,
        // which its author may have edited, as it is
        ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("SoftGlow_v2Ext.py"), ext2.toUtf8() + "# edited\n" ) );
        PyPlugExportReport again;
        const PyPlugExportTarget target = exportVersion(node2->isEffectGroup(), 2, QString::fromUtf8( node2->getPluginPythonModule().c_str() ),
                                                        node2->getPyPlugMajorVersion(), &again);
        EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v2.py")).toStdString(), target.filePath.toStdString() );
        EXPECT_TRUE( target.previousFilePath.isEmpty() ) << target.previousFilePath.toStdString();
        EXPECT_TRUE( again.extCopiedTo.isEmpty() );
        EXPECT_TRUE( again.renamed.isEmpty() );
        EXPECT_TRUE( read("SoftGlow_v2Ext.py").endsWith( QString::fromUtf8("# edited\n") ) );
        // without its Ext file, none is copied from version 1
        ASSERT_TRUE( QFile::rename( _dir + QString::fromUtf8("SoftGlow_v2Ext.py"), _dir + QString::fromUtf8("SoftGlow_v2Ext.saved") ) );
        PyPlugExportReport withoutExt;
        exportVersion(node2->isEffectGroup(), 2, QString::fromUtf8( node2->getPluginPythonModule().c_str() ), node2->getPyPlugMajorVersion(), &withoutExt);
        EXPECT_FALSE( QFile::exists( _dir + QString::fromUtf8("SoftGlow_v2Ext.py") ) );
        ASSERT_TRUE( QFile::rename( _dir + QString::fromUtf8("SoftGlow_v2Ext.saved"), _dir + QString::fromUtf8("SoftGlow_v2Ext.py") ) );

        // version 3, from a Group converted from a node of version 2 in a project opened again, which no longer
        // knows its file: next to SoftGlow_v2.py, the file of version 2, with a copy of SoftGlow_v2Ext.py
        PyPlugExportReport third;
        const PyPlugExportTarget target3 = exportVersion(node2->isEffectGroup(), 3, QString(), 2, &third);
        EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v3.py")).toStdString(), target3.filePath.toStdString() );
        EXPECT_EQ( "SoftGlow_v2", target3.previousModuleName.toStdString() );
        EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v2Ext.py")).toStdString(), third.extCopiedFrom.toStdString() );
        const QString ext3 = read("SoftGlow_v3Ext.py");
        EXPECT_TRUE( ext3.contains( QString::fromUtf8("'SoftGlow_v3.paramChanged'") ) ) << ext3.toStdString();
        EXPECT_TRUE( ext3.endsWith( QString::fromUtf8("# edited\n") ) ) << ext3.toStdString();
        const QString version3 = read("SoftGlow_v3.py");
        EXPECT_FALSE( version3.contains( QString::fromUtf8("SoftGlow_v2.paramChanged") ) ) << version3.toStdString();
    }
    EXPECT_EQ( version1.toStdString(), read("SoftGlow.py").toStdString() );

    // the same version as the file that the node was made from: replaced in place, as before
    const PyPlugExportTarget same = getTarget(1, _dir + QString::fromUtf8("SoftGlow"), 1);
    EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow.py")).toStdString(), same.filePath.toStdString() );
    EXPECT_TRUE( same.previousFilePath.isEmpty() );
}

// The files of the directory are told apart by their plug-in ID and version, whatever their names: the file of the
// exported version is replaced in place, the versioned name of another plug-in is refused, and a <Label>.py of another
// plug-in is replaced as before (after the dialog's question)
TEST_F(PyPlugExportVersion, TargetByPluginIDAndVersion)
{
    ASSERT_TRUE( writePyPlug("SoftGlow.py", kPluginID, 1) );
    ASSERT_TRUE( writePyPlug("SoftGlowV2.py", kPluginID, 2) ); // named by hand
    EXPECT_EQ( kPluginID, PyPlugExport::filePluginID( _dir + QString::fromUtf8("SoftGlowV2.py") ).toStdString() );
    EXPECT_TRUE( PyPlugExport::filePluginID( _dir + QString::fromUtf8("Missing.py") ).isEmpty() );

    // version 2 again, from its file: in place
    PyPlugExportTarget target = getTarget(2, _dir + QString::fromUtf8("SoftGlowV2"), 2);
    EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlowV2.py")).toStdString(), target.filePath.toStdString() );
    EXPECT_EQ( "SoftGlowV2", target.moduleName.toStdString() );
    EXPECT_TRUE( target.previousFilePath.isEmpty() );
    // version 1, from a node of version 2: the file of version 1, not a second one
    target = getTarget(1, _dir + QString::fromUtf8("SoftGlowV2"), 2);
    EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow.py")).toStdString(), target.filePath.toStdString() );
    EXPECT_TRUE( target.previousFilePath.isEmpty() );
    // version 3: next to the file of the version it was made from, also when it doesn't know that file
    target = getTarget(3, QString(), 2);
    EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v3.py")).toStdString(), target.filePath.toStdString() );
    EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlowV2.py")).toStdString(), target.previousFilePath.toStdString() );
    // a Group that was never a PyPlug: next to the highest version below
    target = getTarget(3, QString(), 0);
    EXPECT_EQ( "SoftGlowV2", target.previousModuleName.toStdString() );

    // the versioned name is the file of another plug-in: refused
    ASSERT_TRUE( writePyPlug("SoftGlow_v3.py", "net.natron.test.Other", 1) );
    EXPECT_THROW( getTarget(3, QString(), 2), std::runtime_error );

    // the versioned name is the file of another version of this plug-in (renamed or edited by hand): refused
    ASSERT_TRUE( writePyPlug("SoftGlow_v5.py", kPluginID, 1) );
    EXPECT_THROW( getTarget(5, QString(), 2), std::runtime_error );

    // <Label>.py of another plug-in is not a version of this one: replaced, as before the versions had files of their own
    ASSERT_TRUE( writePyPlug("Glow.py", "net.natron.test.Other", 1) );
    target = PyPlugExportTarget::get(_tmpDir.path(), QString::fromUtf8("net.natron.test.Glow"), QString::fromUtf8("Glow"), 2, QString(), 0);
    EXPECT_EQ( (_dir + QString::fromUtf8("Glow.py")).toStdString(), target.filePath.toStdString() );
    EXPECT_TRUE( target.previousFilePath.isEmpty() );
}

// The refusals name the file as it is, also when its directory has a "%2" in its name, and the version it holds, or
// that its version can't be read
TEST_F(PyPlugExportVersion, RefusalNamesTheFileAndItsVersion)
{
    const QString dir = _dir + QString::fromUtf8("a%2b%3c");
    ASSERT_TRUE( QDir().mkpath(dir) );
    const QByteArray v1( "def getPluginID():\n    return \"" + QByteArray(kPluginID) + "\"\n\ndef getVersion():\n    return 1\n" );
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("/SoftGlow.py"), v1 ) );
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("/SoftGlow_v5.py"), v1 ) );
    // a version that is computed: not read without running the file
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("/SoftGlow_v6.py"),
                                        "def getPluginID():\n    return \"" + QByteArray(kPluginID) + "\"\n\ndef getVersion():\n    return 2 * 3\n" ) );
    const auto refusal = [&dir](int version) {
        try {
            (void)PyPlugExportTarget::get(dir, QString::fromUtf8(kPluginID), QString::fromUtf8("SoftGlow"), version, QString(), 1);
        } catch (const std::runtime_error& e) {
            return std::string( e.what() );
        }

        return std::string("(no error)");
    };
    const std::string v5 = refusal(5);
    EXPECT_NE( std::string::npos, v5.find( (dir + QString::fromUtf8("/SoftGlow_v5.py")).toStdString() ) ) << v5;
    EXPECT_NE( std::string::npos, v5.find("holds version 1 of this PyPlug, not version 5") ) << v5;
    const std::string v6 = refusal(6);
    EXPECT_NE( std::string::npos, v6.find( (dir + QString::fromUtf8("/SoftGlow_v6.py")).toStdString() ) ) << v6;
    EXPECT_NE( std::string::npos, v6.find("can't be read") ) << v6;
    EXPECT_EQ( std::string::npos, v6.find("version -1") ) << v6;
}

// An Ext file to copy that isn't UTF-8 (Python reads it with its coding line) is refused, and nothing is written: the
// copy would change it
TEST_F(PyPlugExportVersion, NonUtf8ExtIsNotCopied)
{
    ASSERT_TRUE( writePyPlug("SoftGlow.py", kPluginID, 1) );
    ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("SoftGlowExt.py"), "# -*- coding: latin-1 -*-\nx = '\xe9'\n" ) );
    const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eCreate);
    ASSERT_TRUE( groupNode && groupNode->isEffectGroup() );
    const PyPlugExportTarget target = getTarget(2, QString(), 1);
    ASSERT_EQ( "SoftGlow", target.previousModuleName.toStdString() );
    EXPECT_THROW( exportGroupToPyPlugFile( groupNode->isEffectGroup(), target, QString::fromUtf8(kPluginID), QString::fromUtf8("SoftGlow"), QString(),
                                           QString(), QString::fromUtf8("Other/Test"), 2 ), std::runtime_error );
    EXPECT_FALSE( QFile::exists( _dir + QString::fromUtf8("SoftGlow_v2.py") ) );
    EXPECT_FALSE( QFile::exists( _dir + QString::fromUtf8("SoftGlow_v2Ext.py") ) );
}

// An Ext file saved as UTF-8 with a byte order mark (as some Windows editors write it) is UTF-8: it is copied, renamed,
// with its mark
TEST_F(PyPlugExportVersion, Utf8ExtWithByteOrderMarkIsCopied)
{
    ASSERT_TRUE( writePyPlug("SoftGlow.py", kPluginID, 1) );
    ASSERT_TRUE( NatronTest::writeFile( _dir + QString::fromUtf8("SoftGlowExt.py"),
                                        "\xEF\xBB\xBF" "def paramChanged():\n    return 'SoftGlow.paramChanged'\n" ) );
    const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eCreate);
    ASSERT_TRUE( groupNode && groupNode->isEffectGroup() );
    PyPlugExportReport report;
    const PyPlugExportTarget target = exportVersion(groupNode->isEffectGroup(), 2, QString(), 1, &report);
    ASSERT_EQ( "SoftGlow", target.previousModuleName.toStdString() );
    EXPECT_EQ( (_dir + QString::fromUtf8("SoftGlow_v2Ext.py")).toStdString(), report.extCopiedTo.toStdString() );
    const QByteArray ext2 = NatronTest::readFile( _dir + QString::fromUtf8("SoftGlow_v2Ext.py") );
    EXPECT_TRUE( ext2.startsWith("\xEF\xBB\xBF" "def paramChanged") ) << ext2.toStdString();
    EXPECT_TRUE( ext2.contains("'SoftGlow_v2.paramChanged'") ) << ext2.toStdString();
}
