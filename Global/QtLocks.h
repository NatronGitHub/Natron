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

#ifndef NATRON_GLOBAL_QTLOCKS_H
#define NATRON_GLOBAL_QTLOCKS_H

/*
   Qt's lock types, annotated for Clang's thread-safety analysis
   (https://clang.llvm.org/docs/ThreadSafetyAnalysis.html).

   Qt's QMutex, QReadWriteLock and their lockers carry no annotations, so -Wthread-safety can't see them.
   This header declares wrappers with Qt's names inside namespace Natron, where all of Natron's lock code is:
   name lookup finds them before Qt's classes, so `QMutex`, `QMutexLocker`, `QReadWriteLock`, `QReadLocker`,
   `QWriteLocker`, `QRecursiveMutex` and `QWaitCondition` in Natron's code are the types below, with every
   compiler. Each one holds the Qt object and forwards to the same Qt functions, inline (so that
   Global/QtThreadSanitizer.cpp still sees every lock). Only the annotations are Clang's: elsewhere the macros
   expand to nothing.

   - QRecursiveReadWriteLock is a QReadWriteLock built in QReadWriteLock::Recursive mode. It is a type of its
     own because the analysis reads reentrancy from the type of the lock; QReadWriteLock has no RecursionMode
     constructor, so that a recursive read/write lock can only be declared with this type.
   - QWaitCondition::wait() carries no REQUIRES: most waits pass `locker.mutex()`, which the analysis can't
     relate to the mutex that the locker holds. The analysis sees the mutex as held across the wait, which is
     what the code after the wait assumes.
   - Code outside namespace Natron (Engine/Singleton.h, Global/QtThreadSanitizer.cpp) keeps Qt's types.
   - Members guarded by a mutex are declared `T member GUARDED_BY(mutex);`, helpers that expect their caller to
     hold it `void f() REQUIRES(mutex);` (see the Maintainer Guide's threading chapter).

   CMake's NATRON_THREAD_SAFETY_ANALYSIS option adds -Wthread-safety where the compiler has the
   reentrant_capability attribute (Clang 21 and later).
 */

/* The annotation macros of Clang's documentation (mutex.h). */
#if defined(__clang__) && defined(__has_attribute)
#if __has_attribute(capability)
#define NATRON_THREAD_ANNOTATION(x) __attribute__( (x) )
#endif
#endif
#ifndef NATRON_THREAD_ANNOTATION
#define NATRON_THREAD_ANNOTATION(x) // no-op
#endif

#define CAPABILITY(x) NATRON_THREAD_ANNOTATION( capability(x) )
#define SCOPED_CAPABILITY NATRON_THREAD_ANNOTATION(scoped_lockable)
#define GUARDED_BY(x) NATRON_THREAD_ANNOTATION( guarded_by(x) )
#define PT_GUARDED_BY(x) NATRON_THREAD_ANNOTATION( pt_guarded_by(x) )
#define ACQUIRED_BEFORE(...) NATRON_THREAD_ANNOTATION( acquired_before(__VA_ARGS__) )
#define ACQUIRED_AFTER(...) NATRON_THREAD_ANNOTATION( acquired_after(__VA_ARGS__) )
#define REQUIRES(...) NATRON_THREAD_ANNOTATION( requires_capability(__VA_ARGS__) )
#define REQUIRES_SHARED(...) NATRON_THREAD_ANNOTATION( requires_shared_capability(__VA_ARGS__) )
#define ACQUIRE(...) NATRON_THREAD_ANNOTATION( acquire_capability(__VA_ARGS__) )
#define ACQUIRE_SHARED(...) NATRON_THREAD_ANNOTATION( acquire_shared_capability(__VA_ARGS__) )
#define RELEASE(...) NATRON_THREAD_ANNOTATION( release_capability(__VA_ARGS__) )
#define RELEASE_SHARED(...) NATRON_THREAD_ANNOTATION( release_shared_capability(__VA_ARGS__) )
#define RELEASE_GENERIC(...) NATRON_THREAD_ANNOTATION( release_generic_capability(__VA_ARGS__) )
#define TRY_ACQUIRE(...) NATRON_THREAD_ANNOTATION( try_acquire_capability(__VA_ARGS__) )
#define TRY_ACQUIRE_SHARED(...) NATRON_THREAD_ANNOTATION( try_acquire_shared_capability(__VA_ARGS__) )
#define EXCLUDES(...) NATRON_THREAD_ANNOTATION( locks_excluded(__VA_ARGS__) )
#define ASSERT_CAPABILITY(x) NATRON_THREAD_ANNOTATION( assert_capability(x) )
#define ASSERT_SHARED_CAPABILITY(x) NATRON_THREAD_ANNOTATION( assert_shared_capability(x) )
#define RETURN_CAPABILITY(x) NATRON_THREAD_ANNOTATION( lock_returned(x) )
#define NO_THREAD_SAFETY_ANALYSIS NATRON_THREAD_ANNOTATION(no_thread_safety_analysis)

