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

// A DLL whose DllMain, as it loads (so with the loader lock held), reports a crash to the process's unhandled-exception
// filter and ends the process with the exception code: as a crash in a plug-in's or a driver's DllMain would, but the
// same on Windows and under Wine (whose loader catches the exceptions of a DllMain). CrashReport_Test.cpp loads it, to
// check that the crash report's filter doesn't wait for a message thread that can't start then.

#include <windows.h>

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved);

extern "C" BOOL WINAPI
DllMain(HINSTANCE instance,
        DWORD reason,
        LPVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH) {
        const LPTOP_LEVEL_EXCEPTION_FILTER filter = SetUnhandledExceptionFilter(nullptr);
        EXCEPTION_RECORD record;
        ZeroMemory( &record, sizeof(record) );
        record.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
        // (an address in this DLL, the module of the report)
        record.ExceptionAddress = reinterpret_cast<PVOID>(instance);
        CONTEXT context;
        ZeroMemory( &context, sizeof(context) );
        EXCEPTION_POINTERS info = { &record, &context };
        if (filter) {
            filter(&info);
        }
        TerminateProcess(GetCurrentProcess(), EXCEPTION_ACCESS_VIOLATION);
    }

    return TRUE;
}
