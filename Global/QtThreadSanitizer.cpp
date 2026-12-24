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

// ThreadSanitizer builds only (NATRON_SANITIZE=thread with Qt 5 on Linux, see Engine/CMakeLists.txt),
// compiled into each executable that links the Engine.
//
// Qt 5's QMutex, QReadWriteLock and QSemaphore are implemented in libQt5Core with futexes, which
// ThreadSanitizer neither instruments (the distribution's Qt is not built with -fsanitize=thread) nor
// intercepts: it sees none of their locks, so that every variable that a QMutex protects is reported as
// a data race. QMutexLocker calls the out-of-line QMutex::lock() and QMutex::unlock() (qmutex.h), so
// that every lock in Natron goes through the functions below, which the executable defines before
// libQt5Core: each one calls Qt's own function (dlsym(RTLD_NEXT)) and tells ThreadSanitizer about the
// happens-before order that the lock gives (__tsan_release() before an unlock, __tsan_acquire() after a
// lock). QWaitCondition::wait() unlocks and locks its mutex inside libQt5Core, so it is annotated as
// an unlock followed by a lock. QBasicMutex's inline fast path (a static QBasicMutex locked without
// QMutexLocker) is an atomic operation on the mutex's address, which ThreadSanitizer sees, and its slow
// path (lockInternal(), unlockInternal()) is annotated here, on the same address.
//
// Qt 6 annotates its QMutex in its own headers (qtsan_impl.h), but not its QWaitCondition,
// QReadWriteLock or QSemaphore: a Qt 6 ThreadSanitizer build needs a port of this file.
//
// The calls that libQt5Core makes to its own mutexes are direct calls (the library is linked with
// -Bsymbolic-functions), which no executable can replace: the synchronization that Qt does inside
// libQt5Core stays invisible. The hand-offs between threads that Natron relies on are annotated at
// the public functions around them instead:
// - the end of a QThread (run() returned) before QThread::wait() or isFinished() returns true, or
//   isRunning() returns false;
// - a connection (QObject::connect() with a function) before the signals that its sender emits
//   afterwards, on any thread;
// - a queued signal (what its emitter did before it, its arguments copied and its event posted inside
//   QMetaObject::activate()) before the receiver handles it, in the QObject::event() and QThread::event()
//   that Natron's classes inherit, on one address for all of them (see queuedHandOff below);
// - a function given to QMetaObject::invokeMethod(), after what its caller did before;
// - a function given to QThreadPool::start() or tryStart(), after what its caller did before, and
//   before QThreadPool::waitForDone() returns true;
// - QFuture (QtConcurrent::run(), map(), mapped()): the work started after reportStarted() (or, for
//   the blocking QtConcurrent functions, startBlocking()), and finished (reportFinished(), or each
//   thread of a QtConcurrent function that leaves its loop) before waitForFinished() or isFinished()
//   returns, or startBlocking() returns; the results freed after the last reference to them is gone.
// One more is annotated in Engine/Knob.cpp, not here: the events that a KnobHolder posts to itself
// (MainThreadCallEvent, EndChangesEvent), released before QCoreApplication::postEvent() and acquired in
// KnobHolder::event(), which the event loop calls from inside libQt5Core, where no function can be wrapped.
// The memory that Qt itself reads and writes (through malloc, free, memcpy and the pthread functions,
// which ThreadSanitizer intercepts) is ignored with TSAN_OPTIONS=ignore_noninstrumented_modules=1, as
// on macOS by default. What stays (the destruction of QtConcurrent's own objects, whose lifetime
// libQt5Concurrent orders with atomics) is suppressed in Tests/tsan.supp, each with its reason.
// Not annotated, because Natron's thread tests don't need them (they could only add false reports, never
// hide a race): connections made with SIGNAL() and SLOT() strings, the events of queued signals handled
// by the event() of other Qt classes (QWidget's, QCoreApplication's), and QThreadPool::start(QRunnable*)
// (QtConcurrent's, covered by the QFuture annotations above).
// The mangled names are those of libstdc++ (gcc, and the distribution's Qt): std::function is
// St8function there, NSt3__18function with libc++, whose names would abort at the first call.

#include <QtCore/QDeadlineTimer>
#include <QtCore/QEvent>
#include <QtCore/QFutureInterfaceBase>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QReadWriteLock>
#include <QtCore/QSemaphore>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>
#include <QtCore/QVariant>
#include <QtCore/QWaitCondition>
#include <QtConcurrent/qtconcurrentthreadengine.h>

