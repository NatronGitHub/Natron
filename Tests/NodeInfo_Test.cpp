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

// The Info page of a node (its Refresh Info button) shows each input, the unconnected inputs of an OFX effect included
// (#121, https://github.com/NatronGitHub/Natron/issues/121): the plug-in still reads their properties from their clip
// (components, bit depth, premultiplication, pixel aspect ratio, frame rate, frame range), which helps to debug a graph
// or a plug-in. It showed nothing for them.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/KnobTypes.h"
#include "Engine/Node.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
// the text of the Info page of node, after a press of its Refresh Info button
std::string
nodeInfo(const NodePtr& node)
{
    KnobButtonPtr refresh = std::dynamic_pointer_cast<KnobButton>( node->getKnobByName("refreshButton") );
    KnobStringPtr info = std::dynamic_pointer_cast<KnobString>( node->getKnobByName("nodeInfos") );

    if (!refresh || !info) {
        return std::string();
    }
    refresh->trigger();

    return info->getValue();
}
} // anonymous namespace

TEST(NodeInfo, UnconnectedOfxInput)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginActionStatus);
    ASSERT_TRUE(node);
    ASSERT_EQ( 1, node->getNInputs() );
    const std::string source = "<b><font color=\"orange\">" + node->getInputLabel(0) + ":</font></b><br />";

    std::string info = nodeInfo(node);
    ASSERT_NE( std::string::npos, info.find(source) ) << info;
    const std::string sourceInfo = info.substr( info.find(source), info.find("Output:") - info.find(source) );
    EXPECT_NE( std::string::npos, sourceInfo.find("not connected") ) << sourceInfo;
    // the components of an unconnected clip are kOfxImageComponentNone (ofxImageEffect.h)
    EXPECT_NE( std::string::npos, sourceInfo.find(kOfxImageComponentNone) ) << sourceInfo;
    EXPECT_NE( std::string::npos, sourceInfo.find("Pixel aspect ratio:") ) << sourceInfo;
    EXPECT_NE( std::string::npos, sourceInfo.find("Field order:") ) << sourceInfo;
    EXPECT_NE( std::string::npos, sourceInfo.find("Continuous samples:") ) << sourceInfo;
    EXPECT_NE( std::string::npos, sourceInfo.find("Frame range:") ) << sourceInfo;

    // connected, the input shows its upstream node's output
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE(generator);
    ASSERT_TRUE( node->connectInput(generator, 0) );
    info = nodeInfo(node);
    ASSERT_NE( std::string::npos, info.find(source) ) << info;
    EXPECT_EQ( std::string::npos, info.find("not connected") ) << info;
}
