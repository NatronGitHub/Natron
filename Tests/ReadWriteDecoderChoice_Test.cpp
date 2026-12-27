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

// The decoder of a Read node and the encoder of a Write node, chosen in their Decoder/Encoder menu, with
// the openfx-io plug-ins and PNG files (ReadPNG and WritePNG, or ReadOIIO and WriteOIIO): a choice that
// isn't the default plug-in of the file extension is kept when the project is saved and loaded (#1783). The
// parameters of a Read node set before its first file name are kept when that file creates its decoder (#1784). A Python
// project loads when its ReadOIIO node has a layer that its file does not have (#2099), and keeps the defaults that
// the decoder or the encoder set for its file (#2010). Another thread reads the decoder or the encoder while the main
// thread replaces it, as the scheduler and render threads do.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm> // std::any_of
#include <atomic>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OcioParamNames.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/Settings.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// a movie of 10 frames at 30 fps, 16x16, opaque (Tests/data), made by (one command line)
//   ffmpeg -f lavfi -i "color=c=0x808080:s=16x16:r=30" -frames:v 10 -c:v mpeg4 -q:v 2 -pix_fmt yuv420p
//          -map_metadata -1 -fflags +bitexact -flags:v +bitexact ReadFrameRate-30fps-10frames.mp4
const char kMovie[] = "ReadFrameRate-30fps-10frames.mp4";

// a 1x1 RGBA PNG image
const char kPNG[] =
    "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52\x00\x00\x00\x01\x00\x00\x00\x01\x08\x06\x00\x00"
    "\x00\x1f\x15\xc4\x89\x00\x00\x00\x0d\x49\x44\x41\x54\x78\x9c\x63\x68\x70\x50\xf8\x0f\x00\x04\x04\x01\xe0\xf2\xeb"
    "\x80\xf9\x00\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82";

bool
writePNG(const QString& path)
{
    QFile file(path);

    return file.open(QIODevice::WriteOnly) && ( file.write(kPNG, sizeof(kPNG) - 1) == qint64(sizeof(kPNG) - 1) );
}

// A Read (Write) node of the project, with a file name or none
NodePtr
createIONode(const char* pluginID,
             const std::string& filename)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );

    if ( !filename.empty() ) {
        args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
    } else {
        // without a file name, a node that isn't created silently asks for a file (and fails without a GUI)
        args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    }
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}

// The ID of the decoder (encoder) of a Read (Write) node, or "<none>"
std::string
embeddedPluginID(const NodePtr& node)
{
    NodePtr embedded;

    if (node) {
        if ( ReadNode* read = dynamic_cast<ReadNode*>( node->getEffectInstance().get() ) ) {
            embedded = read->getEmbeddedReader();
        } else if ( WriteNode* write = dynamic_cast<WriteNode*>( node->getEffectInstance().get() ) ) {
            embedded = write->getEmbeddedWriter();
        }
    }

    return embedded ? embedded->getPluginID() : std::string("<none>");
}

// The ID of the active entry of the Decoder (Encoder) menu, or "<none>"
std::string
menuEntryID(const NodePtr& node,
            const char* knobName)
{
    KnobChoicePtr knob = node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(knobName) ) : KnobChoicePtr();

    return knob ? knob->getActiveEntry().id : std::string("<none>");
}

// The value of a string parameter (e.g. the plug-in ID of a Read or Write node), or "<none>"
std::string
pluginIDKnobValue(const NodePtr& node,
                  const char* knobName)
{
    KnobStringPtr knob = node ? std::dynamic_pointer_cast<KnobString>( node->getKnobByName(knobName) ) : KnobStringPtr();

    return knob ? knob->getValue() : std::string("<none>");
}

// A bundled decoder (encoder) of the "png" extension that isn't its default one, or an empty string
std::string
nonDefaultPluginForPNG(bool reader)
{
    IOPluginSetForFormat plugins;
    std::string defaultID;

    if (reader) {
        appPTR->getReadersForFormat("png", &plugins);
        defaultID = appPTR->getReaderPluginIDForFileType("png");
    } else {
        appPTR->getWritersForFormat("png", &plugins);
        defaultID = appPTR->getWriterPluginIDForFileType("png");
    }
    // by decreasing score, as in the menu
    for (IOPluginSetForFormat::reverse_iterator it = plugins.rbegin(); it != plugins.rend(); ++it) {
        const bool bundled = reader ? ReadNode::isBundledReader(it->pluginID, false) : WriteNode::isBundledWriter(it->pluginID, false);
        if ( bundled && (it->pluginID != defaultID) ) {
            return it->pluginID;
        }
    }

    return std::string();
}

// The directory of the committed test files (Tests/data), or an empty string if it isn't there
QString
dataDir()
{
#ifdef NATRON_TESTS_DATA_DIR
    const QString d = QString::fromUtf8(NATRON_TESTS_DATA_DIR) + QLatin1Char('/');
    if ( QFile::exists( d + QString::fromUtf8(kMovie) ) ) {
        return d;
    }
#endif

    return QString();
}

// The project formats, the Python one last
const struct
{
    ProjectFileFormatEnum format;
    const char* name;
} kFormats[] = {
    { eProjectFileFormatText, "ReadParameters.ntp" },
    { eProjectFileFormatPython, "ReadParameters.py" },
};
} // anonymous namespace

// A decoder or encoder chosen in the menu that isn't the default one of the file extension is the one
// that the loaded project creates, and the menu still shows it, in the three project file formats (#1783): a
// Python project gave the Read node the default decoder of the extension once the script had run.
TEST(ReadWriteDecoderChoice, NonDefaultChoiceKeptOnReload)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEPNG, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    const std::string decoderID = nonDefaultPluginForPNG(true);
    const std::string encoderID = nonDefaultPluginForPNG(false);
    ASSERT_FALSE( decoderID.empty() );
    ASSERT_FALSE( encoderID.empty() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );

    const struct
    {
        ProjectFileFormatEnum format;
        const char* name;
    } formats[] = {
        { eProjectFileFormatText, "DecoderChoice.ntp" },
        { eProjectFileFormatBinary, "DecoderChoiceBinary.ntp" },
        { eProjectFileFormatPython, "DecoderChoice.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.name);
        project->resetProject();
        NodePtr read = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + "input.png" );
        NodePtr write = createIONode( PLUGINID_NATRON_WRITE, dir.toStdString() + "output.png" );
        ASSERT_TRUE(read && write);
        KnobChoicePtr decoderMenu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kNatronReadNodeParamDecodingPluginChoice) );
        KnobChoicePtr encoderMenu = std::dynamic_pointer_cast<KnobChoice>( write->getKnobByName(kNatronWriteNodeParamEncodingPluginChoice) );
        ASSERT_TRUE(decoderMenu && encoderMenu);
        // as the user does in the menu
        decoderMenu->setValueFromID(decoderID, 0);
        encoderMenu->setValueFromID(encoderID, 0);
        decoderMenu.reset();
        encoderMenu.reset();
        ASSERT_EQ( decoderID, embeddedPluginID(read) );
        ASSERT_EQ( encoderID, embeddedPluginID(write) );
        // a parameter of the decoder, which a replaced decoder would reset
        KnobChoicePtr before = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName("before") );
        ASSERT_TRUE(before);
        ASSERT_GE(before->getNumEntries(), 2);
        const int beforeValue = (before->getDefaultValue(0) + 1) % before->getNumEntries();
        before->setValue(beforeValue);
        before.reset();
        const std::string readName = read->getScriptName();
        const std::string writeName = write->getScriptName();
        read.reset();
        write.reset();

        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        read = project->getNodeByName(readName);
        write = project->getNodeByName(writeName);
        EXPECT_EQ( decoderID, embeddedPluginID(read) );
        EXPECT_EQ( decoderID, pluginIDKnobValue(read, kNatronReadNodeParamDecodingPluginID) );
        EXPECT_EQ( decoderID, menuEntryID(read, kNatronReadNodeParamDecodingPluginChoice) );
        before = read ? std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName("before") ) : KnobChoicePtr();
        ASSERT_TRUE(before);
        EXPECT_EQ( beforeValue, before->getValue() );
        before.reset();
        EXPECT_EQ( encoderID, embeddedPluginID(write) );
        EXPECT_EQ( encoderID, pluginIDKnobValue(write, kNatronWriteNodeParamEncodingPluginID) );
        EXPECT_EQ( encoderID, menuEntryID(write, kNatronWriteNodeParamEncodingPluginChoice) );
    }
}

