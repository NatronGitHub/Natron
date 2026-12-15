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

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Global/CpuCheck.h"

// Functional test of the start-up processor check (Global/CpuCheck.c,
// https://github.com/NatronGitHub/Natron/issues/2955): its CPUID decision agrees with the compiler's own
// detection of the x86-64-v2 features. A wrong answer would stop Natron on every processor, or let it crash on an
// old one. The refusal itself (Windows only: the message and the exit status on an older processor) needs
// an older or emulated processor: see the pull request.
TEST(CpuCheck,
     AgreesWithCompilerDetection)
{
#if (defined(__x86_64__) || defined(_M_X64)) && !defined(__APPLE__) && defined(__GNUC__)
    // after main() started, libgcc's (or compiler-rt's) __cpu_model is initialized
    // (CMPXCHG16B has no name in every supported compiler; every processor with SSE4.1 has it)
    const int expected = __builtin_cpu_supports("sse3") && __builtin_cpu_supports("ssse3") &&
                         __builtin_cpu_supports("sse4.1") && __builtin_cpu_supports("sse4.2") &&
                         __builtin_cpu_supports("popcnt");
#else
    const int expected = 1; // no check: macOS, ARM64
#endif
    EXPECT_EQ(expected, natronCpuIsSupported());
}
