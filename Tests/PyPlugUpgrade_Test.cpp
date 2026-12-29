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

// Upgrading a PyPlug node to the latest installed version of its PyPlug (#2994, Engine/NodeUpgrade.h): the script of
// the new version makes the new node and its nodes; the new node gets the old one's name, connections and the values
// of the user parameters that the new version has with the same type; the expressions of other nodes that read the
// old node read the new one; upgradeInstance(app, group, fromVersion, old) of the new version's Ext file carries a
// renamed parameter over. A project keeps a PyPlug node at the version it saved (#2950), and nothing upgraded it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h" // PLUGINID_NATRON_*
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeUpgrade.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kPluginID = "net.natron.test.PyPlugUpgrade";

// Version 1: parameters amount, blurSize (renamed size, in 2 dimensions, in version 2), gone (not in version 2),
// kept (an Int, a String in version 2), byDefault (whose default is 2 in version 2), linkSrc, linkDst and fromInner,
// and a Dot madeByV1
const char* const kVersion1Head =
    "import NatronEngine\n"
    "def getPluginID():\n"
    "    return 'net.natron.test.PyPlugUpgrade'\n"
    "def getLabel():\n"
    "    return 'PyPlugUpgrade'\n"
    "def getVersion():\n"
    "    return 1\n"
    "def createInstance(app, group):\n"
    "    import builtins\n"
    "    if getattr(builtins, '_natronTestBreakVersion1', False):\n"
    "        raise RuntimeError('version 1 is broken')\n"
    "    group.createDoubleParam('amount', 'Amount')\n"
    "    group.createDoubleParam('blurSize', 'Blur Size')\n"
    "    group.createIntParam('gone', 'Gone')\n"
    "    group.createIntParam('kept', 'Kept')\n"
    "    byDefault = group.createIntParam('byDefault', 'By Default')\n"
    "    byDefault.setDefaultValue(1)\n"
    "    byDefault.restoreDefaultValue()\n"
    "    group.createDoubleParam('linkSrc', 'Link Source')\n"
    "    group.createDoubleParam('linkDst', 'Link Destination')\n"
    "    group.createDoubleParam('fromInner', 'From Inner')\n"
    "    pass\n";

// Version 2, with its Ext file: amount, size, kept as a String, byDefault, linkSrc, linkDst, fromInner, added, and the
// parameters that upgradeInstance() sets
const char* const kVersion2Head =
    "import NatronEngine\n"
    "import sys\n"
    "try:\n"
    "    from PyPlugUpgrade_v2Ext import *\n"
    "except ImportError:\n"
    "    pass\n"
    "def getPluginID():\n"
    "    return 'net.natron.test.PyPlugUpgrade'\n"
    "def getLabel():\n"
    "    return 'PyPlugUpgrade'\n"
    "def getVersion():\n"
    "    return 2\n"
    "def createInstance(app, group):\n"
    "    group.createDoubleParam('amount', 'Amount')\n"
    "    group.createDouble2DParam('size', 'Size')\n"
    "    group.createStringParam('kept', 'Kept')\n"
    "    byDefault = group.createIntParam('byDefault', 'By Default')\n"
    "    byDefault.setDefaultValue(2)\n"
    "    byDefault.restoreDefaultValue()\n"
    "    group.createDoubleParam('linkSrc', 'Link Source')\n"
    "    group.createDoubleParam('linkDst', 'Link Destination')\n"
    "    group.createDoubleParam('fromInner', 'From Inner')\n"
    "    group.createIntParam('added', 'Added')\n"
    "    group.createIntParam('upgradedFrom', 'Upgraded From')\n"
    "    group.createStringParam('oldName', 'Old Name')\n"
    "    pass\n";

