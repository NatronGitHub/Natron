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

// The return codes of the OFX suites that Natron implements (OFX 1.5.1, #1385): the host's kOfxPropName
// (ofxProperty.h), the multithread suite (ofxMultiThread.h), the message suite (ofxMessage.h), the
// progress suite (ofxProgress.h), the timeline suite (ofxTimeLine.h), flushResources (ofxGPURender.h) and
// requestDialog (ofxDialog.h). The statuses returned by the OFX actions of a plug-in, and what Natron does
// with them (OfxActionStatus tests, below).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <list>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <QCoreApplication>
#include <QDateTime>
#include <QString>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxCore.h>
#include <ofxGPURender.h>
#include <ofxMessage.h>
#include <ofxMultiThread.h>
#include <ofxParam.h>
#include <ofxProgress.h>
#include <ofxProperty.h>
#include <ofxTimeLine.h>
#include <ofxhImageEffect.h>
#include <ofxDialog.h> // after ofxImageEffect.h, which declares OfxImageEffectHandle

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxHost.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
const void*
fetchSuite(const char* name,
           int version)
{
    ::OfxHost* handle = OFX::Host::ImageEffect::gImageEffectHost->getHandle();

    return handle->fetchSuite(handle->host, name, version);
}

const OfxMultiThreadSuiteV1*
multiThreadSuite()
{
    return (const OfxMultiThreadSuiteV1*)fetchSuite(kOfxMultiThreadSuite, 1);
}

// what the thread functions below see
struct ThreadCheck
{
    std::atomic<int> badIndex;
    std::atomic<int> notSpawned;
    std::atomic<int> nestedStatus; // the status of a nested multiThread call, or 0
    bool nest;

    ThreadCheck()
        : badIndex(0)
        , notSpawned(0)
        , nestedStatus(0)
        , nest(false)
    {
    }
};

void
nestedFunction(unsigned int /*threadIndex*/,
               unsigned int /*threadMax*/,
               void* /*customArg*/)
{
}

void
checkFunction(unsigned int threadIndex,
              unsigned int /*threadMax*/,
              void* customArg)
{
    ThreadCheck* check = (ThreadCheck*)customArg;
    const OfxMultiThreadSuiteV1* suite = multiThreadSuite();
    unsigned int index = 9999;

    if ( (suite->multiThreadIndex(&index) != kOfxStatOK) || (index != threadIndex) ) {
        ++check->badIndex;
    }
    if (suite->multiThreadIsSpawnedThread() != 1) {
        ++check->notSpawned;
    }
    if (check->nest) {
        check->nestedStatus = suite->multiThread(nestedFunction, 2, 0);
    }
}

// an OFX node of the test plug-in net.natron.test.Params, and its effect instance handle
class OfxSuiteStatusTest
    : public ::testing::Test
{
protected:
    NodePtr _node;
    OfxImageEffectHandle _effect;

    OfxSuiteStatusTest()
        : _node()
        , _effect(0)
    {
    }

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        _node = NatronTestPlugin::createNode(kNatronTestPluginParams);
        OfxEffectInstance* effect = _node ? dynamic_cast<OfxEffectInstance*>( _node->getEffectInstance().get() ) : 0;
        if ( effect && effect->effectInstance() ) {
            _effect = effect->effectInstance()->getHandle();
        }
    }

    virtual void TearDown() OVERRIDE
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
    }

    bool skipped()
    {
        if (!_effect) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }
};
} // anonymous namespace

// ofxProperty.h getters: "kOfxStatErrBadIndex - if the property index is invalid". The host's kOfxPropName
// is computed by a get hook (the host name proxy of OfxHost::getStringProperty()).
TEST(OfxSuiteStatus, HostNameBadIndex)
{
    ::OfxHost* handle = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    const OfxPropertySuiteV1* props = NatronTestPlugin::propertySuite();

    ASSERT_TRUE(props != 0);
    const char* name = 0;
    // (index 0 is not read here: outside an action, the host name hook uses the last effect that called
    // an action on this thread, which an earlier test may have destroyed)
    EXPECT_EQ( kOfxStatErrBadIndex, props->propGetString(handle->host, kOfxPropName, 1, &name) );
}

// propGetDimension: "kOfxStatErrBadHandle - if the handle was invalid" (the magic number of the property set,
// NatronGitHub/openfx#200)
TEST(OfxSuiteStatus, PropGetDimensionBadHandle)
{
    const OfxPropertySuiteV1* props = NatronTestPlugin::propertySuite();

    ASSERT_TRUE(props != 0);
    std::vector<unsigned char> notASet(256, 0);
    int count = -1;
    EXPECT_EQ( kOfxStatErrBadHandle, props->propGetDimension( (OfxPropertySetHandle)&notASet[0], kOfxPropName, &count ) );
    ::OfxHost* handle = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    EXPECT_EQ( kOfxStatOK, props->propGetDimension(handle->host, kOfxPropName, &count) );
    EXPECT_EQ(1, count);
}

// mutexDestroy, mutexLock, mutexUnLock, mutexTryLock: "kOfxStatErrBadHandle - if the handle was bad"
TEST(OfxSuiteStatus, MutexBadHandle)
{
    const OfxMultiThreadSuiteV1* suite = multiThreadSuite();

    ASSERT_TRUE(suite != 0);
    // not a mutex of the suite
    std::vector<unsigned char> notAMutex(256, 0);
    OfxMutexHandle bad = (OfxMutexHandle)&notAMutex[0];
    EXPECT_EQ( kOfxStatErrBadHandle, suite->mutexLock(bad) );
    EXPECT_EQ( kOfxStatErrBadHandle, suite->mutexUnLock(bad) );
    EXPECT_EQ( kOfxStatErrBadHandle, suite->mutexTryLock(bad) );
    EXPECT_EQ( kOfxStatErrBadHandle, suite->mutexDestroy(bad) );

    OfxMutexHandle m = 0;
    ASSERT_EQ( kOfxStatOK, suite->mutexCreate(&m, 0) );
    EXPECT_EQ( kOfxStatOK, suite->mutexLock(m) );
    EXPECT_EQ( kOfxStatOK, suite->mutexUnLock(m) );
    EXPECT_EQ( kOfxStatOK, suite->mutexDestroy(m) );
}

// multiThreadIndex "returns the thread index, which is the same as the threadIndex argument passed to the
// OfxThreadFunctionV1", and multiThreadIsSpawnedThread is 1 in the thread functions, also when the host runs
// them one after the other in the calling thread (a single thread). Outside, the index is 0 and the thread
// is not spawned.
TEST(OfxSuiteStatus, MultiThreadIndex)
{
    const OfxMultiThreadSuiteV1* suite = multiThreadSuite();

    ASSERT_TRUE(suite != 0);
    for (unsigned int nThreads = 1; nThreads <= 4; ++nThreads) {
        ThreadCheck check;
        EXPECT_EQ( kOfxStatOK, suite->multiThread(checkFunction, nThreads, &check) );
        EXPECT_EQ(0, check.badIndex) << nThreads << " threads";
        EXPECT_EQ(0, check.notSpawned) << nThreads << " threads";
    }
    unsigned int index = 9999;
    EXPECT_EQ( kOfxStatOK, suite->multiThreadIndex(&index) );
    EXPECT_EQ(0u, index);
    EXPECT_EQ( 0, suite->multiThreadIsSpawnedThread() );
}

// "This function cannot be called recursively": "kOfxStatErrExists, failed in an attempt to call multiThread
// recursively"
TEST(OfxSuiteStatus, MultiThreadRecursive)
{
    const OfxMultiThreadSuiteV1* suite = multiThreadSuite();

    ASSERT_TRUE(suite != 0);
    for (unsigned int nThreads = 1; nThreads <= 2; ++nThreads) {
        ThreadCheck check;
        check.nest = true;
        EXPECT_EQ( kOfxStatOK, suite->multiThread(checkFunction, nThreads, &check) );
        EXPECT_EQ(kOfxStatErrExists, check.nestedStatus) << nThreads << " threads";
    }
}

