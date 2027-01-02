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

// Upgrading a node to the latest major version of its plug-in (#3219, Engine/NodeUpgrade.h): the new node takes the
// place of the old one (name, label, position, inputs, outputs), gets the values, animation, expressions and links
// of the parameters that both versions have, the links and expressions of other nodes that read the old node read the
// new one, and the report lists the parameters that were not carried over, the new ones, the defaults that changed,
// and the links, expressions and inputs that could not be restored; what can't be upgraded is left as it is, with the
// reason. The test plug-in net.natron.test.Majors (Tests/OfxTestPlugin/NatronTestPluginMajors.cpp) has majors 1 and 2,
// which differ as two majors of a plug-in may.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <list>
#include <memory>
#include <string>
#include <vector>

#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxImageEffect.h> // kOfxImageEffectFileParamName

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeUpgrade.h"
#include "Engine/Project.h"
#include "Engine/ProjectLoadReport.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// A node of pluginID, major (-1: the latest), named name, in group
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
    // Tracker 1 is not offered for new nodes, but projects have it
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    NodePtr node = appPTR->getTopLevelInstance()->createNode(args);
    if (node) {
        node->setScriptName(name);
        node->setLabel(name);
    }

    return node;
}

KnobDoublePtr
doubleKnob(const NodePtr& node,
           const std::string& name)
{
    return std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(name) );
}

KnobBoolPtr
boolKnob(const NodePtr& node,
         const std::string& name)
{
    return std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) );
}

bool
contains(const std::vector<std::string>& list,
         const std::string& item)
{
    return std::find(list.begin(), list.end(), item) != list.end();
}

std::string
join(const std::vector<std::string>& list)
{
    std::string text;
    for (const std::string& item : list) {
        text += item + "; ";
    }

    return text;
}
} // anonymous namespace

// A node of major 1, with an animated parameter, an expression that names the node, a parameter that major 2 lacks,
// one whose type changed and one whose dimensions changed, three inputs (Source; Extra, whose place Other takes in
// major 2; Spare, which major 2 lacks), an output, a link and an expression of another node that read it: upgraded to
// major 2, saved and loaded again.
TEST(NodeUpgrade, UpgradesParamsLinksAndConnections)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    EXPECT_EQ( (std::vector<int> { 1, 2 }), appPTR->getPluginMajorVersions(kNatronTestPluginMajors) );
    const NodePtr src = createNamed(kNatronTestPluginMajors, 2, project, "src");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    const NodePtr down = createNamed(kNatronTestPluginMajors, 2, project, "down");
    const NodePtr linker = createNamed(kNatronTestPluginMajors, 2, project, "linker");
    ASSERT_TRUE(src && old && down && linker);
    ASSERT_EQ( 1, old->getMajorVersion() );
    ASSERT_EQ( 3, old->getNInputs() );
    for (const char * label : { "Source", "Extra", "Spare" }) {
        ASSERT_TRUE( old->connectInput( src, old->getInputNumberFromLabel(label) ) ) << label;
    }
    ASSERT_TRUE( down->connectInput(old, 0) );
    old->setLabel("My old node");
    old->setPosition(10, 20);
    old->setColor(0.25, 0.5, 0.75);

    const KnobDoublePtr shared = doubleKnob(old, "shared");
    ASSERT_TRUE( bool(shared) );
    shared->setValueAtTime(1, 1., ViewSpec::all(), 0);
    shared->setValueAtTime(11, 6., ViewSpec::all(), 0);
    // an expression that names its own node by its script name
    doubleKnob(old, "changedDefault")->setExpression(0, "old.shared.get(frame) + 1", false, true);
    doubleKnob(old, "onlyInMajor1")->setValue(3.);
    std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("typeChanged") )->setValue(4);
    ASSERT_TRUE( linker->getKnobByName("shared")->slaveTo(0, shared, 0) );
    doubleKnob(linker, "changedDefault")->setExpression(0, "old.shared.get(frame) * 2", false, true);

    const NodeUpgradeResult result = upgradeNodeToLatestMajor(old);
    ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
    EXPECT_EQ( "old", result.nodeName );
    EXPECT_EQ( kNatronTestPluginMajors, result.pluginID );
    EXPECT_EQ( 1, result.oldMajor );
    EXPECT_EQ( 2, result.newMajor );
    EXPECT_TRUE( result.reason.isEmpty() );
    // the old node is gone, the new one has its place
    EXPECT_FALSE( old->isActivated() );
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( upgraded && (upgraded != old) );
    EXPECT_EQ( upgraded, project->getNodeByName("old") );
    EXPECT_EQ( 2, upgraded->getMajorVersion() );
    EXPECT_EQ( "old", upgraded->getScriptName() );
    EXPECT_EQ( "My old node", upgraded->getLabel() );
    double x, y, r, g, b;
    upgraded->getPosition(&x, &y);
    EXPECT_EQ( 10., x );
    EXPECT_EQ( 20., y );
    ASSERT_TRUE( upgraded->getColor(&r, &g, &b) );
    EXPECT_EQ( 0.25, r );
    EXPECT_EQ( 0.5, g );
    EXPECT_EQ( 0.75, b );
    // Source by its label, Other in the place of Extra, by its number
    ASSERT_EQ( 2, upgraded->getNInputs() );
    EXPECT_EQ( src, upgraded->getInput( upgraded->getInputNumberFromLabel("Source") ) );
    EXPECT_EQ( src, upgraded->getInput( upgraded->getInputNumberFromLabel("Other") ) );
    EXPECT_EQ( upgraded, down->getInput(0) );
    EXPECT_EQ( (std::vector<std::string> { "Spare (src)" }), result.inputsNotReconnected );

    // the parameters of both majors: the animation, and the expression, which names the new node
    const KnobDoublePtr newShared = doubleKnob(upgraded, "shared");
    ASSERT_TRUE( bool(newShared) );
    EXPECT_EQ( 2, newShared->getKeyFramesCount(ViewSpec::current(), 0) );
    EXPECT_EQ( 6., newShared->getValueAtTime(11, 0) );
    const KnobDoublePtr changedDefault = doubleKnob(upgraded, "changedDefault");
    std::string error;
    EXPECT_TRUE( changedDefault->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( "old.shared.get(frame) + 1", changedDefault->getExpression(0) );
    EXPECT_EQ( 7., changedDefault->getValueAtTime(11, 0) );
    // the defaults of the new major
    EXPECT_EQ( 2., changedDefault->getDefaultValue(0) );
    // the link and the expression of the other node read the new node
    EXPECT_EQ( newShared, linker->getKnobByName("shared")->getMaster(0).second );
    const KnobDoublePtr linkerExpression = doubleKnob(linker, "changedDefault");
    EXPECT_TRUE( linkerExpression->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 12., linkerExpression->getValueAtTime(11, 0) );
    newShared->setValueAtTime(11, 8., ViewSpec::all(), 0);
    EXPECT_EQ( 16., linkerExpression->getValueAtTime(11, 0) );
    EXPECT_TRUE( result.linksNotRestored.empty() ) << join(result.linksNotRestored);
    // changedDefault has an expression: it is not at its default; slightlyChangedDefault is, and its defaults differ
    // past their sixth digit, so they are given with all their digits
    EXPECT_EQ( (std::vector<std::string> { "slightlyChangedDefault (0.5 in version 1, 0.5000000001 in version 2)",
                                           "menuChangedDefault (a in version 1, b in version 2)"
                                         }), result.defaultsChanged );
    // it keeps the old default as its value, so that the node renders as before, and has the new default
    const KnobDoublePtr slightlyChanged = doubleKnob(upgraded, "slightlyChangedDefault");
    EXPECT_EQ( 0.5, slightlyChanged->getValue(0) );
    EXPECT_EQ( 0.5000000001, slightlyChanged->getDefaultValue(0) );
    EXPECT_TRUE( slightlyChanged->hasModifications() );
    const KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( upgraded->getKnobByName("menuChangedDefault") );
    ASSERT_TRUE( bool(menu) );
    EXPECT_EQ( "a", menu->getActiveEntry().id );
    EXPECT_EQ( 1, menu->getDefaultValue(0) );
    // a menu whose old default option the new version lacks keeps the new default, as a value not carried over
    const KnobChoicePtr lostDefault = std::dynamic_pointer_cast<KnobChoice>( upgraded->getKnobByName("menuLostDefault") );
    ASSERT_TRUE( bool(lostDefault) );
    EXPECT_EQ( "a", lostDefault->getActiveEntry().id );
    EXPECT_FALSE( lostDefault->hasModifications() );
    // a menu without options yet (filled from the inputs) keeps the old default option, until its plug-in adds it; it
    // is not reported (the defaults changed above), since its new default is not known yet
    const KnobChoicePtr filledLater = std::dynamic_pointer_cast<KnobChoice>( upgraded->getKnobByName("menuFilledLater") );
    ASSERT_TRUE( bool(filledLater) );
    EXPECT_EQ( "b", filledLater->getActiveEntry().id );

    // the report: the parameters not carried over (at their defaults or not), the new one
    EXPECT_EQ( 4U, result.paramsNotCarriedOver.size() ) << join(result.paramsNotCarriedOver);
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "menuLostDefault (its default option c is not in version 2, at its default)") )
            << join(result.paramsNotCarriedOver);
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "onlyInMajor1 (not in version 2)") ) << join(result.paramsNotCarriedOver);
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "dimensionsChanged (1 in version 1, 2 dimensions in version 2, at its default)") ) << join(result.paramsNotCarriedOver);
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "stringToDouble (type String in version 1, Double in version 2: its values can't be converted, at its default)") )
            << join(result.paramsNotCarriedOver);
    // the integer of major 1 is a double in major 2 (NodeUpgrade.ConvertsValuesToNewTypes)
    EXPECT_EQ( (std::vector<std::string> { "typeChanged (Int in version 1, Double in version 2)" }), result.paramsConverted );
    EXPECT_EQ( 4., doubleKnob(upgraded, "typeChanged")->getValue(0) );
    EXPECT_EQ( (std::vector<std::string> { "newInMajor2" }), result.newParams );
    EXPECT_EQ( "old (Majors, net.natron.test.Majors): upgraded from version 1 to version 2.\n"
               "    Parameters not carried over: onlyInMajor1 (not in version 2); dimensionsChanged (1 in version 1, 2 dimensions in version 2, at its default); "
               "menuLostDefault (its default option c is not in version 2, at its default); "
               "stringToDouble (type String in version 1, Double in version 2: its values can't be converted, at its default)\n"
               "    Parameters converted to another type: typeChanged (Int in version 1, Double in version 2)\n"
               "    New parameters, at their defaults: newInMajor2\n"
               "    Defaults changed, old values kept: slightlyChangedDefault (0.5 in version 1, 0.5000000001 in version 2); menuChangedDefault (a in version 1, b in version 2)\n"
               "    Inputs not reconnected: Spare (src)",
               describeNodeUpgrade(result).toStdString() );
    EXPECT_TRUE( project->getNodesWithNewerMajors().empty() );

    // saved and loaded again: major 2, with its links and expressions
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("upgraded.ntp"), &savedPath, eProjectFileFormatText) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("upgraded.ntp") ) );
    const NodePtr loaded = project->getNodeByName("old");
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 2, loaded->getMajorVersion() );
    EXPECT_EQ( 8., doubleKnob(loaded, "shared")->getValueAtTime(11, 0) );
    EXPECT_EQ( 9., doubleKnob(loaded, "changedDefault")->getValueAtTime(11, 0) );
    EXPECT_EQ( 0.5, doubleKnob(loaded, "slightlyChangedDefault")->getValue(0) );
    EXPECT_EQ( 4., doubleKnob(loaded, "typeChanged")->getValue(0) );
    EXPECT_EQ( "a", std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("menuChangedDefault") )->getActiveEntry().id );
    EXPECT_EQ( "b", std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("menuFilledLater") )->getActiveEntry().id );
    const NodePtr loadedLinker = project->getNodeByName("linker");
    ASSERT_TRUE( bool(loadedLinker) );
    EXPECT_EQ( doubleKnob(loaded, "shared"), loadedLinker->getKnobByName("shared")->getMaster(0).second );
    EXPECT_EQ( 16., doubleKnob(loadedLinker, "changedDefault")->getValueAtTime(11, 0) );
    EXPECT_EQ( loaded, project->getNodeByName("down")->getInput(0) );
}

