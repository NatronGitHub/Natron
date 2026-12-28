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

// A project loads the major version of the decoder of a Read node, and of the encoder of a Write node,
// that it was saved with, not the newest one (#1681). The test plug-ins of
// Tests/OfxTestPlugin/NatronTestPluginVersions.cpp are a reader and a writer in versions 90.0 and 91.0.
// A project saved without the versions (by a Natron older than 2.6) loads the lowest major.
// A value that the decoder or encoder sets in its create instance action, on a project load, stays (#2407), and so do
// the hidden and enabled states that it sets (#2408). When a preset is loaded onto a node, or a PyPlug's or a toolset's
// script creates the node and sets its values, the decoder or encoder gets the values after that action, and is told of
// them as of a user edit (#2423).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <string>
#include <vector>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>
#include <ofxNatron.h> // kNatronOfxParamStringSublabelName

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const int kOldMajor = 90;
const int kNewestMajor = 91;

bool
versionsAvailable()
{
    const char* const ids[] = { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM };

    for (int i = 0; i < 2; ++i) {
        try {
            Plugin* oldPlugin = appPTR->getPluginBinary(QString::fromUtf8(ids[i]), kOldMajor, 0, false);
            Plugin* newestPlugin = appPTR->getPluginBinary(QString::fromUtf8(ids[i]), -1, -1, false);
            if ( !oldPlugin || !newestPlugin ) {
                NatronTestPlugin::reportMissing(ids[i]);

                return false;
            }
            if (newestPlugin->getMajorVersion() > kNewestMajor) {
                // a real plug-in with that ID and a higher major is installed
                NatronTest::skip(std::string("the newest ") + ids[i] + " is version " +
                                 std::to_string( newestPlugin->getMajorVersion() ) + ", not the test plug-in");

                return false;
            }
            if ( (oldPlugin->getMajorVersion() != kOldMajor) || (newestPlugin->getMajorVersion() != kNewestMajor) ) {
                // getPluginBinary() found another version (e.g. openfx-io's): the test plug-ins were not loaded
                NatronTestPlugin::reportMissing(ids[i]);

                return false;
            }
        } catch (...) {
            NatronTestPlugin::reportMissing(ids[i]);

            return false;
        }
    }

    return true;
}

// a Read or Write node of the project (or of group), as app.createNode(pluginID, major) creates it (major -1: the
// newest)
NodePtr
createIONode(const char* pluginID,
             int major,
             const std::string& filename,
             const NodeCollectionPtr& group = NodeCollectionPtr())
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, group ? group : NodeCollectionPtr( app->getProject() ) );

    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major, 0);
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major == -1 ? -1 : 0, 1);
    args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}

// the lowest registered major of a plug-in, or -1: e.g. 1 for WritePFM when openfx-io is loaded, as on CI
int
lowestMajor(const char* pluginID)
{
    const PluginsMap& plugins = appPTR->getPluginsList();
    PluginsMap::const_iterator found = plugins.find(pluginID);

    if ( ( found == plugins.end() ) || found->second.empty() ) {
        return -1;
    }

    return ( *found->second.begin() )->getMajorVersion(); // ordered by increasing version
}

// Replaces every occurrence of a text in a file
bool
replaceInFile(const QString& filePath,
              const QByteArray& before,
              const QByteArray& after)
{
    QFile file(filePath);

    if ( !file.open(QIODevice::ReadOnly) ) {
        return false;
    }
    QByteArray contents = file.readAll();
    file.close();
    if ( !contents.contains(before) ) {
        return false;
    }
    contents.replace(before, after);
    if ( !file.open(QIODevice::WriteOnly | QIODevice::Truncate) ) {
        return false;
    }

    return file.write(contents) == contents.size();
}

// the major version of the decoder or encoder of a Read or Write node, or -1
int
embeddedMajor(const NodePtr& node)
{
    if (!node) {
        return -1;
    }
    NodePtr embedded;
    if ( ReadNode* read = dynamic_cast<ReadNode*>( node->getEffectInstance().get() ) ) {
        embedded = read->getEmbeddedReader();
    } else if ( WriteNode* write = dynamic_cast<WriteNode*>( node->getEffectInstance().get() ) ) {
        embedded = write->getEmbeddedWriter();
    }
    const Plugin* plugin = embedded ? embedded->getPlugin() : 0;

    return plugin ? plugin->getMajorVersion() : -1;
}

// the value of the plug-in ID parameter of a Read or Write node, or "<no node>"
std::string
pluginIDKnobValue(const NodePtr& node,
                  const char* knobName)
{
    if (!node) {
        return "<no node>";
    }
    KnobStringPtr knob = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(knobName) );

    return knob ? knob->getValue() : "<no knob>";
}
} // anonymous namespace

TEST(ReadWriteVersion, ProjectLoadsSavedVersion)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";

    NodePtr oldRead = createIONode(PLUGINID_OFX_READCDR, kOldMajor, filename);
    NodePtr newestRead = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    NodePtr oldWrite = createIONode(PLUGINID_OFX_WRITEPFM, kOldMajor, filename);
    NodePtr newestWrite = createIONode(PLUGINID_OFX_WRITEPFM, -1, filename);
    // a major that is not installed: the closest one above
    NodePtr missingRead = createIONode(PLUGINID_OFX_READCDR, kOldMajor - 1, filename);
    ASSERT_TRUE(oldRead && newestRead && oldWrite && newestWrite && missingRead);
    EXPECT_EQ( kOldMajor, embeddedMajor(missingRead) );
    EXPECT_EQ( kOldMajor, embeddedMajor(oldRead) );
    EXPECT_EQ( kNewestMajor, embeddedMajor(newestRead) );
    EXPECT_EQ( kOldMajor, embeddedMajor(oldWrite) );
    EXPECT_EQ( kNewestMajor, embeddedMajor(newestWrite) );

    const std::string oldReadName = oldRead->getScriptName();
    const std::string newestReadName = newestRead->getScriptName();
    const std::string oldWriteName = oldWrite->getScriptName();
    const std::string newestWriteName = newestWrite->getScriptName();

    // setting the version parameter (e.g. an exported PyPlug does) does not change the decoder or
    // encoder, so the parameter keeps its version: the project must not load another one
    KnobIntPtr readVersion = std::dynamic_pointer_cast<KnobInt>( newestRead->getKnobByName(kNatronReadNodeParamDecodingPluginVersion) );
    KnobIntPtr writeVersion = std::dynamic_pointer_cast<KnobInt>( newestWrite->getKnobByName(kNatronWriteNodeParamEncodingPluginVersion) );
    ASSERT_TRUE(readVersion && writeVersion);
    readVersion->setValue(kOldMajor);
    writeVersion->setValue(kOldMajor);
    EXPECT_EQ( kNewestMajor, readVersion->getValue() );
    EXPECT_EQ( kNewestMajor, writeVersion->getValue() );
    readVersion.reset();
    writeVersion.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ReadWriteVersion.ntp"), &savedPath ) );
    oldRead.reset();
    newestRead.reset();
    oldWrite.reset();
    newestWrite.reset();
    missingRead.reset();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ReadWriteVersion.ntp") ) );
    EXPECT_EQ( kOldMajor, embeddedMajor( project->getNodeByName(oldReadName) ) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( project->getNodeByName(newestReadName) ) );
    EXPECT_EQ( kOldMajor, embeddedMajor( project->getNodeByName(oldWriteName) ) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( project->getNodeByName(newestWriteName) ) );
}

// The same for a Python project (#1681): its script creates each Read (Write) node with the version of its decoder
// (encoder), as the .ntp loader does, and not with the newest one installed, which the value that the script sets
// later doesn't replace (see above). The script created it with the newest one, and gave the saved version only
// after: a decoder that the load created again from the node's state got it back, but not one that the Read
// replaced, e.g. when the newest major doesn't read the file (Natron-Tests' TestImageKRA lost the values of its
// ReadKrita 2 with Tests/OfxTestPlugin/NatronTestPluginGotoTime.cpp, a ReadKrita 90.0 that reads only its own
// extension, installed).
TEST(ReadWriteVersion, PythonProjectLoadsSavedVersion)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";

    project->resetProject();
    NodePtr oldRead = createIONode(PLUGINID_OFX_READCDR, kOldMajor, filename);
    NodePtr newestRead = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    NodePtr oldWrite = createIONode(PLUGINID_OFX_WRITEPFM, kOldMajor, filename);
    NodePtr newestWrite = createIONode(PLUGINID_OFX_WRITEPFM, -1, filename);
    ASSERT_TRUE(oldRead && newestRead && oldWrite && newestWrite);
    ASSERT_EQ( kOldMajor, embeddedMajor(oldRead) );
    ASSERT_EQ( kOldMajor, embeddedMajor(oldWrite) );
    const std::string oldReadName = oldRead->getScriptName();
    const std::string newestReadName = newestRead->getScriptName();
    const std::string oldWriteName = oldWrite->getScriptName();
    const std::string newestWriteName = newestWrite->getScriptName();
    oldRead.reset();
    newestRead.reset();
    oldWrite.reset();
    newestWrite.reset();
    const QString pyName = QString::fromUtf8("ReadWriteVersion.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, pyName, &savedPath, eProjectFileFormatPython) );
    // the node is created with the version of its decoder (encoder)
    const QString script = QString::fromUtf8( NatronTest::readFile(dir + pyName) );
    const QString oldVersion = QString::fromUtf8(".IntNodeCreationProperty([%1, 0])").arg(kOldMajor);
    const QString newestVersion = QString::fromUtf8(".IntNodeCreationProperty([%1, 0])").arg(kNewestMajor);
    for (const char* name : { kNatronReadNodeParamDecodingPluginVersion, kNatronWriteNodeParamEncodingPluginVersion }) {
        const QString property = QString::fromUtf8("\"" kCreateNodeArgsPropParamValue "_%1\": " NATRON_ENGINE_PYTHON_MODULE_NAME).arg( QString::fromUtf8(name) );
        EXPECT_TRUE( script.contains(property + oldVersion) ) << name << "\n" << script.toStdString();
        EXPECT_TRUE( script.contains(property + newestVersion) ) << name << "\n" << script.toStdString();
    }

    ASSERT_TRUE( project->loadProject(dir, pyName) );
    EXPECT_EQ( kOldMajor, embeddedMajor( project->getNodeByName(oldReadName) ) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( project->getNodeByName(newestReadName) ) );
    EXPECT_EQ( kOldMajor, embeddedMajor( project->getNodeByName(oldWriteName) ) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( project->getNodeByName(newestWriteName) ) );
}