#include <functional>
#include <utility>

#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>

#include <sanitizer/tsan_interface.h>

namespace {
// Qt's function NAME (its mangled name), of type F
template<typename F>
F
realFunction(const char* name)
{
    void* f = dlsym(RTLD_NEXT, name);

    if (!f) {
        std::fprintf(stderr, "QtThreadSanitizer: %s is not in libQt5Core\n", name);
        std::abort();
    }

    return reinterpret_cast<F>(f);
}

// the real function of a member function, called with its object as first argument
#define NATRON_REAL(type, mangled) \
    static const auto real = realFunction<type>(mangled)

// The addresses whose happens-before order stands for a QFuture's start and end: next to its
// mutex, which all the copies of a QFuture share (the mutex itself orders its locks).
void*
futureStarted(const QFutureInterfaceBase* future)
{
    return reinterpret_cast<char*>( future->mutex() ) + 1;
}

void*
futureFinished(const QFutureInterfaceBase* future)
{
    return reinterpret_cast<char*>( future->mutex() ) + 2;
}

// the release of a reference to a QFuture's results
void*
futureDereferenced(const QFutureInterfaceBase* future)
{
    return reinterpret_cast<char*>( future->mutex() ) + 3;
}

// the end of a blocking QtConcurrent function (it has no QFuture)
void*
engineFinished(QtConcurrent::ThreadEngineBase* engine)
{
    return reinterpret_cast<char*>(engine) + 1;
}

// the connections of a sender, before its signals
void*
senderConnected(const QObject* sender)
{
    return const_cast<char*>( reinterpret_cast<const char*>(sender) ) + 1;
}

const char* const kThreadFinishedConnected = "natronTsanFinishedConnected";
} // anonymous namespace

void
QMutex::lock() QT_MUTEX_LOCK_NOEXCEPT
{
    NATRON_REAL(void (*)(QMutex*), "_ZN6QMutex4lockEv");
    real(this);
    __tsan_acquire(this);
}

bool
QMutex::tryLock(int timeout) QT_MUTEX_LOCK_NOEXCEPT
{
    NATRON_REAL(bool (*)(QMutex*, int), "_ZN6QMutex7tryLockEi");
    const bool locked = real(this, timeout);
    if (locked) {
        __tsan_acquire(this);
    }

    return locked;
}

void
QMutex::unlock() noexcept
{
    NATRON_REAL(void (*)(QMutex*), "_ZN6QMutex6unlockEv");
    __tsan_release(this);
    real(this);
}

void
QBasicMutex::lockInternal() QT_MUTEX_LOCK_NOEXCEPT
{
    NATRON_REAL(void (*)(QBasicMutex*), "_ZN11QBasicMutex12lockInternalEv");
    real(this);
    __tsan_acquire(this);
}

bool
QBasicMutex::lockInternal(int timeout) QT_MUTEX_LOCK_NOEXCEPT
{
    NATRON_REAL(bool (*)(QBasicMutex*, int), "_ZN11QBasicMutex12lockInternalEi");
    const bool locked = real(this, timeout);
    if (locked) {
        __tsan_acquire(this);
    }

    return locked;
}

void
QBasicMutex::unlockInternal() noexcept
{
    NATRON_REAL(void (*)(QBasicMutex*), "_ZN11QBasicMutex14unlockInternalEv");
    __tsan_release(this);
    real(this);
}

// A read lock is annotated as a lock: ThreadSanitizer then orders the readers too, and misses the races
// between two readers, which are reads.
void
QReadWriteLock::lockForRead()
{
    NATRON_REAL(void (*)(QReadWriteLock*), "_ZN14QReadWriteLock11lockForReadEv");
    real(this);
    __tsan_acquire(this);
}

bool
QReadWriteLock::tryLockForRead()
{
    NATRON_REAL(bool (*)(QReadWriteLock*), "_ZN14QReadWriteLock14tryLockForReadEv");
    const bool locked = real(this);
    if (locked) {
        __tsan_acquire(this);
    }

    return locked;
}

bool
QReadWriteLock::tryLockForRead(int timeout)
{
    NATRON_REAL(bool (*)(QReadWriteLock*, int), "_ZN14QReadWriteLock14tryLockForReadEi");
    const bool locked = real(this, timeout);
    if (locked) {
        __tsan_acquire(this);
    }

    return locked;
}

