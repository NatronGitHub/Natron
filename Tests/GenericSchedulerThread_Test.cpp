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
#include <thread>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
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

// Its task ignores aborts and quits until it is released, like a long render: a quit stays pending meanwhile.
// Records whether a quit without restarts reached the subclass (onQuitRequested()).
class BusyThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<bool> release{false};
    std::atomic<bool> quitWithoutRestartsPassedOn{false};
    // the calls of onQueuedTasksDropped()
    std::atomic<int> droppedNotices{0};
    // the tasks run
    std::atomic<int> tasksRun{0};
    // the task ends Idle, without the last resolveState() check (allowed, see threadLoopOnce())
    std::atomic<bool> endIdle{false};

    virtual ~BusyThread() OVERRIDE FINAL
    {
        release = true;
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
        ++tasksRun;
        while (!release) {
            QThread::msleep(1);
        }

        return endIdle ? eThreadStateIdle : eThreadStateActive;
    }

    virtual void onQuitRequested(bool allowRestarts) OVERRIDE FINAL
    {
        if (!allowRestarts) {
            quitWithoutRestartsPassedOn = true;
        }
    }

    virtual void onQueuedTasksDropped() OVERRIDE FINAL
    {
        ++droppedNotices;
    }
};

// Its tasks end at once; counts them.
class QuickThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<int> tasksRun{0};

    virtual ~QuickThread() OVERRIDE FINAL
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
        ++tasksRun;

        return eThreadStateActive;
    }
};

// Whether pred() became true within 10 s, yielding between the checks
template <typename Pred>
bool
waitFor10s(Pred pred)
{
    QElapsedTimer timer;
    timer.start();
    while ( !pred() ) {
        if (timer.elapsed() > 10000) {
            return false;
        }
        QThread::yieldCurrentThread();
    }

    return true;
}

// Its first task waits for a quit, then, once resolveState() has stopped the thread, goes on until the test opens its
// gate (openGate()) before it returns, as OutputSchedulerThread's stopRender() does (it waits for its render threads,
// then calls the plug-ins and the Python callbacks): the test makes its calls in that window, which lasts as long as
// it needs. With selfStart, the thread starts a task on itself in that window. The next tasks only count. The gate
// opens by itself after 10 s (gateTimedOut), so that a test whose call blocks until the stop is over fails instead of
// hanging.
class StoppingThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<bool> stoppingNow{false};
    // the first task has left the stop window: the gate opened, or timed out
    std::atomic<bool> leftStop{false};
    std::atomic<bool> gateTimedOut{false};
    std::atomic<bool> selfStart{false};
    std::atomic<bool> selfStartAccepted{false};
    std::atomic<int> tasksRun{0};
    // the quits passed on to the subclass (onQuitRequested()), and the allowRestarts of the last one
    std::atomic<int> quitsPassedOn{0};
    std::atomic<bool> lastQuitPassedOnAllowedRestarts{true};
    // the calls of onQueuedTasksDropped()
    std::atomic<int> droppedNotices{0};

    virtual ~StoppingThread() OVERRIDE FINAL
    {
        openGate();
        quitThread(false);
        wait();
    }

    void openGate()
    {
        gateOpen = true;
    }

