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

// Timer, the frame pacing of a playback (#2316): a playback that goes on after a restart keeps the pace of the frames
// displayed, but after a long stop (more than two frame durations), its next frames are not let through at once to
// catch up the time of the stop. The tests run the timer on a test clock (#2432): on a loaded machine a sleep can last
// a frame longer than asked, and the pacing then shortens the next waits, which broke checks of wall-clock waits.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <cmath>

#include <QObject>

#include "Engine/Timer.h"

NATRON_NAMESPACE_USING

namespace {
// A Timer on a test clock: a sleep advances the clock by what was asked, plus oversleep (a loaded machine)
class TestClockTimer
    : public Timer
{
public:
    double now = 1000.; // in seconds
    double oversleep = 0.;

    // the time that waitUntilNextFrameIsDue() waits, in ms
    long waitForFrame()
    {
        const double start = now;

        waitUntilNextFrameIsDue();

        return std::lround( (now - start) * 1000. );
    }

protected:
    void getTime(timeval* tv) const override
    {
        const long long us = std::llround(now * 1e6);

        tv->tv_sec = static_cast<time_t>(us / 1000000);
        tv->tv_usec = static_cast<long>(us % 1000000);
    }

    void sleepFor(double seconds) override
    {
        now += seconds + oversleep;
    }
};
} // anonymous namespace

// A frame that comes late (the sleep lasted longer than asked) makes the next one wait as much less, so that the
// frame rate stays the desired one on average
TEST(Timer, ALateFrameShortensTheNextWait)
{
    TestClockTimer timer;

    timer.setDesiredFrameRate(10.); // 100 ms a frame
    timer.startPlayback();
    timer.oversleep = 0.06;
    EXPECT_EQ(160, timer.waitForFrame());
    timer.oversleep = 0.;
    EXPECT_EQ(40, timer.waitForFrame());
    EXPECT_EQ(100, timer.waitForFrame());
}

// After a restart that comes soon, continuePlayback() keeps the pace: the next frame is due one frame duration after
// the last one displayed, not one frame duration after the restart
TEST(Timer, ContinuePlaybackAfterARestartKeepsThePace)
{
    TestClockTimer timer;

    timer.setDesiredFrameRate(10.); // 100 ms a frame
    timer.startPlayback();
    EXPECT_EQ(100, timer.waitForFrame());
    timer.playState = ePlayStatePause; // as OutputSchedulerThread::stopRender() for the restart
    timer.now += 0.03; // the restart
    timer.continuePlayback();
    EXPECT_EQ(70, timer.waitForFrame()) << "the frame after a restart is not due one frame after the last one";
    EXPECT_EQ(100, timer.waitForFrame());
}

// After a stop of more than two frame durations, the next frames each wait a frame duration again, as after
// startPlayback(); without that, the time of the stop counted as late frames, which went through at once
TEST(Timer, ContinuePlaybackAfterALongStopWaitsForEachFrame)
{
    TestClockTimer timer;

    timer.setDesiredFrameRate(10.); // 100 ms a frame
    timer.startPlayback();
    timer.waitForFrame();
    timer.waitForFrame();
    timer.playState = ePlayStatePause;
    timer.now += 0.6; // six frame durations
    timer.continuePlayback();
    EXPECT_EQ(100, timer.waitForFrame()) << "the first frame after a long stop";
    EXPECT_EQ(100, timer.waitForFrame()) << "the second frame after a long stop";
    EXPECT_EQ(100, timer.waitForFrame()) << "the third frame after a long stop";
}

// A frame that an abort keeps from being displayed (cancelLastFrame()) does not count in the frame rate shown in the
// viewer, also when its wait was the one that closed a frame-rate period (every 1.5 s): then the next period would
// start with the frames of the closed one, and show about twice the frame rate
TEST(Timer, CancelledFrameDoesNotInflateTheFrameRate)
{
    TestClockTimer timer;
    int nPeriods = 0;
    double frameRate = 0.;

    QObject::connect( &timer, &Timer::fpsChanged, [&nPeriods, &frameRate](double actualFps, double) {
        ++nPeriods;
        frameRate = actualFps;
    } );
    timer.setDesiredFrameRate(20.); // 50 ms a frame
    timer.startPlayback();
    for (int i = 0; (i < 200) && (nPeriods == 0); ++i) {
        timer.waitForFrame();
    }
    ASSERT_EQ(nPeriods, 1) << "no frame-rate period closed in 10 s";
    timer.cancelLastFrame(); // the frame whose wait closed the period is not displayed
    for (int i = 0; (i < 200) && (nPeriods == 1); ++i) {
        timer.waitForFrame();
    }
    ASSERT_EQ(nPeriods, 2) << "no second frame-rate period closed in 10 s";
    EXPECT_NEAR(frameRate, 20., 1.) << "the frame rate after a cancelled frame, for 20 frames a second";
}
