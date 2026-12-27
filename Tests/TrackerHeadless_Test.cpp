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

// The Tracker node without a viewer, as in NatronRenderer or a Python script (#1256):
// - its buttons (e.g. Compute, Track Next) did nothing: TrackerNode::knobChanged() returned at once
//   without a viewer;
// - the transform solve ended in a slot of a QFutureWatcher, which no event loop called in background mode:
//   the solved parameters were never set.
// The Tracker node needs openfx-misc (its internal Transform and CornerPin nodes, and CheckerBoard for the
// image to track): without it, the tests are skipped.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <iostream>
#include <list>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility> // pair
#include <vector>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Format.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OverlaySupport.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/RectD.h"
#include "Engine/TimeLine.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"
#include "Engine/ViewerInstance.h"

#include "TestUtils.h"

#define PLUGINID_OFX_CHECKERBOARD "net.sf.openfx.CheckerBoardPlugin"

// From Engine/TrackerContextPrivate.h and Engine/TrackerNodeInteract.h, which need headers that the tests
// don't have (libmv, QtConcurrent)
#define kTrackerUIParamTrackNext "trackNext"
#define kTrackerUIParamTrackFW "trackFW"
#define kTrackerParamAutoGenerateTransform "autoComputeransform"
#define kTrackerParamGenerateTransform "computeTransform"
#define kTrackerParamMotionType "motionType"
#define kTrackerParamTransformType "transformType"
#define kTrackerParamReferenceFrame "referenceFrame"
#define kTrackerParamSmooth "smooth"
#define kTrackerParamSmoothCornerPin "smoothCornerPin"
#define kCornerPinParamFrom1 "from1"
#define kCornerPinParamTo1 "to1"
#define kTransformParamTranslate "translate"
#define kTransformParamRotate "rotate"
#define kTransformParamScale "scale"
#define kTransformParamCenter "center"
const int kMotionTypeNone = 0; // eTrackerMotionTypeNone
const int kMotionTypeMatchMove = 2; // eTrackerMotionTypeMatchMove
const int kTransformTypeTransform = 0; // eTrackerTransformNodeTransform
const int kTransformTypeCornerPin = 1; // eTrackerTransformNodeCornerPin

NATRON_NAMESPACE_USING

namespace {
using NatronTest::createNode;

class TrackerHeadlessTest
    : public ::testing::Test
{
protected:
    NodePtr _tracker;
    TrackerContextPtr _context;
    TrackMarkerPtr _track;

    virtual void SetUp() OVERRIDE
    {
        // the default project: the CheckerBoards of these tests take the project format, which a test run before may
        // have left small (a Read node of a 1x1 file sets it), and the tracks are at (256, 256)
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        if ( !NatronTest::isPluginAvailable(PLUGINID_OFX_TRANSFORM) || !NatronTest::isPluginAvailable(PLUGINID_OFX_CORNERPIN) ) {
            return;
        }
        _tracker = createNode(PLUGINID_NATRON_TRACKER);
        if (!_tracker) {
            return;
        }
        _context = _tracker->getTrackerContext();
        // No automatic solve: the tests ask for it
        KnobBoolPtr autoSolve = knob<KnobBool>(kTrackerParamAutoGenerateTransform);
        if (autoSolve) {
            autoSolve->setValue(false);
        }
        _track = _context->createMarker();
    }

    virtual void TearDown() OVERRIDE
    {
        if (_context) {
            _context->abortTracking_blocking();
        }
        _track.reset();
        _context.reset();
        if (_tracker) {
            _tracker->destroyNode(true, false);
            _tracker.reset();
        }
    }

    // true if the test must return: the plug-ins are missing (skipped), or the tracker was not created (failed)
    bool skipped()
    {
        if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
            return true;
        }
        EXPECT_TRUE( bool(_track) ) << "the Tracker node or its track was not created";

        return !_track;
    }

    template <typename K>
    std::shared_ptr<K> knob(const std::string& name) const
    {
        return std::dynamic_pointer_cast<K>( _tracker->getKnobByName(name) );
    }

    // The Downscale Filtering choice of the Tracker (NULL if the plug-ins don't have it)
    KnobChoicePtr downscaleFilteringKnob() const
    {
        return knob<KnobChoice>("downscaleFiltering");
    }

    // A track moving by (+10, 0) per frame from frame 1 to lastFrame, and a match-move transform solve
    void animateTrack(int lastFrame = 5)
    {
        KnobDoublePtr center = _track->getCenterKnob();

        for (int t = 1; t <= lastFrame; ++t) {
            center->setValueAtTime(t, 100. + 10. * t, ViewSpec::all(), 0);
            center->setValueAtTime(t, 200., ViewSpec::all(), 1);
        }
        knob<KnobChoice>(kTrackerParamMotionType)->setValue( kMotionTypeMatchMove );
        knob<KnobChoice>(kTrackerParamTransformType)->setValue( kTransformTypeTransform );
        knob<KnobInt>(kTrackerParamReferenceFrame)->setValue(1);
    }

    // The translation solved at frame 5 (the track moved by 40 since the reference frame 1)
    double solvedTranslateX() const
    {
        return knob<KnobDouble>(kTransformParamTranslate)->getValueAtTime(5, 0);
    }
};

// Holds the tracking thread before its frames (TrackScheduler::setFrameStartHookForTesting()), from the time it is
// created to the time it is opened or destroyed, so that what the test does in between (a stop, a deleted viewer)
// happens before the next frame on any machine. The thread checks for a stop just after the hook. Each wait is bounded
// by a minute, so that a test that fails can't hang.
class TrackingGate
{
public:
    TrackingGate()
        : _state( std::make_shared<State>() )
    {
        std::shared_ptr<State> state = _state;
        TrackScheduler::setFrameStartHookForTesting([state]() {
            std::unique_lock<std::mutex> lock(state->mutex);
            if ( !state->open && (state->framesLeft == 0) ) {
                ++state->holds;
                state->changed.notify_all();
                state->changed.wait_for( lock, std::chrono::minutes(1), [&state]() {
                    return state->open || (state->framesLeft > 0);
                } );
            }
            if (state->framesLeft > 0) {
                --state->framesLeft;
            }
        });
    }

    TrackingGate(const TrackingGate&) = delete;
    TrackingGate& operator=(const TrackingGate&) = delete;

    ~TrackingGate()
    {
        open();
        TrackScheduler::setFrameStartHookForTesting( std::function<void()>() );
    }

    // true once the thread has been held count times (false after a minute)
    bool waitForHolds(int count)
    {
        std::unique_lock<std::mutex> lock(_state->mutex);

        return _state->changed.wait_for( lock, std::chrono::minutes(1), [this, count]() {
            return _state->holds >= count;
        } );
    }

    // lets one frame through, and holds the thread before the next one
    void step()
    {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->framesLeft = 1;
        _state->changed.notify_all();
    }

