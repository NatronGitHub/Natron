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

#include "GenericSchedulerThread.h"

#include <atomic>

#include <QCoreApplication>
#include <QMutex>
#include <QWaitCondition>
#include <QMetaType>
#include <QDebug>

#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif
#include "Engine/GenericSchedulerThreadWatcher.h"

#ifdef DEBUG
//#define TRACE_GENERIC_SCHEDULER_THREAD
#endif

NATRON_NAMESPACE_ENTER


NATRON_NAMESPACE_ANONYMOUS_ENTER

class GenericSchedulerThreadMetaTypesRegistration
{
public:
    inline GenericSchedulerThreadMetaTypesRegistration()
    {
        qRegisterMetaType<GenericThreadExecOnMainThreadArgsPtr>("GenericThreadExecOnMainThreadArgsPtr");
    }
};

// See GenericSchedulerThread::setAbortStateReadHookForTesting()
std::atomic<GenericSchedulerThread::AbortStateReadHook> gAbortStateReadHookForTesting(nullptr);

NATRON_NAMESPACE_ANONYMOUS_EXIT
static GenericSchedulerThreadMetaTypesRegistration registration;

void
GenericSchedulerThread::setAbortStateReadHookForTesting(AbortStateReadHook hook)
{
    gAbortStateReadHookForTesting = hook;
}

struct GenericSchedulerThreadPrivate
{
    GenericSchedulerThread* _p;

    // true when the thread must exit, protected by mustQuitMutex
    bool mustQuit;
    // true if we are allowed to start the thread, protected by mustQuitMutex
    bool startingThreadAllowed;
    // true if we are in quitThread
    // true if the last call to quitThread allowed starting threads, protected by mustQuitMutex
    bool lastQuitThreadAllowedRestart;
    // true once resolveState() has stopped the thread (run() ends, although isRunning() is still true until it
    // returns) and until its next start or its restart in place. Protected by mustQuitMutex
    bool stopping;
    // true when startTask() queued a task while the thread was stopping: run() goes on with it instead of returning.
    // Protected by mustQuitMutex
    bool restartPending;
    // true once run() has decided to return (after the last check of restartPending) and until the next start: no
    // subclass code runs any more, and only start() can run a new task. Protected by mustQuitMutex
    bool exiting;
    QWaitCondition mustQuitCond;
    // threadStateMutex is taken inside mustQuitMutex (waitForThreadsToQuit_internal()), never the reverse
    mutable QMutex mustQuitMutex;

    // Positive if a thread enqueued a task with startTask, protected by startRequestsMutex
    int startRequests;
    QWaitCondition startRequestsCond;
    mutable QMutex startRequestsMutex;

    // Lock order of the three mutexes below: enqueuedTasksMutex, then abortRequestedMutex, then threadStateMutex

    // positive when the user wants to stop the thread, protected by abortRequestedMutex
    int abortRequested;
    mutable QMutex abortRequestedMutex;
    mutable QWaitCondition abortRequestedCond;

    // The state of the thread protected by threadStateMutex
    GenericSchedulerThread::ThreadStateEnum threadState;
    mutable QMutex threadStateMutex;

    // The tasks queue, protected by enqueuedTasksMutex
    std::list<GenericThreadStartArgsPtr> enqueuedTasks, queuedTaskWhileProcessingAbort;
    mutable QMutex enqueuedTasksMutex;

    // true when the main-thread is calling executeOnMainThread
    bool executingOnMainThread;
    QWaitCondition executingOnMainThreadCond;
    QMutex executingOnMainThreadMutex;
    // the arguments of the requestExecutionOnMainThread() call that the main thread has not run yet, protected by
    // executingOnMainThreadMutex. Lock order: executingOnMainThreadMutex is taken inside mustQuitMutex and
    // abortRequestedMutex (by the waits), never the reverse
    GenericThreadExecOnMainThreadArgsPtr pendingExecOnMainThreadArgs;
    // whether discardPendingExecutionOnMainThread() dropped that request, protected by executingOnMainThreadMutex
    bool execOnMainThreadDropped;

    // Only used on the main-thread
    std::unique_ptr<GenericSchedulerThreadWatcher> blockingOperationWatcher;