// The script of a version: its head, then an Input, a Dot madeByV<version>, an Output, parameters shown and shown2
// (whose value the script sets, as an exported PyPlug does: 5 in version 1, 7 in version 2), aliases of the parameters
// aliased and aliased2 of a Dot aliasDot, toInner, which may be linked to the parameter x of a Dot sharedDot, scripted,
// whose expression the script sets (1+1 in version 1, 2+2 in version 2), a curve, and a curve curve2 of two points,
// whose second point the script moves in version 2
std::string
script(const char* head,
       int version)
{
    const std::string n = std::to_string(version);

    return std::string(head) +
           "    app.createNode('" + std::string(PLUGINID_NATRON_INPUT) + "', -1, group)\n"
           "    app.createNode('" + std::string(PLUGINID_NATRON_DOT) + "', -1, group).setScriptName('madeByV" + std::to_string(version) + "')\n"
           "    app.createNode('" + std::string(PLUGINID_NATRON_OUTPUT) + "', -1, group)\n"
           "    aliasDot = app.createNode('" + std::string(PLUGINID_NATRON_DOT) + "', -1, group)\n"
           "    aliasDot.setScriptName('aliasDot')\n"
           "    group.createIntParam('shown', 'Shown').setAsAlias( aliasDot.createIntParam('aliased', 'Aliased') )\n"
           "    shown2 = group.createIntParam('shown2', 'Shown 2')\n"
           "    shown2.setValue(" + std::string(version == 1 ? "5" : "7") + ")\n"
           "    shown2.setAsAlias( aliasDot.createIntParam('aliased2', 'Aliased 2') )\n"
           "    sharedDot = app.createNode('" + std::string(PLUGINID_NATRON_DOT) + "', -1, group)\n"
           "    sharedDot.setScriptName('sharedDot')\n"
           "    sharedDot.createIntParam('x', 'X')\n"
           "    group.createIntParam('toInner', 'To Inner')\n"
           "    group.createParametricParam('curve', 'Curve', 1)\n"
           "    curve2 = group.createParametricParam('curve2', 'Curve 2', 1)\n"
           "    curve2.addControlPoint(0, 0., 0.)\n"
           "    curve2.addControlPoint(0, 1., " + std::string(version == 1 ? "1." : "0.5") + ")\n"
           "    curve2.setDefaultCurvesFromCurrentCurves()\n"
           "    group.createDoubleParam('scripted', 'Scripted').setExpression('" + n + "+" + n + "', False)\n";
}

const char* const kVersion2Ext =
    "def upgradeInstance(app, group, fromVersion, old):\n"
    "    group.getParam('upgradedFrom').setValue(fromVersion)\n"
    "    group.getParam('oldName').setValue(old.getScriptName())\n"
    "    if fromVersion == 1:\n"
    "        s = old.getParam('blurSize').getValue()\n"
    "        group.getParam('size').setValue(s, 0)\n"
    "        group.getParam('size').setValue(s, 1)\n";

// Writes versions 1 and 2 of the PyPlug, version 2 with its Ext file, into dir, and registers them
bool
installVersions(const QString& dir,
                NatronTest::ScopedPyPlugTestEnv& env)
{
    return NatronTest::writeFile( dir + QString::fromUtf8("PyPlugUpgrade.py"), QByteArray( script(kVersion1Head, 1).c_str() ) ) &&
           NatronTest::writeFile( dir + QString::fromUtf8("PyPlugUpgrade_v2.py"), QByteArray( script(kVersion2Head, 2).c_str() ) ) &&
           NatronTest::writeFile( dir + QString::fromUtf8("PyPlugUpgrade_v2Ext.py"), kVersion2Ext ) &&
           env.registerPyPlug(kPluginID, "PyPlugUpgrade", false, 1) && env.registerPyPlug(kPluginID, "PyPlugUpgrade_v2", false, 2);
}

NodePtr
createNamed(const std::string& pluginID,
            int major,
            const std::string& name)
{
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major, 0);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    NodePtr node = app->createNode(args);
    if (node) {
        node->setScriptName(name);
    }

    return node;
}

// Deactivates a plug-in while it lives
class PluginDeactivated
{
public:
    explicit PluginDeactivated(Plugin* plugin)
        : _plugin(plugin)
    {
        _plugin->setActivated(false);
    }

    ~PluginDeactivated()
    {
        _plugin->setActivated(true);
    }