void
QReadWriteLock::lockForWrite()
{
    NATRON_REAL(void (*)(QReadWriteLock*), "_ZN14QReadWriteLock12lockForWriteEv");
    real(this);
    __tsan_acquire(this);
}

bool
QReadWriteLock::tryLockForWrite()
{
    NATRON_REAL(bool (*)(QReadWriteLock*), "_ZN14QReadWriteLock15tryLockForWriteEv");
    const bool locked = real(this);
    if (locked) {
        __tsan_acquire(this);
    }

    return locked;
}

bool
QReadWriteLock::tryLockForWrite(int timeout)
{
    NATRON_REAL(bool (*)(QReadWriteLock*, int), "_ZN14QReadWriteLock15tryLockForWriteEi");
    const bool locked = real(this, timeout);
    if (locked) {
        __tsan_acquire(this);
    }

    return locked;
}

void
QReadWriteLock::unlock()
{
    NATRON_REAL(void (*)(QReadWriteLock*), "_ZN14QReadWriteLock6unlockEv");
    __tsan_release(this);
    real(this);
}

bool
QWaitCondition::wait(QMutex* lockedMutex,
                     QDeadlineTimer deadline)
{
    NATRON_REAL(bool (*)(QWaitCondition*, QMutex*, QDeadlineTimer), "_ZN14QWaitCondition4waitEP6QMutex14QDeadlineTimer");
    __tsan_release(lockedMutex);
    const bool woken = real(this, lockedMutex, deadline);
    // the mutex is locked again, woken or not
    __tsan_acquire(lockedMutex);

    return woken;
}

bool
QWaitCondition::wait(QMutex* lockedMutex,
                     unsigned long time)
{
    NATRON_REAL(bool (*)(QWaitCondition*, QMutex*, unsigned long), "_ZN14QWaitCondition4waitEP6QMutexm");
    __tsan_release(lockedMutex);
    const bool woken = real(this, lockedMutex, time);
    __tsan_acquire(lockedMutex);

    return woken;
}

bool
QWaitCondition::wait(QReadWriteLock* lockedReadWriteLock,
                     QDeadlineTimer deadline)
{
    NATRON_REAL(bool (*)(QWaitCondition*, QReadWriteLock*, QDeadlineTimer), "_ZN14QWaitCondition4waitEP14QReadWriteLock14QDeadlineTimer");
    __tsan_release(lockedReadWriteLock);
    const bool woken = real(this, lockedReadWriteLock, deadline);
    __tsan_acquire(lockedReadWriteLock);

    return woken;
}

bool
QWaitCondition::wait(QReadWriteLock* lockedReadWriteLock,
                     unsigned long time)
{
    NATRON_REAL(bool (*)(QWaitCondition*, QReadWriteLock*, unsigned long), "_ZN14QWaitCondition4waitEP14QReadWriteLockm");
    __tsan_release(lockedReadWriteLock);
    const bool woken = real(this, lockedReadWriteLock, time);
    __tsan_acquire(lockedReadWriteLock);

    return woken;
}

void
QSemaphore::acquire(int n)
{
    NATRON_REAL(void (*)(QSemaphore*, int), "_ZN10QSemaphore7acquireEi");
    real(this, n);
    __tsan_acquire(this);
}

bool
QSemaphore::tryAcquire(int n)
{
    NATRON_REAL(bool (*)(QSemaphore*, int), "_ZN10QSemaphore10tryAcquireEi");
    const bool acquired = real(this, n);
    if (acquired) {
        __tsan_acquire(this);
    }

    return acquired;
}

bool
QSemaphore::tryAcquire(int n,
                       int timeout)
{
    NATRON_REAL(bool (*)(QSemaphore*, int, int), "_ZN10QSemaphore10tryAcquireEii");
    const bool acquired = real(this, n, timeout);
    if (acquired) {
        __tsan_acquire(this);
    }

    return acquired;
}

void
QSemaphore::release(int n)
{
    NATRON_REAL(void (*)(QSemaphore*, int), "_ZN10QSemaphore7releaseEi");
    __tsan_release(this);
    real(this, n);
}

