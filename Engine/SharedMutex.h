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

#ifndef Engine_SharedMutex_h
#define Engine_SharedMutex_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#ifndef _WIN32
#include <shared_mutex>
#endif

NATRON_NAMESPACE_ENTER

/**
 * @brief A read/write lock, which std::unique_lock and std::shared_lock take (the SharedMutex requirements of the
 * standard library): std::shared_mutex, except on Windows, where it is a slim reader/writer lock (SRWLOCK) of the
 * system, which Microsoft's std::shared_mutex also uses.
 *
 * libstdc++'s std::shared_mutex on MinGW (the UCRT64 GCC builds) is winpthreads' pthread_rwlock_t, set to
 * PTHREAD_RWLOCK_INITIALIZER and initialized by its first lock. In winpthreads before mingw-w64 commit fcc67d0
 * (2026-11-23), a thread that locked it while another thread ran that initialization got EINVAL and no lock;
 * libstdc++ ignores that error, so the thread went on without the lock, and its unlock then corrupted the lock's
 * counts for good: the thread storage maps were read while they were changed, and a thread lost its storage (#2124).
 * libstdc++ also never destroys such a lock: every one that was used leaks its memory and its handles (events and
 * semaphores). (libc++ on MinGW, the CLANGARM64 builds, uses the Win32 thread API: a mutex and two condition
 * variables, not winpthreads.) An SRWLOCK needs no initialization or destruction.
 *
 * Like std::shared_mutex, it must not be locked recursively, and a reader must not wait for another reader while it
 * holds the lock.
 **/
#ifdef _WIN32
class SharedMutex
{
public:
    SharedMutex() noexcept;
    ~SharedMutex() = default; // an SRWLOCK is not destroyed

    SharedMutex(const SharedMutex&) = delete;
    SharedMutex& operator=(const SharedMutex&) = delete;

    void lock() noexcept;
    bool try_lock() noexcept;
    void unlock() noexcept;

    void lock_shared() noexcept;
    bool try_lock_shared() noexcept;
    void unlock_shared() noexcept;

private:
    // the SRWLOCK (a pointer-sized struct, see SharedMutex.cpp), not declared here: <windows.h> defines macros that
    // break other code (min, max, near)
    alignas(void*) unsigned char _srwLock[sizeof(void*)];
};
#else
using SharedMutex = std::shared_mutex;
#endif

NATRON_NAMESPACE_EXIT

#endif // Engine_SharedMutex_h
