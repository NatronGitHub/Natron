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

#include "AbortableRenderInfo.h"

#include <atomic>
#include <set>
#include <sstream>
#include <string>
#include <cassert>

#include <QMutex>
#include <QAtomicInt>
#include <QDateTime>
#include <QMetaObject>

#include "Engine/AppManager.h"
#include "Engine/GPUContextPool.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/ThreadPool.h"
#include "Engine/Timer.h"

NATRON_NAMESPACE_ENTER

typedef std::set<AbortableThread*> ThreadSet;

struct AbortableRenderInfoPrivate
{
    bool canAbort;
    bool isInteractive;
    QAtomicInt aborted;
    U64 age;
    mutable QMutex threadsMutex;
    ThreadSet threadsForThisRender;

    AbortableRenderInfoPrivate(bool canAbort,
                               U64 age,
                               bool isInteractive)
        : canAbort(canAbort)
        , isInteractive(isInteractive)
        , aborted()
        , age(age)
        , threadsMutex()
        , threadsForThisRender()
    {
        aborted.fetchAndStoreAcquire(0);
    }
};

AbortableRenderInfo::AbortableRenderInfo()
    : _imp( new AbortableRenderInfoPrivate(true, 0, false) )
{
}

AbortableRenderInfo::AbortableRenderInfo(bool canAbort,
                                         U64 age,
                                         bool isInteractive)
    : _imp( new AbortableRenderInfoPrivate(canAbort, age, isInteractive) )
{
}

AbortableRenderInfo::~AbortableRenderInfo()
{
    // the watchdog keeps a weak pointer: an entry left by this info is dropped at its deadline
}

U64
AbortableRenderInfo::getRenderAge() const
{
    return _imp->age;
}

bool
AbortableRenderInfo::canAbort() const
{
    return _imp->canAbort;
}

bool
AbortableRenderInfo::isAborted() const
{
    return (int)_imp->aborted > 0;
}

bool
AbortableRenderInfo::isInteractive() const
{
    return _imp->isInteractive;
}

void
AbortableRenderInfo::setAborted()
{
    int abortedValue = _imp->aborted.fetchAndAddAcquire(1);

    if (abortedValue > 0) {
        return;
    }
    // the frame renders waiting for an OpenGL context check their abort (OpenGLFrameLease)
    if ( appPTR && appPTR->getGPUContextPool() ) {
        appPTR->getGPUContextPool()->wake();
    }
    // reported if it still runs after the timeout, whatever thread made this info and aborts it (#2886)
    if ( appPTR && appPTR->getAbortedRenderWatchdog() ) {
        appPTR->getAbortedRenderWatchdog()->watch( shared_from_this() );
    }
}

void
AbortableRenderInfo::registerThreadForRender(AbortableThread* thread)
{
    QMutexLocker k(&_imp->threadsMutex);

    _imp->threadsForThisRender.insert(thread);
}

bool
AbortableRenderInfo::unregisterThreadForRender(AbortableThread* thread)
{
    bool ret = false;
    bool threadsEmpty = false;
    {
        QMutexLocker k(&_imp->threadsMutex);
        ThreadSet::iterator found = _imp->threadsForThisRender.find(thread);

        if ( found != _imp->threadsForThisRender.end() ) {
            _imp->threadsForThisRender.erase(found);
            ret = true;
        }
        threadsEmpty = _imp->threadsForThisRender.empty();
    }

    // Nothing left to report once no thread runs for this render: after the lock, which the watchdog's report takes.
    // The watchdog forgets the render the first time no thread is left: a thread that registers later is not watched
    if ( threadsEmpty && isAborted() && appPTR && appPTR->getAbortedRenderWatchdog() ) {
        appPTR->getAbortedRenderWatchdog()->unwatch(this);
    }

    return ret;
}

