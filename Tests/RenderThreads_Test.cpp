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

// The render threads of a sequence render (OutputSchedulerThread, #248), with the test hooks of
// OutputSchedulerThread::setTestHooks(): adjustNumberOfThreads() stops and starts a render thread
// alternately, and the render threads and stopRender() wait at the critical points, to widen the windows
// of the races:
// - a thread told to quit took a frame and quit without rendering it: the render never finished;
// - a thread finishing a frame during stopRender() started a new thread, which was never told to quit:
//   stopRender() waited for it forever;
// - the end of the render, or an abort, woke the scheduler thread before it waited: it waited forever
//   (#1607; the scheduler waits until the render finishes or is aborted before it takes bufMutex).
// The output is a DiskCache node, a built-in writer, after net.natron.test.Params (whose render fills its output with 0).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/BlockingBackgroundRender.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// Holds the scheduler thread of an engine in the first renderFinished that it emits (the report of the end of a render,
// in stopRender()), until release() or the destructor: what the test does meanwhile comes certainly after that report,
// and before the scheduler thread ends the render (its state is still active, its abort still pending).
class RenderFinishedHold
{
public:
    explicit RenderFinishedHold(const RenderEnginePtr& engine)
        : _state( std::make_shared<State>() )
    {
        std::shared_ptr<State> state = _state;
        std::shared_future<void> released = state->release.get_future().share();
        // a connection without a context object is direct: the slot runs in the thread that emits
        _connection = QObject::connect( engine.get(), &RenderEngine::renderFinished, [state, released](int) {
            if (state->calls++ == 0) {
                state->held = true;
                released.wait_for( std::chrono::seconds(30) );
            }
        } );
    }

    RenderFinishedHold(const RenderFinishedHold&) = delete;
    RenderFinishedHold& operator=(const RenderFinishedHold&) = delete;

    ~RenderFinishedHold()
    {
        release();
        QObject::disconnect(_connection);
    }

    // Processes the events until the scheduler thread is held; false after timeoutMs
    bool waitUntilHeld(int timeoutMs) const
    {
        QElapsedTimer timer;
        timer.start();
        while ( !_state->held && (timer.elapsed() < timeoutMs) ) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }

        return _state->held;
    }

    void release()
    {
        if (!_state->released) {
            _state->released = true;
            _state->release.set_value();
        }
    }

    // The number of renderFinished emitted so far
    int calls() const
    {
        return _state->calls;
    }

private:
    struct State
    {
        std::atomic<int> calls{0};
        std::atomic<bool> held{false};
        std::promise<void> release;
        bool released = false; // main thread only
    };

    std::shared_ptr<State> _state;
    QMetaObject::Connection _connection;
};

// The frames reported by RenderEngine::frameRendered, from several render threads
struct RenderedFrames
{
    std::mutex mutex;
    std::set<int> frames;
};

class RenderThreadsTest
    : public ::testing::Test
{
protected:
    NodePtr _source, _output;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        AppInstancePtr app = appPTR->getTopLevelInstance();
        {
            CreateNodeArgs args( kNatronTestPluginParams, app->getProject() );
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            _source = app->createNode(args);
        }
        {
            CreateNodeArgs args( PLUGINID_NATRON_DISKCACHE, app->getProject() );
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            _output = app->createNode(args);
        }
        if (_source && _output) {
            _output->connectInput(_source, 0);
        }
        OutputSchedulerThread::setTestHooks(true, 300);
    }

    virtual void TearDown() OVERRIDE
    {
        OutputSchedulerThread::setTestHooks(false, 0);
        if (_output) {
            _output->destroyNode(true, false);
            _output.reset();
        }
        if (_source) {
            _source->destroyNode(true, false);
            _source.reset();
        }
    }

    bool skipped()
    {
        if (!_source) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }

    OutputEffectInstance* output() const
    {
        return dynamic_cast<OutputEffectInstance*>( _output->getEffectInstance().get() );
    }

    // Waits until the render is not running anymore; returns false after timeoutMs, or, if progress is
    // given, after timeoutMs without a new frame in it (a stall, not a slow render) or after totalTimeoutMs
    // (0: no total limit)
    bool waitForRenderEnd(int timeoutMs,
                          RenderedFrames* progress = NULL,
                          int totalTimeoutMs = 0) const
    {
        QElapsedTimer timer, total;
        timer.start();
        total.start();
        std::size_t nFrames = 0;
        while ( output()->isDoingSequentialRender() ) {
            if (progress) {
                std::lock_guard<std::mutex> l(progress->mutex);
                if (progress->frames.size() != nFrames) {
                    nFrames = progress->frames.size();
                    timer.restart();
                }
            }
            if ( (timer.elapsed() > timeoutMs) || ( progress && (totalTimeoutMs > 0) && (total.elapsed() > totalTimeoutMs) ) ) {
                return false;
            }
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }

        return true;
    }

    // Starts a non-blocking render, and waits until it has started
    void startRender(int first,
                     int last)
    {
        output()->renderFullSequence(false, false, NULL, first, last, 1);
        QElapsedTimer timer;
        timer.start();
        while ( !output()->isDoingSequentialRender() && timer.elapsed() < 5000 ) {
            QCoreApplication::processEvents();
        }
    }
};
} // anonymous namespace