// message: "kOfxStatOK - if the message was successfully posted", "kOfxStatFailed - if the message could
// not be posted for some reason"
TEST_F(OfxSuiteStatusTest, MessageStatus)
{
    if ( skipped() ) {
        return;
    }
    const OfxMessageSuiteV1* suite = (const OfxMessageSuiteV1*)fetchSuite(kOfxMessageSuite, 1);
    ASSERT_TRUE(suite != 0);
    EXPECT_EQ( kOfxStatOK, suite->message(_effect, kOfxMessageLog, 0, "OfxSuiteStatus: %s", "log") );
    EXPECT_EQ( kOfxStatOK, suite->message(_effect, kOfxMessageWarning, 0, "OfxSuiteStatus: %s", "warning") );
    EXPECT_EQ( kOfxStatOK, suite->message(_effect, kOfxMessageError, 0, "OfxSuiteStatus: %s", "error") );
    EXPECT_EQ( kOfxStatFailed, suite->message(_effect, "NotAMessageType", 0, "OfxSuiteStatus: %s", "unknown") );
    // the arguments are formatted (they were passed as one va_list argument, which printed garbage)
    appPTR->clearErrorLog_mt_safe();
    EXPECT_EQ( kOfxStatOK, suite->message(_effect, kOfxMessageLog, 0, "OfxSuiteStatus: %s %d", "formatted", 42) );
    EXPECT_EQ( kOfxStatOK, suite->message(0, kOfxMessageLog, 0, "OfxSuiteStatus: %s %d", "host", 43) );
    std::list<LogEntry> entries;
    appPTR->getErrorLog_mt_safe(&entries);
    bool foundEffect = false, foundHost = false;
    for (std::list<LogEntry>::const_iterator it = entries.begin(); it != entries.end(); ++it) {
        foundEffect = foundEffect || it->message.contains( QString::fromUtf8("OfxSuiteStatus: formatted 42") );
        foundHost = foundHost || it->message.contains( QString::fromUtf8("OfxSuiteStatus: host 43") );
    }
    EXPECT_TRUE(foundEffect);
    EXPECT_TRUE(foundHost);
    // a host-level message (NULL handle) goes to the log
    EXPECT_EQ( kOfxStatOK, suite->message(0, kOfxMessageLog, 0, "OfxSuiteStatus: %s", "host log") );
    EXPECT_EQ( kOfxStatFailed, suite->message(0, "NotAMessageType", 0, "OfxSuiteStatus: %s", "host unknown") );
}

// setPersistentMessage (message suite V2): "kOfxStatFailed - if the message could not be posted for some reason", and
// the type "should be one of" kOfxMessageError, kOfxMessageWarning and kOfxMessageMessage (ofxMessage.h). Natron
// returned kOfxStatOK for a message it did not post (another type, kOfxMessageFatal included), #1913. It posts a
// kOfxMessageFatal as an error, as message() does, and refuses the other types. In background mode (the tests), a
// posted persistent message is printed on stdout ("Persistent message: <node> <type>: <message>", Node::
// setPersistentMessage()), not kept on the node.
TEST_F(OfxSuiteStatusTest, PersistentMessageStatus)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( appPTR->isBackground() );
    const OfxMessageSuiteV2* suite = (const OfxMessageSuiteV2*)fetchSuite(kOfxMessageSuite, 2);
    ASSERT_TRUE(suite != 0);
    testing::internal::CaptureStdout();
    const OfxStatus unknown = suite->setPersistentMessage(_effect, "NotAMessageType", 0, "OfxSuiteStatus: %s", "unknown");
    const OfxStatus log = suite->setPersistentMessage(_effect, kOfxMessageLog, 0, "OfxSuiteStatus: %s", "log");
    const OfxStatus fatal = suite->setPersistentMessage(_effect, kOfxMessageFatal, 0, "OfxSuiteStatus: %s", "fatal");
    const std::string shown = testing::internal::GetCapturedStdout();
    EXPECT_EQ(kOfxStatFailed, unknown);
    EXPECT_EQ(kOfxStatFailed, log);
    EXPECT_EQ(kOfxStatOK, fatal);
    EXPECT_EQ( std::string::npos, shown.find("OfxSuiteStatus: unknown") ) << shown;
    EXPECT_EQ( std::string::npos, shown.find("OfxSuiteStatus: log") ) << shown;
    EXPECT_NE( std::string::npos, shown.find(" error: OfxSuiteStatus: fatal") ) << shown;
    EXPECT_EQ( kOfxStatOK, suite->clearPersistentMessage(_effect) );
}

// message and setPersistentMessage with a NULL message type or format: the message "could not be posted"
// (kOfxStatFailed, ofxMessage.h). Natron asserted, and dereferenced NULL in a build without assertions (#1913).
TEST_F(OfxSuiteStatusTest, NullMessageTypeOrFormatFails)
{
    if ( skipped() ) {
        return;
    }
    const OfxMessageSuiteV2* suite = (const OfxMessageSuiteV2*)fetchSuite(kOfxMessageSuite, 2);
    ASSERT_TRUE(suite != nullptr);
    EXPECT_EQ( kOfxStatFailed, suite->setPersistentMessage(_effect, nullptr, nullptr, "OfxSuiteStatus: no type") );
    EXPECT_EQ( kOfxStatFailed, suite->setPersistentMessage(_effect, kOfxMessageError, nullptr, nullptr) );
    EXPECT_EQ( kOfxStatFailed, suite->message(_effect, nullptr, nullptr, "OfxSuiteStatus: no type") );
    EXPECT_EQ( kOfxStatFailed, suite->message(_effect, kOfxMessageLog, nullptr, nullptr) );
    // a host-level message (NULL handle)
    EXPECT_EQ( kOfxStatFailed, suite->message(nullptr, nullptr, nullptr, "OfxSuiteStatus: no type") );
    EXPECT_EQ( kOfxStatFailed, suite->message(nullptr, kOfxMessageLog, nullptr, nullptr) );
}

namespace {
// the number of occurrences of what in text
int
countOf(const std::string& text,
        const std::string& what)
{
    int n = 0;
    for (std::string::size_type pos = text.find(what); pos != std::string::npos; pos = text.find(what, pos + what.size())) {
        ++n;
    }

    return n;
}
} // anonymous namespace

// In background mode (NatronRenderer, and the tests), where nothing shows the error log, a kOfxMessageLog message of
// an effect, and a host-level (NULL handle) log, warning or error message, which only go to the log, are also printed
// on stderr, once, under their context (the node's label, "Plug-in"), as every entry of the log is when it is written;
// and AppManager::showErrorLog(), which prints the log on stdout, doesn't print them again (#2639).
TEST_F(OfxSuiteStatusTest, LogMessagesPrintedOnceInBackground)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( appPTR->isBackground() );
    const OfxMessageSuiteV1* suite = (const OfxMessageSuiteV1*)fetchSuite(kOfxMessageSuite, 1);
    ASSERT_TRUE(suite != 0);
    appPTR->clearErrorLog_mt_safe();
    testing::internal::CaptureStderr();
    EXPECT_EQ( kOfxStatOK, suite->message(_effect, kOfxMessageLog, 0, "OfxSuiteStatus: %s", "effect log") );
    EXPECT_EQ( kOfxStatOK, suite->message(0, kOfxMessageLog, 0, "OfxSuiteStatus: %s", "host log") );
    EXPECT_EQ( kOfxStatOK, suite->message(0, kOfxMessageWarning, 0, "OfxSuiteStatus: %s", "host warning") );
    EXPECT_EQ( kOfxStatOK, suite->message(0, kOfxMessageError, 0, "OfxSuiteStatus: %s", "host error") );
    const std::string printed = testing::internal::GetCapturedStderr();
    EXPECT_EQ( 1, countOf(printed, _node->getLabel() + ": OfxSuiteStatus: effect log") ) << printed;
    EXPECT_EQ( 1, countOf(printed, "Plug-in: OfxSuiteStatus: host log") ) << printed;
    EXPECT_EQ( 1, countOf(printed, "Plug-in: OfxSuiteStatus: host warning") ) << printed;
    EXPECT_EQ( 1, countOf(printed, "Plug-in: OfxSuiteStatus: host error") ) << printed;
    // they stay in the log
    std::list<LogEntry> entries;
    appPTR->getErrorLog_mt_safe(&entries);
    EXPECT_EQ( 4u, entries.size() );

    // so is any other entry of the log, when it is written (e.g. the OpenGL or auto-save messages), unless the code
    // that wrote it printed it; and the log, printed later, doesn't print them again
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8("OfxSuiteStatus"), QDateTime::currentDateTime(), QString::fromUtf8("written to the log") );
    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8("OfxSuiteStatus"), QDateTime::currentDateTime(), QString::fromUtf8("printed by its writer"),
                                     false, LogEntry::LogEntryColor(), true /*printed*/ );
    appPTR->showErrorLog();
    const std::string printedLater = testing::internal::GetCapturedStderr();
    const std::string shown = testing::internal::GetCapturedStdout();
    EXPECT_EQ( 1, countOf(printedLater, "OfxSuiteStatus: written to the log") ) << printedLater;
    EXPECT_EQ( 0, countOf(printedLater, "printed by its writer") ) << printedLater;
    EXPECT_EQ( 0, countOf(shown, "OfxSuiteStatus") ) << shown;
    appPTR->getErrorLog_mt_safe(&entries);
    EXPECT_EQ( 6u, entries.size() );
    appPTR->clearErrorLog_mt_safe();
}

