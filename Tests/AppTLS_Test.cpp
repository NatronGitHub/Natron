/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#include "Global/Macros.h"

#include <chrono>
#include <future>
#include <memory>
#include <thread>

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
