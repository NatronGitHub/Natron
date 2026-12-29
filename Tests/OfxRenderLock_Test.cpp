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

// Natron renders an Unsafe plug-in while holding the node's render lock and the plug-in's render lock, shared by all
// its instances, and an Instance-safe one while holding the node's render lock. When the render action fetches an
// image that was not rendered before the action (a frame not asked for in getFramesNeeded), Natron renders it in
// clipGetImage, or waits for the thread that renders it. It did so with the plug-in's lock still held, so that two
// renders could deadlock (#1614). The test plug-ins (Tests/OfxTestPlugin/NatronTestPluginRenderLock.cpp) wait in
// their action, so that the renders always meet that way.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppManager.h"
#include "Engine/GPUContextPool.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginRenderLockUnsafe "net.natron.test.RenderLockUnsafe"
#define kNatronTestPluginRenderLockInstanceSafe "net.natron.test.RenderLockInstanceSafe"
#define kNatronTestPluginRenderLockUnsafeGL "net.natron.test.RenderLockUnsafeGL"
#define kNatronTestPluginRenderLockUnsafeGL2 "net.natron.test.RenderLockUnsafeGL2"
#define kNatronTestPluginRenderLockUnsafeGLNeeded "net.natron.test.RenderLockUnsafeGLNeeded"
#define kNatronTestPluginTileFetcher "net.natron.test.TileFetcher"

NATRON_NAMESPACE_USING

namespace {
const std::chrono::seconds kDeadlockTime(60);

bool
connect(const NodePtr& input,
        const NodePtr& output)
{
    return input && output && output->getApp()->getProject()->connectNodes(0, input, output);
}

// Sets the "fetchTime" parameter of a test plug-in node: its render action at that time fetches another frame
bool
setFetchTime(const NodePtr& node,
             double time)
{
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("fetchTime") );

    if (!knob) {
        return false;
    }
    knob->setValue(time);

    return true;
}

// Sets the "waitFor" parameter of a test plug-in node: the label of the plug-in whose "inRender" counter its fetching
// render action waits for, or "-" for no wait
bool
setWaitFor(const NodePtr& node,
           const char* label)
{
    KnobStringPtr knob = std::dynamic_pointer_cast<KnobString>( node->getKnobByName("waitFor") );

    if (!knob) {
        return false;
    }
    knob->setValue(label);

    return true;
}

// Wait (5 s at most) until the counter of the test plug-in is set
bool
waitForCounter(const char* name)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while ( (NatronTestPlugin::counter(name) == 0) && (std::chrono::steady_clock::now() < deadline) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }

    return NatronTestPlugin::counter(name) != 0;
}

// The frames that LockOfInstanceSafeNode renders: 1 and 2, and the frames that its actions fetch, 100 above
const int kRenderLockTimes[] = { 1, 2, 101, 102 };

// The number of render actions of the test plug-ins with that label at that time (see NatronTestPluginRenderLock.cpp)
int
renders(const std::string& label,
        int time)
{
    return NatronTestPlugin::counter("RenderLock." + label + ".renders." + std::to_string(time));
}

bool
requireRenderLockPlugins()
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginRenderLockUnsafe,
                                                 kNatronTestPluginRenderLockInstanceSafe, kNatronTestPluginRenderLockUnsafeGL,
                                                 kNatronTestPluginRenderLockUnsafeGL2 }) ) {
        return false;
    }
    for (const char * label : { "Unsafe", "InstanceSafe", "UnsafeGL", "UnsafeGL2", "UnsafeGLNeeded", "Test" }) {
        for (const char * counter : {
                 ".inRender", ".waitTimeout", ".fetched", ".renderedByFetcher", ".renderedElsewhere", ".overlap", ".concurrent",
                 ".glRenders", ".textureErrMemory", ".glThreadFunctions", ".glSpawnedThreads", ".threadFetchSpawned",
                 ".threadBusy", ".beginSequence", ".endSequence"
             }) {
            NatronTestPlugin::setCounter(std::string("RenderLock.") + label + counter, 0);
        }
        for (int time : kRenderLockTimes) {
            NatronTestPlugin::setCounter(std::string("RenderLock.") + label + ".renders." + std::to_string(time), 0);
        }
    }

    return true;
}

// Renders frame of output on a thread (with OpenGL if it is enabled, unless allowGPURendering is false); finished is
// incremented when the render returns
class RenderThread
{
public:
    RenderThread(const NodePtr& output,
                 double frame,
                 std::atomic<int>& finished,
                 bool allowGPURendering = true,
                 bool isFrameRender = false)
        : _rendered(false)
        , _thread([this, output, frame, &finished, allowGPURendering, isFrameRender]() {
        _rendered = bool( NatronTestPlugin::renderFrame(output, frame, allowGPURendering, AbortableRenderInfoPtr(), nullptr, 0, true,
                                                        isFrameRender) );
        ++finished;
    })
    {
    }

    RenderThread(const RenderThread&) = delete;
    RenderThread& operator=(const RenderThread&) = delete;

    // true if the render worked; call once, after finished counts this thread
    bool join()
    {
        _thread.join();

        return _rendered;
    }

private:
    bool _rendered;
    std::thread _thread;
};

// Wait until count renders have finished. Renders that deadlock can't be stopped, and the project can't be reset
// while they render: the test binary then exits.
void
waitOrExit(const std::atomic<int>& finished,
           int count)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + kDeadlockTime;

    while ( (finished < count) && (std::chrono::steady_clock::now() < deadline) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
    if (finished < count) {
        ADD_FAILURE() << "deadlock: the renders did not finish in " << kDeadlockTime.count() << " s (#1614); exiting";
        // also on stderr: a PrintedMessages may hold stdout
        std::cerr << "deadlock: the renders did not finish in " << kDeadlockTime.count() << " s (#1614); exiting" << std::endl;
        std::cout.flush();
        std::cerr.flush();
        std::fflush(0);
        std::_Exit(EXIT_FAILURE);
    }
}

} // anonymous namespace

