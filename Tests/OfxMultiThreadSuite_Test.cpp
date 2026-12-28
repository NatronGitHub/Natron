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
// barrier) never returned on the serial path (#2148). The tests check the number of calls and what they are told.
// On the thread-pool path, the thread functions were queued on the global thread pool, which may have fewer free
// threads than multiThreadNumCPUs gives (it counts the calling thread, which waits, as free): when the caller is a
// thread of the pool, one of them only started when another one returned, and functions that wait for each other
// stalled (#2208). They run at the same time, on their own threads when the pool has none free.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <QThreadPool>

#include <ofxCore.h>
#include <ofxMultiThread.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPUContextPool.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxHost.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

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

// A barrier: each thread function waits until all the threadMax functions have arrived, or at most 10 s
struct Barrier
{
    std::atomic<unsigned int> arrived{0};
    std::atomic<unsigned int> timedOut{0}; // thread functions that gave up waiting
};

void
waitAtBarrier(unsigned int /*threadIndex*/,
              unsigned int threadMax,
              void* customArg)
{
    Barrier* barrier = static_cast<Barrier*>(customArg);

    ++barrier->arrived;
    const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (barrier->arrived < threadMax) {
        if (std::chrono::steady_clock::now() >= end) {
            ++barrier->timedOut;

            return;
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
}

// the thread functions of multiThread(), and those that ran outside an OpenGLParallelWork scope, whose renders could
// use OpenGL (#1927)
struct OpenGLCalls
{
    std::atomic<int> calls{0};
    std::atomic<int> openGLAllowed{0};
};

void
countOpenGLAllowed(unsigned int /*threadIndex*/,
                   unsigned int /*threadMax*/,
                   void* customArg)
{
    OpenGLCalls* calls = static_cast<OpenGLCalls*>(customArg);

    ++calls->calls;
    if ( !OpenGLParallelWork::isRunning() ) {
        ++calls->openGLAllowed;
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

// multiThread(func, 0) runs no thread function and succeeds, whatever the number of CPUs (it reached the thread-pool
// path, which assumes at least two thread functions).
TEST(OfxMultiThreadSuite, ZeroThreadsRunsNothing)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    ThreadCalls calls;
    EXPECT_EQ( kOfxStatOK, suite->multiThread(recordThreadCall, 0, &calls) );
    EXPECT_EQ(0, calls.calls);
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
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ", not 2: the global thread pool is busy";
    }
    EXPECT_EQ(2, calls.calls);
    EXPECT_EQ(1u, calls.maxIndex);
    EXPECT_EQ(2u, calls.nThreads);
    EXPECT_EQ(0u, calls.otherNThreads);
}

// Regression test for #2208 (https://github.com/NatronGitHub/Natron/issues/2208): called from a thread of the global
// thread pool (as a tile render is), multiThread() launches one thread function more than the pool has free threads
// (multiThreadNumCPUs counts the caller, which waits). The thread functions wait for each other at a barrier: they must
// all run at the same time, none waits until the 10 s time limit of the barrier.
TEST(OfxMultiThreadSuite, ThreadFunctionsRunAtTheSameTime)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);
    if ( !appPTR->getUseThreadPool() ) {
        GTEST_SKIP() << "the effects don't use the thread pool (useThreadPool setting)";
    }

    const int nPoolThreads = 4;
    QThreadPool* pool = QThreadPool::globalInstance();
    const int maxThreadCount = pool->maxThreadCount();
    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
    pool->setMaxThreadCount(nPoolThreads);
    appPTR->setNThreadsPerEffect(nPoolThreads);

    unsigned int nCPUs = 0;
    OfxStatus stat = kOfxStatFailed;
    Barrier barrier;
    std::promise<void> done;
    std::future<void> isDone = done.get_future();
    // on a thread of the pool: it is busy while multiThread() waits
    pool->start([&]() {
        suite->multiThreadNumCPUs(&nCPUs);
        stat = suite->multiThread(waitAtBarrier, nCPUs, &barrier);
        done.set_value();
    });
    isDone.wait();

    appPTR->setNThreadsPerEffect(nThreadsPerEffect);
    pool->setMaxThreadCount(maxThreadCount);

    if (nCPUs < 2) {
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ": the global thread pool has no free thread";
    }
    EXPECT_EQ(kOfxStatOK, stat);
    EXPECT_EQ(nCPUs, barrier.arrived);
    EXPECT_EQ(0u, barrier.timedOut) << "the thread functions did not all run at the same time (" << nCPUs << " launched, "
                                    << nPoolThreads << " threads in the pool)";
}