// The same for the other messages that go to the log in background mode: an error that a plug-in posts during a render,
// on a thread other than the main thread (Node::message()), is printed once, and the log is not printed with it (it
// printed every entry again for each error); a load warning, printed when it is written
// (reportKnobSerializationWarning()), is not printed again with the log (#2639).
TEST_F(OfxSuiteStatusTest, ThreadErrorsAndLoadWarningsPrintedOnceInBackground)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( appPTR->isBackground() );
    const OfxMessageSuiteV1* suite = (const OfxMessageSuiteV1*)fetchSuite(kOfxMessageSuite, 1);
    ASSERT_TRUE(suite != 0);
    appPTR->clearErrorLog_mt_safe();
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    OfxStatus first = kOfxStatFailed, second = kOfxStatFailed;
    const OfxImageEffectHandle effect = _effect;
    std::thread thread([suite, effect, &first, &second]() {
        first = suite->message(effect, kOfxMessageError, 0, "OfxSuiteStatus: %s", "thread error 1");
        second = suite->message(effect, kOfxMessageError, 0, "OfxSuiteStatus: %s", "thread error 2");
    });
    thread.join();
    reportKnobSerializationWarning("OfxSuiteStatusKnob", "OfxSuiteStatus: load warning");
    const std::string printed = testing::internal::GetCapturedStderr();
    const std::string shownWithMessages = testing::internal::GetCapturedStdout();
    EXPECT_EQ(kOfxStatOK, first);
    EXPECT_EQ(kOfxStatOK, second);
    EXPECT_EQ( 1, countOf(printed, _node->getLabel() + ": OfxSuiteStatus: thread error 1") ) << printed;
    EXPECT_EQ( 1, countOf(printed, _node->getLabel() + ": OfxSuiteStatus: thread error 2") ) << printed;
    EXPECT_EQ( 1, countOf(printed, "OfxSuiteStatus: load warning") ) << printed;
    EXPECT_EQ( 0, countOf(shownWithMessages, "OfxSuiteStatus:") ) << shownWithMessages;
    testing::internal::CaptureStdout();
    appPTR->showErrorLog();
    const std::string shown = testing::internal::GetCapturedStdout();
    EXPECT_EQ( 0, countOf(shown, "OfxSuiteStatus:") ) << shown;
    appPTR->clearErrorLog_mt_safe();
}

// progressUpdate: "kOfxStatErrBadHandle - the progress handle was invalid": there is no progress task to
// update before progressStart. Natron's progress panel answered kOfxStatReplyNo, which means "abort".
TEST_F(OfxSuiteStatusTest, ProgressUpdateWithoutStart)
{
    if ( skipped() ) {
        return;
    }
    const OfxProgressSuiteV1* suite = (const OfxProgressSuiteV1*)fetchSuite(kOfxProgressSuite, 1);
    ASSERT_TRUE(suite != 0);
    OfxStatus stat = suite->progressUpdate(_effect, 0.5);
    EXPECT_NE(kOfxStatReplyNo, stat);
    EXPECT_EQ(kOfxStatErrBadHandle, stat);

    EXPECT_EQ( kOfxStatOK, suite->progressStart(_effect, "OfxSuiteStatus") );
    EXPECT_EQ( kOfxStatOK, suite->progressUpdate(_effect, 0.5) );
    EXPECT_EQ( kOfxStatOK, suite->progressEnd(_effect) );
    EXPECT_EQ( kOfxStatErrBadHandle, suite->progressUpdate(_effect, 0.5) );
}

// gotoTime "moves the timeline to time": Natron's timeline has integer frames, so it goes to the nearest one
// (it used to truncate). An illegal time gives kOfxStatErrValue or leaves the timeline alone.
TEST_F(OfxSuiteStatusTest, GotoTime)
{
    if ( skipped() ) {
        return;
    }
    const OfxTimeLineSuiteV1* suite = (const OfxTimeLineSuiteV1*)fetchSuite(kOfxTimeLineSuite, 1);
    ASSERT_TRUE(suite != 0);
    TimeLinePtr timeline = _node->getApp()->getTimeLine();
    const SequenceTime startFrame = timeline->currentFrame();

    EXPECT_EQ( kOfxStatOK, suite->gotoTime(_effect, 4.9999999) );
    EXPECT_EQ( 5, timeline->currentFrame() );
    double time = 0.;
    EXPECT_EQ( kOfxStatOK, suite->getTime(_effect, &time) );
    EXPECT_EQ(5., time);
    EXPECT_EQ( kOfxStatOK, suite->gotoTime(_effect, -2.6) );
    EXPECT_EQ( -3, timeline->currentFrame() );
    EXPECT_EQ( kOfxStatErrValue, suite->gotoTime( _effect, std::numeric_limits<double>::quiet_NaN() ) );
    EXPECT_EQ( -3, timeline->currentFrame() );
    // an infinite or huge time has no frame: "an illegal value", and the timeline does not move
    EXPECT_EQ( kOfxStatErrValue, suite->gotoTime( _effect, std::numeric_limits<double>::infinity() ) );
    EXPECT_EQ( -3, timeline->currentFrame() );
    EXPECT_EQ( kOfxStatErrValue, suite->gotoTime(_effect, 1e300) );
    EXPECT_EQ( -3, timeline->currentFrame() );

    timeline->seekFrame(startFrame, false, 0, eTimelineChangeReasonOtherSeek);
}

// The progress and timeline suites: "kOfxStatErrBadHandle - effectInstance was invalid" (ofxProgress.h), "the effect
// handle was invalid" (ofxTimeLine.h). A pointer that is not an effect is told by the magic number of
// ImageEffect::Base (HostSupport's fromHandle<ImageEffect::Base>()); it used to be cast and dynamic_cast.
TEST_F(OfxSuiteStatusTest, EffectHandleNotAnEffect)
{
    if ( skipped() ) {
        return;
    }
    const OfxProgressSuiteV1* progress = (const OfxProgressSuiteV1*)fetchSuite(kOfxProgressSuite, 1);
    const OfxTimeLineSuiteV1* timeline = (const OfxTimeLineSuiteV1*)fetchSuite(kOfxTimeLineSuite, 1);
    ASSERT_TRUE(progress && timeline);
    std::vector<unsigned char> notAnEffect(256, 0);
    void* bad = &notAnEffect[0];

    EXPECT_EQ( kOfxStatErrBadHandle, progress->progressStart(bad, "OfxSuiteStatus") );
    EXPECT_EQ( kOfxStatErrBadHandle, progress->progressUpdate(bad, 0.5) );
    EXPECT_EQ( kOfxStatErrBadHandle, progress->progressEnd(bad) );
    double time = 0., first = 0., last = 0.;
    EXPECT_EQ( kOfxStatErrBadHandle, timeline->getTime(bad, &time) );
    EXPECT_EQ( kOfxStatErrBadHandle, timeline->gotoTime(bad, 1.) );
    EXPECT_EQ( kOfxStatErrBadHandle, timeline->getTimeBounds(bad, &first, &last) );
    EXPECT_EQ( kOfxStatOK, timeline->getTime(_effect, &time) );
}

// kOfxPropType: "kOfxTypeParameterInstance" is the "string value on the kOfxPropType property for all parameter
// instances" (ofxParam.h); a parameter instance used to keep its descriptor's kOfxTypeParameter
TEST_F(OfxSuiteStatusTest, ParamInstanceType)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* params = NatronTestPlugin::parameterSuite();
    const OfxPropertySuiteV1* props = NatronTestPlugin::propertySuite();
    OFX::Host::Param::Instance* value = NatronTestPlugin::ofxParam(_node, "doubleFrom");
    ASSERT_TRUE(params && props && value);
    OfxPropertySetHandle valueProps = 0;
    ASSERT_EQ( kOfxStatOK, params->paramGetPropertySet( (OfxParamHandle)value->getHandle(), &valueProps ) );
    const char* type = 0;
    ASSERT_EQ( kOfxStatOK, props->propGetString(valueProps, kOfxPropType, 0, &type) );
    EXPECT_STREQ(kOfxTypeParameterInstance, type);
}