// Generator -> U1 (Unsafe plug-in P) -> S (Instance-safe) -> U2 (P), with two frames rendered at the same time:
// - the render of frame 2 holds the lock of S, and the action of S fetches a frame of U1, which needs P's lock;
// - the render of frame 1 holds P's lock, and the action of U2 fetches a frame of S, which needs the lock of S.
TEST(OfxRenderLock, LockOfInstanceSafeNode)
{
    if ( !requireRenderLockPlugins() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr u1 = nodes.create(kNatronTestPluginRenderLockUnsafe);
    NodePtr s = nodes.create(kNatronTestPluginRenderLockInstanceSafe);
    NodePtr u2 = nodes.create(kNatronTestPluginRenderLockUnsafe);
    ASSERT_TRUE( connect(generator, u1) );
    ASSERT_TRUE( connect(u1, s) );
    ASSERT_TRUE( connect(s, u2) );
    ASSERT_TRUE( setFetchTime(s, 2.) );
    ASSERT_TRUE( setFetchTime(u2, 1.) );

    // The images that the render of frame 2 (of U1) and the render of frame 1 (of S) need before they take the
    // lock of S and P's lock, already in the cache: the renders get them without waiting for the lock that the
    // other one holds. The test holds them, since the cache never evicts an image in use: when the system is short of
    // memory, the cache evicts images not in use, and the render of frame 1 would then render S(1) again and wait for
    // the lock of S. The test must not depend on how much memory is free: the cache sees no memory pressure.
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    ImagePtr u1Frame2 = NatronTestPlugin::renderFrame(u1, 2.);
    ASSERT_TRUE( bool(u1Frame2) );
    ImagePtr sFrame1 = NatronTestPlugin::renderFrame(s, 1.);
    ASSERT_TRUE( bool(sFrame1) );

    // the render actions of the two renders, from here (U1 and U2 have the label Unsafe, S InstanceSafe)
    std::map<std::pair<std::string, int>, int> rendersBefore;
    for (const char* label : { "Unsafe", "InstanceSafe" }) {
        for (int time : kRenderLockTimes) {
            rendersBefore[std::make_pair(label, time)] = renders(label, time);
        }
    }
    const auto rendersDuring = [&rendersBefore](const std::string& label, int time) {
        return renders(label, time) - rendersBefore[std::make_pair(label, time)];
    };

    std::atomic<int> finished(0);
    // frame 2: holds the lock of S in the action of S, until the render of frame 1 is in the action of U2
    RenderThread render2(u2, 2., finished);
    EXPECT_TRUE( waitForCounter("RenderLock.InstanceSafe.inRender") );
    // frame 1: holds P's lock in the action of U2
    const std::chrono::steady_clock::time_point render1Start = std::chrono::steady_clock::now();
    RenderThread render1(u2, 1., finished);
    while ( (NatronTestPlugin::counter("RenderLock.Unsafe.inRender") == 0) && (finished < 2) &&
            (std::chrono::steady_clock::now() < render1Start + kDeadlockTime) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
    const std::string toActionOfU2 = NatronTestPlugin::counter("RenderLock.Unsafe.inRender") == 0 ? std::string("never reached") :
                                     std::to_string( std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - render1Start).count() ) + " ms";
    waitOrExit(finished, 2);
    EXPECT_TRUE( render1.join() );
    EXPECT_TRUE( render2.join() );
    std::string rendered; // the render actions of the two renders, for the failure messages
    for (const auto& before : rendersBefore) {
        const std::string& label = before.first.first;
        const int time = before.first.second;
        rendered += " " + label + "." + std::to_string(time) + ":" + std::to_string( rendersDuring(label, time) );
    }
    SCOPED_TRACE("the render of frame 1 to the action of U2: " + toActionOfU2 + "; render actions by label.time:" + rendered);
    // the renders took U1(2) and S(1) from the cache: at frames 1 and 2, they rendered U2 and S(2) only
    EXPECT_EQ( 0, rendersDuring("InstanceSafe", 1) ) << "S(1) was rendered again";
    EXPECT_EQ( 1, rendersDuring("InstanceSafe", 2) );
    EXPECT_EQ( 1, rendersDuring("Unsafe", 1) ) << "U2(1) only: U1(1) was rendered for S(1)";
    EXPECT_EQ( 1, rendersDuring("Unsafe", 2) ) << "U2(2) only: U1(2) was rendered again";
    // the renders met in the actions, and the images rendered in clipGetImage were fetched
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.waitTimeout") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.Unsafe.fetched") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.InstanceSafe.fetched") );
    // an instance never rendered twice at the same time (U2 renders on its main instance, while S has render clones)
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.InstanceSafe.overlap") );
    // the code of the Unsafe plug-in never ran on two threads at the same time
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.concurrent") );
}

// Generator -> U1 (Unsafe plug-in P) -> U2 (P), no other render lock:
// - the render of frame f holds P's lock in the action of U2, which fetches the frame f + 100 of U1;
// - the render of frame f + 100 of U1, on another thread, has marked the pixels of that image as being rendered by
//   it, and waits for P's lock.
// The render of frame f waited for these pixels with P's lock held.
// Nothing tells when the second render has marked its pixels (for an image that isn't cached yet, it marks them
// after it has rendered its inputs, and then only waits for locks): the test gives it some time, and tries again
// with other frames and more time if the first render rendered them itself instead.
TEST(OfxRenderLock, PixelsRenderedElsewhere)
{
    if ( !requireRenderLockPlugins() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr u1 = nodes.create(kNatronTestPluginRenderLockUnsafe);
    NodePtr u2 = nodes.create(kNatronTestPluginRenderLockUnsafe);
    ASSERT_TRUE( connect(generator, u1) );
    ASSERT_TRUE( connect(u1, u2) );

    bool metElsewhere = false;
    // 250 ms to 8 s: less than the 10 s that the action of U2 waits for the test
    std::chrono::milliseconds delay(250);
    for (int attempt = 0; attempt < 6 && !metElsewhere; ++attempt, delay *= 2) {
        const double frame = 1. + attempt;
        ASSERT_TRUE( setFetchTime(u2, frame) );
        for (const char* counter : { "Unsafe.inRender", "InstanceSafe.inRender", "Unsafe.fetched", "Unsafe.renderedElsewhere", "Unsafe.renderedByFetcher" }) {
            NatronTestPlugin::setCounter(std::string("RenderLock.") + counter, 0);
        }
        std::atomic<int> finished(0);
        // frame f: holds P's lock in the action of U2, which waits until the test sets "RenderLock.InstanceSafe.inRender"
        RenderThread renderF(u2, frame, finished);
        EXPECT_TRUE( waitForCounter("RenderLock.Unsafe.inRender") );
        // frame f + 100 of U1: marks its pixels, then waits for P's lock
        RenderThread renderF100(u1, frame + 100., finished);
        std::this_thread::sleep_for(delay);
        NatronTestPlugin::setCounter("RenderLock.InstanceSafe.inRender", 1);
        waitOrExit(finished, 2);
        EXPECT_TRUE( renderF.join() );
        EXPECT_TRUE( renderF100.join() );
        // the scenario: frame f + 100 was rendered by its own render only, not (also) in the clipGetImage of U2,
        // which got it
        metElsewhere = NatronTestPlugin::counter("RenderLock.Unsafe.renderedElsewhere") == 1 &&
                       NatronTestPlugin::counter("RenderLock.Unsafe.renderedByFetcher") == 0 &&
                       NatronTestPlugin::counter("RenderLock.Unsafe.fetched") == 1;
    }
    EXPECT_TRUE(metElsewhere) << "the render of the fetched frame never marked its pixels before it was fetched";
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.waitTimeout") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.concurrent") );
}

