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

// kOfxParamPropScriptName is "the name of a parameter in [host] scripts"; its default is the parameter's name
// (https://github.com/AcademySoftwareFoundation/openfx/blob/OFX_Release_1.5.1/include/ofxParam.h#L358-L367). When a
// plug-in sets one that differs from the name, Python uses it (#2939): the node's attribute, Effect.getParam() and
// Param.getScriptName(). The name still works (attribute, getParam() and expressions), and projects save the parameter
// under its name. A script name that Python can't use falls back to the name, with one warning per plug-in and
// parameter in the error log. The test plug-in is net.natron.test.ParamScriptName
// (Tests/OfxTestPlugin/NatronTestPluginScriptName.cpp).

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

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginParamScriptName "net.natron.test.ParamScriptName"

NATRON_NAMESPACE_USING

namespace {
// the messages of the error log
std::vector<std::string>
errorLog()
{
    std::list<LogEntry> entries;
    std::vector<std::string> messages;

    appPTR->getErrorLog_mt_safe(&entries);
    for (const LogEntry& entry : entries) {
        messages.push_back( entry.message.toStdString() );
    }

    return messages;
}

// what the first instance of the plug-in wrote to the error log: Natron warns once per plug-in and parameter. No
// other test creates this plug-in, and each test of this file calls this first, so that the first instance is created
// here whatever the order of the tests.
const std::string&
firstInstanceWarnings()
{
    static bool created = false;
    static std::string warnings;

    if (!created) {
        created = true;
        NatronTest::NodeScope nodes;
        const std::size_t before = errorLog().size();
        const NodePtr node = nodes.create(kNatronTestPluginParamScriptName);
        const std::vector<std::string> after = errorLog();
        for (std::size_t i = std::min( before, after.size() ); i < after.size(); ++i) {
            warnings += after[i] + '\n';
        }
        EXPECT_TRUE( bool(node) );
    }

    return warnings;
}

// runs script with n, the Python variable of node, and expects it to succeed
void
expectPython(const NodePtr& node,
             const std::string& script)
{
    const std::string declare = "n = " + node->getApp()->getAppIDString() + "." + node->getScriptName() + "\n";
    std::string error, output;

    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(declare + script + "del n\n", &error, &output) )
            << script << error << output;
}

double
value(const NodePtr& node,
      const std::string& name)
{
    const KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(name) );

    EXPECT_TRUE( bool(knob) ) << name;

    return knob ? knob->getValue() : 0.;
}
} // anonymous namespace

// "gain" (script name "amount") answers to both names, as an attribute and through getParam(), and getScriptName()
// returns "amount". "offset" has no script name. The others, whose script names Python can't use, keep their names,
// with one warning each on the first instance: "badName" ("not valid"), "keyword" ("lambda"), "collide" ("offset",
// the name of another param), "reserved" ("getParam", which stays the function), "twinA" and "twinB" (both "twin").
TEST(OfxParamScriptName, PythonUsesTheScriptName)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamScriptName }) ) {
        return;
    }
    const std::string& warnings = firstInstanceWarnings();
    const char* const fallbacks[][2] = {
        { "badName", "not valid" }, { "keyword", "lambda" }, { "collide", "offset" }, { "reserved", "getParam" },
        { "twinA", "twin" }, { "twinB", "twin" },
    };
    for (const auto& fallback : fallbacks) {
        const std::string line = std::string("the script name \"") + fallback[1] + "\" of the parameter \"" + fallback[0] + "\" ";
        EXPECT_NE( std::string::npos, warnings.find(line) ) << line << '\n' << warnings;
    }
    EXPECT_EQ( std::string::npos, warnings.find(" of the parameter \"gain\" ") ) << warnings;
    EXPECT_EQ( std::string::npos, warnings.find(" of the parameter \"offset\" ") ) << warnings;

    NatronTest::NodeScope nodes;
    const std::size_t before = errorLog().size();
    const NodePtr node = nodes.create(kNatronTestPluginParamScriptName);
    ASSERT_TRUE( bool(node) );
    const std::vector<std::string> after = errorLog();
    for (std::size_t i = std::min( before, after.size() ); i < after.size(); ++i) {
        EXPECT_EQ( std::string::npos, after[i].find("the script name") ) << after[i];
    }

    expectPython(node,
                 "n.amount.set(0.25)\n"
                 "assert n.gain.get() == 0.25, n.gain.get()\n"
                 "assert n.getParam('amount').get() == 0.25\n"
                 "assert n.getParam('gain').get() == 0.25\n"
                 "assert n.amount.getScriptName() == 'amount', n.amount.getScriptName()\n"
                 "assert n.getParam('gain').getScriptName() == 'amount'\n"
                 "assert 'amount' in [p.getScriptName() for p in n.getParams()]\n"
                 "assert n.offset.getScriptName() == 'offset'\n"
                 "assert n.getParam('offset').getLabel() == 'offset', n.getParam('offset').getLabel()\n"
                 "for name in ('badName', 'keyword', 'collide', 'reserved', 'twinA', 'twinB'):\n"
                 "    p = n.getParam(name)\n"
                 "    assert p is not None and p.getScriptName() == name, name\n"
                 "    assert getattr(n, name).getScriptName() == name, name\n"
                 "assert n.getParam('twin') is None and not hasattr(n, 'twin')\n"
                 "assert n.getParam('not valid') is None\n"
                 "assert callable(n.getParam)\n"
                 // a user param can't take the script name: createDoubleParam() returns the param that has it
                 "u = n.createDoubleParam('amount', 'Amount')\n"
                 "assert u is not None and u.get() == 0.25 and u.getScriptName() == 'amount'\n"
                 "u.set(0.5)\n"
                 "assert n.gain.get() == 0.5\n"
                 "del u\n");
    EXPECT_EQ( 0.5, value(node, "gain") );
    // the plug-in's documentation names the param by its script name
    EXPECT_TRUE( node->makeDocumentation(false).contains( QString::fromUtf8("amount") ) );
}