// Every thread function runs on the CPU (in an OpenGLParallelWork scope, #1927), on a thread of the pool, on the
// calling thread and on a thread of its own: with the useThreadPool setting off, they all run on threads of their own,
// which skipped the scope (they did not share the wrapper of the other ones).
TEST(OfxMultiThreadSuite, ThreadFunctionsRunOnTheCPU)
{
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();

    ASSERT_TRUE(suite != 0);

    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
    appPTR->setNThreadsPerEffect(2);
    const bool useThreadPool = appPTR->getUseThreadPool();

    unsigned int nCPUs = 0;
    EXPECT_EQ( kOfxStatOK, suite->multiThreadNumCPUs(&nCPUs) );
    OpenGLCalls pool;
    OpenGLCalls ownThreads;
    if (nCPUs == 2) {
        appPTR->setUseThreadPool(true);
        EXPECT_EQ( kOfxStatOK, suite->multiThread(countOpenGLAllowed, 2, &pool) );
        appPTR->setUseThreadPool(false);
        EXPECT_EQ( kOfxStatOK, suite->multiThread(countOpenGLAllowed, 2, &ownThreads) );
    }

    appPTR->setUseThreadPool(useThreadPool);
    appPTR->setNThreadsPerEffect(nThreadsPerEffect);

    if (nCPUs != 2) {
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ", not 2: the global thread pool is busy";
    }
    EXPECT_EQ(2, pool.calls);
    EXPECT_EQ(0, pool.openGLAllowed) << "thread pool";
    EXPECT_EQ(2, ownThreads.calls);
    EXPECT_EQ(0, ownThreads.openGLAllowed) << "threads of their own";
}

