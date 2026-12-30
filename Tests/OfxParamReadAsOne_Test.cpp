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


// An OpenFX parameter of several dimensions is read as one (OfxParamInstance.cpp, KnobHelper::readDimensionsAsOne()):
// while another thread sets all its dimensions (Knob<T>::setValues(), or the set() of a Python parameter, e.g. by a
// Python callback during a render), the plug-in gets the old values or the new ones, never some of each. A Constant
// rendered during the set() of its color by an afterFrameRender callback read the red of the new color and the green
// and blue of the old one (RendererValueChangeTest, "once").

#include <Python.h>

#include "Global/Macros.h"

#include <algorithm> // copy, fill
#include <atomic>
#include <chrono>
#include <future>
#include <list>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <ofxCore.h>
#include <ofxParam.h>

#include "Engine/AppManager.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// What mixedReads() reads: the values (paramGetValue(), paramGetValueAtTime()), or the derivative and the integral of
// the animation (paramGetDerivative(), paramGetIntegral())
enum class ReadAsOne
{
    eValues,
    eAnimation,
};

// While a thread sets the four dimensions of writeKnob to 0.25 or 0.75, alternately, with a short pause after each set
// (eAnimation: the value of a key at frame 2, after a key of value 0 at frame 0), another one (as a render thread)
// reads those of the parameter readParam of the test plug-in, 4000 times at least, through two getters of the parameter
// suite. Returns the reads that mixed the two values; *firstMixed is the first such read. Under valgrind, which runs
// one thread at a time, the reader ran for whole time slices that the writer couldn't get between (20 writes during
// 84,522 reads in 10 s): there, the reader sleeps 1 ms once 16 reads have seen no write (a yield can leave it the turn:
// on the GitHub runner, 113 and 148 writes in 60 s), and both have 60 s to reach their counts.
int
mixedReads(const KnobColorPtr& writeKnob,
           OFX::Host::Param::Instance* readParam,
           double firstMixed[4],
           ReadAsOne what = ReadAsOne::eValues)
{
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    OfxParamHandle handle = (OfxParamHandle)readParam->getHandle();
    const bool animation = (what == ReadAsOne::eAnimation);
    if (animation) {
        writeKnob->setValuesAtTime(0., 0., 0., 0., 0., ViewSpec::current(), eValueChangedReasonPluginEdited);
        writeKnob->setValuesAtTime(2., 0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);
    } else {
        writeKnob->setValues(0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);
    }
    std::atomic<bool> reading(true);
    std::atomic<int> writes(0);
    std::thread writer([&]() {
        for (int i = 0; reading; ++i) {
            const double v = (i % 2) ? 0.25 : 0.75;
            if (animation) {
                writeKnob->setValuesAtTime(2., v, v, v, v, ViewSpec::current(), eValueChangedReasonPluginEdited);
            } else {
                writeKnob->setValues(v, v, v, v, ViewSpec::current(), eValueChangedReasonPluginEdited);
            }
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
    std::thread reader([&]() {
        // 4000 reads at least, during 200 writes at least (60 s at most); the writes made before the first read don't count
        const int writesBefore = writes;
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        const bool waitForWriter = NatronTest::runningOnValgrind();
        int writesSeen = writesBefore;
        int i = 0;
        for (; ( (i < 4000) || (writes - writesBefore < 200) ) && (std::chrono::steady_clock::now() < deadline); ++i) {
            if ( waitForWriter && (i % 16 == 15) ) {
                const int w = writes;
                if (w == writesSeen) {
                    std::this_thread::sleep_for( std::chrono::milliseconds(1) );
                }
                writesSeen = w;
            }
            double v[4] = { 0., 0., 0., 0. };
            OfxStatus stat;
            if (animation) {
                stat = (i % 2) ? suite->paramGetIntegral(handle, 0., 2., &v[0], &v[1], &v[2], &v[3])
                       : suite->paramGetDerivative(handle, 1., &v[0], &v[1], &v[2], &v[3]);
            } else {
                stat = (i % 2) ? suite->paramGetValueAtTime(handle, 1., &v[0], &v[1], &v[2], &v[3])
                       : suite->paramGetValue(handle, &v[0], &v[1], &v[2], &v[3]);
            }
            if (stat != kOfxStatOK) {
                if (mixed == 0) {
                    std::fill(firstMixed, firstMixed + 4, -1.);
                }
                ++mixed;
            } else if ( (v[0] != v[1]) || (v[1] != v[2]) || (v[2] != v[3]) ) {
                if (mixed == 0) {
                    std::copy(v, v + 4, firstMixed);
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
    // the changes that the writer posted to the main thread (KnobHolder::endChanges())
    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_GE(reads, 4000) << "too few reads in 60 s";
    EXPECT_GE(writesDuring, 200) << "too few writes during the " << reads << " reads to test them";

    return mixed;
}
} // anonymous namespace

TEST(OfxParamReadAsOne, MultiDimensionValueSetByAnotherThread)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, "rgbaFrom");
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") );
    if ( !param || !NatronTestPlugin::parameterSuite() || !knob ) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        FAIL() << "no rgbaFrom parameter";
    }
    double firstMixed[4] = { 0., 0., 0., 0. };
    const int mixed = mixedReads(knob, param, firstMixed);
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_EQ(0, mixed) << "of 4000 reads or more; the first: " << firstMixed[0] << ", " << firstMixed[1] << ", "
                        << firstMixed[2] << ", " << firstMixed[3];
}

// A parameter linked to another one (e.g. one that a PyPlug exposes) reads the values of its master, which may itself
// be linked (nested PyPlugs): they are read as one while another thread sets them on the last master of the chain.
TEST(OfxParamReadAsOne, LinkedValueSetByAnotherThread)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    // linked -> middle -> master
    std::vector<NodePtr> nodes;
    std::vector<KnobColorPtr> knobs;
    for (int n = 0; n < 3; ++n) {
        NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
        if (node) {
            nodes.push_back(node);
            knobs.push_back( std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") ) );
        }
    }
    OFX::Host::Param::Instance* param = nodes.empty() ? 0 : NatronTestPlugin::ofxParam(nodes.front(), "rgbaFrom");
    bool slaved = (nodes.size() == 3) && knobs[0] && knobs[1] && knobs[2] && param;
    for (int n = 0; slaved && n < 2; ++n) {
        for (int i = 0; slaved && i < 4; ++i) {
            slaved = knobs[n]->slaveTo(i, knobs[n + 1], i);
        }
    }
    double firstMixed[4] = { 0., 0., 0., 0. };
    const int mixed = slaved ? mixedReads(knobs[2], param, firstMixed) : 0;
    for (const NodePtr& node : nodes) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    }

    ASSERT_TRUE(slaved) << "no chain of linked rgbaFrom parameters";
    EXPECT_EQ(0, mixed) << "of 4000 reads or more; the first: " << firstMixed[0] << ", " << firstMixed[1] << ", "
                        << firstMixed[2] << ", " << firstMixed[3];
}

// The derivative and the integral of an animated parameter are read as one too, while another thread keys all its
// dimensions (e.g. a script setting a key during a render).
TEST(OfxParamReadAsOne, AnimationKeyedByAnotherThread)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, "rgbaFrom");
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") );
    if ( !param || !NatronTestPlugin::parameterSuite() || !knob ) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        FAIL() << "no rgbaFrom parameter";
    }
    double firstMixed[4] = { 0., 0., 0., 0. };
    const int mixed = mixedReads(knob, param, firstMixed, ReadAsOne::eAnimation);
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_EQ(0, mixed) << "of 4000 reads or more; the first: " << firstMixed[0] << ", " << firstMixed[1] << ", "
                        << firstMixed[2] << ", " << firstMixed[3];
}