// The parameters of a Read node that are kept when its file changes (onMissingFrame, before, after,
// customFps, frameRate: see genericReaderKnobNames in Engine/ReadNode.cpp), set before its first file name,
// are kept when that file name creates its decoder, as for the Write node (#1574): they were reset to the
// defaults of the decoder (#1784).
TEST(ReadWriteDecoderChoice, ReadKnobsSetBeforeTheFirstFileAreKept)
{
    // ReadOIIO is the placeholder decoder of a Read node without a file (READ_NODE_DEFAULT_READER)
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );
    const NatronTest::ProjectResetScope resetProject; // the Read node sets the project format to its 1x1 file
    NatronTest::NodeScope nodes;

    NodePtr read = nodes.add( createIONode( PLUGINID_NATRON_READ, std::string() ) );
    ASSERT_TRUE(read);
    // another value than the default one
    int choiceValues[3];
    const char* const choiceNames[3] = { "onMissingFrame", "before", "after" };
    for (int i = 0; i < 3; ++i) {
        SCOPED_TRACE(choiceNames[i]);
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(choiceNames[i]) );
        ASSERT_TRUE(knob);
        ASSERT_GE(knob->getNumEntries(), 2);
        choiceValues[i] = (knob->getDefaultValue(0) + 1) % knob->getNumEntries();
        knob->setValue(choiceValues[i]);
    }
    KnobBoolPtr customFps = std::dynamic_pointer_cast<KnobBool>( read->getKnobByName("customFps") );
    KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( read->getKnobByName("frameRate") );
    ASSERT_TRUE(customFps && frameRate);
    const bool customFpsValue = !customFps->getDefaultValue(0);
    const double frameRateValue = frameRate->getDefaultValue(0) + 1.5;
    customFps->setValue(customFpsValue);
    frameRate->setValue(frameRateValue);
    customFps.reset();
    frameRate.reset();

    KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( read->getKnobByName(kOfxImageEffectFileParamName) );
    ASSERT_TRUE(file);
    file->setValue( dir.toStdString() + "input.png" );
    file.reset();
    ASSERT_EQ( appPTR->getReaderPluginIDForFileType("png"), embeddedPluginID(read) );

    for (int i = 0; i < 3; ++i) {
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(choiceNames[i]) );
        ASSERT_TRUE(knob) << choiceNames[i];
        EXPECT_EQ( choiceValues[i], knob->getValue() ) << choiceNames[i];
    }
    customFps = std::dynamic_pointer_cast<KnobBool>( read->getKnobByName("customFps") );
    frameRate = std::dynamic_pointer_cast<KnobDouble>( read->getKnobByName("frameRate") );
    ASSERT_TRUE(customFps && frameRate);
    EXPECT_EQ( customFpsValue, customFps->getValue() );
    EXPECT_EQ( frameRateValue, frameRate->getValue() );
    // the decoder got the change of customFps: it enables Frame Rate
    EXPECT_TRUE( frameRate->isEnabled(0) );
}

// The parameters that the decoder guesses from its file are still guessed, also for a first file that doesn't
// exist yet (e.g. a sequence not rendered yet): ParamExistingInstance, which the placeholder decoder of a Read
// node without a file has, is not kept for the first decoder (#1784).
TEST(ReadWriteDecoderChoice, ReadGuessesFromItsFirstFile)
{
    // ReadOIIO: the placeholder decoder, see ReadKnobsSetBeforeTheFirstFileAreKept
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );
    const NatronTest::ProjectResetScope resetProject; // the Read node sets the project format to its 1x1 file
    NatronTest::NodeScope nodes;

    // the parameters guessed from the file by a Read node created with it
    NodePtr reference = nodes.add( createIONode( PLUGINID_NATRON_READ, dir.toStdString() + "input.png" ) );
    ASSERT_TRUE(reference);
    const char* const guessedNames[2] = { "outputComponents", "filePremult" };

    // the first file name of a Read node created without a file exists...
    NodePtr read = nodes.add( createIONode( PLUGINID_NATRON_READ, std::string() ) );
    // ...or not yet
    NodePtr laterRead = nodes.add( createIONode( PLUGINID_NATRON_READ, std::string() ) );
    ASSERT_TRUE(read && laterRead);
    KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( read->getKnobByName(kOfxImageEffectFileParamName) );
    KnobFilePtr laterFile = std::dynamic_pointer_cast<KnobFile>( laterRead->getKnobByName(kOfxImageEffectFileParamName) );
    ASSERT_TRUE(file && laterFile);
    file->setValue( dir.toStdString() + "input.png" );
    laterFile->setValue( dir.toStdString() + "notyet.png" );
    file.reset();
    laterFile.reset();

    for (const char* name : guessedNames) {
        KnobChoicePtr expected = std::dynamic_pointer_cast<KnobChoice>( reference->getKnobByName(name) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(name) );
        ASSERT_TRUE(expected && knob) << name;
        EXPECT_EQ( expected->getActiveEntry().id, knob->getActiveEntry().id ) << name;
    }
    KnobBoolPtr existingInstance = std::dynamic_pointer_cast<KnobBool>( laterRead->getKnobByName("ParamExistingInstance") );
    ASSERT_TRUE(existingInstance);
    EXPECT_FALSE( existingInstance->getValue() );
}

// A project whose ReadOIIO node has an output layer that its file doesn't have (an RGBA file saved with "Color.RGB", as
// in the TestImageTGA project of Natron-Tests), with a WriteOIIO node below it. Saved as .ntp, or as a Python project,
// whose decoder Natron creates again with the saved values once the script has run (#2723), the decoder gets the layer
// before its create instance action, where ReadOIIO replaces a layer that its file doesn't have with the first layer of
// the file: both formats load the same layer. A decoder of a Python project that keeps its instance (here because a
// parameter has an expression) reads its file once the script has run instead: ReadOIIO sets its layer under a lock
// that its getClipComponents takes, and the change was evaluated at once, inside the action, where the clip preferences
// of the WriteOIIO node asked for the components of the Read node, which deadlocked (#2099). It loads, and keeps the
// saved layer, which the script gives back once the decoder has read its file.
TEST(ReadWriteDecoderChoice, PythonProjectWithALayerNotInTheFileLoads)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );
    project->resetProject();

    NodePtr read = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + "input.png" );
    ASSERT_TRUE(read);
    KnobChoicePtr decoderMenu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kNatronReadNodeParamDecodingPluginChoice) );
    ASSERT_TRUE(decoderMenu);
    decoderMenu->setValueFromID(PLUGINID_OFX_READOIIO, 0);
    decoderMenu.reset();
    ASSERT_EQ( PLUGINID_OFX_READOIIO, embeddedPluginID(read) );
    ASSERT_EQ( "Color.RGBA", pluginIDKnobValue(read, "outputLayerChoice") );
    // the clip preferences of WriteOIIO, below, ask for the components of the Read node (as in TestImageTGA)
    NodePtr write = createIONode( PLUGINID_NATRON_WRITE, dir.toStdString() + "output.png" );
    ASSERT_TRUE(write);
    KnobChoicePtr encoderMenu = std::dynamic_pointer_cast<KnobChoice>( write->getKnobByName(kNatronWriteNodeParamEncodingPluginChoice) );
    ASSERT_TRUE(encoderMenu);
    encoderMenu->setValueFromID(PLUGINID_OFX_WRITEOIIO, 0);
    encoderMenu.reset();
    ASSERT_EQ( PLUGINID_OFX_WRITEOIIO, embeddedPluginID(write) );
    ASSERT_TRUE( write->connectInput(read, 0) );
    write.reset();
    const std::string readName = read->getScriptName();
    read.reset();

    const struct
    {
        ProjectFileFormatEnum format;
        const char* name;
        const char* saved; // the layer of the Read node, as the file writes it
        bool expression; // a script line that sets an expression on a parameter of the decoder, after the others
    } files[] = {
        { eProjectFileFormatText, "LayerNotInTheFile.ntp", "Color.RGBA", false },
        { eProjectFileFormatPython, "LayerNotInTheFile.py", "\"Color.RGBA\"", false },
        { eProjectFileFormatPython, "LayerNotInTheFileKept.py", "\"Color.RGBA\"", true },
    };
    for (const auto& file : files) {
        const QString name = QString::fromUtf8(file.name);
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, name, &savedPath, file.format ) ) << file.name;
    }
    std::string layers[3];
    for (int i = 0; i < 3; ++i) {
        const QString name = QString::fromUtf8(files[i].name);
        QFile saved(dir + name);
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        QByteArray content = saved.readAll();
        saved.close();
        // only the layer of the Read node
        const QByteArray rgba(files[i].saved);
        ASSERT_EQ( 1, content.count(rgba) ) << files[i].name;
        content.replace( rgba, QByteArray(rgba).replace("Color.RGBA", "Color.RGB") );
        if (files[i].expression) {
            content += QByteArray::fromStdString("app.getNode(\"" + readName + "\").getParam(\"timeOffset\").setExpression(\"0\", False)\n");
        }
        ASSERT_TRUE( saved.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        ASSERT_EQ( content.size(), saved.write(content) );
        saved.close();

        {
            NatronTest::Watchdog watchdog("ReadWriteDecoderChoice.PythonProjectWithALayerNotInTheFileLoads");
            ASSERT_TRUE( project->loadProject(dir, name) ) << files[i].name;
        }
        read = project->getNodeByName(readName);
        EXPECT_EQ( PLUGINID_OFX_READOIIO, embeddedPluginID(read) ) << files[i].name;
        layers[i] = pluginIDKnobValue(read, "outputLayerChoice");
        if (files[i].expression) {
            KnobIPtr timeOffset = read->getKnobByName("timeOffset");
            ASSERT_TRUE(timeOffset);
            EXPECT_EQ( "0", timeOffset->getExpression(0) ); // the decoder kept its instance
        }
        read.reset();
    }
    EXPECT_EQ( "Color.RGBA", layers[0] );
    EXPECT_EQ( layers[0], layers[1] );
    EXPECT_EQ( "Color.RGB", layers[2] );
}