// Generator -> U1 (Unsafe plug-in P) -> U2 (P): the render action of U2 at frame 1 calls multiThread(), whose first
// thread function, on another thread, fetches the frame 101 of U1, which was not rendered before the action. Its render
// needs P's lock, which the thread of U2's action held while it waited for its thread functions: the thread function
// waited for it forever (#2697). The thread functions now hold P's lock for the action, and release it while they
// render upstream, as the action's thread does. The second thread function runs code of U2's action for 300 ms
// meanwhile: U1's action, which needs P's lock, must not run then (kOfxImageEffectRenderUnsafe). On both paths of
// multiThread(): the thread pool, and threads of their own when the useThreadPool setting is off.
TEST(OfxRenderLock, ThreadFunctionRendersAnotherNodeOfThePlugin)
{
    if ( !requireRenderLockPlugins() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr u1 = nodes.create(kNatronTestPluginRenderLockUnsafe);
    NodePtr u2 = nodes.create(kNatronTestPluginRenderLockUnsafe);
    ASSERT_TRUE( connect(generator, u1) );
    ASSERT_TRUE( connect(u1, u2) );
    ASSERT_TRUE( setFetchTime(u2, 1.) );
    ASSERT_TRUE( setWaitFor(u2, "-") );
    KnobBoolPtr threadFetch = std::dynamic_pointer_cast<KnobBool>( u2->getKnobByName("threadFetch") );
    ASSERT_TRUE(threadFetch);
    threadFetch->setValue(true);

    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);
    appPTR->setNThreadsPerEffect(2);
    const bool oldUseThreadPool = appPTR->getUseThreadPool();
    bool spawned = true;
    for (int useThreadPool = 1; useThreadPool >= 0; --useThreadPool) {
        SCOPED_TRACE(useThreadPool ? "thread pool" : "threads of their own");
        appPTR->setUseThreadPool( (bool)useThreadPool );
        appPTR->clearAllCaches(); // U1(101) and U2(1) render at each pass
        for (const char * counter : { ".fetched", ".renderedByFetcher", ".threadFetchSpawned", ".threadBusy" }) {
            NatronTestPlugin::setCounter(std::string("RenderLock.Unsafe") + counter, 0);
        }
        const int rendersBefore = renders("Unsafe", 101);

        std::atomic<int> finished(0);
        RenderThread render(u2, 1., finished);
        waitOrExit(finished, 1);
        EXPECT_TRUE( render.join() );
        if (NatronTestPlugin::counter("RenderLock.Unsafe.threadFetchSpawned") == 0) {
            spawned = false; // one CPU, or the pool is busy
            continue;
        }
        // U1(101) rendered by the thread function, and fetched
        EXPECT_EQ( 1, renders("Unsafe", 101) - rendersBefore );
        EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.Unsafe.fetched") );
        EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.Unsafe.renderedByFetcher") );
        EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.Unsafe.threadBusy") );
        EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.overlap") );
        // the action of U1 ran while no code of the action of U2 did, on any of its threads
        EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.concurrent") );
    }
    appPTR->setUseThreadPool(oldUseThreadPool);
    appPTR->setNThreadsPerEffect(nThreadsPerEffect);
    if (!spawned) {
        GTEST_SKIP() << "a thread function ran on the thread of the action (one CPU, or the thread pool is busy)";
    }
}

// The same deadlocks with an OpenGL render of an Unsafe plug-in, which holds its plug-in lock and the OpenGL context
// during the action (#1998): the renders upstream of the action must not wait. Each test renders the frame on the
// CPU after its OpenGL render could not fetch its input (kOfxStatErrMemory), as when an input texture can't be
// allocated (#1945). OpenGL rendering needs a renderer: on Linux, the tests run with Mesa's llvmpipe under Xvfb in
// the TestsOpenGLSoftware test (Tests/CMakeLists.txt), and are skipped in the Tests test, where it isn't used.
namespace {
bool
requireOpenGLRenderLock(NatronTest::ScopedOpenGLRendering& enabler)
{
    if ( !requireRenderLockPlugins() ) {
        return false;
    }
    // TestsOpenGLSoftware exists to run these tests: there, no OpenGL rendering (e.g. no X display) is a failure
    const char* softwareRenderer = std::getenv("NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER");
    if ( softwareRenderer && (std::string(softwareRenderer) == "1") &&
         ( !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering) || appPTR->getOpenGLRenderers().empty() ) ) {
        ADD_FAILURE() << "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER is set, but OpenGL rendering can't be used (is there an X display?)";

        return false;
    }
    if ( !NatronTest::requireOpenGLRendering() ) {
        return false;
    }
    if ( !enabler.isEnabled() ) {
        ADD_FAILURE() << "OpenGL rendering could not be enabled";

        return false;
    }

    return true;
}

// Waits (10 s at most) until another thread holds mutex
bool
waitUntilLocked(NATRON_NAMESPACE::QMutex& mutex)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ( mutex.tryLock() ) {
        mutex.unlock();
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }

    return true;
}

// While it exists, the pool has one OpenGL context, on its first device
class OneOpenGLContext
{
public:
    explicit OneOpenGLContext(GPUContextPool* pool)
        : _pool(pool)
        , _devices( pool->devices() )
    {
        _pool->setDevices(std::vector<int>( 1, _devices.front() ), 1);
    }

    ~OneOpenGLContext()
    {
        _pool->setDevices( _devices, appPTR->getCurrentSettings()->getMaxOpenGLContexts() );
    }

    OneOpenGLContext(const OneOpenGLContext&) = delete;
    OneOpenGLContext& operator=(const OneOpenGLContext&) = delete;

private:
    GPUContextPool* const _pool;
    const std::vector<int> _devices;
};
} // anonymous namespace

// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest)
class OfxRenderLockGPU
    : public NatronTestPlugin::NoImageLeftTest
{
};

// Generator -> X (Instance-safe) -> B (Unsafe plug-in P, OpenGL) -> U2 (P, OpenGL):
// - the render of frame 2 of B, on the CPU, holds the node lock of B, and B's action fetches the frame 102 of X with
//   P's lock released; the action of X waits until the OpenGL render of U2 could not fetch B(101);
// - the OpenGL render of frame 1 of U2 holds P's lock and the OpenGL context, and fetches the frame 101 of B, which
//   needs the node lock of B, while the render of B waits for P's lock to go on.
TEST_F(OfxRenderLockGPU, NodeLockOfAnotherNode)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr x = nodes.create(kNatronTestPluginRenderLockInstanceSafe);
    NodePtr b = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    NodePtr u2 = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, x) );
    ASSERT_TRUE( connect(x, b) );
    ASSERT_TRUE( connect(b, u2) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, u2->getCurrentOpenGLRenderSupport() );
    ASSERT_TRUE( setFetchTime(x, 102.) );
    // until the OpenGL render of U2 could not fetch B(101) (the test sets "RenderLock.Test.inRender" then)
    ASSERT_TRUE( setWaitFor(x, "Test") );
    ASSERT_TRUE( setFetchTime(b, 2.) );
    ASSERT_TRUE( setWaitFor(b, "-") );
    ASSERT_TRUE( setFetchTime(u2, 1.) );

    std::atomic<int> finished(0);
    // frame 2 of B, on the CPU: holds the node lock of B, and waits in the action of X
    RenderThread render2(b, 2., finished, false /*allowGPURendering*/);
    EXPECT_TRUE( waitForCounter("RenderLock.InstanceSafe.inRender") );
    // frame 1 of U2, with OpenGL
    RenderThread render1(u2, 1., finished);
    // its fetch of B(101) failed: let the render of frame 2 go on
    EXPECT_TRUE( waitForCounter("RenderLock.UnsafeGL.textureErrMemory") );
    NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    waitOrExit(finished, 2);
    EXPECT_TRUE( render1.join() );
    EXPECT_TRUE( render2.join() );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.waitTimeout") );
    // the OpenGL render of U2 ran, could not fetch B(101), and U2 was rendered again on the CPU, which fetched it
    EXPECT_LE( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.textureErrMemory") );
    // X(102) fetched by B, and B(101) fetched by the CPU render of U2
    EXPECT_EQ( 2, NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.InstanceSafe.fetched") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.concurrent") );
}

