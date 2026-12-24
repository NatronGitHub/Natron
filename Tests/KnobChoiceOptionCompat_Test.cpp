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

#include <string>

#include <gtest/gtest.h>

#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobSerialization.h"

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
