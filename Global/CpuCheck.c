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

/* On x86-64, Natron's Windows builds are built for x86-64-v2 (SSE4.2, POPCNT): on an older processor, they
   would stop on an illegal instruction. Each executable compiles this file (natron_add_cpu_check in
   CMakeLists.txt), built for the x86-64 baseline and without sanitizers. On Windows, it checks the
   processor before the executable's static initializers (the first constructor priority). There is no
   start-up check elsewhere: on Linux, an executable linked on Rocky Linux 9 is marked as needing x86-64-v2
   (GNU_PROPERTY_X86_ISA_1_NEEDED, from the toolchain), and the dynamic loader (glibc 2.33 or later) refuses
   it first ("CPU ISA level is lower than required"), while builds for the baseline run on any processor;
   every Mac that runs macOS 14 has SSE4.2, and so does Rosetta. natronCpuIsSupported() exists on every
   platform, for the test. */

#include "CpuCheck.h"

#if (defined(__x86_64__) || defined(_M_X64)) && !defined(__APPLE__) && defined(__GNUC__) /* GCC and Clang */

#include <cpuid.h>
#ifdef _WIN32
#include <stdlib.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

int
natronCpuIsSupported(void)
{
    unsigned int eax, ebx, ecx, edx;

    /* <cpuid.h>, not __builtin_cpu_supports: libgcc's __cpu_model may not be initialized yet in the first
       constructor, and libgcc itself may be built for x86-64-v2. The x86-64-v2 bits of leaf 1, ECX (all of
       the level but LAHF-SAHF, in leaf 0x80000001): a virtual processor may lack some of them. */
    const unsigned int v2 = bit_SSE3 | bit_SSSE3 | bit_CMPXCHG16B | bit_SSE4_1 | bit_SSE4_2 | bit_POPCNT;

    if ( !__get_cpuid(1, &eax, &ebx, &ecx, &edx) ) {
        return 0;
    }

    return (ecx & v2) == v2;
}

#ifdef _WIN32
/* The DLLs are initialized first; this runs before the executable's other static initializers. */
__attribute__((constructor(101))) static void
natronCheckCpu(void)
{
    static const char message[] =
        "Natron needs a 64-bit x86 processor with SSE4.2 and POPCNT (x86-64-v2), which this processor "
        "lacks. Processors such as Intel Core 2, AMD Phenom II and older ones are not supported. See https://natron.readthedocs.io/en/rb-2.6/guide/getstarted-installation.html#checking-the-processor\n";

    if ( natronCpuIsSupported() ) {
        return;
    }
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0;
    BOOL ok = (err != NULL) && (err != INVALID_HANDLE_VALUE) &&
              WriteFile(err, message, (DWORD)(sizeof(message) - 1), &written, NULL);
#ifdef NATRON_CPU_CHECK_GUI
    /* Natron.exe (the GUI subsystem): always the message box, whatever its standard handles are */
    (void)ok;
    MessageBoxA(NULL, message, "Natron", MB_OK | MB_ICONERROR);
#else
    /* the console programs: stderr only, never a box that would wait on a headless render agent */
    if (!ok) {
        OutputDebugStringA(message);
    }
#endif
    _Exit(EXIT_FAILURE);
}

#endif // _WIN32

#else // !x86-64 || __APPLE__

int
natronCpuIsSupported(void)
{
    return 1;
}

#endif // x86-64 && !__APPLE__
