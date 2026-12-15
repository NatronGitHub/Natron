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

#ifndef ABORTABLERENDERINFO_H
#define ABORTABLERENDERINFO_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "Global/GlobalDefines.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#include <QCoreApplication> // Q_DECLARE_TR_FUNCTIONS

#include "Engine/EngineFwd.h"


// After this amount of time, if any thread identified in this render is still remaining
// that means they are stuck probably doing a long processing that cannot be aborted or in a separate thread
// that we did not spawn. Anyway, report to the user that we cannot control this thread anymore and that it may
// waste resources (the timeout of the AppManager's AbortedRenderWatchdog).
#define NATRON_ABORT_TIMEOUT_MS 5000

NATRON_NAMESPACE_ENTER

/**
 * @brief Holds infos necessary to identify one render request and whether it was aborted or not.
 *
 * Typical usage is to start a render on a thread deriving the AbortableThread class, then make a new
 * AbortableRenderInfo object and set the info on the thread with the AbortableThread::setAbortInfo function.
 *
 * Whenever the GenericSchedulerThread::abortThreadedTask() function is called, this will set the aborted flag on this info
 * and the thread will be notified. The thread should then periodically call AbortableThread::getAbortInfo and call the AbortableRenderInfo::isAborted()
 * function to find out whether the render was aborted or not. Some renders relying on a 3rd party library might not peek the isAborted() function.
 * In this case, if this thread does not return from its task after some time that the user called setAborted(), then the user will be notified about a potentially
 * stalled render (by the AbortedRenderWatchdog of the AppManager).
 **/
struct AbortableRenderInfoPrivate;
class AbortableRenderInfo
    : public std::enable_shared_from_this<AbortableRenderInfo>
{
    Q_DECLARE_TR_FUNCTIONS(AbortableRenderInfo)

private:
    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>

    /**
     * @brief Create new infos for a specific render that can be aborted with the given age.
     * The render age identifies one single frame render in the Viewer. The older a render is, the smaller its render age is.
     * This is used in the Viewer keep and order on the render requests, even though each request runs concurrently of another.
     * This is not used by playback since in playback the ordering is controlled by the frame number.
     * isInteractive: a render of the Viewer (its current frame, playback, a paint stroke), whose stall is reported in a dialog in
     * GUI mode; the stalls of the other renders are written to the error log.
     **/
    AbortableRenderInfo(bool canAbort,
                        U64 age,
                        bool isInteractive);

    /**
     * @brief Same as AbortableRenderInfo(true, 0, false)
     **/
    AbortableRenderInfo();

public:
    // public constructors

    static AbortableRenderInfoPtr create(bool canAbort,
                                         U64 age,
                                         bool isInteractive = false)
    {
        return AbortableRenderInfoPtr( new AbortableRenderInfo(canAbort, age, isInteractive) );
    }

    static AbortableRenderInfoPtr create()
    {
        return AbortableRenderInfoPtr( new AbortableRenderInfo() );
    }

    AbortableRenderInfo(const AbortableRenderInfo&) = delete;
    AbortableRenderInfo& operator=(const AbortableRenderInfo&) = delete;

    ~AbortableRenderInfo();

    // Is this render abortable ?
    bool canAbort() const;

    // Is this render aborted ? This is extremely fast as it just dereferences an atomic integer
    bool isAborted() const;

    // Is this a render of the Viewer (its current frame, playback, a paint stroke) ?
    bool isInteractive() const;

    /**
     * @brief Set this render as aborted, cannot be reversed. This is call when the function GenericSchedulerThread::abortThreadedTask() is called.
     * The first call hands the render to the AbortedRenderWatchdog, which reports it if it still runs after its timeout.
     **/
    void setAborted();

    /**
     * @brief Get the render age. The render age identifies one single frame render in the Viewer. The older a render is, the smaller its render age is.
     * This is used in the Viewer keep and order on the render requests, even though each request runs concurrently of another.
     * This is not used by playback since in playback the ordering is controlled by the frame number.
     **/
    U64 getRenderAge() const;

    /**
     * @brief Registers the thread as part of this render request. Whenever AbortableThread::setAbortInfo is called, the thread is automatically registered
     * in this class as to be part of this render. This is used to monitor running threads for a specific render and to know if a thread has stalled when
     * the user called setAborted()
     **/
    void registerThreadForRender(AbortableThread* thread);

    /**
     * @brief Unregister the thread as part of this render, returns true
     * if it was registered and found.
     * This is called whenever a thread calls cleanupTLSForThread(), i.e:
     * when its processing is finished. The first time no thread is left, the watchdog forgets the render (a thread
     * that registers after that is not watched).
     **/
    bool unregisterThreadForRender(AbortableThread* thread);

    /**
     * @brief Called by the AbortedRenderWatchdog, on its thread, once the timeout after setAborted() is over: reports the
     * threads of this render that still run in an action of a node, if any. The report is a dialog, on the main thread, for
     * an interactive render in GUI mode (but not for readers and writers, whose libraries rarely check for aborts), and an
     * entry of the error log otherwise.
     **/
    void reportStalledThreads();

private:

    std::unique_ptr<AbortableRenderInfoPrivate> _imp;
};

/**
 * @brief The "render not responding" watchdog: one thread, owned by the AppManager, that calls
 * AbortableRenderInfo::reportStalledThreads() for the renders still running timeout() after their abort. It works for
 * the abort infos of every thread, in GUI and background mode, unlike a QTimer, which only fires on a thread that runs
 * an event loop. The thread starts at the first watch(), and sleeps until the nearest deadline (no polling).
 *
 * Its mutex is a short data mutex (see the threading model): it is held around the entries only, never while a render
 * info is called.
 **/
class AbortedRenderWatchdog
{
public:
    typedef std::chrono::steady_clock Clock;

    explicit AbortedRenderWatchdog(std::chrono::milliseconds timeout);

    AbortedRenderWatchdog(const AbortedRenderWatchdog&) = delete;
    AbortedRenderWatchdog& operator=(const AbortedRenderWatchdog&) = delete;

    // stops the thread
    ~AbortedRenderWatchdog();

    // Reports info if it still runs timeout() from now (from AbortableRenderInfo::setAborted()); does nothing once stopped
    void watch(const AbortableRenderInfoPtr& info);

    // Forgets info (from AbortableRenderInfo::unregisterThreadForRender(), when no thread of the render is left)
    void unwatch(const AbortableRenderInfo* info);

    // Stops and joins the thread, if it runs, and drops the pending renders without reporting them; watch() then does
    // nothing. A report in progress ends first.
    void stop();

    // Whether info is watched, for the tests
    bool isWatching(const AbortableRenderInfo* info) const;

    std::chrono::milliseconds timeout() const;

    // For the tests: applies to the next watch()
    void setTimeout(std::chrono::milliseconds timeout);

private:
    void run();

    struct Entry
    {
        Clock::time_point deadline;
        AbortableRenderInfoWPtr info;
    };
    typedef std::map<const AbortableRenderInfo*, Entry> EntryMap;

    mutable std::mutex _mutex; // protects all below
    std::condition_variable _wake; // a new entry, or stop()
    EntryMap _entries;
    std::chrono::milliseconds _timeout;
    bool _stopRequested = false;
    std::thread _thread;
};

NATRON_NAMESPACE_EXIT

#endif // ABORTABLERENDERINFO_H
