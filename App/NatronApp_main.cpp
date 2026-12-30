/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#include <QtGlobal> // for Q_OS_*
#if defined(Q_OS_UNIX)
#include <sys/time.h>     // for getrlimit on linux
#include <sys/resource.h> // for getrlimit
#if defined(__APPLE__)
#include <sys/syslimits.h> // OPEN_MAX
#endif
#endif

#include "Gui/GuiApplicationManager.h"

#include <cstdio>  // perror
#include <cstdlib> // exit
#include <fstream>
#include <sstream>
#include <string>
#include <iostream>

#include <QCoreApplication>

#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif

#include "Engine/CLArgs.h"
#include "GuiRecorder/GuiRecorder.h"

NATRON_NAMESPACE_USING

#ifdef Q_OS_WIN
// Hybrid laptops (NVIDIA Optimus, AMD PowerXpress): the drivers run an executable that exports these symbols with
// the value 1 on the discrete, high-performance GPU. They must be exported by the executable itself, not by a
// library (they were in Engine/OSGLContext_win.cpp, disabled, before #1984). Natron's OpenGL renders and its
// viewer then use that GPU.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif


#ifdef Q_OS_WIN
#include <QSettings> // for console settings

#include <windows.h>
#include <cwchar> // _wcsicmp, wcscmp

#include "Engine/OpenGLStartup.h"

// Natron.exe doesn't import opengl32.dll (Global/OpenGL32Imports.cpp): before anything uses OpenGL, it loads the
// one that OpenGLStartup::chooseAndLoad() chooses, bin\opengl32.dll when there is one, the software renderer of
// bin\mesa when the system's can't run the viewer, and the system's otherwise (#1081). Qt's dynamic OpenGL loads the
// desktop opengl32.dll from the system directory only: with another one loaded, the process would have two of them,
// Qt's test of the system's fails, and the viewer gets no OpenGL context (#2890). Tell Qt to use the opengl32.dll that
// the process has, so that the viewer, the plug-ins' overlays (which call opengl32.dll directly) and the OpenGL renders
// all use the same one. Each variable is set only if the user didn't set it: a user's QT_OPENGL alone (desktop, or
// software, which then also uses that opengl32.dll) still gets the right DLL.
// (Programs that Natron starts inherit both variables; NatronRenderer doesn't use Qt's OpenGL.)
namespace {
void
useLoadedOpenGL()
{
    HMODULE gl = GetModuleHandleW(L"opengl32.dll");
    if (!gl) {
        return;
    }
    std::wstring glPath = OpenGLStartup::modulePath(gl);
    wchar_t systemDir[MAX_PATH];
    const UINT m = GetSystemDirectoryW(systemDir, MAX_PATH);
    const std::wstring::size_type slash = glPath.find_last_of(L'\\');
    if ( (m == 0) || (m >= MAX_PATH) || (slash == std::wstring::npos) ) {
        return;
    }
    glPath.resize(slash);
    if (_wcsicmp(glPath.c_str(), systemDir) == 0) {
        return; // the system's opengl32.dll: Qt chooses as usual
    }
    if ( !qEnvironmentVariableIsSet("QT_OPENGL") ) {
        qputenv("QT_OPENGL", "desktop"); // no test of the system's OpenGL
    }
    if ( !qEnvironmentVariableIsSet("QT_OPENGL_DLL") ) {
        // LoadLibrary("opengl32"): the module already loaded, not the system's. The name must be "opengl32", without
        // ".dll": Qt 5.15's QWindowsOpengl32DLL::init (qwindowsglcontext.cpp) compares it with "opengl32", and any other
        // name makes it also load the system's opengl32.dll, which would give the process two of them again.
        qputenv("QT_OPENGL_DLL", "opengl32");
    }
}

// Chooses and loads the opengl32.dll of Natron.exe (OpenGLStartup.h; probe: in the GUI only, before Qt), and says
// which one, when it is not the system's or when the probe ran (with its time)
void
loadOpenGL(bool probe)
{
    const OpenGLStartup::Decision d = OpenGLStartup::chooseAndLoadForThisProcess(probe);
    if ( (d.choice != OpenGLStartup::Choice::eSystem) || (d.probeMilliseconds >= 0) || !d.loadedBefore.empty() ) {
        std::cerr << "OpenGL: " << d.reason;
        if ( !d.loadedBefore.empty() ) {
            std::cerr << " (" << d.loadedBefore << ")";
        }
        if (d.probeMilliseconds >= 0) {
            std::cerr << " (the check of the system's OpenGL took " << d.probeMilliseconds << " ms)";
        }
        std::cerr << std::endl;
    }
}
} // anonymous namespace

