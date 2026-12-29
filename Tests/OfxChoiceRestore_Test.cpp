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

// How a project restores an OpenFX Choice param (#1876). "plugins can change the *text* of options strings in new
// versions with no compatibility impact, since the host should only store the index" (ofxParameter.rst, OFX 1.5.1):
// a plug-in that gives no option IDs gets its saved index back, whatever the text of the option now. A plug-in that
// gives option IDs (kOfxParamPropChoiceEnum, a Natron extension that the Support library sets for every option) gets
// the option of its saved ID, wherever it is now. The test plug-in is net.natron.test.ChoiceRestore
// (Tests/OfxTestPlugin/NatronTestPluginChoice.cpp).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstring>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/map.hpp>
#include <boost/serialization/string.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_ON(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// a ChoiceRestore node, restored from serialization if not null
NodePtr
createNode(const NodeSerializationPtr& serialization = NodeSerializationPtr())
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginChoiceRestore, app->getProject() );

    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    if (serialization) {
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    }

    return app->createNode(args);
}

// xml, where the param name has the saved option text savedText (as an older version of the plug-in saved it)
std::string
withSavedText(std::string xml,
              const std::string& name,
              const std::string& savedText)
{
    const std::string start("<ChoiceLabel>"), end("</ChoiceLabel>");
    const std::size_t param = xml.find("<Name>" + name + "</Name>");
    const std::size_t label = (param == std::string::npos) ? param : xml.find(start, param);
    const std::size_t labelEnd = (label == std::string::npos) ? label : xml.find(end, label);
    if (labelEnd == std::string::npos) {
        ADD_FAILURE() << "no saved option for " << name;

        return xml;
    }

    return xml.replace( label + start.size(), labelEnd - label - start.size(), savedText );
}

// the option that xml saves for the param name (as withSavedText() finds it), empty if none
std::string
savedText(const std::string& xml,
          const std::string& name)
{
    const std::string start("<ChoiceLabel>"), end("</ChoiceLabel>");
    const std::size_t param = xml.find("<Name>" + name + "</Name>");
    const std::size_t label = (param == std::string::npos) ? param : xml.find(start, param);
    const std::size_t labelEnd = (label == std::string::npos) ? label : xml.find(end, label);

    return (labelEnd == std::string::npos) ? std::string() : xml.substr( label + start.size(), labelEnd - label - start.size() );
}

// the saved knob name of a loaded node
KnobChoicePtr
savedChoice(const NodeSerializationPtr& node,
            const std::string& name)
{
    for (NodeSerialization::KnobValues::const_iterator it = node->getKnobsValues().begin(); it != node->getKnobsValues().end(); ++it) {
        if ( (*it)->getName() == name ) {
            return std::dynamic_pointer_cast<KnobChoice>( (*it)->getKnob() );
        }
    }

    return KnobChoicePtr();
}

// what a project saved by another version of the plug-in restores: the param name was saved with savedIndex and
// savedText; the value of the restored node
int
restoredIndex(const std::string& name,
              int savedIndex,
              const std::string& savedText)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    if (!node) {
        ADD_FAILURE() << "no node";

        return -2;
    }
    // (a value that is not the default, so that the node saves it)
    KnobChoicePtr original = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );
    if (!original) {
        ADD_FAILURE() << "no " << name;

        return -2;
    }
    original->setValue( (savedIndex == 0) ? 2 : savedIndex );
    NodeSerializationPtr loaded = NatronTest::loadNode( withSavedText(NatronTest::saveNode(node), name, savedText) );
    KnobChoicePtr saved = savedChoice(loaded, name);
    if (!saved) {
        ADD_FAILURE() << "no saved " << name;

        return -2;
    }
    saved->setValue(savedIndex);
    NodePtr restored = nodes.add( createNode(loaded) );
    KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName(name) ) : KnobChoicePtr();
    if (!knob) {
        ADD_FAILURE() << "no restored " << name;

        return -2;
    }

    return knob->getValue();
}
} // anonymous namespace

// The menus of an OpenFX plug-in are populated while its parameters are made, before the node's inputs exist: they
// asked whether an input is connected (KnobChoice::hasUnconnectedInput()) through Node::getInput(), which printed
// "Node::getInput(): inputs not initialized" for each menu of every node with a required input that was created. They
// are not connected then, and the node isn't asked. The message is a qDebug(): this checks the Debug builds only.
TEST(OfxChoiceRestore, CreationDoesNotAskForInputsBeforeTheyExist)
{
#ifdef QT_NO_DEBUG_OUTPUT
    GTEST_SKIP() << "qDebug() is compiled out in this configuration (QT_NO_DEBUG_OUTPUT): the message is never printed";
#endif
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node;
    std::vector<std::string> messages;
    {
        const NatronTest::QtMessageRecorder recorder;
        node = nodes.add( createNode() );
        messages = recorder.messages();
    }
    ASSERT_TRUE( bool(node) );
    for (const std::string& message : messages) {
        EXPECT_EQ( std::string::npos, message.find("inputs not initialized") ) << message;
    }
}

// A plug-in without option IDs restores the saved index. Its options were A, B, C, and are now B, C, D: each one
// renamed to the next. A project that had "B" (index 1) gets index 1, which is now "C". It got index 0, the option
// now called "B", by a match of the saved text.
TEST(OfxChoiceRestore, WithoutIDsRestoresTheSavedIndex)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    struct Case
    {
        const char* name;
        int savedIndex;
        const char* savedText;
        int restored;
    };
    const Case cases[] = {
        { "renamed option", 1, "B", 1 },
        { "renamed option, case-insensitive text match", 0, "c", 0 },
        { "unchanged option", 2, "D", 2 },
        // a saved index that is not an option (the plug-in removed options): the match of the saved option
        { "index out of range", 5, "D", 2 },
    };
    for (const Case& c : cases) {
        EXPECT_EQ( c.restored, restoredIndex("noIDs", c.savedIndex, c.savedText) ) << c.name;
    }
}

// A plug-in with option IDs restores the option of the saved ID. The project was saved when the options were a, c,
// with "c" at index 1; b was inserted since: it gets c, at index 2.
TEST(OfxChoiceRestore, WithIDsRestoresTheSavedID)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    EXPECT_EQ( 2, restoredIndex("withIDs", 1, "c") );
    EXPECT_EQ( 1, restoredIndex("withIDs", 1, "b") );
}

// Regression test (#2486): a project saved with an option that the plug-in no longer has, at an index that is not one
// of the options (the plug-in removed options), restores the default, as an OFX StrChoice param does ("it is
// recommended that the host use the default value"), not the saved index, which the plug-in read: with option IDs
// (withIDs), without (noIDs), and in a menu whose default is not its first option (layers, default 1). The missing
// option stays the active entry (the menu shows it as missing), and a menu with fixed options says so in the load log.
// The plug-in never reads an index that is not one of its options: the menus don't keep their missing option
// (kNatronOfxParamPropChoiceKeepsMissingOption), and the host gives them none.
// (A saved index that is an option stays, as in Natron 2.5: StaleOptionRoundTripsThroughPython.)
TEST(OfxChoiceRestore, MissingOptionAtAnIndexBeyondTheOptionsGivesTheDefault)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    struct Case
    {
        const char* name;
        const char* savedText;
        int restored;
    };
    const Case cases[] = {
        { "withIDs", "removedInV2", 0 },
        { "noIDs", "Q", 0 },
        { "layers", "q", 1 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr original = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(c.name) );
        ASSERT_TRUE( bool(original) );
        ASSERT_EQ( 3, original->getNumEntries() );
        ASSERT_EQ( c.restored, original->getDefaultValue(0) );
        original->setValue(2); // (not the default, so that the node saves it)
        const std::string label = original->getLabel();
        const bool fixed = original->hasFixedOptions();
        original.reset();
        NodeSerializationPtr loaded = NatronTest::loadNode( withSavedText(NatronTest::saveNode(node), c.name, c.savedText) );
        KnobChoicePtr saved = savedChoice(loaded, c.name);
        ASSERT_TRUE( bool(saved) );
        saved->setValue(5);
        appPTR->clearErrorLog_mt_safe();
        // the values past the options of withIDs that the plug-in read
        auto readBeyond = []() {
            int n = 0;
            for (const char * counter : { "read.withIDs.3", "instanceChanged.withIDs.3", "read.withIDs.5", "instanceChanged.withIDs.5" }) {
                n += NatronTestPlugin::counter( std::string("ChoiceRestore.") + counter );
            }

            return n;
        };
        const int readBeyondBefore = readBeyond();
        NodePtr restored = nodes.add( createNode(loaded) );
        KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName(c.name) ) : KnobChoicePtr();
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( c.restored, knob->getValue() );
        EXPECT_EQ( std::string(c.savedText), knob->getActiveEntry().id );
        EXPECT_FALSE( knob->isActiveEntryPresentInEntries() );
        EXPECT_EQ( readBeyondBefore, readBeyond() );
        if (fixed) {
            // (the restored node has no input: the option may come with it, #3152)
            EXPECT_EQ( 1, NatronTest::errorLogCount("Warning: parameter \"" + label + "\" (" + c.name + "): the option \"" + c.savedText +
                                                    "\" is not available while an input is not connected, using the default \"" +
                                                    knob->getEntry(c.restored).label + "\".") );
            EXPECT_EQ( 0, NatronTest::errorLogCount("does not exist") );
        }
    }
}

// Regression test (#2486): the keyframes of an older file (Natron 2.5), which saves no option IDs for them, at an index
// that is not one of the options: a keyframe keeps its saved index while the node loads (the plug-in may set other
// options meanwhile), then gets the default, with a warning, if the index is still not an option, as the static value
// does. A keyframe at an index that is an option keeps it.
TEST(OfxChoiceRestore, KeyframeOfAnOlderFileAtAnIndexBeyondTheOptionsGetsTheDefault)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    for (const char * name : { "withIDs", "noIDs", "layers" }) {
        SCOPED_TRACE(name);
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr original = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );
        ASSERT_TRUE( bool(original) );
        ASSERT_EQ( 3, original->getNumEntries() );
        const int defaultIndex = original->getDefaultValue(0);
        const int other = (defaultIndex == 2) ? 1 : 2; // an option that is not the default
        original->setValueAtTime(1., 0, ViewSpec::all(), 0);
        original->setValueAtTime(5., other, ViewSpec::all(), 0);
        const std::string label = original->getLabel();
        original.reset();
        NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::withoutKeyframeIDs( NatronTest::saveNode(node) ) );
        KnobChoicePtr saved = savedChoice(loaded, name);
        ASSERT_TRUE( bool(saved) );
        saved->setValueAtTime(1., 5, ViewSpec::all(), 0);
        appPTR->clearErrorLog_mt_safe();
        NodePtr restored = nodes.add( createNode(loaded) );
        KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName(name) ) : KnobChoicePtr();
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
        EXPECT_EQ( defaultIndex, knob->getValueAtTime(1.) );
        EXPECT_EQ( other, knob->getValueAtTime(5.) );
        EXPECT_EQ( 1, NatronTest::errorLogCount("Warning: parameter \"" + label + "\" (" + name + "): the keyframe at frame 1 has the option index 5, which is not an option, using the default \"" +
                                                knob->getEntry(defaultIndex).label + "\".") );
    }
}

// A menu without option IDs that the plug-in builds when it creates its instance is not fixed: it is restored by its
// saved option. The knobs are loaded before the instance is created, among the options that the plug-in described
// (A, B): the saved option is kept until the instance sets its own (X, Y, Z).
TEST(OfxChoiceRestore, MenuBuiltByTheInstanceRestoresTheSavedOption)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    EXPECT_EQ( 2, restoredIndex("dynamic", 0, "Z") );
    EXPECT_EQ( 0, restoredIndex("dynamic", 2, "X") );
}

// The options of a Choice param are fixed if the plug-in only set them when it described it (#2159): not those of a
// menu that the instance builds, which follow the inputs or the host. A fixed menu without option IDs is restored by
// index, the others by their option.
TEST(OfxChoiceRestore, FixedOptions)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    ASSERT_TRUE( bool(node) );
    struct Case
    {
        const char* name;
        bool fixed;
        KnobChoice::OptionRestorationEnum restoration;
    };
    const Case cases[] = {
        { "noIDs", true, KnobChoice::eOptionRestorationSavedIndex },
        { "withIDs", true, KnobChoice::eOptionRestorationMatch },
        { "dynamic", false, KnobChoice::eOptionRestorationMatch },
    };
    for (const Case& c : cases) {
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(c.name) );
        ASSERT_TRUE( bool(knob) ) << c.name;
        EXPECT_EQ( c.fixed, knob->hasFixedOptions() ) << c.name;
        EXPECT_EQ( c.restoration, knob->getOptionRestoration() ) << c.name;
    }
    // the options that the instance set
    KnobChoicePtr dynamic = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("dynamic") );
    ASSERT_TRUE( bool(dynamic) );
    EXPECT_EQ( 3, dynamic->getNumEntries() );
}