    PluginDeactivated(const PluginDeactivated&) = delete;
    PluginDeactivated& operator=(const PluginDeactivated&) = delete;

private:
    Plugin* _plugin;
};

bool
startsWithOneOf(const std::vector<std::string>& list,
                const std::string& prefix)
{
    return std::any_of( list.begin(), list.end(), [&prefix](const std::string & s) { return s.compare(0, prefix.size(), prefix) == 0; } );
}
} // anonymous namespace

// A node of version 1 between two Dots, with values and an expression of another node that reads it, upgraded to
// version 2
TEST(PyPlugUpgrade, UpgradesToTheInstalledVersion)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( installVersions(dir, env) );

    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr src = createNamed(PLUGINID_NATRON_DOT, -1, "src");
    const NodePtr old = createNamed(kPluginID, 1, "old");
    const NodePtr down = createNamed(PLUGINID_NATRON_DOT, -1, "down");
    const NodePtr reader = createNamed(kPluginID, 2, "reader");
    ASSERT_TRUE(src && old && down && reader);
    ASSERT_EQ( 1, old->getMajorVersion() );
    ASSERT_TRUE( old->connectInput(src, 0) );
    ASSERT_TRUE( down->connectInput(old, 0) );
    std::dynamic_pointer_cast<KnobDouble>( old->getKnobByName("amount") )->setValue(3.5);
    std::dynamic_pointer_cast<KnobDouble>( old->getKnobByName("blurSize") )->setValue(4.);
    std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("gone") )->setValue(5);
    std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("kept") )->setValue(6);
    ASSERT_TRUE( std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("shown") ) );
    std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("shown") )->setValue(9);
    ASSERT_EQ( 1, std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("byDefault") )->getValue() );
    // a link between two of its parameters, and an expression that reads a node that only version 1 makes
    std::dynamic_pointer_cast<KnobDouble>( old->getKnobByName("linkSrc") )->setValue(8.);
    ASSERT_TRUE( old->getKnobByName("linkDst")->slaveTo( 0, old->getKnobByName("linkSrc"), 0 ) );
    const KnobDoublePtr fromInner = std::dynamic_pointer_cast<KnobDouble>( old->getKnobByName("fromInner") );
    ASSERT_TRUE(fromInner);
    fromInner->setExpression(0, "len(thisNode.getNode('madeByV1').getScriptName())", false, true);
    EXPECT_DOUBLE_EQ( 8., fromInner->getValue() );
    // a link to a node inside it that version 2 also makes, its label, and a node setting
    NodeGroup* oldGroup = old->isEffectGroup();
    ASSERT_TRUE( oldGroup && oldGroup->getNodeByName("sharedDot") );
    ASSERT_TRUE( old->getKnobByName("toInner")->slaveTo( 0, oldGroup->getNodeByName("sharedDot")->getKnobByName("x"), 0 ) );
    old->setLabel("My label");
    // a curve that the user edited
    const KnobParametricPtr curve = std::dynamic_pointer_cast<KnobParametric>( old->getKnobByName("curve") );
    ASSERT_TRUE(curve);
    ASSERT_EQ( eStatusOK, curve->deleteAllControlPoints(eValueChangedReasonUserEdited, 0) );
    ASSERT_EQ( eStatusOK, curve->addControlPoint(eValueChangedReasonUserEdited, 0, 0., 0.) );
    ASSERT_EQ( eStatusOK, curve->addControlPoint(eValueChangedReasonUserEdited, 0, 0.5, 0.25) );
    ASSERT_EQ( eStatusOK, curve->addControlPoint(eValueChangedReasonUserEdited, 0, 1., 1.) );
    old->setNodeDisabled(true);
    // left as version 1 made it: shown2 (5) and scripted (1+1)
    ASSERT_EQ( 5, std::dynamic_pointer_cast<KnobInt>( old->getKnobByName("shown2") )->getValue() );
    ASSERT_EQ( "1+1", old->getKnobByName("scripted")->getExpression(0) );
    const KnobDoublePtr readerAmount = std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("amount") );
    ASSERT_TRUE(readerAmount);
    readerAmount->setExpression(0, "old.amount.get() * 2", false, true);
    EXPECT_DOUBLE_EQ( 7., readerAmount->getValue() );

    const NodeUpgradeResult report = upgradeNodeToLatestMajor(old);
    const std::string description = describeNodeUpgrade(report).toStdString();
    ASSERT_TRUE(report.upgraded) << description;
    EXPECT_TRUE( report.upgradeInstanceError.empty() ) << description;
    EXPECT_EQ(1, report.oldMajor);
    EXPECT_EQ(2, report.newMajor);
    const NodePtr upgraded = report.node.lock();
    ASSERT_TRUE(upgraded);
    EXPECT_NE( upgraded.get(), old.get() );
    EXPECT_EQ( "old", upgraded->getScriptName() );
    EXPECT_EQ( 2, upgraded->getMajorVersion() );
    EXPECT_TRUE( upgraded->isPyPlug() );
    EXPECT_FALSE( upgraded->isPyPlugFromSavedGroup() );
    // the nodes inside it are those of version 2
    NodeGroup* group = upgraded->isEffectGroup();
    ASSERT_TRUE(group);
    EXPECT_TRUE( group->getNodeByName("madeByV2") ) << description;
    EXPECT_FALSE( group->getNodeByName("madeByV1") ) << description;
    // the value of a parameter that both versions have; the one that upgradeInstance() carried over, and its arguments
    EXPECT_DOUBLE_EQ( 3.5, std::dynamic_pointer_cast<KnobDouble>( upgraded->getKnobByName("amount") )->getValue() );
    const KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( upgraded->getKnobByName("size") );
    ASSERT_TRUE(size);
    EXPECT_DOUBLE_EQ( 4., size->getValue(0) );
    EXPECT_DOUBLE_EQ( 4., size->getValue(1) );
    // an alias of a parameter of an inner node, which the script of version 2 made: the value, and the alias
    EXPECT_EQ( 9, std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("shown") )->getValue() );
    const NodePtr aliasDot = group->getNodeByName("aliasDot");
    ASSERT_TRUE(aliasDot);
    EXPECT_EQ( 9, std::dynamic_pointer_cast<KnobInt>( aliasDot->getKnobByName("aliased") )->getValue() );
    EXPECT_TRUE( ( upgraded->getKnobByName("shown")->getAliasMaster() == aliasDot->getKnobByName("aliased") ) ||
                 ( aliasDot->getKnobByName("aliased")->getAliasMaster() == upgraded->getKnobByName("shown") ) ) << "the alias of the script is kept";
    EXPECT_EQ( 1, std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("upgradedFrom") )->getValue() );
    EXPECT_EQ( "old", std::dynamic_pointer_cast<KnobString>( upgraded->getKnobByName("oldName") )->getValue() );
    // the parameters that version 2 lacks, or has with another type, and the new ones
    EXPECT_TRUE( startsWithOneOf(report.paramsNotCarriedOver, "gone (") ) << description;
    EXPECT_TRUE( startsWithOneOf(report.paramsNotCarriedOver, "kept (") ) << description;
    EXPECT_TRUE( startsWithOneOf(report.paramsNotCarriedOver, "blurSize (") ) << description;
    EXPECT_TRUE( startsWithOneOf(report.newParams, "added") ) << description;
    // a parameter left at its default gets the default of version 2, and is listed
    EXPECT_EQ( 2, std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("byDefault") )->getValue() );
    EXPECT_FALSE( upgraded->getKnobByName("byDefault")->hasModifications() );
    // and so do an alias whose value version 2's script sets, and a parameter whose expression it sets
    EXPECT_EQ( 7, std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("shown2") )->getValue() );
    EXPECT_EQ( "2+2", upgraded->getKnobByName("scripted")->getExpression(0) );
    std::vector<std::string> defaultsChanged = report.defaultsChanged;
    std::sort( defaultsChanged.begin(), defaultsChanged.end() );
    const std::vector<std::string> expectedDefaults = {
        "byDefault (1 in version 1, 2 in version 2)",
        "curve2 (curve[0 0 0 1 2; 1 1 1 0 2] in version 1, curve[0 0 0 0.5 2; 1 0.5 0.5 0 2] in version 2)",
        "scripted (expression 1+1 in version 1, expression 2+2 in version 2)",
        "shown2 (5 in version 1, 7 in version 2)"
    };
    EXPECT_EQ(expectedDefaults, defaultsChanged) << description;
    // the edited curve
    const KnobParametricPtr newCurve = std::dynamic_pointer_cast<KnobParametric>( upgraded->getKnobByName("curve") );
    ASSERT_TRUE(newCurve);
    int nPoints = 0;
    ASSERT_EQ( eStatusOK, newCurve->getNControlPoints(0, &nPoints) );
    EXPECT_EQ(3, nPoints) << description;
    double atHalf = 0.;
    ASSERT_EQ( eStatusOK, newCurve->getValue(0, 0.5, &atHalf) );
    EXPECT_DOUBLE_EQ(0.25, atHalf);
    // the label and the settings of the node
    EXPECT_EQ( "My label", upgraded->getLabel() );
    EXPECT_TRUE( upgraded->isNodeDisabled() );
    // the link between its parameters links those of the new node; the expression that reads a node of version 1 is
    // the only one listed
    EXPECT_EQ( upgraded->getKnobByName("linkSrc"), upgraded->getKnobByName("linkDst")->getMaster(0).second );
    EXPECT_DOUBLE_EQ( 8., std::dynamic_pointer_cast<KnobDouble>( upgraded->getKnobByName("linkDst") )->getValue() );
    const NodePtr sharedDot = group->getNodeByName("sharedDot");
    ASSERT_TRUE(sharedDot);
    EXPECT_EQ( sharedDot->getKnobByName("x"), upgraded->getKnobByName("toInner")->getMaster(0).second );
    ASSERT_EQ( 1u, report.linksNotRestored.size() ) << description;
    EXPECT_TRUE( startsWithOneOf(report.linksNotRestored, "old.fromInner: ") ) << description;
    EXPECT_NE( std::string::npos, description.find("nodes inside it") ) << description;
    // its connections, and the expression of the other node, which reads the new node
    // (the connections themselves: getInput() of a node fed by a group gives the node that its Output node reads)
    EXPECT_EQ( src, upgraded->getRealInput(0) );
    EXPECT_EQ( upgraded, down->getRealInput(0) );
    std::dynamic_pointer_cast<KnobDouble>( upgraded->getKnobByName("amount") )->setValue(1.5);
    EXPECT_DOUBLE_EQ( 3., readerAmount->getValue() );

    // a node of the latest version is left as it is
    const NodeUpgradeResult same = upgradeNodeToLatestMajor(upgraded);
    EXPECT_FALSE(same.upgraded);
    EXPECT_EQ( upgraded, same.node.lock() );

    // App.upgradeAllNodes(), as NatronRenderer --upgrade-nodes runs it, upgrades a PyPlug node too
    const NodePtr another = createNamed(kPluginID, 1, "another");
    ASSERT_TRUE(another);
    std::string err;
    const std::string app = appPTR->getTopLevelInstance()->getAppIDString();
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("_natronTestReports = " + app + ".upgradeAllNodes()\n"
                                                                                  "assert [r.getNodeName() for r in _natronTestReports if r.isUpgraded()] == ['another'], "
                                                                                  "[r.getDescription() for r in _natronTestReports]\n"
                                                                                  "assert " + app + ".another.getPluginMajorVersion() == 2\n"
                                                                                  "del _natronTestReports\n", &err, 0) ) << err;

    project->resetProject();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.modules.pop('PyPlugUpgrade_v2Ext', None)\n", &err, 0) ) << err;
}

