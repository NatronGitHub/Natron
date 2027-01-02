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

// OpenGLStartup: which opengl32.dll Natron.exe uses on Windows (#1081: a Natron whose system OpenGL can't run the
// viewer, as in a virtual machine or on a computer without a graphics driver, used to stop at startup until the user
// copied the software renderer to bin). The choice and the viewer's requirements, on every platform; on Windows, the
// probe of this machine's OpenGL, what OpenGLStartupCheck (Natron.exe's startup, with a folder of the test's) loads,
// and that Natron.exe and OpenGLStartupCheck import nothing from opengl32.dll, which would load the system's before
// the choice. Functional test.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Engine/OpenGLStartup.h"

#include <iostream>
#include <functional>
#include <string>

#include <gtest/gtest.h>

#ifdef __NATRON_WIN32__
#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

#include <windows.h>

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QProcess>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include "OpenGLStartupCheck/PEImports.h"
#endif

NATRON_NAMESPACE_USING

namespace {
const char* const kExtensions = "GL_ARB_multitexture GL_ARB_vertex_buffer_object GL_EXT_bgra GL_ARB_pixel_buffer_object";
} // anon namespace

TEST(OpenGLStartup, MeetsViewerRequirements)
{
    // OpenGL 2.0 or later, with both extensions
    EXPECT_TRUE( OpenGLStartup::meetsViewerRequirements("2.0", kExtensions) );
    EXPECT_TRUE( OpenGLStartup::meetsViewerRequirements("4.6.0 NVIDIA 551.23", kExtensions) );
    EXPECT_TRUE( OpenGLStartup::meetsViewerRequirements("4.5 (Compatibility Profile) Mesa 25.1.0", kExtensions) );
    EXPECT_TRUE( OpenGLStartup::meetsViewerRequirements("10.0", kExtensions) );
    // the Microsoft Basic Render Driver (no graphics driver): OpenGL 1.1
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("1.1.0", kExtensions) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("1.5", kExtensions) );
    // a missing extension, or one whose name only starts like it
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("3.3", "GL_ARB_vertex_buffer_object") );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("3.3", "GL_ARB_pixel_buffer_object") );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("3.3", "GL_ARB_vertex_buffer_object_x GL_ARB_pixel_buffer_object") );
    // not a version
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("", kExtensions) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("2", kExtensions) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("2.", kExtensions) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements("OpenGL ES 3.0", kExtensions) );
    // from the numbers (glad's, for the viewer)
    EXPECT_TRUE( OpenGLStartup::meetsViewerRequirements(2, 0, true, true) );
    EXPECT_TRUE( OpenGLStartup::meetsViewerRequirements(3, 0, true, true) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements(1, 9, true, true) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements(4, 6, false, true) );
    EXPECT_FALSE( OpenGLStartup::meetsViewerRequirements(4, 6, true, false) );
}

TEST(OpenGLStartup, Choose)
{
    using OpenGLStartup::Choice;
    struct Case
    {
        bool appDir;
        const char* environment;
        bool software;
        int probe; // -2: no probe (Natron.exe -b), -1: not to be called, 0: fails, 1: succeeds
        Choice expected;
    };
    const Case cases[] = {
        // an opengl32.dll in bin: that one, whatever else
        { true, "", true, -1, Choice::eAppDir },
        { true, "software", true, -1, Choice::eAppDir },
        { true, "system", false, -1, Choice::eAppDir },
        // NATRON_OPENGL, in any case, without a probe
        { false, "software", true, -1, Choice::eSoftware },
        { false, "Software", true, -1, Choice::eSoftware },
        { false, "software", false, -1, Choice::eSystem },
        { false, "system", true, -1, Choice::eSystem },
        { false, "SYSTEM", true, -1, Choice::eSystem },
        // no software renderer: the system's, without a probe
        { false, "", false, -1, Choice::eSystem },
        { false, "other", false, -1, Choice::eSystem },
        // otherwise the probe of the system's decides (another value of NATRON_OPENGL is ignored)
        { false, "", true, 1, Choice::eSystem },
        { false, "", true, 0, Choice::eSoftware },
        { false, "other", true, 0, Choice::eSoftware },
        // without the probe: the system's
        { false, "", true, -2, Choice::eSystem },
        { false, "software", true, -2, Choice::eSoftware },
        { true, "", true, -2, Choice::eAppDir },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE( std::string("appDir ") + (c.appDir ? "yes" : "no") + ", NATRON_OPENGL \"" + c.environment +
                      "\", software " + (c.software ? "yes" : "no") );
        int calls = 0;
        std::function<bool()> probe;
        if (c.probe != -2) {
            probe = [&calls, &c]() {
                ++calls;

                return c.probe == 1;
            };
        }
        const OpenGLStartup::Decision d = OpenGLStartup::choose(c.appDir, c.environment, c.software, probe);
        EXPECT_EQ( static_cast<int>(c.expected), static_cast<int>(d.choice) );
        EXPECT_EQ( (c.probe < 0) ? 0 : 1, calls );
        EXPECT_FALSE( d.reason.empty() );
        EXPECT_EQ(-1, d.probeMilliseconds); // (chooseAndLoad() measures it)
    }
}

