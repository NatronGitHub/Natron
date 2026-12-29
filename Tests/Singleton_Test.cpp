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

// Singleton<T>::instance() (Engine/Singleton.h), the base of Log (functional): the first calls of several threads give
// them the same instance, constructed once, and fully constructed. Its lock was released as soon as it was taken (and
// its mutex never created), so a thread could construct a second instance, or get the one that another thread was
// still constructing (the base constructor sets the instance before the constructor of T runs).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "Engine/Singleton.h"

NATRON_NAMESPACE_USING

namespace {
class SlowSingleton
    : public Singleton<SlowSingleton>
{
public:
    SlowSingleton()
        : Singleton<SlowSingleton>()
    {
        ++constructions;
        // the other threads call instance() while this one constructs it
        std::this_thread::sleep_for( std::chrono::milliseconds(100) );
        constructed = true;
    }

    static std::atomic<int> constructions;
    std::atomic<bool> constructed{false};
};

std::atomic<int> SlowSingleton::constructions{0};
} // anonymous namespace

TEST(Singleton, ConcurrentFirstCallsGetOneConstructedInstance)
{
    const int n = 8;
    std::atomic<bool> start{false};
    std::vector<SlowSingleton*> got(n, nullptr);
    std::vector<char> constructed(n, 0); // (not vector<bool>: one byte per thread)
    std::vector<std::thread> threads;

    for (int i = 0; i < n; ++i) {
        threads.emplace_back([&, i]() {
            while ( !start.load() ) {
                std::this_thread::yield();
            }
            // the later threads arrive while the first one constructs the instance
            std::this_thread::sleep_for( std::chrono::milliseconds(10 * i) );
            got[i] = SlowSingleton::instance();
            constructed[i] = got[i]->constructed.load() ? 1 : 0;
        });
    }
    start = true;
    for (std::thread& t : threads) {
        t.join();
    }
    EXPECT_EQ( 1, SlowSingleton::constructions.load() );
    for (int i = 0; i < n; ++i) {
        EXPECT_EQ(got[0], got[i]) << "thread " << i;
        EXPECT_TRUE(constructed[i] != 0) << "thread " << i << " got the instance before it was constructed";
    }
}