private:
    std::atomic<bool> gateOpen{false};

    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        if (++tasksRun > 1) {
            return eThreadStateActive;
        }
        started = true;
        ThreadStateEnum state = resolveState();
        while (state != eThreadStateStopped) {
            QThread::msleep(1);
            state = resolveState();
        }
        stoppingNow = true;
        if (selfStart) {
            selfStartAccepted = startTask( std::make_shared<GenericThreadStartArgs>() );
        }
        gateTimedOut = !waitFor10s([this]() { return (bool)gateOpen; });
        leftStop = true;

        return state;
    }

    virtual void onQuitRequested(bool allowRestarts) OVERRIDE FINAL
    {
        lastQuitPassedOnAllowedRestarts = allowRestarts;
        ++quitsPassedOn;
    }

    virtual void onQueuedTasksDropped() OVERRIDE FINAL
    {
        ++droppedNotices;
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

// Once its task is aborted (quitThread() aborts it too), or at once if requestAtOnce, asks the main thread to run
// executeOnMainThread() and waits for it, as the viewer schedulers do with the frame they display
// (ViewerCurrentFrameRequestScheduler, ViewerDisplayScheduler)
class MainThreadRequestThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<int>* executed;
    std::atomic<bool> executedOnMainThread{true};
    // what requestExecutionOnMainThread() returned: false if the request was dropped
    std::atomic<bool>* requestRan;

    const bool requestAtOnce;

    MainThreadRequestThread(std::atomic<int>* executedCount,
                            std::atomic<bool>* requestRanFlag,
                            bool requestAtOnceFlag = false)
        : executed(executedCount)
        , requestRan(requestRanFlag)
        , requestAtOnce(requestAtOnceFlag)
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
        if (!requestAtOnce) {
            for (int i = 0; i < 5000 && !isBeingAborted(); ++i) {
                QThread::msleep(1);
            }
            // the main thread is then most likely blocked in its wait
            QThread::msleep(50);
        }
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

// Waits until done() or until timeoutMs have passed; returns done(). done() is not called again once it returned true:
// the threads use it to call resolveState(), which takes a quit only once
template <typename Done>
bool
waitUntil(Done done,
          int timeoutMs)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

    for (;; ) {
        if ( done() ) {
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        QThread::msleep(1);
    }
}

// Runs a task P that ends when told to, then tasks T that record whether they were aborted (#3054)
class TaskEndThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<bool> endTask{false};
    // P ends without run()'s last check (it returns idle), as if the abort came after that check
    std::atomic<bool> endWithoutTheLastCheck{false};
    std::atomic<int> laterTasksStarted{0};
    std::atomic<int> laterTasksAborted{0};
    std::atomic<int> laterTasksDone{0};

    virtual ~TaskEndThread() OVERRIDE FINAL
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
        if (!started) {
            // the first task, P: it ends, not aborted, when the test says so
            started = true;
            waitUntil([this] { return endTask.load(); }, 10000);

            return endWithoutTheLastCheck ? eThreadStateIdle : eThreadStateActive;
        }
        // a later task, T: it runs for 300 ms, unless it is aborted
        ++laterTasksStarted;
        ThreadStateEnum state = eThreadStateActive;
        waitUntil([this, &state] { return ( state = resolveState() ) != eThreadStateActive; }, 300);
        if (state == eThreadStateAborted) {
            ++laterTasksAborted;
        }
        ++laterTasksDone;

        return state;
    }
};

// The state of the #3054 test for its hook
struct AbortRace
{
    TaskEndThread* thread = nullptr;
    std::future<bool> startedLaterTask; // the startTask() of T by another thread
};

std::atomic<AbortRace*> gAbortRace(nullptr);

// Called by abortThreadedTask() once it has read the state of the thread (active, running P): lets P end, then
// another thread start T, as if they did both just before the abort requested it, as far as the abort lets them. On
// the fixed code the abort holds the mutexes that they need, so the two waits run to their timeouts (650 ms)
void
letTheTaskEndAndTheNextStart(GenericSchedulerThread* thread)
{
    AbortRace* race = gAbortRace.load();

    if ( !race || (thread != race->thread) ) {
        return;
    }
    TaskEndThread* t = race->thread;
    t->endTask = true;
    // the thread goes idle after P, unless the abort holds the mutexes it needs for that
    waitUntil([t] { return t->getThreadState() != GenericSchedulerThread::eThreadStateActive; }, 300);
    // and resets abortRequested
    QThread::msleep(50);
    race->startedLaterTask = std::async(std::launch::async, [t] {
        return t->startTask( std::make_shared<GenericThreadStartArgs>() );
    });
    // T starts, unless the abort holds the mutexes that startTask() needs
    waitUntil([t] { return t->laterTasksStarted > 0; }, 300);
}

// Holds run() in its first tasksQueueBehaviour() call, before the thread takes its first task (its state is then
// still stopped), until the test releases it; its tasks run for 100 ms, unless they are aborted
class StartingThread final
    : public GenericSchedulerThread
{
public:
    mutable std::atomic<bool> holding{false};
    std::atomic<bool> release{false};
    std::atomic<int> tasksDone{0};
    std::atomic<int> tasksAborted{0};

    virtual ~StartingThread() OVERRIDE FINAL
    {
        release = true;
        stopThreadBeforeDestruction();
    }

private:
    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        if ( !holding.exchange(true) ) {
            waitUntil([this] { return release.load(); }, 10000);
        }

        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        ThreadStateEnum state = eThreadStateActive;
        waitUntil([this, &state] { return ( state = resolveState() ) != eThreadStateActive; }, 100);
        if (state == eThreadStateAborted) {
            ++tasksAborted;
        }
        ++tasksDone;

        return state;
    }
};