// A project saved by a Natron older than 2.6 has no version parameter: it loads the lowest major of
// the decoder and encoder, which is the one those versions created (e.g. ReadSVG 3, openfx-arena#224),
// while a new node still gets the newest.
TEST(ReadWriteVersion, ProjectWithoutVersionLoadsLowestMajor)
{
    if ( !versionsAvailable() ) {
        return;
    }
    // 90, or the major of the real plug-in with that ID if it is loaded (e.g. openfx-io's WritePFM 1)
    const int readLowest = lowestMajor(PLUGINID_OFX_READCDR);
    const int writeLowest = lowestMajor(PLUGINID_OFX_WRITEPFM);
    ASSERT_TRUE( (0 <= readLowest) && (readLowest <= kOldMajor) );
    ASSERT_TRUE( (0 <= writeLowest) && (writeLowest <= kOldMajor) );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";

    NodePtr read = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    NodePtr write = createIONode(PLUGINID_OFX_WRITEPFM, -1, filename);
    ASSERT_TRUE(read && write);
    EXPECT_EQ( kNewestMajor, embeddedMajor(read) );
    EXPECT_EQ( kNewestMajor, embeddedMajor(write) );
    const std::string readName = read->getScriptName();
    const std::string writeName = write->getScriptName();

    // save the project as an older Natron did: without the version parameters
    KnobIPtr readVersion = read->getKnobByName(kNatronReadNodeParamDecodingPluginVersion);
    KnobIPtr writeVersion = write->getKnobByName(kNatronWriteNodeParamEncodingPluginVersion);
    ASSERT_TRUE(readVersion && writeVersion);
    readVersion->setIsPersistent(false);
    writeVersion->setIsPersistent(false);
    readVersion.reset();
    writeVersion.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ReadWriteNoVersion.ntp"), &savedPath ) );
    read.reset();
    write.reset();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ReadWriteNoVersion.ntp") ) );
    EXPECT_EQ( readLowest, embeddedMajor( project->getNodeByName(readName) ) );
    EXPECT_EQ( writeLowest, embeddedMajor( project->getNodeByName(writeName) ) );

    // a new node in the loaded project gets the newest major
    EXPECT_EQ( kNewestMajor, embeddedMajor( createIONode(PLUGINID_OFX_READCDR, -1, filename) ) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( createIONode(PLUGINID_OFX_WRITEPFM, -1, filename) ) );
}

// A project loaded where its decoder and encoder are not installed keeps their IDs and versions: saved there
// and loaded again where they are installed, it gets the plug-ins and versions it had, not the lowest ones.
TEST(ReadWriteVersion, MissingPluginKeepsVersion)
{
    if ( !versionsAvailable() ) {
        return;
    }
    // Without the decoder or encoder, a Read or Write node needs the default reader and writer of
    // IO.ofx.bundle (openfx-io), else the node is not loaded (e.g. macOS CI has no openfx-io)
    const char* const defaultIDs[] = { PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEOIIO };
    for (const char* id : defaultIDs) {
        if (lowestMajor(id) < 0) {
            NatronTest::skip(std::string("plug-in ") + id + " not found (needs openfx-io in OFX_PLUGIN_PATH)");

            return;
        }
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString projectName = QString::fromUtf8("ReadWriteMissing.ntp");
    const QString projectPath = dir + projectName;
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    // the IDs as they appear in the XML text of the project, and IDs of plug-ins that are not installed
    const QByteArray readID(PLUGINID_OFX_READCDR), writeID(PLUGINID_OFX_WRITEPFM);
    const QByteArray missingReadID = readID + "Missing", missingWriteID = writeID + "Missing";
    // the file name too: the test decoder and encoder read and write "natrontestversion" files, so with
    // only the IDs renamed the Read and Write nodes would create them again, from the file extension
    const QByteArray extension(".natrontestversion"), missingExtension(".natrontestmissing");

    NodePtr read = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    NodePtr write = createIONode(PLUGINID_OFX_WRITEPFM, -1, filename);
    ASSERT_TRUE(read && write);
    EXPECT_EQ( kNewestMajor, embeddedMajor(read) );
    EXPECT_EQ( kNewestMajor, embeddedMajor(write) );
    const std::string readName = read->getScriptName();
    const std::string writeName = write->getScriptName();
    read.reset();
    write.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, projectName, &savedPath, eProjectFileFormatText ) );

    // where the decoder and encoder are not installed: load and save
    ASSERT_TRUE( replaceInFile(projectPath, readID, missingReadID) );
    ASSERT_TRUE( replaceInFile(projectPath, writeID, missingWriteID) );
    ASSERT_TRUE( replaceInFile(projectPath, extension, missingExtension) );
    ASSERT_TRUE( project->loadProject(dir, projectName) );
    // the Read and Write nodes keep the IDs of the missing decoder and encoder, with their version (#1825):
    // before, the ID became that of the plug-in for the file extension (none here), while the version
    // stayed, so the next load gave that version to another plug-in
    EXPECT_EQ( std::string( missingReadID.constData() ), pluginIDKnobValue( project->getNodeByName(readName), kNatronReadNodeParamDecodingPluginID ) );
    EXPECT_EQ( std::string( missingWriteID.constData() ), pluginIDKnobValue( project->getNodeByName(writeName), kNatronWriteNodeParamEncodingPluginID ) );
    ASSERT_TRUE( project->saveProject( dir, projectName, &savedPath, eProjectFileFormatText ) );

    // where they are installed again: the IDs and the versions were saved, so the Read and Write nodes
    // create the same decoder and encoder, in the saved version: the newest, not the lowest
    ASSERT_TRUE( replaceInFile(projectPath, missingReadID, readID) );
    ASSERT_TRUE( replaceInFile(projectPath, missingWriteID, writeID) );
    ASSERT_TRUE( replaceInFile(projectPath, missingExtension, extension) );
    ASSERT_TRUE( project->loadProject(dir, projectName) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( project->getNodeByName(readName) ) );
    EXPECT_EQ( kNewestMajor, embeddedMajor( project->getNodeByName(writeName) ) );
}

// On a project load, the decoder of a Read node (the encoder of a Write node) gets the saved values, then its create
// instance action may change them, which OpenFX allows ("Setting Parameters", ofxParameter.rst), e.g. to update a value
// that an older version saved: ReadOIIO turns an old Output Components Alpha into RGB. The Read (Write) node, which
// holds the decoder's parameters, loaded the saved values a second time, over the plug-in's ones (#2407). The test
// plug-ins turn 1 into 2 in their create instance action; a value they don't change (5) is loaded as saved.
// A Python project saved by Natron loads as the .ntp file: its script creates each Read (Write) node, whose decoder
// (encoder) then got the saved values after its create instance action, and kept 1. It is now created again from the
// values that the script set, as the .ntp loader creates it, and is not told of them as user edits (#2723).
TEST(ReadWriteVersion, ProjectLoadKeepsCreateInstanceValues)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    const char* const kParamUpdated = "natronTestUpdatedOnCreate"; // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp

    struct Case
    {
        const char* pluginID;
        int saved;
        int loaded;
        std::string name;
    };
    Case cases[] = {
        { PLUGINID_OFX_READCDR, 1, 2, std::string() }, // updated by the decoder
        { PLUGINID_OFX_READCDR, 5, 5, std::string() }, // as saved
        { PLUGINID_OFX_WRITEPFM, 1, 2, std::string() }, // updated by the encoder
        { PLUGINID_OFX_WRITEPFM, 5, 5, std::string() }, // as saved
    };
    for (Case& c : cases) {
        NodePtr node = createIONode(c.pluginID, -1, filename);
        ASSERT_TRUE(node);
        KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName(kParamUpdated) );
        ASSERT_TRUE(knob) << c.pluginID;
        knob->setValue(c.saved);
        // set after the create instance action: kept until the project is loaded again
        EXPECT_EQ( c.saved, knob->getValue() );
        c.name = node->getScriptName();
    }
    // both saved from the same project, before either is loaded
    const struct
    {
        ProjectFileFormatEnum format;
        const char* name;
    } formats[] = {
        { eProjectFileFormatText, "ReadWriteCreateInstance.ntp" },
        { eProjectFileFormatPython, "ReadWriteCreateInstance.py" },
    };
    for (const auto& f : formats) {
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
    }
    for (const auto& f : formats) {
        SCOPED_TRACE(f.name);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        for (const Case& c : cases) {
            NodePtr node = project->getNodeByName(c.name);
            ASSERT_TRUE(node) << c.name;
            KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName(kParamUpdated) );
            ASSERT_TRUE(knob) << c.name;
            EXPECT_EQ( c.loaded, knob->getValue() ) << c.name << " (" << c.pluginID << "), saved " << c.saved;
            // the plug-in was told of no value as a user edit: it doesn't update the parameters that depend on them,
            // which the project saved (natronTestUserEdits, Tests/OfxTestPlugin/NatronTestPluginVersions.cpp)
            KnobStringPtr edits = std::dynamic_pointer_cast<KnobString>( node->getKnobByName("natronTestUserEdits") );
            ASSERT_TRUE(edits) << c.name;
            EXPECT_EQ( std::string::npos, edits->getValue().find(kParamUpdated) ) << c.name << ": " << edits->getValue();
        }
    }
}