// The values of the parameters that change their types are converted: an integer to a double, with its animation and
// its expression; a double to an integer, rounded; a checkbox to a menu of two options. A string can't become a double:
// it is listed, with its value, which the new node doesn't have.
TEST(NodeUpgrade, ConvertsValuesToNewTypes)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr animated = createNamed(kNatronTestPluginMajors, 1, project, "animated");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    ASSERT_TRUE(animated && old);
    const KnobIntPtr typeChanged = std::dynamic_pointer_cast<KnobInt>( animated->getKnobByName("typeChanged") );
    ASSERT_TRUE( bool(typeChanged) );
    typeChanged->setValueAtTime(1, 2, ViewSpec::all(), 0);
    typeChanged->setValueAtTime(11, 7, ViewSpec::all(), 0);
    doubleKnob(animated, "doubleToInt")->setExpression(0, "animated.shared.get() + 2", false, true);
    std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("typeChanged") )->setValue(5);
    doubleKnob(old, "doubleToInt")->setValue(2.6);
    boolKnob(old, "checkboxToMenu")->setValue(true);
    std::dynamic_pointer_cast<KnobString>( old->getKnobByName("stringToDouble") )->setValue("text");

    const NodeUpgradeResult result = upgradeNodeToLatestMajor(old);
    ASSERT_TRUE(result.upgraded) << describeNodeUpgrade(result).toStdString();
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( bool(upgraded) );
    EXPECT_EQ( 5., doubleKnob(upgraded, "typeChanged")->getValue(0) );
    const KnobIntPtr doubleToInt = std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("doubleToInt") );
    ASSERT_TRUE( bool(doubleToInt) );
    EXPECT_EQ( 3, doubleToInt->getValue(0) );
    const KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( upgraded->getKnobByName("checkboxToMenu") );
    ASSERT_TRUE( bool(menu) );
    EXPECT_EQ( "on", menu->getActiveEntry().id );
    EXPECT_EQ( 0., doubleKnob(upgraded, "stringToDouble")->getValue(0) );
    EXPECT_EQ( (std::vector<std::string> { "typeChanged (Int in version 1, Double in version 2)",
                                           "doubleToInt (Double in version 1, Int in version 2, rounded)",
                                           "checkboxToMenu (Bool in version 1, Choice in version 2)"
                                         }), result.paramsConverted );
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "stringToDouble (type String in version 1, Double in version 2: its values can't be converted)") )
            << join(result.paramsNotCarriedOver);
    EXPECT_NE( std::string::npos, describeNodeUpgrade(result).toStdString().find("\n    Parameters converted to another type: typeChanged (Int in version 1, Double in version 2); ") )
            << describeNodeUpgrade(result).toStdString();

    // the animation, and the expression, which names the node
    const NodeUpgradeResult animatedResult = upgradeNodeToLatestMajor(animated);
    ASSERT_TRUE(animatedResult.upgraded) << describeNodeUpgrade(animatedResult).toStdString();
    const NodePtr animatedUpgraded = animatedResult.node.lock();
    ASSERT_TRUE( bool(animatedUpgraded) );
    const KnobDoublePtr animatedTypeChanged = doubleKnob(animatedUpgraded, "typeChanged");
    EXPECT_EQ( 2, animatedTypeChanged->getKeyFramesCount(ViewSpec::current(), 0) );
    EXPECT_EQ( 2., animatedTypeChanged->getValueAtTime(1, 0) );
    EXPECT_EQ( 7., animatedTypeChanged->getValueAtTime(11, 0) );
    const KnobIntPtr animatedDoubleToInt = std::dynamic_pointer_cast<KnobInt>( animatedUpgraded->getKnobByName("doubleToInt") );
    ASSERT_TRUE( bool(animatedDoubleToInt) );
    EXPECT_EQ( "animated.shared.get() + 2", animatedDoubleToInt->getExpression(0) );
    std::string error;
    EXPECT_TRUE( animatedDoubleToInt->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 2, animatedDoubleToInt->getValue(0) );
    EXPECT_TRUE( animatedResult.linksNotRestored.empty() ) << join(animatedResult.linksNotRestored);

    // saved and loaded again
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("converted.ntp"), &savedPath, eProjectFileFormatText) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("converted.ntp") ) );
    const NodePtr loaded = project->getNodeByName("old");
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 5., doubleKnob(loaded, "typeChanged")->getValue(0) );
    EXPECT_EQ( 3, std::dynamic_pointer_cast<KnobInt>( loaded->getKnobByName("doubleToInt") )->getValue(0) );
    EXPECT_EQ( "on", std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("checkboxToMenu") )->getActiveEntry().id );
    const NodePtr loadedAnimated = project->getNodeByName("animated");
    ASSERT_TRUE( bool(loadedAnimated) );
    EXPECT_EQ( 7., doubleKnob(loadedAnimated, "typeChanged")->getValueAtTime(11, 0) );
}

// The keyframes of a double that becomes an integer are rounded (and reported so); a NaN, which the old node reads as
// the parameter's maximum (Knob::clampToMinMax()), converts as that value does, clamped to the integer range; a link
// of the converted parameter to a parameter of the old type is restored (a number reads a number of another type), but
// a link of another node's parameter to it is not, and is reported
TEST(NodeUpgrade, ConvertsKeyframesNaNsAndOwnLinks)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr keys = createNamed(kNatronTestPluginMajors, 1, project, "keys");
    const NodePtr nan = createNamed(kNatronTestPluginMajors, 1, project, "nan");
    const NodePtr linked = createNamed(kNatronTestPluginMajors, 1, project, "linked");
    const NodePtr src = createNamed(kNatronTestPluginMajors, 2, project, "src");
    const NodePtr reader = createNamed(kNatronTestPluginMajors, 2, project, "reader");
    ASSERT_TRUE(keys && nan && linked && src && reader);
    const KnobDoublePtr keyed = doubleKnob(keys, "doubleToInt");
    keyed->setValueAtTime(1, 2.4, ViewSpec::all(), 0);
    keyed->setValueAtTime(5, 3.5, ViewSpec::all(), 0);
    doubleKnob(nan, "doubleToInt")->setValue( std::numeric_limits<double>::quiet_NaN() );
    const double nanRead = doubleKnob(nan, "doubleToInt")->getValue(0);
    ASSERT_TRUE( std::isfinite(nanRead) ) << nanRead;
    const int nanConverted = static_cast<int>( std::round( std::max( std::min( nanRead, static_cast<double>( std::numeric_limits<int>::max() ) ),
                                                                     static_cast<double>( std::numeric_limits<int>::min() ) ) ) );
    ASSERT_TRUE( doubleKnob(linked, "doubleToInt")->slaveTo(0, doubleKnob(src, "shared"), 0) );
    ASSERT_TRUE( doubleKnob(reader, "shared")->slaveTo(0, doubleKnob(linked, "doubleToInt"), 0) );

    const NodeUpgradeResult keysResult = upgradeNodeToLatestMajor(keys);
    ASSERT_TRUE(keysResult.upgraded) << describeNodeUpgrade(keysResult).toStdString();
    const KnobIntPtr keyedInt = std::dynamic_pointer_cast<KnobInt>( keysResult.node.lock()->getKnobByName("doubleToInt") );
    ASSERT_TRUE( bool(keyedInt) );
    EXPECT_EQ( 2, keyedInt->getKeyFramesCount(ViewSpec::current(), 0) );
    EXPECT_EQ( 2, keyedInt->getValueAtTime(1, 0) );
    EXPECT_EQ( 4, keyedInt->getValueAtTime(5, 0) );
    EXPECT_EQ( (std::vector<std::string> { "doubleToInt (Double in version 1, Int in version 2, rounded)" }), keysResult.paramsConverted );

    const NodeUpgradeResult nanResult = upgradeNodeToLatestMajor(nan);
    ASSERT_TRUE(nanResult.upgraded) << describeNodeUpgrade(nanResult).toStdString();
    EXPECT_EQ( nanConverted, std::dynamic_pointer_cast<KnobInt>( nanResult.node.lock()->getKnobByName("doubleToInt") )->getValue(0) );
    EXPECT_EQ( (std::vector<std::string> { (nanConverted == nanRead) ? "doubleToInt (Double in version 1, Int in version 2)"
                                           : "doubleToInt (Double in version 1, Int in version 2, rounded)"
                                         }), nanResult.paramsConverted );

    const NodeUpgradeResult linkedResult = upgradeNodeToLatestMajor(linked);
    ASSERT_TRUE(linkedResult.upgraded) << describeNodeUpgrade(linkedResult).toStdString();
    const NodePtr linkedUpgraded = linkedResult.node.lock();
    const KnobIntPtr linkedInt = std::dynamic_pointer_cast<KnobInt>( linkedUpgraded->getKnobByName("doubleToInt") );
    ASSERT_TRUE( bool(linkedInt) );
    EXPECT_EQ( doubleKnob(src, "shared"), linkedInt->getMaster(0).second );
    EXPECT_FALSE( doubleKnob(reader, "shared")->getMaster(0).second );
    EXPECT_EQ( (std::vector<std::string> { "reader.shared: its link to linked.doubleToInt doesn't match it in version 2" }),
               linkedResult.linksNotRestored );
}

