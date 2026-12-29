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
#include <thread>
#include <type_traits>

#include <gtest/gtest.h>

// The annotated wrappers of Qt's locks (Global/QtLocks.h), a functional test: inside namespace Natron the Qt names are
// the wrappers, which lock as Qt's classes do (a null lock locks nothing; unlock() and relock(); the recursive types
// are taken again by their owner; a QWaitCondition waits on a locker's mutex).

NATRON_NAMESPACE_ENTER

static_assert(!std::is_same<QMutex, ::QMutex>::value, "QMutex in namespace Natron is the annotated wrapper");
static_assert(!std::is_same<QReadWriteLock, ::QReadWriteLock>::value, "so is QReadWriteLock");
static_assert(!std::is_same<QWaitCondition, ::QWaitCondition>::value, "and QWaitCondition");

namespace {
// Whether another thread can lock m now (and unlock it at once)
template <typename MUTEX>
bool
otherThreadCanLock(MUTEX& m)
{
    bool locked = false;
    std::thread t([&]() {
        if ( m.tryLock() ) {
            m.unlock();
            locked = true;
        }
    });
    t.join();

    return locked;
}

bool
otherThreadCanLockForRead(QReadWriteLock& l)
{
    bool locked = false;
    std::thread t([&]() {
        if ( l.tryLockForRead() ) {
            l.unlock();
            locked = true;
        }
    });
    t.join();

    return locked;
}
} // anonymous namespace

// A locker of a null lock locks nothing, as Qt's do; unlock() and relock() release and take the lock again
TEST(QtLocks, LockersLockUnlockAndRelock)
{
    {
        QMutexLocker none( static_cast<QMutex*>(nullptr) );
        none.unlock();
        none.relock();
        EXPECT_EQ( none.mutex(), nullptr );
        QReadLocker noRead( static_cast<QReadWriteLock*>(nullptr) );
        QWriteLocker noWrite( static_cast<QReadWriteLock*>(nullptr) );
    }

    QMutex m;
    {
        QMutexLocker k(&m);
        EXPECT_EQ( k.mutex(), &m );
        EXPECT_FALSE( otherThreadCanLock(m) );
        k.unlock();
        EXPECT_TRUE( otherThreadCanLock(m) );
        k.relock();
        EXPECT_FALSE( otherThreadCanLock(m) );
    }
    EXPECT_TRUE( otherThreadCanLock(m) );

    QReadWriteLock l;
    {
        QReadLocker r(&l);
        EXPECT_TRUE( otherThreadCanLockForRead(l) );
        r.unlock();
        QWriteLocker w(&l);
        EXPECT_FALSE( otherThreadCanLockForRead(l) );
        w.unlock();
        EXPECT_TRUE( otherThreadCanLockForRead(l) );
    }
}

// QRecursiveMutex and QRecursiveReadWriteLock are taken again by the thread that holds them, and by no other thread
TEST(QtLocks, RecursiveTypesAreTakenAgainByTheirOwner)
{
    QRecursiveMutex rm;
    {
        QMutexLocker k1(&rm);
        QMutexLocker k2(&rm);
        EXPECT_EQ( k2.mutex(), nullptr ); // no condition waits on a recursive mutex
        EXPECT_FALSE( otherThreadCanLock(rm) );
    }
    EXPECT_TRUE( otherThreadCanLock(rm) );

    QRecursiveReadWriteLock rl;
    {
        QWriteLocker w1(&rl);
        QWriteLocker w2(&rl);
        bool readByOther = false;
        std::thread t([&]() {
            if ( rl.tryLockForRead() ) {
                rl.unlock();
                readByOther = true;
            }
        });
        t.join();
        EXPECT_FALSE(readByOther);
    }
    {
        QReadLocker r1(&rl);
        QReadLocker r2(&rl);
    }
    if ( rl.tryLockForWrite() ) {
        rl.unlock();
    } else {
        ADD_FAILURE() << "the lock is still held";
    }
}

// QWaitCondition waits on the mutex of a QMutexLocker, which it releases while it waits
TEST(QtLocks, WaitConditionReleasesTheMutexWhileItWaits)
{
    QMutex m;
    QWaitCondition c;
    bool ready = false;

    {
        QMutexLocker k(&m);
        EXPECT_FALSE( c.wait(k.mutex(), 10) ); // times out
    }

    std::thread waker;
    {
        QMutexLocker k(&m);
        // started with m locked: it can lock m only once wait() has released it
        waker = std::thread([&]() {
            QMutexLocker w(&m);
            ready = true;
            c.wakeAll();
        });
        while (!ready) {
            if ( !c.wait(k.mutex(), 10000) ) {
                ADD_FAILURE() << "not woken";
                break;
            }
        }
    }
    waker.join();
    EXPECT_TRUE(ready);
}

NATRON_NAMESPACE_EXIT