// The hidden and enabled states of the parameters of a decoder (encoder) are the ones that it sets, not the saved ones,
// which may be stale (e.g. saved by an older version, which showed a parameter that the plug-in now hides for the
// file) (#2408). The .ntp loader gives the decoder the saved states before its create instance action, and no longer
// restores them after it; the Python project loader keeps the states that the decoder (encoder) sets when it handles its
// file after the script: the Write node of a Python project had the states that the export wrote (#2433). The test
// plug-ins hide a parameter in their create instance action and when their file changes; the project saves it shown.
TEST(ReadWriteVersion, ProjectLoadKeepsCreateInstanceStates)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    const char* const kParamHidden = "natronTestHiddenOnCreate"; // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp

    const struct
    {
        ProjectFileFormatEnum format;
        const char* name;
    } formats[] = {
        { eProjectFileFormatText, "ReadWriteStates.ntp" },
        { eProjectFileFormatPython, "ReadWriteStates.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.name);
        project->resetProject();
        std::vector<std::string> names;
        for (const char* pluginID : { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM }) {
            NodePtr node = createIONode(pluginID, -1, filename);
            ASSERT_TRUE(node);
            KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName(kParamHidden) );
            ASSERT_TRUE(knob) << pluginID;
            ASSERT_TRUE( knob->getIsSecret() ) << pluginID; // hidden by the plug-in
            knob->setValue(3); // the project saves the parameter, with its state
            knob->setSecret(false); // a stale state in the project
            names.push_back( node->getScriptName() );
        }
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        for (const std::string& name : names) {
            NodePtr node = project->getNodeByName(name);
            ASSERT_TRUE(node) << name;
            KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName(kParamHidden) );
            ASSERT_TRUE(knob) << name;
            EXPECT_TRUE( knob->getIsSecret() ) << name;
            EXPECT_EQ( 3, knob->getValue() ) << name;
        }
    }
}

// A Python project whose script sets a menu of a decoder with fixed options and no option IDs to an index that is one
// of its options, then to an option that it doesn't have: the menu takes the option at the index, as an .ntp load does
// (KnobChoice::choiceRestorationId()). It kept the missing option, which the project saved after the load with that
// index, and which an .ntp load of that project then dropped (#3038). Natron's export doesn't write both; a script
// written by hand may.
TEST(ReadWriteVersion, PythonProjectMenuTakesTheOptionAtItsIndex)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const kParamFixedMenu = "natronTestFixedMenu"; // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp

    project->resetProject();
    NodePtr read = createIONode( PLUGINID_OFX_READCDR, -1, dir.toStdString() + "image.natrontestversion" );
    ASSERT_TRUE(read);
    const std::string name = read->getScriptName();
    {
        KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kParamFixedMenu) );
        ASSERT_TRUE(menu);
        ASSERT_EQ( KnobChoice::eOptionRestorationSavedIndex, menu->getOptionRestoration() );
        menu->setValue(1);
    }
    const QString pyName = QString::fromUtf8("FixedMenu.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, pyName, &savedPath, eProjectFileFormatPython) );
    // the script also sets an option that the menu doesn't have, after the index
    std::string script = NatronTest::readFile(dir + pyName).toStdString();
    const std::size_t param = script.find( std::string("getParam(\"") + kParamFixedMenu + "\")" );
    ASSERT_NE(std::string::npos, param) << script;
    const std::string setIndex = "param.setValue(1)\n";
    const std::size_t index = script.find(setIndex, param);
    ASSERT_NE(std::string::npos, index) << script;
    const std::size_t lineStart = script.rfind('\n', index) + 1;
    script.insert( index + setIndex.size(), script.substr(lineStart, index - lineStart) + "param.set(\"missing\")\n" );
    {
        QFile file(dir + pyName);
        ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        file.write( script.c_str(), static_cast<qint64>( script.size() ) );
    }

    ASSERT_TRUE( project->loadProject(dir, pyName) );
    read = project->getNodeByName(name);
    ASSERT_TRUE(read);
    KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kParamFixedMenu) );
    ASSERT_TRUE(menu);
    EXPECT_EQ( 1, menu->getValue() );
    EXPECT_EQ( std::string("second"), menu->getActiveEntry().id );
}

// Regression test (#2728): a menu of a decoder whose options come from the describe (first, second) and have no option
// IDs, to which the instance appends an option ("extra", kParamAddedOption), as ReadPSD appends the option of a missing
// ICC profile. The user selects it, and the project is saved. An .ntp load restores it: the plug-in appends it in its
// create instance action, which finds the saved option. A Python project's script runs before the decoder handles its
// file and appends the option: the menu, which still has the options of the describe, kept the index (0), and the
// option was lost. It is now selected once the decoder has appended it.
TEST(ReadWriteVersion, PythonProjectMenuGetsTheOptionThatThePluginAdds)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp
    const char* const kParamAddedMenu = "natronTestAddedMenu";
    const char* const kParamAddedOption = "natronTestAddedOption";

    project->resetProject();
    NodePtr read = createIONode( PLUGINID_OFX_READCDR, -1, dir.toStdString() + "image.natrontestversion" );
    ASSERT_TRUE(read);
    const std::string name = read->getScriptName();
    {
        KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kParamAddedMenu) );
        KnobStringPtr option = std::dynamic_pointer_cast<KnobString>( read->getKnobByName(kParamAddedOption) );
        ASSERT_TRUE(menu && option);
        ASSERT_EQ( 2, menu->getNumEntries() );
        option->setValue("extra");
        ASSERT_EQ( 3, menu->getNumEntries() );
        menu->setValue(2);
        ASSERT_EQ( std::string("extra"), menu->getActiveEntry().id );
    }
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        const QString fileName = QString::fromUtf8(python ? "AddedOption.py" : "AddedOption.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, format) );
        ASSERT_TRUE( project->loadProject(dir, fileName) );
        read = project->getNodeByName(name);
        ASSERT_TRUE(read);
        KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kParamAddedMenu) );
        ASSERT_TRUE(menu);
        EXPECT_EQ( 3, menu->getNumEntries() );
        EXPECT_EQ( 2, menu->getValue() );
        EXPECT_EQ( std::string("extra"), menu->getActiveEntry().id );
    }
}

namespace {
template <class K>
std::shared_ptr<K>
knobOf(const NodePtr& node,
       const char* name)
{
    return node ? std::dynamic_pointer_cast<K>( node->getKnobByName(name) ) : std::shared_ptr<K>();
}

// Tests/OfxTestPlugin/NatronTestPluginVersions.cpp: integer parameters (kParamSetByPlugin is set to 1 by the create
// instance action, to 0 when the file changes), and the record of the user edits that the plug-in is told of ("[" and
// "]" for the brackets, "name=value;" for each change of an integer parameter, "name;" for another parameter), and a
// menu with fixed options and no option IDs (first, second, third), and one with option IDs
const char* const kParamFixedMenuName = "natronTestFixedMenu";
// a menu with the options A, B, C and the option IDs a, b, c, which a load restores by its saved option
const char* const kParamIDMenuName = "natronTestIDMenu";
const char* const kParamUpdated = "natronTestUpdatedOnCreate";
const char* const kParamHiddenOnCreate = "natronTestHiddenOnCreate";
const char* const kParamSetByPlugin = "natronTestSetByPlugin";
const char* const kParamUserEdits = "natronTestUserEdits";

// what the plug-in of node recorded since the last call with the same from
std::string
userEditsSince(const NodePtr& node,
               std::size_t* from)
{
    KnobStringPtr edits = knobOf<KnobString>(node, kParamUserEdits);
    if (!edits) {
        return "no " + std::string(kParamUserEdits);
    }
    const std::string all = edits->getValue();
    const std::string since = (*from <= all.size()) ? all.substr(*from) : all;
    *from = all.size();

    return since;
}

// the record of one user edit of the integer parameter name
std::string
edit(const char* name,
     int value)
{
    return std::string(name) + "=" + std::to_string(value) + ";";
}

// the value of the integer parameter name of node, or -1000
int
intValue(const NodePtr& node,
         const char* name)
{
    const KnobIntPtr knob = knobOf<KnobInt>(node, name);

    return knob ? knob->getValue() : -1000;
}

// the decoder (encoder) of a Read (Write) node
NodePtr
embeddedNode(const NodePtr& node)
{
    const EffectInstance* plugin = node ? node->getEffectInstance().get() : NULL;
    if ( const ReadNode* isRead = dynamic_cast<const ReadNode*>(plugin) ) {
        return isRead->getEmbeddedReader();
    }
    if ( const WriteNode* isWrite = dynamic_cast<const WriteNode*>(plugin) ) {
        return isWrite->getEmbeddedWriter();
    }

    return NodePtr();
}
} // anonymous namespace