// Every frame is rendered, and the render finishes
TEST_F(RenderThreadsTest, NoFrameIsDropped)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    for (int i = 0; i < 10; ++i) {
        const int nFrames = 500;
        // other frames each time, so that they are not in the cache
        RenderEnginePtr engine = output()->getRenderEngine();
        ASSERT_TRUE( bool(engine) );
        // frameRendered is emitted by the render threads (free-for-all scheduling), and a connection
        // without a context object is direct: the slot runs in those threads, at the same time.
        // Only the frames of the range count, as progress and in the total.
        std::shared_ptr<RenderedFrames> rendered = std::make_shared<RenderedFrames>();
        const int first = 1 + i * nFrames, last = (i + 1) * nFrames;
        NatronTest::ConnectionGuard c( QObject::connect( engine.get(), &RenderEngine::frameRendered, [rendered, first, last](int time, double) {
            if ( (time >= first) && (time <= last) ) {
                std::lock_guard<std::mutex> l(rendered->mutex);
                rendered->frames.insert(time);
            }
        } ) );
        startRender(first, last);
        // A slow runner may take more than 30 s for the 500 frames: fail when no frame comes for 30 s,
        // or when the render lasts more than totalTimeoutMs.
        const int totalTimeoutMs = 300000;
        QElapsedTimer iteration;
        iteration.start();
        const bool ended = waitForRenderEnd(30000, rendered.get(), totalTimeoutMs);
        if ( !ended && (iteration.elapsed() > totalTimeoutMs) ) {
            FAIL() << "the render did not end within " << totalTimeoutMs / 1000 << " s (iteration " << i << ")";
        }
        ASSERT_TRUE(ended) << "the render stalled: no frame for 30 s (iteration " << i << ")";
        std::size_t nRendered;
        {
            std::lock_guard<std::mutex> l(rendered->mutex);
            nRendered = rendered->frames.size();
        }
        EXPECT_EQ( (std::size_t)nFrames, nRendered ) << "iteration " << i;
    }
}

// Aborting the render while the render threads stop and start, many times: the render stops
TEST_F(RenderThreadsTest, AbortStopsTheRender)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    // longer waits, so that a thread finishing a frame adjusts the number of threads during stopRender()
    OutputSchedulerThread::setTestHooks(true, 2000);
    for (int i = 0; i < 20; ++i) {
        startRender(1 + i * 100000, (i + 1) * 100000);
        // let a few frames render
        QElapsedTimer timer;
        timer.start();
        while ( timer.elapsed() < 50 ) {
            QCoreApplication::processEvents();
        }
        RenderEnginePtr engine = output()->getRenderEngine();
        ASSERT_TRUE( bool(engine) );
        engine->abortRenderingNoRestart();
        ASSERT_TRUE( waitForRenderEnd(30000) ) << "the render did not stop after the abort (iteration " << i << ")";
    }
}

