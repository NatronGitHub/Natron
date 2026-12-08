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

// Regression test for #2282: a directory that natron.appendToNatronPath() adds after startup is in the search path of
// the session (natron.getNatronPath()), but not in the one that the next start has, which Export as PyPlug checks
// (Gui/ExportGroupTemplateDialog.cpp) to offer to add the directory to the "PyPlugs search path" preference.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstdlib>

#include <QtCore/QDir>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include "Engine/AppManager.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

// A directory added to the session's search path can't be removed: it would change the search path of the tests that
// run after this one in the same process (OfxBundlePyPlugs.BundlePyPlugIsFound). This test runs only in its own
// process, TestsNatronPath (Tests/CMakeLists.txt), which sets NATRON_TESTS_SESSION_PATH.
TEST(NatronPath, PathAppendedAfterStartupIsNotKept)
{
    if ( !std::getenv("NATRON_TESTS_SESSION_PATH") ) {
        NatronTest::skip("NATRON_TESTS_SESSION_PATH is not set: run by TestsNatronPath");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = QDir::cleanPath( tmpDir.path() );
    ASSERT_FALSE( appPTR->getAllNonOFXPluginsPaths().contains(dir) );
    // the Tests binary has started: the PyPlugs were collected (AppManager::loadPythonGroups())
    appPTR->appendToNatronPath( dir.toStdString() );
    EXPECT_TRUE( appPTR->getAllNonOFXPluginsPaths().contains(dir) ) << "the session's search path has it";
    EXPECT_FALSE( appPTR->getAllNonOFXPluginsPaths(false).contains(dir) ) << "the next start doesn't";
}