// A project saved with an option that the plug-in no longer has (a stale text, as WriteOIIO's bitDepth "16-bit" of
// Natron-Tests' Spaceship project) keeps the saved index when the .ntp loads. A Python project wrote the stale text
// alone, as Natron 2.5 does, which ChoiceParam.set() doesn't find, so the .py loaded another option (#2159): a menu with
// option IDs and fixed options is now written by the saved index, then the stale text, as the .ntp file keeps both,
// and .ntp -> .py -> .ntp keeps the index. A menu built by the instance (layer menus, Shuffle) is written in the same
// way: the saved option is found again once its inputs are there (#2013).
TEST(OfxChoiceRestore, StaleOptionRoundTripsThroughPython)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    // the node as the .ntp of an older version of the plug-in restores it: withIDs and dynamic saved at index 1 with
    // a text that is not an option
    NodeSerializationPtr loaded;
    {
        NodePtr node = createNode();
        ASSERT_TRUE( bool(node) );
        // (values that are not the defaults, so that the node saves them)
        for (const char* name : { "withIDs", "dynamic" }) {
            KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );
            ASSERT_TRUE( bool(knob) ) << name;
            knob->setValue(2);
        }
        loaded = NatronTest::loadNode( withSavedText(withSavedText(NatronTest::saveNode(node), "withIDs", "16-bit"), "dynamic", "16-bit") );
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    }
    for (const char* name : { "withIDs", "dynamic" }) {
        KnobChoicePtr saved = savedChoice(loaded, name);
        ASSERT_TRUE( bool(saved) ) << name;
        saved->setValue(1);
    }
    NodePtr restored = createNode(loaded);
    ASSERT_TRUE( bool(restored) );
    const std::string nodeName = restored->getScriptName_mt_safe();
    KnobChoicePtr withIDs = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("withIDs") );
    ASSERT_TRUE( bool(withIDs) );
    ASSERT_EQ( 1, withIDs->getValue() );
    ASSERT_EQ( std::string("16-bit"), withIDs->getActiveEntry().id );
    // the menu built by the instance keeps the saved option, as a layer menu whose layer is missing
    KnobChoicePtr dynamic = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("dynamic") );
    ASSERT_TRUE( bool(dynamic) );
    EXPECT_EQ( std::string("16-bit"), dynamic->getActiveEntry().id );
    EXPECT_FALSE( dynamic->isActiveEntryPresentInEntries() );
    // its value is the default: the saved index lasts only until the instance sets its options (X, Y, Z), which don't
    // have the saved option (KnobChoice::findAndSetOldChoice(), #2624)
    EXPECT_EQ( 0, dynamic->getDefaultValue(0) );
    EXPECT_EQ( 0, dynamic->getValue() );
    dynamic.reset();
    // a menu without option IDs is written by its index, as the .ntp file saves it
    KnobChoicePtr noIDs = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("noIDs") );
    ASSERT_TRUE( bool(noIDs) );
    noIDs->setValue(2);
    noIDs.reset();
    withIDs.reset();
    restored.reset();

    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Stale.py"), &savedPath, eProjectFileFormatPython ) );
    const std::string script = NatronTest::readFile( dir + QString::fromUtf8("Stale.py") ).toStdString();
    // the fixed menu by its saved index and its saved option, the menu built by the instance by its saved option
    const std::size_t withIDsLines = script.find("getParam(\"withIDs\")");
    ASSERT_NE(std::string::npos, withIDsLines) << script;
    const std::size_t withIDsIndex = script.find("param.setValue(1)", withIDsLines);
    EXPECT_NE(std::string::npos, withIDsIndex) << script;
    EXPECT_LT( withIDsIndex, script.find("param.set(\"16-bit\")", withIDsLines) ) << script;
    EXPECT_EQ( std::string::npos, script.find("param.set(\"b\")") ) << script;
    EXPECT_NE( std::string::npos, script.find("param.set(\"16-bit\")", script.find("getParam(\"dynamic\")")) ) << script;
    const std::size_t noIDsLines = script.find("getParam(\"noIDs\")");
    ASSERT_NE(std::string::npos, noIDsLines) << script;
    EXPECT_EQ( script.find("param.setValue(2)", noIDsLines), script.find("param.set", noIDsLines) ) << script;
    {
        // a PyPlug (Export as PyPlug) writes no index: the fixed menu by the option at its saved index, which the
        // PyPlug loads, not the stale text, which it doesn't find (#2159)
        QString pyPlug;
        project->exportGroupToPython( QString::fromUtf8("net.natron.test.Stale"), QString::fromUtf8("Stale"), QString(), QString(),
                                      QString::fromUtf8("Other"), 1, pyPlug );
        const std::string text = pyPlug.toStdString();
        const std::size_t param = text.find("getParam(\"withIDs\")");
        ASSERT_NE(std::string::npos, param) << text;
        const std::size_t next = text.find("getParam(", param + 1);
        const std::string lines = text.substr(param, next == std::string::npos ? std::string::npos : next - param);
        EXPECT_NE( std::string::npos, lines.find("param.set(\"b\")") ) << text;
        EXPECT_EQ( std::string::npos, lines.find("16-bit") ) << text;
        EXPECT_EQ( std::string::npos, lines.find("param.setValue(") ) << text;
    }

    for (const char* fileName : { "Stale.py", "Stale.ntp" }) {
        SCOPED_TRACE(fileName);
        if ( std::string(fileName) == "Stale.ntp" ) {
            ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(fileName), &savedPath, eProjectFileFormatText ) );
        }
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(fileName) ) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 1, knob->getValue() );
        EXPECT_EQ( std::string("b"), knob->getEntry(1).id );
        // the script keeps the stale option, which the .ntp file saves with the index; its load selects the option
        // at the index, which is an option (KnobChoice::choiceRestoration())
        EXPECT_EQ( std::string( (std::string(fileName) == "Stale.py") ? "16-bit" : "b" ), knob->getActiveEntry().id );
        KnobChoicePtr noIDs = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("noIDs") );
        ASSERT_TRUE( bool(noIDs) );
        EXPECT_EQ( 2, noIDs->getValue() );
    }
}

// A Python project whose script sets a menu without option IDs to an index that is one of its options, then to an
// option that it doesn't have (as a newer version of a plug-in that renamed an option sees the script of an older one):
// the menu takes the option at the index, as an .ntp load does (KnobChoice::choiceRestorationId()). It kept the missing
// option, which the project saved after the load with that index, and which an .ntp load of that project then dropped
// (#3038). Natron's export writes the index alone for such a menu; a script written by hand may write both.
TEST(OfxChoiceRestore, PythonProjectMenuWithoutIDsTakesTheOptionAtItsIndex)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString pyName = QString::fromUtf8("NoIDs.py");
    project->resetProject();

    std::string nodeName;
    std::string option; // the option at index 1
    {
        NodePtr node = createNode();
        ASSERT_TRUE( bool(node) );
        nodeName = node->getScriptName_mt_safe();
        KnobChoicePtr noIDs = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("noIDs") );
        ASSERT_TRUE( bool(noIDs) );
        ASSERT_EQ( KnobChoice::eOptionRestorationSavedIndex, noIDs->getOptionRestoration() );
        noIDs->setValue(1);
        option = noIDs->getActiveEntry().id;
        ASSERT_FALSE( option.empty() );
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, pyName, &savedPath, eProjectFileFormatPython) );
    // the script also sets an option that the menu doesn't have, after the index
    std::string script = NatronTest::readFile(dir + pyName).toStdString();
    const std::size_t param = script.find("getParam(\"noIDs\")");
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
    NodePtr node = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr noIDs = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("noIDs") );
    ASSERT_TRUE( bool(noIDs) );
    EXPECT_EQ( 1, noIDs->getValue() );
    EXPECT_EQ( option, noIDs->getActiveEntry().id );
}

namespace {
KnobChoicePtr
fromInputOf(const NodePtr& node)
{
    return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("fromInput") ) : KnobChoicePtr();
}

// replace the first occurrence of from by to, which must be there
std::string
replaceFirst(std::string s,
             const std::string& from,
             const std::string& to)
{
    const std::size_t pos = s.find(from);
    if (pos == std::string::npos) {
        ADD_FAILURE() << "no " << from;

        return s;
    }

    return s.replace(pos, from.size(), to);
}
} // anonymous namespace

// A menu without option IDs whose options the plug-in builds from its input, when it gets an image: a project restores
// its values before it connects the inputs, so the menu is first restored by its saved index among the options that the
// plug-in described (A, B), where that index is another option. The saved option is kept until the load has finished:
// the options that the plug-in sets when the input is connected (X, Y, Z) find it, as before #1876. After the load, a
// value that the user sets is kept when the plug-in sets its options again. The same for a Python project.
TEST(OfxChoiceRestore, MenuRebuiltFromItsInputDuringTheLoadFindsTheSavedOption)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    // the .ntp, edited as saved by an older version of the plug-in, and the Python project that the .ntp loads to
    for (const char* format : { "ntp", "py" }) {
        SCOPED_TRACE(format);
        const bool python = std::string(format) == "py";
        project->resetProject();
        // the user connects the input: the plug-in sets the options X, Y, Z, and the user chooses Z (index 2)
        std::string nodeName;
        {
            NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
            NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
            ASSERT_TRUE(node && generator);
            nodeName = node->getScriptName_mt_safe();
            ASSERT_TRUE( node->connectInput(generator, 0) );
            KnobChoicePtr knob = fromInputOf(node);
            ASSERT_TRUE( bool(knob) );
            ASSERT_EQ( 3, knob->getNumEntries() );
            knob->setValue(2);
            ASSERT_EQ( std::string("Z"), knob->getActiveEntry().id );
        }
        // the file of an older version of the plug-in, where Z was the second option
        const QString name = QString::fromUtf8("FromInput.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
        QByteArray contents = NatronTest::readFile(dir + name);
        const int param = contents.indexOf("<Name>fromInput</Name>");
        ASSERT_GE(param, 0);
        const int value = contents.indexOf("<Value>2</Value>", param);
        ASSERT_GT(value, param);
        ASSERT_LT( value, contents.indexOf("</ChoiceLabel>", param) );
        contents.replace( value, (int)std::strlen("<Value>2</Value>"), QByteArray("<Value>1</Value>") );
        ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
        const QString pyName = QString::fromUtf8("FromInput.py");
        if (python) {
            ASSERT_TRUE( project->loadProject(dir, name) );
            ASSERT_TRUE( project->saveProject( dir, pyName, &savedPath, eProjectFileFormatPython ) );
        }

        ASSERT_TRUE( project->loadProject(dir, python ? pyName : name) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = fromInputOf(node);
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( 2, knob->getValue() );
        EXPECT_EQ( std::string("Z"), knob->getActiveEntry().id );

        // the user chooses Y; the input is connected again: the plug-in sets its options again, and Y stays
        knob->setValue(1);
        NodePtr generator = node->getInput(0);
        ASSERT_TRUE( bool(generator) );
        ASSERT_EQ( 0, node->disconnectInput(0) );
        ASSERT_TRUE( node->connectInput(generator, 0) );
        EXPECT_EQ( 1, knob->getValue() );
        EXPECT_EQ( std::string("Y"), knob->getActiveEntry().id );
    }

}

// Regression test (#2538): the default of a menu whose options the plug-in builds from its input (a layer menu), set
// to an option that the menu has only once its input is connected (Z, index 2). The .ntp saves and restores the index;
// the Python project wrote the option, which the menu doesn't have yet when the script runs, so the default was the
// plug-in's again (the layer menus of Natron-Tests' BayMax and Spaceship projects). It is now written by its index.
TEST(OfxChoiceRestore, DefaultOfMenuRebuiltFromItsInputIsKept)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        project->resetProject();
        std::string nodeName;
        int pluginDefault = -1;
        {
            NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
            NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
            ASSERT_TRUE(node && generator);
            nodeName = node->getScriptName_mt_safe();
            ASSERT_TRUE( node->connectInput(generator, 0) );
            KnobChoicePtr knob = fromInputOf(node);
            ASSERT_TRUE( bool(knob) );
            ASSERT_EQ( 3, knob->getNumEntries() );
            ASSERT_FALSE( knob->hasFixedOptions() );
            pluginDefault = knob->getDefaultValue(0);
            ASSERT_NE(2, pluginDefault);
            knob->setDefaultValueWithoutApplying(2, 0);
            ASSERT_EQ( std::string("Z"), knob->getEntry(2).id );
        }
        const QString name = QString::fromUtf8(python ? "DefaultFromInput.py" : "DefaultFromInput.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, format) );
        if (python) {
            const QByteArray script = NatronTest::readFile(dir + name);
            EXPECT_EQ( -1, script.indexOf("param.setDefaultValue(\"Z\")") ) << script.constData();
        }

        ASSERT_TRUE( project->loadProject(dir, name) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = fromInputOf(node);
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( 2, knob->getDefaultValue(0) );
    }
}

// Regression test (#2624): a layer menu whose options the plug-in rebuilds from its input (layers: X, Y, Z with an
// image, X, Y, W without), set to its third option (Z). When the input goes, the plug-in rebuilds the options without
// Z, and W is at its index: the plug-in read W. It now reads the default (Y, index 1), as for a StrChoice param, and Z
// stays the active entry, which the menu shows as missing; when the input comes back, Z is selected again. The same
// for the keyframes: a keyframe of Z gets the default while Z is missing, and Z again when it comes back. (A node loaded
// without its input: LayerMenuLoadedWithoutItsInputKeepsTheSavedIndex.)
TEST(OfxChoiceRestore, MenuRebuiltWithoutTheSelectedOptionGivesTheDefault)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.add( NatronTest::createNode(kNatronTestPluginChoiceRestore) );
    NodePtr generator = nodes.add( NatronTest::createNode(kNatronTestPluginGenerator) );
    ASSERT_TRUE(node && generator);
    ASSERT_TRUE( node->connectInput(generator, 0) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
    ASSERT_TRUE( bool(knob) );
    ASSERT_EQ( 3, knob->getNumEntries() );
    ASSERT_EQ( std::string("z"), knob->getEntry(2).id );
    ASSERT_EQ( 1, knob->getDefaultValue(0) );
    knob->setValue(2);
    ASSERT_EQ( std::string("z"), knob->getActiveEntry().id );

    auto reads = [](int index) {
        return NatronTestPlugin::counter( "ChoiceRestore.layers.read." + std::to_string(index) );
    };
    // the input goes: X, Y, W
    int readDefault = reads(1), readW = reads(2);
    ASSERT_EQ( 0, node->disconnectInput(0) );
    ASSERT_EQ( 3, knob->getNumEntries() );
    ASSERT_EQ( std::string("w"), knob->getEntry(2).id );
    EXPECT_EQ( readDefault + 1, reads(1) );
    EXPECT_EQ( readW, reads(2) );
    EXPECT_EQ( 1, knob->getValue() );
    EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
    EXPECT_FALSE( knob->isActiveEntryPresentInEntries() );
    // the input comes back: Z is selected again
    int readZ = reads(2);
    ASSERT_TRUE( node->connectInput(generator, 0) );
    EXPECT_EQ( readZ + 1, reads(2) );
    EXPECT_EQ( 2, knob->getValue() );
    EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
    EXPECT_TRUE( knob->isActiveEntryPresentInEntries() );

    // keyframes: Z at the frame 1, X at the frame 5
    knob->setValueAtTime(1., 2, ViewSpec::all(), 0);
    knob->setValueAtTime(5., 0, ViewSpec::all(), 0);
    ASSERT_EQ( 0, node->disconnectInput(0) );
    EXPECT_EQ( 1, knob->getValueAtTime(1.) );
    EXPECT_EQ( 0, knob->getValueAtTime(5.) );
    ASSERT_TRUE( node->connectInput(generator, 0) );
    EXPECT_EQ( 2, knob->getValueAtTime(1.) );
    EXPECT_EQ( 0, knob->getValueAtTime(5.) );
}

// Regression test (#3151): the layer menu of MenuRebuiltWithoutTheSelectedOptionGivesTheDefault (X, Y, Z with an
// image, X, Y, W without, default Y), its value or a keyframe saved on Z, loaded without the input. The plug-in sets
// the options only when its input changes: the loaded menu keeps the options of its describe (X, Y, W), which it has
// fixed then, and the saved option Z is missing. The value and the keyframe keep their saved index while it is an
// option ("the host should only store the index", ofxParameter.rst), without a warning, and keep the option Z, which
// they get when the input is connected. A saved index other than the index of Z with the input (0, X) tells "gets Z"
// from "keeps its index". The regression check is the keyframe at the load (kept index, no warning): it got the
// default, with a warning, before. The value (the behaviour that the keyframe follows) and the connection are guards.
TEST(OfxChoiceRestore, LayerMenuLoadedWithoutItsInputKeepsTheSavedIndex)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.add( NatronTest::createNode(kNatronTestPluginGenerator) );
    ASSERT_TRUE( bool(generator) );
    // the node with its input, its menu on Z: the value (animated false), or a keyframe at the frame 1, next to one on X
    // at the frame 5, whose option is there (a guard: the options set when the input is connected leave it)
    std::string xml[2];
    for (int animated = 0; animated < 2; ++animated) {
        NodePtr node = nodes.add( NatronTest::createNode(kNatronTestPluginChoiceRestore) );
        ASSERT_TRUE( bool(node) );
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( std::string("z"), knob->getEntry(2).id );
        if (animated) {
            knob->setValueAtTime(1., 2, ViewSpec::all(), 0);
            knob->setValueAtTime(5., 0, ViewSpec::all(), 0);
        } else {
            knob->setValue(2);
        }
        xml[animated] = NatronTest::saveNode(node);
    }

    struct Case
    {
        const char* name;
        int saved; // the saved index of Z
    };
    const Case cases[] = {
        { "saved index 2 (W without the input, Z with it)", 2 },
        { "saved index 0 (X)", 0 },
    };
    for (const Case& c : cases) {
        for (int animated = 0; animated < 2; ++animated) {
            SCOPED_TRACE( std::string(c.name) + (animated ? ", keyframe" : ", value") );
            NodeSerializationPtr loaded = NatronTest::loadNode(xml[animated]);
            KnobChoicePtr saved = savedChoice(loaded, "layers");
            ASSERT_TRUE( bool(saved) );
            if (animated) {
                saved->setValueAtTime(1., c.saved, ViewSpec::all(), 0);
            } else {
                saved->setValue(c.saved);
            }
            saved.reset();
            appPTR->clearErrorLog_mt_safe();
            NodePtr restored = nodes.add( createNode(loaded) );
            KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("layers") ) : KnobChoicePtr();
            ASSERT_TRUE( bool(knob) );
            ASSERT_FALSE( restored->getInput(0) );
            ASSERT_TRUE( knob->hasFixedOptions() );
            ASSERT_EQ( std::string("w"), knob->getEntry(2).id );
            // the saved index, and the option Z, without a warning
            EXPECT_EQ( c.saved, knob->getValueAtTime(1.) );
            EXPECT_EQ( 0, NatronTest::errorLogCount("does not exist") );
            EXPECT_EQ( 0, NatronTest::errorLogCount("is not available") );
            if (animated) {
                ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
                EXPECT_EQ( std::string("z"), knob->getKeyframeOptionIDs()[0][1.] );
                EXPECT_EQ( 0, knob->getValueAtTime(5.) );
            } else {
                EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
                EXPECT_FALSE( knob->isActiveEntryPresentInEntries() );
            }
            // Z when the input is connected
            ASSERT_TRUE( restored->connectInput(generator, 0) );
            EXPECT_EQ( 2, knob->getValueAtTime(1.) );
            EXPECT_EQ( std::string("z"), knob->getEntry( knob->getValueAtTime(1.) ).id );
            if (animated) {
                EXPECT_EQ( 0, knob->getValueAtTime(5.) );
            }
        }
    }
}

