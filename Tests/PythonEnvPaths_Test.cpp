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

// The bundled Python of a Natron installed in a folder whose name is not ASCII (a portable zip unzipped under
// C:\Users\<a name with an accent>): setupPythonEnv() finds its directories and puts them on PYTHONPATH with the same
// characters, and the environment keeps them. On Windows, the folders were looked for with stat() and PYTHONPATH set
// with putenv(), which both take the UTF-8 path in the ANSI code page, so the bundled Python's directories were missing
// from PYTHONPATH (#1081); and natron-python, which calls it in the "C" locale, got a wrong Python home outside Windows
// (StrUtils's conversions depended on the locale). Functional test: the same on every platform.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include "Global/ProcInfo.h"
#include "Global/PythonUtils.h"
#include "Global/StrUtils.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// "Natron é日本", in UTF-8 (not a u8 literal: char8_t in C++20)
const char kNonAsciiName[] = "Natron \xc3\xa9\xe6\x97\xa5\xe6\x9c\xac";

using NatronTest::ThreadsafeDeathTests;

// The exit status of the death test below: 0 if setupPythonEnv(), given the bin directory of a Natron tree in a
// folder whose name is not ASCII, puts the directories of that tree's Python on PYTHONPATH and returns its Python home,
// in the "C" locale, as natron-python calls it (before anything sets a locale)
int
checkBundledPythonPath()
{
    QTemporaryDir tmp;
    if ( !tmp.isValid() ) {
        std::fprintf(stderr, "no temporary directory\n");

        return 2;
    }
    const QString root = tmp.path() + QLatin1Char('/') + QString::fromUtf8(kNonAsciiName);
#ifdef __NATRON_OSX__
    const QString pyRoot = root + QString::fromUtf8("/Frameworks/Python.framework/Versions/" NATRON_PY_VERSION_STRING);
#else
    const QString pyRoot = root;
#endif
    const QString pyLib = pyRoot + QString::fromUtf8("/lib/python" NATRON_PY_VERSION_STRING);
    QStringList dirs;
    dirs << root + QString::fromUtf8("/bin") << pyLib + QString::fromUtf8("/lib-dynload");
    dirs << pyLib + QString::fromUtf8("/site-packages") << root + QString::fromUtf8("/Plugins");
    for (const QString& d : dirs) {
        if ( !QDir().mkpath(d) ) {
            std::fprintf( stderr, "could not make %s\n", d.toUtf8().constData() );

            return 2;
        }
    }
    // as AppManager::initPython() and natron-python give it: UTF-8, with native separators
    const std::string binPath = QDir::toNativeSeparators( root + QString::fromUtf8("/bin") ).toStdString();
    // the directories that setupPythonEnv() adds, as it writes them (the tree has no zipped standard library)
#ifdef __NATRON_WIN32__
    const std::string pyPath = binPath + "\\..\\lib\\python" NATRON_PY_VERSION_STRING;
    const std::string expected = pyPath + ";" + pyPath + "\\lib-dynload;" + pyPath + "\\site-packages;" + binPath + "\\..\\Plugins";
#else
#  ifdef __NATRON_OSX__
    const std::string pyPath = binPath + "/../Frameworks/Python.framework/Versions/" NATRON_PY_VERSION_STRING "/lib/python" NATRON_PY_VERSION_STRING;
#  else
    const std::string pyPath = binPath + "/../lib/python" NATRON_PY_VERSION_STRING;
#  endif
    std::string expected = pyPath + ":" + pyPath + "/lib-dynload:" + pyPath + "/site-packages:" + binPath + "/../Plugins";
#  if defined(__NATRON_OSX__) && defined(DEBUG)
    // (and, in a debug build, MacPorts' site-packages: see setupPythonEnv())
    expected += ":/opt/local/Library/Frameworks/Python.framework/Versions/" NATRON_PY_VERSION_STRING "/lib/python" NATRON_PY_VERSION_STRING "/site-packages";
#  endif
#endif
    // the Python home, as setupPythonEnv() writes it, converted by Qt
#ifdef __NATRON_WIN32__
    const std::string home = binPath + "\\..";
#elif defined(__NATRON_OSX__)
    const std::string home = binPath + "/../Frameworks/Python.framework/Versions/" NATRON_PY_VERSION_STRING;
#else
    const std::string home = binPath + "/..";
#endif
    const std::wstring expectedHome = QString::fromStdString(home).toStdWString();
    std::setlocale(LC_CTYPE, "C");
    ProcInfo::putenv_wrapper("PYTHONPATH", std::string());
    const std::wstring pythonHome = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::setupPythonEnv(binPath);
    const std::string pythonPath = ProcInfo::getenv_wrapper("PYTHONPATH");
    int status = 0;
    if (pythonPath != expected) {
        std::fprintf( stderr, "PYTHONPATH is \"%s\", expected \"%s\"\n", pythonPath.c_str(), expected.c_str() );
        status = 1;
    }
    if (pythonHome != expectedHome) {
        std::fprintf( stderr, "the Python home is \"%s\", expected \"%s\"\n",
                      QString::fromStdWString(pythonHome).toUtf8().constData(), home.c_str() );
        status = 1;
    }
#ifdef __NATRON_WIN32__
    // what Python reads: the wide environment
    const wchar_t* wide = _wgetenv(L"PYTHONPATH");
    if ( !wide || (StrUtils::utf8_to_utf16(expected) != wide) ) {
        std::fprintf(stderr, "the wide PYTHONPATH has other characters\n");
        status = 1;
    }
#endif

    return status;
}
} // anon namespace

// A value that is not ASCII, set with putenv_wrapper(), is read back by getenv_wrapper() with the same bytes, and, on
// Windows, the wide environment (which Python, Qt and the child processes read) has the same characters
TEST(PythonEnvPaths, EnvironmentKeepsNonAsciiCharacters)
{
    const char* const name = "NATRON_TEST_NON_ASCII_VALUE";
    const std::string value = std::string("C:\\Users\\") + kNonAsciiName;

    ASSERT_TRUE( ProcInfo::putenv_wrapper(name, value) );
    EXPECT_EQ( value, ProcInfo::getenv_wrapper(name) );
#ifdef __NATRON_WIN32__
    const wchar_t* wide = _wgetenv(L"NATRON_TEST_NON_ASCII_VALUE");
    ASSERT_NE( nullptr, wide );
    EXPECT_TRUE( StrUtils::utf8_to_utf16(value) == wide );
#endif
    ProcInfo::putenv_wrapper( name, std::string() );
}

// setupPythonEnv() finds the bundled Python of a tree in a folder whose name is not ASCII, and puts its directories
// on PYTHONPATH. In a death test: setupPythonEnv() changes PYTHONPATH and what pythonPathWithoutBundledPython()
// returns, which the other tests of this process read.
TEST(PythonEnvPaths, BundledPythonUnderNonAsciiFolder)
{
    const ThreadsafeDeathTests threadsafe;

    EXPECT_EXIT( std::exit( checkBundledPythonPath() ), testing::ExitedWithCode(0), "" );
}