#ifdef OFX_SUPPORTS_OPENGLRENDER
// flushResources: "kOfxStatOK - the host has actually released some resources", "kOfxStatReplyDefault -
// nothing the host could do": with no OpenGL context on this thread, Natron releases nothing now, so the plug-in must
// not retry its allocation (with idle textures on its context: OpenGLRenderers.TexturePoolSharedByTheContextsAndTrimmed).
TEST(OfxSuiteStatus, FlushResources)
{
    const OfxImageEffectOpenGLRenderSuiteV1* suite = (const OfxImageEffectOpenGLRenderSuiteV1*)fetchSuite(kOfxOpenGLRenderSuite, 1);

    ASSERT_TRUE(suite != 0);
    EXPECT_EQ( kOfxStatReplyDefault, suite->flushResources() );
}

#endif

#ifdef OFX_SUPPORTS_DIALOG
namespace {
const OfxDialogSuiteV2*
dialogSuite()
{
    return (const OfxDialogSuiteV2*)fetchSuite(kOfxDialogSuite, 2);
}

// requestDialog from another thread, as a render thread does
OfxStatus
requestDialogFromThread(const OfxDialogSuiteV2* suite,
                        OfxImageEffectHandle effect)
{
    OfxStatus stat = kOfxStatErrUnknown;
    std::thread t([&]() {
        stat = suite->requestDialog(effect, 0, 0);
    });

    t.join();

    return stat;
}
} // anonymous namespace

// requestDialog: "kOfxStatOK - The host has queued the request and will send an 'OfxActionDialog'",
// "kOfxStatFailed - The host has no provision for this or can not deal with it currently". On the main
// thread, Natron sends it at once; from another thread, it queues it to the main thread.
TEST_F(OfxSuiteStatusTest, RequestDialog)
{
    if ( skipped() ) {
        return;
    }
    const OfxDialogSuiteV2* suite = dialogSuite();
    ASSERT_TRUE(suite != 0);
    const int dialogs = NatronTestPlugin::counter("Params.dialog");

    EXPECT_EQ( kOfxStatOK, suite->requestDialog(_effect, 0, 0) );
    EXPECT_EQ( dialogs + 1, NatronTestPlugin::counter("Params.dialog") );

    EXPECT_EQ( kOfxStatOK, requestDialogFromThread(suite, _effect) );
    EXPECT_EQ( dialogs + 1, NatronTestPlugin::counter("Params.dialog") );
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    EXPECT_EQ( dialogs + 2, NatronTestPlugin::counter("Params.dialog") );

    // no handle, and no action of an effect running on this thread: no effect to send it to
    EXPECT_EQ( kOfxStatFailed, suite->requestDialog(0, 0, 0) );

    // a handle that is not an effect (the magic number of ImageEffect::Base, fromHandle<ImageEffect::Base>()): ofxDialog.h has
    // no kOfxStatErrBadHandle, so kOfxStatFailed, and no dialog; without the check, it was cast and dynamic_cast
    std::vector<unsigned char> notAnEffect(256, 0);
    EXPECT_EQ( kOfxStatFailed, suite->requestDialog( (OfxImageEffectHandle)&notAnEffect[0], 0, 0 ) );
    EXPECT_EQ( dialogs + 2, NatronTestPlugin::counter("Params.dialog") );
}

// A request queued from another thread, then the node is destroyed before the main thread processes it:
// the queued request held a raw pointer to the destroyed effect, and sent it the action (#1608).
TEST_F(OfxSuiteStatusTest, RequestDialogEffectDestroyed)
{
    if ( skipped() ) {
        return;
    }
    const OfxDialogSuiteV2* suite = dialogSuite();
    ASSERT_TRUE(suite != 0);
    const int live = NatronTestPlugin::counter("Params.live");
    const int dialogs = NatronTestPlugin::counter("Params.dialog");
    const int deadDialogs = NatronTestPlugin::counter("Params.dialogDead");

    EXPECT_EQ( kOfxStatOK, requestDialogFromThread(suite, _effect) );
    TearDown();
    _effect = 0;
    // the instance is destroyed, and the request is still queued
    ASSERT_EQ( live - 1, NatronTestPlugin::counter("Params.live") );
    ASSERT_EQ( dialogs, NatronTestPlugin::counter("Params.dialog") );
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    EXPECT_EQ( dialogs, NatronTestPlugin::counter("Params.dialog") );
    EXPECT_EQ( deadDialogs, NatronTestPlugin::counter("Params.dialogDead") );
}

#endif // OFX_SUPPORTS_DIALOG

// The parameter properties that ofxParam.h documents as "instance (read only)" are plug-in read-only on
// instances (NatronGitHub/openfx#205), but Natron's read-only policy (ePluginReadOnlyWarn, Engine/OfxHost.cpp,
// for old plug-ins) still accepts a write, with a warning. kOfxParamPropGroupOpen stays writable on instances
// (a Natron extension, ofxNatron.h), and a write opens or closes the group knob (OfxGroupInstance::setOpen()).
TEST_F(OfxSuiteStatusTest, InstanceReadOnlyParamProperties)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* params = NatronTestPlugin::parameterSuite();
    const OfxPropertySuiteV1* props = NatronTestPlugin::propertySuite();
    OFX::Host::Param::Instance* value = NatronTestPlugin::ofxParam(_node, "doubleFrom");
    ASSERT_TRUE(params && props && value);
    OfxPropertySetHandle valueProps = 0;
    ASSERT_EQ( kOfxStatOK, params->paramGetPropertySet( (OfxParamHandle)value->getHandle(), &valueProps ) );
    EXPECT_EQ( kOfxStatOK, props->propSetInt(valueProps, kOfxParamPropAnimates, 0, 0) );

    OFX::Host::Param::Instance* group = NatronTestPlugin::ofxParam(_node, "group");
    KnobGroupPtr groupKnob = std::dynamic_pointer_cast<KnobGroup>( _node->getKnobByName("group") );
    ASSERT_TRUE(group && groupKnob);
    OfxPropertySetHandle groupProps = 0;
    ASSERT_EQ( kOfxStatOK, params->paramGetPropertySet( (OfxParamHandle)group->getHandle(), &groupProps ) );
    EXPECT_EQ( kOfxStatOK, props->propSetInt(groupProps, kOfxParamPropGroupOpen, 0, 0) );
    EXPECT_FALSE( groupKnob->getValue() );
    EXPECT_EQ( kOfxStatOK, props->propSetInt(groupProps, kOfxParamPropGroupOpen, 0, 1) );
    EXPECT_TRUE( groupKnob->getValue() );
}

// The statuses that OFX actions return, and what Natron does with each, with the test plug-in
// net.natron.test.ActionStatus (Tests/OfxTestPlugin/NatronTestPluginActionStatus.cpp), whose actions return
// the status the test chose. Its Source input is a net.natron.test.Generator.
namespace {
const double kActionTime = 1.;

using NatronTestPlugin::CounterScope;

bool
canRunActionStatusTest()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus, kNatronTestPluginGenerator });
}

// a net.natron.test.ActionStatus node, with a net.natron.test.Generator on its Source input, destroyed
// with nodes. If failingSource is true, the region of definition and the render of the generator fail.
NodePtr
createActionStatusNode(NatronTest::NodeScope& nodes,
                       bool failingSource = false)
{
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr node = nodes.create(kNatronTestPluginActionStatus);

    if ( !generator || !node || !node->getApp()->getProject()->connectNodes(0, generator, node) ) {
        return NodePtr();
    }
    if (failingSource) {
        KnobBoolPtr fail = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fail") );
        if (!fail) {
            return NodePtr();
        }
        fail->setValue(true);
    }

    return node;
}

// render node at kActionTime, and return what Natron printed (the tests run in background mode, where
// Node::setPersistentMessage() prints the message instead of keeping it)
std::string
renderAndCaptureMessages(const NodePtr& node,
                         const AbortableRenderInfoPtr& abortInfo = AbortableRenderInfoPtr())
{
    testing::internal::CaptureStdout();
    const ImagePtr image = NatronTestPlugin::renderFrame(node, kActionTime, true, abortInfo);
    std::string output = testing::internal::GetCapturedStdout();
    EXPECT_FALSE( bool(image) ) << "the render must fail";

    return output;
}

const char kUnknownFailure[] = "Unknown failure reason.";
const char kUnlicensed[] = "The plug-in ActionStatus is not licensed.";
const char kUnlicensedRenderWarning[] = "may be degraded or watermarked";

// the entries of the error log that warn that a render to disk used unlicensed plug-ins (DefaultScheduler)
std::list<std::string>
unlicensedRenderWarnings()
{
    std::list<LogEntry> entries;
    appPTR->getErrorLog_mt_safe(&entries);
    std::list<std::string> warnings;
    for (const LogEntry& e : entries) {
        const std::string message = e.message.toStdString();
        if (message.find(kUnlicensedRenderWarning) != std::string::npos) {
            warnings.push_back(message);
        }
    }

    return warnings;
}