namespace {
// the 4 dimensions of the knob, read as one
bool
readRgba(const KnobColorPtr& knob,
         double v[4],
         std::chrono::milliseconds patience)
{
    return knob->readDimensionsAsOne([&]() {
        for (int i = 0; i < 4; ++i) {
            v[i] = knob->getValue(i);
        }
    }, patience);
}
} // anonymous namespace

// A writer that keeps its mark (e.g. one that waits for the reader's thread) delays the read by the patience given,
// and doesn't block it: the read then says that its values may be from two changes.
TEST(OfxParamReadAsOne, WriterThatKeepsItsMarkDelaysTheRead)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") );
    if (!knob) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        FAIL() << "no rgbaFrom parameter";
    }
    knob->setValues(0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);

    // the writer sets the red, then waits for the reader before it sets the other dimensions
    std::promise<void> redSet;
    std::promise<void> readDone;
    std::shared_future<void> readDoneFuture = readDone.get_future().share();
    std::thread writer([&]() {
        KnobDimensionsChange_RAII change(knob);
        knob->setValue(0.75, ViewSpec::current(), 0, eValueChangedReasonPluginEdited, 0);
        redSet.set_value();
        readDoneFuture.wait();
        for (int i = 1; i < 4; ++i) {
            knob->setValue(0.75, ViewSpec::current(), i, eValueChangedReasonPluginEdited, 0);
        }
        change.end();
    });
    redSet.get_future().wait();
    double v[4] = { 0., 0., 0., 0. };
    appPTR->clearErrorLog_mt_safe();
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const bool asOne = readRgba( knob, v, std::chrono::milliseconds(50) );
    const std::chrono::steady_clock::duration waited = std::chrono::steady_clock::now() - start;
    readDone.set_value();
    writer.join();
    std::list<LogEntry> log;
    appPTR->getErrorLog_mt_safe(&log);
    bool warned = false;
    for (const LogEntry& e : log) {
        warned = warned || e.message.contains( QString::fromUtf8("may be from two changes") );
    }
    double after[4] = { 0., 0., 0., 0. };
    const bool afterAsOne = readRgba( knob, after, std::chrono::seconds(10) );
    KnobHolder::handleChangesPostedToMainThread();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_FALSE(asOne);
    EXPECT_TRUE(warned) << "no warning in the error log";
    EXPECT_GE( waited, std::chrono::milliseconds(50) );
    EXPECT_LT( waited, std::chrono::seconds(5) );
    // the torn value that it says it may have read
    EXPECT_EQ(0.75, v[0]);
    EXPECT_EQ(0.25, v[1]);
    EXPECT_TRUE(afterAsOne);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(0.75, after[i]) << "dimension " << i;
    }
}