// QThread: the end of run() (QThread::finished is emitted on the thread, after run() returns) before
// wait() or isFinished() returns true. Qt 5 starts its threads detached: their end gives no
// happens-before order to ThreadSanitizer.
void
QThread::start(Priority priority)
{
    NATRON_REAL(void (*)(QThread*, Priority), "_ZN7QThread5startENS_8PriorityE");
    if ( !property(kThreadFinishedConnected).isValid() ) {
        setProperty(kThreadFinishedConnected, true);
        QObject::connect(this, &QThread::finished, [this]() {
            __tsan_release(this);
        });
    }
    real(this, priority);
}

bool
QThread::wait(QDeadlineTimer deadline)
{
    NATRON_REAL(bool (*)(QThread*, QDeadlineTimer), "_ZN7QThread4waitE14QDeadlineTimer");
    const bool finished = real(this, deadline);
    if (finished) {
        __tsan_acquire(this);
    }

    return finished;
}

bool
QThread::wait(unsigned long time)
{
    NATRON_REAL(bool (*)(QThread*, unsigned long), "_ZN7QThread4waitEm");
    const bool finished = real(this, time);
    if (finished) {
        __tsan_acquire(this);
    }

    return finished;
}

bool
QThread::isFinished() const
{
    NATRON_REAL(bool (*)(const QThread*), "_ZNK7QThread10isFinishedEv");
    const bool finished = real(this);
    if (finished) {
        __tsan_acquire( const_cast<QThread*>(this) );
    }

    return finished;
}

// isRunning() false: run() returned (and finished was emitted) or the thread never started
bool
QThread::isRunning() const
{
    NATRON_REAL(bool (*)(const QThread*), "_ZNK7QThread9isRunningEv");
    const bool running = real(this);
    if (!running) {
        __tsan_acquire( const_cast<QThread*>(this) );
    }

    return running;
}

// QObject::connect() with a function (a lambda): libQt5Core publishes the connection to the threads
// that emit the sender's signals under its own lock, which ThreadSanitizer doesn't see. The function
// (its QSlotObjectBase) is made before connectImpl() is called.
QMetaObject::Connection
QObject::connectImpl(const QObject* sender,
                     void** signal,
                     const QObject* receiver,
                     void** slotPtr,
                     QtPrivate::QSlotObjectBase* slot,
                     Qt::ConnectionType type,
                     const int* types,
                     const QMetaObject* senderMetaObject)
{
    NATRON_REAL(QMetaObject::Connection (*)(const QObject*, void**, const QObject*, void**, QtPrivate::QSlotObjectBase*, Qt::ConnectionType, const int*, const QMetaObject*),
                "_ZN7QObject11connectImplEPKS_PPvS1_S3_PN9QtPrivate15QSlotObjectBaseEN2Qt14ConnectionTypeEPKiPK11QMetaObject");
    if (sender) {
        __tsan_release( senderConnected(sender) );
    }

    return real(sender, signal, receiver, slotPtr, slot, type, types, senderMetaObject);
}

// the signals (moc's code calls activate())
namespace {
// The queued signals: their events, posted inside libQt5Core, before their receivers handle them (QEvent::MetaCall,
// in QObject::event() and QThread::event(), which the QObjects and QThreads of Natron inherit). One address for all
// of them, as for the thread pool: an emit, even one that posts no event, orders what its thread did before it
// before every event handled afterwards, on any thread, which can hide a race between those threads, never add one.
// Left out (a false report at most): what activate() writes after its first release and before the receiver
// handles the event while activate() still runs, i.e. the arguments it copies for an event handled before its
// emitter returned from activate() (a direct slot connected after the queued one keeps that window open while it
// runs), and, for a BlockingQueuedConnection, what the receiver's slot did before the emitter's activate() returns
// (the semaphore that orders it is inside libQt5Core).
char queuedHandOff;
}

void
QMetaObject::activate(QObject* sender,
                      const QMetaObject* m,
                      int localSignalIndex,
                      void** argv)
{
    NATRON_REAL(void (*)(QObject*, const QMetaObject*, int, void**), "_ZN11QMetaObject8activateEP7QObjectPKS_iPPv");
    __tsan_acquire( senderConnected(sender) );
    // the queued connections: what the emitter did before (the arguments of a blocking one too, which are not
    // copied), then the arguments copied and the event posted, before the receiver handles it
    __tsan_release(&queuedHandOff);
    real(sender, m, localSignalIndex, argv);
    __tsan_release(&queuedHandOff);
}

