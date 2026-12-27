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
// Version followed by a save listed "dir//comp_001.ntp" and "dir/comp_001.ntp". A file and a symbolic link to it are
// the same project, and so are two spellings of an existing file that differ by case on a case-insensitive volume
// (macOS by default). For files that don't exist, on Windows, whose file names ignore the case, "C:\Shots\a.ntp" and
// "c:/shots/a.ntp" are the same project; elsewhere the case counts.

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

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

// Two existing projects, Comp.ntp and Other.ntp, in a temporary directory
class RecentFilesExisting
    : public ::testing::Test
{
protected:
    void SetUp() OVERRIDE
    {
        ASSERT_TRUE( _tmpDir.isValid() );
        _file = _tmpDir.filePath( QString::fromUtf8("Comp.ntp") );
        _other = _tmpDir.filePath( QString::fromUtf8("Other.ntp") );
        for (const QString& path : {_file, _other}) {
            QFile f(path);
            ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        }
    }

    QTemporaryDir _tmpDir;
    QString _file, _other;
};

TEST_F(RecentFilesExisting, TwoFiles)
{
    EXPECT_TRUE( isSameRecentFile(_file, _file) );
    EXPECT_TRUE( isSameRecentFile( _tmpDir.path() + QString::fromUtf8("/./Comp.ntp"), _file ) );
    EXPECT_FALSE( isSameRecentFile(_file, _other) );
}

// a symbolic link to an existing project
TEST_F(RecentFilesExisting, SymbolicLink)
{
    const QString link = _tmpDir.filePath( QString::fromUtf8("link.ntp") );
    if ( !QFile::link(_file, link) || !QFileInfo(link).isSymLink() ) { // Windows makes a .lnk shortcut, not a link
        GTEST_SKIP() << "no symbolic link in " << _tmpDir.path().toStdString();
    }
    EXPECT_TRUE( isSameRecentFile(link, _file) );
    EXPECT_FALSE( isSameRecentFile(link, _other) );
}

// an existing project spelled with another case, on a case-insensitive volume (macOS and Windows by default)
TEST_F(RecentFilesExisting, OtherCase)
{
    const QString upper = _tmpDir.filePath( QString::fromUtf8("COMP.NTP") );
    if ( !QFileInfo::exists(upper) ) {
        GTEST_SKIP() << "the volume of " << _tmpDir.path().toStdString() << " is case-sensitive";
    }
#ifdef __linux__
    // a case-insensitive Linux volume (ext4 casefold, exFAT): realpath() keeps the case as given there
    GTEST_SKIP() << "the canonical path keeps the case as given on Linux";
#endif
    EXPECT_TRUE( isSameRecentFile(upper, _file) );
    EXPECT_FALSE( isSameRecentFile(upper, _other) );
}