// A thread reads the knob that it writes without waiting, also inside a nested writer of the same knob, and its
// writes stay marked while a change of other reasons in their middle is reported (its handler sees some dimensions
// set and others not yet).
TEST(OfxParamReadAsOne, OwnWritesDontWait)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") );
    if (!knob) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        FAIL() << "no rgbaFrom parameter";
    }
    knob->setValues(0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);
    EXPECT_FALSE( KnobDimensionsChange_RAII::marksWrites( knob.get() ) );
    double v[4] = { 0., 0., 0., 0. };
    double nested[4] = { 0., 0., 0., 0. };
    bool asOne = false;
    bool nestedAsOne = false;
    bool markedAfterReport = false;
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    {
        KnobDimensionsChange_RAII change(knob);
        knob->setValue(0.75, ViewSpec::current(), 0, eValueChangedReasonPluginEdited, 0);
        asOne = readRgba( knob, v, std::chrono::seconds(10) );
        {
            KnobDimensionsChange_RAII inner(knob);
            knob->setValue(0.5, ViewSpec::current(), 1, eValueChangedReasonPluginEdited, 0);
            nestedAsOne = readRgba( knob, nested, std::chrono::seconds(10) );
        }
        // other reasons: the changes collected so far are reported first, marked
        knob->setValue(0.5, ViewSpec::current(), 2, eValueChangedReasonNatronInternalEdited, 0);
        markedAfterReport = KnobDimensionsChange_RAII::marksWrites( knob.get() );
    }
    const std::chrono::steady_clock::duration took = std::chrono::steady_clock::now() - start;
    const bool markedAfterEnd = KnobDimensionsChange_RAII::marksWrites( knob.get() );
    KnobHolder::handleChangesPostedToMainThread();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_TRUE(asOne);
    EXPECT_EQ(0.75, v[0]);
    EXPECT_EQ(0.25, v[1]);
    EXPECT_TRUE(nestedAsOne);
    EXPECT_EQ(0.75, nested[0]);
    EXPECT_EQ(0.5, nested[1]);
    EXPECT_TRUE(markedAfterReport);
    EXPECT_FALSE(markedAfterEnd);
    EXPECT_LT( took, std::chrono::seconds(5) );
}