// The upgrade connects the new node, and connects the nodes downstream to it, as a paste does: their plug-ins are told
// of their inputs as after a project load, not as of inputs that the user connects, where a plug-in sets parameters
// from its input (major 2 sets centre, as Transform centres itself on its input) and replaced the values carried over;
// premult, left at its default with premultChanged unset, as a project of Natron 2.0 has (Un)premult of Grade, is kept
// too, where major 2 sets it from the input as the colour plug-ins of SupportExt do
TEST(NodeUpgrade, ReconnectionKeepsTheValuesCarriedOver)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr src = createNamed(kNatronTestPluginMajors, 2, project, "src");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    const NodePtr down = createNamed(kNatronTestPluginMajors, 2, project, "down");
    ASSERT_TRUE(src && old && down);
    ASSERT_TRUE( old->connectInput(src, 0) );
    ASSERT_TRUE( down->connectInput(old, 0) );
    // what the user's connection does
    EXPECT_EQ( 100., doubleKnob(down, "centre")->getValue(0) );
    EXPECT_TRUE( boolKnob(down, "premult")->getValue(0) );
    EXPECT_FALSE( boolKnob(old, "premult")->getValue(0) );
    doubleKnob(old, "centre")->setValue(5.);
    doubleKnob(down, "centre")->setValue(7.);

    const NodeUpgradeResult result = upgradeNodeToLatestMajor(old);
    ASSERT_TRUE(result.upgraded) << describeNodeUpgrade(result).toStdString();
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( bool(upgraded) );
    EXPECT_EQ( src, upgraded->getInput(0) );
    EXPECT_EQ( upgraded, down->getInput(0) );
    EXPECT_EQ( 5., doubleKnob(upgraded, "centre")->getValue(0) );
    EXPECT_FALSE( boolKnob(upgraded, "premult")->getValue(0) );
    EXPECT_EQ( 7., doubleKnob(down, "centre")->getValue(0) );

    // and so does an upgrade of all the nodes
    const NodePtr other = createNamed(kNatronTestPluginMajors, 1, project, "other");
    ASSERT_TRUE(other);
    ASSERT_TRUE( other->connectInput(src, 0) );
    doubleKnob(other, "centre")->setValue(3.);
    const std::list<NodeUpgradeResult> results = upgradeNodesToLatestMajors(project);
    ASSERT_EQ( 1U, results.size() );
    ASSERT_TRUE( results.front().upgraded ) << describeNodeUpgrade( results.front() ).toStdString();
    EXPECT_EQ( 3., doubleKnob(project->getNodeByName("other"), "centre")->getValue(0) );
    EXPECT_FALSE( boolKnob(project->getNodeByName("other"), "premult")->getValue(0) );

    // and so does an upgrade inside an enclosing node tree creation (a Python project's script that upgrades nodes),
    // which tells the nodes once it ends
    const NodePtr nested = createNamed(kNatronTestPluginMajors, 1, project, "nested");
    ASSERT_TRUE(nested);
    ASSERT_TRUE( nested->connectInput(src, 0) );
    doubleKnob(nested, "centre")->setValue(4.);
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    {
        InputsConnectedInNodeTree_RAII inputsConnected( app.get() );
        {
            const CreatingNodeTreeFlag_RAII createNodeTree(app);
            const NodeUpgradeResult nestedResult = upgradeNodeToLatestMajor(nested);
            ASSERT_TRUE(nestedResult.upgraded) << describeNodeUpgrade(nestedResult).toStdString();
            EXPECT_TRUE( app->isCreatingNodeTree() );
        }
        inputsConnected.keep();
        project->forceComputeInputDependentDataOnAllTrees();
    }
    EXPECT_EQ( 4., doubleKnob(project->getNodeByName("nested"), "centre")->getValue(0) );
    EXPECT_FALSE( boolKnob(project->getNodeByName("nested"), "premult")->getValue(0) );
}

// The nodes of the project and of its Groups whose plug-in has a newer major are upgraded, each reported; a node of
// the latest major is left as it is, and upgrading it reports that it has the latest version.
TEST(NodeUpgrade, AllNodesInGroups)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr latest = createNamed(kNatronTestPluginMajors, 2, project, "latest");
    const NodePtr group = createNamed(PLUGINID_NATRON_GROUP, -1, project, "group");
    ASSERT_TRUE( latest && group && group->isEffectGroup() );
    const NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeGroup>( group->getEffectInstance() );
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 1, collection, "inner") ) );
    ASSERT_TRUE( bool( createNamed(kNatronTestPluginMajors, 1, project, "top") ) );

    const std::list<NodeUpgradeResult> results = upgradeNodesToLatestMajors(project);
    ASSERT_EQ( 2U, results.size() );
    std::vector<std::string> names;
    for (const NodeUpgradeResult& result : results) {
        EXPECT_TRUE(result.upgraded) << describeNodeUpgrade(result).toStdString();
        names.push_back(result.nodeName);
    }
    std::sort( names.begin(), names.end() );
    EXPECT_EQ( (std::vector<std::string> { "group.inner", "top" }), names );
    // left at its default, changedDefault keeps that of major 1 as its value, and the report gives both defaults
    const std::vector<std::string> expectedDefaults = {
        "changedDefault (1 in version 1, 2 in version 2)",
        "slightlyChangedDefault (0.5 in version 1, 0.5000000001 in version 2)",
        "menuChangedDefault (a in version 1, b in version 2)"
    };
    EXPECT_EQ(expectedDefaults, results.front().defaultsChanged);
    EXPECT_NE( std::string::npos, describeNodeUpgrade( results.front() ).toStdString().find("\n    Defaults changed, old values kept: changedDefault (1 in version 1, 2 in version 2)") )
            << describeNodeUpgrade( results.front() ).toStdString();
    const NodePtr inner = collection->getNodeByName("inner");
    ASSERT_TRUE( bool(inner) );
    EXPECT_EQ( 1., doubleKnob(inner, "changedDefault")->getValue(0) );
    EXPECT_EQ( 2., doubleKnob(inner, "changedDefault")->getDefaultValue(0) );
    EXPECT_EQ( 2, inner->getMajorVersion() );
    EXPECT_EQ( collection, inner->getGroup() );
    EXPECT_TRUE( project->getNodesWithNewerMajors().empty() );

    // the latest major: untouched
    EXPECT_EQ( latest, project->getNodeByName("latest") );
    const NodeUpgradeResult same = upgradeNodeToLatestMajor(latest);
    EXPECT_FALSE(same.upgraded);
    EXPECT_TRUE( same.reason.isEmpty() );
    EXPECT_EQ( 2, same.oldMajor );
    EXPECT_EQ( 2, same.newMajor );
    EXPECT_EQ( latest, same.node.lock() );
    EXPECT_TRUE( latest->isActivated() );
    EXPECT_EQ( "latest (Majors, net.natron.test.Majors): version 2 is the latest version.", describeNodeUpgrade(same).toStdString() );
    EXPECT_TRUE( upgradeNodesToLatestMajors(project).empty() );
}

// A node between two Groups keeps its connections: its input is the upstream Group itself, not the node that the
// Group's Output node reads, and the downstream Group reads the new node. A node inside a Group, between the Group's
// Input and Output nodes, keeps them: its input is the Input node, not the Group's input outside the Group.
TEST(NodeUpgrade, ConnectionsToGroups)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr up = createNamed(PLUGINID_NATRON_GROUP, -1, project, "up");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    const NodePtr down = createNamed(PLUGINID_NATRON_GROUP, -1, project, "down");
    ASSERT_TRUE( up && old && down && up->isEffectGroup() && down->isEffectGroup() );
    // a node inside up that its Output node reads, which a redirection through up gives
    const NodeCollectionPtr upCollection = std::dynamic_pointer_cast<NodeGroup>( up->getEffectInstance() );
    const NodePtr inner = createNamed(kNatronTestPluginMajors, 2, upCollection, "inner");
    ASSERT_TRUE(inner);
    NodePtr upOutput;
    for (const NodePtr& node : upCollection->getNodes()) {
        if (node->getPluginID() == PLUGINID_NATRON_OUTPUT) {
            upOutput = node;
        }
    }
    ASSERT_TRUE(upOutput);
    ASSERT_TRUE( upOutput->replaceInput(inner, 0) );
    ASSERT_TRUE( old->connectInput(up, 0) );
    ASSERT_TRUE( down->connectInput(old, 0) );
    ASSERT_EQ( up, old->getRealInput(0) );
    ASSERT_EQ( old, down->getRealInput(0) );

    const NodeUpgradeResult result = upgradeNodeToLatestMajor(old);
    ASSERT_TRUE(result.upgraded) << describeNodeUpgrade(result).toStdString();
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE(upgraded);
    EXPECT_EQ( up, upgraded->getRealInput(0) );
    EXPECT_EQ( upgraded, down->getRealInput(0) );
    EXPECT_TRUE( result.inputsNotReconnected.empty() ) << join(result.inputsNotReconnected);
    EXPECT_EQ( inner, upOutput->getRealInput(0) ); // the inside of up is untouched

    // a node inside down, which reads down's Input node and which down's Output node reads
    const NodeCollectionPtr downCollection = std::dynamic_pointer_cast<NodeGroup>( down->getEffectInstance() );
    NodePtr downInput, downOutput;
    for (const NodePtr& node : downCollection->getNodes()) {
        if (node->getPluginID() == PLUGINID_NATRON_INPUT) {
            downInput = node;
        } else if (node->getPluginID() == PLUGINID_NATRON_OUTPUT) {
            downOutput = node;
        }
    }
    ASSERT_TRUE(downInput && downOutput);
    const NodePtr insideOld = createNamed(kNatronTestPluginMajors, 1, downCollection, "insideOld");
    ASSERT_TRUE(insideOld);
    ASSERT_TRUE( insideOld->connectInput(downInput, 0) );
    ASSERT_TRUE( downOutput->replaceInput(insideOld, 0) );
    ASSERT_EQ( downInput, insideOld->getRealInput(0) );

    const NodeUpgradeResult insideResult = upgradeNodeToLatestMajor(insideOld);
    ASSERT_TRUE(insideResult.upgraded) << describeNodeUpgrade(insideResult).toStdString();
    const NodePtr insideUpgraded = insideResult.node.lock();
    ASSERT_TRUE(insideUpgraded);
    EXPECT_EQ( downInput, insideUpgraded->getRealInput(0) );
    EXPECT_EQ( insideUpgraded, downOutput->getRealInput(0) );
    EXPECT_TRUE( insideResult.inputsNotReconnected.empty() ) << join(insideResult.inputsNotReconnected);
    EXPECT_EQ( upgraded, down->getRealInput(0) ); // the outside of down is untouched
}

