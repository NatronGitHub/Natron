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

// A PyPlug node made out of the project, silently, as the upgrade of a PyPlug node makes one of the old version to
// compare with (Engine/NodeUpgrade.cpp, #2994): the nodes that its script makes inside it are out of the project too,
// so that the project's callbacks don't see them, and an error of its script is printed, without a dialog.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <string>

#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h" // PLUGINID_NATRON_*
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kPluginID = "net.natron.test.PyPlugOutOfProject";

// A PyPlug that makes a Dot inside it, or raises while builtins._natronTestBreakIt is set
std::string
script()
{
    return std::string("import builtins\n") +
           "import NatronEngine\n"
           "def getPluginID():\n"
           "    return 'net.natron.test.PyPlugOutOfProject'\n"
           "def getLabel():\n"
           "    return 'PyPlugOutOfProject'\n"
           "def createInstance(app, group):\n"
           "    if getattr(builtins, '_natronTestBreakIt', False):\n"
           "        raise RuntimeError('the script is broken')\n"
           "    app.createNode('" + std::string(PLUGINID_NATRON_DOT) + "', -1, group).setScriptName('inner')\n";
}

// A silent creation, as a project load or Python's app.createNode() makes, out of the project or in it
NodePtr
createSilently(bool outOfProject)
{
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kPluginID, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    if (outOfProject) {
        args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    }

    return app->createNode(args);
}

NodePtr
createOutOfProject()
{
    return createSilently(true);
}
} // anonymous namespace

TEST(PyPlugOutOfProject, InnerNodesAreOutOfTheProject)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( NatronTest::writeFile(tmpDir.path() + QString::fromUtf8("/PyPlugOutOfProject.py"), QByteArray( script().c_str() )) );
    ASSERT_TRUE( env.registerPyPlug(kPluginID, "PyPlugOutOfProject") );

    const NodePtr node = createOutOfProject();
    ASSERT_TRUE(node);
    EXPECT_FALSE( node->isPartOfProject() );
    NodeGroup* group = node->isEffectGroup();
    ASSERT_TRUE(group);
    const NodePtr inner = group->getNodeByName("inner");
    ASSERT_TRUE(inner);
    EXPECT_FALSE( inner->isPartOfProject() );
    node->destroyNode(true, false);
}

TEST(PyPlugOutOfProject, SilentScriptErrorIsPrinted)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( NatronTest::writeFile(tmpDir.path() + QString::fromUtf8("/PyPlugOutOfProject.py"), QByteArray( script().c_str() )) );
    ASSERT_TRUE( env.registerPyPlug(kPluginID, "PyPlugOutOfProject") );
    std::string err;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import builtins\nbuiltins._natronTestBreakIt = True\n", &err, 0) ) << err;
    appPTR->clearErrorLog_mt_safe();

    std::string out, errors;
    NodePtr node;
    {
        const NatronTest::CaptureStream captureOut(std::cout);
        const NatronTest::CaptureStream captureErr(std::cerr);
        node = createOutOfProject();
        out = captureOut.text();
        errors = captureErr.text();
    }
    EXPECT_FALSE(node);
    // no dialog: in a background app, as Tests, Dialogs::errorDialog() prints "ERROR: <title>: ...", or
    // "[dialog dismissed] <title>: ..." when the dialogs are disabled
    const std::string printed = out + errors;
    EXPECT_EQ( std::string::npos, printed.find("ERROR: Group plugin creation error") ) << printed;
    EXPECT_EQ( std::string::npos, printed.find("[dialog dismissed] Group plugin creation error") ) << printed;
    EXPECT_NE( std::string::npos, errors.find("the script is broken") ) << errors;
    // and in the error log
    EXPECT_EQ( 1, NatronTest::errorLogCount("the script is broken") );
    appPTR->clearErrorLog_mt_safe();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del builtins._natronTestBreakIt\n", &err, 0) ) << err;
}

// A silent creation in the project, as a project load or Python's app.createNode() makes, still shows the error of the
// script in a dialog, as Natron 2.5 does
TEST(PyPlugOutOfProject, InProjectSilentScriptErrorShowsADialog)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( NatronTest::writeFile(tmpDir.path() + QString::fromUtf8("/PyPlugOutOfProject.py"), QByteArray( script().c_str() )) );
    ASSERT_TRUE( env.registerPyPlug(kPluginID, "PyPlugOutOfProject") );
    std::string err;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import builtins\nbuiltins._natronTestBreakIt = True\n", &err, 0) ) << err;

    std::string printed;
    NodePtr node;
    {
        const NatronTest::CaptureStream captureOut(std::cout);
        const NatronTest::CaptureStream captureErr(std::cerr);
        node = createSilently(false);
        printed = captureOut.text() + captureErr.text();
    }
    EXPECT_FALSE(node);
    // the dialog of a background app (see above)
    EXPECT_TRUE( ( printed.find("ERROR: Group plugin creation error") != std::string::npos ) ||
                 ( printed.find("[dialog dismissed] Group plugin creation error") != std::string::npos ) ) << printed;
    EXPECT_NE( std::string::npos, printed.find("the script is broken") ) << printed;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del builtins._natronTestBreakIt\n", &err, 0) ) << err;
}

// The nodes made after an out-of-project PyPlug, whose script succeeded or failed, are made as before it: a new Group
// gets its Input and Output, which only a Group made with a GUI gets (also in a background app, as Tests). The flag of
// the nodes made without a GUI outlived the PyPlug: every later Group was empty, and in the GUI no node had a GUI.
TEST(PyPlugOutOfProject, LaterNodesAreMadeAsBefore)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope reset; // destroyed before env
    ASSERT_TRUE( NatronTest::writeFile(tmpDir.path() + QString::fromUtf8("/PyPlugOutOfProject.py"), QByteArray( script().c_str() )) );
    ASSERT_TRUE( env.registerPyPlug(kPluginID, "PyPlugOutOfProject") );

    for (bool breakIt : { false, true }) {
        SCOPED_TRACE(breakIt ? "the script fails" : "the script succeeds");
        std::string err;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(std::string("import builtins\nbuiltins._natronTestBreakIt = ") +
                                                                                      (breakIt ? "True" : "False") + "\n", &err, 0) ) << err;
        NodePtr node;
        {
            // the printed error of the failing script
            const NatronTest::CaptureStream captureErr(std::cerr);
            node = createOutOfProject();
        }
        EXPECT_EQ( !breakIt, bool(node) );
        if (node) {
            node->destroyNode(true, false);
        }
        appPTR->clearErrorLog_mt_safe();

        const NodePtr later = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        ASSERT_TRUE(later);
        EXPECT_TRUE( later->isPartOfProject() );
        NodeGroup* group = later->isEffectGroup();
        ASSERT_TRUE(group);
        EXPECT_TRUE( group->getNodeByName("Input1") );
        EXPECT_TRUE( group->getNodeByName("Output1") );
        later->destroyNode(true, false);
    }
    std::string err;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del builtins._natronTestBreakIt\n", &err, 0) ) << err;
}