// The thread functions of multiThread() in a render action read the copy of the thread-local storage of the render
// (threadFunctionWrapper() copies it with CopiedTLS_RAII): the Source image at the time of the render, and a parameter
// read without a time, which is its value at the time of the render, not at the timeline's frame. On both paths of
// multiThread(): the thread pool, and threads of their own (OfxThread) when the useThreadPool setting is off
// (https://github.com/NatronGitHub/Natron/issues/2520).
TEST(OfxMultiThreadSuite, ThreadFunctionsReadTheStorageOfTheRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginThreadedFetch, kNatronTestPluginParamRoD }) ) {
        return;
    }
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();
    ASSERT_TRUE(suite != 0);
    const double kRenderTime = 5.;
    const double kTimelineTime = 1.;
    const int kSize = 24;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    NatronTest::NodeScope nodes;
    NodePtr source = nodes.create(kNatronTestPluginParamRoD);
    NodePtr fetch = nodes.create(kNatronTestPluginThreadedFetch);
    ASSERT_TRUE(source && fetch);
    ASSERT_TRUE( fetch->connectInput(source, 0) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( source->getKnobByName("size") );
    KnobDoublePtr value = std::dynamic_pointer_cast<KnobDouble>( fetch->getKnobByName("value") );
    ASSERT_TRUE(size && value);
    size->setValue(kSize);
    value->setValueAtTime(kTimelineTime, 10., ViewSpec::all(), 0);
    value->setValueAtTime(kRenderTime, 50., ViewSpec::all(), 0);
    const SequenceTime savedTimelineTime = app->getTimeLine()->currentFrame();
    app->getTimeLine()->seekFrame(kTimelineTime, false, NULL, eTimelineChangeReasonOtherSeek);

    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
    appPTR->setNThreadsPerEffect(2);
    // multiThreadNumCPUs gives 2 whatever the number of CPUs of the machine, unless the pool is busy (the render may
    // itself run on a thread of the pool)
    QThreadPool* pool = QThreadPool::globalInstance();
    const int maxThreadCount = pool->maxThreadCount();
    pool->setMaxThreadCount( std::max(maxThreadCount, 4) );
    const bool oldUseThreadPool = appPTR->getUseThreadPool();
    unsigned int nCPUs = 0;
    EXPECT_EQ( kOfxStatOK, suite->multiThreadNumCPUs(&nCPUs) );
    const std::string prefix = "ThreadedFetch.";
    const std::string sourceImage = prefix + "image.0_0_" + std::to_string(kSize) + "_" + std::to_string(kSize);
    for (int useThreadPool = 1; (nCPUs == 2) && (useThreadPool >= 0); --useThreadPool) {
        SCOPED_TRACE(useThreadPool ? "thread pool" : "threads of their own");
        appPTR->setUseThreadPool( (bool)useThreadPool );
        appPTR->clearAllCaches(); // the render action runs at each pass
        const int failed = NatronTestPlugin::counter(prefix + "multiThread.failed");
        const int images = NatronTestPlugin::counter(sourceImage);
        const int noImage = NatronTestPlugin::counter(prefix + "noImage");
        const int renderTimeValue = NatronTestPlugin::counter(prefix + "value.50");
        const int otherThread = NatronTestPlugin::counter(prefix + "otherThread");
        const int pluginThread = NatronTestPlugin::counter(prefix + "pluginThread.noImage") +
                                 NatronTestPlugin::counter(prefix + "pluginThread." + sourceImage.substr( prefix.size() ) );
        EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(fetch, kRenderTime) ) );
        EXPECT_EQ( failed, NatronTestPlugin::counter(prefix + "multiThread.failed") );
        EXPECT_EQ( noImage, NatronTestPlugin::counter(prefix + "noImage") ) << "a thread function got no Source image";
        EXPECT_EQ( images + 2, NatronTestPlugin::counter(sourceImage) ) << "the Source image of the render";
        EXPECT_EQ( renderTimeValue + 2, NatronTestPlugin::counter(prefix + "value.50") ) << "the value at the time of the render";
        // a thread function in another thread than the render's, which reads the copy (with the thread pool, the
        // last one runs in the calling thread)
        EXPECT_LE( otherThread + 1, NatronTestPlugin::counter(prefix + "otherThread") );
        // a thread of the plug-in, which the host doesn't know, may get an image or not, but it doesn't crash Natron
        // (getImage() dereferenced its missing thread-local storage)
        EXPECT_EQ( pluginThread + 1, NatronTestPlugin::counter(prefix + "pluginThread.noImage") +
                   NatronTestPlugin::counter(prefix + "pluginThread." + sourceImage.substr( prefix.size() ) ) );
    }
    appPTR->setUseThreadPool(oldUseThreadPool);
    appPTR->setNThreadsPerEffect(nThreadsPerEffect);
    pool->setMaxThreadCount(maxThreadCount);
    app->getTimeLine()->seekFrame(savedTimelineTime, false, NULL, eTimelineChangeReasonOtherSeek);

    if (nCPUs != 2) {
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ", not 2: the global thread pool is busy";
    }
}