void
QMetaObject::activate(QObject* sender,
                      int signalIndex,
                      void** argv)
{
    NATRON_REAL(void (*)(QObject*, int, void**), "_ZN11QMetaObject8activateEP7QObjectiPPv");
    __tsan_acquire( senderConnected(sender) );
    // the queued connections: what the emitter did before (the arguments of a blocking one too, which are not
    // copied), then the arguments copied and the event posted, before the receiver handles it
    __tsan_release(&queuedHandOff);
    real(sender, signalIndex, argv);
    __tsan_release(&queuedHandOff);
}

void
QMetaObject::activate(QObject* sender,
                      int signalOffset,
                      int localSignalIndex,
                      void** argv)
{
    NATRON_REAL(void (*)(QObject*, int, int, void**), "_ZN11QMetaObject8activateEP7QObjectiiPPv");
    __tsan_acquire( senderConnected(sender) );
    // the queued connections: what the emitter did before (the arguments of a blocking one too, which are not
    // copied), then the arguments copied and the event posted, before the receiver handles it
    __tsan_release(&queuedHandOff);
    real(sender, signalOffset, localSignalIndex, argv);
    __tsan_release(&queuedHandOff);
}

bool
QObject::event(QEvent* e)
{
    NATRON_REAL(bool (*)(QObject*, QEvent*), "_ZN7QObject5eventEP6QEvent");
    if (e->type() == QEvent::MetaCall) {
        __tsan_acquire(&queuedHandOff);
    }

    return real(this, e);
}

bool
QThread::event(QEvent* e)
{
    NATRON_REAL(bool (*)(QThread*, QEvent*), "_ZN7QThread5eventEP6QEvent");
    if (e->type() == QEvent::MetaCall) {
        __tsan_acquire(&queuedHandOff);
    }

    return real(this, e);
}

// QMetaObject::invokeMethod() with a function: what the caller did before (the function's captures too) before
// the function runs, on the receiver's thread. The event of a queued call is handled inside libQt5Core (for
// qApp, by QCoreApplication::event(), which calls QObject::event() there), so the function itself is wrapped,
// and acquires on its own address. Left out (a false report at most): for a BlockingQueuedConnection, what the
// function did (its return value too) before the caller's invokeMethod() returns (the semaphore is inside libQt5Core).
namespace {
class InvokedFunction
    : public QtPrivate::QSlotObjectBase
{
public:
    explicit InvokedFunction(QtPrivate::QSlotObjectBase* function)
        : QSlotObjectBase(&impl)
        , _function(function)
    {
    }

private:
    static void impl(int which,
                     QSlotObjectBase* self,
                     QObject* receiver,
                     void** args,
                     bool* ret)
    {
        InvokedFunction* const invoked = static_cast<InvokedFunction*>(self);

        switch (which) {
        case Destroy:
            invoked->_function->destroyIfLastRef();
            delete invoked;
            break;
        case Call:
            __tsan_acquire(invoked);
            invoked->_function->call(receiver, args);
            break;
        case Compare:
            *ret = false;
            break;
        }
    }

    QtPrivate::QSlotObjectBase* const _function;
};
}

bool
QMetaObject::invokeMethodImpl(QObject* object,
                              QtPrivate::QSlotObjectBase* slot,
                              Qt::ConnectionType type,
                              void* ret)
{
    NATRON_REAL(bool (*)(QObject*, QtPrivate::QSlotObjectBase*, Qt::ConnectionType, void*),
                "_ZN11QMetaObject16invokeMethodImplEP7QObjectPN9QtPrivate15QSlotObjectBaseEN2Qt14ConnectionTypeEPv");
    // invokeMethodImpl() takes the reference to SLOT, and the wrapper's
    InvokedFunction* const invoked = new InvokedFunction(slot);
    __tsan_release(invoked);

    return real(object, invoked, type, ret);
}

// QThreadPool: what the caller did before start() or tryStart() before the function runs. The function
// can't read its own data before the __tsan_acquire(), so that all the functions share one address:
// a function then also comes after what the callers of the functions started before it did.
namespace {
char poolHandOff;
// the end of the functions, before QThreadPool::waitForDone() returns true
char poolDone;

class AfterTheCaller
{
public:
    explicit AfterTheCaller(std::function<void()> functionToRun)
        : _functionToRun( std::move(functionToRun) )
    {
    }