// Without the old version installed, nothing tells what the old version made: a parameter at its default gets the new
// default, an alias keeps its value (its default is not the value that the script set), and an expression that the
// new version's script sets is kept, the old one being listed
TEST(PyPlugUpgrade, WithoutTheOldVersion)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( installVersions(tmpDir.path() + QLatin1Char('/'), env) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr old = createNamed(kPluginID, 1, "old");
    ASSERT_TRUE( old && (old->getMajorVersion() == 1) );
    Plugin* version1 = appPTR->getPluginBinary(QString::fromUtf8(kPluginID), 1, -1, false);
    ASSERT_TRUE( version1 && (version1->getMajorVersion() == 1) );
    NodeUpgradeResult report;
    {
        // (activated again on any path, for the next tests)
        const PluginDeactivated deactivated(version1);
        report = upgradeNodeToLatestMajor(old);
    }
    const std::string description = describeNodeUpgrade(report).toStdString();
    ASSERT_TRUE(report.upgraded) << description;
    const NodePtr upgraded = report.node.lock();
    ASSERT_TRUE(upgraded);
    EXPECT_EQ( 2, std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("byDefault") )->getValue() );
    EXPECT_EQ( 5, std::dynamic_pointer_cast<KnobInt>( upgraded->getKnobByName("shown2") )->getValue() );
    EXPECT_EQ( "2+2", upgraded->getKnobByName("scripted")->getExpression(0) );
    EXPECT_TRUE( startsWithOneOf(report.linksNotRestored, "old.scripted: expression 1+1 isn't carried over: version 2 sets expression 2+2") )
            << description;
    // the parameters at their defaults, curves included (curve is the same in both versions), get the new defaults
    std::vector<std::string> defaultsChanged = report.defaultsChanged;
    std::sort( defaultsChanged.begin(), defaultsChanged.end() );
    const std::vector<std::string> expectedDefaults = {
        "byDefault (1 in version 1, 2 in version 2)",
        "curve2 (curve[0 0 0 1 2; 1 1 1 0 2] in version 1, curve[0 0 0 0.5 2; 1 0.5 0.5 0 2] in version 2)"
    };
    EXPECT_EQ(expectedDefaults, defaultsChanged) << description;
    const KnobParametricPtr curve2 = std::dynamic_pointer_cast<KnobParametric>( upgraded->getKnobByName("curve2") );
    ASSERT_TRUE(curve2);
    double atOne = 0.;
    ASSERT_EQ( eStatusOK, curve2->getValue(0, 1., &atOne) );
    EXPECT_DOUBLE_EQ(0.5, atOne);

    project->resetProject();
    std::string err;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.modules.pop('PyPlugUpgrade_v2Ext', None)\n", &err, 0) ) << err;
}

