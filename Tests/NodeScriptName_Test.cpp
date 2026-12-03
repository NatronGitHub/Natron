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

#include <list>
#include <set>
#include <vector>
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

// A default name (Dot1, Dot2...) has the smallest free number: one freed by a renamed, deleted or deactivated node is
// given again, and a name that a node takes back is not. The names of the group are looked up in an index that the
// renames, removals and deactivations update (NodeCollection::isScriptNameUsed(), #2215); a node is still found by
// its name after a rename.
TEST(NodeScriptName, DefaultNameIsTheSmallestFreeNumber)
{
    const NatronTest::SmallProjectScope smallProject("NodeScriptName");
    ProjectPtr project = smallProject.project;
    NatronTest::NodeScope nodes;
    std::vector<NodePtr> dots;
    for (int i = 0; i < 4; ++i) {
        // Dot3 is destroyed by the test, the others with the scope
        dots.push_back( NatronTest::createNode(PLUGINID_NATRON_DOT) );
        ASSERT_TRUE( bool(dots.back()) );
        if (i != 2) {
            nodes.add( dots.back() );
        }
        EXPECT_EQ( "Dot" + std::to_string(i + 1), dots.back()->getScriptName() );
    }
    // renamed: Dot2 is free, and found under its new name only
    dots[1]->setScriptName("natronTestRenamedDot");
    EXPECT_EQ( dots[1], project->getNodeByName("natronTestRenamedDot") );
    EXPECT_FALSE( project->getNodeByName("Dot2") );
    NodePtr again = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(again) );
    EXPECT_EQ( std::string("Dot2"), again->getScriptName() );
    EXPECT_EQ( again, project->getNodeByName("Dot2") );
    EXPECT_EQ( std::string("Dot5"), nodes.create(PLUGINID_NATRON_DOT)->getScriptName() );

    // deactivated (deleted, kept for undo): Dot1 is free; once it is activated again, the next name is Dot6
    dots[0]->deactivate(std::list<NodePtr>(), true, false, true, false);
    EXPECT_FALSE( project->getNodeByName("Dot1") );
    NodePtr dot1 = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot1) );
    EXPECT_EQ( std::string("Dot1"), dot1->getScriptName() );
    dot1->setScriptName("natronTestOtherDot");
    dots[0]->activate(std::list<NodePtr>(), true, false);
    EXPECT_EQ( dots[0], project->getNodeByName("Dot1") );
    EXPECT_EQ( std::string("Dot6"), nodes.create(PLUGINID_NATRON_DOT)->getScriptName() );

    // destroyed: Dot3 is free
    dots[2]->destroyNode(true, false);
    dots[2].reset();
    EXPECT_FALSE( project->getNodeByName("Dot3") );
    EXPECT_EQ( std::string("Dot3"), nodes.create(PLUGINID_NATRON_DOT)->getScriptName() );
}
