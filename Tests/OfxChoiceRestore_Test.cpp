/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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
#include <sstream>
#include <string>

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

// the node saved as in a project (XML)
std::string
saveNode(const NodePtr& node)
{
    std::stringstream ss;
    {
        NodeSerialization s(node);
        boost::archive::xml_oarchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Node", s);
    }

    return ss.str();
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

NodeSerializationPtr
loadNode(const std::string& xml)
{
    std::stringstream ss(xml);
    NodeSerializationPtr loaded = std::make_shared<NodeSerialization>();
    {
        boost::archive::xml_iarchive iArchive(ss);
        iArchive >> boost::serialization::make_nvp("Node", *loaded);
    }

    return loaded;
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
    NodeSerializationPtr loaded = loadNode( withSavedText(saveNode(node), name, savedText) );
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
        loaded = loadNode( withSavedText(withSavedText(saveNode(node), "withIDs", "16-bit"), "dynamic", "16-bit") );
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

namespace {
KnobChoicePtr
fromInputOf(const NodePtr& node)
{
    return node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("fromInput") ) : KnobChoicePtr();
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
