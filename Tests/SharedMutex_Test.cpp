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

#include <algorithm>
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#ifdef _WIN32
#include <windows.h> // (NOMINMAX: the top-level CMakeLists.txt)
#endif

#include "Engine/SharedMutex.h"

NATRON_NAMESPACE_USING

// The lock of the thread storage maps (Engine/TLSHolder.h), #2124.
//
// ExclusiveAtFirstUse and SharedAndExclusiveOwnership are functional tests of the lock: they can't fail on today's
// CI, whose winpthreads (Windows) has the fix of mingw-w64 commit fcc67d0 for the race at the first use of
// libstdc++'s std::shared_mutex. That race was reproduced only with an older winpthreads (MinGW-w64 11.0.1 under
// Wine: 10383 overlaps in 2000 rounds of 8 threads; the SRWLOCK lock, none).
// DestroyedLocksKeepNoHandles (Windows only) is the regression test: with std::shared_mutex, which libstdc++ never
// destroys on MinGW, each used lock keeps 7 handles of the current winpthreads (5 events, 2 semaphores).

namespace {
// Threads that lock a new SharedMutex at the same time, many times: its first use, when winpthreads' rwlock was
// initialized. Returns the number of times that a thread was inside with another one (a writer with anyone).
int
overlapsAtFirstUse(int rounds,
                   int nThreads)
{
    int overlaps = 0;

    for (int round = 0; round < rounds; ++round) {
        SharedMutex mutex;
        std::atomic<int> writers{0};
        std::atomic<int> readers{0};
        std::atomic<int> waiting{nThreads};
        std::atomic<int> roundOverlaps{0};
        std::vector<std::thread> threads;
        threads.reserve(nThreads);
        for (int i = 0; i < nThreads; ++i) {
            threads.emplace_back([&, i]() {
                // all start together
                --waiting;
                while (waiting.load() > 0) {
                    std::this_thread::yield();
                }
                if (i % 2 == 0) {
                    std::unique_lock<SharedMutex> k(mutex);
                    if ( (++writers != 1) || (readers.load() != 0) ) {
                        ++roundOverlaps;
                    }
                    std::this_thread::yield();
                    --writers;
                } else {
                    std::shared_lock<SharedMutex> k(mutex);
                    ++readers;
                    if (writers.load() != 0) {
                        ++roundOverlaps;
                    }
                    std::this_thread::yield();
                    --readers;
                }
            });
        }
        for (std::thread& t : threads) {
            t.join();
        }
        overlaps += roundOverlaps.load();
    }

    return overlaps;
}
} // anon namespace

// A writer is alone also when the lock is used for the first time by several threads at once (#2124)
TEST(SharedMutex, ExclusiveAtFirstUse)
{
    const unsigned int cores = std::thread::hardware_concurrency();
    const int nThreads = static_cast<int>( std::max(4u, std::min(cores, 16u) ) );

    EXPECT_EQ( 0, overlapsAtFirstUse(500, nThreads) );
}

// Several readers at once; a writer neither while there is a reader nor with another writer
TEST(SharedMutex, SharedAndExclusiveOwnership)
{
    SharedMutex mutex;
    {
        std::shared_lock<SharedMutex> reader(mutex);
        std::thread other([&]() {
            const bool shared = mutex.try_lock_shared();
            EXPECT_TRUE(shared);
            if (shared) {
                mutex.unlock_shared();
            }
            const bool exclusive = mutex.try_lock();
            EXPECT_FALSE(exclusive);
            if (exclusive) {
                mutex.unlock(); // released, so that a failure stays a failure and not a deadlock
            }
        });
        other.join();
    }
    {
        std::unique_lock<SharedMutex> writer(mutex);
        std::thread other([&]() {
            const bool shared = mutex.try_lock_shared();
            EXPECT_FALSE(shared);
            if (shared) {
                mutex.unlock_shared(); // (see above)
            }
            const bool exclusive = mutex.try_lock();
            EXPECT_FALSE(exclusive);
            if (exclusive) {
                mutex.unlock();
            }
        });
        other.join();
    }
    // released
    const bool exclusive = mutex.try_lock();
    EXPECT_TRUE(exclusive);
    if (exclusive) {
        mutex.unlock();
    }
}

#ifdef _WIN32
// A lock that was used and is destroyed leaves no handle behind: libstdc++'s std::shared_mutex on MinGW never
// destroys its winpthreads rwlock, whose semaphores and events stay open (#2124). Thread storage holders, and their locks, are
// created and destroyed with every knob, clip and effect.
TEST(SharedMutex, DestroyedLocksKeepNoHandles)
{
    DWORD before = 0;
    ASSERT_TRUE( GetProcessHandleCount( GetCurrentProcess(), &before ) );
    for (int i = 0; i < 1000; ++i) {
        SharedMutex mutex;
        mutex.lock();
        mutex.unlock();
        mutex.lock_shared();
        mutex.unlock_shared();
    }
    DWORD after = 0;
    ASSERT_TRUE( GetProcessHandleCount( GetCurrentProcess(), &after ) );
    // a few for other threads of the process (Qt, the system); 1000 locks leaking would be thousands
    EXPECT_LT( static_cast<long>(after) - static_cast<long>(before), 100L );
}
#endif
