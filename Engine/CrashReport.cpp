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

#include "CrashReport.h"

#include <cstdio>

#ifdef _WIN32
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <windows.h>

#include "Global/StrUtils.h"
#endif

NATRON_NAMESPACE_ENTER

namespace CrashReport {
std::size_t
formatReport(char* buffer,
             std::size_t size,
             unsigned long code,
             const char* modulePath,
             unsigned long long offset,
             const char* programPath)
{
    if ( !buffer || (size == 0) ) {
        return 0;
    }
    const int n = std::snprintf(buffer, size,
                                NATRON_APPLICATION_NAME " " NATRON_VERSION_STRING " stopped on an unhandled exception.\r\n"
                                "Exception code: 0x%08lx\r\n"
                                "Module: %s\r\n"
                                "Offset in the module: 0x%llx\r\n"
                                "Program: %s\r\n",
                                code, (modulePath && *modulePath) ? modulePath : "unknown", offset,
                                (programPath && *programPath) ? programPath : "unknown");
    if (n < 0) {
        buffer[0] = '\0';

        return 0;
    }

    const std::size_t length = static_cast<std::size_t>(n);

    return (length < size) ? length : size - 1;
}

#ifdef _WIN32
namespace {
// The longest path that Windows' long paths allow (the manifest enables them), in UTF-16 code units
constexpr DWORD kPathSize = 32768;
constexpr std::size_t kAdviceSize = 4096;

// Set by install() before it installs the filter, and never freed: the filter may run during the static destructors.
// (No allocation in the filter: the heap may be what failed. A stack overflow runs it on the little stack that the
// guard page leaves, hence the static buffers; one crash at a time, see g_crashedThread.)
std::atomic<bool> g_installed(false);
wchar_t g_reportPath[kPathSize];
wchar_t g_messageAdvice[kAdviceSize]; // the advice, after the module, in the message box
bool g_showMessage = false;
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;

// The thread of the first crash (0: none yet); a crash on another thread waits for its report and message (g_done)
std::atomic<DWORD> g_crashedThread(0);
std::atomic<DWORD> g_messageThread(0); // the thread of the message box (0: none)
HANDLE g_messageStarted = nullptr; // set by the message's thread as it starts (events made by install())
HANDLE g_done = nullptr; // set when the first crash's report and message are done
// How long the filter waits for the message's thread to start: a crash under the loader lock (e.g. in a DllMain, as a
// plug-in or a driver loads) keeps a new thread from starting at all, and the filter then chains without a message
constexpr DWORD kMessageStartMs = 5000;
// How long it waits for the user to close the message
constexpr DWORD kMessageMs = 600000;
wchar_t g_modulePath[kPathSize];
wchar_t g_programPath[kPathSize];
char g_moduleUtf8[3 * kPathSize];
char g_programUtf8[3 * kPathSize];
char g_report[7 * kPathSize];
wchar_t g_message[2 * kPathSize + kAdviceSize + 512];

// The module that contains address, in path (UTF-16, null-terminated, empty if none), and its base address
void
moduleOf(const void* address,
         wchar_t* path,
         DWORD size,
         unsigned long long* base)
{
    path[0] = L'\0';
    *base = 0;
    HMODULE module = nullptr;
    if ( !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             static_cast<LPCWSTR>(address), &module) || !module ) {
        return;
    }
    const DWORD n = GetModuleFileNameW(module, path, size);
    if ( (n == 0) || (n >= size) ) {
        path[0] = L'\0';

        return;
    }
    *base = static_cast<unsigned long long>( reinterpret_cast<std::uintptr_t>(module) );
}

// The message box, on a thread of its own: MessageBoxW runs a message loop, which on the crashed thread would
// dispatch that thread's messages (Qt's, if it is the GUI thread) on the state that just crashed, and would need more
// stack than a stack overflow leaves
DWORD WINAPI
showMessage(LPVOID /*unused*/)
{
    SetEvent(g_messageStarted);
    MessageBoxW(nullptr, g_message, L"" NATRON_APPLICATION_NAME, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);

    return 0;
}

LONG WINAPI
unhandledExceptionFilter(EXCEPTION_POINTERS* info)
{
    DWORD first = 0;
    const DWORD self = GetCurrentThreadId();
    if ( !g_crashedThread.compare_exchange_strong(first, self) ) {
        // a crash while the first one is reported: on another thread (e.g. a render thread meeting the same driver
        // bug), wait for that report and its message, as the process ends after them; on the same thread (a crash in
        // the filter), or on the message's thread (a crash in MessageBoxW, which the first crash's thread waits for),
        // chain at once
        if ( (first != self) && ( self != g_messageThread.load() ) && g_done ) {
            WaitForSingleObject(g_done, kMessageStartMs + kMessageMs);
        }
    } else {
        const EXCEPTION_RECORD* record = (info && info->ExceptionRecord) ? info->ExceptionRecord : nullptr;
        const unsigned long code = record ? static_cast<unsigned long>(record->ExceptionCode) : 0;
        unsigned long long base = 0;
        moduleOf(record ? record->ExceptionAddress : nullptr, g_modulePath, kPathSize, &base);
        const unsigned long long address = record ? static_cast<unsigned long long>( reinterpret_cast<std::uintptr_t>(record->ExceptionAddress) ) : 0;
        const unsigned long long offset = (record && base) ? address - base : 0;
        const DWORD n = GetModuleFileNameW(nullptr, g_programPath, kPathSize);
        if ( (n == 0) || (n >= kPathSize) ) {
            g_programPath[0] = L'\0';
        }
        if ( !WideCharToMultiByte(CP_UTF8, 0, g_modulePath, -1, g_moduleUtf8, sizeof(g_moduleUtf8), nullptr, nullptr) ) {
            g_moduleUtf8[0] = '\0';
        }
        if ( !WideCharToMultiByte(CP_UTF8, 0, g_programPath, -1, g_programUtf8, sizeof(g_programUtf8), nullptr, nullptr) ) {
            g_programUtf8[0] = '\0';
        }
        const DWORD length = static_cast<DWORD>( formatReport(g_report, sizeof(g_report), code, g_moduleUtf8, offset, g_programUtf8) );
        // the report first, then the message
        bool written = false;
        HANDLE file = CreateFileW(g_reportPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            DWORD done = 0;
            written = WriteFile(file, g_report, length, &done, nullptr) && (done == length);
            CloseHandle(file);
        }
        // (and to the console, if Natron has one: WriteFile, not stdio, whose lock the crashed thread may hold)
        HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
        if ( err && (err != INVALID_HANDLE_VALUE) ) {
            DWORD done = 0;
            WriteFile(err, g_report, length, &done, nullptr);
        }
        if (g_showMessage) {
            const std::size_t size = sizeof(g_message) / sizeof(wchar_t);
            _snwprintf(g_message, size - 1,
                       L"%ls stopped on an unhandled exception (0x%08lx) in\n%ls\n\n%ls%ls%ls\n\n%ls",
                       L"" NATRON_APPLICATION_NAME, code, g_modulePath[0] ? g_modulePath : L"an unknown module",
                       written ? L"A report was written to\n" : L"",
                       written ? g_reportPath : L"",
                       written ? L"" : L"No report could be written.",
                       g_messageAdvice);
            g_message[size - 1] = L'\0';
            // (until the user closes it, at most kMessageMs; a thread that can't start or be made: no message)
            DWORD id = 0;
            HANDLE thread = CreateThread(nullptr, 0, showMessage, nullptr, CREATE_SUSPENDED, &id);
            if (thread) {
                g_messageThread.store(id);
                ResumeThread(thread);
                if (WaitForSingleObject(g_messageStarted, kMessageStartMs) == WAIT_OBJECT_0) {
                    WaitForSingleObject(thread, kMessageMs);
                }
                CloseHandle(thread);
            }
        }
        if (g_done) {
            SetEvent(g_done);
        }
    }

    return g_previousFilter ? g_previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
}

// to (null-terminated, of size elements) from the UTF-8 text, cut to size; whether it fit
bool
copyTo(wchar_t* to,
       std::size_t size,
       const std::wstring& from)
{
    const std::size_t n = (from.size() < size) ? from.size() : size - 1;
    from.copy(to, n);
    to[n] = L'\0';

    return n == from.size();
}
} // anon namespace