// The defaults of a decoder that differ from its declared ones: First Frame, Last Frame and Starting Time, which
// GenericReader sets from its file when the user picks it, set here as it sets them, and the OCIO input colorspace,
// whose default the decoder doesn't change but a project load can restore (e.g. a Natron 2.5 .ntp file that saved
// it). An .ntp restores them, and a Python project gave the decoder's own defaults back (#2010).
TEST(ReadWriteDecoderChoice, DecoderDefaultsAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );

    const struct
    {
        ProjectFileFormatEnum format;
        const char* name;
    } formats[] = {
        { eProjectFileFormatText, "DecoderDefaults.ntp" },
        { eProjectFileFormatPython, "DecoderDefaults.py" },
    };
    const char* const frameNames[] = { "firstFrame", "lastFrame", "startingTime" };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.name);
        project->resetProject();
        NodePtr read = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + "input.png" );
        ASSERT_TRUE(read);
        int frameDefaults[3];
        for (int i = 0; i < 3; ++i) {
            KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( read->getKnobByName(frameNames[i]) );
            ASSERT_TRUE(knob) << frameNames[i];
            frameDefaults[i] = knob->getDefaultValue(0) + 7;
            knob->setDefaultValueWithoutApplying(frameDefaults[i], 0);
        }
        KnobStringPtr colorspace = std::dynamic_pointer_cast<KnobString>( read->getKnobByName(kOcioParamInputSpace) );
        ASSERT_TRUE(colorspace);
        const std::string colorspaceDefault = colorspace->getDefaultValue(0) + "_default";
        colorspace->setDefaultValueWithoutApplying(colorspaceDefault, 0);
        colorspace.reset();
        const std::string readName = read->getScriptName();
        read.reset();

        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        read = project->getNodeByName(readName);
        ASSERT_TRUE(read);
        for (int i = 0; i < 3; ++i) {
            KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( read->getKnobByName(frameNames[i]) );
            ASSERT_TRUE(knob) << frameNames[i];
            EXPECT_EQ( frameDefaults[i], knob->getDefaultValue(0) ) << frameNames[i];
        }
        colorspace = std::dynamic_pointer_cast<KnobString>( read->getKnobByName(kOcioParamInputSpace) );
        ASSERT_TRUE(colorspace);
        EXPECT_EQ( colorspaceDefault, colorspace->getDefaultValue(0) );
    }
}

// The defaults that an encoder sets for its file (WriteFFmpeg: quality, GOP size; WriteOIIO: quality), set here
// as it sets them: an .ntp restores them, and a Python project gave the encoder's own defaults back (#2010).
TEST(ReadWriteDecoderChoice, EncoderDefaultsAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');

    const struct
    {
        ProjectFileFormatEnum format;
        const char* name;
    } formats[] = {
        { eProjectFileFormatText, "EncoderDefaults.ntp" },
        { eProjectFileFormatPython, "EncoderDefaults.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.name);
        project->resetProject();
        NodePtr write = createIONode( PLUGINID_NATRON_WRITE, dir.toStdString() + "output.jpg" );
        ASSERT_TRUE(write);
        KnobChoicePtr encoderMenu = std::dynamic_pointer_cast<KnobChoice>( write->getKnobByName(kNatronWriteNodeParamEncodingPluginChoice) );
        ASSERT_TRUE(encoderMenu);
        encoderMenu->setValueFromID(PLUGINID_OFX_WRITEOIIO, 0);
        encoderMenu.reset();
        ASSERT_EQ( PLUGINID_OFX_WRITEOIIO, embeddedPluginID(write) );
        KnobIntPtr quality = std::dynamic_pointer_cast<KnobInt>( write->getKnobByName("quality") );
        ASSERT_TRUE(quality);
        const int qualityDefault = quality->getDefaultValue(0) - 7;
        quality->setDefaultValueWithoutApplying(qualityDefault, 0);
        quality.reset();
        const std::string writeName = write->getScriptName();
        write.reset();

        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        write = project->getNodeByName(writeName);
        ASSERT_TRUE(write);
        quality = std::dynamic_pointer_cast<KnobInt>( write->getKnobByName("quality") );
        ASSERT_TRUE(quality);
        EXPECT_EQ( qualityDefault, quality->getDefaultValue(0) );
    }
}

// The parameters of a Read node and its decoder, in a saved project: a Python project's Read reads its file again
// once the script has run, and its decoder set its parameters for the file, where the .ntp loader restores the saved
// ones after the decoder is created (#2010, #2006): a frame rate and a premultiplication that are not the file's, a
// label with a font. The Python project gives the values that the .ntp gives. The enabled state that an older Natron
// saved (Time Offset, Proxy Scale of a still image) is not kept: it is the one that the decoder sets (#2408).
TEST(ReadWriteDecoderChoice, ReadParametersAreKeptAfterTheFileIsRead)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_READFFMPEG }, "openfx-io") ) {
        return;
    }
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );
    ASSERT_TRUE( QFile::copy( dataDir() + QString::fromUtf8(kMovie), dir + QString::fromUtf8(kMovie) ) );
    // the values that the .ntp gives (the first format)
    std::string ntpPremult, ntpLabel;

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.name);
        project->resetProject();
        NodePtr still = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + "input.png" );
        NodePtr movie = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + kMovie );
        ASSERT_TRUE(still && movie);
        ASSERT_EQ( PLUGINID_OFX_READFFMPEG, embeddedPluginID(movie) );
        for (const char* name : { "timeOffset", "customProxyScale" }) {
            KnobIPtr knob = still->getKnobByName(name);
            ASSERT_TRUE(knob) << name;
            ASSERT_FALSE( knob->isEnabled(0) ) << name; // for a still image
            knob->setEnabled(0, true);
        }
        KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( movie->getKnobByName("frameRate") );
        KnobChoicePtr premult = std::dynamic_pointer_cast<KnobChoice>( movie->getKnobByName("outputPremult") );
        KnobStringPtr label = std::dynamic_pointer_cast<KnobString>( movie->getKnobByName(kUserLabelKnobName) );
        ASSERT_TRUE(frameRate && premult && label);
        ASSERT_EQ( 30., frameRate->getValue() );
        const int filePremult = premult->getValue();
        ASSERT_GT(premult->getNumEntries(), 1);
        frameRate->setValue(25.);
        premult->setValue( (filePremult == 0) ? 1 : 0 );
        label->setValue("<font color=\"#ff0000\">my read</font>");
        frameRate.reset();
        premult.reset();
        label.reset();
        const std::string stillName = still->getScriptName();
        const std::string movieName = movie->getScriptName();
        still.reset();
        movie.reset();

        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        still = project->getNodeByName(stillName);
        movie = project->getNodeByName(movieName);
        ASSERT_TRUE(still && movie);
        for (const char* name : { "timeOffset", "customProxyScale" }) {
            KnobIPtr knob = still->getKnobByName(name);
            ASSERT_TRUE(knob) << name;
            EXPECT_FALSE( knob->isEnabled(0) ) << name; // for a still image, as the decoder sets it
        }
        frameRate = std::dynamic_pointer_cast<KnobDouble>( movie->getKnobByName("frameRate") );
        premult = std::dynamic_pointer_cast<KnobChoice>( movie->getKnobByName("outputPremult") );
        label = std::dynamic_pointer_cast<KnobString>( movie->getKnobByName(kUserLabelKnobName) );
        ASSERT_TRUE(frameRate && premult && label);
        EXPECT_EQ( 25., frameRate->getValue() );
        EXPECT_NE( std::string::npos, label->getValue().find("my read") );
        if (f.format == eProjectFileFormatText) {
            ntpPremult = premult->getActiveEntry().id;
            ntpLabel = label->getValue();
        } else {
            EXPECT_EQ( ntpPremult, premult->getActiveEntry().id );
            EXPECT_EQ( ntpLabel, label->getValue() );
        }
    }
}

