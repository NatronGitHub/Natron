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

// OpenGLStartupCheck binDir: what Natron.exe does as it starts (OpenGLStartup::chooseAndLoad()), with binDir as its
// folder, in an executable that doesn't import opengl32.dll either (Global/OpenGL32Imports.cpp). It prints three lines,
// in UTF-8: the choice (0: bin\opengl32.dll, 1: the system's, 2: bin\mesa's), the path of the opengl32.dll loaded then,
// which the calls through Global/OpenGL32Imports.cpp reach, and the reason. With --probe-opengl, it is the probe
// (OpenGLStartup::probeSystem()). Tests/OpenGLStartup_Test.cpp runs it.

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

extern "C" {
    int wmain(int argc, wchar_t** argv); // declared, for -Wmissing-declarations
    int wmain(int argc, wchar_t** argv)
    {
        if ( (argc == 2) && (std::wcscmp(argv[1], OpenGLStartup::kProbeArgument) == 0) ) {
            return OpenGLStartup::probeExitStatus( OpenGLStartup::probeSystem() );
        }
        if (argc != 2) {
            std::fprintf(stderr, "usage: OpenGLStartupCheck binDir\n");

            return 2;
        }
        wchar_t exe[MAX_PATH];
        const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if ( (n == 0) || (n >= MAX_PATH) ) {
            return 2;
        }
        if ( GetModuleHandleW(L"opengl32.dll") ) {
            std::fprintf(stderr, "opengl32.dll is loaded before the choice\n");

            return 3;
        }
        std::string reason;
        const OpenGLStartup::Choice choice = OpenGLStartup::chooseAndLoad(exe, argv[1], &reason);
        // a call through the pointers of Global/OpenGL32Imports.cpp, which loads nothing else
        (void)wglGetCurrentContext();
        wchar_t gl[MAX_PATH] = L"";
        const HMODULE module = GetModuleHandleW(L"opengl32.dll");
        if (module) {
            GetModuleFileNameW(module, gl, MAX_PATH);
        }
        std::printf( "%d\n%s\n%s\n", (int)choice, StrUtils::utf16_to_utf8(gl).c_str(), reason.c_str() );

        return 0;
    }
} // extern "C"