bool
install(const std::string& reportDir,
        const std::string& advice,
        bool showMessage)
{
    if ( g_installed.exchange(true) ) {
        return false;
    }
    std::wstring dir = StrUtils::utf8_to_utf16(reportDir);
    for (wchar_t& c : dir) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    // (each folder of the path, as CreateDirectoryW makes one at a time; the existing ones fail, which is fine)
    for (std::size_t i = 1; i <= dir.size(); ++i) {
        if ( (i == dir.size()) || (dir[i] == L'\\') ) {
            CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
        }
    }
    if ( !copyTo(g_reportPath, kPathSize, dir + L"\\crash-" + std::to_wstring( static_cast<unsigned long>( GetCurrentProcessId() ) ) + L".txt") ) {
        g_reportPath[0] = L'\0'; // (a cut path would be another file: no report)
    }
    copyTo(g_messageAdvice, kAdviceSize, StrUtils::utf8_to_utf16(advice) );
    g_showMessage = showMessage;
    g_messageStarted = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_previousFilter = SetUnhandledExceptionFilter(unhandledExceptionFilter);

    return true;
}

std::string
reportPath()
{
    return StrUtils::utf16_to_utf8(g_reportPath);
}

#else // !_WIN32

bool
install(const std::string& /*reportDir*/,
        const std::string& /*advice*/,
        bool /*showMessage*/)
{
    return false;
}

std::string
reportPath()
{
    return std::string();
}

#endif // _WIN32
} // namespace CrashReport

NATRON_NAMESPACE_EXIT