// Generator -> U1 (Unsafe plug-in P, OpenGL) -> U2 (P, OpenGL), as PixelsRenderedElsewhere: the OpenGL render of
// frame f of U2 holds P's lock and the OpenGL context, and fetches the frame f + 100 of U1, whose pixels the render
// of that frame (on the CPU, on another thread) has marked before it waits for P's lock. Before #1998 the OpenGL
// render waited for these pixels with P's lock held.
TEST_F(OfxRenderLockGPU, PixelsRenderedElsewhere)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr u1 = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    NodePtr u2 = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, u1) );
    ASSERT_TRUE( connect(u1, u2) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, u2->getCurrentOpenGLRenderSupport() );

    bool metElsewhere = false;
    // 250 ms to 8 s: less than the 10 s that the action of U2 waits for the test
    std::chrono::milliseconds delay(250);
    for (int attempt = 0; attempt < 6 && !metElsewhere; ++attempt, delay *= 2) {
        const double frame = 1. + attempt;
        ASSERT_TRUE( setFetchTime(u2, frame) );
        for (const char* counter : { "UnsafeGL.inRender", "InstanceSafe.inRender", "UnsafeGL.fetched", "UnsafeGL.textureErrMemory",
                                     "UnsafeGL.renderedElsewhere", "UnsafeGL.renderedByFetcher" }) {
            NatronTestPlugin::setCounter(std::string("RenderLock.") + counter, 0);
        }
        std::atomic<int> finished(0);
        // frame f, with OpenGL: holds P's lock in the action of U2, which waits until the test sets
        // "RenderLock.InstanceSafe.inRender"
        RenderThread renderF(u2, frame, finished);
        EXPECT_TRUE( waitForCounter("RenderLock.UnsafeGL.inRender") );
        // frame f + 100 of U1, on the CPU: marks its pixels, then waits for P's lock
        RenderThread renderF100(u1, frame + 100., finished, false /*allowGPURendering*/);
        std::this_thread::sleep_for(delay);
        NatronTestPlugin::setCounter("RenderLock.InstanceSafe.inRender", 1);
        waitOrExit(finished, 2);
        EXPECT_TRUE( renderF.join() );
        EXPECT_TRUE( renderF100.join() );
        // the scenario: the OpenGL render of U2 could not fetch the frame f + 100 (being rendered by the other
        // thread), and the CPU render of U2 fetched it once the other thread had rendered it
        metElsewhere = NatronTestPlugin::counter("RenderLock.UnsafeGL.renderedElsewhere") == 1 &&
                       NatronTestPlugin::counter("RenderLock.UnsafeGL.renderedByFetcher") == 0 &&
                       NatronTestPlugin::counter("RenderLock.UnsafeGL.textureErrMemory") == 1 &&
                       NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") == 1;
    }
    EXPECT_TRUE(metElsewhere) << "the render of the fetched frame never marked its pixels before it was fetched";
    EXPECT_LE( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.waitTimeout") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.concurrent") );
}

// Generator -> X (Instance-safe) -> N (Unsafe plug-in P, OpenGL) -> U2 (P, OpenGL): the OpenGL action of U2 fetches
// the frame 101 of N, rendered on the CPU (another time), whose own action fetches the frame 201 of X while another
// thread holds the node lock of X (in the action of X at frame 202, which waits until that fetch failed).
// N asks for no region of its input (see NatronTestPluginRenderLock.cpp), so only its action fetches X. The render
// of N(101) must not wait (U2 holds the OpenGL context), nor be cached without its input, nor set a persistent
// message on N: U2 renders the frame again on the CPU, which renders N(101) again once X is free.
TEST_F(OfxRenderLockGPU, RefusedWaitInAnUpstreamAction)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr x = nodes.create(kNatronTestPluginRenderLockInstanceSafe);
    NodePtr n = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    NodePtr u2 = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, x) );
    ASSERT_TRUE( connect(x, n) );
    ASSERT_TRUE( connect(n, u2) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, u2->getCurrentOpenGLRenderSupport() );
    ASSERT_TRUE( setFetchTime(x, 202.) );
    // until the OpenGL render of U2 could not fetch N(101) (the test sets "RenderLock.Test.inRender" then)
    ASSERT_TRUE( setWaitFor(x, "Test") );
    ASSERT_TRUE( setFetchTime(n, 101.) );
    ASSERT_TRUE( setWaitFor(n, "-") );
    ASSERT_TRUE( setFetchTime(u2, 1.) );

    NatronTestPlugin::PrintedMessages printed;
    std::atomic<int> finished(0);
    // frame 202 of X: holds the node lock of X in its action, until the OpenGL action of U2 runs
    RenderThread render202(x, 202., finished, false /*allowGPURendering*/);
    EXPECT_TRUE( waitForCounter("RenderLock.InstanceSafe.inRender") );
    // frame 1 of U2, with OpenGL
    RenderThread render1(u2, 1., finished);
    // its fetch of N(101) failed: let the render of frame 202 go on
    EXPECT_TRUE( waitForCounter("RenderLock.UnsafeGL.textureErrMemory") );
    NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    waitOrExit(finished, 2);
    EXPECT_TRUE( render1.join() );
    EXPECT_TRUE( render202.join() );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.InstanceSafe.waitTimeout") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.waitTimeout") );
    // the OpenGL render of U2 could not fetch N(101), and U2 was rendered again on the CPU, which fetched it
    EXPECT_LE( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.textureErrMemory") );
    // N(101) was rendered again with its input X(201), not taken from the cache without it: the fetch of X(201) by
    // N, and the fetch of N(101) by the CPU render of U2
    EXPECT_EQ( 2, NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") );
    // the refused fetch is not a failure of N
    EXPECT_FALSE( printed.hasPersistentMessage() );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.concurrent") );
}

// The OpenGL context is taken last, in the OpenGL action, after the render locks: a frame render waits for it with its
// render locks held, and a thread that holds a context waits for nothing (the tests above: the renders upstream of its
// action only try their locks). One context, held by another frame's OpenGL action (on a thread of the test):
// - the frame render of U1 (Unsafe plug-in P, OpenGL) takes the node lock of U1 and P's lock, then waits for the context
//   in its OpenGL action;
// - a CPU render of U3 (P) waits for P's lock meanwhile;
// - once the other action gives the context back, U1 renders with it, then U3. With the context taken for the whole
//   frame (before), U1's frame waited for it before its locks, and U3 rendered meanwhile.
TEST_F(OfxRenderLockGPU, FrameWaitsForTheContextAfterItsLocks)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    OneOpenGLContext oneContext(pool);
    ASSERT_EQ( 1, pool->maxContexts() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr u1 = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    NodePtr u3 = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, u1) );
    ASSERT_TRUE( connect(generator, u3) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, u1->getCurrentOpenGLRenderSupport() );

    // the other frame's OpenGL action, which holds the only context until the test gives it back
    std::promise<bool> held;
    std::promise<void> give;
    std::shared_future<void> given = give.get_future().share();
    std::thread holder([&held, given]() {
        OpenGLFrameLease frame( true, false, AbortableRenderInfo::create(false, 0) );
        OpenGLActionContext action(frame);
        held.set_value(action.context() != nullptr);
        given.wait();
    });
    struct Give
    {
        std::promise<void>& give;
        std::thread& thread;
        bool given = false;
        void now() { if (!given) { given = true; give.set_value(); thread.join(); } }
        ~Give() { now(); }
    } giveBack{give, holder};
    ASSERT_TRUE( held.get_future().get() );

    std::atomic<int> finished(0);
    RenderThread renderU1(u1, 1., finished, true, true /*isFrameRender*/);
    std::this_thread::sleep_for( std::chrono::milliseconds(300) );
    RenderThread renderU3(u3, 1., finished, false /*allowGPURendering*/);
    std::this_thread::sleep_for( std::chrono::milliseconds(300) );
    EXPECT_EQ( 0, finished.load() ) << "U1 waits for the context with P's lock, which U3 waits for";
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    giveBack.now();
    waitOrExit(finished, 2);
    EXPECT_TRUE( renderU1.join() );
    EXPECT_TRUE( renderU3.join() );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") ) << "U1 rendered with the context";
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glThreadFunctions") ) << "one thread function, on the action's thread";
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.glSpawnedThreads") )
            << "the multi-thread suite ran on the thread that holds the context";
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.concurrent") );
}

