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
#include <cstdlib>
#include <chrono>
#include <future>
#include <memory>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QThread>

#include "Engine/GenericSchedulerThread.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {

// Works until it is aborted, then takes a while to finish, like a render that must clean up.
class SlowAbortThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<bool> finished{false};

    virtual ~SlowAbortThread() OVERRIDE FINAL
    {
        quitThread(false);
        wait();
    }

private:
    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        started = true;
        ThreadStateEnum state;
        while ( ( state = resolveState() ) == eThreadStateActive ) {
            QThread::msleep(1);
        }
        QThread::msleep(200);
        finished = true;

        return state;
    }
};

// the test threads set their member started when their task starts
template <typename Thread>
bool
waitUntilStarted(const Thread& thread)
{
    for (int i = 0; i < 5000 && !thread.started; ++i) {
        QThread::msleep(1);
    }

    return thread.started;
}

// Once its task is aborted (quitThread() aborts it too), asks the main thread to run executeOnMainThread() and waits for
// it, as the viewer schedulers do with the frame they display (ViewerCurrentFrameRequestScheduler,
// ViewerDisplayScheduler)
class MainThreadRequestThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<int>* executed;
    std::atomic<bool> executedOnMainThread{true};
    // what requestExecutionOnMainThread() returned: false if the request was dropped
    std::atomic<bool>* requestRan;

    MainThreadRequestThread(std::atomic<int>* executedCount,
                            std::atomic<bool>* requestRanFlag)
        : executed(executedCount)
        , requestRan(requestRanFlag)
    {
    }

    virtual ~MainThreadRequestThread() OVERRIDE FINAL
    {
        stopThreadBeforeDestruction();
    }

private:
    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        started = true;
        for (int i = 0; i < 5000 && !isBeingAborted(); ++i) {
            QThread::msleep(1);
        }
        // the main thread is then most likely blocked in its wait
        QThread::msleep(50);
        *requestRan = requestExecutionOnMainThread( std::make_shared<GenericThreadExecOnMainThreadArgs>() );

        return resolveState();
    }

    virtual void executeOnMainThread(const GenericThreadExecOnMainThreadArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        if ( QThread::currentThread() != qApp->thread() ) {
            executedOnMainThread = false;
        }
        ++*executed;
    }
};

} // anon namespace

// waitForAbortToComplete_enforce_blocking() returned at once, before the abort was processed (#1617)
TEST(GenericSchedulerThread, WaitForAbortWaits)
{
    SlowAbortThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );

    ASSERT_TRUE( thread.abortThreadedTask() );
    // False only if the task finished before the wait started (on a loaded machine): then the abort request
    // may not be cleared yet
    bool waited = thread.waitForAbortToComplete_enforce_blocking();
    EXPECT_TRUE(thread.finished);
    if (waited) {
        EXPECT_FALSE( thread.isBeingAborted() );
    }
}

// quitThread() aborts the active task; the thread then stops: a thread waiting for that abort must be woken
TEST(GenericSchedulerThread, WaitForAbortReturnsWhenThreadQuits)
{
    SlowAbortThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );

    ASSERT_TRUE( thread.quitThread(false) );
    std::future<bool> waited = std::async(std::launch::async, [&thread] {
        return thread.waitForAbortToComplete_enforce_blocking();
    });
    if (waited.wait_for( std::chrono::seconds(10) ) != std::future_status::ready) {
        // Only on a regression: the waiter can never return, so don't hang the whole test binary
        ADD_FAILURE() << "waitForAbortToComplete_enforce_blocking() did not return after the thread quit";
        std::abort();
    }
    EXPECT_TRUE( waited.get() );
    EXPECT_TRUE(thread.finished);
    EXPECT_FALSE( thread.isBeingAborted() );
}

// The main thread waits for a scheduler thread to quit (Project::reset(), through Node::quitAnyProcessing_blocking())
// while that thread waits in requestExecutionOnMainThread() for the main thread: the wait runs the request, which the
// main thread, blocked, would otherwise never run
TEST(GenericSchedulerThread, WaitForQuitOnMainThreadRunsMainThreadRequest)
{
    std::atomic<int> executed{0};
    std::atomic<bool> requestRan{false};
    MainThreadRequestThread thread(&executed, &requestRan);

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );

    ASSERT_TRUE( thread.quitThread(false) );
    {
        NatronTest::Watchdog watchdog("waitForThreadToQuit_enforce_blocking() on the main thread");
        EXPECT_TRUE( thread.waitForThreadToQuit_enforce_blocking() );
    }
    EXPECT_EQ(executed, 1);
    EXPECT_TRUE(requestRan);
    EXPECT_TRUE(thread.executedOnMainThread);
    // the queued request, delivered now, finds nothing left to run
    QCoreApplication::sendPostedEvents();
    EXPECT_EQ(executed, 1);
}

// The same while the scheduler is destroyed on the main thread (stopThreadBeforeDestruction()): the destructor drops the
// request, since what it works on may be destroyed too (a viewer scheduler's viewer), and the thread stops
TEST(GenericSchedulerThread, DestroyOnMainThreadDropsMainThreadRequest)
{
    std::atomic<int> executed{0};
    std::atomic<bool> requestRan{true};
    std::unique_ptr<MainThreadRequestThread> thread( new MainThreadRequestThread(&executed, &requestRan) );

    ASSERT_TRUE( thread->startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(*thread) );

    {
        NatronTest::Watchdog watchdog("The destructor of a scheduler thread on the main thread");
        thread.reset();
    }
    EXPECT_EQ(executed, 0);
    EXPECT_FALSE(requestRan);
    QCoreApplication::sendPostedEvents();
    EXPECT_EQ(executed, 0);
}

// The same while the main thread waits for an abort (waitForAbortToComplete_enforce_blocking())
TEST(GenericSchedulerThread, WaitForAbortOnMainThreadRunsMainThreadRequest)
{
    std::atomic<int> executed{0};
    std::atomic<bool> requestRan{false};
    MainThreadRequestThread thread(&executed, &requestRan);

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );

    ASSERT_TRUE( thread.abortThreadedTask() );
    {
        NatronTest::Watchdog watchdog("waitForAbortToComplete_enforce_blocking() on the main thread");
        EXPECT_TRUE( thread.waitForAbortToComplete_enforce_blocking() );
    }
    EXPECT_EQ(executed, 1);
    EXPECT_TRUE(requestRan);
    EXPECT_TRUE(thread.executedOnMainThread);
    QCoreApplication::sendPostedEvents();
    EXPECT_EQ(executed, 1);
}