// Cancel, then Render again on the same output node (the Progress panel, #2316): the new render waits in the node's
// render requests until the aborted one finishes, the failure report of the aborted render ("Render aborted", which
// calls abortRenderingNoRestart() through notifyRenderFailure()) does not drop it, and it renders every frame and
// ends, so that nothing waits for it forever (AppInstance::waitForRenders())
TEST_F(RenderThreadsTest, RenderAgainAfterAbortRenders)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    RenderEnginePtr engine = output()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    int nChecked = 0; // the iterations where the abort was still being processed when the new render was started
    for (int i = 0; i < 20; ++i) {
        startRender(1 + i * 200000, i * 200000 + 100000);
        QElapsedTimer timer;
        timer.start();
        while ( timer.elapsed() < 20 ) {
            QCoreApplication::processEvents();
        }
        const int first = i * 200000 + 100001;
        const int nFrames = 100;
        const int last = first + nFrames; // one after the last frame
        std::shared_ptr<RenderedFrames> rendered = std::make_shared<RenderedFrames>();
        NatronTest::ConnectionGuard c( QObject::connect( engine.get(), &RenderEngine::frameRendered, [rendered, first, last](int time, double) {
            if ( (time >= first) && (time < last) ) {
                std::lock_guard<std::mutex> l(rendered->mutex);
                rendered->frames.insert(time);
            }
        } ) );
        engine->abortRenderingNoRestart();
        output()->renderFullSequence(false, false, NULL, first, first + nFrames - 1, 1);
        if ( !engine->isSequentialRenderBeingAborted() ) {
            // the abort was already done: the new render is running, and the report below would abort it
            ASSERT_TRUE( waitForRenderEnd(30000) );
            continue;
        }
        ++nChecked;
        engine->abortRenderingNoRestart(); // the report of the aborted render
        timer.restart();
        std::size_t nRendered = 0;
        while ( timer.elapsed() < 30000 ) {
            {
                std::lock_guard<std::mutex> l(rendered->mutex);
                nRendered = rendered->frames.size();
            }
            if ( ( nRendered == static_cast<std::size_t>(nFrames) ) && !output()->isDoingSequentialRender() ) {
                break;
            }
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        EXPECT_EQ( static_cast<std::size_t>(nFrames), nRendered ) << "the render started during the abort did not render (iteration " << i << ")";
        ASSERT_TRUE( waitForRenderEnd(30000) ) << "the render started during the abort did not end (iteration " << i << ")";
    }
    EXPECT_GE(nChecked, 3) << "the abort was over before the new render started in most iterations (it was pending in "
                           << nChecked << " of 20)";
}

// A render asked for while the node renders starts once the main thread has ended the first one
// (OutputEffectInstance::onRenderEnded(): the values held during it set), also when the main thread ends it before the
// scheduler thread has notified the end of the render (the test delay is in DefaultScheduler::endRender(), between the
// two). The next render used to wait for a flag that the scheduler thread set after that: it never started.
TEST_F(RenderThreadsTest, RenderAskedForDuringARenderStartsAfterItsEnd)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    RenderEnginePtr engine = output()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    KnobIntPtr firstFrame = std::dynamic_pointer_cast<KnobInt>( _output->getKnobByName("firstFrame") );
    ASSERT_TRUE( bool(firstFrame) );
    // no churn of the render threads; a delay long enough for the main thread to run the posted end
    OutputSchedulerThread::setTestHooks(false, 100000);
    for (int i = 0; i < 3; ++i) {
        const int first = 1 + i * 100, second = first + 50;
        const int nFrames = 3;
        std::shared_ptr<RenderedFrames> rendered = std::make_shared<RenderedFrames>();
        NatronTest::ConnectionGuard c( QObject::connect( engine.get(), &RenderEngine::frameRendered, [rendered](int time, double) {
            std::lock_guard<std::mutex> l(rendered->mutex);
            rendered->frames.insert(time);
        } ) );
        startRender(first, first + nFrames - 1);
        // the second render waits for the first one
        output()->renderFullSequence(false, false, NULL, second, second + nFrames - 1, 1);
        QElapsedTimer timer;
        timer.start();
        bool valueSet = false;
        std::size_t nSecond = 0;
        while ( timer.elapsed() < 30000 ) {
            {
                std::lock_guard<std::mutex> l(rendered->mutex);
                if ( !valueSet && (rendered->frames.count(first) > 0) ) {
                    // held until the end of the first render
                    valueSet = true;
                    firstFrame->setValue(1000 + i);
                }
                nSecond = 0;
                for (int f = second; f < second + nFrames; ++f) {
                    nSecond += rendered->frames.count(f);
                }
            }
            if ( ( nSecond == static_cast<std::size_t>(nFrames) ) && !output()->isDoingSequentialRender() ) {
                break;
            }
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        EXPECT_TRUE(valueSet) << "iteration " << i;
        EXPECT_EQ( static_cast<std::size_t>(nFrames), nSecond ) << "the render asked for during the first one did not render (iteration " << i << ")";
        ASSERT_TRUE( waitForRenderEnd(30000) ) << "iteration " << i;
        EXPECT_EQ( 1000 + i, firstFrame->getValue() ) << "the value set during the first render (iteration " << i << ")";
    }
}

