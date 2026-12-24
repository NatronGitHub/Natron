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

// A PyPlug registered again under the same ID and version, with replaceSameVersion, replaces the plug-in registered
// before: the old one, deactivated or with the old script, was kept, and the new one never used (#2443). Tests that
// register a PyPlug with a fixed ID passed once per process (--gtest_repeat failed from the second iteration).
// Without replaceSameVersion, as at startup, the first plug-in registered with an ID and version is kept: a PyPlug or
// an OpenFX plug-in doesn't replace a built-in node, and a PyPlug of an earlier search path overrides a later one.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Plugin.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

TEST(PyPlugRegisterAgain, ReplacesThePlugInOfTheSameVersion)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string pluginID = "net.natron.test.RegisterAgain";
    // two scripts of the PyPlug, which name the node they create inside it after their module
    for ( const char* module : { "NatronTestRegisterAgainOld", "NatronTestRegisterAgainNew" } ) {
        const std::string script = "from NatronEngine import *\n"
                                   "def getPluginID():\n"
                                   "    return '" + pluginID + "'\n"
                                   "def getLabel():\n"
                                   "    return 'RegisterAgain'\n"
                                   "def getVersion():\n"
                                   "    return 1\n"
                                   "def getGrouping():\n"
                                   "    return 'Other/Test'\n"
                                   "def createInstance(app, group):\n"
                                   "    app.createNode('" + std::string(PLUGINID_NATRON_DOT) + "', -1, group).setScriptName('" + module + "')\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8(module) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
    }
    NatronTest::ScopedPyPlugTestEnv env(tmpDir.path(), QString::fromUtf8("NatronTestRegisterAgainOld"));
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope resetProject; // the nodes go before the plug-ins are deactivated

    Plugin* old = env.registerPyPlug(pluginID, "NatronTestRegisterAgainOld");
    ASSERT_TRUE(old);
    // as when a test that registered it ends (ScopedPyPlugTestEnv): there is no way to unregister a plug-in
    old->setActivated(false);
    Plugin* again = env.registerPyPlug(pluginID, "NatronTestRegisterAgainNew");
    ASSERT_TRUE(again);
    Plugin* found = appPTR->getPluginBinary(QString::fromUtf8( pluginID.c_str() ), 1, 0, false, false);
    EXPECT_EQ(again, found) << "the plug-in registered before is used";
    EXPECT_TRUE( found && found->isActivated() );

    // registered once more without replaceSameVersion: the plug-in registered first is kept
    Plugin* notUsed = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                              QString::fromUtf8( pluginID.c_str() ), QString::fromUtf8("NatronTestRegisterAgainOld"),
                                              QString(), QStringList(), false, false, 0, false, 1, 0, false );
    ASSERT_TRUE(notUsed);
    notUsed->setPythonModule( dir + QString::fromUtf8("NatronTestRegisterAgainOld") );
    EXPECT_EQ( again, appPTR->getPluginBinary(QString::fromUtf8( pluginID.c_str() ), 1, 0, false, false) ) << "a plug-in registered later is used";
    // and a built-in node isn't replaced by a plug-in of its ID and version
    Plugin* dot = appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_NATRON_DOT), -1, -1, false, false);
    ASSERT_TRUE(dot);
    Plugin* notADot = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                              QString::fromUtf8(PLUGINID_NATRON_DOT), QString::fromUtf8("NotADot"), QString(), QStringList(),
                                              false, false, 0, false, dot->getMajorVersion(), dot->getMinorVersion(), false );
    ASSERT_TRUE(notADot);
    EXPECT_EQ( dot, appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_NATRON_DOT), -1, -1, false, false) ) << "the built-in Dot was replaced";

    NodePtr node = NatronTest::createNode(pluginID);
    ASSERT_TRUE( bool(node) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    EXPECT_TRUE( bool( group->getNodeByName("NatronTestRegisterAgainNew") ) ) << "the node was made by the old script";
    EXPECT_FALSE( bool( group->getNodeByName("NatronTestRegisterAgainOld") ) );
}