// The Python API: natron.getPluginMajorVersions(), Effect.getPluginMajorVersion(), Effect.upgradeToLatestVersion()
// and App.upgradeAllNodes(), whose reports give the new node, which keeps the user parameters; both raise an error
// while an undo group is open.
TEST(NodeUpgrade, PythonAPI)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    app->getProject()->resetProject();
    const std::string app_ = app->getAppIDString();
    const std::string script =
        "import NatronEngine\n"
        "assert NatronEngine.natron.getPluginMajorVersions('" kNatronTestPluginMajors "') == [1, 2]\n"
        "assert NatronEngine.natron.getPluginMajorVersions('net.natron.test.NotInstalled') == []\n"
        "a = " + app_ + ".createNode('" kNatronTestPluginMajors "', 1)\n"
        "a.setScriptName('a')\n"
        "a.getParam('shared').setValue(5.)\n"
        "a.getParam('typeChanged').setValue(6)\n"
        "a.createDoubleParam('userParam', 'User param').setValue(4.)\n"
        "assert a.getPluginMajorVersion() == 1\n"
        "report = a.upgradeToLatestVersion()\n"
        "assert report.isUpgraded(), report.getDescription()\n"
        "assert report.getNodeName() == 'a'\n"
        "assert report.getPluginID() == '" kNatronTestPluginMajors "'\n"
        "assert (report.getOldVersion(), report.getNewVersion()) == (1, 2)\n"
        "assert report.getReason() == ''\n"
        "assert report.getNewParams() == ['newInMajor2'], report.getNewParams()\n"
        "assert 'onlyInMajor1 (not in version 2, at its default)' in report.getParamsNotCarriedOver(), report.getParamsNotCarriedOver()\n"
        "assert report.getDefaultsChanged() == ['changedDefault (1 in version 1, 2 in version 2)',\n"
        "                                     'slightlyChangedDefault (0.5 in version 1, 0.5000000001 in version 2)',\n"
        "                                     'menuChangedDefault (a in version 1, b in version 2)'], report.getDefaultsChanged()\n"
        "assert report.getParamsConverted() == ['typeChanged (Int in version 1, Double in version 2)'], report.getParamsConverted()\n"
        "assert report.getLinksNotRestored() == []\n"
        "assert report.getInputsNotReconnected() == []\n"
        "new = report.getNode()\n"
        "assert new == " + app_ + ".getNode('a')\n"
        "assert new.getPluginMajorVersion() == 2\n"
        "assert new.getParam('shared').getValue() == 5.\n"
        "assert new.getParam('changedDefault').getValue() == 1.\n"
        "assert new.getParam('typeChanged').getValue() == 6.\n"
        "assert new.getParam('userParam').getValue() == 4.\n"
        "again = new.upgradeToLatestVersion()\n"
        "assert not again.isUpgraded() and again.getReason() == '' and again.getNode() == new\n"
        "b = " + app_ + ".createNode('" kNatronTestPluginMajors "', 1)\n"
        "bName = b.getScriptName()\n"
        "reports = " + app_ + ".upgradeAllNodes()\n"
        "assert [r.getNodeName() for r in reports] == [bName], [r.getDescription() for r in reports]\n"
        "assert reports[0].getNode() == " + app_ + ".getNode(bName)\n"
        "assert reports[0].isUpgraded()\n"
        "assert " + app_ + ".upgradeAllNodes(None) == []\n"
        // an undo group can't bring back the node that an upgrade destroys: refused
        "c = " + app_ + ".createNode('" kNatronTestPluginMajors "', 1)\n"
        "" + app_ + ".beginUndoGroup('upgrade')\n"
        "for call in (c.upgradeToLatestVersion, " + app_ + ".upgradeAllNodes):\n"
        "    try:\n"
        "        call()\n"
        "        raise AssertionError('no error in an undo group')\n"
        "    except RuntimeError as e:\n"
        "        assert 'undo group' in str(e), str(e)\n"
        "" + app_ + ".endUndoGroup()\n"
        "assert c.getPluginMajorVersion() == 1\n"
        "c.destroy()\n"
        "del a, b, c, new, again, report, reports\n";
    std::string err, output;
    const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output);
    EXPECT_TRUE(ok) << script << err << output;
    EXPECT_EQ( std::string(), err ) << script;
}

// The links and expressions of the node itself that the new version can't restore are reported: an expression that
// reads a parameter that major 2 lacks, a link to such a parameter.
TEST(NodeUpgrade, ReportsOwnLinksAndExpressionsNotRestored)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    ASSERT_TRUE( bool(old) );
    doubleKnob(old, "onlyInMajor1")->setValue(3.);
    doubleKnob(old, "shared")->setExpression(0, "thisNode.onlyInMajor1.get() * 2", false, true);
    ASSERT_TRUE( doubleKnob(old, "changedDefault")->slaveTo(0, doubleKnob(old, "onlyInMajor1"), 0) );
    ASSERT_EQ( 6., doubleKnob(old, "shared")->getValue(0) );

    const NodeUpgradeResult result = upgradeNodeToLatestMajor(old);
    ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
    ASSERT_EQ( 2U, result.linksNotRestored.size() ) << join(result.linksNotRestored);
    EXPECT_TRUE( contains(result.linksNotRestored, "old.changedDefault: its link to old.onlyInMajor1 isn't restored") )
            << join(result.linksNotRestored);
    const std::string expressionPrefix = "old.shared: its expression is invalid: ";
    EXPECT_TRUE( std::any_of( result.linksNotRestored.begin(), result.linksNotRestored.end(), [&](const std::string & item) {
        return item.compare(0, expressionPrefix.size(), expressionPrefix) == 0 && item.find("onlyInMajor1") != std::string::npos;
    } ) ) << join(result.linksNotRestored);
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( bool(upgraded) );
    // the expression stays, invalid
    EXPECT_EQ( "thisNode.onlyInMajor1.get() * 2", doubleKnob(upgraded, "shared")->getExpression(0) );
}

// A node that can't be upgraded is left as it is, with the reason: a node inside a PyPlug (the PyPlug's script makes
// its nodes, which are not listed; the PyPlug itself is upgraded), a node whose latest major isn't offered on this
// computer, and any node while an undo group is open. (Read and Write nodes: RefusesReadAndWriteNodes below. The
// multi-instance trackers of Natron 2.0 are TrackerPM 1, which has no later major, so that refusal can't be reached
// with the installed plug-ins.)
TEST(NodeUpgrade, RefusesWhatItCantUpgrade)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginMajorsNotOffered }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    const ProjectPtr project = app->getProject();

    // a version that isn't offered
    project->resetProject();
    EXPECT_EQ( (std::vector<int> { 1, 2 }), appPTR->getPluginMajorVersions(kNatronTestPluginMajorsNotOffered) );
    const NodePtr notOffered = createNamed(kNatronTestPluginMajorsNotOffered, 1, project, "notOffered");
    ASSERT_TRUE( bool(notOffered) );
    const NodeUpgradeResult refused = upgradeNodeToLatestMajor(notOffered);
    EXPECT_FALSE(refused.upgraded);
    EXPECT_EQ( 2, refused.newMajor );
    EXPECT_TRUE( refused.reason.startsWith( QString::fromUtf8("version 2 can't be used here: ") ) ) << refused.reason.toStdString();
    EXPECT_EQ( notOffered, project->getNodeByName("notOffered") );
    EXPECT_EQ( 1, notOffered->getMajorVersion() );

    // an open undo group
    const NodePtr inGroup = createNamed(kNatronTestPluginMajors, 1, project, "inGroup");
    ASSERT_TRUE( bool(inGroup) );
    ASSERT_TRUE( app->beginUndoGroup("upgrade") );
    const NodeUpgradeResult inUndoGroup = upgradeNodeToLatestMajor(inGroup);
    EXPECT_TRUE( app->endUndoGroup() );
    EXPECT_FALSE(inUndoGroup.upgraded);
    EXPECT_EQ( "an undo group is open, and the upgrade can't be undone", inUndoGroup.reason.toStdString() );
    EXPECT_EQ( 1, inGroup->getMajorVersion() );

    // a PyPlug saved with version 1 of its script, loaded with version 2 installed, and the node of major 1 inside it
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string pluginID = "net.natron.test.UpgradePyPlug";
    const std::string module = "NatronTestUpgradePyPlug";
    const auto install = [&](int version) {
        const std::string script = "from NatronEngine import *\n"
                                   "def getPluginID():\n"
                                   "    return '" + pluginID + "'\n"
                                   "def getLabel():\n"
                                   "    return 'UpgradePyPlug'\n"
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
    project->resetProject();
    ASSERT_TRUE( bool( createNamed(pluginID, -1, project, "pyplug") ) );
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("pyplug.ntp"), &savedPath, eProjectFileFormatText) );
    ASSERT_TRUE( install(2) );
    ASSERT_TRUE( env.registerPyPlug(pluginID, module, false, 2) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("pyplug.ntp") ) );
    const NodePtr pyPlug = project->getNodeByName("pyplug");
    ASSERT_TRUE( pyPlug && pyPlug->isPyPlug() );
    NodeGroup* pyPlugGroup = pyPlug->isEffectGroup();
    ASSERT_TRUE(pyPlugGroup);
    NodePtr inner;
    for (const NodePtr& node : pyPlugGroup->getNodes()) {
        if (node->getPluginID() == kNatronTestPluginMajors) {
            inner = node;
        }
    }
    ASSERT_TRUE( inner && (inner->getMajorVersion() == 1) );

    const NodeUpgradeResult innerResult = upgradeNodeToLatestMajor(inner);
    EXPECT_FALSE(innerResult.upgraded);
    EXPECT_EQ( "it is one of the nodes of a PyPlug or of another node, which made it", innerResult.reason.toStdString() );
    EXPECT_TRUE( inner->isActivated() );
    EXPECT_EQ( 1, inner->getMajorVersion() );
    // the PyPlug itself is upgraded to version 2 of its script (PyPlugUpgrade_Test.cpp), and the node inside it, which
    // that script makes, is not listed
    const std::list<NodeUpgradeResult> results = upgradeNodesToLatestMajors(project);
    ASSERT_EQ( 1U, results.size() );
    EXPECT_EQ( "pyplug", results.front().nodeName );
    EXPECT_TRUE( results.front().upgraded ) << results.front().reason.toStdString();
    const NodePtr upgradedPyPlug = project->getNodeByName("pyplug");
    ASSERT_TRUE( upgradedPyPlug && (upgradedPyPlug != pyPlug) );
    EXPECT_EQ( 2, upgradedPyPlug->getMajorVersion() );
}

