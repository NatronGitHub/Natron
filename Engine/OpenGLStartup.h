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

#ifndef Engine_OpenGLStartup_h
#define Engine_OpenGLStartup_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <string>

// The OpenGL version that the viewer needs (AppManagerPrivate::initGLAPISpecific()), with the extensions
// GL_ARB_vertex_buffer_object and GL_ARB_pixel_buffer_object. Don't forget to update glad.h and glad.c as well when
// updating these.
#define NATRON_OPENGL_VERSION_REQUIRED_MAJOR 2
#define NATRON_OPENGL_VERSION_REQUIRED_MINOR 0

NATRON_NAMESPACE_ENTER

/**
 * @brief Which opengl32.dll Natron.exe uses on Windows, chosen as it starts, before Qt and the plug-ins (#1081).
 *
 * Natron.exe doesn't import opengl32.dll (Global/OpenGL32Imports.cpp): it loads one before anything calls OpenGL, and
 * every later user (Qt, glad, openfx's HostSupport, the OFX plug-ins, which import it) gets that module, since Windows
 * gives an import of a DLL whose module name is already loaded the loaded one. The choice:
 * - an opengl32.dll in bin (the software renderer copied there by the user or Setup.exe's component): that one;
 * - NATRON_OPENGL=software or system: the software renderer of bin\mesa, or the system's;
 * - otherwise the system's, unless a probe, in a child process (Natron.exe --probe-opengl), finds that it can't run the
 *   viewer: no context, an OpenGL older than the viewer's (the Microsoft Basic Render Driver's 1.1 without a graphics
 *   driver, in virtual machines and on remote desktops), a missing extension, or a driver that crashes (a probe that hangs for 30 s keeps the system's); then
 *   the software renderer of bin\mesa, if there is one.
 **/
namespace OpenGLStartup {
enum class Choice
{
    eAppDir, // the opengl32.dll of bin
    eSystem, // the system's
    eSoftware, // the software renderer of bin\mesa
};

// What a probe of an opengl32.dll found
struct ProbeResult
{
    bool context = false; // whether it made a context current
    std::string version; // GL_VERSION, GL_RENDERER and GL_EXTENSIONS of that context
    std::string renderer;
    std::string extensions;
};

// Whether an OpenGL of this version (GL_VERSION) and these extensions (GL_EXTENSIONS) runs the viewer
bool meetsViewerRequirements(const std::string& version, const std::string& extensions);

/**
 * @brief The choice (see the namespace's comment): appDirHasOpenGL (an opengl32.dll in bin), environment (the value of
 * NATRON_OPENGL), hasSoftware (bin\mesa has opengl32.dll), and probeSystemSucceeded, called only if the choice depends
 * on it (whether the system's OpenGL runs the viewer). *reason: why, in English, for the log.
 **/
Choice choose(bool appDirHasOpenGL, const std::string& environment, bool hasSoftware,
              const std::function<bool()>& probeSystemSucceeded, std::string* reason);

#ifdef __NATRON_WIN32__
// The argument of Natron.exe that runs probeSystem() and exits with its result (0: the viewer can run)
constexpr const wchar_t* kProbeArgument = L"--probe-opengl";

/**
 * @brief Loads the system's opengl32.dll, makes a legacy context on a hidden window of this thread and reads it; for
 * Natron.exe --probe-opengl, whose process has no other opengl32.dll.
 **/
ProbeResult probeSystem();

// The exit status of Natron.exe --probe-opengl: 0 if probeSystem() meets the viewer's requirements, else 1 (no
// context: 2)
int probeExitStatus(const ProbeResult& result);

/**
 * @brief Runs exe --probe-opengl, without a window, and waits at most timeoutMs: whether it exited with 0 (a crash, a
 * hang, which is then ended, or another status: false).
 **/
bool probeSystemInChildProcess(const std::wstring& exe, unsigned long timeoutMs);

/**
 * @brief Chooses (choose()) and loads the opengl32.dll of Natron.exe, whose folder is binDir: returns the choice, and
 * in *reason why. Call it before anything uses OpenGL.
 **/
Choice chooseAndLoad(const std::wstring& exe, const std::wstring& binDir, std::string* reason);
#endif
} // namespace OpenGLStartup

NATRON_NAMESPACE_EXIT

#endif // Engine_OpenGLStartup_h
