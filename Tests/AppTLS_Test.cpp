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

#include <memory>
#include <thread>

#include <gtest/gtest.h>

#include <QtCore/QThread>

#include "Engine/AppManager.h"
#include "Engine/TLSHolder.h"
#include "Engine/TLSHolderImpl.h"

NATRON_NAMESPACE_USING

namespace {
struct TestData
{
    int value = 0;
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
