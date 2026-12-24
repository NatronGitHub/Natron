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

// gotoTime (OfxTimeLineSuiteV1, ofxTimeLine.h): "This function moves the timeline to the indicated frame and returns.
// Any side effects of the timeline change are also triggered and completed before this returns (for example instance
// changed actions and renders if the output of the effect is being viewed)". Natron waits for the instance changed
// actions of the time change, from any thread, and not for the renders. When gotoTime returns, getTime gives the new
// time and the parameters have their values at the new time. gotoTime is not reentrant (kOfxStatFailed), and fails on
// the threads that must not wait for the main thread (OfxImageEffectInstance::timeLineGotoTime()). The plug-in,
// net.natron.test.GotoTime (Tests/OfxTestPlugin/NatronTestPluginGotoTime.cpp), calls gotoTime in its actions and
// records what it sees.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <thread>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QFile>
#include <QObject>
#include <QTemporaryDir>

#include <ofxCore.h>
#include <ofxParam.h>
#include <ofxTimeLine.h>
#include <ofxhImageEffect.h>

#include "Engine/AppInstance.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"

#define kGotoTimePlugin "net.natron.test.GotoTime"
// its reader variant, with the ID of a bundled reader (see the plug-in)
#define kGotoTimeReader "fr.inria.openfx.ReadKrita"

NATRON_NAMESPACE_USING

namespace {
const OfxTimeLineSuiteV1*
timeLineSuite()
{
    ::OfxHost* handle = OFX::Host::ImageEffect::gImageEffectHost->getHandle();

    return (const OfxTimeLineSuiteV1*)handle->fetchSuite(handle->host, kOfxTimeLineSuite, 1);
}

class OfxGotoTimeTest
    : public ::testing::Test
{
protected:
    NatronTest::NodeScope _nodes;
    NodePtr _node;
    OfxImageEffectHandle _effect = 0;
    const OfxTimeLineSuiteV1* _suite = 0;
    TimeLinePtr _timeline;
    SequenceTime _startFrame = 0;
    // the Gui's part of a time change (Gui::renderViewersAndRefreshKnobsAfterTimelineTimeChange(), for an open
    // settings panel): the knobs are refreshed at the new time, and the file parameters get kOfxChangeTime
    QObject _context;
    // "value" read without a time in that refresh, as the panel shows it
    double _valueAtRefresh = -1000.;

    // with the Gui's part of a time change (see _context); without it, as in NatronRenderer
    virtual bool simulatesOpenPanel() const
    {
        return true;
    }

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::requireTestPlugins({ kGotoTimePlugin }) ) {
            return;
        }
        _node = _nodes.create(kGotoTimePlugin);
        ASSERT_TRUE(_node);
        OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( _node->getEffectInstance().get() );
        ASSERT_TRUE( effect && effect->effectInstance() );
        _effect = effect->effectInstance()->getHandle();
        _suite = timeLineSuite();
        ASSERT_TRUE(_suite);
        _timeline = _node->getApp()->getTimeLine();
        _startFrame = _timeline->currentFrame();
        _timeline->seekFrame(1, false, 0, eTimelineChangeReasonOtherSeek);
        // "value" is 10 times the frame at its keyframes, 1, 5 and 9
        KnobDoublePtr value = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName("value") );
        ASSERT_TRUE(value);
        for (int frame = 1; frame <= 9; frame += 4) {
            value->setValueAtTime(frame, 10. * frame, ViewSpec::all(), 0);
        }
        if ( simulatesOpenPanel() ) {
            QObject::connect( _timeline.get(), &TimeLine::frameChanged, &_context, [this](SequenceTime time, int) {
                if (_node) {
                    _node->getEffectInstance()->refreshAfterTimeChange(false, time);
                    _valueAtRefresh = this->value();
                }
            } );
        }
        const char* const counters[] = {
            "GotoTime.target", "GotoTime.nestedTarget", "GotoTime.renderTarget"
        };
        for (const char * name : counters) {
            NatronTestPlugin::setCounter(name, 0);
        }
        // the statuses, and the count that the trigger action records, which no action has set yet
        const char* const statuses[] = {
            "GotoTime.triggerStatus", "GotoTime.nestedStatus", "GotoTime.renderStatus", "GotoTime.mtStatus",
            "GotoTime.triggerTimeChanged"
        };
        for (const char * name : statuses) {
            NatronTestPlugin::setCounter(name, -1);
        }
    }

    virtual void TearDown() OVERRIDE
    {
        if (_timeline) {
            QObject::disconnect(_timeline.get(), nullptr, &_context, nullptr);
            _timeline->seekFrame(_startFrame, false, 0, eTimelineChangeReasonOtherSeek);
        }
    }

    bool skipped() const
    {
        return !_node;
    }

    // "value" of node (by default _node) without a time, as the plug-in reads it
    double value(const NodePtr& node = NodePtr()) const
    {
        OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node ? node : _node, "value");
        double v = -1000.;

        if (param) {
            NatronTestPlugin::parameterSuite()->paramGetValue( (OfxParamHandle)param->getHandle(), &v );
        }

        return v;
    }

    double time() const
    {
        double t = -1000.;

        _suite->getTime(_effect, &t);

        return t;
    }

    // runs f on another thread, and (if processEvents) the main thread's posted calls until it returns. A hang is
    // bounded by the timeout of the test (ctest); without processEvents, by the 2 s that gotoTime waits for the main
    // thread to start.
    template <typename F>
    static void runOnAnotherThread(F f,
                                   bool processEvents = true)
    {
        std::atomic<bool> done(false);
        std::thread thread([&f, &done]() {
            f();
            done = true;
        });
        while (processEvents && !done) {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }
        thread.join();
    }
};