// Holds run() in its first tasksQueueBehaviour() call, before the thread takes its first task (its state is then still
// stopped), while *hold is true; sets *quitRequested when it is asked to quit; its destructor records in
// *finishedAfterStop whether the thread had finished once stopThreadBeforeDestruction() returned. The flags live in the
// test, as the thread, and the test thread that releases it, may still run when this object is gone.
class SlowStartThread final
    : public GenericSchedulerThread
{
public:
    mutable std::atomic<bool> holding{false};

    SlowStartThread(const std::atomic<bool>* holdFlag,
                    std::atomic<bool>* quitRequestedFlag,
                    std::atomic<bool>* finishedAfterStopFlag)
        : hold(holdFlag)
        , quitRequested(quitRequestedFlag)
        , finishedAfterStop(finishedAfterStopFlag)
    {
    }

    virtual ~SlowStartThread() OVERRIDE FINAL
    {
        stopThreadBeforeDestruction();
        *finishedAfterStop = isFinished();
    }

private:
    const std::atomic<bool>* const hold;
    std::atomic<bool>* const quitRequested;
    std::atomic<bool>* const finishedAfterStop;

    virtual void onQuitRequested(bool /*allowRestarts*/) OVERRIDE FINAL
    {
        *quitRequested = true;
    }

    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        if ( !holding.exchange(true) ) {
            const std::atomic<bool>* h = hold;
            waitUntil([h] { return !h->load(); }, 10000);
        }

        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        return resolveState();
    }
};

// Its first task runs until it is asked to quit, then waits, once it knows that it stops (resolveState() returned
// stopped) and before it returns, until the test releases it; its later tasks count themselves
class SecondQuitThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<bool> stopping{false};
    std::atomic<bool> release{false};
    std::atomic<int> laterTasksRun{0};

    virtual ~SecondQuitThread() OVERRIDE FINAL
    {
        release = true;
        stopThreadBeforeDestruction();
    }

private:
    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        if ( started.exchange(true) ) {
            ++laterTasksRun;

            return resolveState();
        }
        ThreadStateEnum state = eThreadStateActive;
        waitUntil([this, &state] { return ( state = resolveState() ) != eThreadStateActive; }, 10000);
        if (state == eThreadStateStopped) {
            stopping = true;
            waitUntil([this] { return release.load(); }, 10000);
        }

        return state;
    }
};

// Each task starts a helper thread, which runs on after the task, until onWaitForThreadToQuit() stops it and joins it,
// as a viewer's scheduler does with its renders on the global thread pool (ViewerCurrentFrameRequestScheduler)
class HelperThread final
    : public GenericSchedulerThread
{
public:
    std::atomic<bool> started{false};
    std::atomic<bool> helperJoined{false};

    virtual ~HelperThread() OVERRIDE FINAL
    {
        stopThreadBeforeDestruction();
        stopHelper();
    }

private:
    std::thread helper;
    std::atomic<bool> helperMustStop{false};

    void stopHelper()
    {
        helperMustStop = true;
        if ( helper.joinable() ) {
            helper.join();
            helperJoined = true;
        }
    }

    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL
    {
        return eTaskQueueBehaviorProcessInOrder;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& /*inArgs*/) OVERRIDE FINAL
    {
        if ( !helper.joinable() ) {
            helper = std::thread([this] {
                while (!helperMustStop) {
                    QThread::msleep(1);
                }
            });
        }
        started = true;

        return eThreadStateActive;
    }

    virtual void onWaitForThreadToQuit() OVERRIDE FINAL
    {
        stopHelper();
    }
};

} // anon namespace