// a Write node of .natrontestversion files in dir (its encoder PLUGINID_OFX_WRITEPFM writes nothing, it counts the
// frames it renders, "VersionWriter.frameN"), with source on its input, destroyed with nodes
NodePtr
createTestWriteNode(NatronTest::NodeScope& nodes,
                    const NodePtr& source,
                    const QString& dir)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_WRITE, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, dir.toStdString() + "/out####.natrontestversion" );
    NodePtr write = nodes.add( app->createNode(args) );
    if ( !write || !app->getProject()->connectNodes(0, source, write) ) {
        return NodePtr();
    }

    return write;
}

// the elements of m, row by row
std::array<double, 9>
matrixElements(const Transform::Matrix3x3& m)
{
    return { { m.a, m.b, m.c, m.d, m.e, m.f, m.g, m.h, m.i } };
}
} // anonymous namespace

// Regression test for #2062 (https://github.com/NatronGitHub/Natron/issues/2062): a render that fails
// without a message from the plug-in gets an error message. kOfxImageEffectActionRender returns (OFX 1.5.1,
// ofxImageEffect.h) "kOfxStatFailed, something wrong, but no error code appropriate, plugin to post message"
// or kOfxStatErrFatal, but a plug-in may not post a message: Natron then posts "Unknown failure reason.",
// which it computed but never posted. kOfxStatErrImageFormat and kOfxStatErrMemory keep their own messages.
// In background mode, the message printed names the node (#2067, https://github.com/NatronGitHub/Natron/issues/2067).
TEST(OfxActionStatus, RenderFailureMessage)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    struct Case
    {
        const char* id;
        OfxStatus status;
        const char* message;
    };
    const Case cases[] = {
        { "Failed", kOfxStatFailed, kUnknownFailure },
        { "ErrFatal", kOfxStatErrFatal, kUnknownFailure },
        { "ErrImageFormat", kOfxStatErrImageFormat, "Bad image format was supplied by " NATRON_APPLICATION_NAME "." },
        { "ErrMemory", kOfxStatErrMemory, "Out of memory!" },
        // (kOfxStatUnlicensed is not a failure: see UnlicensedRenderContinues)
    };

    for (const Case& c : cases) {
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) ) << c.id;
        CounterScope status("ActionStatus.status.render", c.status);
        const int renders = NatronTestPlugin::counter("ActionStatus.render");
        const std::string output = renderAndCaptureMessages(node);
        EXPECT_EQ( 1, NatronTestPlugin::counter("ActionStatus.render") - renders ) << c.id;
        EXPECT_NE( std::string::npos, output.find(c.message) ) << c.id << ": " << output;
        // the printed message names the node and the type of the message (#2067)
        const std::string line = "Persistent message: " + node->getScriptName_mt_safe() + " error: " + c.message + "\n";
        EXPECT_NE( std::string::npos, output.find(line) ) << c.id << ": " << output;
    }
}

// kOfxActionPurgeCaches and kOfxActionSyncPrivateData may return "kOfxStatOK, kOfxStatReplyDefault,
// kOfxStatErrFatal, kOfxStatFailed" (OFX 1.5.1, ofxCore.h). Natron sends both when it purges the caches of an
// effect (OfxEffectInstance::purgeCaches(), on "Clear all caches"): each failure is accepted, and the second
// action is still sent after a failed first one. A build with assertions used to abort on the failures (#1385).
TEST(OfxActionStatus, PurgeCachesAndSyncPrivateDataFailures)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    const OfxStatus statuses[] = { kOfxStatOK, kOfxStatFailed, kOfxStatErrFatal };
    for (OfxStatus status : statuses) {
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) ) << status;
        CounterScope purgeStatus("ActionStatus.status.purgeCaches", status);
        CounterScope syncStatus("ActionStatus.status.syncPrivateData", status);
        const int purges = NatronTestPlugin::counter("ActionStatus.purgeCaches");
        const int syncs = NatronTestPlugin::counter("ActionStatus.syncPrivateData");
        node->getEffectInstance()->purgeCaches();
        EXPECT_EQ( 1, NatronTestPlugin::counter("ActionStatus.purgeCaches") - purges ) << status;
        EXPECT_EQ( 1, NatronTestPlugin::counter("ActionStatus.syncPrivateData") - syncs ) << status;
    }
}

namespace {
// Preferences > Rendering > Unlicensed plug-ins set to value (0: "Render and warn", kOfxUnlicensedContinue; 1: "Fail
// the render", kOfxUnlicensedFail) while it exists
class UnlicensedPluginsSettingScope
{
public:
    explicit UnlicensedPluginsSettingScope(int value)
        : _knob( std::dynamic_pointer_cast<KnobChoice>( appPTR->getCurrentSettings()->getKnobByName("unlicensedPlugins") ) )
        , _old(_knob ? _knob->getValue() : 0)
    {
        if (_knob) {
            _knob->setValue(value);
        }
    }

    ~UnlicensedPluginsSettingScope()
    {
        if (_knob) {
            _knob->setValue(_old);
        }
    }

    bool isValid() const { return bool(_knob); }

    UnlicensedPluginsSettingScope(const UnlicensedPluginsSettingScope&) = delete;
    UnlicensedPluginsSettingScope& operator=(const UnlicensedPluginsSettingScope&) = delete;

private:
    const KnobChoicePtr _knob;
    const int _old;
};
} // anonymous namespace

// Regression test for #1142 (https://github.com/NatronGitHub/Natron/issues/1142): Natron sets
// kOfxImageEffectPropBehaviourWhenUnlicensed (OFX after 1.5.1, openfx main, ofxImageEffect.h: "The host's behaviour
// when the plug-in is unlicensed", in the inArgs of kOfxImageEffectActionBeginSequenceRender and
// kOfxImageEffectActionRender) to kOfxUnlicensedContinue, the default of Preferences > Rendering > Unlicensed plug-ins,
// in a render as the viewer's and in a render to disk. (kOfxUnlicensedFail: UnlicensedFailFailsTheRender.)
TEST(OfxActionStatus, BehaviourWhenUnlicensedIsContinue)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus, kNatronTestPluginGenerator, PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    const UnlicensedPluginsSettingScope renderAndWarn(0);
    ASSERT_TRUE( renderAndWarn.isValid() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::NodeScope nodes;
    NodePtr node = createActionStatusNode(nodes);
    ASSERT_TRUE( bool(node) );
    NodePtr write = createTestWriteNode( nodes, node, tmpDir.path() );
    ASSERT_TRUE( bool(write) );
    for (const char * action : { "render", "beginSequenceRender" }) {
        for (const char * seen : { "continue", "fail", "other", "unset" }) {
            NatronTestPlugin::setCounter(std::string("ActionStatus.") + action + ".behaviourWhenUnlicensed." + seen, 0);
        }
    }

    // as the viewer renders
    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(node, kActionTime, true) ) );
    EXPECT_LE( 1, NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.continue") );
    EXPECT_LE( 1, NatronTestPlugin::counter("ActionStatus.beginSequenceRender.behaviourWhenUnlicensed.continue") );
    // on disk (the cache would answer the frame rendered above)
    appPTR->clearAllCaches();
    const int renders = NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.continue");
    NatronTestPlugin::renderSequence(write, 1, 1);
    EXPECT_LT( renders, NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.continue") );
    for (const char * action : { "render", "beginSequenceRender" }) {
        for (const char * seen : { "fail", "other", "unset" }) {
            const std::string name = std::string("ActionStatus.") + action + ".behaviourWhenUnlicensed." + seen;
            EXPECT_EQ( 0, NatronTestPlugin::counter(name) ) << name;
        }
    }
}

// Regression test for #1142: with kOfxImageEffectPropBehaviourWhenUnlicensed = kOfxUnlicensedContinue, an unlicensed
// plug-in "should render an image (typically watermarked or a placeholder) and return kOfxStatUnlicensed, which allows
// the host to (for example) warn the user, or fail an offline render" (OFX after 1.5.1, ofxImageEffect.h).
// kOfxStatUnlicensed from kOfxImageEffectActionRender or kOfxImageEffectActionBeginSequenceRender is then a render, not
// a failure ("not licensed"), and a render that writes nothing to disk (here as the viewer renders) doesn't warn.
TEST(OfxActionStatus, UnlicensedRenderContinues)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    const UnlicensedPluginsSettingScope renderAndWarn(0);
    ASSERT_TRUE( renderAndWarn.isValid() );
    for (const char * action : { "render", "beginSequenceRender" }) {
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) ) << action;
        EXPECT_FALSE( node->hasRenderedUnlicensed() ) << action;
        CounterScope status(std::string("ActionStatus.status.") + action, kOfxStatUnlicensed);
        const std::list<std::string>::size_type warnings = unlicensedRenderWarnings().size();
        const int renders = NatronTestPlugin::counter("ActionStatus.render");
        testing::internal::CaptureStdout();
        const ImagePtr image = NatronTestPlugin::renderFrame(node, kActionTime, true);
        const std::string output = testing::internal::GetCapturedStdout();
        EXPECT_TRUE( bool(image) ) << action << ": " << output;
        EXPECT_EQ( 1, NatronTestPlugin::counter("ActionStatus.render") - renders ) << action;
        EXPECT_EQ( std::string::npos, output.find(kUnlicensed) ) << action << ": " << output;
        EXPECT_TRUE( node->hasRenderedUnlicensed() ) << action;
        EXPECT_EQ( warnings, unlicensedRenderWarnings().size() ) << action;
    }
}

