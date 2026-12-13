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
// no object behind on that thread. It made its abort timer, a QTimer, in its constructor and deleted it with
// deleteLater(), which only an event loop of that thread processes: the pool threads never exit (AppManager sets
// no expiry), so each info leaked a QTimer, one per track per tracked frame in the Tracker. The test counts the
// QObjects constructed and destroyed on the pool thread, with the object hooks of QtCore (qtHookData, the ones that
// GammaRay uses).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <thread>

#include <gtest/gtest.h>

#include <QtCore/QObject>
#include <QtCore/QThreadPool>

#include "Engine/AbortableRenderInfo.h"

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
    // thread processes its posted events, the deleteLater() of the timer included, only when it exits, and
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

// The infos of the Tracker and of the actions, which are never aborted
TEST_F(AbortableRenderInfoTest, InfoMadeOnAPoolThreadLeavesNoObject)
{
    auto makeInfos = [] {
        for (int i = 0; i < 10; ++i) {
            AbortableRenderInfoPtr info = AbortableRenderInfo::create(false, 0);
            AbortableRenderInfoPtr abortableInfo = AbortableRenderInfo::create(true, 0);
        }
    };

    EXPECT_EQ( 0, objectsLeftOnPoolThread(makeInfos) );
}

// Aborted on the pool thread: the timer is made and started there, and deleted with the info
TEST_F(AbortableRenderInfoTest, InfoAbortedOnItsPoolThreadLeavesNoObject)
{
    auto abortInfo = [] {
        AbortableRenderInfoPtr info = AbortableRenderInfo::create(true, 0);
        info->setAborted();
        EXPECT_TRUE( info->isAborted() );
    };

    EXPECT_EQ( 0, objectsLeftOnPoolThread(abortInfo) );
}

// Aborted on another thread: the pool thread, which runs no event loop, never starts the timer
TEST_F(AbortableRenderInfoTest, InfoAbortedOnAnotherThreadLeavesNoObject)
{
    auto abortInfoElsewhere = [] {
        AbortableRenderInfoPtr info = AbortableRenderInfo::create(true, 0);
        std::thread aborter([&info] {
            info->setAborted();
        });
        aborter.join();
        EXPECT_TRUE( info->isAborted() );
    };

    EXPECT_EQ( 0, objectsLeftOnPoolThread(abortInfoElsewhere) );
}