// While a thread holds an OpenGL context, the tiles of a render it does run on that thread: tile threads could wait
// for render locks or pixels of a thread that waits for the context. Generator -> TileFetcher (a CPU filter rendered
// in tiles in parallel, fully safe) -> U (Unsafe plug-in, OpenGL): the OpenGL action of U fetches a region of frame
// 101 of TileFetcher, whose middle is cached, so that the rest is rendered as several tiles, in the action.
TEST_F(OfxRenderLockGPU, TilesFetchedInAnOpenGLActionRenderOnItsThread)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginTileFetcher }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr tiles = nodes.create(kNatronTestPluginTileFetcher);
    NodePtr u = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, tiles) );
    ASSERT_TRUE( connect(tiles, u) );
    ASSERT_TRUE( setFetchTime(u, 1.) );
    ASSERT_TRUE( setWaitFor(u, "-") );
    KnobIntPtr fetchSize = std::dynamic_pointer_cast<KnobInt>( u->getKnobByName("fetchSize") );
    ASSERT_TRUE(fetchSize);
    fetchSize->setValue(512);
    // the middle of frame 101 of TileFetcher cached first (and kept: no eviction), so that the rest of the region is
    // several rectangles
    KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( tiles->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    NatronTest::ScopedMemoryPressure noEviction(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noEviction.isValid() );
    appPTR->waitForCacheThreads();
    const RectI middle(200, 200, 300, 300);
    ASSERT_TRUE( NatronTestPlugin::renderFrame(tiles, 101., false, AbortableRenderInfoPtr(), &middle) );

    NatronTestPlugin::setCounter("TileFetcher.threads", 0);
    const int tileRenders = NatronTestPlugin::counter("TileFetcher.renders");
    ASSERT_TRUE( NatronTestPlugin::renderFrame(u, 1.) );
    ASSERT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") ) << "U did not render with OpenGL";
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") );
    EXPECT_LE( 2, NatronTestPlugin::counter("TileFetcher.renders") - tileRenders ) << "not several tiles";
    EXPECT_EQ( 1, NatronTestPlugin::counter("TileFetcher.threads") ) << "the tiles were rendered on several threads";
}

// The two-frame cycle of #2687, with one OpenGL context. Generator -> N (Unsafe plug-in P2, OpenGL) -> TileFetcher (a
// CPU filter rendered in tiles in parallel, fully safe) -> G (Unsafe plug-in P, OpenGL):
// - the OpenGL render of frame 1 of G holds the context in G's action, which waits until the test lets it go on;
// - the frame render of N at frame 101, with OpenGL, takes the node lock of N and P2's lock, then waits for the
//   context (FrameWaitsForTheContextAfterItsLocks);
// - G's action then fetches a region of frame 101 of TileFetcher, whose middle is cached, so that the rest is several
//   tiles, which render N(101): they need the node lock of N.
// The tiles ran on threads of the pool, which waited for that lock: G waited for its tiles, which waited for the
// frame of N, which waited for G's context. The tiles now run on the thread that holds the context, where the renders
// upstream of the OpenGL action only try their locks: G's fetch fails, G renders the frame again on the CPU without
// the context, which N then gets.
TEST_F(OfxRenderLockGPU, TilesOfAnOpenGLActionDontWaitForAFrameThatWaitsForItsContext)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginTileFetcher }) ) {
        return;
    }
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    OneOpenGLContext oneContext(pool);
    ASSERT_EQ( 1, pool->maxContexts() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr n = nodes.create(kNatronTestPluginRenderLockUnsafeGL2);
    NodePtr tiles = nodes.create(kNatronTestPluginTileFetcher);
    NodePtr g = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, n) );
    ASSERT_TRUE( connect(n, tiles) );
    ASSERT_TRUE( connect(tiles, g) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, n->getCurrentOpenGLRenderSupport() );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, g->getCurrentOpenGLRenderSupport() );
    ASSERT_TRUE( setFetchTime(g, 1.) );
    // until the test sets "RenderLock.Test.inRender"
    ASSERT_TRUE( setWaitFor(g, "Test") );
    KnobIntPtr fetchSize = std::dynamic_pointer_cast<KnobInt>( g->getKnobByName("fetchSize") );
    ASSERT_TRUE(fetchSize);
    fetchSize->setValue(512);
    // the middle of frame 101 of TileFetcher cached first (and kept: no eviction), so that the rest of the region is
    // several rectangles
    KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( tiles->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    NatronTest::ScopedMemoryPressure noEviction(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noEviction.isValid() );
    appPTR->waitForCacheThreads();
    const RectI middle(200, 200, 300, 300);
    ASSERT_TRUE( NatronTestPlugin::renderFrame(tiles, 101., false, AbortableRenderInfoPtr(), &middle) );
    NatronTestPlugin::setCounter("TileFetcher.threads", 0);
    const int tileRenders = NatronTestPlugin::counter("TileFetcher.renders");
    // (the render of the middle may render N with OpenGL)
    NatronTestPlugin::setCounter("RenderLock.UnsafeGL2.glRenders", 0);

    std::atomic<int> finished(0);
    // frame 1 of G, with OpenGL: holds the context in its action
    RenderThread renderG(g, 1., finished, true, true /*isFrameRender*/);
    EXPECT_TRUE( waitForCounter("RenderLock.UnsafeGL.inRender") );
    // frame 101 of N, with OpenGL: takes its locks, then waits for the context
    RenderThread renderN(n, 101., finished, true, true /*isFrameRender*/);
    EXPECT_TRUE( waitUntilLocked( n->getRenderInstancesSharedMutex() ) ) << "N did not take its node lock";
    EXPECT_EQ( 0, finished.load() ) << "N waits for the context with its locks, G for the test";
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL2.glRenders") );
    NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    waitOrExit(finished, 2);
    EXPECT_TRUE( renderG.join() );
    EXPECT_TRUE( renderN.join() );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.waitTimeout") );
    // G's OpenGL render could not fetch TileFetcher(101) without waiting, and G rendered the frame again on the CPU,
    // which fetched it
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.textureErrMemory") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") );
    EXPECT_LE( 2, NatronTestPlugin::counter("TileFetcher.renders") - tileRenders ) << "not several tiles";
    // N rendered with the context once G gave it back
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL2.glRenders") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL2.overlap") );
}