// Regression test for #1142: a render to disk (a Write node, from the GUI, app.render() or NatronRenderer) of a graph
// where a plug-in returned kOfxStatUnlicensed from a render action (Render or BeginSequenceRender) warns once, naming the
// node and its plug-in, that the frames may be degraded or watermarked: in the error log, which background mode
// (NatronRenderer, the tests) prints on stderr. (In the GUI, it is also the persistent warning of the Write node:
// Tests/gui/test_unlicensed_write_warning.py.) Its frames are written. The frames may also come from the cache, rendered
// unlicensed by the viewer: the node keeps the warning until every cache is cleared (Clear All Caches, which also resets
// the decoder of a Read node). A licensed graph gets no warning, and neither does a disabled node, which is not
// rendered. (Each case runs even when an earlier one fails.)
TEST(OfxActionStatus, UnlicensedWriteRenderWarns)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus, kNatronTestPluginGenerator,
                                                 PLUGINID_OFX_WRITEPFM, PLUGINID_OFX_READCDR }) ) {
        return;
    }
    const UnlicensedPluginsSettingScope renderAndWarn(0);
    ASSERT_TRUE( renderAndWarn.isValid() );
    enum Before
    {
        eNothing, // the caches are cleared before the render to disk
        eViewer, // the viewer renders frames 1 and 2 unlicensed first, then the plug-in is licensed
        eViewerThenDisabled, // and the node is disabled
        eViewerThenCleared, // and the caches are cleared (Clear All Caches)
    };
    struct Case
    {
        const char* id;
        const char* unlicensedAction; // the action that returns kOfxStatUnlicensed in the render to disk, or NULL
        Before before;
        bool warns;
    };
    const Case cases[] = {
        { "Licensed", NULL, eNothing, false },
        { "Render", "render", eNothing, true },
        { "BeginSequenceRender", "beginSequenceRender", eNothing, true },
        { "FromTheViewerCache", NULL, eViewer, true },
        { "Disabled", NULL, eViewerThenDisabled, false },
        { "CachesCleared", NULL, eViewerThenCleared, false },
    };

    for (const Case& c : cases) {
        QTemporaryDir tmpDir;
        ASSERT_TRUE( tmpDir.isValid() ) << c.id;
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) ) << c.id;
        NodePtr write = createTestWriteNode( nodes, node, tmpDir.path() );
        ASSERT_TRUE( bool(write) ) << c.id;
        appPTR->clearAllCaches();
        if (c.before != eNothing) {
            CounterScope status("ActionStatus.status.render", kOfxStatUnlicensed);
            testing::internal::CaptureStdout();
            EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(node, 1.) ) ) << c.id;
            EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(node, 2.) ) ) << c.id;
            testing::internal::GetCapturedStdout();
            EXPECT_TRUE( node->hasRenderedUnlicensed() ) << c.id;
        }
        if (c.before == eViewerThenDisabled) {
            node->setNodeDisabled(true);
        } else if (c.before == eViewerThenCleared) {
            // the decoder of a Read node, which the user doesn't see (it is in the project's list of nodes all the same),
            // as if it had rendered unlicensed
            AppInstancePtr app = appPTR->getTopLevelInstance();
            CreateNodeArgs args( PLUGINID_OFX_READCDR, app->getProject() );
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
            args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName,
                                                    tmpDir.path().toStdString() + "/in.natrontestversion" );
            const NodePtr read = nodes.add( app->createNode(args) );
            const NodePtr decoder = read ? read->getEmbeddedPluginNode() : NodePtr();
            EXPECT_TRUE( bool(decoder) ) << c.id;
            if (decoder) {
                decoder->setRenderedUnlicensed();
            }
            appPTR->clearAllCaches();
            EXPECT_FALSE( node->hasRenderedUnlicensed() ) << c.id;
            if (decoder) {
                EXPECT_FALSE( decoder->hasRenderedUnlicensed() ) << c.id << ": the decoder";
            }
        }
        CounterScope status(std::string("ActionStatus.status.") + (c.unlicensedAction ? c.unlicensedAction : "render"),
                            c.unlicensedAction ? kOfxStatUnlicensed : kOfxStatOK);
        const std::list<std::string>::size_type warnings = unlicensedRenderWarnings().size();
        const int renders = NatronTestPlugin::counter("ActionStatus.render");
        const int written = NatronTestPlugin::counter("VersionWriter.frame2");
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        NatronTestPlugin::renderSequence(write, 1, 2);
        const std::string errors = testing::internal::GetCapturedStderr();
        const std::string output = testing::internal::GetCapturedStdout();
        if (c.before == eViewer) {
            EXPECT_EQ( renders, NatronTestPlugin::counter("ActionStatus.render") ) << c.id << ": the frames are not the viewer's";
        } else if ( (c.before == eNothing) || (c.before == eViewerThenCleared) ) {
            // (the plug-in is not frame varying: the second frame may be the image of the first)
            EXPECT_LE( 1, NatronTestPlugin::counter("ActionStatus.render") - renders ) << c.id;
        }
        EXPECT_EQ( std::string::npos, output.find(kUnlicensed) ) << c.id << ": " << output;
        // the writer rendered the last frame
        EXPECT_EQ( 1, NatronTestPlugin::counter("VersionWriter.frame2") - written ) << c.id << ": " << output << errors;
        const std::list<std::string> after = unlicensedRenderWarnings();
        if (!c.warns) {
            EXPECT_EQ( warnings, after.size() ) << c.id << ": " << ( after.empty() ? std::string() : after.back() );
            EXPECT_EQ( std::string::npos, errors.find(kUnlicensedRenderWarning) ) << c.id << ": " << errors;
            continue;
        }
        // once for the render of the two frames
        EXPECT_EQ( warnings + 1, after.size() ) << c.id;
        if ( after.size() <= warnings ) {
            continue;
        }
        const std::string named = node->getFullyQualifiedName() + " (ActionStatus)";
        EXPECT_NE( std::string::npos, after.back().find(named) ) << c.id << ": " << after.back();
        const std::string::size_type first = errors.find(kUnlicensedRenderWarning);
        EXPECT_NE( std::string::npos, first ) << c.id << ": " << errors;
        EXPECT_EQ( std::string::npos, errors.find(kUnlicensedRenderWarning, first + 1) ) << c.id << ": " << errors;
    }
}