    // lets all the frames through
    void open()
    {
        std::lock_guard<std::mutex> lock(_state->mutex);
        _state->open = true;
        _state->changed.notify_all();
    }

private:
    struct State
    {
        std::mutex mutex;
        std::condition_variable changed;
        bool open = false;
        int framesLeft = 0;
        int holds = 0;
    };

    // shared with the hook, which the tracking thread may still run when the gate is destroyed
    std::shared_ptr<State> _state;
};
} // anonymous namespace

// #2930: the internal CornerPin and Transform of a Tracker are created at the majors that Natron pins, also when these
// are deactivated, as openfx-misc's obsolete majors are and as the Preferences can deactivate a plug-in
TEST(TrackerInternalNodes, CreatedWithDeactivatedPlugins)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    // deactivates the plug-ins, and restores them at the end, as the other tests expect them
    struct Deactivated
    {
        std::vector<std::pair<Plugin*, bool> > plugins;
        Deactivated() = default;
        Deactivated(const Deactivated&) = delete;
        Deactivated& operator=(const Deactivated&) = delete;
        ~Deactivated()
        {
            for (const std::pair<Plugin*, bool>& p : plugins) {
                p.first->setActivated(p.second);
            }
        }
    } deactivated;
    const std::pair<const char*, int> internalPlugins[] = {
        { PLUGINID_OFX_CORNERPIN, trackerCornerPinMajorVersion(kTrackerNodeMajorVersion) },
        { PLUGINID_OFX_TRANSFORM, trackerTransformMajorVersion(kTrackerNodeMajorVersion) },
    };
    for (const std::pair<const char*, int>& id : internalPlugins) {
        Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(id.first), id.second, -1, false);
        ASSERT_TRUE(plugin) << id.first;
        deactivated.plugins.push_back( std::make_pair( plugin, plugin->isActivated() ) );
        plugin->setActivated(false);
    }
    NodePtr tracker = createNode(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(tracker) );
    EXPECT_TRUE( bool( tracker->getTrackerContext() ) );
    tracker->destroyNode(true, false);
}

// The transform solve sets the solved parameters before it returns, without an event loop
TEST_F(TrackerHeadlessTest, SolveSetsTheParametersAtOnce)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    ASSERT_TRUE( knob<KnobBool>(kTrackerParamAutoGenerateTransform) && knob<KnobChoice>(kTrackerParamMotionType) &&
                 knob<KnobChoice>(kTrackerParamTransformType) && knob<KnobInt>(kTrackerParamReferenceFrame) &&
                 knob<KnobDouble>(kTransformParamTranslate) );
    animateTrack();
    ASSERT_DOUBLE_EQ( 0., solvedTranslateX() );
    _context->solveTransformParams();
    EXPECT_NEAR(40., solvedTranslateX(), 1e-3) << "the solved translation was not set when the solve returned";
}

// The solve gives one result per keyframe of the track. With Smooth > 1, each solved value is the average of
// the results around its time, the first result included: it was never sampled, and with a single result the
// average asserted (Debug) or was 0 (#1941).
// Smooth 3 averages the result at a time with the one before and the one after it. The translations solved
// from frame 1 to 5 are 0, 10, 20, 30 and 40.
TEST_F(TrackerHeadlessTest, SmoothedTranslationSamplesTheFirstResult)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( knob<KnobInt>(kTrackerParamSmooth) && knob<KnobDouble>(kTransformParamTranslate) );
    const std::vector<std::vector<double> > expected = {
        // 1 result: the unfixed average was 0 too, only Debug builds asserted (SmoothedCornerPinFromASingleResult
        // fails without the fix in Release builds too)
        { 0. },
        { 5., 5. },                 // 2 results
        { 5., 10., 20., 30., 35. }, // N = 5 results
    };
    for (const std::vector<double>& translations : expected) {
        const int nResults = (int)translations.size();
        SCOPED_TRACE( std::to_string(nResults) + " result(s)" );
        _track->getCenterKnob()->removeAnimation(ViewSpec::all(), 0);
        _track->getCenterKnob()->removeAnimation(ViewSpec::all(), 1);
        animateTrack(nResults);
        knob<KnobInt>(kTrackerParamSmooth)->setValue(3, ViewSpec::all(), 0);
        _context->solveTransformParams();
        KnobDoublePtr translate = knob<KnobDouble>(kTransformParamTranslate);
        EXPECT_EQ( nResults, translate->getKeyFramesCount(ViewSpec::all(), 0) );
        for (int t = 1; t <= nResults; ++t) {
            EXPECT_NEAR(translations[t - 1], translate->getValueAtTime(t, 0), 1e-3) << "frame " << t;
        }
    }
}

// A CornerPin smoothed from a single result: the "to" points are the "from" points (the track doesn't move), not
// (0, 0) (#1941)
TEST_F(TrackerHeadlessTest, SmoothedCornerPinFromASingleResult)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( knob<KnobInt>(kTrackerParamSmoothCornerPin) && knob<KnobDouble>(kCornerPinParamFrom1) &&
                 knob<KnobDouble>(kCornerPinParamTo1) );
    animateTrack(1);
    knob<KnobChoice>(kTrackerParamTransformType)->setValue( kTransformTypeCornerPin );
    KnobDoublePtr from1 = knob<KnobDouble>(kCornerPinParamFrom1);
    from1->setValue(30., ViewSpec::all(), 0);
    from1->setValue(70., ViewSpec::all(), 1);
    knob<KnobInt>(kTrackerParamSmoothCornerPin)->setValue(3);
    _context->solveTransformParams();
    KnobDoublePtr to1 = knob<KnobDouble>(kCornerPinParamTo1);
    EXPECT_NEAR(30., to1->getValueAtTime(1, 0), 1e-3);
    EXPECT_NEAR(70., to1->getValueAtTime(1, 1), 1e-3);
}

// The Compute button solves the transform without a viewer
TEST_F(TrackerHeadlessTest, ComputeButtonWithoutViewer)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    ASSERT_TRUE( knob<KnobBool>(kTrackerParamAutoGenerateTransform) && knob<KnobChoice>(kTrackerParamMotionType) &&
                 knob<KnobChoice>(kTrackerParamTransformType) && knob<KnobInt>(kTrackerParamReferenceFrame) &&
                 knob<KnobDouble>(kTransformParamTranslate) );
    animateTrack();
    ASSERT_DOUBLE_EQ( 0., solvedTranslateX() );
    KnobButtonPtr compute = knob<KnobButton>(kTrackerParamGenerateTransform);
    ASSERT_TRUE( bool(compute) );
    compute->trigger(); // as ButtonParam.trigger() in Python
    EXPECT_NEAR(40., solvedTranslateX(), 1e-3) << "the Compute button did nothing without a viewer";
}