// Two blocking renders in a row from a thread other than the main one, while the main thread waits for that thread
// and handles no events (a Python thread that calls app.render() twice while the script waits in join()). When no
// value was held during the first render, its scheduler thread starts the next one itself, as in 2.5: the second
// render used to wait for the end of the first one on the main thread, and never started.
TEST_F(RenderThreadsTest, BlockingRendersFromAThreadDoNotNeedTheMainThread)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    // no churn of the render threads
    OutputSchedulerThread::setTestHooks(false, 0);
    OutputEffectInstance* const writer = output();
    RenderEnginePtr engine = writer->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    for (int i = 0; i < 3; ++i) {
        const int first = 1 + i * 100;
        std::shared_ptr<RenderedFrames> rendered = std::make_shared<RenderedFrames>();
        NatronTest::ConnectionGuard c( QObject::connect( engine.get(), &RenderEngine::frameRendered, [rendered](int time, double) {
            std::lock_guard<std::mutex> l(rendered->mutex);
            rendered->frames.insert(time);
        } ) );
        std::future<void> renders = std::async(std::launch::async, [writer, first] {
            for (int r = 0; r < 2; ++r) {
                BlockingBackgroundRender render(writer);
                render.blockingRender(false, first + r * 50, first + r * 50 + 2, 1);
            }
        });
        // the main thread waits without handling events
        const bool done = renders.wait_for( std::chrono::seconds(60) ) == std::future_status::ready;
        if (!done) {
            // let the thread end (the posted ends of the renders start the second one), then fail
            QElapsedTimer timer;
            timer.start();
            while ( (renders.wait_for( std::chrono::milliseconds(1) ) != std::future_status::ready) && (timer.elapsed() < 60000) ) {
                QCoreApplication::processEvents();
            }
        }
        ASSERT_EQ( renders.wait_for( std::chrono::seconds(0) ), std::future_status::ready ) << "the thread did not end (iteration " << i << ")";
        renders.get();
        EXPECT_TRUE(done) << "the second render waited for the main thread (iteration " << i << ")";
        ASSERT_TRUE( waitForRenderEnd(30000) ) << "iteration " << i;
        std::lock_guard<std::mutex> l(rendered->mutex);
        for (int r = 0; r < 2; ++r) {
            for (int f = first + r * 50; f < first + r * 50 + 3; ++f) {
                EXPECT_EQ( 1u, rendered->frames.count(f) ) << "frame " << f << " of render " << r + 1 << " (iteration " << i << ")";
            }
        }
    }
}

