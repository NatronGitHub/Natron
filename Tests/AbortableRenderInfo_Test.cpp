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

// #2887: an AbortableRenderInfo made on a thread without an event loop, such as a thread of a QThreadPool, leaves
// no object behind on that thread, whether it is aborted or not, on that thread or on another one. An object
// released with deleteLater() there is never deleted: only an event loop of that thread processes it, and the pool
// threads never exit (AppManager sets no expiry). The info had such an object, an abort timer (a QTimer), so the
// Tracker leaked one per track per tracked frame. The test counts the QObjects constructed and destroyed on the pool
// thread, with the object hooks of QtCore (qtHookData, the ones that GammaRay uses).
//
// #2886: a render that still runs after its abort is reported ("render not responding") whatever thread made its
// abort info, also a thread without an event loop (render, scheduler and pool threads, the main thread in background
// mode), where a QTimer never fires. The AppManager's AbortedRenderWatchdog thread reports it: in the error log here
// (background mode).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/ThreadPool.h"

#include "TestUtils.h"

QT_BEGIN_NAMESPACE
// QtCore's object hooks (QtCore/private/qhooks_p.h, the same in Qt 5 and Qt 6): qtHookData[3] is called by every
// QObject constructor and qtHookData[4] by every QObject destructor
extern quintptr Q_CORE_EXPORT qtHookData[];
QT_END_NAMESPACE

NATRON_NAMESPACE_USING

namespace {
enum QtHookIndex
{
    eQtHookAddQObject = 3,
    eQtHookRemoveQObject = 4,
};

typedef void (*QObjectHook)(QObject*);

QObjectHook previousAddHook = nullptr;
QObjectHook previousRemoveHook = nullptr;

// Counted on the thread that sets countObjects only
thread_local bool countObjects = false;
thread_local int objectsAdded = 0;
thread_local int objectsRemoved = 0;

void
onAddQObject(QObject* o)
{
    if (countObjects) {
        ++objectsAdded;
    }
    if (previousAddHook) {
        previousAddHook(o);
    }
}

void
onRemoveQObject(QObject* o)
{
    if (countObjects) {
        ++objectsRemoved;
    }
    if (previousRemoveHook) {
        previousRemoveHook(o);
    }
}

class AbortableRenderInfoTest
    : public ::testing::Test
{
protected:
    void SetUp() override
    {
        previousAddHook = reinterpret_cast<QObjectHook>(qtHookData[eQtHookAddQObject]);
        previousRemoveHook = reinterpret_cast<QObjectHook>(qtHookData[eQtHookRemoveQObject]);
        qtHookData[eQtHookAddQObject] = reinterpret_cast<quintptr>(&onAddQObject);
        qtHookData[eQtHookRemoveQObject] = reinterpret_cast<quintptr>(&onRemoveQObject);
    }

    void TearDown() override
    {
        _pool.waitForDone();
        qtHookData[eQtHookAddQObject] = reinterpret_cast<quintptr>(previousAddHook);
        qtHookData[eQtHookRemoveQObject] = reinterpret_cast<quintptr>(previousRemoveHook);
    }

    // The QObjects constructed and not destroyed on the pool thread by job, counted in the job itself: the pool
    // thread processes its posted events, the deleteLater() calls included, only when it exits, and
    // waitForDone() makes it exit
    int objectsLeftOnPoolThread(const std::function<void()>& job)
    {
        int left = 0;

        _pool.start([&job, &left] {
            objectsAdded = 0;
            objectsRemoved = 0;
            countObjects = true;
            job();
            countObjects = false;
            left = objectsAdded - objectsRemoved;
        });
        _pool.waitForDone();

        return left;
    }

private:
    QThreadPool _pool;
};
} // anonymous namespace

// The infos of the Tracker and of the actions, which are never aborted, and infos aborted on the pool thread and
// from another thread
TEST_F(AbortableRenderInfoTest, InfosMadeOnAPoolThreadLeaveNoObject)
{
    auto makeInfos = [] {
        for (int i = 0; i < 10; ++i) {
            AbortableRenderInfoPtr info = AbortableRenderInfo::create(false, 0);
            AbortableRenderInfoPtr abortableInfo = AbortableRenderInfo::create(true, 0);
        }
        AbortableRenderInfoPtr abortedHere = AbortableRenderInfo::create(true, 0);
        abortedHere->setAborted();
        EXPECT_TRUE( abortedHere->isAborted() );
        AbortableRenderInfoPtr abortedElsewhere = AbortableRenderInfo::create(true, 0);
        std::thread aborter([&abortedElsewhere] {
            abortedElsewhere->setAborted();
        });
        aborter.join();
        EXPECT_TRUE( abortedElsewhere->isAborted() );
    };

    EXPECT_EQ( 0, objectsLeftOnPoolThread(makeInfos) );
}

namespace {
// A render thread without an event loop (it overrides run()), like the render, scheduler and pool threads: it makes
// the abort info of its render, enters an action of node, and stays there until release()
class StalledRenderThread
    : public QThread
    , public AbortableThread
{
public:
    explicit StalledRenderThread(const NodePtr& node)
        : QThread()
        , AbortableThread(this)
        , _node(node)
    {
        setThreadName("StalledRenderThread");
    }

    StalledRenderThread(const StalledRenderThread&) = delete;
    StalledRenderThread& operator=(const StalledRenderThread&) = delete;

    ~StalledRenderThread() override
    {
        release();
        wait();
    }

    // The abort info of the render, once the thread is in the action (once)
    AbortableRenderInfoPtr waitUntilInTheAction()
    {
        return _infoPromise.get_future().get();
    }

    // Leaves the action, ending the render
    void release()
    {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _released = true;
        }
        _releasedCondition.notify_all();
    }

private:
    void run() override
    {
        AbortableRenderInfoPtr info = AbortableRenderInfo::create(true /*canAbort*/, 0);
        setAbortInfo( false, info, EffectInstancePtr() );
        setCurrentActionInfos(kAction, _node);
        _infoPromise.set_value(info);
        {
            std::unique_lock<std::mutex> lock(_mutex);
            _releasedCondition.wait(lock, [this] { return _released; });
        }
        setCurrentActionInfos( std::string(), NodePtr() );
        clearAbortInfo();
    }

public:
    static constexpr const char* kAction = "natronTestStalledAction";

private:
    const NodePtr _node;
    std::promise<AbortableRenderInfoPtr> _infoPromise;
    std::mutex _mutex;
    std::condition_variable _releasedCondition;
    bool _released = false;
};