// An abort of the active task P that comes as P ends hit the next task T, started meanwhile by another thread
// (#3054). Two cases:
// - the abort reads the state while P runs, P ends and T starts before the abort is counted: the abort aborted T, and
//   was left pending. The abort now reads the state and counts itself under the mutexes that the thread holds when
//   it takes a task and when it resets abortRequested. The hook in abortThreadedTask(), between its state read and
//   its count, lets P end and T start, as far as the abort lets them;
// - the abort is counted after P's last check, and T is started before the thread resets abortRequested: T was
//   queued behind the pending abort, and never ran, and the thread looked busy for ever. The thread now queues it
//   when it resets the abort. P ends without run()'s last check, so that the abort comes after it.
// In both, T runs to its end, unaborted, and no abort is left pending.
TEST(GenericSchedulerThread, AbortAtTheEndOfATaskDoesNotAbortTheNextOne)
{
    for (const bool nextStartedAfterTheAbort : { false, true }) {
        SCOPED_TRACE(nextStartedAfterTheAbort ? "the next task started after the abort, before the thread resets it"
                     : "the next task started while the abort reads the state");
        TaskEndThread thread;

        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( waitUntilStarted(thread) );

        bool aborted;
        if (!nextStartedAfterTheAbort) {
            AbortRace race;
            race.thread = &thread;
            gAbortRace = &race;
            GenericSchedulerThread::setAbortStateReadHookForTesting(&letTheTaskEndAndTheNextStart);
            {
                NatronTest::Watchdog watchdog("abortThreadedTask() with its hook");
                aborted = thread.abortThreadedTask();
            }
            GenericSchedulerThread::setAbortStateReadHookForTesting(nullptr);
            gAbortRace = nullptr;
            ASSERT_TRUE( race.startedLaterTask.valid() );
            EXPECT_TRUE( race.startedLaterTask.get() );
        } else {
            thread.endWithoutTheLastCheck = true;
            aborted = thread.abortThreadedTask();
            EXPECT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
            thread.endTask = true;
        }
        // P was active when the abort read the state
        EXPECT_TRUE(aborted);

        // T runs, and ends
        waitUntil([&thread] { return thread.laterTasksDone > 0; }, 5000);
        EXPECT_EQ(1, thread.laterTasksStarted.load()) << "the next task did not run";
        EXPECT_EQ(1, thread.laterTasksDone.load());
        EXPECT_EQ(0, thread.laterTasksAborted.load()) << "the abort of the task that ended aborted the next one";
        waitUntil([&thread] { return !thread.hasTaskQueuedOrActive(); }, 5000);
        EXPECT_FALSE( thread.hasTaskQueuedOrActive() );
        EXPECT_FALSE( thread.isBeingAborted() ) << "an abort is left pending, for the task that will come next";
    }
}

// An abort of a running thread that has not taken its first task yet (its state is stopped) was counted, and aborted
// that task once it started. Only an active task is aborted now, as when the thread is idle with a task queued
TEST(GenericSchedulerThread, AbortBeforeTheFirstTaskDoesNotAbortIt)
{
    StartingThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntil([&thread] { return thread.holding.load(); }, 5000) );
    ASSERT_EQ(GenericSchedulerThread::eThreadStateStopped, thread.getThreadState());
    ASSERT_TRUE( thread.isRunning() );
    EXPECT_FALSE( thread.abortThreadedTask() ) << "no active task to abort";
    EXPECT_FALSE( thread.isBeingAborted() );
    thread.release = true;
    waitUntil([&thread] { return thread.tasksDone > 0; }, 5000);
    EXPECT_EQ(1, thread.tasksDone.load());
    EXPECT_EQ(0, thread.tasksAborted.load()) << "the abort before the first task aborted it";
    waitUntil([&thread] { return !thread.hasTaskQueuedOrActive(); }, 5000);
    EXPECT_FALSE( thread.isBeingAborted() );
}

// The wait for the quit of a thread that has not taken its first task yet (its state is stopped, as the state of a
// thread that returned from run()) returned at once, and the thread went on calling the virtual functions of its
// object: a tracking started and stopped at once (the Track Forward button clicked twice), then its node deleted,
// before its thread took the task, crashed on Windows, where threads start slowly. The wait, and the one before the
// destruction, now wait for that thread. The thread is held before its first task until 500 ms after the quit.
TEST(GenericSchedulerThread, QuitBeforeTheFirstTaskWaitsForTheThread)
{
    for (const bool destroy : { false, true }) {
        SCOPED_TRACE(destroy ? "stopThreadBeforeDestruction()" : "waitForThreadToQuit_enforce_blocking()");
        std::atomic<bool> hold{true};
        std::atomic<bool> quitRequested{false};
        std::atomic<bool> finishedAfterStop{false};
        std::unique_ptr<SlowStartThread> thread( new SlowStartThread(&hold, &quitRequested, &finishedAfterStop) );

        ASSERT_TRUE( thread->startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( waitUntil([&thread] { return thread->holding.load(); }, 5000) );
        ASSERT_EQ( GenericSchedulerThread::eThreadStateStopped, thread->getThreadState() );
        ASSERT_TRUE( thread->isRunning() );
        // released only once the quit has been requested, so that the thread is still starting then. The wait that
        // follows the quit has no hook to release the thread from: 500 ms after the quit, it has most likely started,
        // and a test thread stalled for longer fails on hold below instead of passing without testing anything
        std::future<void> release = std::async(std::launch::async, [&hold, &quitRequested] {
            waitUntil([&quitRequested] { return quitRequested.load(); }, 10000);
            QThread::msleep(500);
            hold = false;
        });
        NatronTest::Watchdog watchdog("the wait for the quit of a starting thread");
        if (destroy) {
            thread.reset();
            EXPECT_TRUE( finishedAfterStop.load() ) << "the thread ran on after stopThreadBeforeDestruction()";
        } else {
            ASSERT_TRUE( thread->quitThread(false) );
            ASSERT_TRUE( quitRequested.load() );
            EXPECT_TRUE( hold.load() ) << "the thread was released before the wait";
            EXPECT_TRUE( thread->waitForThreadToQuit_enforce_blocking() ) << "the wait did not wait";
            EXPECT_TRUE( thread->isFinished() ) << "the thread ran on after the wait";
        }
        release.wait();
    }
}

// A second quitThread(true), which allows restarts, that came while the thread stopped after the first one (once
// resolveState() had taken the quit, before run() returned) forbade the restarts for ever: nothing restored them, and
// every later startTask() was refused. quitThread() now takes a stopping thread as stopped, and changes nothing
TEST(GenericSchedulerThread, SecondQuitWhileTheThreadStopsAllowsRestarts)
{
    SecondQuitThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    NatronTest::Watchdog watchdog("a second quit while the thread stops");
    ASSERT_TRUE( thread.quitThread(true) );
    ASSERT_TRUE( waitUntil([&thread] { return thread.stopping.load(); }, 5000) );
    // a stopping thread has stopped: the quit has nothing to do
    EXPECT_FALSE( thread.quitThread(true) );
    thread.release = true;
    // the thread may return from run() before the wait starts, and the wait then returns at once: only the join is
    // checked, which holds in either order
    thread.waitForThreadToQuit_enforce_blocking();
    ASSERT_TRUE( thread.wait(10000) );
    EXPECT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) ) << "the second quit forbade the restarts";
    waitUntil([&thread] { return thread.laterTasksRun > 0; }, 5000);
    EXPECT_EQ(1, thread.laterTasksRun.load());
}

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