namespace {
// A stalled thread, as reportStalledThreads() lists it
struct StalledThread
{
    std::string threadName;
    std::string actionName;
    NodePtr node;
};

// Set on the main thread while a "render not responding" dialog is shown: the reports made meanwhile go to the error
// log, instead of one more dialog per stalled render, nested in the event loop of the first one
std::atomic<bool> stallDialogShown{false};

void
writeStallToErrorLog(const std::string& report)
{
    appPTR->writeToErrorLog_mt_safe( AbortableRenderInfo::tr("A render is not responding"), QDateTime::currentDateTime(), QString::fromUtf8( report.c_str() ) );
}
} // anonymous namespace

void
AbortableRenderInfo::reportStalledThreads()
{
    if (!appPTR) {
        return;
    }
    std::vector<StalledThread> stalled;
    {
        // Under the lock, so that no thread unregisters and ends meanwhile: then the thread's own mutex
        // (getCurrentActionInfos()), which is never held while this one is taken
        QMutexLocker k(&_imp->threadsMutex);
        for (ThreadSet::const_iterator it = _imp->threadsForThisRender.begin(); it != _imp->threadsForThisRender.end(); ++it) {
            StalledThread t;
            (*it)->getCurrentActionInfos(&t.actionName, &t.node);
            if (t.node) {
                t.threadName = (*it)->getThreadName();
                stalled.push_back(t);
            }
        }
    }
    if ( stalled.empty() ) {
        // ended, or not in an action of a node
        return;
    }

    const std::chrono::milliseconds timeout = appPTR->getAbortedRenderWatchdog() ? appPTR->getAbortedRenderWatchdog()->timeout() : std::chrono::milliseconds(0);
    QString timeoutStr = Timer::printAsTime(timeout.count() / 1000., false);
    std::stringstream ss;

    ss << tr("One or more renders have not responded to the abort request of %1 for %2.").arg ( QString::fromUtf8( NATRON_APPLICATION_NAME) ).arg(timeoutStr).toStdString() << std::endl;
    ss << tr("This is likely due to a render taking too long in a plug-in.").toStdString() << std::endl << std::endl;
    ss << tr("List of stalled render(s):").toStdString() << std::endl << std::endl;

    // Don't show a dialog on timeout for readers and writers since reading/writing from/to a file may be long and most
    // libraries don't provide write callbacks anyway
    bool hasReaderOrWriter = false;
    for (std::vector<StalledThread>::const_iterator it = stalled.begin(); it != stalled.end(); ++it) {
        EffectInstancePtr effect = it->node->getEffectInstance();
        if ( effect && ( effect->isReader() || effect->isWriter() ) ) {
            hasReaderOrWriter = true;
        }
        std::string nodeName = it->node->getFullyQualifiedName();
        std::string pluginId = it->node->getPluginID();

        ss << " - " << it->threadName  << tr(" stalled in:").toStdString() << std::endl << std::endl;

        if ( !nodeName.empty() ) {
            ss << "    Node: " << nodeName << std::endl;
        }
        if ( !pluginId.empty() ) {
            ss << "    Plugin: " << pluginId << std::endl;
        }
        if ( !it->actionName.empty() ) {
            ss << "    Action: " << it->actionName << std::endl;
        }
        ss << std::endl;
    }

    const std::string report = ss.str();
    if ( appPTR->isBackground() || !_imp->isInteractive || hasReaderOrWriter || stallDialogShown.load() ) {
        writeStallToErrorLog(report);

        return;
    }

    // The dialog runs on the main thread, and the watchdog doesn't wait for it: it must not block the watchdog, which
    // the main thread stops and joins at exit. The pointer keeps this info alive until the dialog returns
    AbortableRenderInfoPtr thisShared = shared_from_this();
    QMetaObject::invokeMethod(QCoreApplication::instance(), [thisShared, report]() {
        if ( !appPTR->getTopLevelInstance() ) {
            // quitting: Dialogs::questionDialog() would answer Yes, and kill the threads, without asking
            writeStallToErrorLog(report);

            return;
        }
        {
            // the render may have ended since the report (the main thread was busy, e.g. waiting for it): nothing to
            // kill, but the stall is still reported
            QMutexLocker k(&thisShared->_imp->threadsMutex);
            if ( thisShared->_imp->threadsForThisRender.empty() ) {
                writeStallToErrorLog(report);

                return;
            }
        }
        if ( stallDialogShown.exchange(true) ) {
            // posted before the dialog that is shown now
            writeStallToErrorLog(report);

            return;
        }
        std::stringstream message;
        message << report;
        message << tr("Would you like to kill these renders?").toStdString() << std::endl << std::endl;
        message << tr("WARNING: Killing them may not work or may leave %1 in a bad state. The application may crash or freeze as a consequence of this. It is advised to restart %1 instead.").arg( QString::fromUtf8( NATRON_APPLICATION_NAME) ).toStdString();
        StandardButtonEnum reply = Dialogs::questionDialog(tr("A render is not responding").toStdString(), message.str(), false, StandardButtons(eStandardButtonYes | eStandardButtonNo), eStandardButtonNo);
        stallDialogShown.store(false);
        if (reply == eStandardButtonYes) {
            // Kill threads
            QMutexLocker k(&thisShared->_imp->threadsMutex);
            for (ThreadSet::const_iterator it = thisShared->_imp->threadsForThisRender.begin(); it != thisShared->_imp->threadsForThisRender.end(); ++it) {
                (*it)->killThread();
            }
        }
    }, Qt::QueuedConnection);
} // AbortableRenderInfo::reportStalledThreads