// The keyframe of an older file (Natron 2.5, which saves no option IDs for keyframes) of the layer menu of
// LayerMenuLoadedWithoutItsInputKeepsTheSavedIndex, on Z (index 2), loaded without the input, keeps its index when the
// input is connected after the load, and is on Z, as in Natron 2.5, which kept the index of every keyframe. Before, the
// load forgot that the index was kept when it finished, and the input's options (X, Y, Z), which lack W (the option at
// that index without the input), gave the keyframe the default (Y). The keyframe on X (index 0) is a guard.
TEST(OfxChoiceRestore, KeyframeOfAnOlderFileLoadedWithoutItsInputKeepsItsIndex)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.add( NatronTest::createNode(kNatronTestPluginGenerator) );
    NodePtr node = nodes.add( NatronTest::createNode(kNatronTestPluginChoiceRestore) );
    ASSERT_TRUE(generator && node);
    ASSERT_TRUE( node->connectInput(generator, 0) );
    {
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( std::string("z"), knob->getEntry(2).id );
        knob->setValueAtTime(1., 2, ViewSpec::all(), 0);
        knob->setValueAtTime(5., 0, ViewSpec::all(), 0);
    }
    // (saved with its input: without it, the plug-in's options lack Z, and the keyframe has the default)
    NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::withoutKeyframeIDs( NatronTest::saveNode(node) ) );
    NodePtr restored = nodes.add( createNode(loaded) );
    KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("layers") ) : KnobChoicePtr();
    ASSERT_TRUE( bool(knob) );
    ASSERT_FALSE( restored->getInput(0) );
    ASSERT_EQ( std::string("w"), knob->getEntry(2).id );
    EXPECT_EQ( 2, knob->getValueAtTime(1.) );
    ASSERT_TRUE( restored->connectInput(generator, 0) );
    EXPECT_EQ( 2, knob->getValueAtTime(1.) );
    EXPECT_EQ( std::string("z"), knob->getEntry( knob->getValueAtTime(1.) ).id );
    EXPECT_EQ( 0, knob->getValueAtTime(5.) );
    // the index is no longer kept: the keyframe follows Z, the default while the input is gone (#2624), Z again when
    // it comes back (a kept index would stay at 2, W without the input)
    restored->disconnectInput(0);
    EXPECT_EQ( 1, knob->getValueAtTime(1.) );
    ASSERT_TRUE( restored->connectInput(generator, 0) );
    EXPECT_EQ( 2, knob->getValueAtTime(1.) );
}

// Regression test (https://github.com/NatronGitHub/openfx-misc/pull/834, whose layer menus kept a missing layer only
// when the input lost it, not at a load): a layer menu whose plug-in keeps a missing selected option and says so
// (keptLayers, with kNatronOfxParamPropChoiceKeepsMissingOption, as the Support library's keepMissingOption menus,
// which openfx-misc's Copy and Shuffle use): when the input loses the layer, the plug-in reads the selected option
// before it rebuilds its options, and appends it after them. A project loaded while the input lacks the layer gives the
// plug-in its saved option in the same way: the load appends the missing option to the options of the describe, and
// selects it, so that the plug-in reads it, as it reads it when the input goes; the plug-in keeps it, as when the input
// loses the layer. Before the fix, the load gave the plug-in the option at the saved index (W, which the describe has
// at the index of Z) or the default (Y), and the plug-in kept neither. The menu of the node created from a file saved
// while the input had the layer (Z at its index 2) and of one saved while it was missing (Z appended, at the index 3),
// and the .ntp and Python projects saved then; the option comes back when the input is connected. The same menu without
// the property (unkeptLayers) is restored as before: the plug-in never reads Z, and the menu shows it as missing.
TEST(OfxChoiceRestore, MissingOptionAtTheLoadIsGivenToThePlugin)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    // the plug-in could set the property (the host declares it on Choice params)
    EXPECT_EQ( 0, NatronTestPlugin::counter("ChoiceRestore.keepsMissingOptionFailed") );
    auto reads = [](const char* menu, const char* option) {
        return NatronTestPlugin::counter( std::string("ChoiceRestore.") + menu + ".read." + option );
    };
    auto choiceOf = [](const NodePtr & node, const char* name) {
        return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) ) : KnobChoicePtr();
    };
    // the menu that has Z, missing from its input, kept by the plug-in after X, Y, W; the label is the one that the
    // plug-in read: "Z" while the input had it, the ID after a load (a file saves only the ID)
    auto expectKeptZ = [](const KnobChoicePtr & knob, const char* label) {
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( 4, knob->getNumEntries() );
        EXPECT_EQ( std::string("w"), knob->getEntry(2).id );
        EXPECT_EQ( std::string("z"), knob->getEntry(3).id );
        EXPECT_EQ( std::string(label), knob->getEntry(3).label );
        EXPECT_EQ( 3, knob->getValue() );
        EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
        EXPECT_TRUE( knob->isActiveEntryPresentInEntries() );
    };
    // the menu without the property, loaded while Z is missing: the options of the input, the default, Z missing
    auto expectMissingZ = [](const KnobChoicePtr & knob) {
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( std::string("w"), knob->getEntry(2).id );
        EXPECT_EQ( 1, knob->getValue() );
        EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
        EXPECT_FALSE( knob->isActiveEntryPresentInEntries() );
    };

    // the nodes created from a node's file
    {
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.add( NatronTest::createNode(kNatronTestPluginGenerator) );
        NodePtr node = nodes.add( NatronTest::createNode(kNatronTestPluginChoiceRestore) );
        ASSERT_TRUE(node && generator);
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = choiceOf(node, "keptLayers");
        KnobChoicePtr unkept = choiceOf(node, "unkeptLayers");
        ASSERT_TRUE(knob && unkept);
        ASSERT_EQ( 3, knob->getNumEntries() );
        ASSERT_EQ( std::string("z"), knob->getEntry(2).id );
        ASSERT_EQ( 1, knob->getDefaultValue(0) );
        knob->setValue(2);
        unkept->setValue(2);
        // saved while the input has Z
        const NodeSerializationPtr savedWithZ = NatronTest::loadNode( NatronTest::saveNode(node) );

        // the input goes: the plug-in reads Z and keeps it in both menus (a guard: the live case did so before the fix)
        int readZ = reads("keptLayers", "z");
        ASSERT_EQ( 0, node->disconnectInput(0) );
        EXPECT_LT( readZ, reads("keptLayers", "z") );
        expectKeptZ(knob, "Z");
        expectKeptZ(unkept, "Z");
        // saved while Z is missing
        const NodeSerializationPtr savedWithoutZ = NatronTest::loadNode( NatronTest::saveNode(node) );

        for (const NodeSerializationPtr& loaded : { savedWithZ, savedWithoutZ }) {
            SCOPED_TRACE( (loaded == savedWithZ) ? "saved with Z" : "saved without Z" );
            readZ = reads("keptLayers", "z");
            const int readW = reads("keptLayers", "w"), readY = reads("keptLayers", "y");
            const int unkeptReadZ = reads("unkeptLayers", "z");
            appPTR->clearErrorLog_mt_safe();
            NodePtr restored = nodes.add( createNode(loaded) );
            ASSERT_TRUE( bool(restored) );
            ASSERT_FALSE( restored->getInput(0) );
            KnobChoicePtr restoredKnob = choiceOf(restored, "keptLayers");
            EXPECT_LT( readZ, reads("keptLayers", "z") );
            EXPECT_EQ( readW, reads("keptLayers", "w") );
            EXPECT_EQ( readY, reads("keptLayers", "y") );
            expectKeptZ(restoredKnob, "z");
            EXPECT_EQ( 0, NatronTest::errorLogCount("keptLayers") );
            EXPECT_EQ( unkeptReadZ, reads("unkeptLayers", "z") );
            expectMissingZ( choiceOf(restored, "unkeptLayers") );
            // saved again: the same value and option as the file saved while Z was missing
            const std::string xml = NatronTest::saveNode(restored);
            const KnobChoicePtr savedAgain = savedChoice(NatronTest::loadNode(xml), "keptLayers");
            ASSERT_TRUE( bool(savedAgain) );
            EXPECT_EQ( 3, savedAgain->getValue() );
            EXPECT_EQ( std::string("z"), savedText(xml, "keptLayers") );
            // the input comes with Z
            ASSERT_TRUE( restored->connectInput(generator, 0) );
            ASSERT_EQ( 3, restoredKnob->getNumEntries() );
            EXPECT_EQ( 2, restoredKnob->getValue() );
            EXPECT_EQ( std::string("z"), restoredKnob->getActiveEntry().id );
        }
    }

    // the .ntp and Python projects saved while Z is missing
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        project->resetProject();
        std::string nodeName;
        {
            NodePtr projectNode = NatronTest::createNode(kNatronTestPluginChoiceRestore);
            NodePtr projectGenerator = NatronTest::createNode(kNatronTestPluginGenerator);
            ASSERT_TRUE(projectNode && projectGenerator);
            nodeName = projectNode->getScriptName_mt_safe();
            ASSERT_TRUE( projectNode->connectInput(projectGenerator, 0) );
            KnobChoicePtr projectKnob = choiceOf(projectNode, "keptLayers");
            ASSERT_TRUE( bool(projectKnob) );
            projectKnob->setValue(2);
            ASSERT_EQ( 0, projectNode->disconnectInput(0) );
            expectKeptZ(projectKnob, "Z");
        }
        const QString name = QString::fromUtf8(python ? "KeptLayer.py" : "KeptLayer.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, format) );
        const int readZ = reads("keptLayers", "z");
        ASSERT_TRUE( project->loadProject(dir, name) );
        EXPECT_LT( readZ, reads("keptLayers", "z") );
        expectKeptZ(choiceOf( project->getNodeByName(nodeName), "keptLayers" ), "z");
        // the values are the saved ones: the project isn't modified
        EXPECT_TRUE( project->isSaveUpToDate() );
    }
}