    GenericSchedulerThreadPrivate(GenericSchedulerThread* p)
        : _p(p)
        , mustQuit(false)
        , startingThreadAllowed(true)
        , lastQuitThreadAllowedRestart(true)
        , stopping(false)
        , restartPending(false)
        , exiting(false)
        , mustQuitCond()
        , mustQuitMutex()
        , startRequests(0)
        , startRequestsCond()
        , startRequestsMutex()
        , abortRequested(0)
        , abortRequestedMutex()
        , abortRequestedCond()
        , threadState(GenericSchedulerThread::eThreadStateStopped)
        , threadStateMutex()
        , enqueuedTasks()
        , queuedTaskWhileProcessingAbort()
        , enqueuedTasksMutex()
        , executingOnMainThread(false)
        , executingOnMainThreadCond()
        , executingOnMainThreadMutex()
        , pendingExecOnMainThreadArgs()
        , execOnMainThreadDropped(false)
        , blockingOperationWatcher()
    {
    }

    void setThreadState(GenericSchedulerThread::ThreadStateEnum state)
    {
        QMutexLocker k(&threadStateMutex);

        threadState = state;
    }

    // Returns the state of the thread
    GenericSchedulerThread::ThreadStateEnum resolveState();

    bool waitForAbortToComplete_internal(bool allowBlockingForMainThread);

    // On the main thread: runs the pending requestExecutionOnMainThread() call of the thread, if any, and returns whether
    // it ran one. A main thread that waits for the thread to quit or to finish an abort calls it: the thread, which
    // waits for the main thread in requestExecutionOnMainThread(), would otherwise never get there (a viewer render
    // that ends as the project closes). The request runs on the stack of that wait, not from the event loop: a wait for
    // this thread inside its own executeOnMainThread() would still deadlock (no caller does that)
    bool runPendingExecutionOnMainThread();

    // Releases the thread waiting in requestExecutionOnMainThread() without running its request, and returns whether
    // there was one. The wait in stopThreadBeforeDestruction() of a running thread calls it: its object is being
    // destroyed, and so may be what executeOnMainThread() works on (the viewer of a viewer scheduler). A thread that is
    // stopping is only joined there: it makes no request (requestExecutionOnMainThread() asserts it)
    bool discardPendingExecutionOnMainThread()
    {
        QMutexLocker processLocker (&executingOnMainThreadMutex);

        if (!pendingExecOnMainThreadArgs) {
            return false;
        }
        pendingExecOnMainThreadArgs.reset();
        execOnMainThreadDropped = true;
        assert(executingOnMainThread);
        executingOnMainThread = false;
        executingOnMainThreadCond.wakeOne();

        return true;
    }

    // Whether the thread waits in requestExecutionOnMainThread() for a request that the main thread has not run yet
    bool hasPendingExecutionOnMainThread()
    {
        QMutexLocker processLocker (&executingOnMainThreadMutex);

        return (bool)pendingExecOnMainThreadArgs;
    }

    // runMainThreadRequest: whether a main thread that waits runs the pending main-thread request of the thread (else it
    // drops it, see discardPendingExecutionOnMainThread())
    bool waitForThreadsToQuit_internal(bool allowBlockingForMainThread, bool runMainThreadRequest);
};

GenericSchedulerThread::GenericSchedulerThread()
    : QThread()
    , AbortableThread(this)
    , _imp( new GenericSchedulerThreadPrivate(this) )
{
    QObject::connect( this, SIGNAL(executionOnMainThreadRequested(GenericThreadExecOnMainThreadArgsPtr)), this, SLOT(onExecutionOnMainThreadReceived(GenericThreadExecOnMainThreadArgsPtr)) );
}

GenericSchedulerThread::~GenericSchedulerThread()
{
    // Ensure the thread is no longer running
    quitThread(false);

    // If blocking here from the main-thread you probably forgot to call waitForThreadToQuitQueued_main_thread() appropriately
    wait();
}

void
GenericSchedulerThread::stopThreadBeforeDestruction()
{
    if ( quitThread(false) ) {
        _imp->waitForThreadsToQuit_internal(true, false);
    } else {
        // a thread that is ending run() (quitThread() returns false for it) must have returned from it before the
        // subclass goes away
        wait();
    }
}

