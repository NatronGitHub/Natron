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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Engine/MemoryInfo.h"

/*
 * Author:  David Robert Nadeau
 * Site:    http://NadeauSoftware.com/
 * License: Creative Commons Attribution 3.0 Unported License
 *          http://creativecommons.org/licenses/by/3.0/deed.en_US
 */
#include <vector>
#include <iostream>
#include <cmath>
#include <algorithm> // min, max
#include <stdexcept>
#include <sstream> // stringstream
#include <fstream> // ifstream
#include <iterator> // istreambuf_iterator

#if defined(_WIN32)
#  include <windows.h>
#  include <psapi.h>

#elif defined(__unix__) || defined(__unix) || defined(unix) || (defined(__APPLE__) && defined(__MACH__ ) )
#  include <unistd.h>
#  include <sys/resource.h>
#  if defined(__APPLE__) && defined(__MACH__)
#    include <mach/mach.h>
#    include <mach/task.h>
#    include <mach/task_info.h>
#    include <sys/sysctl.h>
#    include <sys/statvfs.h>
#    include <stdexcept>
#    include <sys/errno.h>
#  elif (defined(_AIX) || defined(__TOS__AIX__ ) ) || (defined(__sun__) || defined(__sun) || defined(sun) && (defined(__SVR4) || defined(__svr4__ )  ) )
#    include <fcntl.h>
#    include <procfs.h>
#  elif defined(__linux__) || defined(__linux) || defined(linux) || defined(__gnu_linux__) || defined(__FreeBSD__)
#    include <stdio.h>
#    include <unistd.h>
#    if defined(__FreeBSD__)
#      include <sys/sysctl.h>
#      include <sys/types.h>
#    else
#      include <sys/sysinfo.h>
#    endif
#  endif
#else
#  error "Unknown OS."
#endif

#include <QString>
#include <QLocale>
#include <QCoreApplication>
#include <QDebug>

#include "Global/GlobalDefines.h"

NATRON_NAMESPACE_ENTER

U64
getSystemTotalRAM()
{
#if defined(__FreeBSD__) || defined(__FreeBSD_kernel__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__) || defined(__APPLE__)
    // see http://source.winehq.org/git/wine.git/blob/HEAD:/dlls/kernel32/heap.c
    uint64_t total;
#ifdef __APPLE__
    unsigned int val;
#else
    unsigned long val;
#endif
    int mib[2];
    size_t size_sys;
#ifdef HW_MEMSIZE
    uint64_t val64 = 0;
#endif
    total = 0;

    mib[0] = CTL_HW;
#ifdef HW_MEMSIZE
    mib[1] = HW_MEMSIZE;
    size_sys = sizeof(val64);
    if (!sysctl(mib, 2, &val64, &size_sys, NULL, 0) && size_sys == sizeof(val64) && val64) {
        total = val64;
    }
#endif

#if defined(__MACH__)
    if (!total) {
        host_name_port_t host = mach_host_self();
        mach_msg_type_number_t count;

        host_basic_info_data_t info;
        count = HOST_BASIC_INFO_COUNT;
        if (host_info(host, HOST_BASIC_INFO, (host_info_t)&info, &count) == KERN_SUCCESS) {
            total = info.max_mem;
        }

        mach_port_deallocate(mach_task_self(), host);
    }
#endif

    if (!total) {
        mib[1] = HW_PHYSMEM;
        size_sys = sizeof(val);
        if (!sysctl(mib, 2, &val, &size_sys, NULL, 0) && size_sys == sizeof(val) && val) {
            total = val;
        }
    }
    
    return total;
    
#elif defined(_WIN32)
    ///On Windows, but not Cygwin, the new GlobalMemoryStatusEx( ) function fills a 64-bit
    ///safe MEMORYSTATUSEX struct with information about physical and virtual memory. Structure fields include:
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    GlobalMemoryStatusEx(&status);

    return status.ullTotalPhys;

#elif defined(__linux__) || defined(__linux) || defined(linux) || defined(__gnu_linux__) || defined(__FreeBSD__)


    long pages = sysconf(_SC_PHYS_PAGES);
    long page_size = sysconf(_SC_PAGE_SIZE);

    return pages * page_size;

#endif
}