// A render asked for during a render in which a value was held starts only once the main thread has set that value,
// param changed callbacks included: the scheduler thread, which looks for held values after the test delay, finds the
// queues already emptied while the main thread still runs the slot connected to the value change, and must not start
// the next render then (the main thread claims the end of the render first, OutputEffectInstance::onRenderEnded()).
TEST_F(RenderThreadsTest, NextRenderWaitsUntilTheHeldValuesAreSet)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    RenderEnginePtr engine = output()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    KnobIntPtr firstFrame = std::dynamic_pointer_cast<KnobInt>( _output->getKnobByName("firstFrame") );
    ASSERT_TRUE( firstFrame && firstFrame->getSignalSlotHandler() );
    // no churn of the render threads; the main thread runs the posted end before the scheduler thread looks for held
    // values
    OutputSchedulerThread::setTestHooks(false, 100000);
    for (int i = 0; i < 3; ++i) {
        const int first = 1 + i * 100, second = first + 50;
        const int nFrames = 3;
        std::shared_ptr<RenderedFrames> rendered = std::make_shared<RenderedFrames>();
        NatronTest::ConnectionGuard c( QObject::connect( engine.get(), &RenderEngine::frameRendered, [rendered](int time, double) {
            std::lock_guard<std::mutex> l(rendered->mutex);
            rendered->frames.insert(time);
        } ) );
        auto countSecond = [rendered, second, nFrames]() {
            std::lock_guard<std::mutex> l(rendered->mutex);
            std::size_t n = 0;
            for (int f = second; f < second + nFrames; ++f) {
                n += rendered->frames.count(f);
            }

            return n;
        };
        // the starts of renders, on the scheduler thread (a direct connection)
        std::shared_ptr<std::atomic<int> > starts = std::make_shared<std::atomic<int> >(0);
        NatronTest::ConnectionGuard s( QObject::connect( engine.get(), &RenderEngine::renderStarted, [starts](bool) {
            ++*starts;
        } ) );
        // a slow param changed slot, run by the main thread when it sets the held value (the first time: the change
        // may be signalled more than once)
        bool armed = false;
        int slotCalls = 0;
        int startsDuringSlot = 0;
        std::size_t framesDuringSlot = 0;
        KnobSignalSlotHandler* const handler = firstFrame->getSignalSlotHandler().get();
        NatronTest::ConnectionGuard v( QObject::connect( handler, &KnobSignalSlotHandler::valueChanged, [&armed, &slotCalls, &startsDuringSlot, &framesDuringSlot, &countSecond, starts](ViewSpec, int, int) {
            if ( !armed || (slotCalls++ > 0) ) {
                return;
            }
            const int startsBefore = *starts;
            const std::size_t before = countSecond();
            QThread::msleep(1000);
            startsDuringSlot = *starts - startsBefore;
            framesDuringSlot = countSecond() - before;
        } ) );
        startRender(first, first + nFrames - 1);
        output()->renderFullSequence(false, false, NULL, second, second + nFrames - 1, 1);
        QElapsedTimer timer;
        timer.start();
        bool valueSet = false;
        while ( timer.elapsed() < 30000 ) {
            bool firstRendered;
            {
                std::lock_guard<std::mutex> l(rendered->mutex);
                firstRendered = rendered->frames.count(first) > 0;
            }
            if (!valueSet && firstRendered) {
                // held until the end of the first render; the slot runs when the main thread sets it (not for the
                // change of the queued value now)
                valueSet = true;
                firstFrame->setValue(1000 + i);
                armed = true;
            }
            if ( ( countSecond() == static_cast<std::size_t>(nFrames) ) && !output()->isDoingSequentialRender() ) {
                break;
            }
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        armed = false;
        EXPECT_TRUE(valueSet) << "iteration " << i;
        EXPECT_GE(slotCalls, 1) << "iteration " << i;
        EXPECT_EQ(0, startsDuringSlot) << "the next render started while the main thread set the held value (iteration " << i << ")";
        EXPECT_EQ(0u, framesDuringSlot) << "the next render rendered while the main thread set the held value (iteration " << i << ")";
        EXPECT_EQ( static_cast<std::size_t>(nFrames), countSecond() ) << "iteration " << i;
        ASSERT_TRUE( waitForRenderEnd(30000) ) << "iteration " << i;
        EXPECT_EQ( 1000 + i, firstFrame->getValue() ) << "iteration " << i;
    }
}

// K right after a change restarted a playback (#2435): the change aborts the playback and queues its restart, which
// renders the change; the aborted playback reports its end (renderFinished) while its restart is still queued, and K
// (RenderEngine::stopPlayback()) drops that restart. Something must still show the change: stopPlayback() reports the
// stop with renderFinished, after which the viewer renders the current frame (ViewerTab::onEngineStopped()).
TEST_F(RenderThreadsTest, StopPlaybackThatDropsAQueuedRestartReportsTheStop)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    RenderEnginePtr engine = output()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    startRender(1, 100000);
    ASSERT_TRUE( output()->isDoingSequentialRender() );
    RenderFinishedHold hold(engine);

    // a change during the playback: the playback is aborted, and its restart is queued until that abort is processed
    engine->abortRenderingAutoRestart();
    engine->renderFrameRange( false, false, 200001, 300000, 1, std::vector<ViewIdx>( 1, ViewIdx(0) ), eRenderDirectionForward );
    ASSERT_TRUE( engine->isSequentialRenderBeingAborted() );
    // the aborted render reports its end; its restart does not start before that report returns
    ASSERT_TRUE( hold.waitUntilHeld(30000) ) << "the aborted render did not end";

    // K: the queued restart is dropped
    engine->stopPlayback();
    hold.release();
    ASSERT_TRUE( waitForRenderEnd(30000) );
    QElapsedTimer timer;
    timer.start();
    while ( (hold.calls() < 2) && (timer.elapsed() < 5000) ) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    EXPECT_FALSE( engine->isPlaybackAutoRestartEnabled() );
    EXPECT_GE( hold.calls(), 2 ) << "stopPlayback() dropped the queued restart without reporting the stop: "
                                    "a viewer would keep showing the frame from before the change";
}