// A Read or Write node whose decoder or encoder has a later major is listed, with the reason, and left as it is: the
// user chooses the decoder (encoder) again in the node's menu. The report gives the decoder's (encoder's) plug-in ID and
// majors, and the decoder (encoder) inside the node is not listed on its own. The test plug-ins ReadCDR and WritePFM
// have majors 90 and 91 (Tests/OfxTestPlugin/NatronTestPluginVersions.cpp).
TEST(NodeUpgrade, RefusesReadAndWriteNodes)
{
    for (const char * id : { PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM }) {
        const std::vector<int> majors = appPTR->getPluginMajorVersions(id);
        // openfx-io's plug-ins of the same IDs have lower majors; a later one would not be the test plug-in's
        if ( (majors.size() < 2) || (majors.back() != 91) || (majors[majors.size() - 2] != 90) ) {
            NatronTestPlugin::reportMissing(id);

            return;
        }
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before tmpDir
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    const ProjectPtr project = app->getProject();
    project->resetProject();
    const std::string filename = tmpDir.path().toStdString() + "/image.natrontestversion";
    const auto createIONode = [&](const char* pluginID, const std::string & name) {
        CreateNodeArgs args( pluginID, project );
        args.setProperty<int>(kCreateNodeArgsPropPluginVersion, 90, 0);
        args.setProperty<int>(kCreateNodeArgsPropPluginVersion, 0, 1);
        args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        NodePtr node = app->createNode(args);
        if (node) {
            node->setScriptName(name);
        }

        return node;
    };
    const NodePtr read = createIONode(PLUGINID_OFX_READCDR, "read");
    const NodePtr write = createIONode(PLUGINID_OFX_WRITEPFM, "write");
    ASSERT_TRUE(read && write);
    ASSERT_EQ( PLUGINID_NATRON_READ, read->getPluginID() );
    ASSERT_EQ( PLUGINID_NATRON_WRITE, write->getPluginID() );
    const NodePtr decoder = embeddedReaderOrWriter(*read);
    const NodePtr encoder = embeddedReaderOrWriter(*write);
    ASSERT_TRUE(decoder && encoder);
    ASSERT_EQ( 90, decoder->getMajorVersion() );
    ASSERT_EQ( 90, encoder->getMajorVersion() );

    const NodeUpgradeResult readResult = upgradeNodeToLatestMajor(read);
    EXPECT_FALSE(readResult.upgraded);
    EXPECT_EQ( PLUGINID_OFX_READCDR, readResult.pluginID );
    EXPECT_EQ( 90, readResult.oldMajor );
    EXPECT_EQ( 91, readResult.newMajor );
    EXPECT_EQ( "choose its decoder again in its Decoder menu to get version 91", readResult.reason.toStdString() );
    const NodeUpgradeResult writeResult = upgradeNodeToLatestMajor(write);
    EXPECT_FALSE(writeResult.upgraded);
    EXPECT_EQ( PLUGINID_OFX_WRITEPFM, writeResult.pluginID );
    EXPECT_EQ( 90, writeResult.oldMajor );
    EXPECT_EQ( 91, writeResult.newMajor );
    EXPECT_EQ( "choose its encoder again in its Encoder menu to get version 91", writeResult.reason.toStdString() );

    const std::list<NodeUpgradeResult> results = upgradeNodesToLatestMajors(project);
    std::vector<std::string> names;
    for (const NodeUpgradeResult& result : results) {
        names.push_back(result.nodeName);
        EXPECT_FALSE(result.upgraded) << result.nodeName;
    }
    EXPECT_EQ( (std::vector<std::string> { "read", "write" }), names ) << join(names);
    EXPECT_EQ( read, project->getNodeByName("read") );
    EXPECT_EQ( write, project->getNodeByName("write") );
    EXPECT_EQ( decoder, embeddedReaderOrWriter(*read) );
    EXPECT_EQ( encoder, embeddedReaderOrWriter(*write) );
    EXPECT_EQ( 90, decoder->getMajorVersion() );
    EXPECT_EQ( 90, encoder->getMajorVersion() );
}

// The aliases: a parameter of a node inside a Group exposed on the Group (the parameter of the node is an alias of
// that of the Group, KnobI::createDuplicateOnHolder()) stays exposed, and a parameter of another node that is an
// alias of a parameter of the node becomes an alias of that of the new node.
TEST(NodeUpgrade, AliasesFollowTheNewNode)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr groupNode = createNamed(PLUGINID_NATRON_GROUP, -1, project, "group");
    ASSERT_TRUE( groupNode && groupNode->isEffectGroup() );
    const NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    const NodePtr inner = createNamed(kNatronTestPluginMajors, 1, collection, "inner");
    const NodePtr other = createNamed(kNatronTestPluginMajors, 2, project, "other");
    ASSERT_TRUE(inner && other);
    const KnobIPtr exposed = inner->getKnobByName("shared")->createDuplicateOnHolder(groupNode->getEffectInstance().get(), KnobPagePtr(),
                                                                                     KnobGroupPtr(), -1, true /*makeAlias*/, "exposed", "Exposed",
                                                                                     std::string(), true /*refreshParams*/, true /*isUserKnob*/);
    ASSERT_TRUE( exposed && (inner->getKnobByName("shared")->getAliasMaster() == exposed) );
    ASSERT_TRUE( other->getKnobByName("changedDefault")->setKnobAsAliasOfThis(inner->getKnobByName("changedDefault"), true) );

    const NodeUpgradeResult result = upgradeNodeToLatestMajor(inner);
    ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
    EXPECT_TRUE( result.linksNotRestored.empty() ) << join(result.linksNotRestored);
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( bool(upgraded) );
    EXPECT_EQ( exposed, upgraded->getKnobByName("shared")->getAliasMaster() );
    std::dynamic_pointer_cast<KnobDouble>(exposed)->setValue(7.);
    EXPECT_EQ( 7., doubleKnob(upgraded, "shared")->getValue(0) );
    EXPECT_EQ( upgraded->getKnobByName("changedDefault"), other->getKnobByName("changedDefault")->getAliasMaster() );
    doubleKnob(upgraded, "changedDefault")->setValue(5.);
    EXPECT_EQ( 5., doubleKnob(other, "changedDefault")->getValue(0) );
}

// A Tracker 1 upgraded while its destruction is deferred (as from a Python callback): the knobs of its internal nodes,
// aliases of its own, are not taken for links of other nodes, and the link of another node to a track follows the new
// Tracker.
TEST(NodeUpgrade, TrackerWithDeferredDestroy)
{
    if ( !NatronTest::requireTrackerPlugins() ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr tracker = createNamed(PLUGINID_NATRON_TRACKER, 1, project, "tracker");
    const NodePtr dot = createNamed(PLUGINID_NATRON_DOT, -1, project, "dot");
    ASSERT_TRUE( tracker && dot && tracker->getTrackerContext() );
    ASSERT_EQ( 1, tracker->getMajorVersion() );
    const TrackMarkerPtr track = tracker->getTrackerContext()->createMarker();
    ASSERT_TRUE( bool(track) );
    const std::string trackName = track->getScriptName_mt_safe();
    const KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( track->getKnobByName(kTrackerParamCenter) );
    ASSERT_TRUE( bool(center) );
    center->setValue(50., ViewSpec::all(), 1);
    const KnobDoublePtr follower = dot->getEffectInstance()->createDoubleKnob("follower", "Follower", 1, true);
    ASSERT_TRUE( follower && follower->slaveTo(0, center, 1) );

    // the knobs of the internal nodes of the Tracker that are aliases of its own (its Transform and CornerPin)
    std::vector<KnobIPtr> internalAliases;
    NodeGroup* trackerGroup = tracker->isEffectGroup();
    ASSERT_TRUE(trackerGroup);
    for (const NodePtr& internal : trackerGroup->getNodes()) {
        for (const KnobIPtr& knob : internal->getKnobs()) {
            if ( knob->getAliasMaster() ) {
                internalAliases.push_back(knob);
            }
        }
    }
    ASSERT_FALSE( internalAliases.empty() );

    NodeUpgradeResult result;
    {
        Node::PythonCallbackScope callback; // as from a Python callback: the destruction of the old Tracker is deferred
        result = upgradeNodeToLatestMajor(tracker);
    }
    ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
    ASSERT_TRUE( tracker->getEffectInstance() ) << "the destruction of the old Tracker was not deferred";
    EXPECT_TRUE( result.linksNotRestored.empty() ) << join(result.linksNotRestored);
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( upgraded && upgraded->getTrackerContext() );
    EXPECT_EQ( 2, upgraded->getMajorVersion() );
    const TrackMarkerPtr newTrack = upgraded->getTrackerContext()->getMarkerByName(trackName);
    ASSERT_TRUE( bool(newTrack) );
    EXPECT_EQ( newTrack->getKnobByName(kTrackerParamCenter), follower->getMaster(0).second );
    EXPECT_EQ( 50., follower->getValue(0) );
    // the internal nodes of the old Tracker are its own: none was made an alias of the new Tracker
    for (const KnobIPtr& knob : internalAliases) {
        const KnobIPtr master = knob->getAliasMaster();
        const EffectInstance* holder = master ? dynamic_cast<const EffectInstance*>( master->getHolder() ) : 0;
        EXPECT_FALSE( holder && (holder->getNode() == upgraded) ) << knob->getName() << " is an alias of the new Tracker";
    }
}

// The undo of an upgrade (NodeUpgradeUndo, the GUI's command, #2994): the old node itself comes back, with its name,
// its values, its inputs and outputs, and the link and the expression of another node that read it, and the new node
// leaves the graph; a redo puts the new node back. When the undo record goes, it destroys the node out of the graph.
TEST(NodeUpgrade, UndoPutsTheOldNodeBack)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr src = createNamed(kNatronTestPluginMajors, 2, project, "src");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    const NodePtr down = createNamed(kNatronTestPluginMajors, 2, project, "down");
    const NodePtr linker = createNamed(kNatronTestPluginMajors, 2, project, "linker");
    ASSERT_TRUE(src && old && down && linker);
    ASSERT_TRUE( old->connectInput( src, old->getInputNumberFromLabel("Source") ) );
    ASSERT_TRUE( down->connectInput(old, 0) );
    const KnobDoublePtr shared = doubleKnob(old, "shared");
    ASSERT_TRUE( bool(shared) );
    shared->setValue(3.);
    doubleKnob(old, "onlyInMajor1")->setValue(5.);
    ASSERT_TRUE( linker->getKnobByName("shared")->slaveTo(0, shared, 0) );
    doubleKnob(linker, "changedDefault")->setExpression(0, "old.shared.get() * 2", false, true);
    const std::size_t nodeCount = project->getNodes().size();

    EXPECT_TRUE( isNodeUpgradable(old) );
    EXPECT_FALSE( isNodeUpgradable(down) );
    EXPECT_TRUE( hasUpgradableNodes(project) );
    NodePtr upgraded;
    {
        NodeUpgradeUndo undo;
        EXPECT_TRUE( undo.empty() );
        const NodeUpgradeResult result = upgradeNodeToLatestMajor(old, &undo);
        ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
        EXPECT_FALSE( undo.empty() );
        EXPECT_FALSE( undo.isUndone() );
        upgraded = result.node.lock();
        ASSERT_TRUE( upgraded && (upgraded != old) );
        // as without an undo record, except that the old node is kept out of the graph
        EXPECT_FALSE( old->isActivated() );
        EXPECT_EQ( upgraded, project->getNodeByName("old") );
        EXPECT_EQ( upgraded, down->getInput(0) );
        EXPECT_EQ( doubleKnob(upgraded, "shared"), linker->getKnobByName("shared")->getMaster(0).second );
        EXPECT_FALSE( hasUpgradableNodes(project) );

        undo.undo();
        EXPECT_TRUE( undo.isUndone() );
        EXPECT_TRUE( old->isActivated() );
        EXPECT_FALSE( upgraded->isActivated() );
        EXPECT_EQ( old, project->getNodeByName("old") );
        EXPECT_EQ( "old", old->getScriptName() );
        EXPECT_EQ( 1, old->getMajorVersion() );
        EXPECT_EQ( src, old->getInput( old->getInputNumberFromLabel("Source") ) );
        EXPECT_EQ( old, down->getInput(0) );
        // the parameter that version 2 lacks keeps its value
        EXPECT_EQ( 5., doubleKnob(old, "onlyInMajor1")->getValue() );
        // the link and the expression of the other node read the old node again
        EXPECT_EQ( shared, linker->getKnobByName("shared")->getMaster(0).second );
        const KnobDoublePtr linkerExpression = doubleKnob(linker, "changedDefault");
        std::string error;
        EXPECT_TRUE( linkerExpression->isExpressionValid(0, &error) ) << error;
        shared->setValue(4.);
        EXPECT_EQ( 8., linkerExpression->getValue() );
        EXPECT_EQ( 4., doubleKnob(linker, "shared")->getValue() );
        EXPECT_TRUE( isNodeUpgradable(old) );

        undo.redo();
        EXPECT_FALSE( undo.isUndone() );
        EXPECT_FALSE( old->isActivated() );
        EXPECT_TRUE( upgraded->isActivated() );
        EXPECT_EQ( upgraded, project->getNodeByName("old") );
        EXPECT_EQ( src, upgraded->getInput( upgraded->getInputNumberFromLabel("Source") ) );
        EXPECT_EQ( upgraded, down->getInput(0) );
        EXPECT_EQ( doubleKnob(upgraded, "shared"), linker->getKnobByName("shared")->getMaster(0).second );
        EXPECT_TRUE( linkerExpression->isExpressionValid(0, &error) ) << error;
        doubleKnob(upgraded, "shared")->setValue(6.);
        EXPECT_EQ( 12., linkerExpression->getValue() );
        // both nodes are in the project, one in the graph
        EXPECT_EQ( nodeCount + 1, project->getNodes().size() );
    }
    // the old node, out of the graph, is destroyed with the undo record
    EXPECT_EQ( nodeCount, project->getNodes().size() );
    EXPECT_TRUE( upgraded->isActivated() );
    EXPECT_EQ( upgraded, project->getNodeByName("old") );
}