// A preset loaded onto a Read (Write) node that exists already: its decoder (encoder) keeps its instance, gets the
// preset's values, and is told of those that changed as of a user edit (kOfxActionInstanceChanged with
// kOfxChangeUserEdited, in one bracket), as OpenFX says of presets; so do the Undo and the Redo of the load (#2423). The
// test calls the Engine functions of LoadNodePresetsCommand (Node::loadPreset(), Node::loadStateBeforePreset()). A
// preset saved from a node without a file keeps the node's file. A preset with another file tells the plug-in of the
// file first, which resets kParamSetByPlugin, and then of the preset's values, which it gets back, also when the node
// had the preset's value before, and of the preset's decoder choice (that of the same plug-in), which the file reset. The
// Undo gives kParamHiddenOnCreate, at its default before the preset, its default back (#2660).
TEST(ReadWriteVersion, PresetLoadTellsThePlugin)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string filename = tmpDir.path().toStdString() + "/image.natrontestversion";
    const std::string otherFilename = tmpDir.path().toStdString() + "/other.natrontestversion";
    // the plug-in is told of a file name in its own bracket
    const std::string fileEdit = "[" + std::string(kOfxImageEffectFileParamName) + ";]";

    for ( const char* pluginID : { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM } ) {
        for ( const std::string& presetFile : { filename, std::string(), otherFilename } ) {
            SCOPED_TRACE( std::string(pluginID) + ( presetFile.empty() ? ", preset without a file" : ", preset with " + presetFile ) );
            NodePtr other = createIONode(pluginID, -1, presetFile);
            ASSERT_TRUE(other);
            const std::vector<std::pair<const char*, int> > presetValues = {
                { kParamUpdated, 7 }, { kParamHiddenOnCreate, 4 }, { kParamSetByPlugin, 4 }
            };
            for (const std::pair<const char*, int>& value : presetValues) {
                KnobIntPtr knob = knobOf<KnobInt>(other, value.first);
                ASSERT_TRUE(knob) << value.first;
                knob->setValue(value.second);
            }
            // a menu that the preset changes, which its load and its Undo tell the plug-in of once, in the bracket
            // (the plug-in records a menu by its name); a menu that it doesn't change is not told
            KnobChoicePtr presetMenu = knobOf<KnobChoice>(other, kParamFixedMenuName);
            ASSERT_TRUE(presetMenu);
            presetMenu->setValue(2);
            const bool otherFile = (presetFile == otherFilename);
            // with another file, the preset also has the decoder choice: the entry of the plug-in, not "Default"
            const char* const choiceName = (pluginID == std::string(PLUGINID_OFX_READCDR)) ? kNatronReadNodeParamDecodingPluginChoice :
                                           kNatronWriteNodeParamEncodingPluginChoice;
            const auto chooseOwnEntry = [pluginID, choiceName](const NodePtr& n) {
                KnobChoicePtr choice = knobOf<KnobChoice>(n, choiceName);
                ASSERT_TRUE(choice);
                const std::vector<ChoiceOption> entries = choice->getEntries_mt_safe();
                const auto found = std::find_if( entries.begin(), entries.end(), [pluginID](const ChoiceOption& entry) {
                    return entry.id == pluginID;
                } );
                ASSERT_TRUE( found != entries.end() );
                choice->setValue( (int)( found - entries.begin() ) );
                ASSERT_EQ( pluginID, choice->getActiveEntry().id );
            };
            if (otherFile) {
                chooseOwnEntry(other);
                // shown in the preset, hidden by the plug-in for the new file: the reload keeps the plug-in's state
                knobOf<KnobInt>(other, kParamHiddenOnCreate)->setSecret(false);
            }

            const NodeSerializationPtr preset = makeDetachedNodeSerialization(other); // as a preset file has it
            ASSERT_TRUE(preset);
            EXPECT_EQ( !presetFile.empty(), preset->hasKnob(kOfxImageEffectFileParamName) );

            NodePtr node = createIONode(pluginID, -1, filename);
            ASSERT_TRUE(node);
            KnobIntPtr updated = knobOf<KnobInt>(node, kParamUpdated);
            ASSERT_TRUE(updated);
            updated->setValue(5);
            ASSERT_EQ( 0, intValue(node, kParamHiddenOnCreate) ); // its default
            if (otherFile) {
                // the preset's values, which the new file resets and the load must give back although they didn't
                // change: a parameter and the decoder choice
                knobOf<KnobInt>(node, kParamSetByPlugin)->setValue(4);
                chooseOwnEntry(node);
            }
            const int setByPluginBefore = intValue(node, kParamSetByPlugin);
            // the command's undo state
            const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
            ASSERT_TRUE(before);
            const NodePtr decoder = embeddedNode(node);
            ASSERT_TRUE(decoder);
            std::shared_ptr<Knob<std::string> > file = knobOf<Knob<std::string> >(node, kOfxImageEffectFileParamName);
            ASSERT_TRUE(file);
            std::size_t from = 0;
            userEditsSince(node, &from);
            // loading a preset with the "Default" decoder choice, even without a file or with the same file, already
            // tells the plug-in of its file, as before (ReadNode::knobChanged() applies the choice); the plug-in's own
            // entry, the choice that the decoder has, doesn't
            const std::string loadEdit = otherFile ? std::string() : fileEdit;
            const std::string changedFile = otherFile ? fileEdit : std::string();

            node->loadPreset(*preset);
            EXPECT_EQ( 7, updated->getValue() );
            EXPECT_EQ( 4, intValue(node, kParamHiddenOnCreate) );
            EXPECT_EQ( 4, intValue(node, kParamSetByPlugin) ); // loaded again after the file
            EXPECT_EQ( otherFile ? otherFilename : filename, file->getValue() );
            EXPECT_EQ( std::string("third"), knobOf<KnobChoice>(node, kParamFixedMenuName)->getActiveEntry().id );
            // the menu, once: with another file, among the knobs that the preset changed, before kParamSetByPlugin,
            // which the file reset and the reload set back
            const std::string menuEdit = std::string(kParamFixedMenuName) + ";";
            const auto values = [otherFile, &menuEdit](int updatedValue, int hiddenValue, int setByPluginValue) {
                return "[" + edit(kParamUpdated, updatedValue) + edit(kParamHiddenOnCreate, hiddenValue) +
                       ( otherFile ? menuEdit + edit(kParamSetByPlugin, setByPluginValue) : edit(kParamSetByPlugin, setByPluginValue) + menuEdit ) + "]";
            };
            const std::string bracket = values(7, 4, 4);
            // the record since the last one, exactly
            const auto expectEdits = [&node, &from](const std::string & first,
                                                    const std::string & last) {
                EXPECT_EQ( first + last, userEditsSince(node, &from) );
            };
            if (otherFile) {
                // the decoder choice of the preset, which the file reset, and its decoder (the same one)
                KnobChoicePtr choice = knobOf<KnobChoice>(node, choiceName);
                ASSERT_TRUE(choice);
                EXPECT_EQ( pluginID, choice->getActiveEntry().id );
                EXPECT_TRUE( knobOf<KnobInt>(node, kParamHiddenOnCreate)->getIsSecret() );
            }
            expectEdits(loadEdit + changedFile, bracket);
            EXPECT_EQ( decoder, embeddedNode(node) ); // not recreated

            node->loadStateBeforePreset(*before); // the Undo
            EXPECT_EQ( 5, updated->getValue() );
            EXPECT_EQ( 0, intValue(node, kParamHiddenOnCreate) ); // its default again
            EXPECT_EQ( setByPluginBefore, intValue(node, kParamSetByPlugin) );
            EXPECT_EQ( filename, file->getValue() );
            if (otherFile) {
                EXPECT_EQ( pluginID, knobOf<KnobChoice>(node, choiceName)->getActiveEntry().id );
            }
            expectEdits( loadEdit + changedFile,
                         values(5, 0, setByPluginBefore) );

            node->loadPreset(*preset); // the Redo
            EXPECT_EQ( 7, updated->getValue() );
            EXPECT_EQ( 4, intValue(node, kParamSetByPlugin) );
            expectEdits(loadEdit + changedFile, bracket);
            EXPECT_EQ( decoder, embeddedNode(node) );
        }
    }
}

// A parameter whose expression reads a menu of a decoder is refreshed when a preset load, or its Undo, changes the
// menu, although the loads block the menu's value changes, so as not to tell the menu's plug-in of it twice
// (BlockedPluginMenuChanges_RAII in Engine/Node.cpp). The parameter's value follows the menu, and its plug-in is told
// of its change, as when the menu changes outside a load (a slave refresh, a user edit for OpenFX). The menu, without
// option IDs, is restored at its saved index, at which the load's clone of the menu (Knob::clone()) refreshes the
// listeners; PresetLoadRefreshesTheExpressionsAtTheRestoredIndex below has another restored index.
TEST(ReadWriteVersion, PresetLoadRefreshesTheExpressionsThatReadAMenu)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string filename = tmpDir.path().toStdString() + "/image.natrontestversion";

    NodePtr other = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(other);
    KnobChoicePtr otherMenu = knobOf<KnobChoice>(other, kParamFixedMenuName);
    ASSERT_TRUE(otherMenu);
    otherMenu->setValue(2);
    const NodeSerializationPtr preset = makeDetachedNodeSerialization(other); // as a preset file has it
    ASSERT_TRUE(preset);

    NodePtr node = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(node);
    KnobChoicePtr menu = knobOf<KnobChoice>(node, kParamFixedMenuName);
    ASSERT_TRUE(menu);
    ASSERT_EQ( 0, menu->getValue() );
    // a parameter of a third node reads the menu
    NodePtr listener = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(listener);
    KnobIntPtr reader = knobOf<KnobInt>(listener, kParamUpdated);
    ASSERT_TRUE(reader);
    reader->setExpression(0, node->getScriptName_mt_safe() + "." + kParamFixedMenuName + ".get()",
                          false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_FALSE( reader->getExpression(0).empty() );
    EXPECT_EQ( 0, reader->getValue() );
    // the command's undo state
    const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
    ASSERT_TRUE(before);
    std::size_t from = 0;
    userEditsSince(listener, &from);

    node->loadPreset(*preset);
    EXPECT_EQ( 2, menu->getValue() );
    EXPECT_EQ( 2, reader->getValue() );
    std::string edits = userEditsSince(listener, &from);
    EXPECT_NE( std::string::npos, edits.find( edit(kParamUpdated, 2) ) ) << edits;

    node->loadStateBeforePreset(*before); // the Undo
    EXPECT_EQ( 0, menu->getValue() );
    EXPECT_EQ( 0, reader->getValue() );
    edits = userEditsSince(listener, &from);
    EXPECT_NE( std::string::npos, edits.find( edit(kParamUpdated, 0) ) ) << edits;
}

namespace {
// the saved index of the menu name in serialization, which keeps its saved option: as a node saved it whose menu had
// that option at index (another file, other layers)
void
setSavedIndex(const NodeSerialization& serialization,
              const char* name,
              int index)
{
    for (const KnobSerializationPtr& value : serialization.getKnobsValues()) {
        if ( value && (value->getName() == name) ) {
            KnobChoice* saved = dynamic_cast<KnobChoice*>( value->getKnob().get() );
            ASSERT_TRUE(saved);
            saved->setValue(index);

            return;
        }
    }
    FAIL() << name << " is not in the serialization";
}
} // anonymous namespace

