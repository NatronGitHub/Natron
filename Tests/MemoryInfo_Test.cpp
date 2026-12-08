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

#ifdef __linux__
#include <fstream>
#include <iterator>
#endif
#include <string>

#include <gtest/gtest.h>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

#include "Engine/MemoryInfo.h"

NATRON_NAMESPACE_USING

// The free RAM on Linux is MemAvailable, which counts the page cache that the kernel gives back to programs, not
// MemFree, which doesn't: with MemFree the image cache evicted its images whenever the system had read many files
// (https://github.com/NatronGitHub/Natron/issues/2226).
TEST(MemoryInfo, ParseMemAvailableReadsMemAvailableNotMemFree)
{
    // a Linux 6.x /proc/meminfo (shortened) after reading many files: little free memory, much page cache
    const std::string meminfo =
        "MemTotal:       16303428 kB\n"
        "MemFree:          524288 kB\n"
        "MemAvailable:   12582912 kB\n"
        "Buffers:          262144 kB\n"
        "Cached:         11534336 kB\n"
        "SwapCached:            0 kB\n";
    const std::optional<U64> available = parseMemAvailable(meminfo);

    ASSERT_TRUE( available.has_value() );
    EXPECT_EQ(12582912ULL * 1024, *available);
}

// Linux before 3.14 has no MemAvailable: getAmountFreePhysicalRAM() then falls back to sysinfo()
TEST(MemoryInfo, ParseMemAvailableWithoutMemAvailable)
{
    const std::string meminfo =
        "MemTotal:        2048000 kB\n"
        "MemFree:          512000 kB\n"
        "Buffers:           64000 kB\n"
        "Cached:           768000 kB\n";

    EXPECT_FALSE( parseMemAvailable(meminfo).has_value() );
    EXPECT_FALSE( parseMemAvailable( std::string() ).has_value() );
}

#ifdef __linux__
// On Linux, the free RAM is the MemAvailable of /proc/meminfo (read twice, microseconds apart: a wide tolerance), in
// bytes, and no more than the RAM. With MemFree, it is far below MemAvailable on a machine that has read many files.
TEST(MemoryInfo, FreePhysicalRAMIsMemAvailableOnLinux)
{
    std::ifstream meminfo("/proc/meminfo");
    const std::string text( (std::istreambuf_iterator<char>(meminfo)), std::istreambuf_iterator<char>() );
    const std::optional<U64> available = parseMemAvailable(text);
    if (!available) {
        GTEST_SKIP() << "/proc/meminfo has no MemAvailable (Linux before 3.14)";
    }
    const U64 freeRAM = getAmountFreePhysicalRAM();

    EXPECT_LE( freeRAM, getSystemTotalRAM() );
    EXPECT_NEAR( double(freeRAM), double(*available), 0.25 * double(*available) );
}
#endif

// #2595: on macOS, the free RAM is what the kernel counts as available, as memory_pressure reports it: the free and
// inactive pages alone made the cache evict its images on a 48 GiB Mac that reported 26 % free while memory_pressure
// reported 51 % and kern.memorystatus_level no pressure. The counts are those that vm_stat printed on that Mac (16 KiB
// pages; its "Pages free" leaves out the speculative pages), when memory_pressure printed "System-wide memory free
// percentage: 46%".
TEST(MemoryInfo, MachAvailablePagesIsTheKernelsAvailableMemory)
{
    MachVMPageCounts pages;
    pages.free = 4045;
    pages.active = 711729;
    pages.inactive = 706069;
    pages.speculative = 3607;
    const U64 totalPages = 3145728; // 48 GiB

    const U64 available = machAvailablePages(pages);

    EXPECT_EQ(4045ULL + 711729 + 706069 + 3607, available);
    // the kernel's memorystatus_level: available * 100 / total pages, rounded down
    EXPECT_EQ( 45ULL, available * 100 / totalPages );
    // the free and inactive pages, the measure before: 22 %
    EXPECT_EQ( 22ULL, (pages.free + pages.inactive) * 100 / totalPages );
}

#if defined(__APPLE__)
// The free RAM agrees with kern.memorystatus_level (read microseconds apart, and the kernel updates the level only when
// its page counts change: a tolerance of 10 % of the RAM)
TEST(MemoryInfo, FreePhysicalRAMIsMemorystatusLevelOnMacOS)
{
    int level = -1;
    std::size_t size = sizeof(level);
    ASSERT_EQ( 0, sysctlbyname("kern.memorystatus_level", &level, &size, NULL, 0) );
    const double total = double( getSystemTotalRAM() );
    const double freePercent = 100. * double( getAmountFreePhysicalRAM() ) / total;

    EXPECT_NEAR(double(level), freePercent, 10.);
}
#endif