// An expression that reads a node through its inputs fails once the node between them is replaced with one that has no
// input. The undo of the replacement makes it valid again at once, as the connection of an input does, not only at its
// next evaluation: until then its parameter is shown as invalid.
TEST(NodeUpgrade, UndoOfAReplacementMakesAnExpressionThroughTheInputsValid)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginGenerator }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr top = createNamed(kNatronTestPluginMajors, 2, project, "top");
    const NodePtr middle = createNamed(PLUGINID_NATRON_DOT, -1, project, "middle");
    const NodePtr reader = createNamed(kNatronTestPluginMajors, 2, project, "reader");
    ASSERT_TRUE(top && middle && reader);
    ASSERT_TRUE( middle->connectInput(top, 0) && reader->connectInput(middle, 0) );
    doubleKnob(top, "shared")->setValue(3.);
    const KnobDoublePtr knob = doubleKnob(reader, "changedDefault");
    knob->setExpression(0, "thisNode.getInput(0).getInput(0).getParam('shared').get()", false, true);
    std::string error;
    ASSERT_TRUE( knob->isExpressionValid(0, &error) ) << error;
    ASSERT_EQ( 3., knob->getValueAtTime(1.) );

    NodeUpgradeUndo undo;
    QString reason;
    const NodePtr replaced = replaceNode(middle, kNatronTestPluginGenerator, -1, &undo, &reason);
    ASSERT_TRUE( bool(replaced) ) << reason.toStdString();
    ASSERT_EQ( replaced, reader->getInput(0) );
    ignore_result( knob->getValueAtTime(2.) );
    EXPECT_FALSE( knob->isExpressionValid(0, &error) );

    undo.undo();
    ASSERT_EQ( middle, reader->getInput(0) );
    EXPECT_TRUE( knob->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 3., knob->getValueAtTime(4.) );
}

// The undo of an upgrade can't connect a reader of the new node to the old one if that closes a cycle: X, the input of
// the old node, which the new node no longer reads, now reads the new node. X is then disconnected, not left connected
// to the new node, which leaves the graph.
TEST(NodeUpgrade, UndoDisconnectsAReaderThatWouldCloseACycle)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr x = createNamed(PLUGINID_NATRON_DOT, -1, project, "x");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    ASSERT_TRUE(x && old);
    ASSERT_TRUE( old->connectInput(x, 0) );

    NodeUpgradeUndo undo;
    const NodePtr upgraded = upgradeNodeToLatestMajor(old, &undo).node.lock();
    ASSERT_TRUE( bool(upgraded) );
    ASSERT_EQ( 0, upgraded->disconnectInput(0) );
    ASSERT_TRUE( x->connectInput(upgraded, 0) );

    undo.undo();
    EXPECT_TRUE( old->isActivated() );
    EXPECT_EQ( x, old->getInput(0) );
    EXPECT_FALSE( x->getInput(0) );
    EXPECT_FALSE( x->getGuiInput(0) );
    EXPECT_TRUE( upgraded->getGuiOutputs().empty() );
}

// The undo of the upgrades of a whole project (the "Upgrade All Nodes" button of the report of a load, #2994), a node
// inside a Group included: the undo puts every old node back, and its destruction after an undo destroys the new ones
TEST(NodeUpgrade, UndoOfAllUpgrades)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr first = createNamed(kNatronTestPluginMajors, 1, project, "first");
    const NodePtr second = createNamed(kNatronTestPluginMajors, 1, project, "second");
    const NodePtr groupNode = createNamed(PLUGINID_NATRON_GROUP, -1, project, "group");
    ASSERT_TRUE(first && second && groupNode);
    const NodeCollectionPtr group = std::dynamic_pointer_cast<NodeCollection>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    const NodePtr inner = createNamed(kNatronTestPluginMajors, 1, group, "inner");
    ASSERT_TRUE(inner);
    ASSERT_TRUE( second->connectInput(first, 0) );
    EXPECT_TRUE( hasUpgradableNodes(group) );
    const std::size_t nodeCount = project->getNodes().size();
    const std::size_t innerCount = group->getNodes().size();

    std::list<NodeUpgradeResult> results;
    {
        NodeUpgradeUndo undo;
        results = upgradeNodesToLatestMajors(project, &undo);
        ASSERT_EQ( 3U, results.size() );
        for (const NodeUpgradeResult& result : results) {
            EXPECT_TRUE(result.upgraded) << result.nodeName << ": " << result.reason.toStdString();
        }
        EXPECT_FALSE( hasUpgradableNodes(project) );
        EXPECT_EQ( 2, project->getNodeByName("first")->getMajorVersion() );
        EXPECT_EQ( project->getNodeByName("first"), project->getNodeByName("second")->getInput(0) );
        EXPECT_EQ( 2, group->getNodeByName("inner")->getMajorVersion() );

        undo.undo();
        EXPECT_EQ( first, project->getNodeByName("first") );
        EXPECT_EQ( second, project->getNodeByName("second") );
        EXPECT_EQ( inner, group->getNodeByName("inner") );
        EXPECT_EQ( first, second->getInput(0) );
        EXPECT_TRUE( first->isActivated() && second->isActivated() && inner->isActivated() );
        EXPECT_TRUE( hasUpgradableNodes(project) );

        // the redo puts every new node back, then the undo the old ones again
        undo.redo();
        for (const NodeUpgradeResult& result : results) {
            const NodePtr node = result.node.lock();
            ASSERT_TRUE( bool(node) ) << result.nodeName;
            EXPECT_TRUE( node->isActivated() ) << result.nodeName;
            EXPECT_EQ( 2, node->getMajorVersion() ) << result.nodeName;
        }
        EXPECT_FALSE( first->isActivated() || second->isActivated() || inner->isActivated() );
        EXPECT_EQ( project->getNodeByName("first"), project->getNodeByName("second")->getInput(0) );
        EXPECT_EQ( 2, group->getNodeByName("inner")->getMajorVersion() );
        EXPECT_FALSE( hasUpgradableNodes(project) );
        undo.undo();
        EXPECT_EQ( first, project->getNodeByName("first") );
        EXPECT_EQ( inner, group->getNodeByName("inner") );
        EXPECT_EQ( first, second->getInput(0) );
    }
    // the new nodes, out of the graph, are destroyed with the undo record
    EXPECT_EQ( nodeCount, project->getNodes().size() );
    EXPECT_EQ( innerCount, group->getNodes().size() );
    for (const NodeUpgradeResult& result : results) {
        const NodePtr node = result.node.lock();
        EXPECT_TRUE( !node || !node->isActivated() ) << result.nodeName;
    }
    EXPECT_EQ( 1, first->getMajorVersion() );
}