// New in Clang 21: a lock that the same thread may take again (QRecursiveMutex, QRecursiveReadWriteLock).
#if defined(__clang__) && defined(__has_attribute)
#if __has_attribute(reentrant_capability)
#define REENTRANT_CAPABILITY NATRON_THREAD_ANNOTATION(reentrant_capability)
#endif
#endif
#ifndef REENTRANT_CAPABILITY
#define REENTRANT_CAPABILITY // no-op
#endif

// shiboken parses the headers without the namespace (SBK_RUN), and no Python API uses a lock: declare nothing. Nor in
// the programs that don't link QtCore (natron-python), which include Global/Macros.h but use no lock: QT_CORE_LIB is
// defined by CMake's Qt5::Core and Qt6::Core targets.
#if defined(__cplusplus) && !defined(SBK_RUN)
#if defined(QT_CORE_LIB)

#include <cassert>
#include <climits> // ULONG_MAX

#include <QtCore/QMutex>
#include <QtCore/QReadWriteLock>
#include <QtCore/QRecursiveMutex>
#include <QtCore/QWaitCondition>

namespace Natron {
class QWaitCondition;

class CAPABILITY("mutex") QMutex
{
public:
    QMutex() = default;
    QMutex(const QMutex&) = delete;
    QMutex& operator=(const QMutex&) = delete;

    void lock() ACQUIRE() { _m.lock(); }

    bool tryLock(int timeout = 0) TRY_ACQUIRE(true) { return _m.tryLock(timeout); }

    void unlock() RELEASE() { _m.unlock(); }

    // The Qt mutex, for code that hands it to Qt (QWaitCondition::wait()).
    ::QMutex* qt() RETURN_CAPABILITY(this) { return &_m; }

private:
    ::QMutex _m;
};

class CAPABILITY("mutex") REENTRANT_CAPABILITY QRecursiveMutex
{
public:
    QRecursiveMutex() = default;
    QRecursiveMutex(const QRecursiveMutex&) = delete;
    QRecursiveMutex& operator=(const QRecursiveMutex&) = delete;

    void lock() ACQUIRE() { _m.lock(); }

    bool tryLock(int timeout = 0) TRY_ACQUIRE(true) { return _m.tryLock(timeout); }

    void unlock() RELEASE() { _m.unlock(); }

private:
    ::QRecursiveMutex _m;
};

class CAPABILITY("mutex") QReadWriteLock
{
public:
    QReadWriteLock() = default;
    QReadWriteLock(const QReadWriteLock&) = delete;
    QReadWriteLock& operator=(const QReadWriteLock&) = delete;

    void lockForRead() ACQUIRE_SHARED() { _l.lockForRead(); }

    bool tryLockForRead(int timeout = 0) TRY_ACQUIRE_SHARED(true) { return _l.tryLockForRead(timeout); }

    void lockForWrite() ACQUIRE() { _l.lockForWrite(); }

    bool tryLockForWrite(int timeout = 0) TRY_ACQUIRE(true) { return _l.tryLockForWrite(timeout); }

    // Releases the lock, whether held for reading or for writing.
    void unlock() RELEASE_GENERIC() { _l.unlock(); }

    ::QReadWriteLock* qt() RETURN_CAPABILITY(this) { return &_l; }

private:
    ::QReadWriteLock _l;
};

class CAPABILITY("mutex") REENTRANT_CAPABILITY QRecursiveReadWriteLock
{
public:
    QRecursiveReadWriteLock()
        : _l(::QReadWriteLock::Recursive)
    {
    }

    QRecursiveReadWriteLock(const QRecursiveReadWriteLock&) = delete;
    QRecursiveReadWriteLock& operator=(const QRecursiveReadWriteLock&) = delete;

    void lockForRead() ACQUIRE_SHARED() { _l.lockForRead(); }

    bool tryLockForRead(int timeout = 0) TRY_ACQUIRE_SHARED(true) { return _l.tryLockForRead(timeout); }

    void lockForWrite() ACQUIRE() { _l.lockForWrite(); }

    bool tryLockForWrite(int timeout = 0) TRY_ACQUIRE(true) { return _l.tryLockForWrite(timeout); }

    void unlock() RELEASE_GENERIC() { _l.unlock(); }

    ::QReadWriteLock* qt() RETURN_CAPABILITY(this) { return &_l; }

private:
    ::QReadWriteLock _l;
};

/* Locks a QMutex or a QRecursiveMutex for the duration of a scope; a null mutex locks nothing, as with Qt's
   QMutexLocker. A plain class (Qt 6's QMutexLocker is a template), the same with Qt 5 and Qt 6. */
class SCOPED_CAPABILITY QMutexLocker
{
public:
    explicit QMutexLocker(QMutex* m) ACQUIRE(m)
        : _m(m)
        , _rm(nullptr)
    {
        relockImpl();
    }

