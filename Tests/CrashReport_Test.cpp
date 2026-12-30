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

// CrashReport: the report of a crash of the GUI on Windows (#1081: a Natron that crashes as it starts just
// disappears). Its text, on every platform; on Windows, a crash on a thread, in a death test, writes it to the folder
// given to install() and to stderr. Functional test. (The message box, which a crash of the GUI shows, is off here.)

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#ifdef _WIN32
#include <iostream>
#include <thread>

#include <windows.h>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>
#endif

#include "Engine/CrashReport.h"
#ifdef _WIN32
#include "Global/ProcInfo.h"
#include "TestUtils.h" // NatronTest::ThreadsafeDeathTests
#endif

NATRON_NAMESPACE_USING

// The report has the exception code, the module and the offset in it, the program and the version, and nothing else
TEST(CrashReport, FormatsTheReport)
{
    char buffer[1024];
    // ("C:\\Users\\J\xc3\xa9r\xc3\xb4me": "Jérôme" in UTF-8, not a u8 literal: char8_t in C++20)
    const std::size_t n = CrashReport::formatReport(buffer, sizeof(buffer), 0xc0000005UL, "C:\\Windows\\System32\\atio6axx.dll",
                                                    0x1a2bULL, "C:\\Users\\J\xc3\xa9r\xc3\xb4me\\Natron\\bin\\Natron.exe");

    EXPECT_EQ( std::strlen(buffer), n );
    const char* const expected =
        NATRON_APPLICATION_NAME " " NATRON_VERSION_STRING " stopped on an unhandled exception.\r\n"
                            "Exception code: 0xc0000005\r\n"
                            "Module: C:\\Windows\\System32\\atio6axx.dll\r\n"
                            "Offset in the module: 0x1a2b\r\n"
                            "Program: C:\\Users\\J\xc3\xa9r\xc3\xb4me\\Natron\\bin\\Natron.exe\r\n";
    EXPECT_EQ( std::string(expected), std::string(buffer) );
    // no module, and a buffer too small: the text is cut and still ended
    EXPECT_EQ( 9u, CrashReport::formatReport(buffer, 10, 0xc0000005UL, nullptr, 0, nullptr) );
    EXPECT_EQ( std::string(NATRON_APPLICATION_NAME " " NATRON_VERSION_STRING).substr(0, 9), std::string(buffer) );
    EXPECT_NE( std::string::npos, std::string( buffer, CrashReport::formatReport(buffer, sizeof(buffer), 1, "", 0, "") ).find("Module: unknown") );
}

#ifdef _WIN32
namespace {
// Crashes (a write to a null pointer) on a thread of its own, out of gtest's exception handling, which would catch it
// on the test's thread before the unhandled-exception filter
void
crashOnAThread()
{
    std::thread thread([]() {
        volatile int* null = nullptr;
        *null = 1;
    });
    thread.join();
}

} // anon namespace