// The main thread waits for a scheduler thread to quit (Project::reset(), through Node::quitAnyProcessing_blocking()), or
// for its abort (Node::abortAnyProcessing_blocking()), while that thread waits in requestExecutionOnMainThread() for
// the main thread: both threads waited for each other (#2699). The wait runs the request, which the main thread,
// blocked, would otherwise never run (#3025). The thread asks the main thread either before the quit or the abort,
// so that the wait finds the request when it starts, or 50 ms after the abort, when the main thread most likely waits
TEST(GenericSchedulerThread, WaitOnMainThreadRunsMainThreadRequest)
{
    for (const bool quit : { true, false }) {
        for (const bool requestFirst : { true, false }) {
            SCOPED_TRACE( std::string(quit ? "quit" : "abort") + (requestFirst ? ", the request made before" : ", the request made during the wait") );
            std::atomic<int> executed{0};
            std::atomic<bool> requestRan{false};
            std::atomic<bool> requested{false};
            MainThreadRequestThread thread(&executed, &requestRan, requestFirst);
            // a direct connection: called by the thread, once its request is set
            QObject::connect( &thread, &GenericSchedulerThread::executionOnMainThreadRequested,
            [&requested](GenericThreadExecOnMainThreadArgsPtr) { requested = true; } );

            ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
            ASSERT_TRUE( waitUntilStarted(thread) );
            if (requestFirst) {
                ASSERT_TRUE( waitUntil([&requested] { return requested.load(); }, 5000) );
            }

            if (quit) {
                ASSERT_TRUE( thread.quitThread(false) );
                NatronTest::Watchdog watchdog("waitForThreadToQuit_enforce_blocking() on the main thread");
                EXPECT_TRUE( thread.waitForThreadToQuit_enforce_blocking() );
            } else {
                ASSERT_TRUE( thread.abortThreadedTask() );
                NatronTest::Watchdog watchdog("waitForAbortToComplete_enforce_blocking() on the main thread");
                EXPECT_TRUE( thread.waitForAbortToComplete_enforce_blocking() );
            }
            EXPECT_EQ(executed, 1);
            EXPECT_TRUE(requestRan);
            EXPECT_TRUE(thread.executedOnMainThread);
            // the queued request, delivered now, finds nothing left to run
            QCoreApplication::sendPostedEvents();
            EXPECT_EQ(executed, 1);
        }
    }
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

// A wait for a thread that has already stopped, e.g. after the quit that natron.quit() and the end of a GUI test request
// without waiting (Node::quitAnyProcessing_non_blocking()), returned at once: it skipped onWaitForThreadToQuit(), with
// which a viewer's scheduler waits for its renders on the global thread pool. The project then deleted the nodes under
// these renders, and Natron crashed at exit in a pooled thread.
TEST(GenericSchedulerThread, WaitForStoppedThreadWaitsForItsHelpers)
{
    HelperThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(false) );
    ASSERT_TRUE( thread.wait(5000) );
    EXPECT_FALSE(thread.helperJoined);

    {
        NatronTest::Watchdog watchdog("waitForThreadToQuit_enforce_blocking() on a stopped thread");
        // false: the thread itself had already stopped
        EXPECT_FALSE( thread.waitForThreadToQuit_enforce_blocking() );
    }
    EXPECT_TRUE(thread.helperJoined);
}