// The old version is installed but its script fails for the node made to compare with: the upgrade goes on as without
// it, prints the error (no dialog for each node) and says so in the report
TEST(PyPlugUpgrade, OldVersionThatFails)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( installVersions(tmpDir.path() + QLatin1Char('/'), env) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr old = createNamed(kPluginID, 1, "old");
    ASSERT_TRUE( old && (old->getMajorVersion() == 1) );
    std::string err;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import builtins\nbuiltins._natronTestBreakVersion1 = True\n", &err, 0) ) << err;
    appPTR->clearErrorLog_mt_safe();
    NodeUpgradeResult report;
    std::string printed;
    {
        // (a dialog of a background app, as Tests, is printed: "ERROR: <title>: ...", or "[dialog dismissed] ...")
        const NatronTest::CaptureStream captureOut(std::cout);
        const NatronTest::CaptureStream captureErr(std::cerr);
        report = upgradeNodeToLatestMajor(old);
        printed = captureOut.text() + captureErr.text();
    }
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del builtins._natronTestBreakVersion1\n", &err, 0) ) << err;
    const std::string description = describeNodeUpgrade(report).toStdString();
    ASSERT_TRUE(report.upgraded) << description;
    EXPECT_TRUE(report.oldVersionNotCompared);
    EXPECT_NE( std::string::npos, description.find("Version 1 couldn't make a node to compare with") ) << description;
    EXPECT_NE( std::string::npos, printed.find("version 1 is broken") ) << printed;
    // and in the error log, as the report says
    EXPECT_EQ( 1, NatronTest::errorLogCount("version 1 is broken") );
    appPTR->clearErrorLog_mt_safe();
    EXPECT_EQ( std::string::npos, printed.find("ERROR: Group plugin creation error") ) << printed;
    EXPECT_EQ( std::string::npos, printed.find("[dialog dismissed] Group plugin creation error") ) << printed;
    // as without the old version
    const NodePtr upgraded = report.node.lock();
    ASSERT_TRUE(upgraded);
    EXPECT_EQ( "2+2", upgraded->getKnobByName("scripted")->getExpression(0) );

    project->resetProject();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.modules.pop('PyPlugUpgrade_v2Ext', None)\n", &err, 0) ) << err;
}