// Regression test for #1142: with Preferences > Rendering > Unlicensed plug-ins set to "Fail the render", Natron sets
// kOfxImageEffectPropBehaviourWhenUnlicensed to kOfxUnlicensedFail (openfx main, ofxImageEffect.h: the plug-in "should
// return kOfxStatUnlicensed and may do this without any rendering, because it knows the host will fail the render").
// kOfxStatUnlicensed from kOfxImageEffectActionRender or kOfxImageEffectActionBeginSequenceRender then fails the render,
// saying that the plug-in is not licensed; the node is not marked as rendered unlicensed, and a render to disk fails
// without the end-of-render warning, which is for renders that went on. The status is read with the value the plug-in
// was told, the one of the preference when the render of the frame started: a change of the preference while the
// plug-in renders (here while it waits in its Render action) doesn't turn its kOfxStatUnlicensed, which may come
// "without any rendering", into a render.
TEST(OfxActionStatus, UnlicensedFailFailsTheRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginActionStatus, kNatronTestPluginGenerator,
                                                 PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    const UnlicensedPluginsSettingScope fail(1);
    ASSERT_TRUE( fail.isValid() );
    for (const char * action : { "render", "beginSequenceRender" }) {
        for (const char * seen : { "continue", "fail", "other", "unset" }) {
            NatronTestPlugin::setCounter(std::string("ActionStatus.") + action + ".behaviourWhenUnlicensed." + seen, 0);
        }
    }
    {
        // the property, in a render that succeeds
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) );
        appPTR->clearAllCaches();
        EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(node, kActionTime, true) ) );
        for (const char * action : { "render", "beginSequenceRender" }) {
            const std::string name = std::string("ActionStatus.") + action + ".behaviourWhenUnlicensed.";
            EXPECT_LE( 1, NatronTestPlugin::counter(name + "fail") ) << action;
            EXPECT_EQ( 0, NatronTestPlugin::counter(name + "continue") ) << action;
        }
    }
    for (const char * action : { "render", "beginSequenceRender" }) {
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) ) << action;
        appPTR->clearAllCaches();
        CounterScope status(std::string("ActionStatus.status.") + action, kOfxStatUnlicensed);
        const std::string output = renderAndCaptureMessages(node);
        EXPECT_NE( std::string::npos, output.find(kUnlicensed) ) << action << ": " << output;
        EXPECT_FALSE( node->hasRenderedUnlicensed() ) << action;
    }
    {
        // the preference set to "Render and warn" while the Render action runs, told kOfxUnlicensedFail
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) );
        appPTR->clearAllCaches();
        CounterScope status("ActionStatus.status.render", kOfxStatUnlicensed);
        CounterScope waitForGo("ActionStatus.render.waitForGo", 1);
        CounterScope go("ActionStatus.render.go", 0);
        const int paused = NatronTestPlugin::counter("ActionStatus.render.paused");
        const int toldFail = NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.fail");
        const int toldContinue = NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.continue");
        std::atomic<bool> rendered(true);
        std::unique_ptr<UnlicensedPluginsSettingScope> renderAndWarn; // (destroyed after the render thread)
        {
            NatronTest::JoiningThread renderer([node, &rendered]() {
                rendered = bool( NatronTestPlugin::renderFrame(node, kActionTime, true) );
            });
            const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while ( (NatronTestPlugin::counter("ActionStatus.render.paused") == paused) &&
                    (std::chrono::steady_clock::now() < end) ) {
                std::this_thread::sleep_for( std::chrono::milliseconds(1) );
            }
            EXPECT_EQ( paused + 1, NatronTestPlugin::counter("ActionStatus.render.paused") ) << "the Render action did not run";
            renderAndWarn = std::make_unique<UnlicensedPluginsSettingScope>(0);
            NatronTestPlugin::setCounter("ActionStatus.render.go", 1);
        }
        EXPECT_LT( toldFail, NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.fail") );
        EXPECT_EQ( toldContinue, NatronTestPlugin::counter("ActionStatus.render.behaviourWhenUnlicensed.continue") );
        EXPECT_FALSE(rendered) << "the status was read with the new preference";
        EXPECT_FALSE( node->hasRenderedUnlicensed() );
    }
    {
        // a render to disk
        QTemporaryDir tmpDir;
        ASSERT_TRUE( tmpDir.isValid() );
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes);
        ASSERT_TRUE( bool(node) );
        NodePtr write = createTestWriteNode( nodes, node, tmpDir.path() );
        ASSERT_TRUE( bool(write) );
        appPTR->clearAllCaches();
        CounterScope status("ActionStatus.status.render", kOfxStatUnlicensed);
        const std::list<std::string>::size_type warnings = unlicensedRenderWarnings().size();
        const int written = NatronTestPlugin::counter("VersionWriter.frame1");
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        NatronTestPlugin::renderSequence(write, 1, 1);
        const std::string errors = testing::internal::GetCapturedStderr();
        const std::string output = testing::internal::GetCapturedStdout();
        EXPECT_NE( std::string::npos, (output + errors).find(kUnlicensed) ) << output << errors;
        EXPECT_EQ( written, NatronTestPlugin::counter("VersionWriter.frame1") ) << "the frame was written";
        EXPECT_EQ( warnings, unlicensedRenderWarnings().size() );
        EXPECT_FALSE( node->hasRenderedUnlicensed() );
    }
}

// Regression test for #1142 (https://github.com/NatronGitHub/Natron/issues/1142): kOfxStatUnlicensed (OFX after
// 1.5.1, openfx main, ofxCore.h: "the plug-in is unlicensed") from kOfxActionCreateInstance fails with a message that
// says so, not a generic one. (From the render actions, it is a render with the default "Render and warn": see
// UnlicensedRenderContinues; with "Fail the render", see UnlicensedFailFailsTheRender.)
TEST(OfxActionStatus, UnlicensedMessage)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    {
        NatronTest::NodeScope nodes;
        CounterScope status("ActionStatus.status.createInstance", kOfxStatUnlicensed);
        testing::internal::CaptureStderr();
        NodePtr node = nodes.create(kNatronTestPluginActionStatus);
        const std::string output = testing::internal::GetCapturedStderr();
        EXPECT_FALSE( bool(node) );
        EXPECT_NE( std::string::npos, output.find(kUnlicensed) ) << output;
    }
}

// Regression test for #2290 (https://github.com/NatronGitHub/Natron/issues/2290): a node that can't be created because
// its plug-in is not licensed (kOfxStatUnlicensed from kOfxActionCreateInstance) gets the missing-plug-ins reason "not
// licensed" (in the project-load error and the placeholder), not "could not be created (see the error log)", so that
// the user installs a licence rather than the plug-in. Once the plug-in is licensed, the reason is the generic one.
TEST(OfxActionStatus, UnlicensedMissingPluginReason)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    const Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(kNatronTestPluginActionStatus), -1, -1, false);
    ASSERT_TRUE(plugin);
    const int major = plugin->getMajorVersion();
    const int minor = plugin->getMinorVersion();
    {
        NatronTest::NodeScope nodes;
        CounterScope status("ActionStatus.status.createInstance", kOfxStatUnlicensed);
        testing::internal::CaptureStderr();
        NodePtr node = nodes.create(kNatronTestPluginActionStatus);
        testing::internal::GetCapturedStderr();
        EXPECT_FALSE( bool(node) );
        const QString reason = PlaceholderNode::getMissingPluginReason(kNatronTestPluginActionStatus, major, minor);
        EXPECT_TRUE( reason.contains( QString::fromUtf8("is not licensed") ) ) << reason.toStdString();
    }
    {
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(kNatronTestPluginActionStatus);
        EXPECT_TRUE( bool(node) );
        const QString reason = PlaceholderNode::getMissingPluginReason(kNatronTestPluginActionStatus, major, minor);
        EXPECT_FALSE( reason.contains( QString::fromUtf8("licensed") ) ) << reason.toStdString();
    }
}

// Regression test for #2067 (https://github.com/NatronGitHub/Natron/issues/2067): in background mode, the printed
// persistent message of the encoder of a Write node names the Write node, as the GUI shows the message on it, with
// its label when it differs from its script name.
TEST(PersistentMessage, NamesTheWriteNodeAndItsLabel)
{
    // the encoder of the .natrontestversion files, so that the Write node needs no other plug-in
    if ( !NatronTestPlugin::requireTestPlugins({ PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_WRITE, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, tmpDir.path().toStdString() + "/out.natrontestversion" );
    NatronTest::NodeScope nodes;
    NodePtr write = nodes.add( app->createNode(args) );
    ASSERT_TRUE( bool(write) );
    WriteNode* writeNode = dynamic_cast<WriteNode*>( write->getEffectInstance().get() );
    ASSERT_TRUE(writeNode != NULL);
    NodePtr encoder = writeNode->getEmbeddedWriter();
    ASSERT_TRUE( bool(encoder) );
    write->setLabel("My output");

    testing::internal::CaptureStdout();
    encoder->setPersistentMessage(eMessageTypeError, "cannot write the file");
    const std::string output = testing::internal::GetCapturedStdout();
    const std::string line = "Persistent message: " + write->getFullyQualifiedName() + " (My output) error: cannot write the file\n";
    EXPECT_NE( std::string::npos, output.find(line) ) << output;
}

// Regression test for #2062: a plug-in may stop a render that the host aborted (abort() returns "1 if the
// effect should abort whatever processing it is doing", OFX 1.5.1, ofxImageEffect.h) by returning
// kOfxStatFailed. The render was cancelled, it did not fail: Natron must not post "Unknown failure reason.".
// The plug-in waits in its render until abort() returns 1; this test aborts the render from another thread.
TEST(OfxActionStatus, AbortedRenderPostsNoMessage)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = createActionStatusNode(nodes);
    ASSERT_TRUE( bool(node) );
    CounterScope status("ActionStatus.status.render", kOfxStatFailed);
    CounterScope waitForAbort("ActionStatus.render.waitForAbort", 1);
    const int waiting = NatronTestPlugin::counter("ActionStatus.render.waiting");
    const int aborted = NatronTestPlugin::counter("ActionStatus.render.aborted");
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true /*canAbort*/, 0);
    std::string output;
    {
        // abort the render once the plug-in waits for it (at most 10 s)
        NatronTest::JoiningThread aborter([abortInfo, waiting]() {
            const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while ( (NatronTestPlugin::counter("ActionStatus.render.waiting") == waiting) &&
                    (std::chrono::steady_clock::now() < end) ) {
                std::this_thread::sleep_for( std::chrono::milliseconds(1) );
            }
            abortInfo->setAborted();
        });
        output = renderAndCaptureMessages(node, abortInfo);
    }
    ASSERT_EQ( aborted + 1, NatronTestPlugin::counter("ActionStatus.render.aborted") ) << "the plug-in did not see the abort";
    EXPECT_EQ( std::string::npos, output.find(kUnknownFailure) ) << output;
}