// g++ knows nothing about wmain
// https://sourceforge.net/p/mingw-w64/wiki2/Unicode%20apps/
// If it fails to compile it means either UNICODE or _UNICODE is not defined (CMakeLists.txt defines them) and
// the project is not linking against -municode
extern "C" {
int wmain(int argc, wchar_t** argv); // declared, for -Wmissing-declarations
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char *argv[])
#endif
{
#ifdef Q_OS_WIN
    // the probe of the system's OpenGL (OpenGLStartup::probeSystemInChildProcess()), first: nothing else of Natron
    // runs in that process, and it sees the system's opengl32.dll only
    if ( (argc == 2) && (std::wcscmp(argv[1], OpenGLStartup::kProbeArgument) == 0) ) {
        OpenGLStartup::probeAndExit();
    }
#endif
#ifdef DEBUG
    // NATRON_NO_FP_TRAPS=1: no trapped floating point exception, in any thread. Mesa llvmpipe's threads
    // inherit the trapping of the thread that starts them, and its JIT-compiled shaders raise
    // exceptions (SIGFPE, #1537). The GUI tests use it (--test does the same). Natron turns the trapping off by itself
    // when it uses llvmpipe (OpenGLRenderers::usedLlvmpipe()), and keeps it on real GPUs.
    if (qEnvironmentVariableIntValue("NATRON_NO_FP_TRAPS") == 1) {
        boost_adaptbx::floating_point::trapping_disabled() = true;
        qWarning("NATRON_NO_FP_TRAPS=1: floating point exceptions are not trapped (debug build)");
    }
    boost_adaptbx::floating_point::exception_trapping trap(boost_adaptbx::floating_point::exception_trapping::division_by_zero |
                                                           boost_adaptbx::floating_point::exception_trapping::invalid |
                                                           boost_adaptbx::floating_point::exception_trapping::overflow);
#endif

#ifdef Q_OS_WIN
    // Setup Windows console output
    QSettings settings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
    bool enableConsoleWindow = settings.value( QString::fromUtf8("enableConsoleWindow"), false ).toBool();
    HANDLE stdOutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (stdOutHandle == INVALID_HANDLE_VALUE) {
        // Already having an invalid handle when starting likely means something is terribly wrong.
        OutputDebugStringA("Invalid STD_OUTPUT_HANDLE.");
        return 1;
    }
    if (stdOutHandle == NULL) {
        // A console is not already attached to this process. Try attaching to our parent's console.
        bool hasConsole = AttachConsole(ATTACH_PARENT_PROCESS);
        if (!hasConsole && enableConsoleWindow) {
            // Failed to attach to the parent console. Try creating a console window.
            hasConsole = AllocConsole();
        }

        if (hasConsole) {
            // Reopen stdout & stderr streams so that writing to
            // them will display on the attached/allocated console.
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
    }
#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
    // Set window title bar color based on dark/light theme
    // https://www.qt.io/blog/dark-mode-on-windows-11-with-qt-6.5
    // https://learn.microsoft.com/en-us/answers/questions/1161597/how-to-detect-windows-application-dark-mode
    QSettings registry(QString::fromUtf8("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                       QSettings::NativeFormat);
    if (registry.value(QString::fromUtf8("AppsUseLightTheme"), 0).toInt() == 0) {
        qputenv("QT_QPA_PLATFORM", "windows:darkmode=1");
    }
#endif
#endif

#if defined(Q_OS_UNIX) && defined(RLIMIT_NOFILE)
    /*
     Avoid 'Too many open files' on Unix.

     Increase the number of file descriptors that the process can open to the maximum allowed.
     - By default, Mac OS X only allows 256 file descriptors, which can easily be reached.
     - On Linux, the default limit is usually 1024.

     Note that due to a bug in stdio on OS X, the limit on the number of files opened using fopen()
     cannot be changed after the first call to stdio (e.g. printf() or fopen()).
     Consequently, this has to be the first thing to do in main().
     */
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
        if (rl.rlim_max > rl.rlim_cur) {
            rl.rlim_cur = rl.rlim_max;
            if (setrlimit(RLIMIT_NOFILE, &rl) != 0) {
#             if defined(__APPLE__) && defined(OPEN_MAX)
                // On Mac OS X, setrlimit(RLIMIT_NOFILE, &rl) fails to set
                // rlim_cur above OPEN_MAX even if rlim_max > OPEN_MAX.
                if (rl.rlim_cur > OPEN_MAX) {
                    rl.rlim_cur = OPEN_MAX;
                    setrlimit(RLIMIT_NOFILE, &rl);
                }
#             endif
            }
        }
    }
#endif
    
    CLArgs::printBackGroundWelcomeMessage();
    CLArgs args(argc, argv, false);

    const auto error = args.getError();
    if (error) {
        return error.value();
    }

    // the Python API of the GUI part of the Python projects, in both modes
    GuiRecorder::install();
    if ( args.isBackgroundMode() ) {
#ifdef Q_OS_WIN
        // (no probe: a render needs no viewer, and a background run starts fast; HostSupport's WGL backend needs the
        // module loaded before it starts)
        loadOpenGL(false);
#endif
        AppManager manager;

        // coverity[tainted_data]
#ifdef Q_OS_WIN
        if ( !manager.loadW(argc, argv, args) ) {
#else
        if ( !manager.load(argc, argv, args) ) {
#endif
            return 1;
        } else {
            // natron.quit(exitCode), or 1 if a render failed
            return manager.exitStatus();
        }
    } else {
#ifdef Q_OS_WIN
        loadOpenGL(true);
        useLoadedOpenGL();
#endif
        GuiApplicationManager manager;

        // coverity[tainted_data]
        //exec() is called within the GuiApplicationManager
#ifdef Q_OS_WIN
        bool ret = manager.loadW(argc, argv, args);
#else
        bool ret = manager.load(argc, argv, args);
#endif
        if ( manager.isQuitRequested() || manager.isTestMode() ) {
            // natron.quit(exitCode), or the status of a GUI test (Natron --test), which is 1 if it did not run
            return manager.getRequestedExitCode();
        }

        return ret;
    }
} // main
#ifdef Q_OS_WIN
} // extern "C"
#endif

