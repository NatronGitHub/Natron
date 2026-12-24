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

#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QThread>

#include "Engine/AppManager.h"
#include "Engine/TLSHolder.h"
#include "Engine/TLSHolderImpl.h"

NATRON_NAMESPACE_USING

namespace {
// a deadline for the waits of the tests, which never block when the code is right
const std::chrono::seconds kTimeout(30);

struct TestData
{
    int value = 0;
};

// The data of the holder of the test, whose construction waits while the gate is set: it is created by
// TLSHolder::getOrCreateTLSData(), which can then be stopped there.
struct GatedData
{
    struct Gate
    {
        std::promise<void> entered; // set when the construction starts
        std::shared_future<void> released; // the construction ends when it is set
    };

    static Gate* gate;

    GatedData()
    {
        if (gate) {
            gate->entered.set_value();
            gate->released.wait_for(kTimeout);
        }
    }
};

GatedData::Gate* GatedData::gate = nullptr;

// A holder whose copy throws part-way, as TLSHolder<EffectTLSData>::copyTLS() does when make_shared runs out of
// memory: it keeps its copy for the thread, then throws std::bad_alloc. TLSHolder<T>::copyTLS() is final, so it
// derives from TLSHolderBase.
class ThrowingCopyHolder
    : public TLSHolderBase
{
public:
    bool hasCopyFor(const QThread* thread) const
    {
        std::lock_guard<std::mutex> l(_mutex);

        return _copies.count(thread) != 0;
    }

protected:
    virtual bool canCleanupPerThreadData(const QThread* curThread) const OVERRIDE FINAL
    {
        return hasCopyFor(curThread);
    }

    virtual CleanupResult cleanupPerThreadData(const QThread* curThread) const OVERRIDE FINAL
    {
        std::lock_guard<std::mutex> l(_mutex);
        CleanupResult result;

        _copies.erase(curThread);
        result.holderEmpty = _copies.empty();

        return result;
    }

    virtual void copyTLS(const QThread* /*fromThread*/,
                         const QThread* toThread) const OVERRIDE FINAL
    {
        {
            std::lock_guard<std::mutex> l(_mutex);
            _copies.insert(toThread);
        }
        throw std::bad_alloc();
    }

private:
    mutable std::mutex _mutex;
    mutable std::set<const QThread*> _copies;
};

// Runs f() on a new thread, which then cleans up its thread-local storage, as the threads of Natron do when they end.
template <typename F>
void
runOnThreadAndCleanup(F f)
{
    std::thread thread([&f]() {
        f();
        appPTR->getAppTLS()->cleanupTLSForThread();
    });
    thread.join();
}
} // anonymous namespace

// A tile of a render with host frame threading may run on the thread of the render (a thread pool may run a task on
// the thread that waits for it). That thread's storage is in use by the render: the end of the tile must not clean
// it up (https://github.com/NatronGitHub/Natron/issues/2235).
TEST(AppTLS, CopiedTLSKeepsTheStorageOfTheSameThread)
{
    std::shared_ptr<TLSHolder<TestData> > holder = std::make_shared<TLSHolder<TestData> >();

    runOnThreadAndCleanup([&holder]() {
        std::shared_ptr<TestData> data = holder->getOrCreateTLSData();
        data->value = 1;
        {
            const CopiedTLS_RAII copiedTLS( QThread::currentThread() ); // a tile on this thread
        }
        EXPECT_EQ( data, holder->getTLSData() );
    });
}

// On another thread, the storage that the tile created is cleaned up when the tile ends.
TEST(AppTLS, CopiedTLSCleansUpTheStorageOfAnotherThread)
{
    std::shared_ptr<TLSHolder<TestData> > holder = std::make_shared<TLSHolder<TestData> >();
    QThread* callingThread = QThread::currentThread();

    runOnThreadAndCleanup([&holder, callingThread]() {
        {
            const CopiedTLS_RAII copiedTLS(callingThread); // a tile on another thread
            ASSERT_TRUE( bool( holder->getOrCreateTLSData() ) );
        }
        EXPECT_FALSE( holder->getTLSData() );
    });
}

// TLSHolder::getOrCreateTLSData() registers the holder in AppTLS, so that the threads clean up their data in it.
// The cleanup of another thread removes the holders without data from AppTLS: it must not remove one whose data is
// being created, which then stayed after its thread had cleaned up its storage
// (https://github.com/NatronGitHub/Natron/issues/2236).
TEST(AppTLS, CleanupOfAnotherThreadKeepsAHolderWhoseDataIsBeingCreated)
{
    std::shared_ptr<TLSHolder<GatedData> > holder = std::make_shared<TLSHolder<GatedData> >();
    std::promise<void> release;
    GatedData::Gate gate;
    gate.released = release.get_future().share();
    std::future<void> entered = gate.entered.get_future();
    GatedData::gate = &gate;

    bool dataAfterCleanup = true;
    std::thread creator([&holder, &dataAfterCleanup]() {
        (void)holder->getOrCreateTLSData(); // stops in the construction of the data
        appPTR->getAppTLS()->cleanupTLSForThread(); // the end of the thread
        dataAfterCleanup = bool( holder->getTLSData() );
    });
    const bool creating = entered.wait_for(kTimeout) == std::future_status::ready;
    if (creating) {
        // another thread ends while the data is being created
        runOnThreadAndCleanup([]() {});
    }
    release.set_value();
    creator.join();
    GatedData::gate = nullptr;

    ASSERT_TRUE(creating);
    EXPECT_FALSE(dataAfterCleanup) << "the data of the thread stayed in the holder after the thread cleaned up its storage";
}