// The Read nodes of these tests set a colorspace of the OpenColorIO configuration, which the session has when OCIO was
// set when the tests started or the preference names a configuration that Natron finds (none in a build tree, whose
// bundled configurations are only installed). Not the OCIO variable now: Natron sets it to the configuration of the
// projects, which may be the small configuration of other tests (Tests/data/ocio-natron25-roles), described by the
// plug-ins first, where the colorspace that the test picks may be a role, which the plug-ins save by its name.
static bool
requireOcioConfig()
{
    const SettingsPtr settings = appPTR->getCurrentSettings();
    QString error;
    if ( settings->getOcioEnvAtStartup().isEmpty() &&
         settings->resolveOcioConfig(settings->getOcioConfigForNewProjects(), 0, &error).isEmpty() ) {
        NatronTest::skip("needs an OCIO configuration (set OCIO)");

        return false;
    }

    return true;
}

// A Python project written by hand, as the Python project documentation shows (App.createReader(), and a few
// parameters): the decoders read their files once the script has run, and the Reads get the frame range, the frame
// rate and the premultiplication of their files, as a Read created by the user. They had those of no file, and the
// sequence of frames 5 to 7 rendered nothing ("Cannot load frame"): it read frame 0 (#2010). A parameter whose
// value the script sets keeps the default that the file gives (First Frame 6, default 5, not the default of no
// file), and the colorspace menu shows the colorspace that the script set (not the file's). The same Reads, added by
// hand to a file that Natron saved (with its header line), load the same: their scripts don't set ParamExistingInstance,
// and their decoders are not created again as those of the saved Reads are (#2723).
TEST(ReadWriteDecoderChoice, HandWrittenPythonProjectReadsItsFiles)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_READFFMPEG }, "openfx-io") ) {
        return;
    }
    if ( !requireOcioConfig() ) {
        return;
    }
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    for (int frame = 5; frame <= 7; ++frame) {
        ASSERT_TRUE( writePNG( dir + QString::fromUtf8("seq.%1.png").arg(frame, 4, 10, QLatin1Char('0')) ) );
    }
    ASSERT_TRUE( QFile::copy( dataDir() + QString::fromUtf8(kMovie), dir + QString::fromUtf8(kMovie) ) );
    // The colorspace that the script sets: one of the OCIO config's that is neither the movie's nor the Read's default,
    // XYZ if the config has it (blender); the package builds run the tests with nuke-default, which has none (#2427),
    // or with no OCIO in the environment, and then with Natron's own config. A colorspace that the Read names
    // otherwise is left out: that of a role, which the Read names by the role (natron's Utility - Raw Data is
    // "default"), whatever the script sets, so that the test depends on no OCIO config.
    std::string colorspaceName, colorspaceEntry;
    {
        project->resetProject();
        NodePtr probe = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + kMovie );
        ASSERT_TRUE(probe);
        KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( probe->getKnobByName("ocioInputSpaceIndex") );
        KnobStringPtr movieColorspace = std::dynamic_pointer_cast<KnobString>( probe->getKnobByName("ocioInputSpace") );
        ASSERT_TRUE(menu && movieColorspace);
        const std::vector<ChoiceOption> entries = menu->getEntries_mt_safe();
        const int movieIndex = menu->getValue();
        const int defaultIndex = menu->getDefaultValue(0);
        const std::string movieName = movieColorspace->getValue();
        for (int i = 0; i < static_cast<int>( entries.size() ); ++i) {
            // the id is "family/name" if the colorspace has a family: skip the ids where the name can't be told
            // from the family (more than one '/')
            const std::string& id = entries[i].id;
            const std::size_t slash = id.find('/');
            if ( (i == movieIndex) || (i == defaultIndex) || ( (slash != std::string::npos) && (id.find('/', slash + 1) != std::string::npos) ) ) {
                continue;
            }
            const std::string csname = (slash == std::string::npos) ? id : id.substr(slash + 1);
            if ( !colorspaceEntry.empty() && (csname != "XYZ") ) {
                continue;
            }
            // the Read keeps that name, and its menu shows that entry
            movieColorspace->setValue(csname);
            if ( (movieColorspace->getValue() == csname) && (menu->getActiveEntry().id == id) ) {
                colorspaceName = csname;
                colorspaceEntry = id;
            }
        }
        ASSERT_FALSE( colorspaceEntry.empty() ) << "the OCIO config has no colorspace that the test can set";
        ASSERT_NE(movieName, colorspaceName);
    }
    const std::string body =
        "\n"
        "def createProject(app):\n"
        "    sequence = app.createReader(\"" + dir.toStdString() + "seq.####.png\")\n"
        "    sequence.setScriptName(\"Sequence\")\n"
        "    later = app.createReader(\"" + dir.toStdString() + "seq.####.png\")\n"
        "    later.setScriptName(\"Later\")\n"
        "    later.getParam(\"firstFrame\").setValue(6)\n"
        "    movie = app.createReader(\"" + dir.toStdString() + kMovie + "\")\n"
        "    movie.setScriptName(\"Movie\")\n"
        "    movie.getParam(\"ocioInputSpace\").setValue(\"" + colorspaceName + "\")\n"
        "\n"
        "if __name__ == \"__main__\":\n"
        "    createProject(app)\n";
    for (const bool savedHeader : { false, true }) {
        SCOPED_TRACE(savedHeader ? "with the header of a saved file" : "written by hand");
        const QString name = QString::fromUtf8(savedHeader ? "AddedByHand.py" : "HandWritten.py");
        const std::string script = "# -*- coding: utf-8 -*-\n"
                                   NATRON_PROJECT_PYTHON_MAGIC "\n" +
                                   std::string(savedHeader ? NATRON_PROJECT_PYTHON_SAVED_BY "Natron 2.6.0" NATRON_PROJECT_PYTHON_FORMAT_VERSION "1).\n" : "") +
                                   body;
        ASSERT_TRUE( NatronTest::writeFile( dir + name, QByteArray::fromStdString(script) ) );

        project->resetProject();
        ASSERT_TRUE( project->loadProject(dir, name) );
        NodePtr sequence = project->getNodeByName("Sequence");
        NodePtr later = project->getNodeByName("Later");
        NodePtr movie = project->getNodeByName("Movie");
        ASSERT_TRUE(sequence && later && movie);
        // the values and the defaults
        const struct
        {
            NodePtr node;
            int first, last, firstDefault, lastDefault;
        } ranges[] = {
            { sequence, 5, 7, 5, 7 },
            { later, 6, 7, 5, 7 },
            { movie, 1, 10, 1, 10 },
        };
        for (const auto& r : ranges) {
            SCOPED_TRACE( r.node->getScriptName() );
            KnobIntPtr first = std::dynamic_pointer_cast<KnobInt>( r.node->getKnobByName("firstFrame") );
            KnobIntPtr last = std::dynamic_pointer_cast<KnobInt>( r.node->getKnobByName("lastFrame") );
            ASSERT_TRUE(first && last);
            EXPECT_EQ( r.first, first->getValue() );
            EXPECT_EQ( r.last, last->getValue() );
            EXPECT_EQ( r.firstDefault, first->getDefaultValue(0) );
            EXPECT_EQ( r.lastDefault, last->getDefaultValue(0) );
        }
        KnobChoicePtr colorspaceMenu = std::dynamic_pointer_cast<KnobChoice>( movie->getKnobByName("ocioInputSpaceIndex") );
        KnobStringPtr colorspace = std::dynamic_pointer_cast<KnobString>( movie->getKnobByName("ocioInputSpace") );
        ASSERT_TRUE(colorspaceMenu && colorspace);
        EXPECT_EQ( colorspaceName, colorspace->getValue() );
        EXPECT_EQ( colorspaceEntry, colorspaceMenu->getActiveEntry().id );
        KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( movie->getKnobByName("frameRate") );
        KnobChoicePtr premult = std::dynamic_pointer_cast<KnobChoice>( movie->getKnobByName("outputPremult") );
        ASSERT_TRUE(frameRate && premult);
        EXPECT_EQ( 30., frameRate->getValue() );
        EXPECT_EQ( "opaque", premult->getActiveEntry().id );
        EXPECT_TRUE( NatronTestPlugin::renderFrame(sequence, 6.) );
    }
}