// Tracks the track on a CheckerBoard from frame 1 to 2 with the Track Next button, and waits for the end
// of the tracking (and for the solve that follows it, which runs on the main thread)
static void
trackNextOnCheckerBoard(const NodePtr& tracker,
                        const TrackerContextPtr& context,
                        const TrackMarkerPtr& track,
                        const KnobButtonPtr& trackNext)
{
    NodePtr checkerBoard = createNode(PLUGINID_OFX_CHECKERBOARD);
    ASSERT_TRUE( bool(checkerBoard) );
    ASSERT_TRUE( tracker->connectInput(checkerBoard, 0) );

    // a corner of the checkerboard (64x64 boxes)
    KnobDoublePtr center = track->getCenterKnob();
    center->setValueAtTime(1, 256., ViewSpec::all(), 0);
    center->setValueAtTime(1, 256., ViewSpec::all(), 1);
    context->addTrackToSelection(track, TrackerContext::eTrackSelectionInternal);
    tracker->getApp()->getTimeLine()->seekFrame(1, false, 0, eTimelineChangeReasonOtherSeek);

    ASSERT_TRUE( bool(trackNext) );
    trackNext->trigger(); // as ButtonParam.trigger() in Python
    // the tracking sets a user keyframe at its start frame before its thread starts
    std::set<int> userKeys;
    track->getUserKeyframes(&userKeys);
    ASSERT_EQ( 1u, userKeys.count(1) ) << "the Track Next button did nothing without a viewer";

    // the tracking runs in its own thread
    QElapsedTimer timer;
    timer.start();
    while ( ( (center->getKeyFramesCount(ViewSpec::all(), 0) < 2) || context->isCurrentlyTracking() ) && (timer.elapsed() < 10000) ) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    // the solve queued at the end of the tracking
    QCoreApplication::processEvents();
    double time = 0.;
    EXPECT_EQ( 2, center->getKeyFramesCount(ViewSpec::all(), 0) ) << "the Track Next button did not track without a viewer";
    EXPECT_TRUE( center->getKeyFrameTime(ViewSpec::all(), 1, 0, &time) && (time == 2.) );

    context->abortTracking_blocking();
    checkerBoard->destroyNode(true, false);
}

// The Track Next button tracks the selected tracks without a viewer, from the timeline's current frame
TEST_F(TrackerHeadlessTest, TrackNextButtonWithoutViewer)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    ASSERT_NO_FATAL_FAILURE( trackNextOnCheckerBoard( _tracker, _context, _track, knob<KnobButton>(kTrackerUIParamTrackNext) ) );
}

// The transform is solved after a tracking (the motion type is not None), without a viewer
TEST_F(TrackerHeadlessTest, SolveAfterTrackingWithoutViewer)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    KnobChoicePtr motionType = knob<KnobChoice>(kTrackerParamMotionType);
    ASSERT_TRUE( bool(motionType) );
    motionType->setValue(kMotionTypeMatchMove);
    knob<KnobInt>(kTrackerParamReferenceFrame)->setValue(1);
    KnobDoublePtr transformCenter = knob<KnobDouble>(kTransformParamCenter);
    ASSERT_TRUE( bool(transformCenter) );
    ASSERT_NO_FATAL_FAILURE( trackNextOnCheckerBoard( _tracker, _context, _track, knob<KnobButton>(kTrackerUIParamTrackNext) ) );
    // the solve sets the center of the transform to the center of the tracks at the reference frame
    EXPECT_NEAR( 256., transformCenter->getValue(0), 1e-6 ) << "the transform was not solved after the tracking";
    EXPECT_NEAR( 256., transformCenter->getValue(1), 1e-6 ) << "the transform was not solved after the tracking";
    // and the solve ended: it enables the solver parameters again
    EXPECT_TRUE( motionType->isEnabled(0) ) << "the solve after the tracking did not end";
}

namespace {
// The motion of the synthetic sequence of TracksAKnownMotion: a Transform centered on the image, which moves it by
// (3, -2) pixels, rotates it by 1 degree and scales it by 1% per frame from frame 1, where it is the identity.
const int kKnownMotionFirstFrame = 1;
const int kKnownMotionLastFrame = 6;
const int kKnownMotionFrameCount = kKnownMotionLastFrame - kKnownMotionFirstFrame + 1;
// The CornerPin points are the corners of the image, far from the tracks: the tracking errors grow there
const double kCornerPinTolerance = 2.;

struct KnownMotion
{
    double tx, ty, rotateDegrees, scale;
};

KnownMotion
knownMotion(int frame)
{
    const int t = frame - kKnownMotionFirstFrame;

    return KnownMotion{ 3. * t, -2. * t, 1. * t, 1. + 0.01 * t };
}

struct Point2D
{
    double x, y;
};

// Where the known motion around center takes the point p of the first frame
Point2D
knownMotionPoint(int frame,
                 const Point2D& center,
                 const Point2D& p)
{
    const KnownMotion m = knownMotion(frame);
    const double a = m.rotateDegrees * std::atan(1.) / 45.;
    const double dx = m.scale * (p.x - center.x);
    const double dy = m.scale * (p.y - center.y);

    return Point2D{ center.x + m.tx + std::cos(a) * dx - std::sin(a) * dy,
                    center.y + m.ty + std::sin(a) * dx + std::cos(a) * dy };
}

// Records a value with all its digits in the test's XML output (--gtest_output=xml), to compare two builds exactly
void
recordValue(const std::string& key,
            double value)
{
    char buf[64];

    std::snprintf(buf, sizeof(buf), "%.17g", value);
    ::testing::Test::RecordProperty(key, buf);
}

// The four points followed by the known-motion tests
typedef std::array<Point2D, 4> KnownMotionCorners;

// The input of the known-motion tests: a CheckerBoard moved by the known motion through a Transform, connected to the
// tracker. Sets motionCenter to the center of the motion (the center of the image) and corners to four corners of
// boxes of the CheckerBoard around it, at the first frame.
void
setUpKnownMotion(const NodePtr& tracker,
                 NatronTest::NodeScope& nodes,
                 Point2D* motionCenter,
                 KnownMotionCorners* corners)
{
    NodePtr checkerBoard = nodes.create(PLUGINID_OFX_CHECKERBOARD);
    ASSERT_TRUE( bool(checkerBoard) );
    NodePtr transform = nodes.create(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE( bool(transform) );
    ASSERT_TRUE( transform->connectInput(checkerBoard, 0) );
    ASSERT_TRUE( tracker->connectInput(transform, 0) );
    KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName(kTransformParamTranslate) );
    KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName(kTransformParamRotate) );
    KnobDoublePtr scale = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName(kTransformParamScale) );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName(kTransformParamCenter) );
    ASSERT_TRUE(translate && rotate && scale && center);
    // the CheckerBoard covers the project format, and its 64x64 boxes start from its center
    Format format;
    tracker->getApp()->getProject()->getProjectDefaultFormat(&format);
    *motionCenter = Point2D{ (format.x1 + format.x2) / 2., (format.y1 + format.y2) / 2. };
    center->setValue(motionCenter->x, ViewSpec::all(), 0);
    center->setValue(motionCenter->y, ViewSpec::all(), 1);
    for (int f = kKnownMotionFirstFrame; f <= kKnownMotionLastFrame; ++f) {
        const KnownMotion m = knownMotion(f);
        translate->setValueAtTime(f, m.tx, ViewSpec::all(), 0);
        translate->setValueAtTime(f, m.ty, ViewSpec::all(), 1);
        rotate->setValueAtTime(f, m.rotateDegrees, ViewSpec::all(), 0);
        scale->setValueAtTime(f, m.scale, ViewSpec::all(), 0);
        scale->setValueAtTime(f, m.scale, ViewSpec::all(), 1);
    }
    *corners = KnownMotionCorners{ {
        { motionCenter->x - 192., motionCenter->y - 128. }, { motionCenter->x + 192., motionCenter->y - 128. },
        { motionCenter->x + 192., motionCenter->y + 128. }, { motionCenter->x - 192., motionCenter->y + 128. }
    } };
}

