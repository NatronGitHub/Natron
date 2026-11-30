/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// The OFX multithread suite's mutexes are counted (recursive) mutexes (ofxMultiThread.h):
// "mutexCreate: Creates a new mutex with lockCount locks on the mutex initially set", and each
// successful lock increases the lock count by one. Natron creates them as QRecursiveMutex, so
// they must also be locked, unlocked and destroyed as QRecursiveMutex: in Qt6 it does not derive
// from QMutex, and using it as a QMutex deadlocks or crashes (#1361).

// multiThread(func, nThreads) launches at most multiThreadNumCPUs thread functions, each told how many were launched:
// "Each thread will call 'func' passing in the index of the thread and the number of threads actually launched", and
// "the threads will be limited to the number of CPUs returned by multiThreadNumCPUs" (ofxMultiThread.h, OFX 1.5.1).
// It ran nThreads functions, at most multiThreadNumCPUs at a time (one after the other on the calling thread when
// multi-threading is off or one CPU is available), each told nThreads, so functions that wait for each other (a
// barrier) never returned on the serial path (#2148). The tests check the number of calls and what they are told;
// whether the thread-pool path runs them all at the same time is #2208.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <thread>

#include <gtest/gtest.h>

#include <ofxCore.h>
#include <ofxMultiThread.h>

#include "Engine/AppManager.h"
#include "Engine/OfxHost.h"

NATRON_NAMESPACE_USING

namespace {
const OfxMultiThreadSuiteV1*
fetchMultiThreadSuite()
{
    // fetchSuite() is not const, but it does not modify the host
    NATRON_NAMESPACE::OfxHost* host = const_cast<NATRON_NAMESPACE::OfxHost*>( appPTR->getOFXHost() );

    if (!host) {
        return 0;
    }

    return reinterpret_cast<const OfxMultiThreadSuiteV1*>( host->fetchSuite(kOfxMultiThreadSuite, 1) );
}

// Try to lock the mutex from another thread, and unlock it if that succeeded.
bool
tryLockFromOtherThread(const OfxMultiThreadSuiteV1* suite,
                       OfxMutexHandle m)
{
    bool locked = false;
    std::thread t([&]() {
        locked = (suite->mutexTryLock(m) == kOfxStatOK);
        if (locked) {
            suite->mutexUnLock(m);
        }
    });

    t.join();

    return locked;
}

// what the thread functions of multiThread() were told (they may run at the same time)
struct ThreadCalls
{
    std::atomic<int> calls{0};
    std::atomic<unsigned int> maxIndex{0};
    std::atomic<unsigned int> otherNThreads{0}; // calls told another nThreads than the first one
    std::atomic<unsigned int> nThreads{0};
};

void
recordThreadCall(unsigned int threadIndex,
                 unsigned int threadMax,
                 void* customArg)
{
    ThreadCalls* calls = static_cast<ThreadCalls*>(customArg);

    ++calls->calls;
    unsigned int index = calls->maxIndex;
    while ( (threadIndex > index) && !calls->maxIndex.compare_exchange_weak(index, threadIndex) ) {
    }
    unsigned int expected = 0;
    if ( !calls->nThreads.compare_exchange_strong(expected, threadMax) && (expected != threadMax) ) {
        ++calls->otherNThreads;
    }
}
}

TEST(OfxMultiThreadSuite, RecursiveLock)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    OfxMutexHandle m = 0;
    ASSERT_EQ(kOfxStatOK, suite->mutexCreate(&m, 0));
    ASSERT_TRUE(m != 0);
    EXPECT_TRUE( tryLockFromOtherThread(suite, m) );

    // relocking from the same thread must not deadlock
    EXPECT_EQ(kOfxStatOK, suite->mutexLock(m));
    EXPECT_EQ(kOfxStatOK, suite->mutexLock(m));
    EXPECT_EQ(kOfxStatOK, suite->mutexTryLock(m));
    EXPECT_FALSE( tryLockFromOtherThread(suite, m) );
    EXPECT_EQ(kOfxStatOK, suite->mutexUnLock(m));
    EXPECT_EQ(kOfxStatOK, suite->mutexUnLock(m));
    // still locked once
    EXPECT_FALSE( tryLockFromOtherThread(suite, m) );
    EXPECT_EQ(kOfxStatOK, suite->mutexUnLock(m));
    EXPECT_TRUE( tryLockFromOtherThread(suite, m) );

    EXPECT_EQ(kOfxStatOK, suite->mutexDestroy(m));
}

TEST(OfxMultiThreadSuite, InitialLockCount)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    OfxMutexHandle m = 0;
    ASSERT_EQ(kOfxStatOK, suite->mutexCreate(&m, 2));
    ASSERT_TRUE(m != 0);
    EXPECT_FALSE( tryLockFromOtherThread(suite, m) );
    EXPECT_EQ(kOfxStatOK, suite->mutexUnLock(m));
    EXPECT_FALSE( tryLockFromOtherThread(suite, m) );
    EXPECT_EQ(kOfxStatOK, suite->mutexUnLock(m));
    EXPECT_TRUE( tryLockFromOtherThread(suite, m) );

    EXPECT_EQ(kOfxStatOK, suite->mutexDestroy(m));
}

TEST(OfxMultiThreadSuite, NullHandle)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    EXPECT_EQ(kOfxStatErrBadHandle, suite->mutexLock(0));
    EXPECT_EQ(kOfxStatErrBadHandle, suite->mutexUnLock(0));
    EXPECT_EQ(kOfxStatErrBadHandle, suite->mutexTryLock(0));
    EXPECT_EQ(kOfxStatErrBadHandle, suite->mutexDestroy(0));
}

// With multi-threading off (the number of render threads is -1, so multiThreadNumCPUs gives 1), multiThread(func, 3)
// runs one thread function on the calling thread, told 1 thread (it ran three, each told 3, #2148).
TEST(OfxMultiThreadSuite, SerialRunsOneThread)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
    appPTR->setNThreadsToRender(-1);

    unsigned int nCPUs = 0;
    EXPECT_EQ( kOfxStatOK, suite->multiThreadNumCPUs(&nCPUs) );
    EXPECT_EQ(1u, nCPUs);
    ThreadCalls calls;
    EXPECT_EQ( kOfxStatOK, suite->multiThread(recordThreadCall, 3, &calls) );

    appPTR->setNThreadsToRender(nThreadsToRender);

    EXPECT_EQ(1, calls.calls);
    EXPECT_EQ(0u, calls.maxIndex);
    EXPECT_EQ(1u, calls.nThreads);
}

// With two CPUs for an effect (the number of threads per effect is 2), multiThread(func, 4) launches two thread
// functions, each told 2 (it launched four, two at a time, each told 4, #2148).
TEST(OfxMultiThreadSuite, LimitedToNumCPUs)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
    appPTR->setNThreadsPerEffect(2);

    unsigned int nCPUs = 0;
    EXPECT_EQ( kOfxStatOK, suite->multiThreadNumCPUs(&nCPUs) );
    ThreadCalls calls;
    if (nCPUs == 2) {
        EXPECT_EQ( kOfxStatOK, suite->multiThread(recordThreadCall, 4, &calls) );
    }

    appPTR->setNThreadsPerEffect(nThreadsPerEffect);

    if (nCPUs != 2) {
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ", not 2: the global thread pool has no free thread";
    }
    EXPECT_EQ(2, calls.calls);
    EXPECT_EQ(1u, calls.maxIndex);
    EXPECT_EQ(2u, calls.nThreads);
    EXPECT_EQ(0u, calls.otherNThreads);
}