// With the watchdog of the app at a short timeout, restored after the test, and a Dot to stall in
class AbortedRenderWatchdogTest
    : public ::testing::Test
{
protected:
    static constexpr std::chrono::milliseconds kTimeout{100};

    void SetUp() override
    {
        _watchdog = appPTR->getAbortedRenderWatchdog();
        ASSERT_TRUE(_watchdog);
        _savedTimeout = _watchdog->timeout();
        _watchdog->setTimeout(kTimeout);
        appPTR->clearErrorLog_mt_safe();
        _node = _nodes.create(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(_node) );
    }

    void TearDown() override
    {
        if (_watchdog) {
            _watchdog->setTimeout(_savedTimeout);
        }
        appPTR->clearErrorLog_mt_safe();
    }

    // The error log entries that report a stall of the test's action in the test's node
    int stallReports() const
    {
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        int n = 0;
        const QString nodeName = QString::fromUtf8( _node->getFullyQualifiedName().c_str() );
        for (std::list<LogEntry>::const_iterator it = log.begin(); it != log.end(); ++it) {
            if ( it->message.contains(nodeName) && it->message.contains( QString::fromUtf8(StalledRenderThread::kAction) ) ) {
                ++n;
            }
        }

        return n;
    }

    // Waits until a stall is reported, at most maxMs
    bool waitForStallReport(int maxMs) const
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < maxMs) {
            if (stallReports() > 0) {
                return true;
            }
            QThread::msleep(5);
        }

        return stallReports() > 0;
    }

    AbortedRenderWatchdog* _watchdog = nullptr;
    std::chrono::milliseconds _savedTimeout{0};
    NatronTest::NodeScope _nodes;
    NodePtr _node;
};
} // anonymous namespace

// The render's info was made on a thread without an event loop and aborted from another thread: the stall is
// reported once the timeout is over, not before, in the error log in background mode (#2886)
TEST_F(AbortedRenderWatchdogTest, StalledRenderOnAThreadWithoutEventLoopIsReported)
{
    ASSERT_TRUE( appPTR->isBackground() );
    StalledRenderThread thread(_node);
    thread.start();
    AbortableRenderInfoPtr info = thread.waitUntilInTheAction();
    QElapsedTimer sinceAbort;
    sinceAbort.start();
    info->setAborted();

    EXPECT_TRUE( waitForStallReport(10000) ) << "the stalled render was not reported";
    EXPECT_GE( sinceAbort.elapsed(), kTimeout.count() ) << "reported before the timeout";
    // a second report would come one timeout after the first one
    QThread::msleep( 3 * kTimeout.count() );
    EXPECT_EQ(1, stallReports() ) << "reported more than once";
    thread.release();
}

// A render that ends before the timeout after its abort is not reported: the watchdog forgets it at once, so that
// nothing is left to report. With a long timeout, so that a busy machine can't make the render late
TEST_F(AbortedRenderWatchdogTest, RenderThatEndsInTimeIsNotReported)
{
    _watchdog->setTimeout( std::chrono::hours(1) );
    StalledRenderThread thread(_node);
    thread.start();
    AbortableRenderInfoPtr info = thread.waitUntilInTheAction();
    info->setAborted();
    EXPECT_TRUE( _watchdog->isWatching( info.get() ) );
    thread.release();
    thread.wait();
    EXPECT_FALSE( _watchdog->isWatching( info.get() ) ) << "the watchdog still watches a render that ended";
    EXPECT_EQ( 0, stallReports() );
}

// stop() (the AppManager's destructor calls it) returns at once with renders pending, drops them without reporting
// them, and the watchdog then ignores new aborts
TEST_F(AbortedRenderWatchdogTest, StopWithPendingRendersReportsNothing)
{
    StalledRenderThread thread(_node);
    thread.start();
    AbortableRenderInfoPtr info = thread.waitUntilInTheAction();
    {
        AbortedRenderWatchdog watchdog( std::chrono::hours(1) );
        watchdog.watch(info);
        EXPECT_TRUE( watchdog.isWatching( info.get() ) );
        QElapsedTimer timer;
        timer.start();
        watchdog.stop();
        EXPECT_LT( timer.elapsed(), 1000 ) << "stop() waited for a deadline";
        EXPECT_FALSE( watchdog.isWatching( info.get() ) );
        watchdog.watch(info);
        EXPECT_FALSE( watchdog.isWatching( info.get() ) ) << "watched after stop()";
    }
    {
        // the destructor stops it too
        QElapsedTimer timer;
        timer.start();
        {
            AbortedRenderWatchdog watchdog( std::chrono::hours(1) );
            watchdog.watch(info);
        }
        EXPECT_LT( timer.elapsed(), 1000 ) << "the destructor waited for a deadline";
    }
    EXPECT_EQ( 0, stallReports() );
    thread.release();
}
