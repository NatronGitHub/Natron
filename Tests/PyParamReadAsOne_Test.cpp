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


// The get() of a Python parameter of several dimensions (Int2D, Int3D, Double2D, Double3D, Color) reads its values as
// one (KnobHelper::readDimensionsAsOne()), as the OpenFX getters do: a script that reads it on one thread (e.g. an
// afterFrameRender callback) while another thread sets all its dimensions (the end of a render, a copy, an OpenFX
// plug-in's setValues()) gets the old values or the new ones, never some of each. While it waits, it releases the
// Python GIL, which the writer may need (e.g. for the Python handler of a change reported between two of its writes).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <future>
#include <thread>

#include <gtest/gtest.h>

#include "Engine/AppManager.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/PyParameter.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
// the rgbaFrom parameter of a new node of the test plug-in, or null
KnobColorPtr
createColorKnob(NodePtr* node)
{
    *node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    if (!*node) {
        return KnobColorPtr();
    }
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( (*node)->getKnobByName("rgbaFrom") );
    if (!knob) {
        (*node)->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        node->reset();
    }

    return knob;
}

bool
isMixed(const ::Natron::Python::ColorTuple& c)
{
    return (c.r != c.g) || (c.g != c.b) || (c.b != c.a);
}
} // anonymous namespace

// While a thread sets the four dimensions of a color to 0.25 or 0.75, alternately, another one reads them with get()
// and get(frame), 4000 times at least: no read mixes the two values. A color stands for the five classes, whose get()
// are the same code.
TEST(PyParamReadAsOne, ColorSetByAnotherThread)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node;
    KnobColorPtr knob = createColorKnob(&node);
    ASSERT_TRUE( bool(knob) ) << "no rgbaFrom parameter";
    knob->setValues(0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);
    ::Natron::Python::ColorParam param(knob);
    std::atomic<bool> reading(true);
    std::atomic<int> writes(0);
    std::thread writer([&]() {
        for (int i = 0; reading; ++i) {
            const double v = (i % 2) ? 0.25 : 0.75;
            knob->setValues(v, v, v, v, ViewSpec::current(), eValueChangedReasonPluginEdited);
            ++writes;
            // a pause of about 10 us, as between the sets of a script: a reader can't get between writes that never
            // stop (not sleep_for(), which may sleep for milliseconds, e.g. on Windows)
            const std::chrono::steady_clock::time_point resume = std::chrono::steady_clock::now() + std::chrono::microseconds(10);
            while (std::chrono::steady_clock::now() < resume) {
                std::this_thread::yield();
            }
        }
    });
    int mixed = 0;
    int reads = 0;
    int writesDuring = 0;
    ::Natron::Python::ColorTuple firstMixed = {0., 0., 0., 0.};
    std::thread reader([&]() {
        // 4000 reads at least, during 200 writes at least (10 s at most); the writes made before the first read don't count
        const int writesBefore = writes;
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        int i = 0;
        for (; ( (i < 4000) || (writes - writesBefore < 200) ) && (std::chrono::steady_clock::now() < deadline); ++i) {
            const ::Natron::Python::ColorTuple c = (i % 2) ? param.get(1.) : param.get();
            if ( isMixed(c) ) {
                if (mixed == 0) {
                    firstMixed = c;
                }
                ++mixed;
            }
        }
        reads = i;
        writesDuring = writes - writesBefore;
        reading = false;
    });
    reader.join();
    writer.join();
    KnobHolder::handleChangesPostedToMainThread();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_GE(reads, 4000) << "too few reads in 10 s";
    EXPECT_GE(writesDuring, 200) << "too few writes during the " << reads << " reads to test them";
    EXPECT_EQ(0, mixed) << "of " << reads << " reads; the first: " << firstMixed.r << ", " << firstMixed.g << ", " << firstMixed.b
                        << ", " << firstMixed.a;
}

// A Python get() on a thread that holds the GIL, while a writer of the color needs the GIL to finish its writes: the
// reader releases the GIL while it waits, the writer finishes, and the reader gets the new color at once (before, the
// reader kept the GIL for the whole patience and then got a mixed color).
TEST(PyParamReadAsOne, ReaderReleasesTheGilWhileItWaits)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    ASSERT_TRUE( Py_IsInitialized() );
    // the threads below take the GIL: the test thread must not hold it (else the test would hang)
    ASSERT_FALSE( PyGILState_Check() );
    NodePtr node;
    KnobColorPtr knob = createColorKnob(&node);
    ASSERT_TRUE( bool(knob) ) << "no rgbaFrom parameter";
    knob->setValues(0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);
    ::Natron::Python::ColorParam param(knob);

    // the reader takes the GIL, then the writer sets the red and needs the GIL for the other dimensions
    std::promise<void> gilTaken;
    std::promise<void> redSet;
    std::shared_future<void> gilTakenFuture = gilTaken.get_future().share();
    std::shared_future<void> redSetFuture = redSet.get_future().share();
    ::Natron::Python::ColorTuple c = {0., 0., 0., 0.};
    std::chrono::steady_clock::duration took{};
    std::atomic<bool> timedOut(false);
    std::thread reader([&]() {
        PythonGILLocker pgl;
        gilTaken.set_value();
        if (redSetFuture.wait_for( std::chrono::seconds(10) ) != std::future_status::ready) {
            timedOut = true;

            return;
        }
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        c = param.get();
        took = std::chrono::steady_clock::now() - start;
    });
    std::thread writer([&]() {
        if (gilTakenFuture.wait_for( std::chrono::seconds(10) ) != std::future_status::ready) {
            timedOut = true;

            return;
        }
        KnobDimensionsChange_RAII change(knob);
        knob->setValue(0.75, ViewSpec::current(), 0, eValueChangedReasonPluginEdited, 0);
        redSet.set_value();
        {
            // e.g. the Python handler of a change reported between two writes
            PythonGILLocker pgl;
            for (int i = 1; i < 4; ++i) {
                knob->setValue(0.75, ViewSpec::current(), i, eValueChangedReasonPluginEdited, 0);
            }
        }
        change.end();
    });
    writer.join();
    reader.join();
    KnobHolder::handleChangesPostedToMainThread();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    ASSERT_FALSE(timedOut);
    EXPECT_FALSE( isMixed(c) ) << c.r << ", " << c.g << ", " << c.b << ", " << c.a;
    EXPECT_EQ(0.75, c.r);
    // well below the patience of one second
    EXPECT_LT( took, std::chrono::milliseconds(500) );
}
