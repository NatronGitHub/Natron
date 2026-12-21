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

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginChoiceRestore "net.natron.test.ChoiceRestore"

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
        NodePtr restored = nodes.add( createNode(loaded) );
        KnobChoicePtr knob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName(c.name) ) : KnobChoicePtr();
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( c.restored, knob->getValue() );
        EXPECT_EQ( std::string(c.savedText), knob->getActiveEntry().id );
        EXPECT_FALSE( knob->isActiveEntryPresentInEntries() );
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
// Natron-Tests' Spaceship project) keeps the saved index when the .ntp loads. A Python project wrote the stale text,
// which ChoiceParam.set() doesn't find, so the .py loaded another option (#2159): a menu with fixed options is now
// written by the option at the saved index, and .ntp -> .py -> .ntp keeps it. A menu built by the instance (layer
// menus, Shuffle) keeps writing the saved option, which is found again once its inputs are there (#2013).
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
    // the fixed menu by the option at the saved index, the menu built by the instance by its saved option
    EXPECT_NE( std::string::npos, script.find("param.set(\"b\")") ) << script;
    EXPECT_NE( std::string::npos, script.find("param.set(\"16-bit\")") ) << script;
    const std::size_t noIDsLines = script.find("getParam(\"noIDs\")");
    ASSERT_NE(std::string::npos, noIDsLines) << script;
    EXPECT_EQ( script.find("param.setValue(2)", noIDsLines), script.find("param.set", noIDsLines) ) << script;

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
        EXPECT_EQ( std::string("b"), knob->getActiveEntry().id );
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
// for the keyframes: a keyframe of Z gets the default while Z is missing, and Z again when it comes back, as does a
// keyframe in a project that the plug-in loads without the input.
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

    // the node loaded without its input: the keyframe of Z gets the default too, and Z when the input is connected
    // (a guard: the load already did so before the fix). Z is not said not to exist (#3152): it may come with the input,
    // which is not connected.
    NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::saveNode(node) );
    appPTR->clearErrorLog_mt_safe();
    NodePtr restored = nodes.add( createNode(loaded) );
    KnobChoicePtr restoredKnob = restored ? std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("layers") ) : KnobChoicePtr();
    ASSERT_TRUE( bool(restoredKnob) );
    ASSERT_FALSE( restored->getInput(0) );
    EXPECT_EQ( 0, NatronTest::errorLogCount("does not exist") );
    EXPECT_EQ( 1, NatronTest::errorLogCount("the option \"z\" of the keyframe at frame 1 is not available while an input is not connected, using the default") );
    EXPECT_EQ( 1, restoredKnob->getValueAtTime(1.) );
    EXPECT_EQ( 0, restoredKnob->getValueAtTime(5.) );
    ASSERT_TRUE( restored->connectInput(generator, 0) );
    EXPECT_EQ( 2, restoredKnob->getValueAtTime(1.) );
    EXPECT_EQ( 0, restoredKnob->getValueAtTime(5.) );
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
// the plug-in removed gets the default, with a warning in the log. A menu without option IDs keeps its saved indices,
// as its static value does ("the host should only store the index", ofxParameter.rst).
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
        // (the restored node has no input: the option may come with it, #3152)
        { "removed option", removed, 2, 0, "the option \"removedInV2\" of the keyframe at frame 5 is not available while an input is not connected, using the default \"A\"" },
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

// A Python project writes the keyframes of a Choice param with option IDs and fixed options by their option IDs, as the
// .ntp saves them and as it writes the static value (param.set()), so that a newer version of the plug-in that
// reorders its options gives each keyframe its option. A keyframe whose option the plug-in removed gets the default and
// keeps its option, with the warning of the .ntp (KeyframesFollowTheirOptionIDs) when the script has ended, which says
// that the option is not available while an input is not connected, as the node has no input (#3152). Before, the
// warning came when the script set the keyframe, and said that the option does not exist. A menu without option IDs is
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
