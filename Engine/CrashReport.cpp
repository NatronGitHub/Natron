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

    return ( (std::size_t)n < size ) ? (std::size_t)n : size - 1;
}

#ifdef _WIN32
namespace {
// Made by install(), never freed: the filter may run during the static destructors
std::atomic<bool> g_installed(false);
std::wstring* g_reportPath = nullptr;
std::wstring* g_messageAdvice = nullptr; // the advice, after the module, in the message box
bool g_showMessage = false;
LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;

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
                             (LPCWSTR)address, &module) || !module ) {
        return;
    }
    const DWORD n = GetModuleFileNameW(module, path, size);
    if ( (n == 0) || (n >= size) ) {
        path[0] = L'\0';

        return;
    }
    *base = (unsigned long long)(std::uintptr_t)module;
}

// (No allocation and no C++ library call that may allocate: the heap may be what failed. A stack overflow runs this
// on the guard page's remaining stack, hence the static buffers; one crash at a time, see g_writing.)
std::atomic<bool> g_writing(false);
wchar_t g_modulePath[MAX_PATH];
wchar_t g_programPath[MAX_PATH];
char g_moduleUtf8[3 * MAX_PATH];
char g_programUtf8[3 * MAX_PATH];
char g_report[8 * MAX_PATH];
wchar_t g_message[16 * MAX_PATH];

LONG WINAPI
unhandledExceptionFilter(EXCEPTION_POINTERS* info)
{
    if ( !g_writing.exchange(true) ) {
        const EXCEPTION_RECORD* record = (info && info->ExceptionRecord) ? info->ExceptionRecord : nullptr;
        const unsigned long code = record ? (unsigned long)record->ExceptionCode : 0;
        unsigned long long base = 0;
        moduleOf(record ? record->ExceptionAddress : nullptr, g_modulePath, MAX_PATH, &base);
        const unsigned long long offset = (record && base) ? (unsigned long long)(std::uintptr_t)record->ExceptionAddress - base : 0;
        const DWORD n = GetModuleFileNameW(nullptr, g_programPath, MAX_PATH);
        if ( (n == 0) || (n >= MAX_PATH) ) {
            g_programPath[0] = L'\0';
        }
        if ( !WideCharToMultiByte(CP_UTF8, 0, g_modulePath, -1, g_moduleUtf8, sizeof(g_moduleUtf8), nullptr, nullptr) ) {
            g_moduleUtf8[0] = '\0';
        }
        if ( !WideCharToMultiByte(CP_UTF8, 0, g_programPath, -1, g_programUtf8, sizeof(g_programUtf8), nullptr, nullptr) ) {
            g_programUtf8[0] = '\0';
        }
        const std::size_t length = formatReport(g_report, sizeof(g_report), code, g_moduleUtf8, offset, g_programUtf8);
        bool written = false;
        HANDLE file = CreateFileW(g_reportPath->c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            DWORD done = 0;
            written = WriteFile(file, g_report, (DWORD)length, &done, nullptr) && (done == length);
            CloseHandle(file);
        }
        // (and to the console, if Natron has one: WriteFile, not stdio, whose lock the crashed thread may hold)
        HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
        if ( err && (err != INVALID_HANDLE_VALUE) ) {
            DWORD done = 0;
            WriteFile(err, g_report, (DWORD)length, &done, nullptr);
        }
        if (g_showMessage) {
            _snwprintf(g_message, sizeof(g_message) / sizeof(wchar_t) - 1,
                       L"%ls stopped on an unhandled exception (0x%08lx) in\n%ls\n\n%ls%ls%ls\n\n%ls",
                       L"" NATRON_APPLICATION_NAME, code, g_modulePath[0] ? g_modulePath : L"an unknown module",
                       written ? L"A report was written to\n" : L"",
                       written ? g_reportPath->c_str() : L"",
                       written ? L"" : L"No report could be written.",
                       g_messageAdvice->c_str() );
            g_message[sizeof(g_message) / sizeof(wchar_t) - 1] = L'\0';
            MessageBoxW(nullptr, g_message, L"" NATRON_APPLICATION_NAME, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TASKMODAL);
        }
    }

    return g_previousFilter ? g_previousFilter(info) : EXCEPTION_CONTINUE_SEARCH;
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
    g_reportPath = new std::wstring( dir + L"\\crash-" + std::to_wstring( (unsigned long)GetCurrentProcessId() ) + L".txt" );
    g_messageAdvice = new std::wstring( StrUtils::utf8_to_utf16(advice) );
    g_showMessage = showMessage;
    g_previousFilter = SetUnhandledExceptionFilter(unhandledExceptionFilter);

    return true;
}

std::string
reportPath()
{
    return g_reportPath ? StrUtils::utf16_to_utf8(*g_reportPath) : std::string();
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
