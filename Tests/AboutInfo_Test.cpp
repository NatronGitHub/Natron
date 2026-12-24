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

#include <gtest/gtest.h>

#include <QString>

#include "Gui/AboutInfo.h"

// The texts of the About window that need no widget (Gui/AboutInfo.cpp): the version information of
// "Copy version info". The About window's own test is Tests/gui/test_about_window.py.

NATRON_NAMESPACE_USING

namespace {
AboutInfo::VersionInfo
sampleInfo()
{
    AboutInfo::VersionInfo info;
    info.natron = QString::fromUtf8("2.6.0 Devel (debug), commit 0123456789abcdef0123456789abcdef01234567 on branch RB-2.6");
    info.os = QString::fromUtf8("Rocky Linux 9.5 (Blue Onyx) (linux 5.14.0), x86_64");
    info.details.push_back( std::make_pair( QString::fromUtf8("Qt (compiled / runtime)"), QString::fromUtf8("5.15.16 / 5.15.17") ) );
    info.details.push_back( std::make_pair( QString::fromUtf8("OpenGL"), QString::fromUtf8("llvmpipe (LLVM 19.1.7, 256 bits) from Mesa, OpenGL 4.5, GLSL 4.50") ) );

    return info;
}
} // anon namespace

// one "- label: value" line per item, Natron and the OS first, in the order given
TEST(AboutInfo, VersionInfoMarkdown)
{
    EXPECT_EQ( QString::fromUtf8("- Natron: 2.6.0 Devel (debug), commit 0123456789abcdef0123456789abcdef01234567 on branch RB-2.6\n"
                                 "- OS: Rocky Linux 9.5 (Blue Onyx) (linux 5.14.0), x86_64\n"
                                 "- Qt (compiled / runtime): 5.15.16 / 5.15.17\n"
                                 "- OpenGL: llvmpipe (LLVM 19.1.7, 256 bits) from Mesa, OpenGL 4.5, GLSL 4.50\n"),
               AboutInfo::toMarkdown( sampleInfo() ) );
}

// a value with line breaks (e.g. an OpenGL renderer's name) stays on its line of the list
TEST(AboutInfo, VersionInfoMarkdownOneLinePerItem)
{
    AboutInfo::VersionInfo info;
    info.natron = QString::fromUtf8("2.6.0\nRelease");
    info.os = QString::fromUtf8(" macOS 15.2 ");
    info.details.push_back( std::make_pair( QString::fromUtf8("OpenGL"), QString::fromUtf8("a\r\nb\tc") ) );
    EXPECT_EQ( QString::fromUtf8("- Natron: 2.6.0 Release\n- OS: macOS 15.2\n- OpenGL: a b c\n"), AboutInfo::toMarkdown(info) );
}