    explicit QMutexLocker(QRecursiveMutex* m) ACQUIRE(m)
        : _m(nullptr)
        , _rm(m)
    {
        relockImpl();
    }

    ~QMutexLocker() RELEASE()
    {
        if (_locked) {
            unlockImpl();
        }
    }

    QMutexLocker(const QMutexLocker&) = delete;
    QMutexLocker& operator=(const QMutexLocker&) = delete;

    void unlock() RELEASE()
    {
        if (_locked) {
            unlockImpl();
        }
    }

    void relock() ACQUIRE()
    {
        if (!_locked) {
            relockImpl();
        }
    }

    // The mutex, for QWaitCondition::wait(); null for a QRecursiveMutex, on which no condition can wait.
    QMutex* mutex() const { return _m; }

private:
    void relockImpl() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_m) {
            _m->lock();
            _locked = true;
        } else if (_rm) {
            _rm->lock();
            _locked = true;
        }
    }

    void unlockImpl() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_m) {
            _m->unlock();
        } else {
            _rm->unlock();
        }
        _locked = false;
    }

    QMutex* _m;
    QRecursiveMutex* _rm;
    bool _locked = false;
};

/* Lockers of a QReadWriteLock or a QRecursiveReadWriteLock for reading (QReadLocker) or writing (QWriteLocker),
   for the duration of a scope; a null lock locks nothing, as with Qt's. */
class SCOPED_CAPABILITY QReadLocker
{
public:
    explicit QReadLocker(QReadWriteLock* l) ACQUIRE_SHARED(l)
        : _l(l ? l->qt() : nullptr)
    {
        relockImpl();
    }

    explicit QReadLocker(QRecursiveReadWriteLock* l) ACQUIRE_SHARED(l)
        : _l(l ? l->qt() : nullptr)
    {
        relockImpl();
    }

    ~QReadLocker() RELEASE()
    {
        unlockImpl();
    }

    QReadLocker(const QReadLocker&) = delete;
    QReadLocker& operator=(const QReadLocker&) = delete;

    void unlock() RELEASE() { unlockImpl(); }

    void relock() ACQUIRE_SHARED() { relockImpl(); }

private:
    void relockImpl() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_l && !_locked) {
            _l->lockForRead();
            _locked = true;
        }
    }

    void unlockImpl() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_locked) {
            _l->unlock();
            _locked = false;
        }
    }

    ::QReadWriteLock* _l;
    bool _locked = false;
};

class SCOPED_CAPABILITY QWriteLocker
{
public:
    explicit QWriteLocker(QReadWriteLock* l) ACQUIRE(l)
        : _l(l ? l->qt() : nullptr)
    {
        relockImpl();
    }

    explicit QWriteLocker(QRecursiveReadWriteLock* l) ACQUIRE(l)
        : _l(l ? l->qt() : nullptr)
    {
        relockImpl();
    }

    ~QWriteLocker() RELEASE()
    {
        unlockImpl();
    }

    QWriteLocker(const QWriteLocker&) = delete;
    QWriteLocker& operator=(const QWriteLocker&) = delete;

    void unlock() RELEASE() { unlockImpl(); }

    void relock() ACQUIRE() { relockImpl(); }

private:
    void relockImpl() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_l && !_locked) {
            _l->lockForWrite();
            _locked = true;
        }
    }

    void unlockImpl() NO_THREAD_SAFETY_ANALYSIS
    {
        if (_locked) {
            _l->unlock();
            _locked = false;
        }
    }

    ::QReadWriteLock* _l;
    bool _locked = false;
};

/* Qt's QWaitCondition, waiting on Natron's QMutex. */
class QWaitCondition
{
public:
    QWaitCondition() = default;
    QWaitCondition(const QWaitCondition&) = delete;
    QWaitCondition& operator=(const QWaitCondition&) = delete;

    // Releases the locked mutex, waits, and locks it again before returning (false on a timeout, in ms).
    bool wait(QMutex* lockedMutex,
              unsigned long time = ULONG_MAX)
    {
        assert(lockedMutex); // QMutexLocker::mutex() is null for a QRecursiveMutex, on which no condition can wait
        return _c.wait(lockedMutex->qt(), time);
    }

    void wakeOne() { _c.wakeOne(); }

    void wakeAll() { _c.wakeAll(); }

private:
    ::QWaitCondition _c;
};
} // namespace Natron

#endif // defined(QT_CORE_LIB)
#endif // defined(__cplusplus) && !defined(SBK_RUN)

#endif // NATRON_GLOBAL_QTLOCKS_H