// A knob that gets the name of a script name after the node's Python attributes were declared (as a user param of an
// older project restored by a preset or a paste, which take the saved name as it is) takes the attribute: the script
// name falls back to the param's name.
TEST(OfxParamScriptName, LateCollisionFallsBack)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamScriptName }) ) {
        return;
    }
    firstInstanceWarnings();
    NatronTest::NodeScope nodes;
    const NodePtr node = nodes.create(kNatronTestPluginParamScriptName);
    ASSERT_TRUE( bool(node) );
    expectPython(node, "assert n.amount.getScriptName() == 'amount'\n");

    const KnobDoublePtr late = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("amount"), 1, false);
    ASSERT_TRUE( late && (late->getName() == "amount") );
    node->declarePythonFields();
    expectPython(node,
                 "n.amount.set(7)\n"
                 "n.gain.set(2)\n"
                 "assert n.getParam('amount').get() == 7, n.getParam('amount').get()\n"
                 "assert n.gain.getScriptName() == 'gain', n.gain.getScriptName()\n");
    EXPECT_EQ( 7., late->getValue() );
    EXPECT_EQ( 2., value(node, "gain") );
}

// Expressions reach a param by its script name and by its name.
TEST(OfxParamScriptName, ExpressionsUseBothNames)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamScriptName }) ) {
        return;
    }
    firstInstanceWarnings();
    NatronTest::NodeScope nodes;
    const NodePtr node = nodes.create(kNatronTestPluginParamScriptName);
    ASSERT_TRUE( bool(node) );

    expectPython(node,
                 "n.offset.setExpression('thisNode.gain.get() * 2', False)\n"
                 "n.twinA.setExpression('thisNode.amount.get() + 1', False)\n"
                 "n.twinB.setExpression('thisNode.getParam(\\'amount\\').get() - 1', False)\n"
                 "n.amount.set(3)\n");
    EXPECT_EQ( 6., value(node, "offset") );
    EXPECT_EQ( 4., value(node, "twinA") );
    EXPECT_EQ( 2., value(node, "twinB") );
}

// A project saves the param under its name: after a load, its value and the expressions that use either name are back.
TEST(OfxParamScriptName, ProjectRoundTrip)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamScriptName }) ) {
        return;
    }
    firstInstanceWarnings();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    std::string nodeName;
    {
        const NodePtr node = NatronTest::createNode(kNatronTestPluginParamScriptName);
        ASSERT_TRUE( bool(node) );
        nodeName = node->getScriptName();
        expectPython(node,
                     "n.amount.set(0.5)\n"
                     "n.offset.setExpression('thisNode.gain.get() * 2', False)\n"
                     "n.twinA.setExpression('thisNode.amount.get() + 1', False)\n");
    }
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ScriptName.ntp"), &savedPath ) );

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ScriptName.ntp") ) );
    const NodePtr loaded = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( 0.5, value(loaded, "gain") );
    EXPECT_EQ( 1., value(loaded, "offset") );
    EXPECT_EQ( 1.5, value(loaded, "twinA") );
    expectPython(loaded,
                 "assert n.amount.get() == 0.5 and n.gain.get() == 0.5\n"
                 "n.amount.set(2)\n");
    EXPECT_EQ( 4., value(loaded, "offset") );
    EXPECT_EQ( 3., value(loaded, "twinA") );
}