// A crash on a thread writes the report to the folder (made by install(), its name not ASCII) and to stderr, then goes
// on to the filter that was there before (the default: the process ends with the exception code)
TEST(CrashReport, ACrashWritesTheReport)
{
    const NatronTest::ThreadsafeDeathTests threadsafe;
    // the folder, the same in the parent and in the child, which runs the test again up to the death statement. (In
    // the wide environment: qputenv() and qgetenv() use the narrow one, whose bytes the CRT converts with the code page
    // of its locale, which Natron sets to UTF-8 after the child has made its narrow environment with the ANSI code page:
    // the child would get another folder.)
    const char* const variable = "NATRON_TEST_CRASH_REPORT_DIR";
    QTemporaryDir tmp;
    QString dir = QString::fromStdString( ProcInfo::getenv_wrapper(variable) );
    const bool parent = dir.isEmpty();
    if (parent) {
        ASSERT_TRUE( tmp.isValid() );
        dir = tmp.path() + QString::fromUtf8("/reports \xc3\xa9"); // "reports é"
        ProcInfo::putenv_wrapper( variable, dir.toStdString() );
    }
    EXPECT_DEATH( {
        CrashReport::install(dir.toStdString(), "advice", false);
        crashOnAThread();
    }, "stopped on an unhandled exception.\r?\nException code: 0xc0000005\r?\nModule: .*Tests\\.exe" );
    qunsetenv(variable);
    const QStringList reports = QDir(dir).entryList(QStringList() << QString::fromUtf8("crash-*.txt"), QDir::Files);
    ASSERT_EQ( 1, reports.size() ) << dir.toStdString();
    QFile f( QDir(dir).filePath(reports[0]) );
    ASSERT_TRUE( f.open(QIODevice::ReadOnly) );
    const QString report = QString::fromUtf8( f.readAll() );
    EXPECT_TRUE( report.contains( QString::fromUtf8("Exception code: 0xc0000005\r\n") ) ) << report.toStdString();
    EXPECT_TRUE( report.contains( QString::fromUtf8("Tests.exe") ) ) << report.toStdString();
    EXPECT_TRUE( report.startsWith( QString::fromUtf8(NATRON_APPLICATION_NAME " " NATRON_VERSION_STRING " stopped") ) ) << report.toStdString();
}

// A crash under the loader lock (in a DllMain, as a plug-in or a driver loads), with the message on: the message's
// thread can't start then, and the filter waits for it a few seconds only before it chains; the report is written
TEST(CrashReport, ACrashUnderTheLoaderLockDoesNotWaitForTheMessage)
{
    const NatronTest::ThreadsafeDeathTests threadsafe;
    const char* const variable = "NATRON_TEST_CRASH_REPORT_DIR";
    QTemporaryDir tmp;
    QString dir = QString::fromStdString( ProcInfo::getenv_wrapper(variable) ); // (the temporary folder may not be ASCII)
    const bool parent = dir.isEmpty();
    if (parent) {
        ASSERT_TRUE( tmp.isValid() );
        dir = tmp.path() + QString::fromUtf8("/reports");
        ProcInfo::putenv_wrapper( variable, dir.toStdString() );
    }
    const std::wstring dll = QString::fromUtf8(NATRON_TESTS_CRASH_IN_DLLMAIN).toStdWString();
    QElapsedTimer timer;
    timer.start();
    EXPECT_DEATH( {
        CrashReport::install(dir.toStdString(), "advice", true);
        LoadLibraryW( dll.c_str() );
    }, "stopped on an unhandled exception.\r?\nException code: 0xc0000005\r?\nModule: .*CrashInDllMain" );
    const qint64 milliseconds = timer.elapsed();
    qunsetenv(variable);
    std::cout << "the death test took " << milliseconds << " ms" << std::endl;
    // (the child's start, its 5 s wait for the message's thread; not the 10 minutes of a message)
    EXPECT_LT(milliseconds, 60000);
    const QStringList reports = QDir(dir).entryList(QStringList() << QString::fromUtf8("crash-*.txt"), QDir::Files);
    ASSERT_EQ( 1, reports.size() ) << dir.toStdString();
}

// A second install() does nothing
TEST(CrashReport, InstallsOnce)
{
    const NatronTest::ThreadsafeDeathTests threadsafe;
    EXPECT_EXIT( {
        const std::string tmp = QDir::tempPath().toStdString();
        const bool first = CrashReport::install(tmp + "/NatronTest crash reports", "", false);
        const bool second = CrashReport::install(tmp + "/NatronTest other", "", false);
        std::exit( (first && !second && (CrashReport::reportPath().find("crash reports") != std::string::npos)) ? 0 : 1 );
    }, testing::ExitedWithCode(0), "" );
}
#else
// Elsewhere, install() does nothing (a crash ends as before: Linux's SIGSEGV handler, macOS's crash reporter)
TEST(CrashReport, InstallDoesNothingOutsideWindows)
{
    EXPECT_FALSE( CrashReport::install("/tmp/NatronTest", "", false) );
    EXPECT_TRUE( CrashReport::reportPath().empty() );
}
#endif