bool
GenericSchedulerThread::quitThread(bool allowRestarts)
{
    {
        // Checked with mustQuitMutex held, which startTask() holds from its check to the start of the thread: a task
        // that it accepted has started the thread when this sees it stopped, and it refuses the tasks once this has
        // forbidden them. A thread that is ending run() (stopping) has stopped: it would never see a new quit.
        QMutexLocker k(&_imp->mustQuitMutex);
        if ( !isRunning() || _imp->stopping ) {
            const bool restartCancelled = _imp->restartPending;
            if (restartCancelled) {
                // the task that startTask() queued while the thread was stopping is cancelled, like the queued tasks of
                // a running thread: run() returns
                _imp->restartPending = false;
                QMutexLocker tasksLocker(&_imp->enqueuedTasksMutex);
                _imp->enqueuedTasks.clear();
            }
            if (!allowRestarts) {
                // As for a running thread: no task may start it from now on. It may have stopped after a quit that
                // allowed restarts (the non-blocking quit at exit, Node::quitAnyProcessing_non_blocking()): its owner
                // is now going away (Node::quitAnyProcessing_blocking(false)), and a thread started now would outlive
                // the wait for it.
                _imp->startingThreadAllowed = false;
                _imp->lastQuitThreadAllowedRestart = false;
            }
            if (restartCancelled || !allowRestarts) {
                // what the subclass quits with the thread (a viewer's backup render thread, which the cancelled task
                // may have started) is quit too, as for a running thread
                k.unlock();
                onQuitRequested(allowRestarts);
            }
            if (restartCancelled) {
                // e.g. the next queued Write render, which the end of the previous one launched as the thread stopped:
                // its caller waits for it
                onQueuedTasksDropped();
            }

            return false;
        }

        // Disallow temporarily any thread to request a new render so that we do not end up starting the thread again
        // just after the abort
        // We already called quitThread
        if (_imp->mustQuit || !_imp->lastQuitThreadAllowedRestart) {
            if (allowRestarts || !_imp->lastQuitThreadAllowedRestart) {
                return true;
            }
            // A quit without restarts while a quit that allowed them is pending (the blocking quit at exit, while the
            // task of the non-blocking one still runs): once it has stopped, neither the thread (resolveState()) nor
            // what the subclass quits with it may start again
            _imp->lastQuitThreadAllowedRestart = false;
            k.unlock();
            onQuitRequested(false);

            return true;
        }
        _imp->mustQuit = true;
        _imp->startingThreadAllowed = false;
        _imp->lastQuitThreadAllowedRestart = allowRestarts;
    }

    if (getThreadState() == eThreadStateActive) {
        abortThreadedTask();
    }


    // Clear any task enqueued and push a fake request. Also the tasks started while an abort was pending: run() would
    // otherwise move them behind the fake request, at the end of the active task, and stop without running them
    bool droppedTasks = false;
    {
        QMutexLocker k(&_imp->enqueuedTasksMutex);
        QMutexLocker abortLocker(&_imp->abortRequestedMutex);
        for (const std::list<GenericThreadStartArgsPtr>* tasks : { &_imp->enqueuedTasks, &_imp->queuedTaskWhileProcessingAbort }) {
            for (std::list<GenericThreadStartArgsPtr>::const_iterator it = tasks->begin(); it != tasks->end(); ++it) {
                if ( *it && !(*it)->isNull() ) {
                    droppedTasks = true;
                }
            }
        }
        _imp->enqueuedTasks.clear();
        _imp->queuedTaskWhileProcessingAbort.clear();
        GenericThreadStartArgsPtr stubArgs = std::make_shared<GenericThreadStartArgs>(true);
        _imp->enqueuedTasks.push_back(stubArgs);
    }


    // Wake-up the thread with a fake request
    {
        QMutexLocker l3(&_imp->startRequestsMutex);
        ++_imp->startRequests;
        _imp->startRequestsCond.wakeOne();
    }
#ifdef TRACE_GENERIC_SCHEDULER_THREAD
    qDebug() << QThread::currentThread() << ": Termination request on " << getThreadName().c_str();
#endif

    onQuitRequested(allowRestarts);
    if (droppedTasks) {
        onQueuedTasksDropped();
    }

    return true;
}

bool
GenericSchedulerThread::waitForThreadToQuit_not_main_thread()
{
    return _imp->waitForThreadsToQuit_internal(false, true);
}