// The Python project loader takes a Read whose script sets the decoder's ParamExistingInstance (GenericReader,
// openfx-io: whether the decoder made its guesses from its file, which an .ntp saves and a saved Python project always
// writes) for a Read of a saved project, whose decoder doesn't guess again (AppInstance::runPythonProjectScript()). The
// marker must stay a persistent boolean of the decoders, or saved projects silently load as projects written by hand.
TEST(ReadWriteDecoderChoice, DecodersHaveTheGuessMarker)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_READFFMPEG }, "openfx-io") ) {
        return;
    }
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );
    ASSERT_TRUE( QFile::copy( dataDir() + QString::fromUtf8(kMovie), dir + QString::fromUtf8(kMovie) ) );
    for (const std::string& file : { std::string("input.png"), std::string(kMovie) }) {
        SCOPED_TRACE(file);
        NodePtr read = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + file );
        ASSERT_TRUE(read);
        ReadNode* isRead = dynamic_cast<ReadNode*>( read->getEffectInstance().get() );
        ASSERT_TRUE(isRead);
        NodePtr decoder = isRead->getEmbeddedReader();
        ASSERT_TRUE(decoder);
        KnobBoolPtr marker = std::dynamic_pointer_cast<KnobBool>( decoder->getKnobByName("ParamExistingInstance") );
        ASSERT_TRUE(marker) << decoder->getPluginID();
        EXPECT_TRUE( marker->getIsPersistent() ) << decoder->getPluginID();
        EXPECT_TRUE( marker->getValue() ) << decoder->getPluginID(); // a Read given its file guessed
    }
}

// A saved project whose decoder never made its guesses from its file (ParamExistingInstance false, e.g. the Read of an
// older project): the decoder must not guess at load, as it doesn't when an .ntp loads, and keeps the saved
// premultiplication of the file (a guess sets it from the file, opaque) (#2010)
TEST(ReadWriteDecoderChoice, SavedReadThatNeverGuessedDoesNotGuess)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READFFMPEG }, "openfx-io") ) {
        return;
    }
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( QFile::copy( dataDir() + QString::fromUtf8(kMovie), dir + QString::fromUtf8(kMovie) ) );

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.name);
        project->resetProject();
        NodePtr movie = createIONode( PLUGINID_NATRON_READ, dir.toStdString() + kMovie );
        ASSERT_TRUE(movie);
        KnobBoolPtr marker = std::dynamic_pointer_cast<KnobBool>( movie->getKnobByName("ParamExistingInstance") );
        KnobChoicePtr premult = std::dynamic_pointer_cast<KnobChoice>( movie->getKnobByName("filePremult") );
        ASSERT_TRUE(marker && premult);
        ASSERT_EQ( "opaque", premult->getActiveEntry().id ); // guessed from the file
        // as if it had never guessed: the default marker, and a premultiplication that is not the file's
        marker->setValue(false);
        premult->setValue( (premult->getValue() == 0) ? 1 : 0 );
        const std::string savedPremult = premult->getActiveEntry().id;
        ASSERT_NE( "opaque", savedPremult );
        marker.reset();
        premult.reset();
        const std::string name = movie->getScriptName();
        movie.reset();

        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(f.name), &savedPath, f.format ) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.name) ) );
        movie = project->getNodeByName(name);
        ASSERT_TRUE(movie);
        marker = std::dynamic_pointer_cast<KnobBool>( movie->getKnobByName("ParamExistingInstance") );
        premult = std::dynamic_pointer_cast<KnobChoice>( movie->getKnobByName("filePremult") );
        ASSERT_TRUE(marker && premult);
        EXPECT_FALSE( marker->getValue() );
        EXPECT_EQ( savedPremult, premult->getActiveEntry().id );
    }
}

// A Python project written by hand that creates a Read with App.createNode(), then sets its file: the Read handles no
// change while the script runs, so it had only the placeholder decoder of a Read without a file once the script had
// run, which read nothing (frames 0 to 0, no decoder ID). It gets the decoder of its file, as when the user sets it.
TEST(ReadWriteDecoderChoice, HandWrittenReadWhoseFileIsSetLaterGetsItsDecoder)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO }, "openfx-io") ) {
        return;
    }
    if ( !requireOcioConfig() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    for (int frame = 5; frame <= 7; ++frame) {
        ASSERT_TRUE( writePNG( dir + QString::fromUtf8("seq.%1.png").arg(frame, 4, 10, QLatin1Char('0')) ) );
    }
    const QString name = QString::fromUtf8("FileSetLater.py");
    const std::string script =
        "# -*- coding: utf-8 -*-\n"
        "# Natron Project\n"
        "\n"
        "def createProject(app):\n"
        "    read = app.createNode(\"" + std::string(PLUGINID_NATRON_READ) + "\")\n"
        "    read.setScriptName(\"Sequence\")\n"
        "    read.getParam(\"filename\").setValue(\"" + dir.toStdString() + "seq.####.png\")\n"
        "\n"
        "if __name__ == \"__main__\":\n"
        "    createProject(app)\n";
    ASSERT_TRUE( NatronTest::writeFile( dir + name, QByteArray::fromStdString(script) ) );

    project->resetProject();
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr sequence = project->getNodeByName("Sequence");
    ASSERT_TRUE(sequence);
    ReadNode* isRead = dynamic_cast<ReadNode*>( sequence->getEffectInstance().get() );
    ASSERT_TRUE(isRead);
    EXPECT_FALSE( isRead->hasPlaceholderReader() );
    EXPECT_NE( std::string(), pluginIDKnobValue(sequence, kNatronReadNodeParamDecodingPluginID) );
    KnobIntPtr first = std::dynamic_pointer_cast<KnobInt>( sequence->getKnobByName("firstFrame") );
    KnobIntPtr last = std::dynamic_pointer_cast<KnobInt>( sequence->getKnobByName("lastFrame") );
    ASSERT_TRUE(first && last);
    EXPECT_EQ( 5, first->getValue() );
    EXPECT_EQ( 7, last->getValue() );
    EXPECT_TRUE( NatronTestPlugin::renderFrame(sequence, 6.) );
}

// The help of the Decoder and Encoder menus, of their Default entry and of the Read and Write nodes named a
// Preferences setting that doesn't exist (#2274): Default is the plug-in that Natron prefers for the file
// extension (AppManager::getReaderPluginIDForFileType(), getWriterPluginIDForFileType()).
TEST(ReadWriteDecoderChoice, DefaultEntryHelp)
{
    // the Read and Write nodes need a reader and a writer (IO.ofx) to be created
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    NatronTest::NodeScope nodes;
    const struct
    {
        const char* pluginID;
        const char* choiceName;
    } cases[] = {
        { PLUGINID_NATRON_READ, kNatronReadNodeParamDecodingPluginChoice },
        { PLUGINID_NATRON_WRITE, kNatronWriteNodeParamEncodingPluginChoice },
    };
    for (const auto& c : cases) {
        NodePtr node = nodes.add( createIONode(c.pluginID, std::string()) );
        ASSERT_TRUE(node) << c.pluginID;
        KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(c.choiceName) );
        ASSERT_TRUE(choice) << c.pluginID;
        const std::vector<ChoiceOption> entries = choice->getEntries_mt_safe();
        ASSERT_FALSE( entries.empty() ) << c.pluginID;
        EXPECT_EQ( std::string("Default"), entries.front().id ) << c.pluginID;
        for (const std::string& help : { choice->getHintToolTip(), entries.front().tooltip,
                                         node->getEffectInstance()->getPluginDescription() }) {
            EXPECT_EQ( std::string::npos, help.find("Preferences") ) << c.pluginID << ": " << help;
            EXPECT_NE( std::string::npos, help.find("that Natron prefers for th") ) << c.pluginID << ": " << help;
        }
    }
}