// Creates four tracks with the given motion model (an index in TrackerContext::getMotionModelsAndHelps()), whose
// centers are the four points of centers at the given frame
void
createKnownMotionTracks(const TrackerContextPtr& context,
                        int model,
                        int frame,
                        const KnownMotionCorners& centers,
                        std::list<TrackMarkerPtr>* tracks)
{
    for (std::size_t i = 0; i < centers.size(); ++i) {
        TrackMarkerPtr track = context->createMarker();
        ASSERT_TRUE( bool(track) );
        KnobChoicePtr motionModel = std::dynamic_pointer_cast<KnobChoice>( track->getKnobByName(kTrackerParamMotionModel) );
        ASSERT_TRUE( bool(motionModel) );
        motionModel->setValue(model);
        track->getCenterKnob()->setValueAtTime(frame, centers[i].x, ViewSpec::all(), 0);
        track->getCenterKnob()->setValueAtTime(frame, centers[i].y, ViewSpec::all(), 1);
        tracks->push_back(track);
    }
}

// Tracks the tracks from frame start to frame end (excluded) by frameStep, and waits for the end of the tracking
void
trackKnownMotion(const NodePtr& tracker,
                 const TrackerContextPtr& context,
                 const std::list<TrackMarkerPtr>& tracks,
                 int start,
                 int end,
                 int frameStep)
{
    tracker->getApp()->getTimeLine()->seekFrame(start, false, 0, eTimelineChangeReasonOtherSeek);
    context->trackMarkers(tracks, start, end, frameStep, 0);
    // the tracking runs in its own thread, which may not have started yet
    KnobDoublePtr lastTrackCenter = tracks.back()->getCenterKnob();
    // (it may also end before every frame is tracked, if a track is lost)
    QElapsedTimer timer;
    timer.start();
    bool started = false;
    while (timer.elapsed() < 60000) {
        const bool tracking = context->isCurrentlyTracking();
        started = started || tracking;
        if ( !tracking && ( started || (lastTrackCenter->getKeyFramesCount(ViewSpec::all(), 0) >= kKnownMotionFrameCount) ) ) {
            break;
        }
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    QCoreApplication::processEvents();
    ASSERT_FALSE( context->isCurrentlyTracking() ) << "the tracking did not end";
}

// Checks that each track of tracks, which follows the corresponding point of corners (moved by the known motion), has
// a keyframe at every frame and follows the known motion from firstFrame to lastFrame, and records its centers with
// keys that start with keyPrefix
void
expectKnownMotionTracks(const std::list<TrackMarkerPtr>& tracks,
                        const Point2D& motionCenter,
                        const KnownMotionCorners& corners,
                        int firstFrame,
                        int lastFrame,
                        const std::string& keyPrefix)
{
    int i = 0;
    for (const TrackMarkerPtr& track : tracks) {
        KnobDoublePtr trackCenter = track->getCenterKnob();
        EXPECT_EQ( kKnownMotionFrameCount, trackCenter->getKeyFramesCount(ViewSpec::all(), 0) );
        for (int f = firstFrame; f <= lastFrame; ++f) {
            const Point2D expected = knownMotionPoint(f, motionCenter, corners[i]);
            const double trackedX = trackCenter->getValueAtTime(f, 0);
            const double trackedY = trackCenter->getValueAtTime(f, 1);
            const std::string key = keyPrefix + "_track" + std::to_string(i) + "_frame" + std::to_string(f);
            recordValue(key + "_x", trackedX);
            recordValue(key + "_y", trackedY);
            EXPECT_NEAR(expected.x, trackedX, 0.25) << key;
            EXPECT_NEAR(expected.y, trackedY, 0.25) << key;
        }
        ++i;
    }
}
} // anonymous namespace

