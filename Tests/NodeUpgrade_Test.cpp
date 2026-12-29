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
#include <list>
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
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "typeChanged (type Double in version 2, Int in version 1)") ) << join(result.paramsNotCarriedOver);
    EXPECT_TRUE( contains(result.paramsNotCarriedOver, "dimensionsChanged (2 dimensions in version 2, 1 in version 1, at its default)") ) << join(result.paramsNotCarriedOver);
    EXPECT_EQ( (std::vector<std::string> { "newInMajor2" }), result.newParams );
    EXPECT_EQ( "old (Majors, net.natron.test.Majors): upgraded from version 1 to version 2.\n"
               "    Parameters not carried over: onlyInMajor1 (not in version 2); typeChanged (type Double in version 2, Int in version 1); dimensionsChanged (2 dimensions in version 2, 1 in version 1, at its default); "
               "menuLostDefault (its default option c is not in version 2, at its default)\n"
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
    EXPECT_EQ( "a", std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("menuChangedDefault") )->getActiveEntry().id );
    EXPECT_EQ( "b", std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("menuFilledLater") )->getActiveEntry().id );
    const NodePtr loadedLinker = project->getNodeByName("linker");
    ASSERT_TRUE( bool(loadedLinker) );
    EXPECT_EQ( doubleKnob(loaded, "shared"), loadedLinker->getKnobByName("shared")->getMaster(0).second );
    EXPECT_EQ( 16., doubleKnob(loadedLinker, "changedDefault")->getValueAtTime(11, 0) );
    EXPECT_EQ( loaded, project->getNodeByName("down")->getInput(0) );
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
        "assert report.getLinksNotRestored() == []\n"
        "assert report.getInputsNotReconnected() == []\n"
        "new = report.getNode()\n"
        "assert new == " + app_ + ".getNode('a')\n"
        "assert new.getPluginMajorVersion() == 2\n"
        "assert new.getParam('shared').getValue() == 5.\n"
        "assert new.getParam('changedDefault').getValue() == 1.\n"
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
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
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