// K during a playback (#2435): the playback reports its end (renderFinished) while its scheduler thread is still
// ending it, and the viewer then renders the current frame at once (ViewerTab::onEngineStopped()). A current-frame
// render is aborted while its tree root does a sequential render, but not while that sequential render is being
// aborted: else the render showed nothing, and the viewer kept the frame from before a change made just before K.
TEST_F(RenderThreadsTest, CurrentFrameRenderDuringAnAbortedSequentialRenderIsNotAborted)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    RenderEnginePtr engine = output()->getRenderEngine();
    ASSERT_TRUE( bool(engine) );
    // whether a current-frame render of the source, with the output node as its tree root, is aborted now
    const auto currentFrameRenderAborted = [this]() {
        // the render args keep a weak reference to it
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true /*canAbort*/, 0);
        ParallelRenderArgsSetter renderArgs( 1., ViewIdx(0),
                                             true, // isRenderUserInteraction
                                             false, // isSequential
                                             abortInfo,
                                             _output, // tree root
                                             0, // texture index
                                             _output->getApp()->getTimeLine().get(),
                                             NodePtr(), // rotoPaint node
                                             false, // isAnalysis
                                             false, // isDraft
                                             RenderStatsPtr() );

        return _source->getEffectInstance()->aborted();
    };
    EXPECT_FALSE( currentFrameRenderAborted() ) << "no sequential render";
    startRender(1, 100000);
    ASSERT_TRUE( output()->isDoingSequentialRender() );
    EXPECT_TRUE( currentFrameRenderAborted() ) << "during the sequential render";

    RenderFinishedHold hold(engine);
    // K
    engine->stopPlayback();
    ASSERT_TRUE( hold.waitUntilHeld(30000) ) << "the aborted render did not end";
    ASSERT_TRUE( output()->isDoingSequentialRender() ) << "the scheduler thread is held before it ends the render";
    EXPECT_FALSE( currentFrameRenderAborted() ) << "the current-frame render was aborted for the sequential render being "
                                                   "aborted";
    hold.release();
    ASSERT_TRUE( waitForRenderEnd(30000) );
}

// A render engine destroyed while it renders, with no quitEngine() first (#2754): its scheduler stops its thread and its
// render threads in its own destructor (DefaultScheduler), not in ~OutputSchedulerThread() and
// ~GenericSchedulerThread(), where the threads still running would call the virtual functions of an object that is no
// longer a DefaultScheduler (a pure virtual call, or a use of destroyed members, which ThreadSanitizer reports). Each
// engine is destroyed once a frame has rendered, so that its threads run.
TEST_F(RenderThreadsTest, EngineDestroyedWhileRendering)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( _output && output() );
    OutputEffectInstancePtr effect = std::dynamic_pointer_cast<OutputEffectInstance>( _output->getEffectInstance() );
    ASSERT_TRUE( bool(effect) );
    for (int i = 0; i < 5; ++i) {
        std::unique_ptr<RenderEngine> engine( new RenderEngine(effect) );
        // emitted by the render threads: the threads run when it is
        std::shared_ptr<std::atomic<int> > rendered = std::make_shared<std::atomic<int> >(0);
        QObject::connect( engine.get(), &RenderEngine::frameRendered, [rendered](int, double) {
            ++*rendered;
        } );
        engine->renderFrameRange( false /*isBlocking*/, false /*enableRenderStats*/, 1 + i * 100000, (i + 1) * 100000,
                                  1 /*frameStep*/, std::vector<ViewIdx>( 1, ViewIdx(0) ), eRenderDirectionForward );
        QElapsedTimer timer;
        timer.start();
        while ( (*rendered == 0) && (timer.elapsed() < 30000) ) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        ASSERT_LT( 0, rendered->load() ) << "no frame rendered (iteration " << i << ")";
        engine.reset(); // also disconnects frameRendered
    }
    ASSERT_TRUE( waitForRenderEnd(30000) ) << "the destroyed engines left the output node rendering";
}
