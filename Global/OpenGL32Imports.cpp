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

// Windows: the opengl32.dll functions that an executable linked with this file calls directly (openfx's HostSupport
// WGL backend: wglCreateContext, wglDeleteContext, wglGetCurrentContext, wglGetCurrentDC, wglGetProcAddress and
// wglMakeCurrent), without importing opengl32.dll. Their declarations are dllimport, so the calls go through the
// pointers __imp_<name>: this file defines them, the linker takes them instead of the import library's, and each
// points to a function that calls the function of the opengl32.dll loaded at that time (else the one that
// LoadLibraryW(L"opengl32.dll") finds). Natron.exe then chooses which opengl32.dll to load as it starts
// (Engine/OpenGLStartup.h), which an import would have loaded before main(). A function that some code of the
// executable calls directly and that this file doesn't define brings the import back: Tests/OpenGLStartup_Test.cpp
// checks that Natron.exe imports nothing from opengl32.dll.

#ifdef _WIN32

// The names __imp_<function> are those of x86-64 and ARM64; i686 (_imp__<function>@<n>) and ARM64EC/ARM64X (other
// mangled names) would keep the import of opengl32.dll without a word
#if !( defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || defined(_M_ARM64) ) || defined(_M_ARM64EC) || defined(__arm64ec__)
#error "Global/OpenGL32Imports.cpp: only for x86-64 and ARM64 (the names of the import pointers)"
#endif

#include <windows.h>

namespace {
// opengl32.dll: the one loaded, or the one of the usual search (the folder of the executable, then the system's)
HMODULE
openGL32()
{
    static const HMODULE module = []() {
        const HMODULE loaded = GetModuleHandleW(L"opengl32.dll");

        return loaded ? loaded : LoadLibraryW(L"opengl32.dll");
    }();

    return module;
}

template <typename F>
F
real(const char* name)
{
    const HMODULE module = openGL32();

    // (through void (*)(), the generic function pointer type of -Wcast-function-type)
    return module ? reinterpret_cast<F>( reinterpret_cast<void (*)()>( GetProcAddress(module, name) ) ) : nullptr;
}

typedef HGLRC (WINAPI * CreateContextF)(HDC);
typedef BOOL (WINAPI * DeleteContextF)(HGLRC);
typedef HGLRC (WINAPI * GetCurrentContextF)();
typedef HDC (WINAPI * GetCurrentDCF)();
typedef PROC (WINAPI * GetProcAddressF)(LPCSTR);
typedef BOOL (WINAPI * MakeCurrentF)(HDC, HGLRC);

HGLRC WINAPI
createContext(HDC dc)
{
    static const CreateContextF f = real<CreateContextF>("wglCreateContext");

    return f ? f(dc) : nullptr;
}

BOOL WINAPI
deleteContext(HGLRC context)
{
    static const DeleteContextF f = real<DeleteContextF>("wglDeleteContext");

    return f ? f(context) : FALSE;
}

HGLRC WINAPI
getCurrentContext()
{
    static const GetCurrentContextF f = real<GetCurrentContextF>("wglGetCurrentContext");

    return f ? f() : nullptr;
}

HDC WINAPI
getCurrentDC()
{
    static const GetCurrentDCF f = real<GetCurrentDCF>("wglGetCurrentDC");

    return f ? f() : nullptr;
}

PROC WINAPI
getProcAddress(LPCSTR name)
{
    static const GetProcAddressF f = real<GetProcAddressF>("wglGetProcAddress");

    return f ? f(name) : nullptr;
}

BOOL WINAPI
makeCurrent(HDC dc,
            HGLRC context)
{
    static const MakeCurrentF f = real<MakeCurrentF>("wglMakeCurrent");

    return f ? f(dc, context) : FALSE;
}
} // anon namespace

// (the names of the import library's pointers, which the dllimport calls read; x86-64 and ARM64 have no leading
// underscore)
extern "C" {
    CreateContextF __imp_wglCreateContext = createContext;
    DeleteContextF __imp_wglDeleteContext = deleteContext;
    GetCurrentContextF __imp_wglGetCurrentContext = getCurrentContext;
    GetCurrentDCF __imp_wglGetCurrentDC = getCurrentDC;
    GetProcAddressF __imp_wglGetProcAddress = getProcAddress;
    MakeCurrentF __imp_wglMakeCurrent = makeCurrent;
}

#endif // _WIN32