// The undo of the upgrade of a PyPlug node (NodeUpgradeUndo, the GUI's command, #2994): the old node comes back with
// the nodes that version 1 made inside it, its values and its connections, and the expression of another node reads
// it again; a redo puts the node of version 2 back
TEST(PyPlugUpgrade, UndoPutsTheOldVersionBack)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( installVersions(tmpDir.path() + QLatin1Char('/'), env) );
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const NodePtr src = createNamed(PLUGINID_NATRON_DOT, -1, "src");
    const NodePtr old = createNamed(kPluginID, 1, "old");
    const NodePtr down = createNamed(PLUGINID_NATRON_DOT, -1, "down");
    const NodePtr reader = createNamed(kPluginID, 2, "reader");
    ASSERT_TRUE(src && old && down && reader);
    ASSERT_TRUE( old->connectInput(src, 0) );
    ASSERT_TRUE( down->connectInput(old, 0) );
    const KnobDoublePtr amount = std::dynamic_pointer_cast<KnobDouble>( old->getKnobByName("amount") );
    ASSERT_TRUE(amount);
    amount->setValue(3.5);
    const KnobDoublePtr readerAmount = std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("amount") );
    ASSERT_TRUE(readerAmount);
    readerAmount->setExpression(0, "old.amount.get() * 2", false, true);
    EXPECT_TRUE( isNodeUpgradable(old) );

    NodeUpgradeUndo undo;
    const NodeUpgradeResult report = upgradeNodeToLatestMajor(old, &undo);
    ASSERT_TRUE(report.upgraded) << describeNodeUpgrade(report).toStdString();
    const NodePtr upgraded = report.node.lock();
    ASSERT_TRUE( upgraded && (upgraded != old) );
    EXPECT_EQ( upgraded, project->getNodeByName("old") );
    EXPECT_TRUE( upgraded->isEffectGroup()->getNodeByName("madeByV2") );

    undo.undo();
    EXPECT_EQ( old, project->getNodeByName("old") );
    EXPECT_EQ( 1, old->getMajorVersion() );
    EXPECT_FALSE( upgraded->isActivated() );
    // the nodes that version 1 made, back with it
    const NodePtr madeByV1 = old->isEffectGroup()->getNodeByName("madeByV1");
    ASSERT_TRUE(madeByV1);
    EXPECT_TRUE( madeByV1->isActivated() );
    EXPECT_EQ( src, old->getInput(0) );
    EXPECT_EQ( old, down->getRealInput(0) );
    EXPECT_DOUBLE_EQ( 3.5, amount->getValue() );
    std::string error;
    EXPECT_TRUE( readerAmount->isExpressionValid(0, &error) ) << error;
    amount->setValue(4.);
    EXPECT_DOUBLE_EQ( 8., readerAmount->getValue() );

    undo.redo();
    EXPECT_EQ( upgraded, project->getNodeByName("old") );
    EXPECT_FALSE( old->isActivated() );
    EXPECT_FALSE( madeByV1->isActivated() );
    EXPECT_EQ( src, upgraded->getInput(0) );
    EXPECT_EQ( upgraded, down->getRealInput(0) );
    EXPECT_TRUE( readerAmount->isExpressionValid(0, &error) ) << error;
    std::dynamic_pointer_cast<KnobDouble>( upgraded->getKnobByName("amount") )->setValue(5.);
    EXPECT_DOUBLE_EQ( 10., readerAmount->getValue() );
}