namespace {
// Waits (10 s at most) until another thread holds lock for writing, or waits for it: a thread that doesn't hold it
// for reading can then no longer read it
bool
waitUntilWriterWaits(NATRON_NAMESPACE::QRecursiveReadWriteLock* lock)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ( lock->tryLockForRead() ) {
        lock->unlock();
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }

    return true;
}

// #2701, with one OpenGL context. Generator -> G1 (Unsafe plug-in P2, OpenGL) -> E (Unsafe plug-in P, CPU) -> Y (Unsafe
// plug-in P', OpenGL); E and Y ask for no region of their input, so that only their actions fetch it:
// - the OpenGL render of frame 1 of Y holds the context in Y's action, which waits until the test lets it go on;
// - the frame render X of E at frame 5, on the CPU, holds E's clip preferences for reading in E's action, which
//   fetches G1(5) ("fetchOffset" 0: OpenGL renders only the frame of the render that fetches it): its OpenGL action
//   waits for the context;
// - another thread (the main thread, after a parameter change) refreshes the metadata of E: it waits for the write
//   lock of E's clip preferences, behind X;
// - Y's action fetches E(101): E's actions take E's clip preferences for reading, behind the waiting writer.
// Y waited for the writer, which waited for X, which waited for Y's context. Upstream of an OpenGL action, the clip
// preferences are now only tried: Y's fetch fails, Y renders the frame again on the CPU without the context.
// With cacheActionsOfE, the RoD and identity of E(101) are in its actions cache, as when a viewer has computed them:
// the first action of E that the fetch runs is then Get Frames Needed, whose refusal must not be a failure of E, nor
// be cached as an empty result. With yNeedsOpenGL, Y is RenderLockUnsafeGLNeeded, which can't render on the CPU: its
// frame fails, for this render only, without a persistent message (not "ran out of GPU memory").
void
clipPreferencesUpstreamOfAnOpenGLAction(bool cacheActionsOfE,
                                        bool yNeedsOpenGL = false)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    // after OpenGL: the plug-in scan doesn't offer a plug-in that needs OpenGL without a usable OpenGL renderer at
    // startup, as in the Tests entry of ctest, which runs every test without the software renderer
    if ( yNeedsOpenGL && !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginRenderLockUnsafeGLNeeded }) ) {
        return;
    }
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    OneOpenGLContext oneContext(pool);
    ASSERT_EQ( 1, pool->maxContexts() );

    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr g1 = nodes.create(kNatronTestPluginRenderLockUnsafeGL2);
    NodePtr e = nodes.create(kNatronTestPluginRenderLockUnsafe);
    NodePtr y = nodes.create(yNeedsOpenGL ? kNatronTestPluginRenderLockUnsafeGLNeeded : kNatronTestPluginRenderLockUnsafeGL);
    const std::string yCounter = std::string("RenderLock.") + (yNeedsOpenGL ? "UnsafeGLNeeded" : "UnsafeGL");
    ASSERT_TRUE( connect(generator, g1) );
    ASSERT_TRUE( connect(g1, e) );
    ASSERT_TRUE( connect(e, y) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, g1->getCurrentOpenGLRenderSupport() );
    ASSERT_EQ( yNeedsOpenGL ? ePluginOpenGLRenderSupportNeeded : ePluginOpenGLRenderSupportYes, y->getCurrentOpenGLRenderSupport() );
    ASSERT_TRUE( setFetchTime(e, 5.) );
    // E's action waits until the test sets "RenderLock.Go.inRender"
    ASSERT_TRUE( setWaitFor(e, "Go") );
    KnobBoolPtr noRoI = std::dynamic_pointer_cast<KnobBool>( e->getKnobByName("noRoI") );
    ASSERT_TRUE(noRoI);
    noRoI->setValue(true);
    KnobDoublePtr fetchOffset = std::dynamic_pointer_cast<KnobDouble>( e->getKnobByName("fetchOffset") );
    ASSERT_TRUE(fetchOffset);
    fetchOffset->setValue(0.);
    ASSERT_TRUE( setFetchTime(y, 1.) );
    // Y's action waits until the test sets "RenderLock.Test.inRender"
    ASSERT_TRUE( setWaitFor(y, "Test") );
    NatronTestPlugin::setCounter("RenderLock.Go.inRender", 0);
    EffectInstancePtr effectE = e->getEffectInstance();
    ASSERT_TRUE(effectE);
    NATRON_NAMESPACE::QRecursiveReadWriteLock* preferencesE = effectE->getClipPreferencesLock();
    ASSERT_TRUE(preferencesE);
    if (cacheActionsOfE) {
        RectD rod;
        ASSERT_EQ( eStatusOK, effectE->getRegionOfDefinition_public(effectE->getHash(), 101., RenderScale::identity, ViewIdx(0), &rod,
                                                                    nullptr) );
        double inputTime;
        ViewIdx inputView;
        int inputNb;
        EXPECT_FALSE( effectE->isIdentity_public(true, effectE->getHash(), 101., RenderScale::identity,
                                                 rod.toPixelEnclosing(0, effectE->getAspectRatio(-1) ), ViewIdx(0), &inputTime, &inputView,
                                                 &inputNb) );
    }

    NatronTestPlugin::PrintedMessages printed;
    std::list<LogEntry> logBefore;
    appPTR->getErrorLog_mt_safe(&logBefore);
    // the renders of frame yTime of Y and xTime of E, as above; returns whether Y's frame rendered
    const auto contendedRender = [&](double yTime,
                                     double xTime) -> bool {
        for (const char * counter : { "RenderLock.Go.inRender", "RenderLock.Test.inRender", "RenderLock.Unsafe.inRender" }) {
            NatronTestPlugin::setCounter(counter, 0);
        }
        NatronTestPlugin::setCounter(yCounter + ".inRender", 0);
        EXPECT_TRUE( setFetchTime(y, yTime) );
        EXPECT_TRUE( setFetchTime(e, xTime) );
        const int gl2Renders = NatronTestPlugin::counter("RenderLock.UnsafeGL2.glRenders");
        std::atomic<int> finished(0);
        // frame yTime of Y (1), with OpenGL: holds the context in its action
        RenderThread renderY(y, yTime, finished, true, true /*isFrameRender*/);
        EXPECT_TRUE( waitForCounter( (yCounter + ".inRender").c_str() ) );
        // frame xTime of E (5): in E's action, fetches G1(xTime), whose OpenGL action waits for the context, with G1's
        // node lock held
        RenderThread renderX(e, xTime, finished, true, true /*isFrameRender*/);
        EXPECT_TRUE( waitForCounter("RenderLock.Unsafe.inRender") );
        NatronTestPlugin::setCounter("RenderLock.Go.inRender", 1);
        EXPECT_TRUE( waitUntilLocked( g1->getRenderInstancesSharedMutex() ) ) << "X renders G1(" << xTime << ")";
        EXPECT_EQ( 0, finished.load() ) << "X waits for the context in E's action, Y for the test";
        EXPECT_EQ( gl2Renders, NatronTestPlugin::counter("RenderLock.UnsafeGL2.glRenders") );
        // the metadata of E refreshed on another thread: waits for X
        std::atomic<bool> refreshed(false);
        std::thread writer([effectE, &refreshed, &finished]() {
            effectE->setDefaultMetadata();
            refreshed = true;
            ++finished;
        });
        EXPECT_TRUE( waitUntilWriterWaits(preferencesE) );
        EXPECT_FALSE(refreshed) << "the metadata refresh doesn't wait for X";
        // Y's action fetches E(yTime + 100)
        NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
        waitOrExit(finished, 3);
        writer.join();
        EXPECT_TRUE( renderX.join() );

        return renderY.join();
    };
    // the entries of the error log for Y since the test started, with their messages
    const auto yLogEntries = [&logBefore, &y]() {
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        std::list<QString> entries;
        std::size_t i = 0;
        for (const LogEntry& entry : log) {
            if ( ( i++ >= logBefore.size() ) && ( entry.context == QString::fromUtf8( y->getFullyQualifiedName().c_str() ) ) ) {
                entries.push_back(entry.message);
            }
        }

        return entries;
    };
    EXPECT_EQ( !yNeedsOpenGL, contendedRender(1., 5.) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.waitTimeout") );
    EXPECT_EQ( 0, NatronTestPlugin::counter(yCounter + ".waitTimeout") );
    // Y's OpenGL render could not fetch E(101) without waiting, and Y rendered the frame again on the CPU, which
    // fetched it (or, if Y needs OpenGL, the frame failed)
    EXPECT_EQ( 1, NatronTestPlugin::counter(yCounter + ".glRenders") );
    EXPECT_EQ( 1, NatronTestPlugin::counter(yCounter + ".textureErrMemory") );
    EXPECT_EQ( yNeedsOpenGL ? 0 : 1, NatronTestPlugin::counter(yCounter + ".fetched") );
    // G1(5) rendered with the context once Y gave it back, and fetched by E: X(5), then E(101) for the CPU render of Y,
    // which fetches nothing (its fetch time is 5)
    EXPECT_LE( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL2.glRenders") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.Unsafe.fetched") );
    EXPECT_EQ( yNeedsOpenGL ? 0 : 1, renders("Unsafe", 101) ) << "E(101) rendered once, by the CPU render of Y";
    // every Begin Sequence Render action has its End
    EXPECT_EQ( NatronTestPlugin::counter("RenderLock.Unsafe.beginSequence"), NatronTestPlugin::counter("RenderLock.Unsafe.endSequence") );
    EXPECT_EQ( NatronTestPlugin::counter(yCounter + ".beginSequence"), NatronTestPlugin::counter(yCounter + ".endSequence") );
    EXPECT_FALSE( printed.hasPersistentMessage() ) << "no persistent message on Y nor E";
    // the error log says why the frame of Y is missing, if it is
    std::list<QString> yEntries = yLogEntries();
    EXPECT_EQ(yNeedsOpenGL ? 1u : 0u, yEntries.size()) << "the error log entries of Y";
    for (const QString& message : yEntries) {
        EXPECT_TRUE( message.startsWith( QString::fromUtf8("Frame 1 was not rendered: this node can only render with OpenGL") ) )
                << message.toStdString();
    }
    if (yNeedsOpenGL) {
        // once until a frame of Y renders: the next frame that fails adds no entry
        EXPECT_FALSE( contendedRender(2., 6.) );
        EXPECT_EQ( 1u, yLogEntries().size() ) << "the error log entries of Y, after a second frame that was not rendered";
        // a frame of Y that renders, with no wait and no fetch
        ASSERT_TRUE( setWaitFor(y, "-") );
        ASSERT_TRUE( setFetchTime(y, -1.) );
        EXPECT_TRUE( NatronTestPlugin::renderFrame(y, 3., true, AbortableRenderInfoPtr(), nullptr, 0, true, true /*isFrameRender*/) );
        ASSERT_TRUE( setWaitFor(y, "Test") );
        // then a frame that fails adds one
        EXPECT_FALSE( contendedRender(4., 7.) );
        yEntries = yLogEntries();
        EXPECT_EQ( 2u, yEntries.size() ) << "the error log entries of Y, after a frame of Y rendered";
        EXPECT_TRUE( !yEntries.empty() && yEntries.back().startsWith( QString::fromUtf8("Frame 4 was not rendered") ) );
    }
    // the refused Get Frames Needed was not cached: E(101) asks for the frame 101 of its input again
    FramesNeededMap framesNeeded = effectE->getFramesNeeded_public(effectE->getHash(), 101., ViewIdx(0), 0);
    EXPECT_EQ( 1u, framesNeeded.size() );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.overlap") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.concurrent") );
}
} // anonymous namespace

