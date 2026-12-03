/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// Timer, the frame pacing of a playback (#2316): a playback that goes on after a restart keeps the pace of the frames
// displayed, but after a long stop (more than two frame durations), its next frames are not let through at once to
// catch up the time of the stop.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <QElapsedTimer>
#include <QObject>
#include <QThread>

#include "Engine/Timer.h"

NATRON_NAMESPACE_USING

namespace {
// the time that waitUntilNextFrameIsDue() waits, in ms
qint64
waitForFrame(Timer& timer)
{
    QElapsedTimer t;

    t.start();
    timer.waitUntilNextFrameIsDue();

    return t.elapsed();
}
} // anonymous namespace

// After a restart that comes soon (here at once), continuePlayback() lets no frame through at once: the next one waits
// for its time. (Whether it keeps the pace or times again can't be told apart here without an upper bound on a wait,
// which a loaded machine breaks.)
TEST(Timer, ContinuePlaybackAfterARestartWaitsForTheNextFrame)
{
    Timer timer;

    timer.setDesiredFrameRate(10.); // 100 ms a frame
    timer.startPlayback();
    waitForFrame(timer);
    timer.playState = ePlayStatePause; // as OutputSchedulerThread::stopRender() for the restart
    timer.continuePlayback();
    EXPECT_GE(waitForFrame(timer), 60) << "a frame went through at once after a restart";
}

// After a stop of more than two frame durations, the next frames each wait a frame duration again, as after
// startPlayback(); without that, the time of the stop counted as late frames, which went through at once
TEST(Timer, ContinuePlaybackAfterALongStopWaitsForEachFrame)
{
    Timer timer;

    timer.setDesiredFrameRate(10.); // 100 ms a frame
    timer.startPlayback();
    waitForFrame(timer);
    waitForFrame(timer);
    timer.playState = ePlayStatePause;
    QThread::msleep(600); // six frame durations
    timer.continuePlayback();
    // after the re-timing, each frame waits a frame duration (the first one too, as after startPlayback())
    EXPECT_GE(waitForFrame(timer), 60) << "the first frame after a long stop went through at once";
    EXPECT_GE(waitForFrame(timer), 60) << "the second frame after a long stop went through at once";
    EXPECT_GE(waitForFrame(timer), 60) << "the third frame after a long stop went through at once";
}

// A frame that an abort keeps from being displayed (cancelLastFrame()) does not count in the frame rate shown in the
// viewer, also when its wait was the one that closed a frame-rate period (every 1.5 s): then the next period would
// start with the frames of the closed one, and show about twice the frame rate. A loaded machine only lowers the frame
// rate, so the upper bound is safe.
TEST(Timer, CancelledFrameDoesNotInflateTheFrameRate)
{
    Timer timer;
    int nPeriods = 0;
    double frameRate = 0.;

    QObject::connect( &timer, &Timer::fpsChanged, [&nPeriods, &frameRate](double actualFps, double) {
        ++nPeriods;
        frameRate = actualFps;
    } );
    timer.setDesiredFrameRate(20.); // 50 ms a frame
    timer.startPlayback();
    for (int i = 0; (i < 200) && (nPeriods == 0); ++i) {
        waitForFrame(timer);
    }
    ASSERT_EQ(nPeriods, 1) << "no frame-rate period closed in 10 s";
    timer.cancelLastFrame(); // the frame whose wait closed the period is not displayed
    for (int i = 0; (i < 200) && (nPeriods == 1); ++i) {
        waitForFrame(timer);
    }
    ASSERT_EQ(nPeriods, 2) << "no second frame-rate period closed in 10 s";
    EXPECT_LT(frameRate, 25.) << "the frame rate after a cancelled frame is " << frameRate << ", for 20 frames a second";
}