// Tracks four corners of a CheckerBoard moved by a known Transform animation with each motion model, then solves a
// Transform and a CornerPin from the tracks. The tracks and the solved parameters must follow the known motion.
TEST_F(TrackerHeadlessTest, TracksAKnownMotion)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    // only the tracks created below are solved
    _context->removeMarker(_track);
    _track.reset();

    // destroyed at the end of the test, also when an assertion fails
    NatronTest::NodeScope nodes;
    Point2D motionCenter;
    KnownMotionCorners corners;
    ASSERT_NO_FATAL_FAILURE( setUpKnownMotion(_tracker, nodes, &motionCenter, &corners) );
    std::vector<ChoiceOption> models;
    TrackerContext::getMotionModelsAndHelps(true, &models);
    ASSERT_EQ( 6u, models.size() );
    std::list<TrackMarkerPtr> tracks;
    for (std::size_t m = 0; m < models.size(); ++m) {
        SCOPED_TRACE(models[m].id);
        for (TrackMarkerPtr& track : tracks) {
            _context->removeMarker(track);
        }
        tracks.clear();
        ASSERT_NO_FATAL_FAILURE( createKnownMotionTracks(_context, (int)m, kKnownMotionFirstFrame, corners, &tracks) );
        // the last frame is excluded
        ASSERT_NO_FATAL_FAILURE( trackKnownMotion(_tracker, _context, tracks, kKnownMotionFirstFrame, kKnownMotionLastFrame + 1, 1) );

        expectKnownMotionTracks(tracks, motionCenter, corners, kKnownMotionFirstFrame + 1, kKnownMotionLastFrame, "model" + std::to_string(m) );

        // solve a Transform, then a CornerPin, from the tracks
        knob<KnobChoice>(kTrackerParamMotionType)->setValue(kMotionTypeMatchMove);
        knob<KnobInt>(kTrackerParamReferenceFrame)->setValue(kKnownMotionFirstFrame);
        knob<KnobChoice>(kTrackerParamTransformType)->setValue(kTransformTypeTransform);
        _context->solveTransformParams();
        KnobDoublePtr solvedTranslate = knob<KnobDouble>(kTransformParamTranslate);
        KnobDoublePtr solvedRotate = knob<KnobDouble>(kTransformParamRotate);
        KnobDoublePtr solvedScale = knob<KnobDouble>(kTransformParamScale);
        ASSERT_TRUE(solvedTranslate && solvedRotate && solvedScale);
        for (int f = kKnownMotionFirstFrame + 1; f <= kKnownMotionLastFrame; ++f) {
            const KnownMotion expected = knownMotion(f);
            const std::string key = "model" + std::to_string(m) + "_transform_frame" + std::to_string(f);
            recordValue( key + "_tx", solvedTranslate->getValueAtTime(f, 0) );
            recordValue( key + "_ty", solvedTranslate->getValueAtTime(f, 1) );
            recordValue( key + "_rotate", solvedRotate->getValueAtTime(f, 0) );
            recordValue( key + "_scale", solvedScale->getValueAtTime(f, 0) );
            EXPECT_NEAR(expected.tx, solvedTranslate->getValueAtTime(f, 0), 0.25) << key;
            EXPECT_NEAR(expected.ty, solvedTranslate->getValueAtTime(f, 1), 0.25) << key;
            EXPECT_NEAR(expected.rotateDegrees, solvedRotate->getValueAtTime(f, 0), 0.05) << key;
            EXPECT_NEAR(expected.scale, solvedScale->getValueAtTime(f, 0), 0.001) << key;
        }

        knob<KnobChoice>(kTrackerParamTransformType)->setValue(kTransformTypeCornerPin);
        _context->solveTransformParams();
        // the CornerPin takes its "from" points (at the reference frame) where the known motion takes them
        for (int c = 0; c < 4; ++c) {
            KnobDoublePtr from = knob<KnobDouble>( "from" + std::to_string(c + 1) );
            KnobDoublePtr to = knob<KnobDouble>( "to" + std::to_string(c + 1) );
            ASSERT_TRUE(from && to);
            const Point2D fromPoint{ from->getValueAtTime(kKnownMotionFirstFrame, 0), from->getValueAtTime(kKnownMotionFirstFrame, 1) };
            for (int f = kKnownMotionFirstFrame + 1; f <= kKnownMotionLastFrame; ++f) {
                const std::string key = "model" + std::to_string(m) + "_cornerpin_to" + std::to_string(c + 1) + "_frame" + std::to_string(f);
                const Point2D expected = knownMotionPoint(f, motionCenter, fromPoint);
                recordValue( key + "_x", to->getValueAtTime(f, 0) );
                recordValue( key + "_y", to->getValueAtTime(f, 1) );
                EXPECT_NEAR(expected.x, to->getValueAtTime(f, 0), kCornerPinTolerance) << key;
                EXPECT_NEAR(expected.y, to->getValueAtTime(f, 1), kCornerPinTolerance) << key;
            }
        }
    }
    for (TrackMarkerPtr& track : tracks) {
        _context->removeMarker(track);
    }
    _context->abortTracking_blocking();
}

// Tracks the corners of TracksAKnownMotion backwards, from the last frame to the first, with each motion model: the
// tracks are predicted backwards (TrackerContext::trackMarkers() with a negative frame step) and must follow the
// known motion. No test tracked backwards before the libmv update of
// https://github.com/NatronGitHub/Natron/issues/1938.
TEST_F(TrackerHeadlessTest, TracksAKnownMotionBackwards)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    _context->removeMarker(_track);
    _track.reset();

    // destroyed at the end of the test, also when an assertion fails
    NatronTest::NodeScope nodes;
    Point2D motionCenter;
    KnownMotionCorners corners;
    ASSERT_NO_FATAL_FAILURE( setUpKnownMotion(_tracker, nodes, &motionCenter, &corners) );
    // where the corners are at the last frame, where the tracking starts
    KnownMotionCorners lastCorners;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        lastCorners[i] = knownMotionPoint(kKnownMotionLastFrame, motionCenter, corners[i]);
    }
    std::vector<ChoiceOption> models;
    TrackerContext::getMotionModelsAndHelps(true, &models);
    ASSERT_EQ( 6u, models.size() );
    std::list<TrackMarkerPtr> tracks;
    for (std::size_t m = 0; m < models.size(); ++m) {
        SCOPED_TRACE(models[m].id);
        for (TrackMarkerPtr& track : tracks) {
            _context->removeMarker(track);
        }
        tracks.clear();
        ASSERT_NO_FATAL_FAILURE( createKnownMotionTracks(_context, (int)m, kKnownMotionLastFrame, lastCorners, &tracks) );
        // the first frame is tracked, the frame before it is excluded
        ASSERT_NO_FATAL_FAILURE( trackKnownMotion(_tracker, _context, tracks, kKnownMotionLastFrame, kKnownMotionFirstFrame - 1, -1) );

        expectKnownMotionTracks(tracks, motionCenter, corners, kKnownMotionFirstFrame, kKnownMotionLastFrame - 1, "backwards_model" + std::to_string(m) );
    }
    for (TrackMarkerPtr& track : tracks) {
        _context->removeMarker(track);
    }
    _context->abortTracking_blocking();
}

// Filter, Clamp, Black Outside, Downscale Filtering and Extend Edges drive the internal Transform and CornerPin: they
// are shown with a motion type in both modes (Extend Edges in CornerPin mode only if the CornerPin has it, #2917). They
// were hidden in CornerPin mode, where the user could not change them.
TEST_F(TrackerHeadlessTest, FilteringParametersShownInCornerPinMode)
{
    if ( skipped() ) {
        return;
    }
    KnobChoicePtr motionType = knob<KnobChoice>(kTrackerParamMotionType);
    KnobChoicePtr transformType = knob<KnobChoice>(kTrackerParamTransformType);
    ASSERT_TRUE(motionType && transformType);
    std::vector<KnobIPtr> filtering;
    for (const char* name : { "filter", "clamp", "black_outside" }) {
        KnobIPtr k = _tracker->getKnobByName(name);
        EXPECT_TRUE( bool(k) ) << "no " << name << " on the Tracker";
        if (k) {
            filtering.push_back(k);
        }
    }
    // Downscale Filtering (none before Transform 1.1 and CornerPin 2.1)
    KnobChoicePtr downscale = downscaleFilteringKnob();
    if (downscale) {
        filtering.push_back(downscale);
    } else {
        NatronTest::skipPart("the Transform and CornerPin plug-ins have no Downscale Filtering");
    }
    // Extend Edges: in every Transform 2, and in a CornerPin 2 from openfx-misc 2026-12-06 on
    KnobBoolPtr extendEdges = knob<KnobBool>("extendEdges");
    EXPECT_TRUE( bool(extendEdges) ) << "no extendEdges on the Tracker";
    motionType->setValue(kMotionTypeMatchMove);
    for (int type : { kTransformTypeTransform, kTransformTypeCornerPin }) {
        transformType->setValue(type);
        const char* const mode = (type == kTransformTypeTransform ? "Transform" : "CornerPin");
        NodePtr internal = _context->getCurrentlySelectedTransformNode();
        const bool internalHasExtendEdges = internal && internal->getKnobByName("extendEdges");
        if (!internalHasExtendEdges) {
            NatronTest::skipPart(std::string("the internal ") + mode + " has no Extend Edges (needs a later openfx-misc)");
        }
        for (const KnobIPtr& k : filtering) {
            EXPECT_FALSE( k->getIsSecret() ) << k->getName() << " hidden in " << mode << " mode";
        }
        if (extendEdges) {
            EXPECT_EQ( !internalHasExtendEdges, extendEdges->getIsSecret() ) << "extendEdges in " << mode << " mode";
        }
    }
    motionType->setValue(kMotionTypeNone);
    for (const KnobIPtr& k : filtering) {
        EXPECT_TRUE( k->getIsSecret() ) << k->getName() << " shown without a motion type";
    }
    if (extendEdges) {
        EXPECT_TRUE( extendEdges->getIsSecret() ) << "extendEdges shown without a motion type";
    }
}