bool
GenericSchedulerThreadPrivate::waitForThreadsToQuit_internal(bool allowBlockingForMainThread,
                                                             bool runMainThreadRequest)
{
    // This function may NOT be called on the main-thread, because we may deadlock if executeOnMainThread is called OR block the UI.
    if ( !allowBlockingForMainThread && ( QThread::currentThread() == qApp->thread() ) ) {
        return false;
    }

    // A stopped thread has returned from run(), or is starting: it has not taken its first task yet. A starting
    // thread that was asked to quit is waited for, as it still calls the virtual functions of the object, which
    // stopThreadBeforeDestruction() is about to destroy (a tracking started and stopped at once, then its node
    // deleted, before its thread took the task). So is a thread that is stopping, also once its state is stopped:
    // the end of run() may still call the subclass (onQueuedTasksDropped())
    bool stopped = !_p->isRunning();
    if (!stopped) {
        QMutexLocker k(&mustQuitMutex);
        stopped = !mustQuit && !stopping && (_p->getThreadState() == GenericSchedulerThread::eThreadStateStopped);
    }
    if (stopped) {
        // The thread has already stopped, e.g. after a quitThread() that nobody waited for (the non-blocking quit of
        // natron.quit() and of the end of a GUI test, Node::quitAnyProcessing_non_blocking()): what the subclass starts
        // besides it may still run (a viewer's renders on the global thread pool, whose requests an abort dropped), and
        // the caller, which then deletes what they use, must wait for it too
        _p->onWaitForThreadToQuit();

        return false;
    }

    const bool onMainThread = QThread::currentThread() == qApp->thread();
    {
        QMutexLocker k(&mustQuitMutex);
        // Until the thread leaves run() (exiting) or restarts in place: once resolveState() has resolved the quit
        // (mustQuit false), the subclass may still run, and a task started meanwhile (startTask(), from any thread or
        // from this one) makes run() go on instead of returning. run() wakes mustQuitCond as it decides
        while ( mustQuit || (stopping && !exiting && _p->isRunning()) ) {
            // Checked with mustQuitMutex held: requestExecutionOnMainThread() sets its request, then wakes mustQuitCond
            // with mustQuitMutex held, so a request set after this check wakes the wait below
            if (onMainThread) {
                if (!runMainThreadRequest) {
                    if ( discardPendingExecutionOnMainThread() ) {
                        continue;
                    }
                } else if ( hasPendingExecutionOnMainThread() ) {
                    k.unlock();
                    runPendingExecutionOnMainThread();
                    k.relock();
                    continue;
                }
            }
            mustQuitCond.wait(k.mutex());
        }
        if ( !exiting && _p->isRunning() ) {
            // restarted in place (the quit is over, and the thread runs the new task), or no quit was pending (a running
            // thread that nobody asked to quit). Don't join it
            k.unlock();
            _p->onWaitForThreadToQuit();

            return true;
        }
    }

    // call pthread_join() to ensure the thread has stopped, this should be instantaneous anyway since we ensured we returned from the run() function already
    _p->wait();

    _p->onWaitForThreadToQuit();

    return true;
}

void
GenericSchedulerThread::waitForThreadToQuitQueued_main_thread(bool allowRestart)
{
    assert( QThread::currentThread() == qApp->thread() );
    // scoped_ptr
    _imp->blockingOperationWatcher.reset( new GenericSchedulerThreadWatcher(this) );
    QObject::connect( _imp->blockingOperationWatcher.get(), SIGNAL(taskFinished(int,GenericWatcherCallerArgsPtr)), this, SLOT(onWatcherTaskFinishedEmitted()) );
    GenericSchedulerThreadWatcher::BlockingTaskEnum task = allowRestart ? GenericSchedulerThreadWatcher::eBlockingTaskWaitForQuitAllowRestart : GenericSchedulerThreadWatcher::eBlockingTaskWaitForQuitDisallowRestart;
    _imp->blockingOperationWatcher->scheduleBlockingTask(task);
}

bool
GenericSchedulerThread::waitForThreadToQuit_enforce_blocking()
{
    return _imp->waitForThreadsToQuit_internal(true, true);
}

void
GenericSchedulerThread::onWatcherTaskAbortedEmitted()
{
    if (!_imp->blockingOperationWatcher) {
        return;
    }
    _imp->blockingOperationWatcher.reset();
    Q_EMIT taskAborted();
}

void
GenericSchedulerThread::onWatcherTaskFinishedEmitted()
{
    if (!_imp->blockingOperationWatcher) {
        return;
    }
    _imp->blockingOperationWatcher.reset();
    Q_EMIT threadFinished();
}

GenericSchedulerThread::ThreadStateEnum
GenericSchedulerThreadPrivate::resolveState()
{
    GenericSchedulerThread::ThreadStateEnum ret = GenericSchedulerThread::eThreadStateActive;

    // flag that we have quit the thread
    {
        QMutexLocker k(&mustQuitMutex);
        if (mustQuit) {
            mustQuit = false;
            startingThreadAllowed = lastQuitThreadAllowedRestart;
            // run() ends (see stopping)
            stopping = true;
            ret = GenericSchedulerThread::eThreadStateStopped;
            // Wake up threads waiting in waitForThreadToQuit
            mustQuitCond.wakeAll();
        }
    }

    {
        QMutexLocker k(&abortRequestedMutex);
        if (abortRequested > 0) {
            if (ret == GenericSchedulerThread::eThreadStateActive) {
                ret = GenericSchedulerThread::eThreadStateAborted;
            }
        }
    }


    return ret;
}

bool
GenericSchedulerThread::mustQuitThread() const
{
    QMutexLocker k(&_imp->mustQuitMutex);

    return _imp->mustQuit;
}

