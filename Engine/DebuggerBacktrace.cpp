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

#include "DebuggerBacktrace.h"

#include "Global/PythonUtils.h"

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring> // memcpy
#include <cwchar> // wcslen
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h> // WIFEXITED
#include <unistd.h> // getpid
#endif
#if defined(__linux__)
#include <sys/prctl.h> // PR_SET_PTRACER
#include <sys/syscall.h> // SYS_gettid
#elif defined(__APPLE__)
#include <pthread.h> // pthread_threadid_np
#endif

NATRON_NAMESPACE_ENTER

namespace DebuggerBacktrace {
namespace {
// Set once by install(), before the handlers, and never freed: a handler may run during the static destructors
const std::string* g_command = nullptr;
#ifdef _WIN32
char* g_commandLine = nullptr; // the writable command line of CreateProcessA, made once: print() doesn't allocate
wchar_t* g_environment = nullptr; // the environment of the command (environmentWithoutBundledPython()), or null
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;
#endif
void (*g_previousAbortHandler)(int) = SIG_DFL;
std::atomic<int> g_printed{0}; // by print()
std::atomic<bool> g_fatalPrinted{false};
std::mutex g_printMutex; // one debugger at a time: a second one can't attach while the first one is attached
// Set while this thread prints: an abort or a fault in print() (a corrupted heap) doesn't lock g_printMutex again
thread_local bool t_printing = false;

void
abortHandler(int sig)
{
    std::signal(sig, SIG_DFL); // a second abort (e.g. in the debugger's wait) terminates
    printFatal("SIGABRT (abort, a failed assert or std::terminate)");
    // the handler that was there before (e.g. Python's faulthandler); returning, abort() goes on with the default
    // action (Windows: the fast fail, exit status 0xC0000409)
    if ( (g_previousAbortHandler != SIG_DFL) && (g_previousAbortHandler != SIG_IGN) && (g_previousAbortHandler != SIG_ERR) ) {
        g_previousAbortHandler(sig);
    }
}

#ifdef _WIN32
// An unhandled exception, on any thread (the UCRT's SIGSEGV handlers are per thread): the backtraces, then the filter
// that was there before (MinGW's, which ends the process)
LONG WINAPI
unhandledExceptionFilter(EXCEPTION_POINTERS* info)
{
    char reason[64];
    std::snprintf(reason, sizeof(reason), "unhandled exception 0x%08lx",
                  (unsigned long)( (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionCode : 0 ) );
    printFatal(reason);

    return g_previousFilter ? g_previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
}
#endif

// Runs the command and waits for it; its standard handles are those of this process. Returns its exit status, or -1.
int
runCommand()
{
#ifdef _WIN32
    // CreateProcess, not std::system(): cmd.exe would strip the first and last quotes of a command that has several
    STARTUPINFOA startup;
    ZeroMemory( &startup, sizeof(startup) );
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    const HANDLE handles[] = { startup.hStdInput, startup.hStdOutput, startup.hStdError };
    for (HANDLE h : handles) {
        if ( h && (h != INVALID_HANDLE_VALUE) ) {
            SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        }
    }
    PROCESS_INFORMATION process;
    ZeroMemory( &process, sizeof(process) );
    if ( !CreateProcessA(NULL, g_commandLine, NULL, NULL, TRUE, g_environment ? CREATE_UNICODE_ENVIRONMENT : 0,
                         g_environment, NULL, &startup, &process) ) {
        std::fprintf(stderr, "DebuggerBacktrace: could not start the command (error %lu)\n", (unsigned long)GetLastError());

        return -1;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD status = (DWORD) -1;
    GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);

    return (int)status;
#else
    const int status = std::system( g_command->c_str() );

    return ( (status != -1) && WIFEXITED(status) ) ? WEXITSTATUS(status) : -1;
#endif
}

#ifdef _WIN32
// The environment block of the command: this process's, with PYTHONPATH without the directories of the bundled Python,
// if Python setup added them (setupPythonEnv()); else null (the command gets this process's environment). A debugger
// whose Python differs from the bundled one (a gdb of another MSYS2 snapshot) can't start its Python with their
// standard library ("Fatal Python error: init_sys_streams") and prints nothing. It is made once, by install(): unlike
// the shell commands of Linux and macOS, which run with the environment of the crash, the command gets the variables as
// they were at install() (print() allocates nothing).
wchar_t*
environmentWithoutBundledPython()
{
    std::string value;

    if ( !NATRON_PYTHON_NAMESPACE::pythonPathWithoutBundledPython(&value) ) {
        return nullptr;
    }
    // setupPythonEnv() set PYTHONPATH with putenv(), in the ANSI code page
    std::wstring pythonPath;
    if ( !value.empty() ) {
        const int n = MultiByteToWideChar(CP_ACP, 0, value.c_str(), -1, NULL, 0);
        if (n <= 1) {
            return nullptr; // not converted: the command inherits the environment, rather than losing PYTHONPATH
        }
        pythonPath.assign(n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, value.c_str(), -1, &pythonPath[0], n);
        pythonPath.resize(n - 1);
    }
    LPWCH environment = GetEnvironmentStringsW();
    if (!environment) {
        return nullptr;
    }
    const std::wstring block = environmentWithPythonPath(environment, pythonPath);
    FreeEnvironmentStringsW(environment);
    wchar_t* ret = new wchar_t[block.size()];
    std::memcpy( ret, block.data(), block.size() * sizeof(wchar_t) );

    return ret;
}
#else
// The shell commands that give the command PYTHONPATH without the directories of the bundled Python, if Python setup
// added them (setupPythonEnv()): with their standard library, a debugger built with another Python version can't run
// its Python (Rocky Linux 9's gdb, with Python 3.9, ends with "Fatal Python error" and prints nothing, where Natron's
// Linux packages bundle Python 3.11; Xcode's lldb, with Python 3.9, loses its Python commands)
std::string
pythonPathCommands()
{
    std::string value;

    if ( !NATRON_PYTHON_NAMESPACE::pythonPathWithoutBundledPython(&value) ) {
        return std::string();
    }
    if ( value.empty() ) {
        return "unset PYTHONPATH; ";
    }
    std::string quoted = "'";
    for (char c : value) {
        if (c == '\'') {
            quoted += "'\\''";
        } else {
            quoted += c;
        }
    }

    return "PYTHONPATH=" + quoted + "'; export PYTHONPATH; ";
}
#endif

bool
printBacktraces(const char* reason)
{
    std::lock_guard<std::mutex> lock(g_printMutex);
    t_printing = true;
    const unsigned long long tid = nativeThreadId();

    std::fflush(stdout);
    std::fprintf(stderr, "NATRON BACKTRACE BEGIN: %s, on thread %llu (0x%llx)\n", reason, tid, tid);
    std::fflush(stderr);
    const int status = runCommand();
    std::fflush(stdout);
    std::fprintf(stderr, "NATRON BACKTRACE END (exit status %d)\n", status);
    std::fflush(stderr);
    t_printing = false;

    return true;
}
} // anon namespace

std::string
expandCommand(const std::string& command,
              long long pid)
{
    std::string ret;

    for (std::size_t i = 0; i < command.size(); ++i) {
        if ( (command[i] == '%') && (i + 1 < command.size()) ) {
            if (command[i + 1] == 'p') {
                ret += std::to_string(pid);
                ++i;
                continue;
            }
            if (command[i + 1] == '%') {
                ret += '%';
                ++i;
                continue;
            }
        }
        ret += command[i];
    }

    return ret;
}

std::wstring
environmentWithPythonPath(const wchar_t* environment,
                          const std::wstring& pythonPath)
{
    // a variable's place before (< 0), at (0) or after (> 0) PYTHONPATH: its name (up to the first '=' after the
    // first character: "=C:=C:\\..." is the current directory of C:) compared with "PYTHONPATH" as CompareStringOrdinal()
    // compares them, ignoring the case, with a shorter name first
    const auto compareWithPythonPath = [](const wchar_t* variable) {
        const wchar_t kName[] = L"PYTHONPATH";
        std::size_t i = 0;
        for (; kName[i]; ++i) {
            wchar_t c = variable[i];
            if ( (i == 0) || (c != L'=') ) {
                if ( (c >= L'a') && (c <= L'z') ) {
                    c = c - L'a' + L'A';
                }
                if (c != kName[i]) {
                    return (c < kName[i]) ? -1 : 1;
                }
            } else {
                return -1; // the name ends here: a prefix of PYTHONPATH
            }
        }

        return (variable[i] == L'=') ? 0 : 1; // PYTHONPATH, or a longer name (PYTHONPATH0, PYTHONPATHS)
    };
    const std::wstring entry = pythonPath.empty() ? std::wstring() : L"PYTHONPATH=" + pythonPath;
    std::wstring block;
    bool inserted = entry.empty();

    for (const wchar_t * variable = environment; *variable; ) {
        const std::size_t length = std::wcslen(variable);
        const int order = compareWithPythonPath(variable);
        if ( !inserted && (order >= 0) ) {
            block.append( entry.c_str(), entry.size() + 1 );
            inserted = true;
        }
        if (order != 0) { // the old PYTHONPATH is left out
            block.append(variable, length + 1);
        }
        variable += length + 1;
    }
    if (!inserted) {
        block.append( entry.c_str(), entry.size() + 1 );
    }
    if ( block.empty() ) {
        block.push_back(L'\0'); // an empty block is two null characters
    }
    block.push_back(L'\0');

    return block;
}

void
install(const std::string& command)
{
    if ( command.empty() || g_command ) {
        return;
    }
#ifdef _WIN32
    const long long pid = (long long)GetCurrentProcessId();
#else
    const long long pid = (long long)getpid();
#endif
#ifdef _WIN32
    g_command = new std::string( expandCommand(command, pid) ); // never deleted (see g_command)
    g_commandLine = new char[g_command->size() + 1];
    std::memcpy( g_commandLine, g_command->c_str(), g_command->size() + 1 );
    g_environment = environmentWithoutBundledPython(); // never deleted (see g_command)
#else
    g_command = new std::string( pythonPathCommands() + expandCommand(command, pid) ); // never deleted (see g_command)
#endif
#if defined(__linux__) && defined(PR_SET_PTRACER)
    // the debugger is a child of this process: with ptrace_scope 1 (Ubuntu's default) it may not attach to its parent
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0);
#endif
    g_previousAbortHandler = std::signal(SIGABRT, abortHandler);
#ifdef _WIN32
    g_previousFilter = SetUnhandledExceptionFilter(unhandledExceptionFilter);
#endif
}

void
installFromEnvironment()
{
    const char* command = std::getenv("NATRON_BACKTRACE_COMMAND");

    if (command) {
        install(command);
    }
}

unsigned long long
nativeThreadId()
{
#if defined(_WIN32)
    return (unsigned long long)GetCurrentThreadId();
#elif defined(__linux__)
    static thread_local const unsigned long long tid = (unsigned long long)syscall(SYS_gettid); // setClipTLS() calls it often

    return tid;
#elif defined(__APPLE__)
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);

    return (unsigned long long)tid;
#else
    return (unsigned long long)std::hash<std::thread::id>()( std::this_thread::get_id() );
#endif
}

bool
print(const char* reason)
{
    // the last one is kept for printFatal()
    if ( !g_command || t_printing || (g_printed.fetch_add(1) >= kMaxBacktraces - 1) ) {
        return false;
    }

    return printBacktraces(reason);
}

bool
printFatal(const char* reason)
{
    // an abort or a crash on the thread that prints: once the debugger is attached, the backtraces it prints include
    // this one; before that, the process ends with no backtrace
    if ( !g_command || t_printing || g_fatalPrinted.exchange(true) ) {
        return false;
    }

    return printBacktraces(reason);
}
} // namespace DebuggerBacktrace

NATRON_NAMESPACE_EXIT
