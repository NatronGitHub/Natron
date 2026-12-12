/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#ifndef Engine_MemoryInfo_h
#define Engine_MemoryInfo_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef> // std::size_t
#include <optional>
#include <string>

#include <QString>

#include "Global/GlobalDefines.h"

NATRON_NAMESPACE_ENTER

// Memory utility functions ( info about RAM etc...)

U64 getSystemTotalRAM();

inline bool isApplication32Bits()
{
    return sizeof(void*) == 4;
}

U64 getSystemTotalRAM_conditionnally();

// prints RAM value as KB, MB or GB
QString printAsRAM(U64 bytes);

// the physical memory that is free or that the system can reclaim for programs, in bytes: it includes the file cache
// (Linux: MemAvailable, macOS: what memory_pressure reports as free, see machAvailablePages(), Windows: the standby
// list)
std::size_t getAmountFreePhysicalRAM();

// page counts of the macOS kernel, as vm_stat prints them: free is host_statistics64(HOST_VM_INFO64)'s free_count
// minus its speculative_count, which free_count includes
struct MachVMPageCounts
{
    U64 free = 0;
    U64 active = 0;
    U64 inactive = 0;
    U64 speculative = 0;
};

// the pages that the macOS kernel counts as available (neither wired nor compressed): kern.memorystatus_level, the
// free percentage of memory_pressure, is 100 times this over the RAM pages
U64 machAvailablePages(const MachVMPageCounts& pages);

// the memory that the kernel can give to programs without swapping, in bytes, read from the text of Linux's
// /proc/meminfo (its MemAvailable line, Linux 3.14+), or none if the text doesn't have it
std::optional<U64> parseMemAvailable(const std::string& procMeminfo);

NATRON_NAMESPACE_EXIT

#endif // ifndef Engine_MemoryInfo_h