GenericSchedulerThread::ThreadStateEnum
GenericSchedulerThread::getThreadState() const
{
    QMutexLocker k(&_imp->threadStateMutex);

    return _imp->threadState;
}

bool
GenericSchedulerThread::clearQueuedTasks()
{
    // the lock order of startTask() and run()
    QMutexLocker k1(&_imp->enqueuedTasksMutex);
    QMutexLocker k2(&_imp->abortRequestedMutex);
    const bool hadTasks = !_imp->enqueuedTasks.empty() || !_imp->queuedTaskWhileProcessingAbort.empty();

    _imp->enqueuedTasks.clear();
    _imp->queuedTaskWhileProcessingAbort.clear();

    return hadTasks;
}

bool
GenericSchedulerThread::hasQueuedTasks() const
{
    // the lock order of startTask() and run()
    QMutexLocker k1(&_imp->enqueuedTasksMutex);
    QMutexLocker k2(&_imp->abortRequestedMutex);

    return !_imp->enqueuedTasks.empty() || !_imp->queuedTaskWhileProcessingAbort.empty();
}

bool
GenericSchedulerThread::hasTaskQueuedOrActive() const
{
    // the lock order of startTask() and run(); the thread state is set while enqueuedTasksMutex is held
    QMutexLocker k1(&_imp->enqueuedTasksMutex);
    QMutexLocker k2(&_imp->abortRequestedMutex);

    return !_imp->enqueuedTasks.empty() || !_imp->queuedTaskWhileProcessingAbort.empty() || isWorking();
}

bool
GenericSchedulerThread::abortThreadedTask(bool keepOldestRender)
{
    if ( !isRunning() ) {
        return false;
    }

    {
        // Read the state and count the abort under the two mutexes that run() holds when it takes the next task and
        // when, after a task, it resets abortRequested. Otherwise the thread could end its task and reset
        // abortRequested between the read and the increment, and the abort would then hit the next task (#3054).
        // Only an active task is aborted: an abort counted while the thread is stopped (starting, or leaving run())
        // is reset by nothing, and would abort the next task. An abort counted while the task ends is reset by run()
        // after that task, which also queues the tasks started meanwhile.
        QMutexLocker k1(&_imp->enqueuedTasksMutex);
        QMutexLocker k2(&_imp->abortRequestedMutex);
        const ThreadStateEnum state = getThreadState();
        const bool shouldRequestAbort = (state == eThreadStateActive);
        if ( AbortStateReadHook hook = gAbortStateReadHookForTesting.load() ) {
            hook(this);
        }
        if ( keepOldestRender && !shouldRequestAbort ) {
            return false;
        }

        // We are already aborting
        if (_imp->abortRequested > 0 && keepOldestRender) {
            return false;
        }

#ifdef TRACE_GENERIC_SCHEDULER_THREAD
        qDebug() << QThread::currentThread() << ": Aborting task on" <<  getThreadName().c_str();
#endif
        if (shouldRequestAbort) {
            ++_imp->abortRequested;
        }
    }

    onAbortRequested(keepOldestRender);

    return true;
}

bool
GenericSchedulerThread::isBeingAborted() const
{
    QMutexLocker l(&_imp->abortRequestedMutex);

    return _imp->abortRequested > 0;
}

bool
GenericSchedulerThread::waitForAbortToComplete_not_main_thread()
{
    return _imp->waitForAbortToComplete_internal(false);
}

bool
GenericSchedulerThread::waitForAbortToComplete_enforce_blocking()
{
    return _imp->waitForAbortToComplete_internal(true);
}

bool
GenericSchedulerThreadPrivate::waitForAbortToComplete_internal(bool allowBlockingForMainThread)
{
    if ( !_p->isRunning() ) {
        return true;
    }

    GenericSchedulerThread::ThreadStateEnum state;
    {
        QMutexLocker k(&threadStateMutex);
        state = threadState;
    }
    if ( (state == GenericSchedulerThread::eThreadStateAborted) || (state == GenericSchedulerThread::eThreadStateIdle) ) {
        return false;
    }

    // The thread resets abortRequested only after threadLoopOnce() returns: waiting on itself would never return.
    assert(QThread::currentThread() != _p);

    // This function may NOT be called on the main-thread, because we may deadlock if executeOnMainThread is called OR block the UI.
    if ( !allowBlockingForMainThread && ( QThread::currentThread() == qApp->thread() ) ) {
        return false;
    }


    const bool onMainThread = QThread::currentThread() == qApp->thread();
    {
        QMutexLocker k(&abortRequestedMutex);

        while (abortRequested > 0) {
            // Checked with abortRequestedMutex held, as in waitForThreadsToQuit_internal()
            if ( onMainThread && hasPendingExecutionOnMainThread() ) {
                k.unlock();
                runPendingExecutionOnMainThread();
                k.relock();
                continue;
            }
            abortRequestedCond.wait(k.mutex());
        }
    }
    _p->onWaitForAbortCompleted();

    return true;
}