// When the copy of the storage of another thread throws part-way (std::bad_alloc), the constructor of CopiedTLS_RAII
// does not finish, so its destructor does not run: the constructor must clean up the part of the copy that was made,
// and the data that the thread had made before the copy (threadFunctionWrapper() makes the OfxHostTLSData first),
// otherwise the next job of a pool thread starts with them (https://github.com/NatronGitHub/Natron/issues/2519). A
// thread of its own, not a pool thread: the check doesn't depend on which thread the pool reuses.
TEST(AppTLS, CopiedTLSCleansUpAPartialCopyThatThrows)
{
    std::shared_ptr<TLSHolder<TestData> > ownData = std::make_shared<TLSHolder<TestData> >();
    std::shared_ptr<ThrowingCopyHolder> throwing = std::make_shared<ThrowingCopyHolder>();
    QThread* callingThread = QThread::currentThread();
    bool threw = false;
    bool copyLeft = true;
    bool ownDataLeft = true;

    std::thread worker([&]() {
        (void)ownData->getOrCreateTLSData();
        appPTR->getAppTLS()->registerTLSHolder(throwing); // only now: every copy of storage throws while it lives
        try {
            const CopiedTLS_RAII copiedTLS(callingThread);
        } catch (const std::bad_alloc&) {
            threw = true;
        }
        copyLeft = throwing->hasCopyFor( QThread::currentThread() );
        ownDataLeft = bool( ownData->getTLSData() );
        appPTR->getAppTLS()->cleanupTLSForThread(); // the end of the thread
    });
    worker.join();
    // AppTLS keeps a weak_ptr, and skips an expired one: the later copies in this process don't throw
    throwing.reset();

    ASSERT_TRUE(threw) << "the exception of the copy reaches the caller";
    EXPECT_FALSE(copyLeft) << "the partial copy stayed on the thread";
    EXPECT_FALSE(ownDataLeft) << "the data that the thread made before the copy stayed";
}

// When the lookup of getOrCreateTLSData() misses the data that the thread has (a failed lookup, or another thread with
// the same QThread), the insert that follows finds it: getOrCreateTLSData() returned new data that was in no map, so the
// pushes of an action were lost (https://github.com/NatronGitHub/Natron/issues/2124). It now returns the data of the map,
// and says so.
TEST(AppTLS, CreateAfterAMissedLookupReturnsTheDataOfTheThread)
{
    std::shared_ptr<TLSHolder<TestData> > holder = std::make_shared<TLSHolder<TestData> >();
    std::string output;

    runOnThreadAndCleanup([&holder, &output]() {
        std::shared_ptr<TestData> data = holder->getOrCreateTLSData();
        data->value = 1;
        testing::internal::CaptureStderr();
        std::shared_ptr<TestData> again = holder->createTLSDataAfterMiss(); // as after a lookup that missed data
        output = testing::internal::GetCapturedStderr();
        EXPECT_EQ(data, again);
        EXPECT_EQ( data, holder->getTLSData() );
    });
    EXPECT_NE( std::string::npos, output.find("TLSHolder::getOrCreateTLSData(): the lookup missed the storage of thread") ) << output;
}

// A holder destroyed while a thread that never cleans up its storage (the main thread) had data in it stayed in AppTLS
// as an expired pointer, which every tile and every job of a thread pool then went through, twice: each render was
// slower than the previous ones, by the number of effects ever created and deleted (#2615). The cleanup of a thread
// removes them.
TEST(AppTLS, CleanupRemovesTheDestroyedHolders)
{
    runOnThreadAndCleanup([]() {}); // the expired holders of the earlier tests go
    const std::size_t before = appPTR->getAppTLS()->getRegisteredHoldersCount();
    {
        std::vector<std::shared_ptr<TLSHolder<TestData> > > holders;
        for (int i = 0; i < 100; ++i) {
            holders.push_back( std::make_shared<TLSHolder<TestData> >() );
            ASSERT_TRUE( bool( holders.back()->getOrCreateTLSData() ) ); // data of this thread, which keeps it
        }
        EXPECT_EQ( before + 100, appPTR->getAppTLS()->getRegisteredHoldersCount() );
    }
    runOnThreadAndCleanup([]() {}); // e.g. the end of a tile of a render
    EXPECT_EQ( before, appPTR->getAppTLS()->getRegisteredHoldersCount() ) << "the destroyed holders stayed";
}