AbortedRenderWatchdog::AbortedRenderWatchdog(std::chrono::milliseconds timeout)
    : _timeout(timeout)
{
}

AbortedRenderWatchdog::~AbortedRenderWatchdog()
{
    stop();
}

void
AbortedRenderWatchdog::watch(const AbortableRenderInfoPtr& info)
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_stopRequested) {
            return;
        }
        Entry& e = _entries[info.get()];
        e.deadline = Clock::now() + _timeout;
        e.info = info;
        if ( !_thread.joinable() ) {
            _thread = std::thread(&AbortedRenderWatchdog::run, this);
        }
    }
    _wake.notify_one();
}

void
AbortedRenderWatchdog::unwatch(const AbortableRenderInfo* info)
{
    // no notification: the thread wakes at a deadline that may now be gone, and goes back to sleep
    std::lock_guard<std::mutex> lock(_mutex);

    _entries.erase(info);
}

void
AbortedRenderWatchdog::stop()
{
    std::thread thread;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _stopRequested = true;
        _entries.clear();
        thread = std::move(_thread);
    }
    _wake.notify_one();
    if ( thread.joinable() ) {
        thread.join();
    }
}

bool
AbortedRenderWatchdog::isWatching(const AbortableRenderInfo* info) const
{
    std::lock_guard<std::mutex> lock(_mutex);

    return _entries.find(info) != _entries.end();
}

std::chrono::milliseconds
AbortedRenderWatchdog::timeout() const
{
    std::lock_guard<std::mutex> lock(_mutex);

    return _timeout;
}

void
AbortedRenderWatchdog::setTimeout(std::chrono::milliseconds timeout)
{
    std::lock_guard<std::mutex> lock(_mutex);

    _timeout = timeout;
}

void
AbortedRenderWatchdog::run()
{
    std::unique_lock<std::mutex> lock(_mutex);

    while (!_stopRequested) {
        if ( _entries.empty() ) {
            _wake.wait(lock, [this] { return _stopRequested || !_entries.empty(); });
            continue;
        }
        EntryMap::iterator nearest = _entries.begin();
        for (EntryMap::iterator it = _entries.begin(); it != _entries.end(); ++it) {
            if (it->second.deadline < nearest->second.deadline) {
                nearest = it;
            }
        }
        const Clock::time_point deadline = nearest->second.deadline;
        if (Clock::now() < deadline) {
            // until the deadline, a new entry or stop(): the loop then looks at the entries again
            _wake.wait_until(lock, deadline);
            continue;
        }
        AbortableRenderInfoPtr info = nearest->second.info.lock();
        _entries.erase(nearest);
        if (info) {
            // without the lock: the report takes the render's locks, and the render may call unwatch()
            lock.unlock();
            info->reportStalledThreads();
            info.reset();
            lock.lock();
        }
    }
}

NATRON_NAMESPACE_EXIT