U64
getSystemTotalRAM_conditionnally()
{
    if ( isApplication32Bits() ) {
        return std::min( (U64)0x100000000ULL, getSystemTotalRAM() );
    } else {
        return getSystemTotalRAM();
    }
}

// prints RAM value as KB, MB or GB
QString
printAsRAM(U64 bytes)
{
    // According to the Si standard KB is 1000 bytes, KiB is 1024
    // but on windows sizes are calculated by dividing by 1024 so we do what they do.
    const U64 kb = 1024;
    const U64 mb = 1024 * kb;
    const U64 gb = 1024 * mb;
    const U64 tb = 1024 * gb;

    if (bytes >= tb) {
        return QCoreApplication::translate("MemoryInfo", "%1 TiB").arg( QLocale().toString(qreal(bytes) / tb, 'f', 3) );
    }
    if (bytes >= gb) {
        return QCoreApplication::translate("MemoryInfo", "%1 GiB").arg( QLocale().toString(qreal(bytes) / gb, 'f', 2) );
    }
    if (bytes >= mb) {
        return QCoreApplication::translate("MemoryInfo", "%1 MiB").arg( QLocale().toString(qreal(bytes) / mb, 'f', 1) );
    }
    if (bytes >= kb) {
        return QCoreApplication::translate("MemoryInfo", "%1 KiB").arg( QLocale().toString( (uint)(bytes / kb) ) );
    }

    return QCoreApplication::translate("MemoryInfo", "%1 byte(s)").arg( QLocale().toString( (uint)bytes ) );
}

std::optional<U64>
parseMemAvailable(const std::string& procMeminfo)
{
    // lines like "MemAvailable:   12345678 kB" (the kernel's proc_meminfo_show(), in kB)
    const std::string key = "MemAvailable:";
    std::istringstream lines(procMeminfo);
    std::string line;
    while ( std::getline(lines, line) ) {
        if (line.compare(0, key.size(), key) != 0) {
            continue;
        }
        std::istringstream fields( line.substr( key.size() ) );
        U64 value = 0;
        std::string unit;
        if ( !(fields >> value) ) {
            return std::nullopt;
        }
        fields >> unit;

        return unit == "kB" ? value * 1024 : value;
    }

    return std::nullopt;
}

U64
machAvailablePages(const MachVMPageCounts& pages)
{
    // The kernel's AVAILABLE_NON_COMPRESSED_MEMORY (xnu osfmk/vm/vm_page.h): on macOS, VM_CHECK_MEMORYSTATUS stores it
    // as memorystatus_available_pages, from which vm_pressure_response() (osfmk/vm/vm_pageout.c) computes
    // kern.memorystatus_level, the "System-wide memory free percentage" of memory_pressure, and the pressure levels
    // (warning below VM_PAGE_COMPRESSOR_COMPACT_THRESHOLD). The purgeable pages are already among the active and
    // inactive ones; the free and inactive pages alone left out the active pages that the kernel compresses before
    // it reports any pressure.
    return pages.active + pages.inactive + pages.free + pages.speculative;
}

