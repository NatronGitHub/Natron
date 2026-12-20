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

#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/CreateNodeArgs.h"

NATRON_NAMESPACE_USING

// CreateNodeArgs::setProperty() (#2771: it grows a property with push_back(), not resize(), and checks the index and
// the type). SetPropertyGrowsAndReplaces is a functional test; the others are regression tests.

// A value at an index past the end grows the property with default values; one within it replaces that value only
TEST(CreateNodeArgs, SetPropertyGrowsAndReplaces)
{
    CreateNodeArgs args;
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true, 2);
    EXPECT_EQ( (std::vector<bool> {false, false, true}), args.getPropertyN<bool>(kCreateNodeArgsPropSilent) );
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true, 0);
    EXPECT_EQ( (std::vector<bool> {true, false, true}), args.getPropertyN<bool>(kCreateNodeArgsPropSilent) );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, 3, 1);
    EXPECT_EQ( (std::vector<int> {-1, 3}), args.getPropertyN<int>(kCreateNodeArgsPropPluginVersion) );
}

// A negative index throws and changes nothing (it wrote before the start of the vector)
TEST(CreateNodeArgs, SetPropertyRejectsANegativeIndex)
{
    CreateNodeArgs args;
    EXPECT_THROW(args.setProperty<bool>(kCreateNodeArgsPropSilent, true, -1), std::invalid_argument);
    EXPECT_EQ( (std::vector<bool> {false}), args.getPropertyN<bool>(kCreateNodeArgsPropSilent) );
}

// A property that doesn't exist, set without failing, has the value at that index only
TEST(CreateNodeArgs, SetPropertyCreatesAMissingProperty)
{
    CreateNodeArgs args;
    EXPECT_THROW(args.setProperty<int>("NatronTestNoSuchProperty", 5, 1), std::invalid_argument);
    args.setProperty<int>("NatronTestNoSuchProperty", 5, 1, false);
    EXPECT_EQ( (std::vector<int> {0, 5}), args.getPropertyN<int>("NatronTestNoSuchProperty") );
}

// A property of another type, set without failing, throws and stays as it was (it dereferenced a null pointer)
TEST(CreateNodeArgs, SetPropertyOfAnotherTypeThrows)
{
    CreateNodeArgs args;
    EXPECT_THROW(args.setProperty<int>(kCreateNodeArgsPropSilent, 1, 0, false), std::invalid_argument);
    EXPECT_EQ( (std::vector<bool> {false}), args.getPropertyN<bool>(kCreateNodeArgsPropSilent) );
}