// A preset that has a decoder (encoder) chosen in the menu, loaded onto a Read (Write) node that has the default one,
// with the node's file or another one, gives the node the decoder of the preset, which the menu and the plug-in ID then
// show; its Undo gives the node the default decoder back (#2423). The decoder choice was told after the file, which had
// reset it, or with the ID that the load had set, which made it look applied already.
TEST(ReadWriteDecoderChoice, PresetChoiceReplacesTheDecoder)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEPNG, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    const std::string decoderID = nonDefaultPluginForPNG(true);
    const std::string encoderID = nonDefaultPluginForPNG(false);
    ASSERT_FALSE( decoderID.empty() );
    ASSERT_FALSE( encoderID.empty() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string dir = tmpDir.path().toStdString() + "/";
    ASSERT_TRUE( writePNG( QString::fromUtf8( ( dir + "input.png" ).c_str() ) ) );
    ASSERT_TRUE( writePNG( QString::fromUtf8( ( dir + "other.png" ).c_str() ) ) );

    const struct
    {
        const char* nodeID;
        const char* choiceName;
        const char* idName;
        std::string chosenID;
        const char* file;
    } cases[] = {
        { PLUGINID_NATRON_READ, kNatronReadNodeParamDecodingPluginChoice, kNatronReadNodeParamDecodingPluginID, decoderID, "input.png" },
        { PLUGINID_NATRON_WRITE, kNatronWriteNodeParamEncodingPluginChoice, kNatronWriteNodeParamEncodingPluginID, encoderID, "output.png" },
    };
    for (const auto& c : cases) {
        for (const char* presetFile : { c.file, "other.png" }) {
            SCOPED_TRACE( std::string(c.nodeID) + ", preset with " + presetFile );
            NodePtr other = createIONode( c.nodeID, dir + presetFile );
            ASSERT_TRUE(other);
            KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( other->getKnobByName(c.choiceName) );
            ASSERT_TRUE(menu);
            menu->setValueFromID(c.chosenID, 0); // as the user does in the menu
            menu.reset();
            ASSERT_EQ( c.chosenID, embeddedPluginID(other) );
            const NodeSerializationPtr preset = makeDetachedNodeSerialization(other);
            ASSERT_TRUE(preset);

            NodePtr node = createIONode( c.nodeID, dir + c.file );
            ASSERT_TRUE(node);
            const std::string defaultID = embeddedPluginID(node);
            ASSERT_NE( c.chosenID, defaultID );
            const NodeSerializationPtr before = makeDetachedNodeSerialization(node, false, true);
            ASSERT_TRUE(before);

            node->loadPreset(*preset);
            EXPECT_EQ( c.chosenID, embeddedPluginID(node) );
            EXPECT_EQ( c.chosenID, menuEntryID(node, c.choiceName) );
            EXPECT_EQ( c.chosenID, pluginIDKnobValue(node, c.idName) );

            node->loadStateBeforePreset(*before);
            EXPECT_EQ( defaultID, embeddedPluginID(node) );
        }
    }
}

namespace {
// Sets the file of a Read (Write) node, as the user does
bool
setFile(const NodePtr& node,
        const std::string& filename)
{
    KnobIPtr knob = node ? node->getKnobByName(kOfxImageEffectFileParamName) : KnobIPtr();
    Knob<std::string>* file = dynamic_cast<Knob<std::string>*>( knob.get() );
    if (!file) {
        return false;
    }
    file->setValue(filename, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);

    return true;
}

// An extension that some decoder (encoder) reads (writes), but not pluginID, or an empty string
std::string
extensionWithout(bool reader,
                 const std::string& pluginID)
{
    for (const char * ext : { "exr", "jpg", "tif", "dpx", "pfm", "mov", "mp4" }) {
        IOPluginSetForFormat plugins;
        if (reader) {
            appPTR->getReadersForFormat(ext, &plugins);
        } else {
            appPTR->getWritersForFormat(ext, &plugins);
        }
        bool offered = false;
        for (IOPluginSetForFormat::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
            offered |= (it->pluginID == pluginID);
        }
        if ( !plugins.empty() && !offered ) {
            return ext;
        }
    }

    return std::string();
}
} // anonymous namespace

// A decoder (encoder) chosen in the menu stays when the file changes and its extension still offers it, e.g. a new
// version number: the file's change gave the node the default plug-in of the extension, also with the same extension
// (as Natron 2.5.0 did). With an extension that it doesn't read (write), the node gets the default one of the
// extension, and the menu shows Default.
TEST(ReadWriteDecoderChoice, ChosenPluginKeptWhenTheFileChanges)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEPNG, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    const std::string decoderID = nonDefaultPluginForPNG(true);
    const std::string encoderID = nonDefaultPluginForPNG(false);
    ASSERT_FALSE( decoderID.empty() );
    ASSERT_FALSE( encoderID.empty() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string dir = tmpDir.path().toStdString() + "/";
    ASSERT_TRUE( writePNG( QString::fromUtf8( ( dir + "input_v001.png" ).c_str() ) ) );
    ASSERT_TRUE( writePNG( QString::fromUtf8( ( dir + "input_v002.png" ).c_str() ) ) );

    const struct
    {
        bool reader;
        const char* nodeID;
        const char* choiceName;
        const char* idName;
        std::string chosenID;
        const char* file;
        const char* renamed;
    } cases[] = {
        {   true, PLUGINID_NATRON_READ, kNatronReadNodeParamDecodingPluginChoice, kNatronReadNodeParamDecodingPluginID, decoderID,
            "input_v001.png", "input_v002.png"
        },
        {   false, PLUGINID_NATRON_WRITE, kNatronWriteNodeParamEncodingPluginChoice, kNatronWriteNodeParamEncodingPluginID, encoderID,
            "output_v001.png", "output_v002.png"
        },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.nodeID);
        NodePtr node = createIONode( c.nodeID, dir + c.file );
        ASSERT_TRUE(node);
        KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(c.choiceName) );
        ASSERT_TRUE(menu);
        menu->setValueFromID(c.chosenID, 0); // as the user does in the menu
        menu.reset();
        ASSERT_EQ( c.chosenID, embeddedPluginID(node) );

        // the same extension
        ASSERT_TRUE( setFile(node, dir + c.renamed) );
        EXPECT_EQ( c.chosenID, embeddedPluginID(node) );
        EXPECT_EQ( c.chosenID, menuEntryID(node, c.choiceName) );
        EXPECT_EQ( c.chosenID, pluginIDKnobValue(node, c.idName) );

        // an extension that the chosen plug-in doesn't offer
        const std::string ext = extensionWithout(c.reader, c.chosenID);
        if ( ext.empty() ) {
            std::cout << "no extension without " << c.chosenID << " among the installed plug-ins: fallback not tested" << std::endl;
            continue;
        }
        SCOPED_TRACE(ext);
        const std::string defaultID = c.reader ? appPTR->getReaderPluginIDForFileType(ext) : appPTR->getWriterPluginIDForFileType(ext);
        ASSERT_TRUE( setFile(node, dir + "other." + ext) );
        EXPECT_EQ( defaultID, embeddedPluginID(node) );
        EXPECT_EQ( std::string("Default"), menuEntryID(node, c.choiceName) );
        EXPECT_EQ( defaultID, pluginIDKnobValue(node, c.idName) );
    }
}

// Tests/data/DecoderChoice-2.5.ntp, saved by Natron 2.5.0 (Tests/data/DecoderChoice-2.5.py): its Read and Write nodes
// keep the decoder and the encoder chosen in their menu (ReadOIIO and WriteOIIO for .png files), which the menu and the
// plug-in ID show, and keep them when their file changes to another .png file.
TEST(ReadWriteDecoderChoice, Natron25ProjectKeepsTheChosenPlugins)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEPNG, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("DecoderChoice-2.5.ntp");
    ASSERT_TRUE( QFile::copy(QString::fromUtf8(NATRON_TESTS_DATA_DIR "/") + name, dir + name) );
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input.png") ) );
    ASSERT_TRUE( writePNG( dir + QString::fromUtf8("input2.png") ) );
    ASSERT_TRUE( project->loadProject(dir, name) );

    const struct
    {
        const char* nodeName;
        const char* choiceName;
        const char* idName;
        const char* chosenID;
        const char* renamed;
    } cases[] = {
        { "Read1", kNatronReadNodeParamDecodingPluginChoice, kNatronReadNodeParamDecodingPluginID, PLUGINID_OFX_READOIIO, "input2.png" },
        { "Write1", kNatronWriteNodeParamEncodingPluginChoice, kNatronWriteNodeParamEncodingPluginID, PLUGINID_OFX_WRITEOIIO, "output2.png" },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.nodeName);
        NodePtr node = project->getNodeByName(c.nodeName);
        ASSERT_TRUE(node);
        EXPECT_EQ( std::string(c.chosenID), embeddedPluginID(node) );
        EXPECT_EQ( std::string(c.chosenID), menuEntryID(node, c.choiceName) );
        EXPECT_EQ( std::string(c.chosenID), pluginIDKnobValue(node, c.idName) );
        ASSERT_TRUE( setFile(node, dir.toStdString() + c.renamed) );
        EXPECT_EQ( std::string(c.chosenID), embeddedPluginID(node) );
        EXPECT_EQ( std::string(c.chosenID), menuEntryID(node, c.choiceName) );
    }
}

