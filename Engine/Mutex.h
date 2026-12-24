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

#ifndef Engine_Mutex_h
#define Engine_Mutex_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <mutex>

NATRON_NAMESPACE_ENTER

/**
 * @brief std::recursive_mutex, which releases what winpthreads allocated for it when it is destroyed.
 *
 * Use it, rather than std::recursive_mutex, for the recursive mutexes of objects that are created and destroyed often
 * (knobs and curves, which hold all of Natron's): it locks with std::lock_guard<std::recursive_mutex> and
 * std::unique_lock<std::recursive_mutex>.
 *
 * libstdc++ with POSIX threads initializes a std::recursive_mutex statically, when the thread library has a static
 * initializer for it (__GTHREAD_RECURSIVE_MUTEX_INIT: PTHREAD_RECURSIVE_MUTEX_INITIALIZER or its _NP form), and then
 * defaults its destructor: pthread_mutex_destroy() is never called (GCC bugs 71684 and 107857). On MinGW (the UCRT64
 * builds), winpthreads allocates such a mutex on the heap at its first lock, and gives it an event handle at its first
 * lock since its 2026-09 mutex rewrite (mingw-w64 commit 3275fe8de1), before that only the first time a thread had to
 * wait for it: every std::recursive_mutex that was locked leaks its heap block when it is destroyed, and its handle
 * once it has one (#3116). RecursiveMutex destroys the native mutex, as libstdc++ does when it doesn't initialize it
 * statically; on glibc, that frees nothing. With libc++ (macOS, the CLANGARM64 builds), whose destructor destroys the
 * native mutex, it is the std one.
 *
 * std::mutex needs nothing of the kind: libstdc++ for MinGW-w64 defines _GTHREAD_USE_MUTEX_INIT_FUNC
 * (config/os/mingw32-w64/os_defines.h, libstdc++/59807), so it initializes a std::mutex with pthread_mutex_init()
 * and destroys it in its destructor (Mutex.DestroyedMutexesKeepNoHandles checks it).
 **/
#if defined(__GLIBCXX__) && defined(__GTHREAD_RECURSIVE_MUTEX_INIT)
class RecursiveMutex
    : public std::recursive_mutex
{
public:
    RecursiveMutex() = default;
    ~RecursiveMutex()
    {
        __gthread_recursive_mutex_destroy( native_handle() );
    }
};
#else
using RecursiveMutex = std::recursive_mutex;
#endif

NATRON_NAMESPACE_EXIT

#endif // Engine_Mutex_h