// The same, without the Gui's part of a time change (as in NatronRenderer): no kOfxChangeTime is sent, and getTime
// and the values are still those at the new time.
class OfxGotoTimeHeadlessTest
    : public OfxGotoTimeTest
{
protected:
    virtual bool simulatesOpenPanel() const OVERRIDE
    {
        return false;
    }
};
} // anonymous namespace

// On the main thread, outside an action: when gotoTime returns, the instance changed action of the time change has run,
// at the new time, getTime gives it, and "value" has its value there.
TEST_F(OfxGotoTimeTest, MainThread)
{
    if ( skipped() ) {
        return;
    }
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    EXPECT_EQ( kOfxStatOK, _suite->gotoTime(_effect, 5.) );
    EXPECT_EQ( timeChanged + 1, NatronTestPlugin::counter("GotoTime.timeChanged") );
    EXPECT_EQ( 5, NatronTestPlugin::counter("GotoTime.timeChangedTime") );
    EXPECT_EQ( 5., time() );
    EXPECT_EQ( 50., value() );
}

// In the plug-in's instance changed action, as TrackerPM calls it while it tracks: the values that the action reads
// without a time after gotoTime are those at the new time, not at the time of the action.
TEST_F(OfxGotoTimeTest, InInstanceChanged)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr trigger = std::dynamic_pointer_cast<KnobInt>( _node->getKnobByName("trigger") );
    ASSERT_TRUE(trigger);
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    NatronTestPlugin::setCounter("GotoTime.target", 9);
    trigger->setValue(trigger->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::counter("GotoTime.triggerStatus") );
    EXPECT_EQ( 9, NatronTestPlugin::counter("GotoTime.triggerTime") );
    EXPECT_EQ( 90, NatronTestPlugin::counter("GotoTime.triggerValue") ) << "the value at the time of the action";
    // the refresh of the node's own parameters, during its action
    EXPECT_EQ(90., _valueAtRefresh) << "the panel of the calling node shows the value at the time of its action";
    // the instance's own kOfxChangeTime follows its action: not in it, as for every value change made in an action
    EXPECT_EQ( timeChanged, NatronTestPlugin::counter("GotoTime.triggerTimeChanged") ) << "not in the calling action";
    EXPECT_EQ( timeChanged + 1, NatronTestPlugin::counter("GotoTime.timeChanged") );
    EXPECT_EQ( 9, NatronTestPlugin::counter("GotoTime.timeChangedTime") );
    EXPECT_EQ( 90., value() );
}

// A gotoTime in an instance changed action that a gotoTime triggered: kOfxStatFailed, and the timeline stays at the
// time of the outer one.
TEST_F(OfxGotoTimeTest, NestedCallFails)
{
    if ( skipped() ) {
        return;
    }
    NatronTestPlugin::setCounter("GotoTime.nestedTarget", 3);
    EXPECT_EQ( kOfxStatOK, _suite->gotoTime(_effect, 7.) );
    EXPECT_EQ( kOfxStatFailed, NatronTestPlugin::counter("GotoTime.nestedStatus") );
    EXPECT_EQ( 7, NatronTestPlugin::counter("GotoTime.nestedTime") );
    EXPECT_EQ( 7., time() );
    EXPECT_EQ( 70., value() );
}