// A project of Natron 2.5 or older renders as in Natron 2.5 (Node::loadKnob()): a menu that keeps a missing option
// (keptLayers, kNatronOfxParamPropChoiceKeepsMissingOption) whose saved option ("q": a layer that the input doesn't
// have, or a layer name of Natron 2.2 that the conversion doesn't know) its input lacks gets no appended option, which
// would fail the render (a Natron 2.2 Shuffle 2 whose output layer is "Backward.Motion", Natron-Tests'
// TestShuffleMotion); it gets what Natron 2.5 gave it: the plug-in sets its options from the input (X, Y, Z), which
// don't have the saved option, and the menu keeps its saved index (X), which the plug-in reads. When the load has
// finished, the menu forgets the missing option: the project saved again keeps X, also when it loads as a project of
// Natron 2.6. A node whose input is connected only after the load does the same once it is. A menu that doesn't keep a
// missing option (unkeptLayers) keeps its saved index too, where a project of Natron 2.6 gets the default (#2624). A
// project of Natron 2.6 keeps the missing option of keptLayers, appended and selected; saved so, at an index that is
// not an option without it, and loaded as a project of Natron 2.5, it gets the default (#2486).
TEST(OfxChoiceRestore, MissingOptionOfAnOlderProjectGetsWhatNatron25Gave)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    std::string nodeName, generatorName;
    QString savedPath;
    std::string connected, unconnected; // the saved project, with and without the input of the node
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        ASSERT_TRUE(node && generator);
        nodeName = node->getScriptName_mt_safe();
        generatorName = generator->getScriptName_mt_safe();
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptLayers") );
        ASSERT_TRUE( bool(knob) );
        ASSERT_TRUE( knob->appendsMissingOptionAtLoad() );
        ASSERT_EQ( 1, knob->getDefaultValue(0) );
        knob->setValue(0); // (not the default, so that the node saves it)
        KnobChoicePtr unkept = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("unkeptLayers") );
        ASSERT_TRUE( bool(unkept) );
        ASSERT_FALSE( unkept->appendsMissingOptionAtLoad() );
        unkept->setValue(0);
        ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Connected.ntp"), &savedPath, eProjectFileFormatText) );
        connected = withSavedText(withSavedText(NatronTest::readFile(dir + QString::fromUtf8("Connected.ntp")).toStdString(), "keptLayers", "q"),
                                  "unkeptLayers", "q");
        node->disconnectInput(0);
        ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Unconnected.ntp"), &savedPath, eProjectFileFormatText) );
        unconnected = withSavedText(withSavedText(NatronTest::readFile(dir + QString::fromUtf8("Unconnected.ntp")).toStdString(), "keptLayers", "q"),
                                    "unkeptLayers", "q");
    }
    auto withMinor = [](const std::string & ntp, int savedMinor) {
        const std::size_t minor = ntp.find("<VersionMinor>");
        const std::size_t minorEnd = (minor == std::string::npos) ? minor : ntp.find("</VersionMinor>", minor);
        if (minorEnd == std::string::npos) {
            ADD_FAILURE() << "no VersionMinor";

            return ntp;
        }

        return ntp.substr(0, minor) + "<VersionMinor>" + std::to_string(savedMinor) + ntp.substr(minorEnd);
    };
    auto unkeptLayers = [&project, &nodeName]() {
        NodePtr node = project->getNodeByName(nodeName);
        return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("unkeptLayers") ) : KnobChoicePtr();
    };
    auto keptLayers = [&project, &nodeName]() {
        NodePtr node = project->getNodeByName(nodeName);
        return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptLayers") ) : KnobChoicePtr();
    };
    // the menu as Natron 2.5 rendered it: X, its saved index, among the options of the input
    auto expectX = [](const KnobChoicePtr & knob) {
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( std::string("z"), knob->getEntry(2).id );
        EXPECT_EQ( 0, knob->getValue() );
        EXPECT_EQ( std::string("x"), knob->getActiveEntry().id );
        EXPECT_TRUE( knob->isActiveEntryPresentInEntries() );
    };
    for (int savedMinor : { 2, 5, NATRON_VERSION_MINOR }) {
        for (const bool withInput : { true, false }) {
            SCOPED_TRACE( "as saved by Natron 2." + std::to_string(savedMinor) + (withInput ? "" : ", input connected after the load") );
            const QString name = QString::fromUtf8("Natron2%1.ntp").arg(savedMinor);
            ASSERT_TRUE( NatronTest::writeFile( dir + name, QByteArray::fromStdString( withMinor(withInput ? connected : unconnected, savedMinor) ) ) );
            ASSERT_TRUE( project->loadProject(dir, name) );
            NodePtr node = project->getNodeByName(nodeName);
            ASSERT_TRUE( bool(node) );
            EXPECT_EQ( withInput, bool( node->getInput(0) ) );
            if (!withInput) {
                // the missing option until the input brings its options
                EXPECT_EQ( std::string("q"), keptLayers()->getActiveEntry().id );
                EXPECT_EQ( std::string("q"), unkeptLayers()->getActiveEntry().id );
                NodePtr generator = project->getNodeByName(generatorName);
                ASSERT_TRUE( bool(generator) );
                ASSERT_TRUE( node->connectInput(generator, 0) );
            }
            KnobChoicePtr knob = keptLayers();
            ASSERT_TRUE( bool(knob) );
            EXPECT_TRUE( knob->appendsMissingOptionAtLoad() );
            if (savedMinor == NATRON_VERSION_MINOR) {
                // the missing option, appended and selected
                ASSERT_EQ( 4, knob->getNumEntries() );
                EXPECT_EQ( 3, knob->getValue() );
                EXPECT_EQ( std::string("q"), knob->getActiveEntry().id );
                // a menu that doesn't keep it: the default, the option shown as missing (#2624)
                KnobChoicePtr unkept = unkeptLayers();
                ASSERT_TRUE( bool(unkept) );
                EXPECT_EQ( 1, unkept->getValue() );
                EXPECT_EQ( std::string("q"), unkept->getActiveEntry().id );
                EXPECT_FALSE( unkept->isActiveEntryPresentInEntries() );
                if (withInput) {
                    // saved by Natron 2.6 with the appended option (the index 3, not an option without it), loaded as a
                    // project of Natron 2.5: the default, as for a saved index that is not an option (#2486)
                    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Appended.ntp"), &savedPath, eProjectFileFormatText) );
                    const std::string appended = NatronTest::readFile( dir + QString::fromUtf8("Appended.ntp") ).toStdString();
                    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("Appended25.ntp"), QByteArray::fromStdString( withMinor(appended, 5) ) ) );
                    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Appended25.ntp") ) );
                    knob = keptLayers();
                    ASSERT_TRUE( bool(knob) );
                    ASSERT_EQ( 3, knob->getNumEntries() );
                    EXPECT_EQ( 1, knob->getValue() );
                    EXPECT_EQ( std::string("y"), knob->getActiveEntry().id );
                }
                continue;
            }
            expectX(knob);
            // a menu that doesn't keep a missing option: the saved index too, as in Natron 2.5
            expectX( unkeptLayers() );
            // saved again, then loaded as a project of Natron 2.6
            ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("SavedAgain.ntp"), &savedPath, eProjectFileFormatText) );
            EXPECT_EQ( std::string("x"), savedText(NatronTest::readFile( dir + QString::fromUtf8("SavedAgain.ntp") ).toStdString(), "keptLayers") );
            ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("SavedAgain.ntp") ) );
            expectX( keptLayers() );
            expectX( unkeptLayers() );
        }
    }
}

// The script of a PyPlug gets what Natron 2.5 rendered, as a project of Natron 2.5 does
// (MissingOptionOfAnOlderProjectGetsWhatNatron25Gave): it sets a layer menu that keeps a missing option (keptLayers) to
// a layer, then connects the node to its input (X, Y, Z). A layer that the input lacks ("q") is not appended, which
// would fail the render: the menu keeps its value (Y, the default), as Natron 2.5 did. A layer that the input has
// ("z") is selected once the input is connected, where Natron 2.5 lost it (the PyPlug didn't give the layer that it
// was exported with). The same for a PyPlug of Natron 2.5 (exporter version 10), of Natron 2.6 (version 11), one
// written by hand (no version, as a PyPlug written for Natron 2.5 may be), and a toolset, which creates the nodes in the
// project.
TEST(OfxChoiceRestore, PyPlugDoesNotAppendAMissingLayer)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path();
    const std::string exported("# -*- coding: utf-8 -*-\n# DO NOT EDIT THIS FILE\n# Natron PyPlug\n"
                               "# This file was automatically generated by Natron PyPlug exporter version ");
    const struct
    {
        const char* id;
        std::string header;
        const char* layer;
        int numEntries, value;
        const char* active;
        bool toolset;
    }
    cases[] = {
        { "net.natron.test.LayerPyPlug25Missing", exported + "10.\n", "q", 3, 1, "y", false },
        { "net.natron.test.LayerPyPlug25Found", exported + "10.\n", "z", 3, 2, "z", false },
        { "net.natron.test.LayerPyPlug26Missing", exported + "11.\n", "q", 3, 1, "y", false },
        { "net.natron.test.LayerPyPlugByHandMissing", std::string(), "q", 3, 1, "y", false },
        { "net.natron.test.LayerPyPlugByHandFound", std::string(), "z", 3, 2, "z", false },
        { "net.natron.test.LayerToolsetMissing", std::string(), "q", 3, 1, "y", true },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.id);
        const std::string id(c.id);
        const std::string moduleName = "NatronTest" + id.substr(id.rfind('.') + 1);
        // a toolset creates its nodes in the project
        const std::string toolsetDefinition = c.toolset ? "def getIsToolset():\n    return True\n" : "";
        const std::string toolsetGroup = c.toolset ? "    group = app\n" : "";
        const std::string script = c.header + "from NatronEngine import *\n"
                                              "def getPluginID():\n"
                                              "    return '" + id + "'\n"
                                              "def getLabel():\n"
                                              "    return '" + moduleName + "'\n"
                                              "def getVersion():\n"
                                              "    return 1\n" + toolsetDefinition +
                                              "def createInstance(app, group):\n" + toolsetGroup +
                                              "    lastNode = app.createNode('" kNatronTestPluginChoiceRestore "', 1, group)\n"
                                              "    lastNode.setScriptName('Layers1')\n"
                                              "    lastNode.getParam('keptLayers').set('" + c.layer + "')\n"
                                              "    generator = app.createNode('" kNatronTestPluginGenerator "', 1, group)\n"
                                              "    lastNode.connectInput(0, generator)\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QLatin1Char('/') + QString::fromStdString(moduleName) + QString::fromUtf8(".py"),
                                            QByteArray::fromStdString(script) ) );
        NatronTest::ScopedPyPlugTestEnv env(dir); // before the nodes
        ASSERT_TRUE( env.isValid() );
        ASSERT_TRUE( env.registerPyPlug(id, moduleName, c.toolset) );
        const NatronTest::ProjectResetScope resetProject; // destroyed before env, with the toolset's nodes
        NatronTest::NodeScope nodes; // destroyed before env
        NodePtr node;
        if (c.toolset) {
            NatronTest::createNode(id); // a toolset creates no node of its own
            node = appPTR->getTopLevelInstance()->getProject()->getNodeByName("Layers1");
        } else {
            NodePtr pyPlugNode = nodes.add( NatronTest::createNode(id) );
            ASSERT_TRUE( bool(pyPlugNode) );
            NodeGroup* group = pyPlugNode->isEffectGroup();
            ASSERT_TRUE(group);
            node = group->getNodeByName("Layers1");
        }
        ASSERT_TRUE( bool(node) );
        ASSERT_TRUE( node->getInput(0) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptLayers") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( c.numEntries, knob->getNumEntries() ); // EXPECT: every case reports
        ASSERT_LE( 3, knob->getNumEntries() );
        EXPECT_EQ( std::string("z"), knob->getEntry(2).id );
        EXPECT_EQ( c.value, knob->getValue() );
        EXPECT_EQ( std::string(c.active), knob->getActiveEntry().id );
        EXPECT_TRUE( knob->isActiveEntryPresentInEntries() );
    }
}

// A menu with kNatronOfxParamPropChoiceKeepsMissingOption whose plug-in keeps the options it described (keptFixed,
// options a, b, c): the load appends its missing saved option ("removedInV2", saved with the index 1) and selects it,
// and, as the plug-in set no options, removes it when the load has finished. The value is then the saved index (1),
// as without the property, and the plug-in is told of it, with its three options (kOfxChangePluginEdited). A saved
// index that is not an option gives the default (0), with the warning of a missing option. The node created from a
// file, the .ntp and Python projects, and the three loads onto an existing node (a preset, the state before a preset,
// the saved values over those of a script). While the load has the appended option, it comes last in the order of the
// options (kOfxParamPropChoiceOrder: after 0, 20, 10). A Python project sets a menu with fixed options by its option alone
// (param.set()): the renamed option gives the default (0) there, as without the property.
TEST(OfxChoiceRestore, MissingOptionOfAMenuThatKeepsItsOptionsIsRemovedAtTheLoadEnd)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    auto told = [](int value) {
        return NatronTestPlugin::counter( "ChoiceRestore.instanceChanged.keptFixed." + std::to_string(value) + ".3" );
    };
    auto expectRestored = [](const KnobChoicePtr & knob, int value) {
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( std::string("A"), knob->getEntry(0).label );
        EXPECT_EQ( std::string("C"), knob->getEntry(2).label );
        EXPECT_EQ( std::string("c"), knob->getEntry(2).id );
        EXPECT_EQ( value, knob->getValue() );
        EXPECT_EQ( std::string("removedInV2"), knob->getActiveEntry().id );
        EXPECT_FALSE( knob->isActiveEntryPresentInEntries() );
    };
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr original = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptFixed") );
    ASSERT_TRUE( bool(original) );
    ASSERT_TRUE( original->appendsMissingOptionAtLoad() );
    ASSERT_TRUE( original->hasFixedOptions() );
    original->setValue(2); // (not the default, so that the node saves it)
    const std::string label = original->getLabel();
    original.reset();
    NodeSerializationPtr loaded = NatronTest::loadNode( withSavedText(NatronTest::saveNode(node), "keptFixed", "removedInV2") );
    KnobChoicePtr saved = savedChoice(loaded, "keptFixed");
    ASSERT_TRUE( bool(saved) );

    // the node created from a file
    for (int savedIndex : { 1, 5 }) {
        SCOPED_TRACE(savedIndex);
        saved->setValue(savedIndex);
        const int restored = (savedIndex == 1) ? 1 : 0;
        const int toldBefore = told(restored);
        const int orderedLast = NatronTestPlugin::counter("ChoiceRestore.keptFixed.order.21");
        appPTR->clearErrorLog_mt_safe();
        NodePtr created = nodes.add( createNode(loaded) );
        EXPECT_LT( orderedLast, NatronTestPlugin::counter("ChoiceRestore.keptFixed.order.21") );
        EXPECT_EQ( 0, NatronTestPlugin::counter("ChoiceRestore.keptFixed.order.3") );
        ASSERT_TRUE( bool(created) );
        expectRestored(std::dynamic_pointer_cast<KnobChoice>( created->getKnobByName("keptFixed") ), restored);
        EXPECT_EQ( toldBefore + 1, told(restored) );
        EXPECT_EQ( (savedIndex == 1) ? 0 : 1,
                   NatronTest::errorLogCount("Warning: parameter \"" + label + "\" (keptFixed): the option \"removedInV2\" is not available") );
    }

    // the loads onto an existing node
    saved->setValue(1);
    for (int which = 0; which < 3; ++which) {
        SCOPED_TRACE(which);
        NodePtr target = nodes.create(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(target) );
        const int toldBefore = told(1);
        switch (which) {
        case 0:
            target->loadPreset(*loaded);
            break;
        case 1:
            target->loadStateBeforePreset(*loaded);
            break;
        default:
            target->loadSavedValuesOverScript(*loaded);
            break;
        }
        expectRestored(std::dynamic_pointer_cast<KnobChoice>( target->getKnobByName("keptFixed") ), 1);
        // once, by the removal: the plug-in, whose instance exists, is also told while the preset loads, of the
        // appended option (instanceChanged.keptFixed.3.4), which this doesn't count
        EXPECT_EQ( toldBefore + 1, told(1) );
    }

    // the .ntp and Python projects, whose saved option is renamed
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        project->resetProject();
        std::string nodeName;
        {
            NodePtr projectNode = NatronTest::createNode(kNatronTestPluginChoiceRestore);
            ASSERT_TRUE( bool(projectNode) );
            nodeName = projectNode->getScriptName_mt_safe();
            KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( projectNode->getKnobByName("keptFixed") );
            ASSERT_TRUE( bool(knob) );
            knob->setValue(1);
        }
        const QString name = QString::fromUtf8(python ? "KeptFixed.py" : "KeptFixed.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, format) );
        QFile file(savedPath);
        ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
        std::string text = file.readAll().toStdString();
        file.close();
        if (python) {
            // the option that the script sets, after the index (exportKnobValues())
            const std::size_t param = text.find("\"keptFixed\"");
            const std::size_t set = (param == std::string::npos) ? param : text.find("param.set(\"b\")", param);
            ASSERT_NE(std::string::npos, set) << text;
            text.replace( set, std::strlen("param.set(\"b\")"), "param.set(\"removedInV2\")" );
        } else {
            text = withSavedText(text, "keptFixed", "removedInV2");
        }
        ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        ASSERT_EQ( (qint64)text.size(), file.write( text.data(), (qint64)text.size() ) );
        file.close();
        const int restored = python ? 0 : 1;
        const int toldBefore = told(restored);
        ASSERT_TRUE( project->loadProject(dir, name) );
        const NodePtr loadedNode = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(loadedNode) );
        expectRestored(std::dynamic_pointer_cast<KnobChoice>( loadedNode->getKnobByName("keptFixed") ), restored);
        EXPECT_EQ( toldBefore + 1, told(restored) );
        if (!python) {
            // what the plug-in changes when it is told is recorded, as for the other actions at the end of the load:
            // it rebuilds its layer menus one option at a time (getClipPreferences, after the change), which sets
            // their values meanwhile, and the project is marked modified, as in
            // MenuRebuiltFromItsInputDuringTheLoadFindsTheSavedOption (the removal itself is not recorded: without
            // the notification, the project is up to date)
            EXPECT_FALSE( project->isSaveUpToDate() );
        }
    }
}