// Export creates a Transform or CornerPin node with the filtering parameters of the Tracker: it rendered with the
// plug-in defaults (e.g. Downscale Filtering Exact while the Tracker had it Supersampling). The exported node's Extend
// Edges (#2917) is enabled, as the plug-in sets it when Black Outside is unchecked.
TEST_F(TrackerHeadlessTest, ExportCopiesTheFilteringParameters)
{
    if ( skipped() ) {
        return;
    }
    ProjectPtr project = _tracker->getApp()->getProject();
    animateTrack();
    _context->solveTransformParams();
    KnobChoicePtr filter = knob<KnobChoice>("filter");
    KnobBoolPtr clamp = knob<KnobBool>("clamp");
    KnobBoolPtr blackOutside = knob<KnobBool>("black_outside");
    KnobChoicePtr downscale = downscaleFilteringKnob(); // Transform 1.1 and CornerPin 2.1
    if (!downscale) {
        NatronTest::skipPart("the Transform and CornerPin plug-ins have no Downscale Filtering");
    }
    KnobBoolPtr extendEdges = knob<KnobBool>("extendEdges");
    ASSERT_TRUE(filter && clamp && blackOutside && extendEdges);
    ASSERT_TRUE( blackOutside->getValue() ) << "Black Outside is not on by default";
    filter->setValue(0); // Impulse
    clamp->setValue( !clamp->getValue() );
    blackOutside->setValue(false);
    extendEdges->setValue(true);
    if (downscale) {
        // not the default (Exact), by ID: the plug-in may reorder its options
        ASSERT_TRUE( downscale->hasOption_mt_safe("feline") );
        downscale->setValueFromID("feline", 0);
    }
    for (int type : { kTransformTypeTransform, kTransformTypeCornerPin }) {
        SCOPED_TRACE(type == kTransformTypeTransform ? "Transform" : "CornerPin");
        knob<KnobChoice>(kTrackerParamTransformType)->setValue(type);
        const NodesList before = project->getNodes();
        _context->exportTrackDataFromExportOptions();
        NodePtr exported;
        for (const NodePtr& n : project->getNodes()) {
            if ( std::find(before.begin(), before.end(), n) == before.end() ) {
                exported = n;
            }
        }
        ASSERT_TRUE( bool(exported) ) << "no node exported";
        NatronTest::NodeScope destroyExported;
        destroyExported.add(exported);
        KnobChoicePtr exportedFilter = std::dynamic_pointer_cast<KnobChoice>( exported->getKnobByName("filter") );
        KnobBoolPtr exportedClamp = std::dynamic_pointer_cast<KnobBool>( exported->getKnobByName("clamp") );
        KnobBoolPtr exportedBlackOutside = std::dynamic_pointer_cast<KnobBool>( exported->getKnobByName("black_outside") );
        ASSERT_TRUE(exportedFilter && exportedClamp && exportedBlackOutside);
        EXPECT_EQ( filter->getValue(), exportedFilter->getValue() ) << "filter";
        EXPECT_EQ( clamp->getValue(), exportedClamp->getValue() ) << "clamp";
        EXPECT_EQ( blackOutside->getValue(), exportedBlackOutside->getValue() ) << "black_outside";
        KnobBoolPtr exportedExtendEdges = std::dynamic_pointer_cast<KnobBool>( exported->getKnobByName("extendEdges") );
        if ( (type == kTransformTypeCornerPin) && !exportedExtendEdges ) {
            NatronTest::skipPart("CornerPin 2 has no Extend Edges (needs a later openfx-misc)");
        } else {
            ASSERT_TRUE( bool(exportedExtendEdges) ) << "the exported node has no extendEdges";
            EXPECT_TRUE( exportedExtendEdges->getValue() ) << "extendEdges";
            EXPECT_TRUE( exportedExtendEdges->isEnabled(0) ) << "extendEdges disabled with Black Outside unchecked";
        }
        if (downscale) {
            KnobChoicePtr exportedDownscale = std::dynamic_pointer_cast<KnobChoice>( exported->getKnobByName( downscale->getName() ) );
            ASSERT_TRUE( bool(exportedDownscale) );
            // the option at the index, which the plug-in renders
            EXPECT_EQ( "feline", exportedDownscale->getEntry( exportedDownscale->getValue() ).id ) << downscale->getName();
        }
    }
}

// Tracker.isTracking() in Python is True from startTracking(), also before the tracking thread starts (when
// TrackerContext::isCurrentlyTracking() is still false), until the tracking ends: a script can wait for the end of a
// tracking (#1256)
TEST_F(TrackerHeadlessTest, PythonIsTrackingUntilTheEnd)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    NatronTest::NodeScope nodes;
    NodePtr checkerBoard = nodes.create(PLUGINID_OFX_CHECKERBOARD);
    ASSERT_TRUE( bool(checkerBoard) );
    ASSERT_TRUE( _tracker->connectInput(checkerBoard, 0) );
    // a corner of the checkerboard (64x64 boxes)
    KnobDoublePtr center = _track->getCenterKnob();
    center->setValueAtTime(1, 256., ViewSpec::all(), 0);
    center->setValueAtTime(1, 256., ViewSpec::all(), 1);

    const std::string script =
        "import time\n"
        "tracker = " + _tracker->getApp()->getAppIDString() + ".getNode('" + _tracker->getFullyQualifiedName() + "').getTrackerContext()\n"
        "tracker.startTracking(tracker.getAllTracks(), 1, 4, True)\n"
        "started = tracker.isTracking()\n"
        "deadline = time.time() + 60\n"
        "while tracker.isTracking() and time.time() < deadline:\n"
        "    time.sleep(0.01)\n"
        "ended = not tracker.isTracking()\n"
        "del tracker\n"
        "assert started, 'isTracking() is False right after startTracking()'\n"
        "assert ended, 'the tracking did not end'\n"
        "del started, ended, deadline\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    // frames 2 and 3 tracked (the end frame is not), plus the keyframe at frame 1
    EXPECT_EQ( 3, center->getKeyFramesCount(ViewSpec::all(), 0) ) << "isTracking() was False before the end of the tracking";
    EXPECT_FALSE( _context->isTrackingQueuedOrActive() );
    // the events posted by the tracking
    QCoreApplication::processEvents();
}