// A preset whose menu option sits at another index than on the node (the preset was saved from a node whose file gave
// the menu other options): the load clones the saved index, which refreshes the listeners of the menu, then gives the
// menu the index of the option, a change that the load blocks (BlockedPluginMenuChanges_RAII in Engine/Node.cpp): the
// listeners are refreshed again when the block ends. A parameter whose expression reads the menu has the restored index
// (its node's hash changes, which clears the cached result of its expression), and its plug-in was last told of that
// value, not of the saved index, after the load and after its Undo.
TEST(ReadWriteVersion, PresetLoadRefreshesTheExpressionsAtTheRestoredIndex)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string filename = tmpDir.path().toStdString() + "/image.natrontestversion";

    NodePtr other = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(other);
    KnobChoicePtr otherMenu = knobOf<KnobChoice>(other, kParamIDMenuName);
    ASSERT_TRUE(otherMenu);
    ASSERT_EQ( KnobChoice::eOptionRestorationMatch, otherMenu->getOptionRestoration() );
    otherMenu->setValue(2); // c
    const NodeSerializationPtr preset = makeDetachedNodeSerialization(other); // as a preset file has it
    ASSERT_TRUE(preset);
    setSavedIndex(*preset, kParamIDMenuName, 1); // c, saved at index 1

    NodePtr node = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(node);
    KnobChoicePtr menu = knobOf<KnobChoice>(node, kParamIDMenuName);
    ASSERT_TRUE(menu);
    ASSERT_EQ( 0, menu->getValue() ); // a
    NodePtr listener = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(listener);
    KnobIntPtr reader = knobOf<KnobInt>(listener, kParamUpdated);
    ASSERT_TRUE(reader);
    reader->setExpression(0, node->getScriptName_mt_safe() + "." + kParamIDMenuName + ".get()",
                          false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_EQ( 0, reader->getValue() );
    // the command's undo state: a, saved at index 1 too
    const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
    ASSERT_TRUE(before);
    setSavedIndex(*before, kParamIDMenuName, 1);
    std::size_t from = 0;
    userEditsSince(listener, &from);
    // the value of the reader that its plug-in was last told of since the last call
    const auto lastToldValue = [&listener, &from]() {
        const std::string edits = userEditsSince(listener, &from);
        const std::string prefix = std::string(kParamUpdated) + "=";
        const std::size_t last = edits.rfind(prefix);
        if (last == std::string::npos) {
            return std::string("none in ") + edits;
        }

        return edits.substr( last + prefix.size(), edits.find(';', last) - last - prefix.size() );
    };

    node->loadPreset(*preset);
    EXPECT_EQ( 2, menu->getValue() );
    EXPECT_EQ( std::string("c"), menu->getActiveEntry().id );
    EXPECT_EQ( 2, reader->getValue() );
    EXPECT_EQ( std::string("2"), lastToldValue() );

    node->loadStateBeforePreset(*before); // the Undo
    EXPECT_EQ( 0, menu->getValue() );
    EXPECT_EQ( std::string("a"), menu->getActiveEntry().id );
    EXPECT_EQ( 0, reader->getValue() );
    EXPECT_EQ( std::string("0"), lastToldValue() );
}

// The Undo of a preset that added an expression to a parameter of the decoder, which had the same value before: the
// plug-in is told of the parameter, whose expression is gone, although loading the old state changes nothing after the
// expression is dropped (the states are taken before the expression is dropped)
TEST(ReadWriteVersion, PresetUndoTellsThePluginOfDroppedExpression)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string filename = tmpDir.path().toStdString() + "/image.natrontestversion";

    NodePtr other = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(other);
    KnobIntPtr otherUpdated = knobOf<KnobInt>(other, kParamUpdated);
    ASSERT_TRUE(otherUpdated);
    otherUpdated->setExpression(0, "8", false, true);
    const NodeSerializationPtr preset = makeDetachedNodeSerialization(other);
    ASSERT_TRUE(preset);

    NodePtr node = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    ASSERT_TRUE(node);
    KnobIntPtr updated = knobOf<KnobInt>(node, kParamUpdated);
    ASSERT_TRUE(updated);
    updated->setValue(8);
    const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
    ASSERT_TRUE(before);
    node->loadPreset(*preset);
    ASSERT_EQ( "8", updated->getExpression(0) );
    ASSERT_EQ( 8, updated->getValue() );
    std::size_t from = 0;
    userEditsSince(node, &from);

    node->loadStateBeforePreset(*before);
    EXPECT_EQ( "", updated->getExpression(0) );
    EXPECT_EQ( 8, updated->getValue() );
    const std::string edits = userEditsSince(node, &from);
    EXPECT_NE( std::string::npos, edits.find( "[" + edit(kParamUpdated, 8) ) ) << edits;
}

namespace {
// Writes the PyPlug that exporting group makes (Export as PyPlug) into the directory of env, and registers it
bool
exportPyPlug(NodeGroup* group,
             NatronTest::ScopedPyPlugTestEnv& env,
             const QString& dir,
             const std::string& pluginID,
             const std::string& moduleName)
{
    QString script;
    group->exportGroupToPython( QString::fromUtf8( pluginID.c_str() ), QString::fromUtf8( moduleName.c_str() ), QString(), QString(),
                                QString::fromUtf8("Other/Test"), 1, script );

    return NatronTest::writeFile( dir + QLatin1Char('/') + QString::fromUtf8( moduleName.c_str() ) + QString::fromUtf8(".py"), script.toUtf8() ) &&
           env.registerPyPlug(pluginID, moduleName);
}

NodePtr
createPyPlugNode(const std::string& pluginID,
                 const NodeCollectionPtr& group)
{
    CreateNodeArgs args(pluginID, group);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);

    return appPTR->getTopLevelInstance()->createNode(args);
}
} // anonymous namespace