namespace {
// keptOnDemand (or keptEmpty) with Z kept, selected, after X, Y, W (expected, not asserted, so that every case is
// checked; a missing menu is a fatal failure: call it in ASSERT_NO_FATAL_FAILURE)
void
expectKeptOnDemandZ(const KnobChoicePtr& menu)
{
    ASSERT_TRUE( bool(menu) );
    EXPECT_EQ( 4, menu->getNumEntries() );
    if (menu->getNumEntries() == 4) {
        EXPECT_EQ( std::string("w"), menu->getEntry(2).id );
        EXPECT_EQ( std::string("z"), menu->getEntry(3).id );
    }
    EXPECT_EQ( 3, menu->getValue() );
    EXPECT_EQ( std::string("z"), menu->getActiveEntry().id );
    EXPECT_TRUE( menu->isActiveEntryPresentInEntries() );
}
} // anonymous namespace

// A preset (and the state before it, and the saved values over those of a script) loaded onto an instance whose
// plug-in has not set the options of a layer menu that keeps its missing option (keptOnDemand: the plug-in sets them
// only if they change, or while it keeps an option, as the Support library's Mask From Input menus; its options are
// still those of the describe, without its input): the load appends the missing saved option (Z), the plug-in is told,
// reads it in its getClipPreferences action and sets its options again, with Z, and the menu keeps it. The plug-in
// declares no clip preferences slave parameter (kOfxImageEffectPropClipPreferencesSlaveParam): the host calls that
// action all the same, before it removes an option that the plug-in didn't keep (openfx#619). Before the fix,
// the option was removed as soon as the preset was loaded, before the plug-in could set its options: the menu got the
// saved index (W). A plug-in that never sets its options loses it (keptFixed,
// MissingOptionOfAMenuThatKeepsItsOptionsIsRemovedAtTheLoadEnd).
TEST(OfxChoiceRestore, MissingOptionOfAPresetIsKeptIfThePluginSetsItsOptions)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    auto choiceOf = [](const NodePtr & node) {
        return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptOnDemand") ) : KnobChoicePtr();
    };
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.add( NatronTest::createNode(kNatronTestPluginGenerator) );
    NodePtr node = nodes.add( NatronTest::createNode(kNatronTestPluginChoiceRestore) );
    ASSERT_TRUE(node && generator);
    ASSERT_TRUE( node->connectInput(generator, 0) );
    KnobChoicePtr knob = choiceOf(node);
    ASSERT_TRUE( bool(knob) );
    ASSERT_TRUE( knob->appendsMissingOptionAtLoad() );
    ASSERT_EQ( 3, knob->getNumEntries() );
    ASSERT_EQ( std::string("z"), knob->getEntry(2).id );
    knob->setValue(2);
    // saved while the input has Z, at the index 2
    const NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::saveNode(node) );
    knob.reset();

    for (int which = 0; which < 3; ++which) {
        SCOPED_TRACE(which);
        // without its input: the options of the describe (X, Y, W), which the plug-in has not set
        NodePtr target = nodes.add( NatronTest::createNode(kNatronTestPluginChoiceRestore) );
        ASSERT_TRUE( bool(target) );
        KnobChoicePtr menu = choiceOf(target);
        ASSERT_TRUE( bool(menu) );
        ASSERT_TRUE( menu->hasFixedOptions() );
        ASSERT_EQ( std::string("w"), menu->getEntry(2).id );
        const int set = NatronTestPlugin::counter("ChoiceRestore.keptOnDemand.set");
        switch (which) {
        case 0:
            target->loadPreset(*loaded);
            break;
        case 1:
            target->loadStateBeforePreset(*loaded);
            break;
        default:
            target->loadSavedValuesOverScript(*loaded);
            break;
        }
        EXPECT_LT( set, NatronTestPlugin::counter("ChoiceRestore.keptOnDemand.set") );
        ASSERT_NO_FATAL_FAILURE( expectKeptOnDemandZ(menu) );
    }
}

// A layer menu that keeps its missing option (keptOnDemand), on a node that Natron doesn't render because the user
// disabled it: its Disable parameter, or a disabled Group that contains it. Natron doesn't run the getClipPreferences
// action of a disabled node (EffectInstance::getPreferredMetadata_public()), where the plug-in sets its options: the
// missing option that the load appended stays (Z, after X, Y, W), as when the input loses the layer, instead of the
// saved index (W) that the end of the load gave before. A project load (.ntp) and a preset; once the node is enabled,
// the plug-in computes its clip preferences, reads Z and keeps it, setting its options.
TEST(OfxChoiceRestore, MissingOptionOfADisabledNodeIsKept)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    auto choiceOf = [](const NodePtr & node) {
        return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptOnDemand") ) : KnobChoicePtr();
    };
    // enabled again (the node, or its Group, enabled): the plug-in sets its options, with Z
    auto expectKeptOnceEnabled = [&choiceOf](const NodePtr & node, const NodePtr & disabled) {
        const int set = NatronTestPlugin::counter("ChoiceRestore.keptOnDemand.set");
        disabled->setNodeDisabled(false);
        EXPECT_FALSE( node->isNodeDisabled() );
        EXPECT_LT( set, NatronTestPlugin::counter("ChoiceRestore.keptOnDemand.set") );
        const KnobChoicePtr menu = choiceOf(node);
        ASSERT_NO_FATAL_FAILURE( expectKeptOnDemandZ(menu) );
        EXPECT_FALSE( menu->hasFixedOptions() );
    };

    // a preset of a disabled node, loaded onto an enabled node that never set the options of the menu
    {
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(node) );
        ASSERT_TRUE( bool( choiceOf(node) ) );
        choiceOf(node)->setValue(2); // W, saved as Z below
        node->setNodeDisabled(true);
        const NodeSerializationPtr loaded = NatronTest::loadNode( withSavedText(NatronTest::saveNode(node), "keptOnDemand", "z") );
        NodePtr target = nodes.create(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(target) );
        ASSERT_TRUE( choiceOf(target)->hasFixedOptions() );
        target->loadPreset(*loaded);
        EXPECT_TRUE( target->isNodeDisabled() );
        ASSERT_NO_FATAL_FAILURE( expectKeptOnDemandZ( choiceOf(target) ) );
        expectKeptOnceEnabled(target, target);
    }

    // .ntp projects: the node disabled, and a node in a disabled Group
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (bool inGroup : { false, true }) {
        SCOPED_TRACE(inGroup ? "in a disabled Group" : "disabled");
        project->resetProject();
        std::string nodeName, disabledName;
        {
            NodeGroupPtr group;
            NodePtr disabled;
            if (inGroup) {
                disabled = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
                ASSERT_TRUE( bool(disabled) );
                group = std::dynamic_pointer_cast<NodeGroup>( disabled->getEffectInstance() );
                ASSERT_TRUE( bool(group) );
            }
            NodePtr projectNode = NatronTest::createNode(kNatronTestPluginChoiceRestore, group);
            ASSERT_TRUE( bool(projectNode) );
            nodeName = projectNode->getFullyQualifiedName();
            ASSERT_TRUE( bool( choiceOf(projectNode) ) );
            choiceOf(projectNode)->setValue(2);
            if (!disabled) {
                disabled = projectNode;
            }
            disabledName = disabled->getFullyQualifiedName();
            disabled->setNodeDisabled(true);
            EXPECT_FALSE( inGroup && projectNode->getDisabledKnob()->getValue() );
        }
        const QString name = QString::fromUtf8(inGroup ? "DisabledGroup.ntp" : "Disabled.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
        QFile file(savedPath);
        ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
        const std::string text = withSavedText(file.readAll().toStdString(), "keptOnDemand", "z");
        file.close();
        ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        ASSERT_EQ( (qint64)text.size(), file.write( text.data(), (qint64)text.size() ) );
        file.close();
        ASSERT_TRUE( project->loadProject(dir, name) );
        const NodePtr loadedNode = project->getNodeByFullySpecifiedName(nodeName);
        const NodePtr loadedDisabled = project->getNodeByFullySpecifiedName(disabledName);
        ASSERT_TRUE(loadedNode && loadedDisabled);
        EXPECT_TRUE( loadedNode->isNodeDisabled() );
        ASSERT_NO_FATAL_FAILURE( expectKeptOnDemandZ( choiceOf(loadedNode) ) );
        expectKeptOnceEnabled(loadedNode, loadedDisabled);
    }
}

// A node outside its lifetime at the frame where its metadata is computed (here, the frame at which its project was
// saved) is rendered at the frames of its lifetime with that metadata, which doesn't depend on the frame (nothing
// recomputes it when the timeline enters the lifetime): it gets its plug-in's clip preferences, where a layer menu
// sets its options and keeps the missing option that the load appended. Before, the metadata, computed without the
// plug-in, stayed the default inside the lifetime, and the menu kept the options of the describe.
TEST(OfxChoiceRestore, NodeOutsideItsLifetimeGetsItsClipPreferences)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    struct FrameScope
    {
        const TimeLinePtr timeline;
        const SequenceTime frame;
        ~FrameScope() { timeline->seekFrame(frame, false, NULL, eTimelineChangeReasonOtherSeek); }
    } const frameScope = { app->getTimeLine(), app->getTimeLine()->currentFrame() };
    std::string nodeName;
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(node) );
        nodeName = node->getFullyQualifiedName();
        KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptOnDemand") );
        ASSERT_TRUE( bool(menu) );
        menu->setValue(2); // W, saved as Z below
        const KnobBoolPtr enableLifetime =
            std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(kEnableLifeTimeNodeKnobName) );
        const KnobIntPtr lifetime = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName(kLifeTimeNodeKnobName) );
        ASSERT_TRUE(enableLifetime && lifetime);
        lifetime->setValues(10, 20, ViewSpec::all(), eValueChangedReasonUserEdited);
        enableLifetime->setValue(true);
    }
    app->getTimeLine()->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
    const QString name = QString::fromUtf8("Lifetime.ntp");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    const std::string text = withSavedText(NatronTest::readFile(savedPath).toStdString(), "keptOnDemand", "z");
    ASSERT_TRUE( NatronTest::writeFile( savedPath, QByteArray( text.data(), (int)text.size() ) ) );
    const int set = NatronTestPlugin::counter("ChoiceRestore.keptOnDemand.set");
    ASSERT_TRUE( project->loadProject(dir, name) );
    EXPECT_EQ( 1, app->getTimeLine()->currentFrame() );
    const NodePtr loadedNode = project->getNodeByFullySpecifiedName(nodeName);
    ASSERT_TRUE( bool(loadedNode) );
    EXPECT_TRUE( loadedNode->isNodeDisabled() ); // not rendered at frame 1
    EXPECT_FALSE( loadedNode->isNodeDisabledIgnoringLifetime() );
    const KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( loadedNode->getKnobByName("keptOnDemand") );
    EXPECT_LT( set, NatronTestPlugin::counter("ChoiceRestore.keptOnDemand.set") );
    ASSERT_NO_FATAL_FAILURE( expectKeptOnDemandZ(menu) );
    EXPECT_FALSE( menu->hasFixedOptions() );
}

// A menu that keeps its missing option and has no options in its describe (the Support library's menus of layers, such
// as CopyOFX's Layer Copy Layer, whose options come from the inputs), loaded while its saved option is missing, from a
// .ntp and from a Python project: the plug-in gets the option and its enum. Such a menu has no option IDs in its
// describe, which a load restored by its saved index (eOptionRestorationSavedIndex), without the option: the plug-in
// read the index of another option, or none, and the menu got its default; and the host appended no enum to a menu
// without options.
TEST(OfxChoiceRestore, MissingOptionOfAMenuDescribedWithoutOptionsIsGivenToThePlugin)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        project->resetProject();
        std::string nodeName;
        {
            NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
            ASSERT_TRUE( bool(node) );
            nodeName = node->getFullyQualifiedName();
            KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptEmpty") );
            ASSERT_TRUE( bool(menu) );
            ASSERT_EQ( 3, menu->getNumEntries() ); // X, Y, W, which the plug-in set (the describe has none)
            menu->setValue(2); // W, saved as Z below
        }
        const QString name = QString::fromUtf8(python ? "KeptEmpty.py" : "KeptEmpty.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, format) );
        std::string text = NatronTest::readFile(savedPath).toStdString();
        if (python) {
            // the option that the script sets, after the index (setMissingOptionFromScript())
            const std::size_t param = text.find("\"keptEmpty\"");
            const std::size_t set = (param == std::string::npos) ? param : text.find("param.set(\"w\")", param);
            ASSERT_NE(std::string::npos, set) << text;
            text.replace( set, std::strlen("param.set(\"w\")"), "param.set(\"z\")" );
        } else {
            text = withSavedText(text, "keptEmpty", "z");
        }
        ASSERT_TRUE( NatronTest::writeFile( savedPath, QByteArray( text.data(), (int)text.size() ) ) );
        // the plug-in reads the appended option by its enum (kOfxParamPropChoiceEnum), which the host appends too
        const int readZ = NatronTestPlugin::counter("ChoiceRestore.keptEmpty.read.z");
        ASSERT_TRUE( project->loadProject(dir, name) );
        EXPECT_LT( readZ, NatronTestPlugin::counter("ChoiceRestore.keptEmpty.read.z") );
        const NodePtr loadedNode = project->getNodeByFullySpecifiedName(nodeName);
        ASSERT_TRUE( bool(loadedNode) );
        const KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( loadedNode->getKnobByName("keptEmpty") );
        ASSERT_NO_FATAL_FAILURE( expectKeptOnDemandZ(menu) );
        EXPECT_FALSE( menu->hasFixedOptions() );
        // the value is the saved option: the project isn't modified
        EXPECT_TRUE( project->isSaveUpToDate() );
    }
}