TEST_F(OfxRenderLockGPU, ClipPreferencesUpstreamOfAnOpenGLActionWithAWriterWaiting)
{
    clipPreferencesUpstreamOfAnOpenGLAction(false);
}

TEST_F(OfxRenderLockGPU, ClipPreferencesUpstreamOfAnOpenGLActionWithItsRoDCached)
{
    clipPreferencesUpstreamOfAnOpenGLAction(true);
}

TEST_F(OfxRenderLockGPU, ClipPreferencesUpstreamOfAnOpenGLActionThatNeedsOpenGL)
{
    clipPreferencesUpstreamOfAnOpenGLAction(false, true /*yNeedsOpenGL*/);
}

// #2701, the OpenGL effect's own clip preferences. Generator -> Y (Unsafe plug-in, OpenGL): the OpenGL render of
// frame 1 of Y waits in its render action until the test lets it go on, while another thread refreshes the metadata of
// Y (a parameter of Y changed during its render): the writer waits for the render action. In the OpenGL action, Y's
// actions only try the lock: its End Sequence Render action, after the render action, was refused behind the writer,
// and the render failed ("out of memory") with a Begin Sequence Render action and no End. The render now holds Y's
// clip preferences from before its context to the end of its OpenGL action (renderRoI()), and from its first action to
// its End Sequence Render action (renderRoIInternal()), so that its actions take them again at once: the render works
// with OpenGL, and the writer refreshes the metadata after it.
TEST_F(OfxRenderLockGPU, OwnClipPreferencesOfAnOpenGLActionWithAWriterWaiting)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr y = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, y) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, y->getCurrentOpenGLRenderSupport() );
    ASSERT_TRUE( setFetchTime(y, 1.) );
    // Y's action waits until the test sets "RenderLock.Test.inRender"
    ASSERT_TRUE( setWaitFor(y, "Test") );
    EffectInstancePtr effectY = y->getEffectInstance();
    ASSERT_TRUE(effectY);
    NATRON_NAMESPACE::QRecursiveReadWriteLock* preferencesY = effectY->getClipPreferencesLock();
    ASSERT_TRUE(preferencesY);

    NatronTestPlugin::PrintedMessages printed;
    std::atomic<int> finished(0);
    RenderThread renderY(y, 1., finished, true, true /*isFrameRender*/);
    EXPECT_TRUE( waitForCounter("RenderLock.UnsafeGL.inRender") );
    std::atomic<bool> refreshed(false);
    std::thread writer([effectY, &refreshed, &finished]() {
        effectY->setDefaultMetadata();
        refreshed = true;
        ++finished;
    });
    EXPECT_TRUE( waitUntilWriterWaits(preferencesY) );
    EXPECT_FALSE(refreshed) << "the metadata refresh doesn't wait for the render action of Y";
    NatronTestPlugin::setCounter("RenderLock.Test.inRender", 1);
    waitOrExit(finished, 2);
    writer.join();
    EXPECT_TRUE( renderY.join() );
    EXPECT_TRUE(refreshed);
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.waitTimeout") );
    // rendered with OpenGL, which fetched its input
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.textureErrMemory") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") );
    EXPECT_EQ( 1, renders("UnsafeGL", 1) );
    EXPECT_LE( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.beginSequence") );
    EXPECT_EQ( NatronTestPlugin::counter("RenderLock.UnsafeGL.beginSequence"), NatronTestPlugin::counter("RenderLock.UnsafeGL.endSequence") );
    EXPECT_FALSE( printed.hasPersistentMessage() );
}