// On another thread (one of the plug-in's), the main thread moves the timeline: gotoTime returns after the instance
// changed action of the time change, with getTime and the values at the new time on that thread. A gotoTime in that
// action (on the main thread) fails, since the other thread's is in progress.
TEST_F(OfxGotoTimeTest, OtherThread)
{
    if ( skipped() ) {
        return;
    }
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    NatronTestPlugin::setCounter("GotoTime.nestedTarget", 2);
    OfxStatus stat = kOfxStatErrUnknown;
    int timeChangedAfter = -1;
    double timeAfter = -1., valueAfter = -1.;
    runOnAnotherThread([&]() {
        stat = _suite->gotoTime(_effect, 5.);
        timeChangedAfter = NatronTestPlugin::counter("GotoTime.timeChanged");
        timeAfter = time();
        valueAfter = value();
    });
    EXPECT_EQ(kOfxStatOK, stat);
    EXPECT_EQ(timeChanged + 1, timeChangedAfter) << "gotoTime returned before the instance changed action";
    EXPECT_EQ(5., timeAfter);
    EXPECT_EQ(50., valueAfter);
    EXPECT_EQ( kOfxStatFailed, NatronTestPlugin::counter("GotoTime.nestedStatus") );
    EXPECT_EQ( 5, _timeline->currentFrame() );
}

// On another thread while the main thread waits for it, and so never starts the change: gotoTime gives up with
// kOfxStatFailed instead of a deadlock, the timeline doesn't move, and the main thread doesn't move it later.
TEST_F(OfxGotoTimeTest, MainThreadBlocked)
{
    if ( skipped() ) {
        return;
    }
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    OfxStatus stat = kOfxStatErrUnknown;
    runOnAnotherThread([&]() {
        stat = _suite->gotoTime(_effect, 5.);
    }, false /*processEvents*/);
    EXPECT_EQ(kOfxStatFailed, stat);
    EXPECT_EQ( 1, _timeline->currentFrame() );
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    EXPECT_EQ( 1, _timeline->currentFrame() );
    EXPECT_EQ( timeChanged, NatronTestPlugin::counter("GotoTime.timeChanged") );
}

// In a render action on a render thread, which must not wait for the main thread: kOfxStatFailed, and the timeline
// doesn't move.
TEST_F(OfxGotoTimeTest, RenderThreadFails)
{
    if ( skipped() ) {
        return;
    }
    // a value of "trigger" that no earlier run rendered, so that the image is not in the cache
    KnobIntPtr trigger = std::dynamic_pointer_cast<KnobInt>( _node->getKnobByName("trigger") );
    ASSERT_TRUE(trigger);
    const int unique = (int)( std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::system_clock::now().time_since_epoch() ).count() % 1000000000 );
    trigger->setValue(unique, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    NatronTestPlugin::setCounter("GotoTime.renderTarget", 4);
    bool rendered = false;
    runOnAnotherThread([&]() {
        rendered = bool( NatronTestPlugin::renderFrame(_node, 1.) );
    });
    EXPECT_TRUE(rendered);
    EXPECT_EQ( kOfxStatFailed, NatronTestPlugin::counter("GotoTime.renderStatus") );
    EXPECT_EQ( 1, _timeline->currentFrame() );
}

// In a thread function of the multithread suite, called by an instance changed action on the main thread, which waits
// for it: kOfxStatFailed at once, and the timeline doesn't move. The function that calls gotoTime is the one that runs
// on the calling thread, the main thread (with one CPU too), where only the multithread-suite check stops it.
TEST_F(OfxGotoTimeTest, MultiThreadSuiteThreadFails)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr triggerMT = std::dynamic_pointer_cast<KnobInt>( _node->getKnobByName("triggerMT") );
    ASSERT_TRUE(triggerMT);
    NatronTestPlugin::setCounter("GotoTime.target", 6);
    triggerMT->setValue(triggerMT->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( kOfxStatFailed, NatronTestPlugin::counter("GotoTime.mtStatus") );
    EXPECT_GT( 1000, NatronTestPlugin::counter("GotoTime.mtMilliseconds") ) << "it failed by the timeout";
    EXPECT_EQ( 1, _timeline->currentFrame() );
}

