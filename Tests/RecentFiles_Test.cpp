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

// File > Open Recent lists each project once, whatever the spelling of its path (isSameRecentFile()): New Project
// Version followed by a save listed "dir//comp_001.ntp" and "dir/comp_001.ntp". On Windows, whose file names ignore
// the case, "C:\Shots\a.ntp" and "c:/shots/a.ntp" are the same project; elsewhere the case counts.

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Gui/RecentFiles.h"

NATRON_NAMESPACE_USING

TEST(RecentFiles, SamePathSpelledTwoWays)
{
    EXPECT_TRUE( isSameRecentFile( QString::fromUtf8("/shots/dir//comp.ntp"), QString::fromUtf8("/shots/dir/comp.ntp") ) );
    EXPECT_TRUE( isSameRecentFile( QString::fromUtf8("/shots/dir/./comp.ntp"), QString::fromUtf8("/shots/dir/comp.ntp") ) );
    EXPECT_FALSE( isSameRecentFile( QString::fromUtf8("/shots/dir/comp.ntp"), QString::fromUtf8("/shots/dir/comp_001.ntp") ) );
}

TEST(RecentFiles, CaseOfThePath)
{
#ifdef __NATRON_WIN32__
    EXPECT_TRUE( isSameRecentFile( QString::fromUtf8("C:\\Shots\\a.ntp"), QString::fromUtf8("c:/shots/a.ntp") ) );
    EXPECT_TRUE( isSameRecentFile( QString::fromUtf8("C:/Shots/A.ntp"), QString::fromUtf8("c:/shots/a.ntp") ) );
#else
    EXPECT_FALSE( isSameRecentFile( QString::fromUtf8("/x/A.ntp"), QString::fromUtf8("/x/a.ntp") ) );
#endif
}