// The same, with the writer waiting when the OpenGL render of Y starts, after the actions that it runs on the CPU (the
// request pass, and the render of its input): Generator -> X (Unsafe) -> Y (Unsafe, OpenGL, with an input RoI, so that
// Natron renders X(1) before Y's OpenGL action). The render of X(1) waits until the test lets it go on; meanwhile a thread holds Y's clip preferences
// for reading (as an action of Y would), and the writer waits behind it. The OpenGL render of Y now waits for the
// writer before it takes the context (renderRoI()), then renders with OpenGL. With one OpenGL context, the test
// checks that the context is free while Y waits (a wait with the context held is the #2701 hazard itself). (Only tried from its first action in
// renderRoIInternal(), the lock was refused, and the render failed. Waiting before the context doesn't deadlock: the
// render holds no context yet, and the writer waits only for the readers.)
TEST_F(OfxRenderLockGPU, OpenGLRenderWaitsForAWriterOfItsClipPreferencesBeforeItsContext)
{
    NatronTest::ScopedOpenGLRendering enabler;
    if ( !requireOpenGLRenderLock(enabler) ) {
        return;
    }
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    OneOpenGLContext oneContext(pool);
    ASSERT_EQ( 1, pool->maxContexts() );
    // whether the one context is free: the test thread gets it (without waiting) and gives it back
    const char otherFrame = 0;
    const auto contextIsFree = [pool, &otherFrame]() {
        int device = -1;
        OFX::Host::OpenGL::Context* c = pool->acquire(&otherFrame, &device, false);
        if (c) {
            pool->release(&otherFrame, device);
        }

        return c != nullptr;
    };
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr x = nodes.create(kNatronTestPluginRenderLockUnsafe);
    NodePtr y = nodes.create(kNatronTestPluginRenderLockUnsafeGL);
    ASSERT_TRUE( connect(generator, x) );
    ASSERT_TRUE( connect(x, y) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, y->getCurrentOpenGLRenderSupport() );
    // X's action at frame 1 waits until the test sets "RenderLock.Go.inRender"
    ASSERT_TRUE( setFetchTime(x, 1.) );
    ASSERT_TRUE( setWaitFor(x, "Go") );
    NatronTestPlugin::setCounter("RenderLock.Go.inRender", 0);
    ASSERT_TRUE( setFetchTime(y, 1.) );
    ASSERT_TRUE( setWaitFor(y, "-") );
    KnobBoolPtr inputRoI = std::dynamic_pointer_cast<KnobBool>( y->getKnobByName("inputRoI") );
    ASSERT_TRUE(inputRoI);
    inputRoI->setValue(true);
    EffectInstancePtr effectY = y->getEffectInstance();
    ASSERT_TRUE(effectY);
    NATRON_NAMESPACE::QRecursiveReadWriteLock* preferencesY = effectY->getClipPreferencesLock();
    ASSERT_TRUE(preferencesY);

    NatronTestPlugin::PrintedMessages printed;
    std::atomic<int> finished(0);
    RenderThread renderY(y, 1., finished, true, true /*isFrameRender*/);
    // Y renders its input X(1) before its OpenGL action
    EXPECT_TRUE( waitForCounter("RenderLock.Unsafe.inRender") );
    std::atomic<bool> reading(false);
    std::atomic<bool> stopReading(false);
    std::thread reader([preferencesY, &reading, &stopReading]() {
        preferencesY->lockForRead();
        reading = true;
        while (!stopReading) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }
        preferencesY->unlock();
    });
    while (!reading) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
    std::atomic<bool> refreshed(false);
    std::thread writer([effectY, &refreshed, &finished]() {
        effectY->setDefaultMetadata();
        refreshed = true;
        ++finished;
    });
    EXPECT_TRUE( waitUntilWriterWaits(preferencesY) );
    NatronTestPlugin::setCounter("RenderLock.Go.inRender", 1);
    // X(1) goes on, fetches its input and ends: Y goes on to its OpenGL render
    EXPECT_TRUE( waitForCounter("RenderLock.Unsafe.fetched") ) << "X(1) did not fetch its input";
    // Y waits for the writer, which waits for the reader: Y doesn't end meanwhile (a refused render would end at once)
    const std::chrono::steady_clock::time_point until = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while ( (finished == 0) && (std::chrono::steady_clock::now() < until) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
    EXPECT_EQ( 0, finished.load() ) << "the OpenGL render of Y did not wait for the writer";
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_TRUE( contextIsFree() ) << "the OpenGL render of Y waits for the writer with the context held";
    stopReading = true;
    reader.join();
    waitOrExit(finished, 2);
    writer.join();
    EXPECT_TRUE( renderY.join() );
    EXPECT_TRUE(refreshed);
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.Unsafe.waitTimeout") );
    // rendered with OpenGL, which fetched its input
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.glRenders") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RenderLock.UnsafeGL.textureErrMemory") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RenderLock.UnsafeGL.fetched") );
    EXPECT_EQ( 1, renders("UnsafeGL", 1) );
    EXPECT_EQ( NatronTestPlugin::counter("RenderLock.UnsafeGL.beginSequence"), NatronTestPlugin::counter("RenderLock.UnsafeGL.endSequence") );
    EXPECT_FALSE( printed.hasPersistentMessage() );
}