// A PyPlug's script creates its Read (Write) nodes, whose decoders (encoders) run their create instance action then,
// and then sets their values. Once the script has ended, each decoder is told of the values that the script set, as of
// a user edit (#2423); so is the decoder of a PyPlug inside a PyPlug, and of a toolset that creates the nodes. When a
// project restores the values that it saved for the nodes that the script made (#2488), the decoders are told of those
// that change. Before, the plug-ins were told of none of them.
TEST(ReadWriteVersion, PyPlugTellsThePlugin)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    const std::string pluginID = "net.natron.test.ReadWriteUserEdits";
    const std::string moduleName = "NatronTestReadWriteUserEdits";
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() ); // destroyed before tmpDir
    ASSERT_TRUE( env.isValid() );
    env.setLoadFromPyFile(true); // the default: a project loads its PyPlugs from their scripts
    const NatronTest::ProjectResetScope resetProject; // destroyed before env
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    // the Group that is exported, with a Read and a Write whose kParamUpdated is 7
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(groupNode);
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE(group);
    std::vector<std::string> names;
    for ( const char* id : { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM } ) {
        NodePtr node = createIONode(id, -1, filename, group);
        ASSERT_TRUE(node) << id;
        KnobIntPtr updated = knobOf<KnobInt>(node, kParamUpdated);
        ASSERT_TRUE(updated) << id;
        updated->setValue(7);
        names.push_back( node->getScriptName() );
    }
    ASSERT_TRUE( exportPyPlug(group.get(), env, tmpDir.path(), pluginID, moduleName) );
    project->resetProject();

    // the nodes that the script made in instance have value, and their plug-ins were told of it as of a user edit
    // exact: what a script's values give, one record of the file name (told first), then one bracket with the
    // value; a project load tells only the values that change from the script's, among which the parameters that the
    // project resets to their defaults (kParamSetByPlugin)
    const auto check = [&names](const NodePtr & instance,
                                int value,
                                const char* what,
                                bool exact) {
        ASSERT_TRUE(instance) << what;
        NodeGroup* instanceGroup = instance->isEffectGroup();
        ASSERT_TRUE(instanceGroup) << what;
        for (const std::string& name : names) {
            SCOPED_TRACE( std::string(what) + ": " + name );
            NodePtr node = instanceGroup->getNodeByName(name);
            ASSERT_TRUE(node);
            KnobIntPtr updated = knobOf<KnobInt>(node, kParamUpdated);
            ASSERT_TRUE(updated);
            EXPECT_EQ( value, updated->getValue() );
            std::size_t from = 0;
            const std::string edits = userEditsSince(node, &from);
            if (exact) {
                EXPECT_EQ( "[" + std::string(kOfxImageEffectFileParamName) + ";][" + edit(kParamUpdated, value) + "]", edits );
            } else {
                EXPECT_NE( std::string::npos, edits.find( "[" + edit(kParamUpdated, value) ) ) << edits;
            }
        }
    };
    NodePtr instance = createPyPlugNode(pluginID, project);
    check(instance, 7, "PyPlug", true);

    // the project saves the values of the nodes inside; its load restores them on the nodes that the script makes
    ASSERT_TRUE(instance);
    const std::string instanceName = instance->getScriptName();
    for (const std::string& name : names) {
        NodePtr node = instance->isEffectGroup()->getNodeByName(name);
        ASSERT_TRUE(node);
        knobOf<KnobInt>(node, kParamUpdated)->setValue(9);
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("PyPlugUserEdits.ntp"), &savedPath, eProjectFileFormatText ) );
    project->resetProject();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("PyPlugUserEdits.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded) << output;
    check(project->getNodeByName(instanceName), 9, "project", false);
    project->resetProject();

    // a PyPlug that a Python project's script creates with app.createNode() (a script written by hand, or by an
    // earlier build: Natron now writes a PyPlug node as its Group, whose nodes keep their saved values as in a .ntp
    // load): its decoders are told once its own script has ended, although the project's script still runs
    {
        const QString pyName = QString::fromUtf8("PyPlugUserEdits.py");
        ASSERT_TRUE( NatronTest::writeFile( dir + pyName, QByteArray( ( std::string(NATRON_PROJECT_PYTHON_MAGIC "\n"
                                                                                    "lastNode = app.createNode('") + pluginID + "')\n"
                                                                        "lastNode.setScriptName('PyInstance')\n" ).c_str() ) ) );
        testing::internal::CaptureStdout();
        const bool pyLoaded = project->loadProject(dir, pyName);
        const std::string pyOutput = testing::internal::GetCapturedStdout();
        ASSERT_TRUE(pyLoaded) << pyOutput;
        check(project->getNodeByName("PyInstance"), 7, "Python project", false);
        project->resetProject();
    }
    // a Python project that Natron saves: the PyPlug node, written as its Group, keeps the values of its nodes
    {
        NodePtr pyInstance = createPyPlugNode(pluginID, project);
        ASSERT_TRUE(pyInstance);
        const std::string pyInstanceName = pyInstance->getScriptName();
        pyInstance.reset();
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("PyPlugSaved.py"), &savedPath, eProjectFileFormatPython ) );
        project->resetProject();
        testing::internal::CaptureStdout();
        const bool pyLoaded = project->loadProject( dir, QString::fromUtf8("PyPlugSaved.py") );
        const std::string pyOutput = testing::internal::GetCapturedStdout();
        ASSERT_TRUE(pyLoaded) << pyOutput;
        const NodePtr loaded = project->getNodeByName(pyInstanceName);
        ASSERT_TRUE(loaded) << pyOutput;
        EXPECT_TRUE( loaded->isPyPlugFromSavedGroup() ) << pyOutput;
        for (const std::string& name : names) {
            const NodePtr node = loaded->isEffectGroup()->getNodeByName(name);
            ASSERT_TRUE(node) << name;
            EXPECT_EQ( 7, knobOf<KnobInt>(node, kParamUpdated)->getValue() ) << name;
        }
        project->resetProject();
    }

    // a PyPlug that the createInstance() of a script run by AppInstance::loadPythonScript() creates (with the script
    // gate raised, as for a PyPlug): told the same way
    {
        const QString scriptPath = QDir( dir ).filePath( QString::fromUtf8("natronTest2423Script.py") );
        QFile script(scriptPath);
        ASSERT_TRUE( script.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        script.write( QByteArray( ( "def createInstance(app, group):\n"
                                    "    app.createNode('" + pluginID + "')\n" ).c_str() ) );
        script.close();
        const AppInstancePtr app = appPTR->getTopLevelInstance();
        ASSERT_TRUE( app->loadPythonScript( QFileInfo(scriptPath) ) );
        NodePtr scriptInstance;
        NodesList nodes;
        project->getNodes_recursive(nodes, false);
        for (const NodePtr& n : nodes) {
            if ( n->getPluginID() == pluginID ) {
                scriptInstance = n;
            }
        }
        check(scriptInstance, 7, "loadPythonScript", true);
        // loadPythonScript() imported the script and appended its directory to sys.path, where the PyPlug test scope
        // has it too
        std::string err;
        const std::string scriptDir = QFileInfo(scriptPath).path().toStdString();
        const std::string cleanup = "import sys\n"
                                    "sys.modules.pop('natronTest2423Script', None)\n"
                                    "del sys.path[len(sys.path) - 1 - sys.path[::-1].index('" + scriptDir + "')]\n";
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(cleanup, &err, 0) ) << err;
        project->resetProject();
    }

    // a PyPlug inside a PyPlug: a Group with an instance of the PyPlug, exported too
    {
        NodePtr outerNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE(outerNode);
        NodeGroupPtr outer = std::dynamic_pointer_cast<NodeGroup>( outerNode->getEffectInstance() );
        ASSERT_TRUE(outer);
        NodePtr inner = createPyPlugNode(pluginID, outer);
        ASSERT_TRUE(inner);
        ASSERT_NO_THROW( inner->setScriptName("inner") );
        const std::string outerID = pluginID + "Outer";
        ASSERT_TRUE( exportPyPlug(outer.get(), env, tmpDir.path(), outerID, moduleName + "Outer") );
        project->resetProject();
        NodePtr outerInstance = createPyPlugNode(outerID, project);
        ASSERT_TRUE(outerInstance);
        ASSERT_TRUE( outerInstance->isEffectGroup() );
        check(outerInstance->isEffectGroup()->getNodeByName("inner"), 7, "nested PyPlug", true);
        project->resetProject();
    }

    // a toolset (getIsToolset()) whose script creates a Group, and in it the nodes of the PyPlug, with its script
    {
        const std::string toolsetID = pluginID + "Toolset";
        const std::string toolsetModule = moduleName + "Toolset";
        const std::string script = "import " + moduleName + "\n"
                                   "def getPluginID():\n"
                                   "    return '" + toolsetID + "'\n"
                                   "def getLabel():\n"
                                   "    return '" + toolsetModule + "'\n"
                                   "def getIsToolset():\n"
                                   "    return True\n"
                                   "def createInstance(app, group):\n"
                                   "    g = app.createNode('" + std::string(PLUGINID_NATRON_GROUP) + "')\n"
                                   "    g.setScriptName('toolsetGroup')\n"
                                   "    " + moduleName + ".createInstance(app, g)\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8( toolsetModule.c_str() ) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
        ASSERT_TRUE( env.registerPyPlug(toolsetID, toolsetModule, true) );
        EXPECT_FALSE( bool( createPyPlugNode(toolsetID, project) ) ); // a toolset creates no node of its own
        check(project->getNodeByName("toolsetGroup"), 7, "toolset", true);
    }

    // a toolset whose script selects an option of the decoder's menu, then one that the menu doesn't have yet, sets the
    // parameter from which the plug-in appends that option, then changes the file: the file and the knobs that the
    // plug-in is told of are loaded again from copies taken after the script (Node::notifyKnobChanges(), which takes
    // them only when the file or the decoder choice is told, and only of the knobs whose value the script changed:
    // hence the first option, a value change, the second one changing none). The copy keeps the option that the script
    // selected (KnobChoice::getSavedOptionID(), KnobSerialization), so the menu selects it once the plug-in appends it;
    // it had the option at the menu's index, second (#2728).
    {
        project->resetProject();
        const char* const kParamAddedMenu = "natronTestAddedMenu"; // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp
        const char* const kParamAddedOption = "natronTestAddedOption";
        const std::string toolsetID = pluginID + "AddedOption";
        const std::string toolsetModule = moduleName + "AddedOption";
        const std::string otherFile = dir.toStdString() + "other.natrontestversion";
        const std::string script = "def getPluginID():\n"
                                   "    return '" + toolsetID + "'\n"
                                   "def getLabel():\n"
                                   "    return '" + toolsetModule + "'\n"
                                   "def getIsToolset():\n"
                                   "    return True\n"
                                   "def createInstance(app, group):\n"
                                   "    r = app.createReader('" + filename + "')\n"
                                   "    r.setScriptName('addedOption')\n"
                                   "    r.getParam('" + kParamAddedMenu + "').set('second')\n"
                                   "    r.getParam('" + kParamAddedMenu + "').set('extra')\n"
                                   "    r.getParam('" + kParamAddedOption + "').set('extra')\n"
                                   "    r.getParam('" + std::string(kOfxImageEffectFileParamName) + "').set('" +
                                   otherFile + "')\n";
        const QString toolsetFile = dir + QString::fromUtf8( toolsetModule.c_str() ) + QString::fromUtf8(".py");
        ASSERT_TRUE( NatronTest::writeFile( toolsetFile, QByteArray( script.c_str() ) ) );
        ASSERT_TRUE( env.registerPyPlug(toolsetID, toolsetModule, true) );
        testing::internal::CaptureStdout();
        EXPECT_FALSE( bool( createPyPlugNode(toolsetID, project) ) );
        const std::string output = testing::internal::GetCapturedStdout();
        NodePtr addedOption = project->getNodeByName("addedOption");
        ASSERT_TRUE(addedOption) << output;
        KnobFilePtr file = knobOf<KnobFile>(addedOption, kOfxImageEffectFileParamName);
        ASSERT_TRUE(file);
        EXPECT_EQ( otherFile, file->getValue() );
        KnobChoicePtr menu = knobOf<KnobChoice>(addedOption, kParamAddedMenu);
        ASSERT_TRUE(menu);
        EXPECT_EQ( 3, menu->getNumEntries() );
        EXPECT_EQ( std::string("extra"), menu->getActiveEntry().id ) << output;
    }

    // a toolset whose script creates a Read with its file (app.createReader()), whose decoder runs its create instance
    // action in the script and sets kParamSetByPlugin there, which the plug-in isn't told of (not a user edit), and a
    // Read without a file, which has no decoder until the file that the script sets is told
    {
        project->resetProject();
        const std::string toolsetID = pluginID + "Readers";
        const std::string toolsetModule = moduleName + "Readers";
        const std::string script = "def getPluginID():\n"
                                   "    return '" + toolsetID + "'\n"
                                   "def getLabel():\n"
                                   "    return '" + toolsetModule + "'\n"
                                   "def getIsToolset():\n"
                                   "    return True\n"
                                   "def createInstance(app, group):\n"
                                   "    r = app.createReader('" + filename + "')\n"
                                   "    r.setScriptName('withFile')\n"
                                   "    n = app.createNode('" + std::string(PLUGINID_OFX_READCDR) + "')\n"
                                   "    n.setScriptName('noFile')\n"
                                   "    n.getParam('" + std::string(kParamUpdated) + "').set(6)\n"
                                   "    n.getParam('" + std::string(kOfxImageEffectFileParamName) + "').set('" + filename + "')\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8( toolsetModule.c_str() ) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
        ASSERT_TRUE( env.registerPyPlug(toolsetID, toolsetModule, true) );
        testing::internal::CaptureStdout();
        EXPECT_FALSE( bool( createPyPlugNode(toolsetID, project) ) );
        const std::string output = testing::internal::GetCapturedStdout();
        NodePtr withFile = project->getNodeByName("withFile");
        NodePtr noFile = project->getNodeByName("noFile");
        ASSERT_TRUE(withFile && noFile) << output;
        std::size_t from = 0;
        const std::string withFileEdits = userEditsSince(withFile, &from);
        EXPECT_EQ( std::string::npos, withFileEdits.find(kParamSetByPlugin) ) << withFileEdits;
        EXPECT_TRUE( bool( embeddedNode(noFile) ) );
        EXPECT_EQ( 6, intValue(noFile, kParamUpdated) );
        from = 0;
        const std::string noFileEdits = userEditsSince(noFile, &from);
        EXPECT_NE( std::string::npos, noFileEdits.find( edit(kParamUpdated, 6) ) ) << noFileEdits;
    }

    // a toolset whose script sets only kParamSource: the plug-in is told of it as a user edit, and sets kParamDependent
    // itself (kOfxChangePluginEdited), which is not reported as a user edit
    {
        project->resetProject();
        const char* const kParamSource = "natronTestSource"; // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp
        const char* const kParamDependent = "natronTestDependent";
        const std::string toolsetID = pluginID + "Source";
        const std::string toolsetModule = moduleName + "Source";
        const std::string script = "def getPluginID():\n"
                                   "    return '" + toolsetID + "'\n"
                                   "def getLabel():\n"
                                   "    return '" + toolsetModule + "'\n"
                                   "def getIsToolset():\n"
                                   "    return True\n"
                                   "def createInstance(app, group):\n"
                                   "    r = app.createReader('" + filename + "')\n"
                                   "    r.setScriptName('sourceOnly')\n"
                                   "    r.getParam('" + kParamSource + "').set(5)\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8( toolsetModule.c_str() ) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
        ASSERT_TRUE( env.registerPyPlug(toolsetID, toolsetModule, true) );
        testing::internal::CaptureStdout();
        EXPECT_FALSE( bool( createPyPlugNode(toolsetID, project) ) );
        const std::string output = testing::internal::GetCapturedStdout();
        NodePtr sourceOnly = project->getNodeByName("sourceOnly");
        ASSERT_TRUE(sourceOnly) << output;
        EXPECT_EQ( 5, intValue(sourceOnly, kParamDependent) );
        std::size_t from = 0;
        const std::string edits = userEditsSince(sourceOnly, &from);
        EXPECT_NE( std::string::npos, edits.find( "[" + edit(kParamSource, 5) + "]" ) ) << edits;
        EXPECT_EQ( std::string::npos, edits.find(kParamDependent) ) << edits;
    }

    // the values that a Python project's script sets are not told to the plug-ins, then or when a PyPlug is created
    // later
    {
        project->resetProject();
        NodePtr read = createIONode(PLUGINID_OFX_READCDR, -1, filename);
        ASSERT_TRUE(read);
        knobOf<KnobInt>(read, kParamUpdated)->setValue(3);
        const std::string readName = read->getScriptName();
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("UserEdits.py"), &savedPath, eProjectFileFormatPython ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("UserEdits.py") ) );
        read = project->getNodeByName(readName);
        ASSERT_TRUE(read);
        EXPECT_EQ( 3, intValue(read, kParamUpdated) );
        std::size_t from = 0;
        userEditsSince(read, &from);
        ASSERT_TRUE( bool( createPyPlugNode(pluginID, project) ) );
        const std::string edits = userEditsSince(read, &from);
        EXPECT_EQ( std::string::npos, edits.find(kParamUpdated) ) << edits;
    }
}