// The links and expressions of the other nodes that read the new node, made, changed or removed after the upgrade (from
// their settings panels, whose undo history is their own, or from Python), follow the undo and the redo: a link made
// to the new node, also to a parameter that the old node doesn't have, a link removed since, an expression edited or
// cleared since, and a link of one dimension made, since, to a knob that was an alias of a parameter of the other node
TEST(NodeUpgrade, UndoKeepsTheLinksAndExpressionsMadeSince)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    const NodePtr linker = createNamed(kNatronTestPluginMajors, 2, project, "linker");
    const NodePtr late = createNamed(kNatronTestPluginMajors, 2, project, "late");
    const NodePtr aliaser = createNamed(kNatronTestPluginMajors, 2, project, "aliaser");
    const NodePtr plainAliaser = createNamed(kNatronTestPluginMajors, 2, project, "plainAliaser");
    ASSERT_TRUE(old && linker && late && aliaser && plainAliaser);
    const KnobDoublePtr shared = doubleKnob(old, "shared");
    shared->setValue(3.);
    const KnobDoublePtr edited = doubleKnob(linker, "changedDefault");
    const KnobDoublePtr cleared = doubleKnob(linker, "slightlyChangedDefault");
    edited->setExpression(0, "old.shared.get() * 2", false, true);
    cleared->setExpression(0, "old.shared.get() + 1", false, true);
    const KnobIPtr unlinked = linker->getKnobByName("centre");
    ASSERT_TRUE( unlinked->slaveTo(0, old->getKnobByName("centre"), 0) );

    NodeUpgradeUndo undo;
    const NodeUpgradeResult result = upgradeNodeToLatestMajor(old, &undo);
    ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
    const NodePtr upgraded = result.node.lock();
    ASSERT_TRUE( bool(upgraded) );
    // after the upgrade: two links to the new node, one to a parameter that only it has, and the expressions changed
    const KnobIPtr lateShared = late->getKnobByName("shared");
    const KnobIPtr lateNew = late->getKnobByName("newInMajor2");
    ASSERT_TRUE( lateShared->slaveTo(0, upgraded->getKnobByName("shared"), 0) );
    ASSERT_TRUE( lateNew->slaveTo(0, upgraded->getKnobByName("newInMajor2"), 0) );
    edited->setExpression(0, "old.shared.get() * 3", false, true);
    cleared->clearExpression(0, true);
    ASSERT_EQ( upgraded->getKnobByName("centre"), unlinked->getMaster(0).second );
    unlinked->unSlave(0, true);
    // an alias of a parameter that only the new node has
    const KnobIPtr alias = aliaser->getKnobByName("newInMajor2");
    ASSERT_TRUE( alias->setKnobAsAliasOfThis(upgraded->getKnobByName("newInMajor2"), true) );
    const KnobIPtr plainAlias = plainAliaser->getKnobByName("newInMajor2");
    ASSERT_TRUE( plainAlias->setKnobAsAliasOfThis(upgraded->getKnobByName("newInMajor2"), true) );

    undo.undo();
    EXPECT_EQ( shared, lateShared->getMaster(0).second );
    // (the old node doesn't have it)
    EXPECT_FALSE( lateNew->getMaster(0).second );
    EXPECT_EQ( "old.shared.get() * 3", edited->getExpression(0) );
    std::string error;
    EXPECT_TRUE( edited->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 9., edited->getValue() );
    EXPECT_EQ( "", cleared->getExpression(0) );
    // the link removed after the upgrade stays removed
    EXPECT_FALSE( unlinked->getMaster(0).second );
    // the alias is gone with the parameter; its dimension is then linked to another node
    EXPECT_FALSE( alias->getAliasMaster() );
    ASSERT_TRUE( alias->slaveTo(0, linker->getKnobByName("newInMajor2"), 0) );
    EXPECT_FALSE( plainAlias->getAliasMaster() );

    undo.redo();
    EXPECT_FALSE( unlinked->getMaster(0).second );
    // the link made since wins over the alias, which would have replaced it
    EXPECT_EQ( linker->getKnobByName("newInMajor2"), alias->getMaster(0).second );
    EXPECT_FALSE( alias->getAliasMaster() );
    // an alias left alone since comes back with the parameter
    EXPECT_EQ( upgraded->getKnobByName("newInMajor2"), plainAlias->getAliasMaster() );
    EXPECT_EQ( upgraded->getKnobByName("shared"), lateShared->getMaster(0).second );
    EXPECT_EQ( upgraded->getKnobByName("newInMajor2"), lateNew->getMaster(0).second );
    EXPECT_EQ( "old.shared.get() * 3", edited->getExpression(0) );
    EXPECT_TRUE( edited->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( "", cleared->getExpression(0) );

    // and the link made while the old node was back follows the next redo
    undo.undo();
    const KnobIPtr lateCentre = late->getKnobByName("centre");
    ASSERT_TRUE( lateCentre->slaveTo(0, old->getKnobByName("centre"), 0) );
    undo.redo();
    EXPECT_EQ( upgraded->getKnobByName("centre"), lateCentre->getMaster(0).second );
}

// A node that doesn't support multi-resolution refuses an input of another size than its other inputs. The node that
// the new one replaces isn't one of them: a replacement by a node of another size is accepted, and so is its undo when
// the size changed since.
TEST(NodeUpgrade, ReplacementOfAnotherSizeKeepsAReaderWithoutMultiResolution)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr small = createNamed(kNatronTestPluginParamRoD, -1, project, "small");
    const NodePtr large = createNamed(kNatronTestPluginParamRoD, -1, project, "large");
    const NodePtr old = createNamed(PLUGINID_NATRON_DOT, -1, project, "old");
    const NodePtr reader = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "reader");
    ASSERT_TRUE(small && large && old && reader);
    doubleKnob(large, "size")->setValue(32.);
    ASSERT_TRUE( old->connectInput(small, 0) && reader->connectInput(old, 0) );
    ASSERT_TRUE( reader->replaceInput(large, 0) ) << "the only input";
    ASSERT_TRUE( reader->replaceInput(old, 0) );

    // the size of the new node changes after the replacement
    {
        NodeUpgradeUndo undo;
        QString reason;
        const NodePtr replaced = replaceNode(old, kNatronTestPluginMajors, -1, &undo, &reason);
        ASSERT_TRUE( bool(replaced) ) << reason.toStdString();
        ASSERT_EQ( replaced, reader->getInput(0) );
        ASSERT_TRUE( replaced->replaceInput( large, replaced->getInputNumberFromLabel("Source") ) );
        undo.undo();
        EXPECT_EQ( old, reader->getInput(0) );
    }

    // the new node has another size than the old one
    NodeUpgradeUndo undo;
    QString reason;
    const NodePtr replaced = replaceNode(small, kNatronTestPluginGenerator, -1, &undo, &reason);
    ASSERT_TRUE( bool(replaced) ) << reason.toStdString();
    EXPECT_EQ( replaced, old->getInput(0) );
    const NodePtr direct = replaceNode(old, kNatronTestPluginParamRoD, -1, &undo, &reason);
    ASSERT_TRUE( bool(direct) ) << reason.toStdString();
    EXPECT_EQ( direct, reader->getInput(0) );

    // another input of another size is still refused
    EXPECT_FALSE( reader->connectInput(large, 1) );
}

// The same where the reader reads the node on both inputs: each input is compared with the other, which still reads the old
// node when the first one moves. Both move, or none.
TEST(NodeUpgrade, ReplacementOfAnotherSizeKeepsBothInputsOfAReader)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr small = createNamed(kNatronTestPluginParamRoD, -1, project, "small");
    const NodePtr large = createNamed(kNatronTestPluginParamRoD, -1, project, "large");
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    const NodePtr reader = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "reader");
    ASSERT_TRUE(small && large && old && reader);
    doubleKnob(large, "size")->setValue(32.);
    doubleKnob(old, "shared")->setValue(32.); // 32x32 once upgraded
    const auto bothRead = [&reader](const NodePtr& node) {
        return (reader->getInput(0) == node) && (reader->getInput(1) == node);
    };
    ASSERT_TRUE( old->connectInput(small, old->getInputNumberFromLabel("Source")) );
    ASSERT_TRUE( reader->connectInput(old, 0) && reader->connectInput(old, 1) );
    // one of the two inputs only: refused, the other one keeps its size
    ASSERT_FALSE( reader->replaceInput(large, 0) );
    ASSERT_TRUE( bothRead(old) );

    {
        SCOPED_TRACE("an upgrade that changes the size, its undo and its redo");
        NodeUpgradeUndo undo;
        const NodeUpgradeResult result = upgradeNodeToLatestMajor(old, &undo);
        ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
        EXPECT_TRUE( bothRead( result.node.lock() ) );
        undo.undo();
        EXPECT_TRUE( bothRead(old) );
        undo.redo();
        EXPECT_TRUE( bothRead( result.node.lock() ) );
        undo.undo();
    }
    for (int i = 0; i < 2; ++i) { // (whatever the checks above found)
        ignore_result( reader->disconnectInput(i) );
    }
    ASSERT_TRUE( reader->connectInput(old, 0) && reader->connectInput(old, 1) );
    {
        SCOPED_TRACE("the size of the new node changes after the replacement");
        NodeUpgradeUndo undo;
        QString reason;
        const NodePtr replaced = replaceNode(old, PLUGINID_NATRON_DOT, -1, &undo, &reason);
        ASSERT_TRUE( bool(replaced) ) << reason.toStdString();
        ASSERT_TRUE( bothRead(replaced) );
        ASSERT_TRUE( replaced->replaceInput(large, 0) );
        undo.undo();
        EXPECT_TRUE( bothRead(old) );
    }
    for (int i = 0; i < 2; ++i) {
        ignore_result( reader->disconnectInput(i) );
    }
    ASSERT_TRUE( reader->connectInput(old, 0) && reader->connectInput(old, 1) );
    {
        SCOPED_TRACE("a new node of another size");
        NodeUpgradeUndo undo;
        QString reason;
        const NodePtr replaced = replaceNode(old, kNatronTestPluginGenerator, -1, &undo, &reason);
        EXPECT_TRUE( bool(replaced) ) << reason.toStdString();
        if (replaced) {
            EXPECT_TRUE( bothRead(replaced) );
            undo.undo();
        }
        EXPECT_TRUE( bothRead(old) );
    }
    {
        SCOPED_TRACE("a refused replacement of a node that the reader wouldn't accept again");
        doubleKnob(small, "left")->setValue(4.); // an image that doesn't start at 0, for old and for the new node
        NodeUpgradeUndo undo;
        QString reason;
        EXPECT_FALSE( bool( replaceNode(old, PLUGINID_NATRON_DOT, -1, &undo, &reason) ) );
        EXPECT_TRUE( bothRead(old) );
        // the new node only is accepted, and the undo gives the old one back
        const NodePtr replaced = replaceNode(old, kNatronTestPluginGenerator, -1, &undo, &reason);
        ASSERT_TRUE( bool(replaced) ) << reason.toStdString();
        EXPECT_TRUE( bothRead(replaced) );
        undo.undo();
        EXPECT_TRUE( bothRead(old) );
    }
}

