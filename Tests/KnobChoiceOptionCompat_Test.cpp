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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/ProjectSerialization.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

// The conversion of the channel options that Natron 2.2 and older saved (filterKnobChoiceOptionCompat()). Their
// menus keep a missing option (kNatronOfxParamPropChoiceKeepsMissingOption, openfx-misc), so an old option that
// the conversion leaves alone fails the render, where Natron 2.5 fell back to the menu's default.

namespace {

// option, converted by a project of Natron major.minor.rev for paramName of pluginID 2.0; "" if not converted
std::string
converted(const char* pluginID,
          const char* paramName,
          const char* option,
          int major = 2,
          int minor = 2,
          int rev = 0)
{
    std::string name(option);

    return filterKnobChoiceOptionCompat(pluginID, 2, 0, major, minor, rev, paramName, &name) ? name : std::string();
}

} // namespace

// IDistort and STMap 2 of Natron 2.0 to 2.2 saved the Alpha Channel as "UV.a" (Natron-Tests' TestIDistort), as they
// saved U and V: all three get the color plane's channel.
TEST(KnobChoiceOptionCompat, IDistortSTMapAlphaChannelPre23)
{
    for (const char * plugin : { "net.sf.openfx.IDistort", "net.sf.openfx.STMap" }) {
        EXPECT_EQ(std::string(kNatronColorPlaneID ".A"), converted(plugin, "channelA", "UV.a") ) << plugin;
        EXPECT_EQ(std::string(kNatronColorPlaneID ".R"), converted(plugin, "channelA", "UV.r") ) << plugin;
        EXPECT_EQ(std::string(kNatronColorPlaneID ".R"), converted(plugin, "channelU", "UV.r") ) << plugin;
        EXPECT_EQ(std::string(kNatronColorPlaneID ".G"), converted(plugin, "channelV", "UV.g") ) << plugin;
        // the constants are options of the menu as they are
        EXPECT_EQ(std::string(), converted(plugin, "channelA", "1") ) << plugin;
    }
}

// Natron 2.3 and later saved option IDs: a layer named "UV" of a file (UV.R, UV.a) is a legitimate option and stays.
TEST(KnobChoiceOptionCompat, IDistortSTMapAlphaChannelFrom23Unchanged)
{
    for (const char * plugin : { "net.sf.openfx.IDistort", "net.sf.openfx.STMap" }) {
        EXPECT_EQ(std::string(), converted(plugin, "channelA", "UV.a", 2, 3, 0) ) << plugin;
        EXPECT_EQ(std::string(), converted(plugin, "channelA", "UV.R", 2, 5, 0) ) << plugin;
        EXPECT_EQ(std::string(), converted(plugin, "channelU", "UV.R", 2, 6, 0) ) << plugin;
    }
}

// Premult and Unpremult 2 of Natron 2.2 and older had a "None" premult channel, which Natron 2.3 to 2.5 rendered
// with the default, A: it gets A. Only for them, and only for projects of Natron 2.2 and older; a mask menu keeps
// its own "None".
TEST(KnobChoiceOptionCompat, PremultUnpremultNonePre23)
{
    for (const char * plugin : { "net.sf.openfx.Premult", "net.sf.openfx.Unpremult" }) {
        EXPECT_EQ(std::string(kNatronColorPlaneID ".A"), converted(plugin, "premultChannel", "None") ) << plugin;
        EXPECT_EQ(std::string(kNatronColorPlaneID ".A"), converted(plugin, "premultChannel", "A") ) << plugin;
        EXPECT_EQ(std::string(), converted(plugin, "premultChannel", "None", 2, 3, 0) ) << plugin;
    }
    EXPECT_EQ(std::string(), converted("net.sf.openfx.Premult", "maskChannel", "None") );
    EXPECT_EQ(std::string(), converted("net.sf.openfx.MergePlugin", "premultChannel", "None") );
}

// The conversions of the projects of Natron 2.2 and older also run outside a project load: a paste, a preset or a
// PyPlug loads a node there, where the project version is unknown (-1, which every conversion matches) or that of the
// last project loaded (2.2 after a Natron 2.2 project). An IDistort that Natron 2.6 saved with its Alpha Channel on a
// layer of a file named "UV" ("UV.a", which the menu doesn't have without the input) keeps that option there, as in
// the load of its project: before, it got the color plane's alpha.
TEST(KnobChoiceOptionCompat, NodeOfNatron26KeepsItsOptionOutsideAProjectLoad)
{
    if ( !NatronTest::requirePlugins({ "net.sf.openfx.IDistort" }, "openfx-misc") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    // (the version of the last project loaded is restored at the end)
    struct RestoreInfo
    {
        AppInstancePtr app;
        ProjectBeingLoadedInfo info;
        ~RestoreInfo() { app->setProjectBeingLoadedInfo(info); }
    } restore { app, app->getProjectBeingLoadedInfo() };
    NatronTest::NodeScope nodes;
    std::string xml;
    {
        NodePtr node = nodes.create("net.sf.openfx.IDistort");
        ASSERT_TRUE( bool(node) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("channelA") );
        ASSERT_TRUE( bool(knob) );
        knob->setValue( (knob->getDefaultValue(0) == 0) ? 1 : 0 ); // (not the default, so that it is saved)
        const std::string saved = knob->getActiveEntry().id;
        ASSERT_FALSE( saved.empty() );
        xml = NatronTest::saveNode(node);
        // the option of a layer "UV" of a file
        const std::size_t name = xml.find("<Name>channelA</Name>");
        ASSERT_NE(std::string::npos, name);
        const std::string label = "<ChoiceLabel>" + saved + "</ChoiceLabel>";
        const std::size_t at = xml.find(label, name);
        ASSERT_NE(std::string::npos, at) << xml;
        xml.replace( at, label.size(), "<ChoiceLabel>UV.a</ChoiceLabel>" );
    }
    struct Case
    {
        const char* name;
        int major, minor;
    };
    const Case cases[] = {
        { "no project loaded", -1, -1 },
        { "after a project of Natron 2.2", 2, 2 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        ProjectBeingLoadedInfo info;
        info.vMajor = c.major;
        info.vMinor = c.minor;
        info.vRev = (c.major < 0) ? -1 : 0;
        app->setProjectBeingLoadedInfo(info);
        CreateNodeArgs args( "net.sf.openfx.IDistort", app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<NodeSerializationPtr>( kCreateNodeArgsPropNodeSerialization, NatronTest::loadNode(xml) );
        args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
        NodePtr loaded = nodes.add( app->createNode(args) );
        ASSERT_TRUE( bool(loaded) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("channelA") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( std::string("UV.a"), knob->getActiveEntry().id );
    }
}