// A Write that the user added by hand to a Python project that Natron saved: its script doesn't set the encoder's
// ParamExistingInstance, which a saved project always sets (exportKnobValues()), so it loads as the Write of a project
// written by hand. Before, its encoder was created again from the state of its node, as the saved Writes, because the
// file has the header of a saved file; now ParamExistingInstance decides (isEmbeddedPluginOfSavedProject()). The saved
// Write is created again: the test plug-in's create instance action turns
// the 1 of kParamUpdated into 2 (#2723); the Write added by hand keeps its encoder, which got the 1 after its create
// instance action. The Reads of the test have no ParamExistingInstance: they follow the header. As in a project
// written by hand, the Write added by hand is told of the values that the script set (#2338), and updates
// kParamDependent; the saved Write, created again, is not.
TEST(ReadWriteVersion, PythonProjectWriteAddedByHandIsNotCreatedAgain)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp
    const char* const kParamSource = "natronTestSource";
    const char* const kParamDependent = "natronTestDependent";
    const std::string script = "# -*- coding: utf-8 -*-\n"
                               NATRON_PROJECT_PYTHON_MAGIC "\n"
                               NATRON_PROJECT_PYTHON_SAVED_BY "Natron 2.6.0" NATRON_PROJECT_PYTHON_FORMAT_VERSION "1).\n"
                               "\n"
                               "def createProject(app):\n"
                               "    saved = app.createWriter(\"" + filename + "\")\n"
                               "    saved.setScriptName(\"SavedWrite\")\n"
                               "    saved.getParam(\"ParamExistingInstance\").setValue(True)\n"
                               "    saved.getParam(\"" + kParamUpdated + "\").setValue(1)\n"
                               "    saved.getParam(\"" + kParamSource + "\").setValue(5)\n"
                               "    added = app.createWriter(\"" + filename + "\")\n"
                               "    added.setScriptName(\"AddedWrite\")\n"
                               "    added.getParam(\"" + kParamUpdated + "\").setValue(1)\n"
                               "    added.getParam(\"" + kParamSource + "\").setValue(5)\n"
                               "\n"
                               "if __name__ == \"__main__\":\n"
                               "    createProject(app)\n";
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("AddedWrite.py"), QByteArray( script.c_str() ) ) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("AddedWrite.py") ) );
    NodePtr saved = project->getNodeByName("SavedWrite");
    NodePtr added = project->getNodeByName("AddedWrite");
    ASSERT_TRUE(saved && added);
    EXPECT_EQ( kNewestMajor, embeddedMajor(saved) );
    EXPECT_EQ( kNewestMajor, embeddedMajor(added) );
    EXPECT_EQ( 2, intValue(saved, kParamUpdated) ); // created again
    EXPECT_EQ( 1, intValue(added, kParamUpdated) ); // kept
    EXPECT_EQ( 5, intValue(saved, kParamSource) );
    EXPECT_EQ( 5, intValue(added, kParamSource) );
    EXPECT_EQ( 0, intValue(saved, kParamDependent) ); // not told
    EXPECT_EQ( 5, intValue(added, kParamDependent) ); // told
    std::size_t from = 0;
    const std::string savedEdits = userEditsSince(saved, &from);
    EXPECT_EQ( std::string::npos, savedEdits.find(kParamSource) ) << savedEdits;
    from = 0;
    const std::string addedEdits = userEditsSince(added, &from);
    EXPECT_NE( std::string::npos, addedEdits.find( "[" + edit(kParamSource, 5) + "]" ) ) << addedEdits;
}

// A Python project written by hand (app.createReader(), app.createWriter(), then the values of their parameters): the
// decoder (encoder) is told of each value that the script sets as a user edit, after it handled its file, as when the
// user sets the value in the interface, and updates the parameters that depend on it. It loads as the same project
// made in the interface and saved as an .ntp file. The test plug-ins set kParamDependent to the value of kParamSource
// when they are told of a user edit of it; the decoder kept the default of kParamDependent (#2338). That change is the
// plug-in's own (kOfxChangePluginEdited), not a user edit. A script that sets kParamDependent after kParamSource keeps
// its value, as in the interface: the plug-in's reaction to kParamSource changes it, and it gets the script's value
// back before the plug-in is told of it. A Python project saved by Natron sets kParamDependent too, and its plug-ins
// are not told (ProjectLoadKeepsCreateInstanceValues).
TEST(ReadWriteVersion, HandWrittenPythonProjectTellsThePlugin)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp
    const char* const kParamSource = "natronTestSource";
    const char* const kParamDependent = "natronTestDependent";
    // the last one also sets kParamDependent, after kParamSource
    const char* const names[] = { "HandRead", "HandWrite", "HandReadDependent" };
    const int dependents[] = { 5, 5, 7 };

    // the project made in the interface: the user sets kParamSource to 5 on each node, then kParamDependent to 7 on the
    // last one
    project->resetProject();
    {
        const char* const pluginIDs[] = { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM, PLUGINID_OFX_READCDR };
        for (int i = 0; i < 3; ++i) {
            NodePtr node = createIONode(pluginIDs[i], -1, filename);
            ASSERT_TRUE(node);
            node->setScriptName(names[i]);
            KnobIntPtr knob = knobOf<KnobInt>(node, kParamSource);
            ASSERT_TRUE(knob);
            knob->setValue(5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, 0);
            ASSERT_EQ( 5, intValue(node, kParamDependent) ) << names[i]; // told by the interface
            if (dependents[i] != 5) {
                KnobIntPtr dependent = knobOf<KnobInt>(node, kParamDependent);
                ASSERT_TRUE(dependent);
                dependent->setValue(dependents[i], ViewSpec::all(), 0, eValueChangedReasonUserEdited, 0);
            }
        }
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("HandWritten.ntp"), &savedPath ) );

    // the same project, written by hand
    const std::string script = "# -*- coding: utf-8 -*-\n"
                               "# Natron Project\n"
                               "\n"
                               "import NatronEngine\n"
                               "\n"
                               "\n"
                               "def createProject(app):\n"
                               "    read = app.createReader(\"" + filename + "\")\n"
                               "    read.setScriptName(\"" + names[0] + "\")\n"
                               "    read.getParam(\"" + kParamSource + "\").setValue(5)\n"
                               "    write = app.createWriter(\"" + filename + "\")\n"
                               "    write.setScriptName(\"" + names[1] + "\")\n"
                               "    write.getParam(\"" + kParamSource + "\").setValue(5)\n"
                               "    read2 = app.createReader(\"" + filename + "\")\n"
                               "    read2.setScriptName(\"" + names[2] + "\")\n"
                               "    read2.getParam(\"" + kParamSource + "\").setValue(5)\n"
                               "    read2.getParam(\"" + kParamDependent + "\").setValue(7)\n"
                               "\n"
                               "\n"
                               "if __name__ == \"__main__\":\n"
                               "    createProject(app)\n";
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("HandWritten.py"), QByteArray( script.c_str() ) ) );

    for (const char* projectName : { "HandWritten.ntp", "HandWritten.py" }) {
        SCOPED_TRACE(projectName);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(projectName) ) );
        for (int i = 0; i < 3; ++i) {
            const char* const name = names[i];
            NodePtr node = project->getNodeByName(name);
            ASSERT_TRUE(node) << name;
            // the plug-in of the test is the newest (versionsAvailable()): the one of the extension
            EXPECT_EQ( kNewestMajor, embeddedMajor(node) ) << name;
            EXPECT_EQ( 5, intValue(node, kParamSource) ) << name;
            EXPECT_EQ( dependents[i], intValue(node, kParamDependent) ) << name;
        }
    }
    // told once, in its own bracket, as a user edit in the interface; the plug-in's own change of kParamDependent is not
    // a user edit, and the value that the script set after it is told, in its own bracket, after kParamSource
    for (int i = 0; i < 3; ++i) {
        const char* const name = names[i];
        std::size_t from = 0;
        const std::string edits = userEditsSince(project->getNodeByName(name), &from);
        const std::string told = "[" + edit(kParamSource, 5) + "]";
        const std::size_t toldAt = edits.find(told);
        EXPECT_NE( std::string::npos, toldAt ) << name << ": " << edits;
        EXPECT_EQ( edits.find( edit(kParamSource, 5) ), edits.rfind( edit(kParamSource, 5) ) ) << name << ": " << edits;
        if (dependents[i] == 5) {
            EXPECT_EQ( std::string::npos, edits.find(kParamDependent) ) << name << ": " << edits;
        } else {
            const std::size_t dependentAt = edits.find( "[" + edit(kParamDependent, dependents[i]) + "]" );
            EXPECT_NE( std::string::npos, dependentAt ) << name << ": " << edits;
            EXPECT_GT( dependentAt, toldAt ) << name << ": " << edits;
            EXPECT_EQ( edits.find(kParamDependent), edits.rfind(kParamDependent) ) << name << ": " << edits;
        }
    }
}