std::size_t
getAmountFreePhysicalRAM()
{
#if defined(_WIN32)
    ///On Windows, but not Cygwin, the new GlobalMemoryStatusEx( ) function fills a 64-bit
    ///safe MEMORYSTATUSEX struct with information about physical and virtual memory. Structure fields include:
    MEMORYSTATUSEX statex;
    statex.dwLength = sizeof (statex);
    GlobalMemoryStatusEx (&statex);

    return statex.ullAvailPhys;
#elif defined(__linux__) || defined(__linux) || defined(linux) || defined(__gnu_linux__)
    // MemAvailable counts the page cache that the kernel gives back to programs; sysinfo()'s freeram (MemFree)
    // doesn't, and is often low after reading many files (#2226)
    {
        std::ifstream meminfo("/proc/meminfo");
        const std::string text( (std::istreambuf_iterator<char>(meminfo)), std::istreambuf_iterator<char>() );
        if ( const std::optional<U64> available = parseMemAvailable(text) ) {
            return *available;
        }
    }
    // before Linux 3.14: the free memory and the buffers (sysinfo() has no page cache)
    struct sysinfo memInfo;
    if (sysinfo(&memInfo) != 0) {
        return 0;
    }

    return ( U64(memInfo.freeram) + memInfo.bufferram ) * memInfo.mem_unit;
#elif defined(__FreeBSD__) || defined(__FreeBSD_kernel__) || defined(__NetBSD__) || defined(__OpenBSD__) || defined(__DragonFly__) || defined(__APPLE__)
    // and http://source.winehq.org/git/wine.git/blob/HEAD:/dlls/kernel32/heap.c
    unsigned long long ullAvailPhys;
    unsigned long long ullTotalPhys = 0;
    uint64_t total;
#ifdef __APPLE__
    unsigned int val;
#else
    unsigned long val;
#endif
    int mib[2];
    size_t size_sys;
#ifdef HW_MEMSIZE
    uint64_t val64 = 0;
#endif

    total = 0;
    ullAvailPhys = 0;

    mib[0] = CTL_HW;
#ifdef HW_MEMSIZE
    mib[1] = HW_MEMSIZE;
    size_sys = sizeof(val64);
    if (!sysctl(mib, 2, &val64, &size_sys, NULL, 0) && size_sys == sizeof(val64) && val64)
        total = val64;
#endif

#if defined(__MACH__)
    // see http://opensource.apple.com/source/system_cmds/system_cmds-498.2/vm_stat.tproj/vm_stat.c
    {
        host_name_port_t host = mach_host_self();
        mach_msg_type_number_t count;

#ifdef HOST_VM_INFO64_COUNT
        vm_size_t page_size;
        vm_statistics64_data_t vm_stat;

        count = HOST_VM_INFO64_COUNT;
        if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm_stat, &count) == KERN_SUCCESS &&
            host_page_size(host, &page_size) == KERN_SUCCESS) {
            MachVMPageCounts pages;
            // vm_stat's "Pages free": host_statistics64's free_count includes the speculative pages
            pages.free = vm_stat.free_count - std::min(vm_stat.free_count, vm_stat.speculative_count);
            pages.active = vm_stat.active_count;
            pages.inactive = vm_stat.inactive_count;
            pages.speculative = vm_stat.speculative_count;
            ullAvailPhys = machAvailablePages(pages) * (unsigned long long)page_size;
        }
#endif
        if (!total) {
            host_basic_info_data_t info;
            count = HOST_BASIC_INFO_COUNT;
            if (host_info(host, HOST_BASIC_INFO, (host_info_t)&info, &count) == KERN_SUCCESS) {
                total = info.max_mem;
            }
        }

        mach_port_deallocate(mach_task_self(), host);
    }
#elif defined(__FreeBSD__) || defined(__FreeBSD_kernel__)
    // the free and inactive pages, as on macOS, and the cached pages before FreeBSD 12 (HW_USERMEM, used below if
    // these fail, is the memory not wired by the kernel, not the free memory: #2268)
    {
        const auto vmStat = [](const char* name, u_int* value) {
            size_t size = sizeof(*value);

            return sysctlbyname(name, value, &size, NULL, 0) == 0 && size == sizeof(*value);
        };
        u_int pageSize = 0;
        u_int freeCount = 0;
        u_int inactiveCount = 0;
        u_int cacheCount = 0;
        if ( vmStat("vm.stats.vm.v_page_size", &pageSize) &&
             vmStat("vm.stats.vm.v_free_count", &freeCount) &&
             vmStat("vm.stats.vm.v_inactive_count", &inactiveCount) ) {
            if ( !vmStat("vm.stats.vm.v_cache_count", &cacheCount) ) {
                cacheCount = 0;
            }
            ullAvailPhys = ( (unsigned long long)freeCount + inactiveCount + cacheCount ) * pageSize;
        }
    }
#endif

    if (!total) {
        mib[1] = HW_PHYSMEM;
        size_sys = sizeof(val);
        if (!sysctl(mib, 2, &val, &size_sys, NULL, 0) && size_sys == sizeof(val) && val)
            total = val;
    }

    if (total) {
        ullTotalPhys = total;
    }

    if (!ullAvailPhys) {
        mib[1] = HW_USERMEM;
        size_sys = sizeof(val);
        if (!sysctl(mib, 2, &val, &size_sys, NULL, 0) && size_sys == sizeof(val) && val)
            ullAvailPhys = val;
    }

    if (!ullAvailPhys) {
        ullAvailPhys = ullTotalPhys;
    }

    return ullAvailPhys;
#endif
}

NATRON_NAMESPACE_EXIT