// Tracker.stopTracking() called right after Tracker.startTracking(), before the tracking thread has taken the task,
// stops the tracking: no frame is tracked. It did nothing when the thread was idle after a previous tracking, and the
// tracking ran to its end (#2239). The first tracking (frame 2) leaves the thread idle. A gate holds the thread before
// its first frame, so that the stop comes before that frame on any machine: the tracking thread ran frames between
// the two calls, and the bound of one frame tracked before the stop failed, on Windows CI and on idle and loaded
// Linux machines (#3127).
TEST_F(TrackerHeadlessTest, PythonStopTrackingRightAfterStart)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    NatronTest::NodeScope nodes;
    NodePtr checkerBoard = nodes.create(PLUGINID_OFX_CHECKERBOARD);
    ASSERT_TRUE( bool(checkerBoard) );
    ASSERT_TRUE( _tracker->connectInput(checkerBoard, 0) );
    // a corner of the checkerboard (64x64 boxes)
    KnobDoublePtr center = _track->getCenterKnob();
    center->setValueAtTime(1, 256., ViewSpec::all(), 0);
    center->setValueAtTime(1, 256., ViewSpec::all(), 1);

    const std::string getTracker =
        "tracker = " + _tracker->getApp()->getAppIDString() + ".getNode('" + _tracker->getFullyQualifiedName() + "').getTrackerContext()\n";
    // waits for the end of the tracking
    const std::string waitForTheEnd =
        "import time\n"
        "deadline = time.time() + 60\n"
        "while tracker.isTracking() and time.time() < deadline:\n"
        "    time.sleep(0.01)\n"
        "ended = not tracker.isTracking()\n"
        "del tracker, deadline\n"
        "assert ended, 'the tracking did not end'\n"
        "del ended\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(getTracker + "tracker.startTracking(tracker.getAllTracks(), 1, 3, True)\n" + waitForTheEnd, &error, &output) ) << error << output;
    // the keyframe at frame 1 and frame 2, tracked
    ASSERT_EQ( 2, center->getKeyFramesCount(ViewSpec::all(), 0) ) << "the first tracking did not track frame 2";
    {
        TrackingGate gate;
        const std::string startAndStop = getTracker +
                                         "tracker.startTracking(tracker.getAllTracks(), 3, 50, True)\n"
                                         "tracker.stopTracking()\n"
                                         "del tracker\n";
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(startAndStop, &error, &output) ) << error << output;
    }
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(getTracker + waitForTheEnd, &error, &output) ) << error << output;
    // the keyframes at frames 1 and 2, and at frame 3, which the second tracking sets before its thread starts; without
    // the stop: 49
    EXPECT_EQ( 3, center->getKeyFramesCount(ViewSpec::all(), 0) ) << "stopTracking() did not stop the tracking";
    EXPECT_FALSE( _context->isTrackingQueuedOrActive() );
    // the events posted by the tracking
    QCoreApplication::processEvents();
}

// The Track Forward button, clicked again right after it started a tracking, stops it before its first frame: it
// started a second tracking while the first one waited for the tracking thread (#2239)
TEST_F(TrackerHeadlessTest, TrackForwardClickedTwiceStops)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    NatronTest::NodeScope nodes;
    NodePtr checkerBoard = nodes.create(PLUGINID_OFX_CHECKERBOARD);
    ASSERT_TRUE( bool(checkerBoard) );
    ASSERT_TRUE( _tracker->connectInput(checkerBoard, 0) );
    KnobDoublePtr center = _track->getCenterKnob();
    center->setValueAtTime(1, 256., ViewSpec::all(), 0);
    center->setValueAtTime(1, 256., ViewSpec::all(), 1);
    _context->addTrackToSelection(_track, TrackerContext::eTrackSelectionInternal);
    _tracker->getApp()->getTimeLine()->seekFrame(1, false, 0, eTimelineChangeReasonOtherSeek);

    KnobButtonPtr trackFw = knob<KnobButton>(kTrackerUIParamTrackFW);
    ASSERT_TRUE( bool(trackFw) );
    {
        // holds the tracking thread before its first frame, so that the second click comes before it on any machine
        TrackingGate gate;
        trackFw->trigger(); // as ButtonParam.trigger() in Python
        ASSERT_TRUE( _context->isTrackingQueuedOrActive() ) << "the Track Forward button did not start a tracking";
        trackFw->trigger();
    }

    QElapsedTimer timer;
    timer.start();
    while ( _context->isTrackingQueuedOrActive() && (timer.elapsed() < 60000) ) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    EXPECT_FALSE( _context->isTrackingQueuedOrActive() ) << "the tracking did not end";
    // the keyframe at frame 1; without the fix: 250
    EXPECT_EQ( 1, center->getKeyFramesCount(ViewSpec::all(), 0) ) << "the second click did not stop the tracking";
    // a tracking stopped before its first frame doesn't move the timeline (it moved to the frame before the start)
    EXPECT_EQ( 1, _tracker->getApp()->getTimeLine()->currentFrame() );
    QCoreApplication::processEvents();
}

