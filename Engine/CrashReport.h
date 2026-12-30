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

#ifndef Engine_CrashReport_h
#define Engine_CrashReport_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <string>

NATRON_NAMESPACE_ENTER

/**
 * @brief What a crash of Natron's GUI says on Windows, where a GUI program that crashes just disappears: a GUI started
 * without a console has no output, and only the Event Viewer records the crash. An unhandled exception (a crash, on any
 * thread, e.g. in a graphics driver as Natron starts) writes a short report to a file and shows a message box that
 * names that file and the module of the crash, and says how to use the software OpenGL renderer that comes with Natron.
 *
 * The report has the version of Natron, the exception code, the path of the module where it happened and the offset
 * in it, and the path of Natron.exe, nothing else; those paths may contain the user's name (C:\Users\<name>\...).
 * The message box runs on a thread that the filter starts, not on the crashed thread; if that thread doesn't start within
 * a few seconds (a crash under the loader lock, e.g. in a DllMain), there is no message. A message box that starts and
 * then blocks on a lock that the crashed thread holds (e.g. the heap's) keeps the process until the message's bound
 * (10 minutes) is over: there is no cheap way to tell that case.
 **/
namespace CrashReport {
/**
 * @brief The text of the report, in buffer (null-terminated, cut to size): the version of Natron, the exception code,
 * the module (its UTF-8 path, or "unknown") and the offset of the crash in it, and the UTF-8 path of the program.
 * Allocates nothing (it runs in the exception filter). Returns the length of the text.
 **/
std::size_t formatReport(char* buffer, std::size_t size, unsigned long code, const char* modulePath,
                         unsigned long long offset, const char* programPath);

/**
 * @brief Windows: installs the exception filter, before the one that was there before (which it then calls), and
 * creates reportDir (a UTF-8 path). A crash writes the report to reportDir/crash-<process id>.txt and, if showMessage,
 * shows a message box with the report's path, the module and advice (UTF-8, e.g. the software OpenGL renderer's
 * steps). A second call does nothing. Elsewhere: does nothing. Returns whether it installed the filter.
 **/
bool install(const std::string& reportDir, const std::string& advice, bool showMessage);

// The path that install() gave the report, in UTF-8 ("" before install(), and outside Windows)
std::string reportPath();
} // namespace CrashReport

NATRON_NAMESPACE_EXIT

#endif // Engine_CrashReport_h