void
GenericSchedulerThread::waitForAbortToCompleteQueued_main_thread()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->blockingOperationWatcher.reset( new GenericSchedulerThreadWatcher(this) );
    QObject::connect( _imp->blockingOperationWatcher.get(), SIGNAL(taskFinished(int,GenericWatcherCallerArgsPtr)), this, SLOT(onWatcherTaskAbortedEmitted()) );
    _imp->blockingOperationWatcher->scheduleBlockingTask(GenericSchedulerThreadWatcher::eBlockingTaskWaitForAbort);
}

bool
GenericSchedulerThread::startTask(const GenericThreadStartArgsPtr& inArgs)
{
    // mustQuitMutex is held until the thread has the task, so that a quitThread() that comes meanwhile either forbids
    // the task (before the check) or finds the thread running with it (after the start): it never sees the thread
    // stopped, forbids the restarts and then sees it start (lock order: mustQuitMutex, then enqueuedTasksMutex and
    // abortRequestedMutex, then startRequestsMutex)
    QMutexLocker quitLocker(&_imp->mustQuitMutex);
    if (!_imp->startingThreadAllowed || _imp->mustQuit) {
        return false;
    }
    // A thread that has decided to return from run() would never see a start request, and start() does nothing until
    // run() has returned: wait for that, without the lock. No subclass code runs in that window (only the end of
    // run()), so the wait is short and can't depend on a lock the caller holds (the Python GIL)
    while ( _imp->exiting && isRunning() && (QThread::currentThread() != this) ) {
        quitLocker.unlock();
        wait();
        quitLocker.relock();
        if (!_imp->startingThreadAllowed || _imp->mustQuit) {
            return false;
        }
    }

    if ( _imp->stopping && !_imp->exiting && isRunning() ) {
        // The thread is stopping after a quit that allowed restarts: the subclass may still run code after the
        // resolveState() that stopped it (OutputSchedulerThread's stopRender() waits for its render threads and calls
        // the plug-ins and the Python callbacks), so don't wait for it. Queue the task (an abort that may be pending
        // belongs to the run that ends, whose end clears it) and let run() go on with it instead of returning. This also
        // covers a task that the thread starts on itself while it stops
        {
            QMutexLocker k1(&_imp->enqueuedTasksMutex);
            _imp->enqueuedTasks.push_back(inArgs);
        }
        _imp->restartPending = true;

        return true;
    }

    {
        QMutexLocker k1(&_imp->enqueuedTasksMutex);
        QMutexLocker k2(&_imp->abortRequestedMutex);
#ifdef TRACE_GENERIC_SCHEDULER_THREAD
        qDebug() << QThread::currentThread() << ": Requesting task on" <<  getThreadName().c_str() << ", is thread aborted?" << (bool)(_imp->abortRequested > 0);
#endif
        if (_imp->abortRequested > 0) {
            _imp->queuedTaskWhileProcessingAbort.push_back(inArgs);
        } else {
            _imp->enqueuedTasks.push_back(inArgs);
        }
    }

    if ( !isRunning() ) {
        _imp->stopping = false;
        _imp->restartPending = false;
        _imp->exiting = false;
        start();
    } else {
        ///Wake up the thread with a start request
        QMutexLocker locker(&_imp->startRequestsMutex);
        ++_imp->startRequests;

        _imp->startRequestsCond.wakeOne();
    }

    return true;
}

GenericSchedulerThread::ThreadStateEnum
GenericSchedulerThread::resolveState()
{
    return _imp->resolveState();
}