// After a quit that allows restarts (the non-blocking quit at exit, Node::quitAnyProcessing_non_blocking()), the thread
// stops; the quit that doesn't allow them (Node::quitAnyProcessing_blocking(false), when the project closes or the
// node is destroyed) then found it stopped and returned without recording it: a later task started the thread again,
// after the waits for it.
TEST(GenericSchedulerThread, QuitWithoutRestartsOfStoppedThreadForbidsRestarts)
{
    SlowAbortThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    ASSERT_TRUE( thread.wait(5000) );

    // false: the thread had already stopped
    EXPECT_FALSE( thread.quitThread(false) );
    EXPECT_FALSE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    EXPECT_FALSE( thread.isRunning() );
}

// The blocking quit at exit (Node::quitAnyProcessing_blocking(false)) may come while the quit of the non-blocking one,
// which allowed restarts, is still pending (its task, a render, still runs). It must forbid the restarts once the thread
// has stopped, and pass on to the subclass (a viewer's backup render thread): otherwise the next render started the
// thread and its backup again after the wait, and the wait for the backup, which nothing had asked to quit, never ended
TEST(GenericSchedulerThread, QuitWithoutRestartsDuringPendingQuitForbidsRestarts)
{
    BusyThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    EXPECT_TRUE( thread.quitThread(false) );
    EXPECT_TRUE( thread.quitWithoutRestartsPassedOn );
    thread.release = true;
    ASSERT_TRUE( thread.wait(5000) );

    EXPECT_FALSE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    EXPECT_FALSE( thread.isRunning() );
}

// A quit without restarts that comes from another thread while startTask() starts the thread: either the task is
// refused, or the thread starts and the quit stops it. Before, the quit could find the thread not yet started, forbid
// the restarts, and the thread then started with the task and ran on, idle, with nothing asked to quit it: a wait for
// it never ended. The window is short: this repeats the race, the quit a little later each time, until a thread is
// still running 10 s after both calls returned. Under valgrind, which runs one thread at a time, the starter yields
// while it waits for the go: a starter that spun until the go used up whole time slices.
TEST(GenericSchedulerThread, QuitWithoutRestartsDuringStartLeavesNoThreadRunning)
{
    const bool yieldToMain = NatronTest::runningOnValgrind();
    int runningOn = 0;
    for (int i = 0; i < 2000; ++i) {
        std::unique_ptr<QuickThread> thread(new QuickThread);
        QuickThread* t = thread.get();
        std::atomic<bool> go{false};
        std::thread starter([t, &go, yieldToMain]() {
            while (!go) {
                if (yieldToMain) {
                    std::this_thread::yield();
                }
            }
            t->startTask( std::make_shared<GenericThreadStartArgs>() );
        });
        std::atomic<int> spin{0};
        go = true;
        while ( spin.fetch_add(1) < (i % 400) ) {
        }
        t->quitThread(false);
        starter.join();
        if ( !t->wait(10000) ) {
            runningOn = i + 1;
            // no quit reaches that thread any more (its restarts are forbidden, no quit is pending): its destructor
            // would wait for it forever, so it is left running
            QuickThread* leftRunning = thread.release();
            Q_UNUSED(leftRunning);
            break;
        }
    }
    EXPECT_EQ(runningOn, 0) << "a thread started after a quit without restarts, and ran on (try " << runningOn << ")";
}

// A task started while the thread is leaving run() after a quit that allowed restarts runs. Before, startTask() then
// only woke a thread that was about to return, and the task waited for the next start.
TEST(GenericSchedulerThread, TaskStartedWhileThreadEndsRuns)
{
    int lost = 0;
    for (int i = 0; i < 500; ++i) {
        QuickThread thread;
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( waitFor10s([&thread]() { return thread.tasksRun >= 1; }) );
        ASSERT_EQ(thread.tasksRun, 1);
        ASSERT_TRUE( thread.quitThread(true) );
        // refused while the quit is pending, accepted from the moment the thread has resolved it
        ASSERT_TRUE( waitFor10s([&thread]() { return thread.startTask( std::make_shared<GenericThreadStartArgs>() ); }) );
        if ( !waitFor10s([&thread]() { return thread.tasksRun >= 2; }) ) {
            lost = i + 1;
            break;
        }
    }
    EXPECT_EQ(lost, 0) << "a task started while the thread was ending run() did not run (try " << lost << ")";
}

