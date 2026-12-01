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

// The script-name of a pasted node, and of a node created with a given name (CreateNodeArgs
// kCreateNodeArgsPropNodeInitialName): the name if no other node has it, else the name without its "_<number>"
// suffix, else that name followed by the smallest free "_<number>" from 2 (#755). The other names were looked up in
// all the nodes for each number tried: quadratic per node, cubic for a paste of many copies of a node (#1743).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <set>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// A copy of node in its group, as NodeGraphPrivate::pasteNode() makes for a paste
NodePtr
pasteCopy(const NodePtr& node)
{
    NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(node);
    CreateNodeArgs args( serialization->getPluginID(), node->getGroup() );
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return node->getApp()->createNode(args);
}

// A Dot named name, or the free name that is closest to it
NodePtr
createNamed(const std::string& name)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_DOT, app->getProject() );
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, name);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}
} // anonymous namespace

TEST(NodeScriptName, PasteAndGivenName)
{
    NatronTest::NodeScope nodes;
    NodePtr original = nodes.add( createNamed("natronTestPaste_5") );
    ASSERT_TRUE( bool(original) );
    EXPECT_EQ( std::string("natronTestPaste_5"), original->getScriptName() ) << "a free name is kept as is";

    NodePtr first = nodes.add( pasteCopy(original) );
    ASSERT_TRUE( bool(first) );
    EXPECT_EQ( std::string("natronTestPaste"), first->getScriptName() );
    NodePtr second = nodes.add( pasteCopy(original) );
    ASSERT_TRUE( bool(second) );
    EXPECT_EQ( std::string("natronTestPaste_2"), second->getScriptName() );
    NodePtr named = nodes.add( createNamed("natronTestPaste_5") );
    ASSERT_TRUE( bool(named) );
    EXPECT_EQ( std::string("natronTestPaste_3"), named->getScriptName() );
    // a free number below the last one is used
    second->setScriptName("natronTestPasteRenamed");
    NodePtr third = nodes.add( pasteCopy(original) );
    ASSERT_TRUE( bool(third) );
    EXPECT_EQ( std::string("natronTestPaste_2"), third->getScriptName() );

    // many copies: unique names, _4, then from _6 on (the original is _5)
    const int copies = 200;
    std::set<std::string> names;
    for (int i = 0; i < copies; ++i) {
        NodePtr copy = nodes.add( pasteCopy(original) );
        ASSERT_TRUE( bool(copy) );
        names.insert( copy->getScriptName() );
    }
    EXPECT_EQ( (std::size_t)copies, names.size() );
    EXPECT_EQ( 1u, names.count("natronTestPaste_4") );
    EXPECT_EQ( 0u, names.count("natronTestPaste_5") );
    EXPECT_EQ( 1u, names.count( "natronTestPaste_" + std::to_string(copies + 4) ) );
}
