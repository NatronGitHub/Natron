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

// StrUtils::withoutTrailingSeparators() and isRootFolder(): a folder's trailing separators go, except that of a root,
// without which "/" would be no folder and "D:/" the current folder of drive D. [Project] of a project saved in "/"
// was empty, as in an unsaved project, whose [Project] paths are refused, and that of a project in "D:/" was "D:".
// A backslash is a separator on Windows only: elsewhere it is a character of file names.

// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>

#include "Global/Macros.h"

#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "Global/StrUtils.h"

NATRON_NAMESPACE_USING

TEST(StrUtilsPaths, WithoutTrailingSeparators)
{
    const std::pair<std::string, std::string> cases[] = {
        { "", "" },
        { "/a/b", "/a/b" },
        { "/a/b/", "/a/b" },
        { "/a/b//", "/a/b" },
        { "a/", "a" },
        // roots keep their separator
        { "/", "/" },
        { "//", "/" },
        { "D:/", "D:/" },
        { "D://", "D:/" },
        { "D:", "D:" }, // (a drive's current folder, as written)
        { "D:/a/", "D:/a" },
#ifdef __NATRON_WIN32__
        { "C:\\a\\", "C:\\a" },
        { "\\", "\\" },
        { "D:\\", "D:\\" },
#else
        // a backslash is a character of file names: the folder "b\" of "/a"
        { "/a/b\\/", "/a/b\\" },
        { "/a/b\\", "/a/b\\" },
#endif
    };
    for (const std::pair<std::string, std::string>& c : cases) {
        EXPECT_EQ( c.second, StrUtils::withoutTrailingSeparators(c.first) ) << c.first;
    }
}

TEST(StrUtilsPaths, IsRootFolder)
{
    for (const char * root : { "/", "D:/" }) {
        EXPECT_TRUE( StrUtils::isRootFolder(root) ) << root;
    }
    for (const char * other : { "", "D:", "/a", "/a/", "//", "D:/a", "ab/" }) {
        EXPECT_FALSE( StrUtils::isRootFolder(other) ) << other;
    }
#ifdef __NATRON_WIN32__
    for (const char * root : { "\\", "D:\\" }) {
        EXPECT_TRUE( StrUtils::isRootFolder(root) ) << root;
    }
#else
    for (const char * other : { "\\", "D:\\" }) { // (file names)
        EXPECT_FALSE( StrUtils::isRootFolder(other) ) << other;
    }
#endif
}
