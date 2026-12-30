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

// OpenGLStartupCheck [--no-probe|--preload] binDir: what Natron.exe does as it starts
// (OpenGLStartup::chooseAndLoad()), with binDir as its folder, in an executable that doesn't import opengl32.dll either
// (Global/OpenGL32Imports.cpp): with the probe (the GUI), without it (--no-probe: Natron.exe -b), or with the system's
// opengl32.dll loaded first (--preload: as if a DLL that the executable imports imported it). It prints four lines, in
// UTF-8: the choice (0: bin\opengl32.dll, 1: the system's, 2: bin\mesa's), the path of the opengl32.dll loaded then,
// which the calls through Global/OpenGL32Imports.cpp reach, the reason, and the probe's time in ms (-1: none). With
// --probe-opengl, it is the probe (OpenGLStartup::probeAndExit()). Tests/OpenGLStartup_Test.cpp runs it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Engine/OpenGLStartup.h"

#include <cstdio>
#include <cwchar>
#include <string>

#include <windows.h>

#include "Global/StrUtils.h"

NATRON_NAMESPACE_USING

namespace {
int
check(int argc,
      wchar_t** argv)
{
    if ( (argc == 2) && (std::wcscmp(argv[1], OpenGLStartup::kProbeArgument) == 0) ) {
        OpenGLStartup::probeAndExit();
    }
    const bool noProbe = (argc == 3) && (std::wcscmp(argv[1], L"--no-probe") == 0);
    const bool preload = (argc == 3) && (std::wcscmp(argv[1], L"--preload") == 0);
    if ( (argc != 2) && !noProbe && !preload ) {
        std::fprintf(stderr, "usage: OpenGLStartupCheck [--no-probe|--preload] binDir\n");

        return 2;
    }
    if ( GetModuleHandleW(L"opengl32.dll") ) {
        std::fprintf(stderr, "opengl32.dll is loaded before the choice\n");

        return 3;
    }
    if (preload) {
        LoadLibraryW(L"opengl32.dll"); // (the folder of this executable has none: the system's)
    }
    const std::wstring exe = OpenGLStartup::modulePath(nullptr);
    const OpenGLStartup::Decision d = OpenGLStartup::chooseAndLoad(exe, argv[argc - 1], !noProbe);
    // a call through the pointers of Global/OpenGL32Imports.cpp, which loads nothing else
    (void)wglGetCurrentContext();
    const HMODULE module = GetModuleHandleW(L"opengl32.dll");
    const std::wstring gl = module ? OpenGLStartup::modulePath(module) : std::wstring();
    std::printf( "%d\n%s\n%s\n%lld\n", static_cast<int>(d.choice), StrUtils::utf16_to_utf8(gl).c_str(), d.reason.c_str(),
                 d.probeMilliseconds );

    return 0;
}
} // anon namespace

// (C linkage: the entry point that MinGW's -municode calls; g++ knows nothing about wmain)
extern "C" int wmain(int argc, wchar_t** argv);
int
wmain(int argc,
      wchar_t** argv)
{
    return check(argc, argv);
}