void
GenericSchedulerThread::run()
{
#ifdef DEBUG
    boost_adaptbx::floating_point::exception_trapping trap(boost_adaptbx::floating_point::exception_trapping::division_by_zero |
                                                           boost_adaptbx::floating_point::exception_trapping::invalid |
                                                           boost_adaptbx::floating_point::exception_trapping::overflow);
#endif
    for (;; ) {
        // Get the args to do the work
        TaskQueueBehaviorEnum behavior = tasksQueueBehaviour();
        ThreadStateEnum state = eThreadStateActive;
        {
            GenericThreadStartArgsPtr args;
            {
                QMutexLocker k(&_imp->enqueuedTasksMutex);
                switch (behavior) {
                    case eTaskQueueBehaviorProcessInOrder: {
                        if ( !_imp->enqueuedTasks.empty() ) {
                            args = _imp->enqueuedTasks.front();
                            _imp->enqueuedTasks.pop_front();
                        }
                        break;
                    }
                    case eTaskQueueBehaviorSkipToMostRecent: {
                        if ( !_imp->enqueuedTasks.empty() ) {
                            args = _imp->enqueuedTasks.back();
                            _imp->enqueuedTasks.clear();
                        }
                        break;
                    }
                }
                // Active before the task leaves the queue (enqueuedTasksMutex is held), so that hasTaskQueuedOrActive()
                // never sees an idle thread with an empty queue while a task is starting. Not when the queue was empty
                // (its tasks were dropped by clearQueuedTasks() after their start request): the thread would look
                // active for a moment without a task (#2239)
                if (args) {
                    _imp->setThreadState(eThreadStateActive);
                }
            }
            if (args) {
                Q_EMIT stateChanged( (int)state );
            }
            
            
            if ( args && !args->isNull() ) {
                // Do the work!
                state = threadLoopOnce(args);
            }
        }  // GenericThreadStartArgsPtr args;
        
        // The implementation might call resolveState from threadLoopOnce. If not, it will return eThreadStateActive by default so make
        // sure resolveState was called at least once
        if (state == eThreadStateActive) {
            // Returns eThreadStateActive if the thread was not aborted, otherwise returns eThreadStateAborted if aborted or eThreadStateStopped
            // if we must stop
            state = _imp->resolveState();
        }

        // Handle abort and termination requests
        // If the thread has not been aborted, put it asleep
        if (state == eThreadStateActive) {
            state = eThreadStateIdle;
        }
        if (state != eThreadStateStopped) {
            QMutexLocker k(&_imp->mustQuitMutex);
            // A subclass returns Stopped once resolveState() has returned it (see threadLoopOnce()): the quit is then
            // consumed, and a thread going on would be reached by no quit any more
            assert(!_imp->stopping);
            _imp->stopping = false;
        }

        _imp->setThreadState(state);
        Q_EMIT stateChanged( (int)state );

        if (state == eThreadStateStopped) {
            // The thread is now stopped
#ifdef TRACE_GENERIC_SCHEDULER_THREAD
            qDebug() << getThreadName().c_str() << ": Quitting thread";
#endif

            bool droppedTasks = false;
            {
                // An abort requested before the quit (e.g. by quitThread()) is complete: wake the threads
                // waiting in waitForAbortToComplete_*(), which would otherwise wait forever.
                // Drop the tasks queued while that abort was pending, if the quit (quitThread()) has not dropped them
                // already: the thread may stop before the quit clears the queues.
                QMutexLocker tasksLocker(&_imp->enqueuedTasksMutex);
                QMutexLocker k(&_imp->abortRequestedMutex);
                droppedTasks = !_imp->queuedTaskWhileProcessingAbort.empty();
                _imp->queuedTaskWhileProcessingAbort.clear();
                if (_imp->abortRequested > 0) {
                    _imp->abortRequested = 0;
                    _imp->abortRequestedCond.wakeAll();
                }
            }
            if (droppedTasks) {
                // before run() decides to return: no subclass code runs once it has (startTask() waits for it)
                onQueuedTasksDropped();
            }

            QMutexLocker k(&_imp->mustQuitMutex);
            _imp->mustQuit = false;
            _imp->mustQuitCond.wakeAll();
            if (_imp->restartPending) {
                // startTask() queued a task while the thread was stopping (a quit that allowed restarts): go on with it,
                // as a start would. The waits for the quit (waitForThreadsToQuit_internal(), woken above) return
                // without joining the thread
                _imp->restartPending = false;
                _imp->stopping = false;
                continue;
            }
            _imp->exiting = true;

            return;
        }
        
        // Reset the abort requested flag:
        // If a thread A called abortThreadedTask() multiple times and the scheduler thread B was running in the meantime, it could very well
        // stop and wait in the startRequestsCond
        // Whether tasks are left in the queue: the tasks queued while an abort was pending, moved into the queue below, have
        // no start request left when the thread woke up for them (an abort that came after the end of the previous task)
        bool tasksLeft = false;
        {
            QMutexLocker tasksLocker(&_imp->enqueuedTasksMutex);
            QMutexLocker k(&_imp->abortRequestedMutex);
            if (state == eThreadStateAborted) {
                // If the processing was aborted, clear task that were requested prior to the abort flag was passed, and insert the task that were posted
                // after the abort was requested up until now
#ifdef TRACE_GENERIC_SCHEDULER_THREAD
                qDebug() << getThreadName().c_str() << ": Thread going idle after being aborted. " << _imp->queuedTaskWhileProcessingAbort.size() << "tasks were pushed while abort being processed.";
#endif
                if (behavior == eTaskQueueBehaviorProcessInOrder) {
                    _imp->enqueuedTasks.clear();
                }
            } else {
#ifdef TRACE_GENERIC_SCHEDULER_THREAD
                qDebug() << getThreadName().c_str() << ": Thread going idle normally.";
#endif
            }
            // Also after a task that was not aborted: an abort that came after its last check is reset below, and the
            // tasks started while it was pending would otherwise never run (#3054)
            _imp->enqueuedTasks.splice(_imp->enqueuedTasks.end(), _imp->queuedTaskWhileProcessingAbort);

            if (_imp->abortRequested > 0) {
                _imp->abortRequested = 0;
                _imp->abortRequestedCond.wakeAll();
            }
            tasksLeft = !_imp->enqueuedTasks.empty();
        }


        // Don't wait for a start request while tasks are queued: they would stay queued, and hasTaskQueuedOrActive() true,
        // until the next start request (#2239)
        if (!tasksLeft) {
            QMutexLocker l(&_imp->startRequestsMutex);
            while (_imp->startRequests <= 0) {
                _imp->startRequestsCond.wait(l.mutex());
            }
            ///We got the request
            if (_imp->startRequests > 0) {
                --_imp->startRequests;
            }
#ifdef TRACE_GENERIC_SCHEDULER_THREAD
            qDebug() << getThreadName().c_str() << ": Received start request, startRequest = " << _imp->startRequests;
#endif
        }
    } // for (;;)
} // run()

