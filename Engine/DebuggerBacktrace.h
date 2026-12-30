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

#ifndef Engine_DebuggerBacktrace_h
#define Engine_DebuggerBacktrace_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

NATRON_NAMESPACE_ENTER

/**
 * @brief The backtraces of all the threads of this process, printed by a debugger that the process starts itself, for
 * the tests: on Windows, an abort (a failed assert()) ends in a fast fail that a debugger running the process doesn't
 * see, and the release builds have no other way to say where a thread was.
 *
 * The environment variable NATRON_BACKTRACE_COMMAND gives the command, in which "%p" is the process id ("%%" is "%"),
 * e.g. gdb -p %p -batch -ex "thread apply all bt" (run_render_soak_test.py sets it). Unset: nothing is done.
 *
 * For test runs only: the handlers are not async-signal-safe (they take a mutex, write with stdio and start a process).
 * An abort runs its SIGABRT handler on the aborting thread, outside any signal context, so this works unless the abort
 * interrupted one of those functions (e.g. under a stdio or loader lock), where it may hang; the soak test's watchdog
 * then ends the run. On Linux, install() lets any process of the user trace this one (PR_SET_PTRACER_ANY), for the
 * debugger that it starts.
 **/
namespace DebuggerBacktrace {
// At most this many backtraces per process, the last one kept for the abort or the crash (one check that fails at each
// frame would print one per frame)
constexpr int kMaxBacktraces = 3;

// The command with every "%p" replaced by pid, and every "%%" by "%"
std::string expandCommand(const std::string& command, long long pid);

/**
 * @brief Remembers the command, with the id of this process: print() and printFatal() run it. A SIGABRT (abort(), a
 * failed assert(), std::terminate()) prints the backtraces first, then goes on to the handler that was there before
 * (the default: the process aborts as before). On Windows, an unhandled exception (a crash, on any thread) prints them
 * too, before the exception filter that was there before. Linux's SIGSEGV handler (AppManager.cpp) calls printFatal().
 * The command is UTF-8. An empty command does nothing; a second call does nothing. The command runs with PYTHONPATH
 * without the directories of the bundled Python (setupPythonEnv(), called before install()): the debugger may have a
 * Python of its own. On Windows, it gets the other environment variables as they were at install().
 **/
void install(const std::string& command);

/**
 * @brief The environment block environment (variables "NAME=value", each ended by a null character, and the block by
 * another one, as GetEnvironmentStringsW() gives it), with PYTHONPATH=pythonPath instead of the PYTHONPATH it has (the
 * name compared without case), or without PYTHONPATH if pythonPath is empty. The other variables stay in their order;
 * a new PYTHONPATH goes where CreateProcess() wants it in a block sorted by name. (install() uses it on Windows.)
 **/
std::wstring environmentWithPythonPath(const wchar_t* environment, const std::wstring& pythonPath);

// install() with NATRON_BACKTRACE_COMMAND, if it is set
void installFromEnvironment();

// The id of the calling thread that the debuggers show (Windows: the thread id; Linux: the LWP; macOS: the thread id of
// lldb)
unsigned long long nativeThreadId();

/**
 * @brief Prints a line that starts with "NATRON BACKTRACE BEGIN" and has reason and the id of this thread, runs the
 * command, and prints a line that starts with "NATRON BACKTRACE END" and the exit status of the command, on stderr. The
 * process waits for the command. Returns false (and prints nothing) if no command is installed or kMaxBacktraces - 1
 * were printed by print(), or if this thread is printing (an abort or a crash in print() doesn't wait for itself).
 **/
bool print(const char* reason);

// print(), for an abort or a crash: once per process, even after kMaxBacktraces - 1 calls of print(); like print(),
// it prints nothing on a thread that is already printing
bool printFatal(const char* reason);
} // namespace DebuggerBacktrace

NATRON_NAMESPACE_EXIT

#endif // Engine_DebuggerBacktrace_h