// A copy of all the values (or curves) of a knob, or the queued values set when a render ends, marks its writes
// (KnobHelper::MultiDimensionWriteScope): a read of the knob on another thread waits for them.
TEST(OfxParamReadAsOne, WriteScopeDelaysTheRead)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") );
    if (!knob) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        FAIL() << "no rgbaFrom parameter";
    }
    std::promise<void> marked;
    std::promise<void> readDone;
    std::shared_future<void> readDoneFuture = readDone.get_future().share();
    std::thread writer([&]() {
        KnobHelper::MultiDimensionWriteScope mark( knob.get() );
        marked.set_value();
        readDoneFuture.wait();
    });
    marked.get_future().wait();
    double v[4] = { 0., 0., 0., 0. };
    const bool duringScope = readRgba( knob, v, std::chrono::milliseconds(20) );
    readDone.set_value();
    writer.join();
    const bool afterScope = readRgba( knob, v, std::chrono::seconds(10) );
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    EXPECT_FALSE(duringScope);
    EXPECT_TRUE(afterScope);
}

// The handlers of a change reported in the middle of the writes of several dimensions (a change of other reasons) run
// with the writes still marked: a read on another thread meanwhile, which could see some dimensions set and others
// not, waits for them.
TEST(OfxParamReadAsOne, MidWriteReportStaysMarked)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("rgbaFrom") );
    KnobSignalSlotHandlerPtr handler = knob ? knob->getSignalSlotHandler() : KnobSignalSlotHandlerPtr();
    if (!handler) {
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        FAIL() << "no rgbaFrom parameter";
    }
    knob->setValues(0.25, 0.25, 0.25, 0.25, ViewSpec::current(), eValueChangedReasonPluginEdited);
    // the first report: marked or not, and what a read on another thread then gets
    int reports = 0;
    bool markedInFirstReport = false;
    bool otherThreadReadAsOne = true;
    QMetaObject::Connection connection =
        QObject::connect(handler.get(), &KnobSignalSlotHandler::valueChanged, handler.get(), [&](ViewSpec, int, int) {
        if (reports++ > 0) {
            return;
        }
        markedInFirstReport = KnobDimensionsChange_RAII::marksWrites( knob.get() );
        std::thread reader([&]() {
            double v[4] = { 0., 0., 0., 0. };
            otherThreadReadAsOne = readRgba( knob, v, std::chrono::milliseconds(20) );
        });
        reader.join();
    }, Qt::DirectConnection);
    {
        KnobDimensionsChange_RAII change(knob);
        knob->setValue(0.75, ViewSpec::current(), 0, eValueChangedReasonPluginEdited, 0);
        // other reasons: the change of the red is reported now, before the other dimensions are set
        knob->setValue(0.75, ViewSpec::current(), 1, eValueChangedReasonNatronInternalEdited, 0);
        knob->setValue(0.75, ViewSpec::current(), 2, eValueChangedReasonNatronInternalEdited, 0);
        knob->setValue(0.75, ViewSpec::current(), 3, eValueChangedReasonNatronInternalEdited, 0);
    }
    QObject::disconnect(connection);
    KnobHolder::handleChangesPostedToMainThread();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    ASSERT_GT(reports, 0) << "no change reported";
    EXPECT_TRUE(markedInFirstReport);
    EXPECT_FALSE(otherThreadReadAsOne);
}