// A decoder inside a Read node calls gotoTime in its instance changed action: its knobs belong to the Read node
// (OfxParamToKnob::getKnobHolder()), whose render args of the action give the time of the values read without a time.
TEST_F(OfxGotoTimeTest, DecoderInsideARead)
{
    if ( skipped() || !NatronTestPlugin::requireTestPlugins({ kGotoTimeReader }) ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const QString file = dir.filePath( QString::fromUtf8("image.natrontestgototime") );
    {
        QFile f(file);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
    }
    AppInstancePtr app = _node->getApp();
    CreateNodeArgs args( kGotoTimeReader, app->getProject() );
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, file.toStdString() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr read = _nodes.add( app->createNode(args) );
    ASSERT_TRUE(read);
    ReadNode* isRead = dynamic_cast<ReadNode*>( read->getEffectInstance().get() );
    ASSERT_TRUE(isRead);
    const NodePtr decoder = isRead->getEmbeddedReader();
    ASSERT_TRUE(decoder);
    ASSERT_EQ( std::string(kGotoTimeReader), decoder->getPluginID() ) << "the Read node did not take the test decoder";
    ASSERT_TRUE( decoder->getPlugin() );
    ASSERT_EQ( 90, decoder->getPlugin()->getMajorVersion() ) << "the decoder is the real " kGotoTimeReader ", not the test one";
    KnobDoublePtr valueKnob = std::dynamic_pointer_cast<KnobDouble>( decoder->getKnobByName("value") );
    KnobIntPtr trigger = std::dynamic_pointer_cast<KnobInt>( decoder->getKnobByName("trigger") );
    ASSERT_TRUE(valueKnob && trigger);
    ASSERT_EQ( read->getEffectInstance().get(), trigger->getHolder() ) << "the knobs of the decoder are not the Read node's";
    for (int frame = 1; frame <= 9; frame += 4) {
        valueKnob->setValueAtTime(frame, 10. * frame, ViewSpec::all(), 0);
    }

    NatronTestPlugin::setCounter("GotoTime.target", 9);
    trigger->setValue(trigger->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::counter("GotoTime.triggerStatus") );
    EXPECT_EQ( 9, NatronTestPlugin::counter("GotoTime.triggerTime") );
    EXPECT_EQ( 90, NatronTestPlugin::counter("GotoTime.triggerValue") ) << "the value at the time of the action";
    EXPECT_EQ( 90., value(decoder) );
}

// Headless: on the main thread, no kOfxChangeTime, and getTime and the values at the new time.
TEST_F(OfxGotoTimeHeadlessTest, MainThread)
{
    if ( skipped() ) {
        return;
    }
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    EXPECT_EQ( kOfxStatOK, _suite->gotoTime(_effect, 5.) );
    EXPECT_EQ( timeChanged, NatronTestPlugin::counter("GotoTime.timeChanged") );
    EXPECT_EQ( 5., time() );
    EXPECT_EQ( 50., value() );
}

// Headless, in the plug-in's instance changed action
TEST_F(OfxGotoTimeHeadlessTest, InInstanceChanged)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr trigger = std::dynamic_pointer_cast<KnobInt>( _node->getKnobByName("trigger") );
    ASSERT_TRUE(trigger);
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    NatronTestPlugin::setCounter("GotoTime.target", 9);
    trigger->setValue(trigger->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::counter("GotoTime.triggerStatus") );
    EXPECT_EQ( 9, NatronTestPlugin::counter("GotoTime.triggerTime") );
    EXPECT_EQ( 90, NatronTestPlugin::counter("GotoTime.triggerValue") );
    EXPECT_EQ( timeChanged, NatronTestPlugin::counter("GotoTime.timeChanged") );
    EXPECT_EQ( 90., value() );
}

// Headless, on another thread
TEST_F(OfxGotoTimeHeadlessTest, OtherThread)
{
    if ( skipped() ) {
        return;
    }
    const int timeChanged = NatronTestPlugin::counter("GotoTime.timeChanged");
    OfxStatus stat = kOfxStatErrUnknown;
    double timeAfter = -1., valueAfter = -1.;
    runOnAnotherThread([&]() {
        stat = _suite->gotoTime(_effect, 5.);
        timeAfter = time();
        valueAfter = value();
    });
    EXPECT_EQ(kOfxStatOK, stat);
    EXPECT_EQ(5., timeAfter);
    EXPECT_EQ(50., valueAfter);
    EXPECT_EQ( timeChanged, NatronTestPlugin::counter("GotoTime.timeChanged") );
}
