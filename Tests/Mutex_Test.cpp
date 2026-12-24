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

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

#include <gtest/gtest.h>

#ifdef _WIN32
#include <windows.h> // (NOMINMAX: the top-level CMakeLists.txt)
#endif

#include "Engine/Mutex.h"

NATRON_NAMESPACE_USING

// The recursive mutexes of the objects that are created and destroyed often (Engine/Mutex.h, #3116).
//
// RecursiveMutexIsAStdRecursiveMutex is a functional test: RecursiveMutex locks as std::recursive_mutex does.
// DestroyedMutexesKeepNoHandles (Windows only) is the regression test: libstdc++ on MinGW never destroys a
// std::recursive_mutex, so each one keeps the heap block and the event handle that winpthreads gave it (the handle at
// its first lock since winpthreads' 2026-09 mutex rewrite, mingw-w64 commit 3275fe8de1, before that at its first
// contended lock: each mutex is locked once while another thread waits for it, so that it gets its handle with both).
// It checks that std::recursive_mutex keeps them, so that it shows that it measures the leak, and that std::mutex,
// which libstdc++ destroys there, keeps none.

// RecursiveMutex locks with the std lock types, can be locked again by its owner, and not by another thread
TEST(Mutex, RecursiveMutexIsAStdRecursiveMutex)
{
    RecursiveMutex recursive;
    {
        std::lock_guard<std::recursive_mutex> k1(recursive);
        std::unique_lock<std::recursive_mutex> k2(recursive);
        std::thread tryer([&]() {
            const bool locked = recursive.try_lock();
            EXPECT_FALSE(locked);
            if (locked) {
                recursive.unlock(); // released, so that a failure stays a failure and not a deadlock
            }
        });
        tryer.join();
    }
    EXPECT_TRUE( recursive.try_lock() );
    recursive.unlock();
}

#ifdef _WIN32
namespace {
constexpr long kMutexes = 200;

// The handles that kMutexes mutexes of type M keep once they are destroyed, each one locked by this thread while
// another thread waits in lock() (older winpthreads create the event of a mutex only for a wait)
template <typename M>
long
handlesKeptByDestroyedMutexes()
{
    DWORD before = 0;
    EXPECT_TRUE( GetProcessHandleCount(GetCurrentProcess(), &before) );
    for (long i = 0; i < kMutexes; ++i) {
        M mutex;
        mutex.lock();
        std::atomic<bool> started{false};
        std::thread waiter([&]() {
            started = true;
            mutex.lock();
            mutex.unlock();
        });
        while (!started) {
            std::this_thread::yield();
        }
        // let the waiter get into lock(): a 1 ms busy wait (sleep_for() would last a timer tick, 15.6 ms on Windows)
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
        while (std::chrono::steady_clock::now() < end) {
            std::this_thread::yield();
        }
        mutex.unlock();
        waiter.join(); // (its thread handle is closed)
    }
    DWORD after = 0;
    EXPECT_TRUE( GetProcessHandleCount(GetCurrentProcess(), &after) );

    return static_cast<long>(after) - static_cast<long>(before);
}
} // anon namespace

// A RecursiveMutex that a thread waited for leaves no handle behind once it is destroyed, std::mutex neither, and
// std::recursive_mutex does where libstdc++ initializes it statically (kMutexes leaking ones would leave kMutexes)
TEST(Mutex, DestroyedMutexesKeepNoHandles)
{
    const long stdHandles = handlesKeptByDestroyedMutexes<std::mutex>();
    const long stdRecursiveHandles = handlesKeptByDestroyedMutexes<std::recursive_mutex>();
    std::printf("handles kept by %ld destroyed std::mutex: %ld, std::recursive_mutex: %ld\n",
                kMutexes, stdHandles, stdRecursiveHandles);
    // a few for other threads of the process (Qt, the system)
    EXPECT_LT(stdHandles, kMutexes / 4) << "std::mutex leaks on this toolchain: it needs a wrapper too";
#if defined(__GLIBCXX__) && defined(__GTHREAD_RECURSIVE_MUTEX_INIT)
    // the bug that RecursiveMutex fixes, so that this test measures it
    EXPECT_GT(stdRecursiveHandles, kMutexes / 2)
            << "std::recursive_mutex no longer leaks: RecursiveMutex's destructor would destroy it twice";
#endif
    const long recursiveHandles = handlesKeptByDestroyedMutexes<RecursiveMutex>();
    EXPECT_LT(recursiveHandles, kMutexes / 4) << "RecursiveMutex leaks";
}
#endif
