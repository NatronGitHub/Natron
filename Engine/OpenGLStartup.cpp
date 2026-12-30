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

#include "OpenGLStartup.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

#ifdef __NATRON_WIN32__
#include <cwchar>
#include <windows.h>

#include "Global/StrUtils.h"
#endif

NATRON_NAMESPACE_ENTER

namespace OpenGLStartup {
bool
meetsViewerRequirements(const std::string& version,
                        const std::string& extensions)
{
    // GL_VERSION: "<major>.<minor>[.<release>][ <vendor information>]"
    std::size_t i = 0;
    int major = 0;
    int minor = 0;
    bool digits = false;
    while ( (i < version.size()) && std::isdigit( (unsigned char)version[i] ) ) {
        major = major * 10 + (version[i] - '0');
        digits = true;
        ++i;
    }
    if ( !digits || (i >= version.size()) || (version[i] != '.') ) {
        return false;
    }
    ++i;
    digits = false;
    while ( (i < version.size()) && std::isdigit( (unsigned char)version[i] ) ) {
        minor = minor * 10 + (version[i] - '0');
        digits = true;
        ++i;
    }
    if ( !digits || (major < NATRON_OPENGL_VERSION_REQUIRED_MAJOR) ||
         ( (major == NATRON_OPENGL_VERSION_REQUIRED_MAJOR) && (minor < NATRON_OPENGL_VERSION_REQUIRED_MINOR) ) ) {
        return false;
    }
    // (whole names of the space-separated list)
    bool vbo = false;
    bool pbo = false;
    std::istringstream names(extensions);
    std::string name;
    while (names >> name) {
        vbo = vbo || (name == "GL_ARB_vertex_buffer_object");
        pbo = pbo || (name == "GL_ARB_pixel_buffer_object");
    }

    return vbo && pbo;
}

Choice
choose(bool appDirHasOpenGL,
       const std::string& environment,
       bool hasSoftware,
       const std::function<bool()>& probeSystemSucceeded,
       std::string* reason)
{
    std::string env;
    for (char c : environment) {
        env += (char)std::tolower( (unsigned char)c );
    }
    if (appDirHasOpenGL) {
        *reason = "the opengl32.dll in the folder of Natron.exe";

        return Choice::eAppDir;
    }
    if (env == "software") {
        if (hasSoftware) {
            *reason = "the software OpenGL renderer of bin\\mesa (NATRON_OPENGL=software)";

            return Choice::eSoftware;
        }
        *reason = "the system's OpenGL (NATRON_OPENGL=software, but bin\\mesa has no opengl32.dll)";

        return Choice::eSystem;
    }
    if (env == "system") {
        *reason = "the system's OpenGL (NATRON_OPENGL=system)";

        return Choice::eSystem;
    }
    if (!hasSoftware) {
        *reason = "the system's OpenGL (no software renderer in bin\\mesa)";

        return Choice::eSystem;
    }
    if ( !probeSystemSucceeded || probeSystemSucceeded() ) {
        *reason = "the system's OpenGL";

        return Choice::eSystem;
    }
    *reason = "the software OpenGL renderer of bin\\mesa: the system's OpenGL can't run the viewer (no context, an OpenGL "
              "older than the viewer's, a missing extension, or a driver that crashed)";

    return Choice::eSoftware;
}

#ifdef __NATRON_WIN32__
namespace {
// The path of the system's opengl32.dll ("" if unknown)
std::wstring
systemOpenGLPath()
{
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    if ( (n == 0) || (n >= MAX_PATH) ) {
        return std::wstring();
    }

    return std::wstring(dir) + L"\\opengl32.dll";
}

bool
fileExists(const std::wstring& path)
{
    const DWORD attributes = GetFileAttributesW( path.c_str() );

    return (attributes != INVALID_FILE_ATTRIBUTES) && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

template <typename F>
F
procOf(HMODULE module,
       const char* name)
{
    // (through void (*)(), the generic function pointer type of -Wcast-function-type)
    return reinterpret_cast<F>( reinterpret_cast<void (*)()>( GetProcAddress(module, name) ) );
}

const wchar_t* const kProbeWindowClass = L"NatronOpenGLProbe";
} // anon namespace

ProbeResult
probeSystem()
{
    ProbeResult result;
    // a crash of the driver ends this process without Windows' error dialog: the parent sees its status
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    const std::wstring path = systemOpenGLPath();
    HMODULE gl = path.empty() ? nullptr : LoadLibraryW( path.c_str() );
    if (!gl) {
        return result;
    }
    typedef HGLRC (WINAPI * CreateContextF)(HDC);
    typedef BOOL (WINAPI * MakeCurrentF)(HDC, HGLRC);
    typedef BOOL (WINAPI * DeleteContextF)(HGLRC);
    typedef const unsigned char* (WINAPI * GetStringF)(unsigned int);
    const CreateContextF createContext = procOf<CreateContextF>(gl, "wglCreateContext");
    const MakeCurrentF makeCurrent = procOf<MakeCurrentF>(gl, "wglMakeCurrent");
    const DeleteContextF deleteContext = procOf<DeleteContextF>(gl, "wglDeleteContext");
    const GetStringF getString = procOf<GetStringF>(gl, "glGetString");
    if (!createContext || !makeCurrent || !deleteContext || !getString) {
        return result;
    }
    WNDCLASSW windowClass;
    ZeroMemory( &windowClass, sizeof(windowClass) );
    windowClass.style = CS_OWNDC;
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kProbeWindowClass;
    RegisterClassW(&windowClass);
    // (never shown)
    HWND window = CreateWindowExW(0, kProbeWindowClass, L"", WS_OVERLAPPEDWINDOW, 0, 0, 16, 16, nullptr, nullptr,
                                  windowClass.hInstance, nullptr);
    HDC dc = window ? GetDC(window) : nullptr;
    if (dc) {
        PIXELFORMATDESCRIPTOR format;
        ZeroMemory( &format, sizeof(format) );
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        format.cDepthBits = 24;
        format.iLayerType = PFD_MAIN_PLANE;
        const int index = ChoosePixelFormat(dc, &format);
        HGLRC context = ( index && SetPixelFormat(dc, index, &format) ) ? createContext(dc) : nullptr;
        if ( context && makeCurrent(dc, context) ) {
            result.context = true;
            const unsigned int kVersion = 0x1F02, kRenderer = 0x1F01, kExtensions = 0x1F03;
            const unsigned char* version = getString(kVersion);
            const unsigned char* renderer = getString(kRenderer);
            const unsigned char* extensions = getString(kExtensions);
            result.version = version ? (const char*)version : "";
            result.renderer = renderer ? (const char*)renderer : "";
            result.extensions = extensions ? (const char*)extensions : "";
            makeCurrent(nullptr, nullptr);
        }
        if (context) {
            deleteContext(context);
        }
        ReleaseDC(window, dc);
    }
    if (window) {
        DestroyWindow(window);
    }
    UnregisterClassW(kProbeWindowClass, windowClass.hInstance);

    return result;
}

int
probeExitStatus(const ProbeResult& result)
{
    if (!result.context) {
        return 2;
    }

    return meetsViewerRequirements(result.version, result.extensions) ? 0 : 1;
}

bool
probeSystemInChildProcess(const std::wstring& exe,
                          unsigned long timeoutMs)
{
    std::wstring commandLine = L"\"" + exe + L"\" " + kProbeArgument;
    STARTUPINFOW startup;
    ZeroMemory( &startup, sizeof(startup) );
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process;
    ZeroMemory( &process, sizeof(process) );
    if ( !CreateProcessW(exe.c_str(), &commandLine[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                         &startup, &process) ) {
        return true; // no probe: the system's, as before
    }
    CloseHandle(process.hThread);
    bool succeeded = true;
    if (WaitForSingleObject(process.hProcess, timeoutMs) == WAIT_OBJECT_0) {
        DWORD status = 0;
        succeeded = GetExitCodeProcess(process.hProcess, &status) && (status == 0);
    } else {
        // a probe that doesn't end in time (e.g. a cold start under an antivirus scan) keeps the system's OpenGL, as
        // before: only a probe that fails or crashes chooses the software renderer
        TerminateProcess(process.hProcess, 1);
    }
    CloseHandle(process.hProcess);

    return succeeded;
}

Choice
chooseAndLoad(const std::wstring& exe,
              const std::wstring& binDir,
              std::string* reason)
{
    const std::wstring appDirOpenGL = binDir + L"\\opengl32.dll";
    const std::wstring softwareOpenGL = binDir + L"\\mesa\\opengl32.dll";
    const wchar_t* environment = _wgetenv(L"NATRON_OPENGL");
    const std::function<bool()> probe = [&exe]() {
        return probeSystemInChildProcess(exe, 30000);
    };
    const Choice choice = choose(fileExists(appDirOpenGL), environment ? StrUtils::utf16_to_utf8(environment) : std::string(),
                                 fileExists(softwareOpenGL), probe, reason);
    HMODULE loaded = nullptr;
    switch (choice) {
    case Choice::eAppDir:
        // (its own DLLs, e.g. Mesa's libgallium_wgl.dll, from its folder)
        loaded = LoadLibraryExW(appDirOpenGL.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        break;
    case Choice::eSoftware:
        loaded = LoadLibraryExW(softwareOpenGL.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        break;
    case Choice::eSystem:
        break;
    }
    if ( !loaded && (choice != Choice::eSystem) ) {
        *reason += " (could not be loaded: the system's OpenGL instead)";
    }
    if (!loaded) {
        const std::wstring path = systemOpenGLPath();
        if ( !path.empty() ) {
            LoadLibraryW( path.c_str() );
        }

        return Choice::eSystem;
    }

    return choice;
}

#endif // __NATRON_WIN32__
} // namespace OpenGLStartup

NATRON_NAMESPACE_EXIT