// A task started while the thread is stopping after a quit that allowed restarts, before the subclass has left
// threadLoopOnce(), neither blocks startTask() nor is lost: run() goes on with it. startTask() used to wait until the
// thread had left run(), for as long as the subclass took to stop (an OutputSchedulerThread's stopRender(), which runs
// plug-in actions and Python callbacks): a frozen main thread, or a deadlock when the caller held the Python GIL.
TEST(GenericSchedulerThread, TaskStartedWhileThreadStopsNeitherBlocksNorIsLost)
{
    StoppingThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    ASSERT_TRUE( waitFor10s([&thread]() { return (bool)thread.stoppingNow; }) );

    EXPECT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    // the subclass stops until the gate opens: startTask() returned without waiting for it
    EXPECT_FALSE(thread.leftStop) << "startTask() waited for the subclass to stop";
    thread.openGate();
    EXPECT_TRUE( waitFor10s([&thread]() { return thread.tasksRun >= 2; }) ) << "the task started while the thread stopped did not run";
    EXPECT_FALSE(thread.gateTimedOut);
}

// The same when the thread starts the task on itself while it stops
TEST(GenericSchedulerThread, TaskStartedOnItselfWhileThreadStopsRuns)
{
    StoppingThread thread;
    thread.selfStart = true;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    // the thread starts its task before it waits at the gate
    ASSERT_TRUE( waitFor10s([&thread]() { return (bool)thread.stoppingNow; }) );
    thread.openGate();
    EXPECT_TRUE( waitFor10s([&thread]() { return thread.tasksRun >= 2; }) ) << "the task the thread started on itself while it stopped did not run";
    EXPECT_TRUE(thread.selfStartAccepted);
}

// A quit that comes after such a task cancels it, as it cancels the queued tasks of a running thread: the thread stops
TEST(GenericSchedulerThread, QuitWhileThreadStopsCancelsTheTaskStartedMeanwhile)
{
    StoppingThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    ASSERT_TRUE( waitFor10s([&thread]() { return (bool)thread.stoppingNow; }) );
    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    // false: the thread was stopping
    EXPECT_FALSE( thread.quitThread(true) );
    EXPECT_FALSE(thread.leftStop) << "quitThread() waited for the subclass to stop";
    thread.openGate();
    EXPECT_TRUE( thread.wait(10000) );
    EXPECT_EQ(thread.tasksRun, 1);
}

// A blocking wait for a quit that allowed restarts ends when the thread restarts in place with a task started while it
// stopped (here by the thread itself, as an afterRender callback that renders again). It joined the thread, which went
// on with the task instead of leaving run(): the wait never ended (a quit that allows restarts, while the thread's end
// starts a new task)
TEST(GenericSchedulerThread, WaitForQuitEndsWhenThreadRestartsInPlace)
{
    StoppingThread thread;
    thread.selfStart = true;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    ASSERT_TRUE( waitFor10s([&thread]() { return (bool)thread.stoppingNow; }) );
    {
        NatronTest::Watchdog watchdog("waitForThreadToQuit_enforce_blocking() on a thread that restarts in place");
        // The wait must begin while the thread stops, and nothing tells the helper thread when the wait has begun:
        // it opens the gate 500 ms after this thread is about to call it. This is the only timed step of these tests
        // (the stop lasted a fixed second before, for every test of StoppingThread). A wait that began after the
        // restart would pass without testing anything.
        std::atomic<bool> aboutToWait(false);
        NatronTest::JoiningThread opener([&thread, &aboutToWait]() {
            if ( waitFor10s([&aboutToWait]() { return (bool)aboutToWait; }) ) {
                QThread::msleep(500);
            }
            thread.openGate();
        });
        aboutToWait = true;
        EXPECT_FALSE(thread.leftStop) << "the gate opened before the wait began";
        // true: the quit is over (the thread restarted in place)
        EXPECT_TRUE( thread.waitForThreadToQuit_enforce_blocking() );
        EXPECT_TRUE(thread.leftStop) << "the wait ended before the thread left its stop";
    }
    EXPECT_TRUE( waitFor10s([&thread]() { return thread.tasksRun >= 2; }) )
            << "the task the thread started on itself while it stopped did not run";
    EXPECT_TRUE( thread.isRunning() );
}