// Regression test for #2063 (https://github.com/NatronGitHub/Natron/issues/2063): the region of definition
// while Natron doesn't know yet whether the effect supports render scales. Natron then probes: after a
// success at scale 1, it calls the action at scale 0.5; after kOfxStatFailed at another scale, it calls it
// at scale 1. The probe (a Natron heuristic, which the OFX specification doesn't define) only decides the
// render-scale support. The result is the one of the call at the scale asked for, or of the call at scale 1
// when only that one succeeded: the RoD is "in Canonical Coordinates" (kOfxImageEffectPropRegionOfDefinition,
// OFX 1.5.1, ofxImageEffect.h), the same at any scale. The test plug-in returns a different RoD at scale 1
// (kSize 8) and at other scales (16), so that the test sees which call's RoD Natron returns. The bugs: a
// failed probe at scale 0.5 made the RoD at scale 1 fail; after a success at scale 1 only, Natron returned
// the RoD of the failed call, which HostSupport doesn't set ("kOfxStatFailed, something wrong, but no error
// code appropriate, plugin to post message"); and when the call at scale 1 returned kOfxStatReplyDefault and
// the probe kOfxStatOK, the probe's status replaced it, which skipped the check of the input RoDs of the
// default RoD (#1602): a failing input didn't make the RoD fail.
TEST(OfxActionStatus, RegionOfDefinitionRenderScaleProbe)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    struct Case
    {
        const char* id;
        OfxStatus scaleOneStatus;
        OfxStatus otherScaleStatus;
        unsigned int mipmapLevel; // of the RoD asked for: 0 is scale 1, 1 is scale 0.5
        bool failingSource; // the RoD of the Source input fails
        StatusEnum expected;
        double rodSize; // of the RoD returned, if expected is eStatusOK
        EffectInstance::SupportsEnum supportsRenderScale; // after the probe
        int scaleOneCalls; // calls of the action at scale 1
        int otherScaleCalls; // and at other scales
    };
    const Case cases[] = {
        { "BothSucceedAtScaleOne", kOfxStatOK, kOfxStatOK, 0, false, eStatusOK, 8., EffectInstance::eSupportsYes, 1, 1 },
        { "BothSucceedAtHalfScale", kOfxStatOK, kOfxStatOK, 1, false, eStatusOK, 16., EffectInstance::eSupportsYes, 0, 1 },
        { "ProbeAtHalfScaleFails", kOfxStatOK, kOfxStatFailed, 0, false, eStatusOK, 8., EffectInstance::eSupportsNo, 1, 1 },
        { "SucceedsOnlyAtScaleOne", kOfxStatOK, kOfxStatFailed, 1, false, eStatusOK, 8., EffectInstance::eSupportsNo, 1, 1 },
        { "BothFail", kOfxStatFailed, kOfxStatFailed, 1, false, eStatusFailed, 0., EffectInstance::eSupportsMaybe, 1, 1 },
        { "ReplyDefaultThenProbeOK", kOfxStatReplyDefault, kOfxStatOK, 0, true, eStatusFailed, 0., EffectInstance::eSupportsYes, 1, 1 },
    };

    for (const Case& c : cases) {
        NatronTest::NodeScope nodes;
        NodePtr node = createActionStatusNode(nodes, c.failingSource);
        ASSERT_TRUE( bool(node) ) << c.id;
        EffectInstancePtr effect = node->getEffectInstance();
        // creating the node probed the render-scale support already: probe again
        effect->setSupportsRenderScaleMaybe(EffectInstance::eSupportsMaybe);
        CounterScope scaleOne("ActionStatus.status.rodScaleOne", c.scaleOneStatus);
        CounterScope otherScale("ActionStatus.status.rodOtherScale", c.otherScaleStatus);
        const int scaleOneCalls = NatronTestPlugin::counter("ActionStatus.rod.scaleOne");
        const int otherScaleCalls = NatronTestPlugin::counter("ActionStatus.rod.otherScale");
        RectD rod;
        // getRegionOfDefinition(), not getRegionOfDefinition_public(): the actions cache doesn't answer
        EXPECT_EQ( c.expected, effect->getRegionOfDefinition(node->getHashValue(), kActionTime, RenderScale::fromMipmapLevel(c.mipmapLevel),
                                                              ViewIdx(0), &rod) ) << c.id;
        if (c.expected == eStatusOK) {
            EXPECT_EQ( RectD(0., 0., c.rodSize, c.rodSize), rod ) << c.id << ": " << rod.x1 << ' ' << rod.y1 << ' ' << rod.x2 << ' ' << rod.y2;
        }
        EXPECT_EQ( c.supportsRenderScale, effect->supportsRenderScaleMaybe() ) << c.id;
        EXPECT_EQ( c.scaleOneCalls, NatronTestPlugin::counter("ActionStatus.rod.scaleOne") - scaleOneCalls ) << c.id;
        EXPECT_EQ( c.otherScaleCalls, NatronTestPlugin::counter("ActionStatus.rod.otherScale") - otherScaleCalls ) << c.id;
    }
}

// Regression test for #2063: kFnOfxImageEffectActionGetTransform (nuke/fnOfxExtensions.h) returns
// "kOfxStatDefault - don't attempt to use the transform matrix, but render the image as per normal" or
// "kOfxStatOK - the transfrom and clip name were set and can be used to modify the named image
// appropriately". A plug-in may return other statuses: the Support library returns kOfxStatErrMemory,
// kOfxStatErrMissingHostFeature or the status of a suite exception. Natron asserted (a Debug build crashed)
// on any status but kOfxStatOK, kOfxStatReplyDefault and kOfxStatFailed, and copied the matrix that
// HostSupport sets only on kOfxStatOK. Every other status is a failure, which leaves the transform and the
// input as they were.
TEST(OfxActionStatus, GetTransformStatus)
{
    if ( !canRunActionStatusTest() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = createActionStatusNode(nodes);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    const EffectInstancePtr source = effect->getInput(0);
    ASSERT_TRUE( bool(source) );
    struct Case
    {
        const char* id;
        OfxStatus status;
        StatusEnum expected;
    };
    const Case cases[] = {
        { "OK", kOfxStatOK, eStatusOK },
        { "ReplyDefault", kOfxStatReplyDefault, eStatusReplyDefault },
        { "Failed", kOfxStatFailed, eStatusFailed },
        { "ErrMemory", kOfxStatErrMemory, eStatusFailed },
        { "ErrMissingHostFeature", kOfxStatErrMissingHostFeature, eStatusFailed },
        { "ErrFatal", kOfxStatErrFatal, eStatusFailed },
    };

    for (const Case& c : cases) {
        CounterScope status("ActionStatus.status.transform", c.status);
        // the values the outputs keep unless the action succeeded
        const Transform::Matrix3x3 unset(7., 7., 7., 7., 7., 7., 7., 7., 7.);
        Transform::Matrix3x3 transform = unset;
        EffectInstancePtr input;
        EXPECT_EQ( c.expected, effect->getTransform_public(kActionTime, RenderScale::identity, false /*draftRender*/, ViewIdx(0), &input, &transform) ) << c.id;
        if (c.expected == eStatusOK) {
            // the plug-in's matrix, a scale by 2, applied to the Source input
            EXPECT_EQ( source, input ) << c.id;
            EXPECT_EQ( matrixElements( Transform::Matrix3x3(2., 0., 0., 0., 2., 0., 0., 0., 1.) ), matrixElements(transform) ) << c.id;
        } else {
            EXPECT_FALSE( bool(input) ) << c.id;
            EXPECT_EQ( matrixElements(unset), matrixElements(transform) ) << c.id;
        }
    }
}