#ifdef __NATRON_WIN32__
namespace {
std::string
fileBytes(const char* path)
{
    std::ifstream file(path, std::ios::binary);

    return std::string( std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() );
}

QString
systemDirectory()
{
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);

    return ( (n > 0) && (n < MAX_PATH) ) ? QDir::cleanPath( QString::fromWCharArray(dir) ) : QString();
}

// OpenGLStartupCheck [option] binDir, with NATRON_OPENGL set to environment (unset if null): its four lines
QStringList
runCheck(const QString& binDir,
         const char* environment,
         const char* option = nullptr)
{
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove( QString::fromUtf8("NATRON_OPENGL") );
    if (environment) {
        env.insert( QString::fromUtf8("NATRON_OPENGL"), QString::fromUtf8(environment) );
    }
    process.setProcessEnvironment(env);
    QStringList arguments;
    if (option) {
        arguments << QString::fromUtf8(option);
    }
    process.start( QString::fromUtf8(NATRON_TESTS_OPENGL_STARTUP_CHECK), arguments << QDir::toNativeSeparators(binDir) );
    if ( !process.waitForFinished(120000) || (process.exitStatus() != QProcess::NormalExit) || (process.exitCode() != 0) ) {
        ADD_FAILURE() << "OpenGLStartupCheck: exit " << process.exitCode() << ", " << process.readAllStandardError().toStdString();

        return QStringList();
    }
    QStringList lines = QString::fromUtf8( process.readAllStandardOutput() ).split( QLatin1Char('\n') );
    if (lines.size() < 4) {
        ADD_FAILURE() << "OpenGLStartupCheck: " << lines.join( QLatin1Char('|') ).toStdString();

        return QStringList();
    }
    for (QString& line : lines) {
        line = line.trimmed();
    }

    return lines;
}

// whether two paths name the same file (Windows paths: any case, any separator)
bool
samePath(const QString& a,
         const QString& b)
{
    return QDir::cleanPath( QDir::fromNativeSeparators(a) ).compare(QDir::cleanPath( QDir::fromNativeSeparators(b) ), Qt::CaseInsensitive) == 0;
}
} // anon namespace

// Both import no opengl32.dll: an import would load the system's before main(), and the choice would be lost (a
// function of opengl32.dll that Natron calls directly and that Global/OpenGL32Imports.cpp lacks brings it back)
TEST(OpenGLStartup, NoImportOfOpenGL32)
{
    for ( const char * path : { NATRON_TESTS_NATRON_EXE, NATRON_TESTS_OPENGL_STARTUP_CHECK } ) {
        SCOPED_TRACE(path);
        const std::vector<std::string> imports = NatronTest::peImports( fileBytes(path) );
        // (the reader works: every executable imports kernel32.dll)
        EXPECT_NE( imports.end(), std::find( imports.begin(), imports.end(), std::string("kernel32.dll") ) );
        EXPECT_EQ( imports.end(), std::find( imports.begin(), imports.end(), std::string("opengl32.dll") ) );
    }
}

// The exit status of a probe (exe --probe-opengl), and its wall time in *milliseconds
static int
probeStatus(const char* exe,
            qint64* milliseconds)
{
    QProcess process;
    QElapsedTimer timer;
    timer.start();
    process.start( QString::fromUtf8(exe), QStringList() << QString::fromWCharArray(OpenGLStartup::kProbeArgument) );
    const bool finished = process.waitForFinished(120000);
    *milliseconds = timer.elapsed();
    if ( !finished || (process.exitStatus() != QProcess::NormalExit) ) {
        return -1;
    }

    return process.exitCode();
}

// The probe of this machine's OpenGL: in this process (the Tests binary imports the system's, the one that
// probeSystem() loads), and the real Natron.exe --probe-opengl, which also says whether something that Natron.exe
// imports imports opengl32.dll (kProbeAlreadyLoaded), and how long the check that each GUI start runs takes
TEST(OpenGLStartup, ProbeSystem)
{
    const OpenGLStartup::ProbeResult result = OpenGLStartup::probeSystem();
    std::cout << "the system's OpenGL: " << (result.context ? "a context" : "no context") << ", GL_VERSION \""
              << result.version << "\", GL_RENDERER \"" << result.renderer << "\"" << std::endl;
    const int status = OpenGLStartup::probeExitStatus(result);
    if (result.context) {
        EXPECT_FALSE( result.version.empty() );
    }
    for ( const char * exe : { NATRON_TESTS_NATRON_EXE, NATRON_TESTS_OPENGL_STARTUP_CHECK } ) {
        SCOPED_TRACE(exe);
        qint64 milliseconds = 0;
        const int childStatus = probeStatus(exe, &milliseconds);
        std::cout << exe << " --probe-opengl: status " << childStatus << ", " << milliseconds << " ms" << std::endl;
        EXPECT_NE(OpenGLStartup::kProbeAlreadyLoaded, childStatus) << "an opengl32.dll was loaded before main()";
        // the same answer as the probe in this process (on a laptop with two GPUs, Tests and OpenGLStartupCheck, which
        // don't export NvOptimusEnablement and AmdPowerXpressRequestHighPerformance, may get another GPU than Natron.exe)
        EXPECT_EQ(status, childStatus);
    }
}