// An image that a thread function of multiThread() fetched is released on another thread, while the thread that
// fetched it keeps fetching and releasing images: HostSupport does that when it keeps a source image until a GPU
// device has read it, and releases it on the thread that waits for the copy. The destructor of the image erased it from
// the list of images of the fetching thread's render storage, which that thread was changing at the same time (a data
// race, which ThreadSanitizer reports); the image no longer touches the render storage. No image is left.
TEST(OfxMultiThreadSuite, ImagesAreReleasedOnAnotherThread)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginThreadedFetch, kNatronTestPluginParamRoD }) ) {
        return;
    }
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();
    ASSERT_TRUE(suite != 0);
    const int liveImages = OfxImageCommon::liveCount();
    unsigned int nCPUs = 0;
    {
        NatronTest::NodeScope nodes;
        NodePtr source = nodes.create(kNatronTestPluginParamRoD);
        NodePtr fetch = nodes.create(kNatronTestPluginThreadedFetch);
        ASSERT_TRUE(source && fetch);
        ASSERT_TRUE( fetch->connectInput(source, 0) );
        KnobBoolPtr handOff = std::dynamic_pointer_cast<KnobBool>( fetch->getKnobByName("handOff") );
        ASSERT_TRUE(handOff);
        handOff->setValue(true);

        int nThreadsToRender = 0;
        int nThreadsPerEffect = 0;
        appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
        appPTR->setNThreadsPerEffect(2);
        QThreadPool* pool = QThreadPool::globalInstance();
        const int maxThreadCount = pool->maxThreadCount();
        pool->setMaxThreadCount( std::max(maxThreadCount, 4) );
        const bool oldUseThreadPool = appPTR->getUseThreadPool();
        EXPECT_EQ( kOfxStatOK, suite->multiThreadNumCPUs(&nCPUs) );
        const std::string prefix = "ThreadedFetch.";
        for (int useThreadPool = 1; (nCPUs == 2) && (useThreadPool >= 0); --useThreadPool) {
            SCOPED_TRACE(useThreadPool ? "thread pool" : "threads of their own");
            appPTR->setUseThreadPool( (bool)useThreadPool );
            appPTR->clearAllCaches(); // the render action runs at each pass
            const int failed = NatronTestPlugin::counter(prefix + "multiThread.failed");
            const int noImage = NatronTestPlugin::counter(prefix + "noImage");
            const int released = NatronTestPlugin::counter(prefix + "handOff.released");
            const int otherThread = NatronTestPlugin::counter(prefix + "handOff.otherThread");
            const int notTaken = NatronTestPlugin::counter(prefix + "handOff.notTaken");
            EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(fetch, 1.) ) );
            EXPECT_EQ( failed, NatronTestPlugin::counter(prefix + "multiThread.failed") );
            EXPECT_EQ( noImage, NatronTestPlugin::counter(prefix + "noImage") ) << "a thread function got no Source image";
            EXPECT_EQ( notTaken, NatronTestPlugin::counter(prefix + "handOff.notTaken") ) << "the image was not handed off";
            EXPECT_EQ( released + 1, NatronTestPlugin::counter(prefix + "handOff.released") );
            EXPECT_EQ( otherThread + 1, NatronTestPlugin::counter(prefix + "handOff.otherThread") )
                    << "the image was released on the thread that fetched it";
        }
        appPTR->setUseThreadPool(oldUseThreadPool);
        appPTR->setNThreadsPerEffect(nThreadsPerEffect);
        pool->setMaxThreadCount(maxThreadCount);
    }
    EXPECT_EQ( liveImages, OfxImageCommon::liveCount() ) << "an OfxImage of the renders is left";
    if (nCPUs != 2) {
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ", not 2: the global thread pool is busy";
    }
}