// Regression test (#3019): the value of a menu whose options the plug-in builds from its input (a layer menu), set to
// an option that the menu has now (Z, index 2). A Python project wrote the option alone, which the menu doesn't have
// yet when the script sets it (before the inputs are connected): the menu kept its default index until its options
// came, where the .ntp file keeps the saved index (the A Channels of the Merge nodes of Natron-Tests' gnu.ntp, whose
// layers come from an image). The script now writes the index too, then the option; a PyPlug written by Export as
// PyPlug still writes the option alone.
TEST(OfxChoiceRestore, ValueOfMenuRebuiltFromItsInputIsWrittenWithItsIndex)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    std::string nodeName;
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        ASSERT_TRUE(node && generator);
        nodeName = node->getScriptName_mt_safe();
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = fromInputOf(node);
        ASSERT_TRUE( bool(knob) );
        ASSERT_FALSE( knob->hasFixedOptions() );
        knob->setValue(2);
        ASSERT_EQ( std::string("Z"), knob->getActiveEntry().id );
    }
    const QString name = QString::fromUtf8("ValueFromInput.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatPython) );
    const QByteArray script = NatronTest::readFile(dir + name);
    const int param = script.indexOf("getParam(\"fromInput\")");
    ASSERT_NE(-1, param) << script.constData();
    const int index = script.indexOf("param.setValue(2)", param);
    const int option = script.indexOf("param.set(\"Z\")", param);
    EXPECT_NE(-1, index) << script.constData();
    EXPECT_NE(-1, option) << script.constData();
    EXPECT_LT(index, option) << script.constData();
    {
        // a PyPlug (Export as PyPlug) is a template for other inputs, where the index would be another layer: the
        // option alone, as before
        QString pyPlug;
        project->exportGroupToPython( QString::fromUtf8("net.natron.test.LayerIndex"), QString::fromUtf8("LayerIndex"), QString(), QString(),
                                      QString::fromUtf8("Other"), 1, pyPlug );
        const int pyPlugParam = pyPlug.indexOf( QString::fromUtf8("getParam(\"fromInput\")") );
        ASSERT_NE(-1, pyPlugParam) << pyPlug.toStdString();
        const int pyPlugOption = pyPlug.indexOf(QString::fromUtf8("param.set(\"Z\")"), pyPlugParam);
        EXPECT_NE(-1, pyPlugOption) << pyPlug.toStdString();
        EXPECT_EQ( -1, pyPlug.mid(pyPlugParam, pyPlugOption - pyPlugParam).indexOf( QString::fromUtf8("param.setValue(") ) ) << pyPlug.toStdString();
    }

    ASSERT_TRUE( project->loadProject(dir, name) );
    KnobChoicePtr knob = fromInputOf( project->getNodeByName(nodeName) );
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 2, knob->getValue() );
    EXPECT_EQ( std::string("Z"), knob->getActiveEntry().id );
}

// A Python script that sets a menu whose options the plug-in builds from its input to an option that the menu doesn't
// have yet (Z), before it connects the input: with the option alone, as Natron 2.5 writes it and as a script written by
// hand may, and with an index that is an option of the describe (A, B) before the option. The menu, restored by its
// index while it has the options of the describe, keeps the option, which the options that the plug-in sets when the
// input is connected select, as after an .ntp load (KnobChoice::choiceRestorationId(), restoreSavedOption()); the
// option at the index is kept only by a menu whose options stay those of the describe (#3038).
TEST(OfxChoiceRestore, OptionOfMenuRebuiltFromItsInputIsKeptUntilItsOptionsCome)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    std::string nodeName;
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        ASSERT_TRUE(node && generator);
        nodeName = node->getScriptName_mt_safe();
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = fromInputOf(node);
        ASSERT_TRUE( bool(knob) );
        knob->setValue(2);
        ASSERT_EQ( std::string("Z"), knob->getActiveEntry().id );
    }
    const QString name = QString::fromUtf8("OptionFromInput.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatPython) );
    const QByteArray saved = NatronTest::readFile(dir + name);
    const int param = saved.indexOf("getParam(\"fromInput\")");
    ASSERT_NE(-1, param) << saved.constData();
    const QByteArray setIndex("param.setValue(2)\n");
    const int index = saved.indexOf(setIndex, param);
    ASSERT_NE(-1, index) << saved.constData();
    const int lineStart = saved.lastIndexOf('\n', index) + 1;

    for (const char* replacement : { "", "param.setValue(1)\n" }) {
        SCOPED_TRACE( *replacement ? "index 1, then the option" : "the option alone" );
        QByteArray script = saved;
        if (*replacement) {
            script.replace( index, setIndex.size(), QByteArray(replacement) );
        } else {
            script.remove( lineStart, index + setIndex.size() - lineStart );
        }
        ASSERT_TRUE( NatronTest::writeFile(dir + name, script) );
        ASSERT_TRUE( project->loadProject(dir, name) );
        KnobChoicePtr knob = fromInputOf( project->getNodeByName(nodeName) );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 2, knob->getValue() );
        EXPECT_EQ( std::string("Z"), knob->getActiveEntry().id );
    }
}

// Regression test: the keyframes of a menu without option IDs whose options the plug-in builds from its input. A project
// saves their indices among the options that the menu had then (X, Y, Z: Y at the frame 0, X at the frame 10), and
// loads them before it connects the inputs, among the options of the describe (Y, X), where those indices are other
// options. The keyframes keep their indices until the load has finished: the options that the plug-in sets when the
// input is connected are those of the save ("the host should only store the index", ofxParameter.rst, Choice
// parameters). Before the fix, they followed the options at their indices in the describe (X at the frame 0, Y at the
// frame 10). The same for a file without the option IDs of the keyframes (Natron 2.5) and for one with them. A
// keyframe whose saved index is not an option of the describe (Z, at the frame 20) keeps it too, without a warning;
// if the options that the plug-in sets don't have its saved option either (W), it gets the default when the load has
// finished, with a warning, as a removed option does. That warning says that W does not exist: the node's optional
// Extra input, which is not connected (as the A input of a Merge often is), is not one from which the options may come
// (#3152, as the Source input is in MenuRebuiltWithoutTheSelectedOptionGivesTheDefault).
TEST(OfxChoiceRestore, KeyframesOfMenuRebuiltFromItsInputDuringTheLoad)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    std::string nodeName;
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        ASSERT_TRUE(node && generator);
        nodeName = node->getScriptName_mt_safe();
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("fromInputReordered") );
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( 3, knob->getNumEntries() );
        knob->setValueAtTime(0., 1, ViewSpec::all(), 0); // Y
        knob->setValueAtTime(10., 0, ViewSpec::all(), 0); // X
        knob->setValueAtTime(20., 2, ViewSpec::all(), 0); // Z
    }
    const QString name = QString::fromUtf8("FromInputKeyframes.ntp");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray saved = NatronTest::readFile(dir + name);
    ASSERT_FALSE( saved.isEmpty() );
    const std::string older = NatronTest::withoutKeyframeIDs( saved.toStdString() );
    const std::size_t param = saved.toStdString().find("<Name>fromInputReordered</Name>");
    ASSERT_NE(std::string::npos, param);
    const std::string removed = saved.toStdString().substr(0, param) +
                                replaceFirst(saved.toStdString().substr(param), "<second>Z</second>", "<second>W</second>");

    struct Case
    {
        const char* name;
        std::string file;
        const char* atFrame20;
        int warnings;
    };
    const Case cases[] = {
        { "with the option IDs of the keyframes", saved.toStdString(), "Z", 0 },
        { "an older file, without them", older, "Z", 0 },
        { "an option that the plug-in doesn't set", removed, "W", 1 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        ASSERT_TRUE( NatronTest::writeFile( dir + name, QByteArray( c.file.c_str(), (int)c.file.size() ) ) );
        appPTR->clearErrorLog_mt_safe();
        ASSERT_TRUE( project->loadProject(dir, name) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("fromInputReordered") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 3, knob->getNumEntries() );
        EXPECT_EQ( 3, knob->getKeyFramesCount(ViewIdx(0), 0) );
        EXPECT_EQ( 1, knob->getValueAtTime(0.) );
        EXPECT_EQ( 0, knob->getValueAtTime(10.) );
        // Z, or the default (X) for W, which the keyframe keeps
        EXPECT_EQ( c.warnings ? 0 : 2, knob->getValueAtTime(20.) );
        // after the load, the keyframes have the IDs of their options
        const std::map<double, std::string> ids = { { 0., "Y" }, { 10., "X" }, { 20., c.atFrame20 } };
        ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
        EXPECT_EQ( ids, knob->getKeyframeOptionIDs()[0] );
        EXPECT_EQ( c.warnings, NatronTest::errorLogCount("of the keyframe at frame") );
        if (c.warnings) {
            ASSERT_EQ( 2, node->getNInputs() );
            ASSERT_TRUE( node->getEffectInstance()->isInputOptional(1) && !node->getEffectInstance()->isInputMask(1) && !node->getInput(1) );
            EXPECT_EQ( 1, NatronTest::errorLogCount("the option \"W\" of the keyframe at frame 20 does not exist") );
        }
    }
}

namespace {
// the saved option IDs of the keyframes of the param name of a loaded node
KnobChoice::KeyframeOptionIDs
savedKeyframeIDs(const NodeSerializationPtr& node,
                 const std::string& name)
{
    for (NodeSerialization::KnobValues::const_iterator it = node->getKnobsValues().begin(); it != node->getKnobsValues().end(); ++it) {
        const ChoiceExtraData* data = dynamic_cast<const ChoiceExtraData*>( (*it)->getExtraData() );
        if ( ( (*it)->getName() == name ) && data ) {
            return data->_keyframeChoiceStrings;
        }
    }

    return KnobChoice::KeyframeOptionIDs();
}

// the param name of node, with the keyframes c at the frame 1 and a at the frame 5 (withIDs: the options A, B, C of
// IDs a, b, c), or the options at the indices 2 and 0
KnobChoicePtr
keyframed(const NodePtr& node,
          const std::string& name)
{
    KnobChoicePtr knob = node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) ) : KnobChoicePtr();
    if (knob) {
        knob->setValueAtTime(1., 2, ViewSpec::all(), 0);
        knob->setValueAtTime(5., 0, ViewSpec::all(), 0);
    }

    return knob;
}
} // anonymous namespace

// A project saves the option ID of each keyframe of a Choice param ("KeyframeStrings") next to its index curve,
// which it keeps (the keyframe values stay option indices, as OFX's Choice params have them): a save and a load give
// the same keyframes, with step interpolation. Regression test: the option IDs have no class information (Boost's
// class_id, tracking_level and version attributes, which only the first object of a class has), so that the other
// params read the same when the element of one is removed from the text (as the tests make the projects of older
// versions). Before the fix, a project whose first option IDs were removed was read with the version of another
// class, which Boost 1.84 and later refuse ("class version").
TEST(OfxChoiceRestore, KeyframesRoundTrip)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    ASSERT_TRUE( bool( keyframed(node, "withIDs") ) );
    const std::string xml = NatronTest::saveNode(node);
    EXPECT_NE( std::string::npos, xml.find("<KeyframeStrings>") );
    const std::string start("<KeyframeStrings");
    for (std::size_t pos = xml.find(start); pos != std::string::npos; pos = xml.find(start, pos + 1)) {
        const std::size_t end = xml.find("</KeyframeStrings>", pos);
        ASSERT_NE(std::string::npos, end);
        const std::string element = xml.substr(pos, end - pos);
        EXPECT_EQ( std::string::npos, element.find("class_id") ) << element;
        EXPECT_EQ( std::string::npos, element.find("version=") ) << element;
    }
    NodeSerializationPtr loaded = NatronTest::loadNode(xml);
    const KnobChoice::KeyframeOptionIDs ids = savedKeyframeIDs(loaded, "withIDs");
    ASSERT_EQ( 1u, ids.size() );
    const std::map<double, std::string> expected = { { 1., "c" }, { 5., "a" } };
    EXPECT_EQ(expected, ids[0]);
    // the params that have no keyframes save none
    EXPECT_TRUE( savedKeyframeIDs(loaded, "noIDs").empty() );

    NodePtr restored = nodes.add( createNode(loaded) );
    KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("withIDs") ) : KnobChoicePtr();
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
    const std::pair<double, int> values[] = { { 0., 2 }, { 1., 2 }, { 3., 2 }, { 5., 0 }, { 10., 0 } };
    for (const std::pair<double, int>& v : values) {
        EXPECT_EQ( v.second, knob->getValueAtTime(v.first) ) << "frame " << v.first;
    }
}

// The keyframes of a Choice param get the options of their saved IDs, wherever they are now: the project was saved by
// a version of the plug-in whose options were C, A, B (the keyframes at the indices 0 and 1). A keyframe whose option
// the plug-in removed keeps its saved index, which is an option, as the static value does (#3151; the default, with a
// warning, if the index is not an option: KeyframeOfMenuWithFixedOptionsRestoresAsTheValue). A menu without option
// IDs keeps its saved indices, as its static value does ("the host should only store the index", ofxParameter.rst).
TEST(OfxChoiceRestore, KeyframesFollowTheirOptionIDs)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    KnobChoicePtr original = keyframed(node, "withIDs");
    ASSERT_TRUE( bool(original) && bool( keyframed(node, "noIDs") ) );
    const std::string label = original->getLabel();
    original.reset();
    const std::string xml = NatronTest::saveNode(node);

    struct Case
    {
        const char* name;
        std::string xml;
        int atFrame1, atFrame5;
        const char* warning;
    };
    // (after the name of withIDs, the first "a" is the saved ID of its keyframe at the frame 5)
    const std::size_t withIDs = xml.find("<Name>withIDs</Name>");
    ASSERT_NE(std::string::npos, withIDs);
    const std::string removed = xml.substr(0, withIDs) + replaceFirst(xml.substr(withIDs), "<second>a</second>", "<second>removedInV2</second>");
    const Case cases[] = {
        { "reordered options", xml, 2, 0, nullptr },
        { "removed option", removed, 2, 1, nullptr },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NodeSerializationPtr loaded = NatronTest::loadNode(c.xml);
        // the indices of the options C, A, B, and of a menu without IDs whose texts changed
        for (const char * name : { "withIDs", "noIDs" }) {
            KnobChoicePtr saved = savedChoice(loaded, name);
            ASSERT_TRUE( bool(saved) ) << name;
            saved->setValueAtTime(1., 0, ViewSpec::all(), 0);
            saved->setValueAtTime(5., 1, ViewSpec::all(), 0);
        }
        appPTR->clearErrorLog_mt_safe();
        NodePtr restored = nodes.add( createNode(loaded) );
        ASSERT_TRUE( bool(restored) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("withIDs") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( c.atFrame1, knob->getValueAtTime(1.) );
        EXPECT_EQ( c.atFrame5, knob->getValueAtTime(5.) );
        EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
        KnobChoicePtr noIDs = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("noIDs") );
        ASSERT_TRUE( bool(noIDs) );
        EXPECT_EQ( 0, noIDs->getValueAtTime(1.) );
        EXPECT_EQ( 1, noIDs->getValueAtTime(5.) );
        if (c.warning) {
            EXPECT_EQ( 1, NatronTest::errorLogCount("Warning: parameter \"" + label + "\" (withIDs): " + c.warning) );
        }
        EXPECT_EQ( c.warning ? 1 : 0, NatronTest::errorLogCount("of the keyframe at frame") );
    }
}