// What Natron.exe's startup loads, in a folder whose name is not ASCII, with a stand-in for the software renderer (a
// copy of the system's opengl32.dll, which loads from any folder)
TEST(OpenGLStartup, ChoosesAndLoads)
{
    const QString systemDir = systemDirectory();
    ASSERT_FALSE( systemDir.isEmpty() );
    const QString systemOpenGL = systemDir + QString::fromUtf8("/opengl32.dll");
    QTemporaryDir tmp;
    ASSERT_TRUE( tmp.isValid() );
    const QString bin = tmp.path() + QString::fromUtf8("/bin \xc3\xa9");
    ASSERT_TRUE( QDir().mkpath( bin + QString::fromUtf8("/mesa") ) );
    const QString software = bin + QString::fromUtf8("/mesa/opengl32.dll");
    ASSERT_TRUE( QFile::copy(systemOpenGL, software) );

    QStringList out = runCheck(bin, "software");
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("2"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(software, out[1]) ) << out[1].toStdString();

    out = runCheck(bin, "system");
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("1"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(systemOpenGL, out[1]) ) << out[1].toStdString();

    // the probe, in a child process, decides: the software renderer when the system's can't run the viewer (no
    // graphics driver on most CI runners)
    const bool systemRunsTheViewer = OpenGLStartup::probeExitStatus( OpenGLStartup::probeSystem() ) == 0;
    out = runCheck(bin, nullptr);
    ASSERT_GE(out.size(), 4);
    std::cout << "the choice without NATRON_OPENGL: " << out[2].toStdString() << ", probe " << out[3].toStdString() << " ms" << std::endl;
    EXPECT_GE(out[3].toLongLong(), 0); // (measured)
    // (a probe that took the whole timeout, e.g. on a loaded machine, keeps the system's)
    // (100 ms less: GetTickCount64() counts in steps of 10-16 ms)
    const bool timedOut = out[3].toLongLong() >= static_cast<long long>(OpenGLStartup::kProbeTimeoutMs) - 100;
    if (timedOut) {
        std::cout << "the probe took the whole timeout: the system's OpenGL is kept" << std::endl;
    }
    const bool keepsSystem = systemRunsTheViewer || timedOut;
    EXPECT_EQ( QString::fromUtf8(keepsSystem ? "1" : "2"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(keepsSystem ? systemOpenGL : software, out[1]) ) << out[1].toStdString();

    // without the probe (Natron.exe -b): the system's, and NATRON_OPENGL still applies
    out = runCheck(bin, nullptr, "--no-probe");
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("1"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(systemOpenGL, out[1]) ) << out[1].toStdString();
    EXPECT_EQ( QString::fromUtf8("-1"), out[3] );
    out = runCheck(bin, "software", "--no-probe");
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("2"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(software, out[1]) ) << out[1].toStdString();

    // an opengl32.dll loaded before the choice: kept, and said
    out = runCheck(bin, "software", "--preload");
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("1"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(systemOpenGL, out[1]) ) << out[1].toStdString();
    EXPECT_TRUE( out[2].contains( QString::fromUtf8("loaded before the choice") ) ) << out[2].toStdString();

    // an opengl32.dll in bin (copied there by the user, or by Setup.exe's component): that one
    const QString appDir = bin + QString::fromUtf8("/opengl32.dll");
    ASSERT_TRUE( QFile::copy(systemOpenGL, appDir) );
    out = runCheck(bin, "system");
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("0"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(appDir, out[1]) ) << out[1].toStdString();
    ASSERT_TRUE( QFile::remove(appDir) );

    // no software renderer: the system's, without a probe
    ASSERT_TRUE( QFile::remove(software) );
    out = runCheck(bin, nullptr);
    ASSERT_GE(out.size(), 4);
    EXPECT_EQ( QString::fromUtf8("1"), out[0] ) << out[2].toStdString();
    EXPECT_TRUE( samePath(systemOpenGL, out[1]) ) << out[1].toStdString();
}
#endif // __NATRON_WIN32__