// The scheduler and render threads read the encoder (decoder) of a Write (Read) node, e.g. for its sequential
// preference (OutputSchedulerThread.cpp) or to know if it writes a movie, while the main thread replaces it when the
// file name or the choice in the Encoder (Decoder) menu changes. The nodes' accessors copy it under a lock: without
// it, a ThreadSanitizer build (NATRON_SANITIZE=thread, the weekly ThreadSanitizer job) reports a data race on the
// Write node's encoder here. Every build checks that the other thread sees one of the two plug-ins, or none while
// one replaces the other.
TEST(ReadWriteDecoderChoice, PluginReadOnAnotherThreadWhileTheMainThreadReplacesIt)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEPNG, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    const std::string decoderID = nonDefaultPluginForPNG(true);
    const std::string encoderID = nonDefaultPluginForPNG(false);
    ASSERT_FALSE( decoderID.empty() );
    ASSERT_FALSE( encoderID.empty() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const std::string dir = tmpDir.path().toStdString() + "/";
    ASSERT_TRUE( writePNG( QString::fromUtf8( ( dir + "input.png" ).c_str() ) ) );

    NodePtr read = createIONode( PLUGINID_NATRON_READ, dir + "input.png" );
    NodePtr write = createIONode( PLUGINID_NATRON_WRITE, dir + "output.png" );
    ASSERT_TRUE(read);
    ASSERT_TRUE(write);
    ReadNode* readNode = dynamic_cast<ReadNode*>( read->getEffectInstance().get() );
    WriteNode* writeNode = dynamic_cast<WriteNode*>( write->getEffectInstance().get() );
    ASSERT_TRUE(readNode);
    ASSERT_TRUE(writeNode);
    KnobChoicePtr decoderMenu = std::dynamic_pointer_cast<KnobChoice>( read->getKnobByName(kNatronReadNodeParamDecodingPluginChoice) );
    KnobChoicePtr encoderMenu = std::dynamic_pointer_cast<KnobChoice>( write->getKnobByName(kNatronWriteNodeParamEncodingPluginChoice) );
    ASSERT_TRUE(decoderMenu);
    ASSERT_TRUE(encoderMenu);
    const std::string defaultDecoderID = appPTR->getReaderPluginIDForFileType("png");
    const std::string defaultEncoderID = appPTR->getWriterPluginIDForFileType("png");
    ASSERT_EQ( defaultDecoderID, embeddedPluginID(read) );
    ASSERT_EQ( defaultEncoderID, embeddedPluginID(write) );

    std::atomic<bool> done(false);
    std::atomic<int> reads(0);
    std::atomic<int> unexpected(0);
    {
        // a lock held while a plug-in is destroyed would hang here: fail with a message instead
        const NatronTest::Watchdog watchdog("PluginReadOnAnotherThreadWhileTheMainThreadReplacesIt");
        const NatronTest::JoiningThread other([&] {
            while (!done) {
                const NodePtr encoder = writeNode->getEmbeddedWriter();
                const NodePtr decoder = readNode->getEmbeddedReader();
                if ( writeNode->isVideoWriter() ) {
                    ++unexpected;
                }
                if ( encoder && (encoder->getPluginID() != defaultEncoderID) && (encoder->getPluginID() != encoderID) ) {
                    ++unexpected;
                }
                if ( decoder && (decoder->getPluginID() != defaultDecoderID) && (decoder->getPluginID() != decoderID) ) {
                    ++unexpected;
                }
                ++reads;
            }
        });
        // destroyed before other, which then joins, on every exit path (a throw included: CP.23, CP.25); the watchdog last
        struct StopOnExit
        {
            std::atomic<bool>& flag;
            ~StopOnExit()
            {
                flag = true;
            }
        } const stop{done};

        while (reads == 0) {
            std::this_thread::yield();
        }
        const int kReplacements = 10;
        for (int i = 0; i < kReplacements; ++i) {
            const bool chosen = (i % 2 == 0);
            if (chosen) {
                encoderMenu->setValueFromID(encoderID, 0);
                decoderMenu->setValueFromID(decoderID, 0);
            } else {
                encoderMenu->setValue(0); // Default
                decoderMenu->setValue(0);
            }
            EXPECT_EQ( chosen ? encoderID : defaultEncoderID, embeddedPluginID(write) );
            EXPECT_EQ( chosen ? decoderID : defaultDecoderID, embeddedPluginID(read) );
        }
    }
    EXPECT_EQ(0, unexpected.load());
}

namespace {
// A small OpenColorIO configuration with two color spaces, "linear" (the default) and "other"
const char kOcioConfig[] =
    "ocio_profile_version: 1\n"
    "search_path: \"\"\n"
    "strictparsing: false\n"
    "roles:\n"
    "  default: linear\n"
    "  reference: linear\n"
    "  scene_linear: linear\n"
    "  color_picking: linear\n"
    "  data: linear\n"
    "displays:\n"
    "  default:\n"
    "    - !<View> {name: None, colorspace: linear}\n"
    "active_displays: []\n"
    "active_views: []\n"
    "colorspaces:\n"
    "  - !<ColorSpace>\n"
    "    name: linear\n"
    "    bitdepth: 32f\n"
    "    isdata: false\n"
    "  - !<ColorSpace>\n"
    "    name: other\n"
    "    bitdepth: 32f\n"
    "    isdata: false\n"
    "    to_reference: !<MatrixTransform> {matrix: [2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1]}\n";

// Sets a value as a script or a load does: without telling the plug-in
template <typename KnobT, typename T>
void
setUntold(const KnobIPtr& knob,
          const T& value)
{
    KnobT* typed = dynamic_cast<KnobT*>( knob.get() );
    ASSERT_TRUE(typed) << knob->getName();
    knob->blockValueChanges();
    typed->setValue(value);
    knob->unblockValueChanges();
}
} // anonymous namespace