// Regression test (#3151): a keyframe of a menu with option IDs and fixed options whose saved option the plug-in
// removed is restored as the static value of that menu is (choiceRestoration(), #2486): it keeps a saved index that is
// an option, without a warning ("the host should only store the index", ofxParameter.rst), and gets the default, with a
// warning, if the index is not an option. A Python project writes it by that index, as Natron 2.5 writes the keyframes
// of a menu, and loads the same index. Before, the keyframe got the default,
// with a warning, also when its saved index was an option.
TEST(OfxChoiceRestore, KeyframeOfMenuWithFixedOptionsRestoresAsTheValue)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    // withIDs (options A, B, C, default A) with the keyframes c at the frame 1 and, at the frame 5, an option that the
    // plug-in removed
    std::string removed, label;
    {
        NodePtr node = createNode();
        KnobChoicePtr original = keyframed(node, "withIDs");
        ASSERT_TRUE( bool(original) );
        ASSERT_TRUE( original->hasFixedOptions() );
        ASSERT_EQ( KnobChoice::eOptionRestorationMatch, original->getOptionRestoration() );
        ASSERT_EQ( 0, original->getDefaultValue(0) );
        label = original->getLabel();
        original.reset();
        const std::string xml = NatronTest::saveNode(node);
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        // (after the name of withIDs, the first "a" is the saved ID of its keyframe at the frame 5)
        const std::size_t withIDs = xml.find("<Name>withIDs</Name>");
        ASSERT_NE(std::string::npos, withIDs);
        removed = xml.substr(0, withIDs) + replaceFirst(xml.substr(withIDs), "<second>a</second>", "<second>removedInV2</second>");
        ASSERT_NE(xml, removed);
    }
    // (the warnings say that the option is not available while an input is not connected: the Source input of the
    // node is not connected, and the options that the plug-in sets may still change, #3152)
    const std::string notAvailable = " is not available while an input is not connected, using the default \"A\".";
    const std::string keyframeWarning = "Warning: parameter \"" + label + "\" (withIDs): the option \"removedInV2\" of the keyframe at frame 5" +
                                        notAvailable;
    const std::string valueWarning = "Warning: parameter \"" + label + "\" (withIDs): the option \"removedInV2\"" + notAvailable;

    struct Case
    {
        const char* name;
        int saved; // the saved index of the removed option
        int restored;
        int warnings;
    };
    const Case cases[] = {
        { "saved index is an option", 1, 1, 0 },
        { "saved index is not an option", 5, 0, 1 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        // the static value of the same menu, saved with the same option and index
        appPTR->clearErrorLog_mt_safe();
        EXPECT_EQ( c.restored, restoredIndex("withIDs", c.saved, "removedInV2") );
        EXPECT_EQ( c.warnings, NatronTest::errorLogCount(valueWarning) );
        EXPECT_EQ( c.warnings, NatronTest::errorLogCount("using the default") );

        // the keyframe
        project->resetProject();
        NodeSerializationPtr loaded = NatronTest::loadNode(removed);
        KnobChoicePtr saved = savedChoice(loaded, "withIDs");
        ASSERT_TRUE( bool(saved) );
        saved->setValueAtTime(5., c.saved, ViewSpec::all(), 0);
        saved.reset();
        appPTR->clearErrorLog_mt_safe();
        std::string nodeName;
        {
            NodePtr restored = createNode(loaded);
            ASSERT_TRUE( bool(restored) );
            nodeName = restored->getScriptName_mt_safe();
            KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("withIDs") );
            ASSERT_TRUE( bool(knob) );
            EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
            EXPECT_EQ( 2, knob->getValueAtTime(1.) );
            EXPECT_EQ( c.restored, knob->getValueAtTime(5.) );
            // the keyframe keeps its option, which it gets if the plug-in adds it
            ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
            const std::map<double, std::string> ids = { { 1., "c" }, { 5., "removedInV2" } };
            EXPECT_EQ( ids, knob->getKeyframeOptionIDs()[0] );
        }
        EXPECT_EQ( c.warnings, NatronTest::errorLogCount(keyframeWarning) );
        EXPECT_EQ( c.warnings, NatronTest::errorLogCount("using the default") );

        // a Python project writes the keyframe by its index, as Natron 2.5 writes the keyframes of a menu, and loads
        // that index without a warning
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Removed.py"), &savedPath, eProjectFileFormatPython ) );
        const std::string script = NatronTest::readFile( dir + QString::fromUtf8("Removed.py") ).toStdString();
        const std::size_t withIDsLines = script.find("getParam(\"withIDs\")");
        ASSERT_NE(std::string::npos, withIDsLines) << script;
        const std::string written = "param.setValueAtTime(" + std::to_string(c.restored) + ", 5)";
        EXPECT_NE( std::string::npos, script.find(written, withIDsLines) ) << script;
        EXPECT_EQ( std::string::npos, script.find("removedInV2") ) << script;
        appPTR->clearErrorLog_mt_safe();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Removed.py") ) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 2, knob->getValueAtTime(1.) );
        EXPECT_EQ( c.restored, knob->getValueAtTime(5.) );
        EXPECT_EQ( 0, NatronTest::errorLogCount("using the default") );
    }
}

// A Python project writes the keyframes of a Choice param with option IDs and fixed options by their option IDs, as the
// .ntp saves them and as it writes the static value (param.set()), so that a newer version of the plug-in that
// reorders its options gives each keyframe its option. A script that sets a keyframe on an option that the plug-in
// removed gives no index: the keyframe gets the default and keeps its option, with a warning, as an .ntp keyframe whose
// saved index is not an option (KeyframeOfMenuWithFixedOptionsRestoresAsTheValue). A menu without option IDs is
// written by its indices. Before, the keyframes of withIDs were written by their indices.
TEST(OfxChoiceRestore, KeyframesRoundTripThroughPython)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    std::string nodeName, label;
    {
        NodePtr node = createNode();
        ASSERT_TRUE( bool(node) );
        nodeName = node->getScriptName_mt_safe();
        KnobChoicePtr withIDs = keyframed(node, "withIDs");
        ASSERT_TRUE( bool(withIDs) && bool( keyframed(node, "noIDs") ) );
        label = withIDs->getLabel();
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Keys.py"), &savedPath, eProjectFileFormatPython ) );
    const std::string script = NatronTest::readFile( dir + QString::fromUtf8("Keys.py") ).toStdString();
    const std::size_t withIDsLines = script.find("getParam(\"withIDs\")");
    const std::size_t noIDsLines = script.find("getParam(\"noIDs\")");
    ASSERT_NE(std::string::npos, withIDsLines) << script;
    ASSERT_NE(std::string::npos, noIDsLines) << script;
    EXPECT_NE( std::string::npos, script.find("param.setValueAtTime(\"c\", 1)", withIDsLines) ) << script;
    EXPECT_NE( std::string::npos, script.find("param.setValueAtTime(\"a\", 5)", withIDsLines) ) << script;
    EXPECT_NE( std::string::npos, script.find("param.setValueAtTime(2, 1)", noIDsLines) ) << script;
    // the project of a version of the plug-in that had an option that this one removed
    std::string removed = script;
    const std::size_t key = removed.find("param.setValueAtTime(\"c\", 1)", withIDsLines);
    ASSERT_NE(std::string::npos, key);
    removed.replace(key, std::strlen("param.setValueAtTime(\"c\""), "param.setValueAtTime(\"removedInV2\"");
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("Removed.py"), QByteArray::fromStdString(removed) ) );
    // the keyframes on each other's options: each one gets its option by ID, not the index of the other one
    std::string swapped = script;
    swapped.replace(swapped.find("param.setValueAtTime(\"c\", 1)", withIDsLines), std::strlen("param.setValueAtTime(\"c\", 1)"), "param.setValueAtTime(\"a\", 1)");
    swapped.replace(swapped.find("param.setValueAtTime(\"a\", 5)", withIDsLines), std::strlen("param.setValueAtTime(\"a\", 5)"), "param.setValueAtTime(\"c\", 5)");
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("Swapped.py"), QByteArray::fromStdString(swapped) ) );

    struct Case
    {
        const char* fileName;
        int atFrame1;
        const char* idAtFrame1;
        int atFrame5;
        const char* idAtFrame5;
        int warnings;
    };
    const Case cases[] = {
        { "Keys.py", 2, "c", 0, "a", 0 },
        { "Removed.py", 0, "removedInV2", 0, "a", 1 },
        { "Swapped.py", 0, "a", 2, "c", 0 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.fileName);
        appPTR->clearErrorLog_mt_safe();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(c.fileName) ) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
        EXPECT_EQ( c.atFrame1, knob->getValueAtTime(1.) );
        EXPECT_EQ( c.atFrame5, knob->getValueAtTime(5.) );
        const KnobChoice::KeyframeOptionIDs ids = knob->getKeyframeOptionIDs();
        ASSERT_EQ( 1u, ids.size() );
        const std::map<double, std::string> expected = { { 1., c.idAtFrame1 }, { 5., c.idAtFrame5 } };
        EXPECT_EQ(expected, ids[0]);
        // (the node has no input: the option may come with it, the warning says so when the script has ended, as for
        // the .ntp, #3152)
        EXPECT_EQ( c.warnings, NatronTest::errorLogCount("Warning: parameter \"" + label + "\" (withIDs): the option \"removedInV2\" of the keyframe at frame 1 is not available while an input is not connected, using the default \"A\"") );
        EXPECT_EQ( 0, NatronTest::errorLogCount("does not exist") );
        KnobChoicePtr noIDs = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("noIDs") );
        ASSERT_TRUE( bool(noIDs) );
        EXPECT_EQ( 2, noIDs->getValueAtTime(1.) );
        EXPECT_EQ( 0, noIDs->getValueAtTime(5.) );
    }
}

// A Python project whose script sets the value of a menu with option IDs and fixed options to an option that the
// plug-in removed (a script written by hand, or by a version of Natron that wrote it): the value keeps its index if it
// is an option, without a warning, as an .ntp load keeps it (KeyframeOfMenuWithFixedOptionsRestoresAsTheValue); an
// index that is not an option gets the default, with one warning when the load has finished, as in an .ntp load.
// (ChoiceParam.setValueAtTime() warns for a keyframe because it replaces it by the default: a script gives no index.)
TEST(OfxChoiceRestore, PythonValueOfARemovedOptionKeepsAnIndexThatIsAnOption)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    std::string nodeName, label;
    {
        NodePtr node = createNode();
        ASSERT_TRUE( bool(node) );
        nodeName = node->getScriptName_mt_safe();
        KnobChoicePtr withIDs = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
        ASSERT_TRUE( bool(withIDs) );
        ASSERT_EQ( 0, withIDs->getDefaultValue(0) );
        withIDs->setValue(2); // (not the default, so that the script sets it)
        label = withIDs->getLabel();
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Value.py"), &savedPath, eProjectFileFormatPython ) );
    const std::string script = NatronTest::readFile( dir + QString::fromUtf8("Value.py") ).toStdString();
    const std::string set("param.set(\"c\")");
    const std::size_t at = script.find( set, script.find("getParam(\"withIDs\")") );
    ASSERT_NE(std::string::npos, at) << script;

    // the indentation of the line
    const std::size_t lineStart = script.rfind('\n', at) + 1;
    const std::string indent = script.substr(lineStart, at - lineStart);

    struct Case
    {
        const char* fileName;
        const char* index; // the index that the script sets first, if any
        int value;
        const char* warning;
    };
    const Case cases[] = {
        { "Removed.py", nullptr, 0, nullptr }, // (the default)
        { "RemovedAtAnIndex.py", "1", 1, nullptr }, // (not the default: kept, not replaced)
        { "RemovedAtAnIndexBeyond.py", "5", 0, "is not available while an input is not connected, using the default \"A\"." },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.fileName);
        std::string edited = script;
        edited.replace( at, set.size(), (c.index ? "param.setValue(" + std::string(c.index) + ")\n" + indent : std::string()) + "param.set(\"removedInV2\")" );
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8(c.fileName), QByteArray::fromStdString(edited) ) );
        appPTR->clearErrorLog_mt_safe();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(c.fileName) ) );
        NodePtr node = project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( c.value, knob->getValue() );
        EXPECT_EQ( std::string("removedInV2"), knob->getActiveEntry().id );
        if (c.warning) {
            EXPECT_EQ( 1, NatronTest::errorLogCount("Warning: parameter \"" + label + "\" (withIDs): the option \"removedInV2\" " + c.warning) );
        }
        EXPECT_EQ( c.warning ? 1 : 0, NatronTest::errorLogCount("using the default") );
    }
}

// Guard (#3151): the layer menu of LayerMenuLoadedWithoutItsInputKeepsTheSavedIndex, set to Z with its input, saved as
// a Python project. The script writes the index, then the option (ValueOfMenuRebuiltFromItsInputIsWrittenWithItsIndex),
// and sets them before it connects the input: the menu has the options of its describe (X, Y, W) then, which it has
// fixed, and Z is missing. The value keeps the index, without a warning, as an .ntp load keeps it, and gets Z when the
// script connects the input. (A warning there would be false: Z comes with the input.)
TEST(OfxChoiceRestore, PythonProjectOfLayerMenuGivesNoWarningBeforeItsInput)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    std::string nodeName;
    {
        NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        ASSERT_TRUE(node && generator);
        nodeName = node->getScriptName_mt_safe();
        ASSERT_TRUE( node->connectInput(generator, 0) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
        ASSERT_TRUE( bool(knob) );
        knob->setValue(2);
        ASSERT_EQ( std::string("z"), knob->getActiveEntry().id );
    }
    const QString name = QString::fromUtf8("Layers.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatPython) );
    const std::string script = NatronTest::readFile(dir + name).toStdString();
    const std::size_t param = script.find("getParam(\"layers\")");
    ASSERT_NE(std::string::npos, param) << script;
    EXPECT_NE( std::string::npos, script.find("param.set(\"z\")", param) ) << script;

    appPTR->clearErrorLog_mt_safe();
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr node = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(node) );
    ASSERT_TRUE( node->getInput(0) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 0, NatronTest::errorLogCount("does not exist") );
    EXPECT_EQ( 2, knob->getValue() );
    EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
    EXPECT_TRUE( knob->isActiveEntryPresentInEntries() );
}