// A quit without restarts that comes while the thread stops, or once it has stopped, reaches the subclass
// (onQuitRequested(false)): a viewer scheduler quits its backup render thread there, which a render started while the
// scheduler stopped may have started. It returned before, and the wait for the backup never ended
TEST(GenericSchedulerThread, QuitWithoutRestartsWhileThreadStopsIsPassedOn)
{
    StoppingThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    EXPECT_EQ(thread.quitsPassedOn, 1);
    ASSERT_TRUE( waitFor10s([&thread]() { return (bool)thread.stoppingNow; }) );
    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    // false: the thread was stopping; its restart is cancelled
    EXPECT_FALSE( thread.quitThread(false) );
    EXPECT_FALSE(thread.leftStop) << "quitThread() waited for the subclass to stop";
    EXPECT_EQ(thread.quitsPassedOn, 2);
    EXPECT_FALSE(thread.lastQuitPassedOnAllowedRestarts);
    thread.openGate();
    ASSERT_TRUE( thread.wait(10000) );
    // and once it has stopped
    EXPECT_FALSE( thread.quitThread(false) );
    EXPECT_EQ(thread.quitsPassedOn, 3);
    EXPECT_FALSE(thread.lastQuitPassedOnAllowedRestarts);
}

// A quit that drops a task that startTask() accepted tells the subclass (onQueuedTasksDropped()), whose callers may wait
// for that task: a Write's scheduler releases its queued app.render() calls there. Here the task queued while the
// thread stops, which a quit then cancels: the next queued Write render, which the end of the previous one launched
// while a quit that allowed restarts (natron.quit()) stopped the thread, was cancelled by a blocking quit that came
// meanwhile (app.closeProject(), a node's deletion), and its app.render() never returned
TEST(GenericSchedulerThread, QuitThatCancelsTheRestartReportsTheDroppedTask)
{
    StoppingThread thread;

    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    ASSERT_TRUE( waitUntilStarted(thread) );
    ASSERT_TRUE( thread.quitThread(true) );
    // the stub task of the quit is not a dropped task
    EXPECT_EQ(thread.droppedNotices, 0);
    ASSERT_TRUE( waitFor10s([&thread]() { return (bool)thread.stoppingNow; }) );
    ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
    EXPECT_FALSE( thread.quitThread(false) );
    EXPECT_FALSE(thread.leftStop) << "quitThread() waited for the subclass to stop";
    EXPECT_EQ(thread.droppedNotices, 1);
    thread.openGate();
    ASSERT_TRUE( thread.wait(10000) );
    EXPECT_EQ(thread.tasksRun, 1);
    EXPECT_EQ(thread.droppedNotices, 1);
}

// The same for the tasks queued behind the active task of a running thread, and for those started while an abort was
// pending, which quitThread() drops
TEST(GenericSchedulerThread, QuitThatDropsQueuedTasksReportsThem)
{
    {
        BusyThread thread;
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( waitUntilStarted(thread) );
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( thread.quitThread(true) );
        EXPECT_EQ(thread.droppedNotices, 1);
        thread.release = true;
        ASSERT_TRUE( thread.wait(10000) );
        EXPECT_EQ(thread.droppedNotices, 1);
    }
    {
        BusyThread thread;
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( waitUntilStarted(thread) );
        // the active task ignores the abort until it is released: the next task waits for the abort's end
        ASSERT_TRUE( thread.abortThreadedTask() );
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( thread.quitThread(true) );
        EXPECT_EQ(thread.droppedNotices, 1);
        thread.release = true;
        ASSERT_TRUE( thread.wait(10000) );
        EXPECT_EQ(thread.droppedNotices, 1);
        EXPECT_EQ(thread.tasksRun, 1);
    }
    {
        // the same with an active task that ends Idle: at its end, run() moves the tasks started during the abort into
        // the queue, which then held them behind the quit's stub, and the thread stopped without running or reporting
        // them
        BusyThread thread;
        thread.endIdle = true;
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( waitUntilStarted(thread) );
        ASSERT_TRUE( thread.abortThreadedTask() );
        ASSERT_TRUE( thread.startTask( std::make_shared<GenericThreadStartArgs>() ) );
        ASSERT_TRUE( thread.quitThread(false) );
        thread.release = true;
        ASSERT_TRUE( thread.wait(10000) );
        EXPECT_EQ(thread.tasksRun, 1);
        EXPECT_EQ(thread.droppedNotices, 1);
        EXPECT_FALSE( thread.hasTaskQueuedOrActive() );
    }
}