bool
GenericSchedulerThread::requestExecutionOnMainThread(const GenericThreadExecOnMainThreadArgsPtr& inArgs)
{
    // We must be within the run() function
    assert(QThread::currentThread() == this);
    // a null request would look like none (runPendingExecutionOnMainThread())
    assert(inArgs);
    assert(getThreadState() == eThreadStateActive);
#ifndef NDEBUG
    {
        // not once resolveState() has returned eThreadStateStopped: stopThreadBeforeDestruction() joins a stopping thread
        // with a plain wait(), which neither runs nor drops the request (a deadlock)
        QMutexLocker k(&_imp->mustQuitMutex);
        assert(!_imp->stopping);
    }
#endif

    {
        QMutexLocker processLocker (&_imp->executingOnMainThreadMutex);
        assert(!_imp->executingOnMainThread);
        _imp->executingOnMainThread = true;
        _imp->pendingExecOnMainThreadArgs = inArgs;
        _imp->execOnMainThreadDropped = false;
    }

    Q_EMIT executionOnMainThreadRequested(inArgs);

    // A main thread that is blocked waiting for this thread to quit or to finish an abort doesn't process the signal:
    // it runs the request itself (runPendingExecutionOnMainThread())
    {
        QMutexLocker k(&_imp->mustQuitMutex);
        _imp->mustQuitCond.wakeAll();
    }
    {
        QMutexLocker k(&_imp->abortRequestedMutex);
        _imp->abortRequestedCond.wakeAll();
    }

    QMutexLocker processLocker (&_imp->executingOnMainThreadMutex);
    while (_imp->executingOnMainThread) {
        _imp->executingOnMainThreadCond.wait(processLocker.mutex());
    }

    return !_imp->execOnMainThreadDropped;
}

bool
GenericSchedulerThreadPrivate::runPendingExecutionOnMainThread()
{
    assert( QThread::currentThread() == qApp->thread() );
    GenericThreadExecOnMainThreadArgsPtr args;
    {
        QMutexLocker processLocker (&executingOnMainThreadMutex);
        args.swap(pendingExecOnMainThreadArgs);
    }
    if (!args) {
        return false;
    }
    _p->executeOnMainThread(args);

    QMutexLocker processLocker (&executingOnMainThreadMutex);
    assert(executingOnMainThread);
    executingOnMainThread = false;

    // There can only be one-thread waiting and this is this the GenericSchedulerThread thread
    executingOnMainThreadCond.wakeOne();

    return true;
}

void
GenericSchedulerThread::onExecutionOnMainThreadReceived(const GenericThreadExecOnMainThreadArgsPtr& args)
{
    assert( QThread::currentThread() == qApp->thread() );
    Q_UNUSED(args);
    // Nothing to run if a main thread that waited for this thread ran the request already (or dropped it)
    _imp->runPendingExecutionOnMainThread();
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_GenericSchedulerThread.cpp"