// Regression test: the layer menu of LayerMenuLoadedWithoutItsInputKeepsTheSavedIndex, its value or a keyframe on Z,
// loaded without its input (the options of its describe, X, Y, W, which it has fixed, and Z missing), then saved as a
// Python project. The script writes the value by its index and its option Z, which the menu keeps: once the input is
// connected, the value is on Z, as from the .ntp file. Before, the script wrote the option at the index of Z in the
// describe (W), and the menu kept W after the input was connected. The keyframe is written by its index, which the
// script sets while the input is not connected: it keeps that index when the input's options come (ChoiceParam,
// KnobChoice::keepKeyframeIndex()), as in Natron 2.5, so it is on Z too; it got the default (Y) before, the options
// of the input lacking W, the option at the index when the script ran.
TEST(OfxChoiceRestore, PythonProjectOfLayerMenuSavedWithoutItsInputKeepsTheOption)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    // the nodes with their input, their menu on Z: the value, or a keyframe at the frame 1
    std::string xml[2];
    {
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        ASSERT_TRUE( bool(generator) );
        for (int animated = 0; animated < 2; ++animated) {
            NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
            ASSERT_TRUE( bool(node) );
            ASSERT_TRUE( node->connectInput(generator, 0) );
            KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
            ASSERT_TRUE( bool(knob) );
            ASSERT_EQ( std::string("z"), knob->getEntry(2).id );
            if (animated) {
                knob->setValueAtTime(1., 2, ViewSpec::all(), 0);
            } else {
                knob->setValue(2);
            }
            xml[animated] = NatronTest::saveNode(node);
        }
    }
    project->resetProject();
    // the same nodes loaded without their input, saved as a Python project
    std::string nodeNames[2];
    for (int animated = 0; animated < 2; ++animated) {
        NodePtr restored = createNode( NatronTest::loadNode(xml[animated]) );
        ASSERT_TRUE( bool(restored) );
        ASSERT_FALSE( restored->getInput(0) );
        nodeNames[animated] = restored->getScriptName_mt_safe();
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("layers") );
        ASSERT_TRUE( bool(knob) );
        ASSERT_EQ( std::string("w"), knob->getEntry(2).id );
        ASSERT_EQ( 2, knob->getValueAtTime(1.) );
    }
    ASSERT_NE(nodeNames[0], nodeNames[1]);
    const QString name = QString::fromUtf8("LayersWithoutInput.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatPython) );
    const std::string script = NatronTest::readFile(dir + name).toStdString();
    EXPECT_EQ( std::string::npos, script.find("\"w\"") ) << script;

    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    for (int animated = 0; animated < 2; ++animated) {
        SCOPED_TRACE(animated ? "keyframe" : "value");
        NodePtr node = project->getNodeByName(nodeNames[animated]);
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("layers") );
        ASSERT_TRUE( bool(knob) );
        ASSERT_TRUE( node->connectInput(generator, 0) );
        EXPECT_EQ( 2, knob->getValueAtTime(1.) );
        EXPECT_EQ( std::string("z"), knob->getEntry( knob->getValueAtTime(1.) ).id );
        if (!animated) {
            EXPECT_EQ( std::string("z"), knob->getActiveEntry().id );
        } else {
            // the index is no longer kept: the keyframe follows Z, the default while the input is gone (#2624), Z
            // again when it comes back (a kept index would stay at 2, W without the input)
            node->disconnectInput(0);
            EXPECT_EQ( 1, knob->getValueAtTime(1.) );
            ASSERT_TRUE( node->connectInput(generator, 0) );
            EXPECT_EQ( 2, knob->getValueAtTime(1.) );
        }
    }
}

// Keyframes copied from a Choice param in the Curve Editor or the Dope Sheet and pasted at other times onto another one
// (CurveWidget::pasteKeyFramesFromClipBoardToSelectedCurve(), DSPasteKeysCommand): the clipboard has the option of each
// keyframe (copyKeyframeOptions()), the paste sets the keyframes with their indices, then gives them their options
// (pasteKeyframeOptions()), as Paste Animation does. Each keyframe gets its option where the other menu has it (another
// order), keeps the option that the copied param kept while it was missing, and keeps its index if the menu doesn't
// have its option. Before, the editors pasted the indices only: the keyframes got the options at those indices.
TEST(OfxChoiceRestore, PastedKeysKeepTheirOptions)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr from = AppManager::createKnob<KnobChoice>(node->getEffectInstance().get(), std::string("copyFrom"), 1);
    KnobChoicePtr to = AppManager::createKnob<KnobChoice>(node->getEffectInstance().get(), std::string("pasteTo"), 1);
    const std::vector<ChoiceOption> entries = {
        ChoiceOption("a"), ChoiceOption("b"), ChoiceOption("c"), ChoiceOption("d"), ChoiceOption("e")
    };
    from->populateChoices(entries);
    from->setValueAtTime(0., 0, ViewSpec::all(), 0); // a
    from->setValueAtTime(5., 3, ViewSpec::all(), 0); // d, missing below
    from->setValueAtTime(10., 1, ViewSpec::all(), 0); // b
    from->setValueAtTime(15., 2, ViewSpec::all(), 0); // c
    from->setValueAtTime(20., 4, ViewSpec::all(), 0); // e, which the other menu doesn't have
    from->populateChoices( { entries[0], entries[1], entries[2], entries[4] } ); // d is kept by the keyframe at 5
    ASSERT_EQ( 0, from->getValueAtTime(5.) ); // (it has the default meanwhile, a)
    ASSERT_EQ( 3, from->getValueAtTime(20.) ); // e moved to the index 3: the keyframe follows it
    to->populateChoices( { ChoiceOption("c"), ChoiceOption("a"), ChoiceOption("b") } );

    // copy, then paste 100 frames later
    const KnobChoice::KeyframeOptions copied = from->copyKeyframeOptions(0);
    ASSERT_EQ( 5u, copied.size() );
    EXPECT_TRUE( copied.at(5.).missing );
    EXPECT_EQ( std::string("d"), copied.at(5.).id );
    EXPECT_FALSE( copied.at(10.).missing );
    const KeyFrameSet keys = from->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe();
    KnobChoice::KeyframeOptions pasted;
    for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        KeyFrame k(*it);
        k.setTime(it->getTime() + 100.);
        ASSERT_TRUE( to->setKeyFrame(k, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited) );
        pasted[k.getTime()] = copied.at( it->getTime() );
    }
    to->pasteKeyframeOptions(pasted, 0);
    EXPECT_EQ( 1, to->getValueAtTime(100.) ); // a
    EXPECT_EQ( 2, to->getValueAtTime(110.) ); // b
    EXPECT_EQ( 0, to->getValueAtTime(115.) ); // c
    EXPECT_EQ( 3, to->getValueAtTime(120.) ); // e: no such option, the index
    const std::map<double, std::string> ids = { { 100., "a" }, { 105., "d" }, { 110., "b" }, { 115., "c" }, { 120., "" } };
    ASSERT_EQ( 1u, to->getKeyframeOptionIDs().size() );
    EXPECT_EQ( ids, to->getKeyframeOptionIDs()[0] );
    // the kept option comes with the options
    to->populateChoices( { ChoiceOption("d"), ChoiceOption("c"), ChoiceOption("a"), ChoiceOption("b") } );
    EXPECT_EQ( 0, to->getValueAtTime(105.) ); // d
    EXPECT_EQ( 2, to->getValueAtTime(100.) ); // a

    // a StrChoice param: a kept option that it doesn't have gives the default (OfxStrChoiceInstance::copyFrom() too)
    KnobChoicePtr str = AppManager::createKnob<KnobChoice>(node->getEffectInstance().get(), std::string("pasteToStr"), 1);
    str->setOptionRestoration(KnobChoice::eOptionRestorationExactIDOrDefault);
    str->populateChoices( { ChoiceOption("b"), ChoiceOption("a") } );
    str->setDefaultValue(1);
    KnobChoice::KeyframeOptions one;
    KeyFrame k(0., 3.); // the index of d in from
    ASSERT_TRUE( str->setKeyFrame(k, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited) );
    one[0.] = copied.at(5.);
    str->pasteKeyframeOptions(one, 0);
    EXPECT_EQ( 1, str->getValueAtTime(0.) ); // the default, a
    EXPECT_EQ( std::string("d"), str->getKeyframeOptionIDs()[0].at(0.) );
    str->populateChoices( { ChoiceOption("b"), ChoiceOption("a"), ChoiceOption("d") } );
    EXPECT_EQ( 2, str->getValueAtTime(0.) );
}

// Paste Animation from a Choice param onto another one whose option IDs differ (PasteUndoCommand: copyKeyframeOptions(),
// cloneCurve(), then pasteKeyframeOptions()). The keyframes get the options of the copied keyframes that
// the param has, wherever they are in its menu, and the options that the copied param keeps while they are missing.
// The others keep their indices, also after a save and a load, without a warning: before the fix, the param kept the
// IDs of the other menu as missing options, so that the load gave those keyframes the default.
TEST(OfxChoiceRestore, PastedKeyframesOfAnotherMenu)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr node = NatronTest::createNode(kNatronTestPluginChoiceRestore);
    ASSERT_TRUE( bool(node) );
    const std::string nodeName = node->getScriptName_mt_safe();
    const auto paste = [](const KnobChoicePtr & from, const KnobChoicePtr & to) {
        const CurvePtr curve = from->getCurve(ViewIdx(0), 0);
        ASSERT_TRUE( bool(curve) );
        const KnobChoice::KeyframeOptions options = from->copyKeyframeOptions(0);
        to->cloneCurve(ViewSpec::all(), 0, *curve);
        to->pasteKeyframeOptions(options, 0);
    };

    // options with the same IDs, in another order; a kept option that the param doesn't have stays kept
    {
        // (on another node, which the project doesn't save)
        NatronTest::NodeScope nodes;
        NodePtr other = nodes.create(kNatronTestPluginChoiceRestore);
        ASSERT_TRUE( bool(other) );
        KnobChoicePtr from = AppManager::createKnob<KnobChoice>(other->getEffectInstance().get(), std::string("pasteFrom"), 1);
        KnobChoicePtr to = AppManager::createKnob<KnobChoice>(other->getEffectInstance().get(), std::string("pasteTo"), 1);
        ASSERT_EQ(KnobChoice::eOptionRestorationMatch, to->getOptionRestoration());
        std::vector<ChoiceOption> entries = { ChoiceOption("a"), ChoiceOption("b"), ChoiceOption("c"), ChoiceOption("d") };
        from->populateChoices(entries);
        from->setValueAtTime(0., 0, ViewSpec::all(), 0); // a
        from->setValueAtTime(5., 3, ViewSpec::all(), 0); // d
        from->setValueAtTime(10., 1, ViewSpec::all(), 0); // b
        from->populateChoices( std::vector<ChoiceOption>( entries.begin(), entries.begin() + 3 ) ); // d is kept
        to->populateChoices( { ChoiceOption("c"), ChoiceOption("a"), ChoiceOption("b") } );
        paste(from, to);
        EXPECT_EQ( 1, to->getValueAtTime(0.) );
        EXPECT_EQ( 2, to->getValueAtTime(10.) );
        const std::map<double, std::string> ids = { { 0., "a" }, { 5., "d" }, { 10., "b" } };
        ASSERT_EQ( 1u, to->getKeyframeOptionIDs().size() );
        EXPECT_EQ( ids, to->getKeyframeOptionIDs()[0] );
        to->populateChoices( { ChoiceOption("c"), ChoiceOption("a"), ChoiceOption("b"), ChoiceOption("d") } );
        EXPECT_EQ( 3, to->getValueAtTime(5.) );
    }

    // options with other IDs (Y, X onto a, b, c): the indices, which the project saves with the IDs of this menu
    KnobChoicePtr from = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("fromInputReordered") );
    KnobChoicePtr to = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
    ASSERT_TRUE( from && to );
    from->setValueAtTime(0., 0, ViewSpec::all(), 0); // Y
    from->setValueAtTime(10., 1, ViewSpec::all(), 0); // X
    paste(from, to);
    const std::map<double, std::string> ids = { { 0., "a" }, { 10., "b" } };
    ASSERT_EQ( 1u, to->getKeyframeOptionIDs().size() );
    EXPECT_EQ( ids, to->getKeyframeOptionIDs()[0] );
    from.reset();
    to.reset();
    node.reset();
    const QString name = QString::fromUtf8("PastedKeyframes.ntp");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    appPTR->clearErrorLog_mt_safe();
    ASSERT_TRUE( project->loadProject(dir, name) );
    node = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr loaded = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") );
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 2, loaded->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( 0, loaded->getValueAtTime(0.) );
    EXPECT_EQ( 1, loaded->getValueAtTime(10.) );
    EXPECT_EQ( 0, NatronTest::errorLogCount("of the keyframe at frame") );
}

// The keyframes pasted onto a menu that has their options in another order get their options after the curve
// (pasteKeyframeOptions(), which Paste Animation and the Curve Editor and Dope Sheet pastes call): that is an edit, not a
// restoration. The plug-in gets a change with the final options, also when the paste sets the curve in the same bracket
// (Paste Animation: before the fix, the options' silent change replaced the curve's, so the plug-in, the callbacks and
// the expressions got none) or each keyframe in its own (the editors: before, the plug-in got only the copied indices),
// and the menu shows the option at the current frame (before, the option at the copied index).
TEST(OfxChoiceRestore, PastedKeyframeOptionsChangeTheParam)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceRestore) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceRestore);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginChoiceRestore);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr to = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("withIDs") ); // a, b, c
    ASSERT_TRUE( bool(to) );
    KnobChoicePtr from = AppManager::createKnob<KnobChoice>(node->getEffectInstance().get(), std::string("pasteFrom"), 1);
    from->populateChoices( { ChoiceOption("c"), ChoiceOption("a"), ChoiceOption("b") } );
    const double now = to->getCurrentTime();
    from->setValueAtTime(now, 0, ViewSpec::all(), 0); // c
    from->setValueAtTime(now + 10., 1, ViewSpec::all(), 0); // a
    from->setValueAtTime(now + 20., 2, ViewSpec::all(), 0); // b
    const KnobChoice::KeyframeOptions options = from->copyKeyframeOptions(0);
    const CurvePtr curve = from->getCurve(ViewIdx(0), 0);
    ASSERT_TRUE( bool(curve) );
    const std::string sawC("ChoiceRestore.instanceChanged.withIDs.2");
    const auto changes = []() { // the instanceChanged actions of withIDs, whatever the value read
        return NatronTestPlugin::counter("ChoiceRestore.instanceChanged.withIDs.0") +
               NatronTestPlugin::counter("ChoiceRestore.instanceChanged.withIDs.1") +
               NatronTestPlugin::counter("ChoiceRestore.instanceChanged.withIDs.2");
    };
    const auto check = [&](const char* paste) {
        EXPECT_EQ( 2, to->getValueAtTime(now) ) << paste; // c
        EXPECT_EQ( 0, to->getValueAtTime(now + 10.) ) << paste; // a
        EXPECT_EQ( 1, to->getValueAtTime(now + 20.) ) << paste; // b
        EXPECT_EQ( std::string("c"), to->getActiveEntry().id ) << paste;
    };

    // Paste Animation, as PasteUndoCommand::copyFrom(): the curve and the options in one bracket, inside one
    // KnobDimensionsChange_RAII, which makes the curve's change and the options' change one change
    int before = NatronTestPlugin::counter(sawC);
    int changesBefore = changes();
    {
        KnobDimensionsChange_RAII change(to);
        to->beginChanges();
        to->cloneCurve(ViewIdx(0), 0, *curve);
        to->pasteKeyframeOptions(options, 0);
        to->endChanges();
    }
    check("Paste Animation");
    EXPECT_EQ( before + 1, NatronTestPlugin::counter(sawC) ); // the plug-in saw c at the current frame
    EXPECT_EQ( changesBefore + 1, changes() ); // in one change

    // the editors: each keyframe, then the options
    to->removeAnimation(ViewSpec::all(), 0);
    const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
    for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        ASSERT_TRUE( to->setKeyFrame(*it, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited) );
    }
    ASSERT_EQ( 0, to->getValueAtTime(now) ); // the copied index: a
    before = NatronTestPlugin::counter(sawC);
    changesBefore = changes();
    to->pasteKeyframeOptions(options, 0);
    check("editors");
    EXPECT_EQ( before + 1, NatronTestPlugin::counter(sawC) );
    EXPECT_EQ( changesBefore + 1, changes() );
}