// A Python project saved by Natron, whose Write's encoder is created again from the state of its node once the script
// has run (#2723). A menu that has no option yet, whose options the encoder sets in its create instance action, as
// WriteOIIO's outputChannels (here kParamEmptyMenu, to which the test encoder appends kParamAddedOption), keeps the
// option that the script set and that the encoder doesn't add (a plane of an input that is not there), as a pending
// option, as an .ntp load keeps it: the state of the node didn't have it (with no option, the menu had fixed options,
// KnobChoice::getPendingOptionID()), and the new encoder lost it. The node's knobs keep the order that they had after
// the script, which "Save" follows when it writes the file again (exportKnobValues()): the knobs of the new encoder came
// after those that the Write node keeps (WriteNodePrivate::destroyWriteNode()). It is the order of a Write that is not
// created again (AddedWrite, added by hand: no ParamExistingInstance). The new encoder is not told of its input as of a
// user edit (as it was when it was created again outside a node tree creation), but it is told of it as after an .ntp
// load (kOfxChangePluginEdited), and the Write keeps its sublabel, its file name, and the label that the script left
// (the node changed it when it got its sublabel back). A reset of a menu that has no option yet removes the option that
// the script set (KnobChoice::onDefaultValueRestored(), the menus of getPendingOptionID()).
TEST(ReadWriteVersion, PythonProjectRecreatedEncoderKeepsTheScriptKnobs)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    // Tests/OfxTestPlugin/NatronTestPluginVersions.cpp
    const char* const kParamEmptyMenu = "natronTestEmptyMenu";
    const char* const kParamAddedOption = "natronTestAddedOption";
    const char* const kParamPluginEdits = "natronTestPluginEdits";
    const std::string label = "label of the script";
    const std::string script = "# -*- coding: utf-8 -*-\n"
                               NATRON_PROJECT_PYTHON_MAGIC "\n"
                               NATRON_PROJECT_PYTHON_SAVED_BY "Natron 2.6.0" NATRON_PROJECT_PYTHON_FORMAT_VERSION "1).\n"
                               "\n"
                               "def createProject(app):\n"
                               "    saved = app.createWriter(\"" + filename + "\")\n"
                               "    saved.setScriptName(\"SavedWrite\")\n"
                               "    saved.getParam(\"ParamExistingInstance\").setValue(True)\n"
                               "    saved.getParam(\"" + kParamAddedOption + "\").setValue(\"extra\")\n"
                               "    saved.getParam(\"" + kParamEmptyMenu + "\").setValue(0)\n"
                               "    saved.getParam(\"" + kParamEmptyMenu + "\").set(\"missing\")\n"
                               "    saved.getParam(\"" + kUserLabelKnobName + "\").setValue(\"" + label + "\")\n"
                               "    added = app.createWriter(\"" + filename + "\")\n"
                               "    added.setScriptName(\"AddedWrite\")\n"
                               "    added.getParam(\"" + kParamEmptyMenu + "\").set(\"missing\")\n"
                               "    added.getParam(\"" + kUserLabelKnobName + "\").setValue(\"" + label + "\")\n"
                               "    dot = app.createNode(\"" + std::string(PLUGINID_NATRON_DOT) + "\")\n"
                               "    saved.connectInput(0, dot)\n"
                               "    added.connectInput(0, dot)\n"
                               "\n"
                               "if __name__ == \"__main__\":\n"
                               "    createProject(app)\n";
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("EmptyMenu.py"), QByteArray( script.c_str() ) ) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("EmptyMenu.py") ) );
    NodePtr saved = project->getNodeByName("SavedWrite");
    NodePtr added = project->getNodeByName("AddedWrite");
    ASSERT_TRUE(saved && added);
    KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( saved->getKnobByName(kParamEmptyMenu) );
    ASSERT_TRUE(menu);
    EXPECT_EQ( 1, menu->getNumEntries() ); // extra
    EXPECT_EQ( std::string("missing"), menu->getPendingOptionID() );
    std::vector<std::string> savedOrder, addedOrder;
    for (const KnobIPtr& knob : saved->getKnobs()) {
        savedOrder.push_back( knob->getName() );
    }
    for (const KnobIPtr& knob : added->getKnobs()) {
        addedOrder.push_back( knob->getName() );
    }
    EXPECT_EQ(addedOrder, savedOrder);
    // the new encoder is not told of its input as of a user edit, after which GenericWriter takes its input
    // premultiplication from its input, replacing the saved one: an .ntp load tells it once the inputs are connected,
    // as kOfxChangePluginEdited (OfxEffectInstance::onInputsRestoredAfterProjectLoad())
    std::size_t from = 0;
    const std::string savedEdits = userEditsSince(saved, &from);
    EXPECT_EQ( std::string::npos, savedEdits.find(kOfxImageEffectSimpleSourceClipName ";") ) << savedEdits;
    KnobStringPtr pluginEditsKnob = knobOf<KnobString>(saved, kParamPluginEdits);
    ASSERT_TRUE(pluginEditsKnob);
    const std::string pluginEdits = pluginEditsKnob->getValue();
    EXPECT_NE( std::string::npos, pluginEdits.find(kOfxImageEffectSimpleSourceClipName ";") ) << pluginEdits;
    // the Write keeps its sublabel and the label that the script left, which has no sublabel tag
    // (Node::restoreSublabel()), as a Write that is not created again
    KnobStringPtr savedSublabel = knobOf<KnobString>(saved, kNatronOfxParamStringSublabelName);
    KnobStringPtr addedSublabel = knobOf<KnobString>(added, kNatronOfxParamStringSublabelName);
    ASSERT_TRUE(savedSublabel && addedSublabel);
    EXPECT_EQ( std::string("image.natrontestversion"), addedSublabel->getValue() );
    EXPECT_EQ( addedSublabel->getValue(), savedSublabel->getValue() );
    KnobStringPtr savedLabel = knobOf<KnobString>(saved, kUserLabelKnobName);
    KnobStringPtr addedLabel = knobOf<KnobString>(added, kUserLabelKnobName);
    ASSERT_TRUE(savedLabel && addedLabel);
    EXPECT_EQ( label, addedLabel->getValue() );
    EXPECT_EQ( label, savedLabel->getValue() );
    // AddedWrite's menu has no option (no kParamAddedOption): it keeps the script's option as pending until a reset
    KnobChoicePtr emptyMenu = std::dynamic_pointer_cast<KnobChoice>( added->getKnobByName(kParamEmptyMenu) );
    ASSERT_TRUE(emptyMenu);
    ASSERT_EQ( 0, emptyMenu->getNumEntries() );
    EXPECT_EQ( std::string("missing"), emptyMenu->getPendingOptionID() );
    emptyMenu->resetToDefaultValue(0);
    EXPECT_EQ( std::string(), emptyMenu->getPendingOptionID() );
}

// A Python project saved by Natron with an expression on a parameter of a decoder (encoder), or with an expression
// elsewhere that reads a parameter of a decoder: the decoder, which a Python project creates again from its state once
// the script has run (#2723), would lose its expressions and links with its knobs. It is kept, with its expression,
// and gets the values after its create instance action, as before: the test plug-in's create instance action doesn't
// turn the saved 1 of kParamUpdated into 2, as it does for a decoder created again. It reads its file as after an
// .ntp load, not as a user edit, which would take from the file the parameters that the project saved.
TEST(ReadWriteVersion, PythonProjectKeepsTheExpressionsOfADecoder)
{
    if ( !versionsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string filename = dir.toStdString() + "image.natrontestversion";
    const std::string expression = "thisNode." + std::string(kParamUpdated) + ".get() + 1";

    project->resetProject();
    std::vector<std::string> names;
    for (const char* pluginID : { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM }) {
        NodePtr node = createIONode(pluginID, -1, filename);
        ASSERT_TRUE(node);
        KnobIntPtr updated = knobOf<KnobInt>(node, kParamUpdated);
        KnobIntPtr dependent = knobOf<KnobInt>(node, kParamSetByPlugin);
        ASSERT_TRUE(updated && dependent) << pluginID;
        updated->setValue(5);
        dependent->setExpression(0, expression, false /*hasRetVariable*/, true /*failIfInvalid*/);
        ASSERT_EQ( 6, dependent->getValue() ) << pluginID;
        names.push_back( node->getScriptName() );
    }
    // a Read whose kParamUpdated an expression of a Write reads (listeners)
    NodePtr listened = createIONode(PLUGINID_OFX_READCDR, -1, filename);
    NodePtr listener = createIONode(PLUGINID_OFX_WRITEPFM, -1, filename);
    ASSERT_TRUE(listened && listener);
    const std::string listenedName = listened->getScriptName();
    const std::string listenerName = listener->getScriptName();
    const std::string listenerExpression = listenedName + "." + std::string(kParamUpdated) + ".get() + 1";
    {
        KnobIntPtr listenedValue = knobOf<KnobInt>(listened, kParamUpdated);
        KnobIntPtr listenerValue = knobOf<KnobInt>(listener, kParamSetByPlugin);
        ASSERT_TRUE(listenedValue && listenerValue);
        listenedValue->setValue(1);
        listenerValue->setExpression(0, listenerExpression, false /*hasRetVariable*/, true /*failIfInvalid*/);
        ASSERT_EQ( 2, listenerValue->getValue() );
    }
    listened.reset();
    listener.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Expression.py"), &savedPath, eProjectFileFormatPython ) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Expression.py") ) );
    for (const std::string& name : names) {
        NodePtr node = project->getNodeByName(name);
        ASSERT_TRUE(node) << name;
        KnobIntPtr dependent = knobOf<KnobInt>(node, kParamSetByPlugin);
        ASSERT_TRUE(dependent) << name;
        EXPECT_EQ( expression, dependent->getExpression(0) ) << name;
        EXPECT_EQ( 6, dependent->getValue() ) << name;
        std::size_t from = 0;
        const std::string edits = userEditsSince(node, &from);
        EXPECT_EQ( std::string::npos, edits.find(kOfxImageEffectFileParamName) ) << name << ": " << edits;
    }
    listened = project->getNodeByName(listenedName);
    listener = project->getNodeByName(listenerName);
    ASSERT_TRUE(listened && listener);
    EXPECT_EQ( 1, intValue(listened, kParamUpdated) ); // kept: not updated by a create instance action
    KnobIntPtr listenerValue = knobOf<KnobInt>(listener, kParamSetByPlugin);
    ASSERT_TRUE(listenerValue);
    EXPECT_EQ( listenerExpression, listenerValue->getExpression(0) );
    EXPECT_EQ( 2, listenerValue->getValue() );
    std::size_t from = 0;
    const std::string edits = userEditsSince(listened, &from);
    EXPECT_EQ( std::string::npos, edits.find(kOfxImageEffectFileParamName) ) << edits;
}