// The thread functions of multiThread() in a render action fetch the image of the view and mipmap level of the
// render, as the render action itself does: the copy of the render's thread-local storage includes the clip thread
// storage (TLSHolder<OfxClipInstance::ClipTLSData>::copyTLS()). That copy was missing, so that a thread function that
// ran on another thread than the render action got view 0 at full scale in a proxy or stereo render
// (https://github.com/NatronGitHub/Natron/issues/2603). In a stereo project, ThreadedFetch reads a JoinViews of two
// generators of different sizes, one per view, and is rendered at each view and at mipmap levels 0 and 1, on both
// paths of multiThread(): the bounds of the image that each thread function gets are those of the view and level.
TEST(OfxMultiThreadSuite, ThreadFunctionsFetchTheViewAndLevelOfTheRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginThreadedFetch, kNatronTestPluginParamRoD }) ) {
        return;
    }
    const OfxMultiThreadSuiteV1* suite = fetchMultiThreadSuite();
    ASSERT_TRUE(suite != 0);
    const double kTime = 1.;
    const int kSizes[2] = { 24, 16 }; // Left, Right
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    KnobPathPtr viewsList = std::dynamic_pointer_cast<KnobPath>( app->getProject()->getKnobByName("viewsList") );
    ASSERT_TRUE( bool(viewsList) );
    // the settings, the thread pool and the views are restored also if an assertion fails, the nodes deleted before
    // the views change
    struct Restore
    {
        KnobPathPtr viewsList;
        std::string savedViewsList;
        int nThreadsPerEffect = 0;
        int maxThreadCount = 0;
        bool useThreadPool = false;
        ~Restore()
        {
            appPTR->setUseThreadPool(useThreadPool);
            appPTR->setNThreadsPerEffect(nThreadsPerEffect);
            QThreadPool::globalInstance()->setMaxThreadCount(maxThreadCount);
            viewsList->setValue(savedViewsList);
        }
    } restore;
    restore.viewsList = viewsList;
    restore.savedViewsList = viewsList->getValue();
    int nThreadsToRender = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &restore.nThreadsPerEffect);
    restore.maxThreadCount = QThreadPool::globalInstance()->maxThreadCount();
    restore.useThreadPool = appPTR->getUseThreadPool();
    app->getProject()->setupProjectForStereo();
    appPTR->setNThreadsPerEffect(2);
    QThreadPool::globalInstance()->setMaxThreadCount( std::max(restore.maxThreadCount, 4) );
    unsigned int nCPUs = 0;
    EXPECT_EQ( kOfxStatOK, suite->multiThreadNumCPUs(&nCPUs) );
    {
        NatronTest::NodeScope nodes;
        NodePtr join = nodes.create(PLUGINID_NATRON_JOINVIEWS);
        NodePtr fetch = nodes.create(kNatronTestPluginThreadedFetch);
        ASSERT_TRUE(join && fetch);
        ASSERT_EQ( 2, app->getProject()->getProjectViewsCount() );
        ASSERT_EQ( 2, join->getNInputs() );
        for (int inputNb = 0; inputNb < 2; ++inputNb) {
            const int view = (join->getInputLabel(inputNb) == "Left") ? 0 : 1;
            NodePtr generator = nodes.create(kNatronTestPluginParamRoD);
            ASSERT_TRUE( bool(generator) );
            KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("size") );
            ASSERT_TRUE( bool(size) );
            size->setValue(kSizes[view]);
            ASSERT_TRUE( join->connectInput(generator, inputNb) );
        }
        ASSERT_TRUE( fetch->connectInput(join, 0) );

        const std::string prefix = "ThreadedFetch.";
        for (int useThreadPool = 1; (nCPUs == 2) && (useThreadPool >= 0); --useThreadPool) {
            appPTR->setUseThreadPool( (bool)useThreadPool );
            for (int view = 0; view < 2; ++view) {
                for (unsigned int level = 0; level < 2; ++level) {
                    SCOPED_TRACE( std::string(useThreadPool ? "thread pool" : "threads of their own") + ", view " +
                                  std::to_string(view) + ", mipmap level " + std::to_string(level) );
                    const int side = kSizes[view] >> level;
                    const std::string bounds = "image.0_0_" + std::to_string(side) + "_" + std::to_string(side);
                    const int images = NatronTestPlugin::counter(prefix + bounds);
                    const int renderImages = NatronTestPlugin::counter(prefix + "render." + bounds);
                    const int noImage = NatronTestPlugin::counter(prefix + "noImage");
                    const int otherThread = NatronTestPlugin::counter(prefix + "otherThread");
                    appPTR->clearAllCaches(); // the render action runs at each pass
                    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(fetch, kTime, true, AbortableRenderInfoPtr(), nullptr, view,
                                                                     true, false, level) ) );
                    // the render action's own fetch: the image of the view and level
                    EXPECT_EQ( renderImages + 1, NatronTestPlugin::counter(prefix + "render." + bounds) );
                    EXPECT_EQ( noImage, NatronTestPlugin::counter(prefix + "noImage") ) << "a thread function got no Source image";
                    // both thread functions, the one on another thread included, got the same image
                    EXPECT_EQ( images + 2, NatronTestPlugin::counter(prefix + bounds) ) << "the Source image of the view and level";
                    EXPECT_LE( otherThread + 1, NatronTestPlugin::counter(prefix + "otherThread") );
                }
            }
        }
    }

    if (nCPUs != 2) {
        GTEST_SKIP() << "multiThreadNumCPUs gives " << nCPUs << ", not 2: the global thread pool is busy";
    }
}