// The same where the reader reads the node, and a Dot that reads the node too. The reader comes first among the outputs of
// the node, so that the Dot still has the old size when the new node is compared with it.
TEST(NodeUpgrade, ReplacementOfAnotherSizeKeepsAReaderAndTheDotThatItReads)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    for (bool upgrade : { false, true }) {
        SCOPED_TRACE( ::testing::Message() << "upgrade " << upgrade );
        const NatronTest::ProjectResetScope reset;
        const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        const NodePtr small = createNamed(kNatronTestPluginParamRoD, -1, project, "small");
        const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
        const NodePtr dot = createNamed(PLUGINID_NATRON_DOT, -1, project, "dot");
        const NodePtr reader = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "reader");
        ASSERT_TRUE(small && old && dot && reader);
        doubleKnob(old, "shared")->setValue(32.); // 32x32 once upgraded
        ASSERT_TRUE( old->connectInput(small, old->getInputNumberFromLabel("Source")) );
        ASSERT_TRUE( dot->connectInput(small, 0) && reader->connectInput(old, 0) && reader->connectInput(dot, 1) );
        ASSERT_TRUE( dot->replaceInput(old, 0) );
        ASSERT_EQ( reader, old->getGuiOutputLinks().front().first );
        const auto read = [&](const NodePtr& node) {
            return (reader->getInput(0) == node) && (reader->getInput(1) == dot) && (dot->getInput(0) == node);
        };

        NodeUpgradeUndo undo;
        QString reason;
        NodePtr newNode;
        if (upgrade) {
            newNode = upgradeNodeToLatestMajor(old, &undo).node.lock();
        } else {
            newNode = replaceNode(old, kNatronTestPluginGenerator, -1, &undo, &reason);
        }
        EXPECT_TRUE( bool(newNode) ) << reason.toStdString();
        if (!newNode) {
            continue;
        }
        EXPECT_TRUE( read(newNode) );
        undo.undo();
        EXPECT_TRUE( read(old) );
        undo.redo();
        EXPECT_TRUE( read(newNode) );
    }
}

// An upgrade that changes the size disconnects a reader without multi-resolution whose other input keeps its size, and
// reports it; the undo connects it again, and the redo disconnects it again.
TEST(NodeUpgrade, UpgradeOfAnotherSizeReportsTheReaderThatRefusesIt)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    for (bool all : { false, true }) {
        SCOPED_TRACE( ::testing::Message() << "all " << all );
        const NatronTest::ProjectResetScope reset;
        const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        const NodePtr small = createNamed(kNatronTestPluginParamRoD, -1, project, "small");
        const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
        const NodePtr reader = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "reader");
        ASSERT_TRUE(small && old && reader);
        doubleKnob(old, "shared")->setValue(32.); // 32x32 once upgraded
        ASSERT_TRUE( old->connectInput(small, old->getInputNumberFromLabel("Source")) );
        ASSERT_TRUE( reader->connectInput(old, 0) && reader->connectInput(small, 1) );

        NodeUpgradeUndo undo;
        const NodeUpgradeResult result = all ? upgradeNodesToLatestMajors(project, &undo).front() : upgradeNodeToLatestMajor(old, &undo);
        ASSERT_TRUE(result.upgraded) << result.reason.toStdString();
        EXPECT_FALSE( reader->getInput(0) );
        EXPECT_EQ( (std::vector<std::string> { "reader.Source (old)" }), result.inputsNotReconnected );
        for (int i = 0; i < 2; ++i) {
            undo.undo();
            EXPECT_EQ( old, reader->getInput(0) );
            undo.redo();
            EXPECT_FALSE( reader->getInput(0) );
            EXPECT_EQ( small, reader->getInput(1) );
        }
    }
}

// The upgrade of all the nodes, two of which change to the same size: the readers without multi-resolution of both (one
// reads the second through a Dot) refuse the first while the second is still small, and read both in the end.
TEST(NodeUpgrade, UpgradeOfAllNodesKeepsTheReadersOfTwoNodesOfAnotherSize)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors, kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr small = createNamed(kNatronTestPluginParamRoD, -1, project, "small");
    const NodePtr first = createNamed(kNatronTestPluginMajors, 1, project, "first");
    const NodePtr second = createNamed(kNatronTestPluginMajors, 1, project, "second");
    const NodePtr dot = createNamed(PLUGINID_NATRON_DOT, -1, project, "dot");
    const NodePtr direct = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "direct");
    const NodePtr throughDot = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "throughDot");
    ASSERT_TRUE(small && first && second && dot && direct && throughDot);
    for (const NodePtr& node : { first, second }) {
        doubleKnob(node, "shared")->setValue(32.); // 32x32 once upgraded
        ASSERT_TRUE( node->connectInput(small, node->getInputNumberFromLabel("Source")) );
    }
    ASSERT_TRUE( dot->connectInput(second, 0) );
    ASSERT_TRUE( direct->connectInput(first, 0) && direct->connectInput(second, 1) );
    ASSERT_TRUE( throughDot->connectInput(first, 0) && throughDot->connectInput(dot, 1) );
    const auto read = [&](const NodePtr& one, const NodePtr& two) {
        return (direct->getInput(0) == one) && (direct->getInput(1) == two) && (throughDot->getInput(0) == one) &&
               (throughDot->getInput(1) == dot) && (dot->getInput(0) == two);
    };

    NodeUpgradeUndo undo;
    const std::list<NodeUpgradeResult> results = upgradeNodesToLatestMajors(project, &undo);
    ASSERT_EQ( 2u, results.size() );
    const NodePtr newFirst = results.front().node.lock();
    const NodePtr newSecond = results.back().node.lock();
    EXPECT_TRUE( read(newFirst, newSecond) );
    for (const NodeUpgradeResult& result : results) {
        EXPECT_TRUE( result.inputsNotReconnected.empty() ) << describeNodeUpgrade(result).toStdString();
    }
    undo.undo();
    EXPECT_TRUE( read(first, second) );
    undo.redo();
    EXPECT_TRUE( read(newFirst, newSecond) );
}

// "Replace With..." refused by one reader, once another one has accepted the new node: that one reads the old node again,
// even if it would refuse it now.
TEST(NodeUpgrade, RefusedReplacementLeavesTheOtherReaders)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamRoD, kNatronTestPluginPairFetcherNoMultiResolution }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr old = createNamed(kNatronTestPluginParamRoD, -1, project, "old");
    const NodePtr other = createNamed(kNatronTestPluginParamRoD, -1, project, "other");
    const NodePtr accepts = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "accepts");
    const NodePtr refuses = createNamed(kNatronTestPluginPairFetcherNoMultiResolution, -1, project, "refuses");
    ASSERT_TRUE(old && other && accepts && refuses);
    ASSERT_TRUE( accepts->connectInput(old, 0) && refuses->connectInput(old, 0) && refuses->connectInput(other, 1) );
    doubleKnob(old, "left")->setValue(4.); // its image doesn't start at 0 any more

    NodeUpgradeUndo undo;
    QString reason;
    EXPECT_FALSE( bool( replaceNode(old, kNatronTestPluginGenerator, -1, &undo, &reason) ) );
    EXPECT_EQ( old, accepts->getInput(0) );
    EXPECT_EQ( old, refuses->getInput(0) );
    EXPECT_EQ( other, refuses->getInput(1) );
}

// An upgrade inside a Group, by the upgrade of the whole project (one undo record, in the history of the main graph):
// the new node is deleted in the graph of the Group (in its own history), then the upgrades are undone. That upgrade is
// left as it is, the old node out of the graph: when the deletion is undone, one node has the name. The record doesn't
// destroy a deleted node, which the deletion's undo keeps, but its old node.
TEST(NodeUpgrade, UndoLeavesANodeDeletedOutsideTheRecord)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr top = createNamed(kNatronTestPluginMajors, 1, project, "top");
    const NodePtr groupNode = createNamed(PLUGINID_NATRON_GROUP, -1, project, "group");
    ASSERT_TRUE(top && groupNode);
    const NodeCollectionPtr group = std::dynamic_pointer_cast<NodeCollection>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    const NodePtr inner = createNamed(kNatronTestPluginMajors, 1, group, "inner");
    ASSERT_TRUE(inner);

    NodePtr newInner;
    {
        NodeUpgradeUndo undo;
        ASSERT_EQ( 2U, upgradeNodesToLatestMajors(project, &undo).size() );
        newInner = group->getNodeByName("inner");
        ASSERT_TRUE( newInner && (newInner != inner) );
        // deleted in the graph of the Group, as its Delete does
        newInner->deactivate(NodesList(), true, false, true, false);
        EXPECT_FALSE( group->getNodeByName("inner") );

        undo.undo();
        EXPECT_EQ( top, project->getNodeByName("top") );
        EXPECT_FALSE( inner->isActivated() );
        EXPECT_FALSE( group->getNodeByName("inner") );
        // the deletion undone
        newInner->activate(NodesList(), true, false);
        EXPECT_EQ( newInner, group->getNodeByName("inner") );
        EXPECT_FALSE( inner->isActivated() );

        undo.redo();
        EXPECT_EQ( 2, project->getNodeByName("top")->getMajorVersion() );
        EXPECT_EQ( newInner, group->getNodeByName("inner") );
        EXPECT_FALSE( inner->isActivated() );

        // deleted again, and the record goes with the deleted node still out of the graph
        newInner->deactivate(NodesList(), true, false, true, false);
    }
    EXPECT_EQ( 2, project->getNodeByName("top")->getMajorVersion() );
    const NodesList innerNodes = group->getNodes();
    EXPECT_NE( innerNodes.end(), std::find(innerNodes.begin(), innerNodes.end(), newInner) )
            << "the record destroyed the node that a deletion took out";
    EXPECT_EQ( innerNodes.end(), std::find(innerNodes.begin(), innerNodes.end(), inner) )
            << "the record kept the old node";
}

// A record held across a project reset (in the GUI, the nodes are destroyed before the undo history is cleared): its
// destruction then has nothing to do
TEST(NodeUpgrade, UndoRecordOutlivesAProjectReset)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMajors }) ) {
        return;
    }
    const NatronTest::ProjectResetScope reset;
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr old = createNamed(kNatronTestPluginMajors, 1, project, "old");
    ASSERT_TRUE(old);
    std::unique_ptr<NodeUpgradeUndo> undo = std::make_unique<NodeUpgradeUndo>();
    ASSERT_TRUE( upgradeNodeToLatestMajor(old, undo.get()).upgraded );
    project->resetProject();
    EXPECT_TRUE( project->getNodes().empty() );
    undo.reset();
    EXPECT_TRUE( project->getNodes().empty() );
}