// A Read (Write) node made by a PyPlug's script, whose script set an OpenColorIO configuration file and a color space
// that this configuration doesn't have, keeps that color space after the script (Node::notifyKnobChanges() with
// ocioAsLoad, as notifyKnobsSetByPythonGroupScript() calls it), and in a load of a project that changed only another
// of its parameters (as loadSavedValuesOverScript() calls it): the plug-in, told of the configuration file again,
// replaces the color space with its default, and the load gives it back, as an .ntp load of a node outside a PyPlug,
// which tells the plug-in of nothing, keeps it. Before the fix, the load gave back only the names that it changed.
TEST(ReadWriteDecoderChoice, OcioNamesKeptInALoadOverAScript)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_WRITEPNG }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = tmpDir.path().toStdString() + '/';
    ASSERT_TRUE( writePNG( QString::fromStdString(dir + "input.png") ) );
    {
        QFile config( QString::fromStdString(dir + "config.ocio") );
        ASSERT_TRUE( config.open(QIODevice::WriteOnly) );
        ASSERT_EQ( qint64(sizeof(kOcioConfig) - 1), config.write(kOcioConfig, sizeof(kOcioConfig) - 1) );
    }
    struct Case
    {
        const char* nodeID;
        const char* file;
        const char* otherKnob; // a parameter that the load changes
    };
    const Case cases[] = {
        { PLUGINID_NATRON_READ, "input.png", "onMissingFrame" },
        { PLUGINID_NATRON_WRITE, "output.png", "overwrite" },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.nodeID);
        const NatronTest::ProjectResetScope resetProject; // the Read node sets the project format to its 1x1 file
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.add( createIONode(c.nodeID, dir + c.file) );
        ASSERT_TRUE(node);
        const KnobIPtr configFile = node->getKnobByName("ocioConfigFile");
        const KnobIPtr space = node->getKnobByName("ocioInputSpace");
        const KnobIPtr spaceMenu = node->getKnobByName("ocioInputSpaceIndex");
        const KnobIPtr other = node->getKnobByName(c.otherKnob);
        ASSERT_TRUE(configFile && space && spaceMenu && other);
        Knob<std::string>* spaceString = dynamic_cast<Knob<std::string>*>( space.get() );
        KnobChoice* menu = dynamic_cast<KnobChoice*>( spaceMenu.get() );
        ASSERT_TRUE(spaceString && menu);
        // whether the menu has the names of the configuration (its "other" color space)
        const auto hasConfigNames = [menu]() {
            const std::vector<ChoiceOption> options = menu->getEntries_mt_safe();

            return std::any_of( options.begin(), options.end(), [](const ChoiceOption & o) {
                return (o.id == "other") || (o.label == "other");
            } );
        };
        EXPECT_FALSE( hasConfigNames() );

        // the script
        setUntold<Knob<std::string> >( configFile, dir + "config.ocio" );
        setUntold<Knob<std::string> >( space, std::string("NoSuchSpace") );
        node->notifyKnobChanges({ configFile, space }, NULL, true);
        // the plug-in loaded the configuration
        EXPECT_TRUE( hasConfigNames() );
        EXPECT_EQ( "NoSuchSpace", spaceString->getValue() );

        // the load, which changes another parameter
        if ( KnobChoice * isChoice = dynamic_cast<KnobChoice * >( other.get() ) ) {
            ASSERT_GE(isChoice->getNumEntries(), 2);
            setUntold<Knob<int> >( other, (isChoice->getValue() + 1) % isChoice->getNumEntries() );
        } else {
            KnobBool* isBool = dynamic_cast<KnobBool*>( other.get() );
            ASSERT_TRUE(isBool);
            setUntold<Knob<bool> >( other, !isBool->getValue() );
        }
        const NodeSerializationPtr loaded = makeDetachedNodeSerialization(node);
        ASSERT_TRUE(loaded);
        node->notifyKnobChanges({ other }, loaded.get(), true);
        EXPECT_TRUE( hasConfigNames() );
        EXPECT_EQ( "NoSuchSpace", spaceString->getValue() );
    }
}

// A load onto a Read node that exists (a preset, its Undo, the values that a project saved over a PyPlug's script)
// tells the decoder of the knobs whose values changed (Node::notifyKnobChangesSince()), as a user's edit, not of a
// knob whose shown or enabled state only changed, which the plug-in sets itself: told, ReadPNG takes it for the user's
// choice of the color space (ocioInputSpaceSet), and no longer takes it from the file. Before, the load compared the
// whole states of the knobs (knobStateString()).
TEST(ReadWriteDecoderChoice, LoadThatOnlyShowsAKnobDoesNotTellIt)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = tmpDir.path().toStdString() + '/';
    ASSERT_TRUE( writePNG( QString::fromStdString(dir + "input.png") ) );
    const NatronTest::ProjectResetScope resetProject; // the Read node sets the project format to its 1x1 file
    NatronTest::NodeScope nodes;
    NodePtr read = nodes.add( createIONode(PLUGINID_NATRON_READ, dir + "input.png") );
    ASSERT_TRUE(read);
    const KnobIPtr space = read->getKnobByName("ocioInputSpace");
    const KnobBoolPtr spaceSet = std::dynamic_pointer_cast<KnobBool>( read->getKnobByName("ocioInputSpaceSet") );
    ASSERT_TRUE(space && spaceSet);
    ASSERT_FALSE( spaceSet->getValue() );

    // only shown or hidden
    Node::KnobStates states = read->getKnobStates();
    space->setSecret( !space->getIsSecret() );
    read->notifyKnobChangesSince(states);
    EXPECT_FALSE( spaceSet->getValue() );

    // a new value: told, as the user's choice
    states = read->getKnobStates();
    Knob<std::string>* spaceString = dynamic_cast<Knob<std::string>*>( space.get() );
    ASSERT_TRUE(spaceString);
    space->blockValueChanges();
    spaceString->setValue("NoSuchSpace");
    space->unblockValueChanges();
    read->notifyKnobChangesSince(states);
    EXPECT_TRUE( spaceSet->getValue() );
}

// The decoder of a Read node is in the project, not in the Read node (ReadNodePrivate::createReadNode() creates it with
// no group): a destroyed Read node destroys it too. It stayed in the project, deactivated, until the project closed.
TEST(ReadWriteDecoderChoice, DestroyedReadDestroysItsDecoder)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = tmpDir.path().toStdString() + '/';
    ASSERT_TRUE( writePNG( QString::fromStdString(dir + "input.png") ) );
    const NatronTest::ProjectResetScope resetProject; // the Read node sets the project format to its 1x1 file
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const NodesList before = project->getNodes();

    NodePtr read = createIONode(PLUGINID_NATRON_READ, dir + "input.png");
    ASSERT_TRUE(read);
    ASSERT_EQ( std::string(PLUGINID_OFX_READPNG), embeddedPluginID(read) );
    // a render thread may still hold the effect of the Read node once it is destroyed (Node::doDestroyNodeInternalEnd())
    const EffectInstancePtr effect = read->getEffectInstance();
    const ReadNode* const readNode = dynamic_cast<const ReadNode*>( effect.get() );
    ASSERT_TRUE(readNode);
    read->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    read.reset();
    // its forwarders give their defaults: the Read node no longer has a decoder (it pointed to the destroyed one, whose
    // null effect they dereferenced)
    EXPECT_FALSE( readNode->getEmbeddedReader() );
    EXPECT_EQ( effect->EffectInstance::supportsTiles(), effect->supportsTiles() );
    EXPECT_EQ( effect->EffectInstance::isMultiPlanar(), effect->isMultiPlanar() );
    EXPECT_EQ( effect->EffectInstance::isViewAware(), effect->isViewAware() );

    const NodesList after = project->getNodes();
    std::string left;
    for (NodesList::const_iterator it = after.begin(); it != after.end(); ++it) {
        if ( std::find( before.begin(), before.end(), *it ) == before.end() ) {
            left += ' ' + (*it)->getScriptName_mt_safe() + " (" + (*it)->getPluginID() + ')';
        }
    }
    EXPECT_TRUE( left.empty() ) << "left in the project:" << left;
}

// A decoder (encoder) shares the parameters of its Read (Write) node, and an expression of a parameter of the Group of
// the node may read them: once the node is destroyed, with its decoder (encoder), the expression is invalid, as for any
// destroyed node. (Its message is the error of its evaluation, the node no longer being an attribute of the Group,
// where the expression on the parameter of another destroyed node says "Missing node ... in expression.".)
TEST(ReadWriteDecoderChoice, ExpressionOnADestroyedReadOrWriteParameterIsInvalid)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READPNG, PLUGINID_OFX_WRITEPNG }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = tmpDir.path().toStdString() + '/';
    ASSERT_TRUE( writePNG( QString::fromStdString(dir + "input.png") ) );
    const NatronTest::ProjectResetScope resetProject; // the Read node sets the project format to its 1x1 file
    AppInstancePtr app = appPTR->getTopLevelInstance();
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, app->getProject(), NatronTest::GroupInitialNodes::eNone);
    NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
    ASSERT_TRUE(group);

    struct Case
    {
        const char* pluginID;
        const char* file;
        const char* param; // a parameter of the decoder (encoder), which the node shares
    };
    const Case cases[] = {
        { PLUGINID_NATRON_READ, "input.png", "firstFrame" },
        { PLUGINID_NATRON_WRITE, "output.png", "firstFrame" },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.pluginID);
        CreateNodeArgs args(c.pluginID, group);
        args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, dir + c.file );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        NodePtr node = app->createNode(args);
        ASSERT_TRUE(node);
        ASSERT_TRUE( node->getKnobByName(c.param) ) << c.param;
        const std::string name = std::string("natronTestFrom") + ( (c.pluginID == std::string(PLUGINID_NATRON_READ)) ? "Read" : "Write" );
        KnobDoublePtr to = AppManager::createKnob<KnobDouble>(group.get(), name, 1);
        to->setName(name);
        groupNode->declarePythonFields();
        to->setExpression(0, "thisNode." + node->getScriptName_mt_safe() + "." + c.param + ".get()", false /*hasRetVariable*/, false /*failIfInvalid*/);
        std::string error;
        ASSERT_TRUE( to->isExpressionValid(0, &error) ) << error;

        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        node.reset();
        EXPECT_FALSE( to->isExpressionValid(0, &error) );
    }
}