namespace {
// The viewport of a Viewer tab, as the Tracker's overlay sees it: only its viewer is used
class ViewerViewport
    : public OverlaySupport
{
public:
    explicit ViewerViewport(ViewerInstance* viewer)
        : _viewer(viewer)
    {
    }

    virtual ViewerInstance* getInternalViewerNode() const OVERRIDE FINAL
    {
        return _viewer;
    }

    virtual void swapOpenGLBuffers() OVERRIDE FINAL {}

    virtual void redraw() OVERRIDE FINAL {}

    virtual void getViewportSize(double &width,
                                 double &height) const OVERRIDE FINAL
    {
        width = height = 1000.;
    }

    virtual void getPixelScale(double & xScale,
                               double & yScale) const OVERRIDE FINAL
    {
        xScale = yScale = 1.;
    }

#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE FINAL
    {
        return 1.;
    }

#endif

    virtual void getBackgroundColour(double &r,
                                     double &g,
                                     double &b) const OVERRIDE FINAL
    {
        r = g = b = 0.;
    }

    virtual void saveOpenGLContext() OVERRIDE FINAL {}

    virtual void restoreOpenGLContext() OVERRIDE FINAL {}

    virtual RectD getViewportRect() const OVERRIDE FINAL
    {
        return RectD(0., 0., 1000., 1000.);
    }

    virtual void getCursorPosition(double& x,
                                   double& y) const OVERRIDE FINAL
    {
        x = y = 0.;
    }

    virtual void toWidgetCoordinates(double * /*x*/,
                                     double * /*y*/) const OVERRIDE FINAL {}

    virtual void toCanonicalCoordinates(double * /*x*/,
                                        double * /*y*/) const OVERRIDE FINAL {}

    virtual int getWidgetFontHeight() const OVERRIDE FINAL
    {
        return 10;
    }

    virtual int getStringWidthForCurrentFont(const std::string& /*string*/) const OVERRIDE FINAL
    {
        return 10;
    }

private:
    ViewerInstance* const _viewer;
};

// A CheckerBoard as the input of the tracker, the track on one of its corners, and a headless viewer of the tracker
// (null if it can't be created), which the tracker updates while it tracks
NodePtr
trackFromViewer(const NodePtr& tracker,
                const TrackerContextPtr& context,
                const TrackMarkerPtr& track,
                NatronTest::NodeScope* nodes)
{
    NodePtr checkerBoard = nodes->create(PLUGINID_OFX_CHECKERBOARD);
    if ( !checkerBoard || !tracker->connectInput(checkerBoard, 0) ) {
        ADD_FAILURE() << "no CheckerBoard input";

        return NodePtr();
    }
    // a corner of the checkerboard (64x64 boxes)
    KnobDoublePtr center = track->getCenterKnob();
    center->setValueAtTime(1, 256., ViewSpec::all(), 0);
    center->setValueAtTime(1, 256., ViewSpec::all(), 1);
    NodePtr viewerNode = NatronTest::createHeadlessViewer( tracker->getApp() );
    if ( !viewerNode || !viewerNode->isEffectViewer() || !viewerNode->connectInput(tracker, 0) ) {
        ADD_FAILURE() << "no viewer";

        return NodePtr();
    }
    context->setUpdateViewer(true);

    return viewerNode;
}

// Waits for the end of the tracking, processing the events that it posts
void
waitForTheEndOfTracking(const TrackerContextPtr& context)
{
    QElapsedTimer timer;

    timer.start();
    while ( context->isTrackingQueuedOrActive() && (timer.elapsed() < 60000) ) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    EXPECT_FALSE( context->isTrackingQueuedOrActive() ) << "the tracking did not end";
    // the events posted by the tracking, the viewer updates included
    QCoreApplication::processEvents();
}
} // anonymous namespace

// A viewer deleted during a tracking started from it: the tracking goes on without it. The tracking thread kept a raw
// pointer to the viewer, which it used after each frame and at the end of the tracking, as did the viewer render that
// it queued on the main thread: a crash, or a hang on a freed mutex (#3133). A gate holds the tracking thread, so that
// the viewer is deleted between two frames, after the first one has queued a render of the viewer.
TEST_F(TrackerHeadlessTest, ViewerDeletedWhileTracking)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    NatronTest::NodeScope nodes;
    NodePtr viewerNode = trackFromViewer(_tracker, _context, _track, &nodes);
    ASSERT_TRUE( bool(viewerNode) );
    ViewerInstanceWPtr viewer = std::dynamic_pointer_cast<ViewerInstance>( viewerNode->getEffectInstance() );
    // read by trackMarkers() only: the viewer it points to is deleted below
    ViewerViewport viewport( viewerNode->isEffectViewer() );

    {
        TrackingGate gate;
        _context->trackMarkers(std::list<TrackMarkerPtr>(1, _track), 1, 10, 1, &viewport);
        ASSERT_TRUE( gate.waitForHolds(1) ) << "the tracking did not start";
        // the viewer is told about the partial updates of the tracking, on the main thread
        QCoreApplication::processEvents();
        EXPECT_TRUE( viewerNode->isEffectViewer()->isDoingPartialUpdates() ) << "the viewer doesn't do partial updates";
        // more than NATRON_TRACKER_REPORT_PROGRESS_DELTA_MS (200 ms) since the start: the first frame updates the viewer
        QThread::msleep(250);
        gate.step();
        // the first frame, the start, is the keyframe at frame 1: it is not tracked, but it updates the viewer
        ASSERT_TRUE( gate.waitForHolds(2) ) << "the tracking stopped after its first frame";
        // deleted, as a Viewer node is deleted in the node graph once its undo command is gone
        viewerNode->disconnectInput(0);
        viewerNode->destroyNode(true, false);
        viewerNode.reset();
        EXPECT_TRUE( viewer.expired() ) << "the viewer was not deleted: the test doesn't check what it should";
    }

    waitForTheEndOfTracking(_context);
    // frames 1 to 10: the keyframe at frame 1, and frames 2 to 9 tracked (the end frame is not)
    EXPECT_EQ( 9, _track->getCenterKnob()->getKeyFramesCount(ViewSpec::all(), 0) ) << "the tracking did not go on without the viewer";
}

// The twin of ViewerDeletedWhileTracking, with a viewer that stays: it does partial updates while the tracking runs, and
// full ones again once it has ended. The tracking thread updates the viewer through calls queued on the main thread
// (#3133): a lost call would leave the viewer doing partial updates, and the Gui would no longer refresh it when the
// frame changes.
TEST_F(TrackerHeadlessTest, ViewerKeptWhileTracking)
{
    if ( skipped() || !NatronTest::requirePlugins({ PLUGINID_OFX_CHECKERBOARD }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE(_tracker && _context && _track);
    NatronTest::NodeScope nodes;
    NodePtr viewerNode = trackFromViewer(_tracker, _context, _track, &nodes);
    ASSERT_TRUE( bool(viewerNode) );
    nodes.add(viewerNode);
    ViewerInstance* viewer = viewerNode->isEffectViewer();
    ViewerViewport viewport(viewer);

    {
        TrackingGate gate;
        _context->trackMarkers(std::list<TrackMarkerPtr>(1, _track), 1, 10, 1, &viewport);
        ASSERT_TRUE( gate.waitForHolds(1) ) << "the tracking did not start";
        QCoreApplication::processEvents();
        EXPECT_TRUE( viewer->isDoingPartialUpdates() ) << "the viewer doesn't do partial updates";
        // more than NATRON_TRACKER_REPORT_PROGRESS_DELTA_MS (200 ms) since the start: the first frame renders the viewer
        QThread::msleep(250);
    }

    waitForTheEndOfTracking(_context);
    EXPECT_FALSE( viewer->isDoingPartialUpdates() ) << "the viewer still does partial updates after the tracking";
    EXPECT_EQ( 9, _track->getCenterKnob()->getKeyFramesCount(ViewSpec::all(), 0) ) << "the tracking did not track all its frames";
}