    void operator()()
    {
        __tsan_acquire(&poolHandOff);
        _functionToRun();
        __tsan_release(&poolDone);
    }

private:
    std::function<void()> _functionToRun;
};

// the function to give to Qt, after its last write here
std::function<void()>
afterThisThread(std::function<void()> functionToRun)
{
    std::function<void()> wrapped = AfterTheCaller( std::move(functionToRun) );
    __tsan_release(&poolHandOff);

    return wrapped;
}
} // anonymous namespace

void
QThreadPool::start(std::function<void()> functionToRun,
                   int priority)
{
    NATRON_REAL(void (*)(QThreadPool*, std::function<void()>, int), "_ZN11QThreadPool5startESt8functionIFvvEEi");
    real( this, afterThisThread( std::move(functionToRun) ), priority );
}

bool
QThreadPool::tryStart(std::function<void()> functionToRun)
{
    NATRON_REAL(bool (*)(QThreadPool*, std::function<void()>), "_ZN11QThreadPool8tryStartESt8functionIFvvEE");

    return real( this, afterThisThread( std::move(functionToRun) ) );
}

bool
QThreadPool::waitForDone(int msecs)
{
    NATRON_REAL(bool (*)(QThreadPool*, int), "_ZN11QThreadPool11waitForDoneEi");
    const bool done = real(this, msecs);

    if (done) {
        __tsan_acquire(&poolDone);
    }

    return done;
}

// QFuture and QtConcurrent
void
QFutureInterfaceBase::reportStarted()
{
    NATRON_REAL(void (*)(QFutureInterfaceBase*), "_ZN20QFutureInterfaceBase13reportStartedEv");
    __tsan_release( futureStarted(this) );
    real(this);
}

// called by each thread of QtConcurrent::run() and of the QtConcurrent functions with a QFuture before
// it starts the work (through ThreadEngineBase::isCanceled() for the latter)
bool
QFutureInterfaceBase::isCanceled() const
{
    NATRON_REAL(bool (*)(const QFutureInterfaceBase*), "_ZNK20QFutureInterfaceBase10isCanceledEv");
    __tsan_acquire( futureStarted(this) );

    return real(this);
}

void
QFutureInterfaceBase::reportFinished()
{
    NATRON_REAL(void (*)(QFutureInterfaceBase*), "_ZN20QFutureInterfaceBase14reportFinishedEv");
    __tsan_release( futureFinished(this) );
    real(this);
}

void
QFutureInterfaceBase::waitForFinished()
{
    NATRON_REAL(void (*)(QFutureInterfaceBase*), "_ZN20QFutureInterfaceBase15waitForFinishedEv");
    real(this);
    __tsan_acquire( futureFinished(this) );
}

bool
QFutureInterfaceBase::isFinished() const
{
    NATRON_REAL(bool (*)(const QFutureInterfaceBase*), "_ZNK20QFutureInterfaceBase10isFinishedEv");
    const bool finished = real(this);
    if (finished) {
        __tsan_acquire( futureFinished(this) );
    }

    return finished;
}

// The reference count of a QFuture's results (an atomic in libQt5Core): the last QFuture or
// QFutureInterface destroyed frees the results, after the other copies stopped reading them.
bool
QFutureInterfaceBase::derefT() const
{
    NATRON_REAL(bool (*)(const QFutureInterfaceBase*), "_ZNK20QFutureInterfaceBase6derefTEv");
    void* const tag = futureDereferenced(this);
    __tsan_release(tag);
    const bool referenced = real(this);
    if (!referenced) {
        __tsan_acquire(tag);
    }

    return referenced;
}

// Each thread of a QtConcurrent function calls it before each iteration, and once more before it
// leaves its loop: what it did until then comes before the end of the function.
bool
QtConcurrent::ThreadEngineBase::isCanceled()
{
    NATRON_REAL(bool (*)(ThreadEngineBase*), "_ZN12QtConcurrent16ThreadEngineBase10isCanceledEv");
    __tsan_acquire(this);
    if (futureInterface) {
        __tsan_release( futureFinished(futureInterface) );
    } else {
        __tsan_release( engineFinished(this) );
    }

    return real(this);
}

// the blocking QtConcurrent functions (blockingMap()...)
void
QtConcurrent::ThreadEngineBase::startBlocking()
{
    NATRON_REAL(void (*)(ThreadEngineBase*), "_ZN12QtConcurrent16ThreadEngineBase13startBlockingEv");
    __tsan_release(this);
    real(this);
    __tsan_acquire( engineFinished(this) );
}
