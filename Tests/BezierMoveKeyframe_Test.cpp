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

// Regression test, found while fixing https://github.com/NatronGitHub/Natron/issues/2720: Bezier::moveKeyframe() (now
// moveKeyframes()), which the Curve Editor uses to move and scale a Roto shape's keyframes, gave the new time a wrong
// orientation of the shape (the side its feather goes to): the old time converted to a bool (clockwise at any time but
// 0) when the orientation at the old time was known, "not clockwise" otherwise. The new time now gets the orientation
// of the old one, or none, which is then computed from the points. Also: an edit at a frame without a keyframe keys
// every point of the shape (AnEditKeysTheWholeShape), and keying a new shape, which has no point yet, emits
// keyframeSet (KeyingANewShapeEmitsKeyframeSet).

// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>

#include "Global/Macros.h"

#include <list>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QObject>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
struct Corner
{
    double x, y;
};

// A finished, not selected polygon with keyframes at 10 and 40, the same points at both
BezierPtr
makeKeyedPolygon(const NodePtr& roto,
                 const std::vector<Corner>& corners)
{
    const RotoContextPtr context = roto->getRotoContext();
    BezierPtr shape = context->makeBezier(corners[0].x, corners[0].y, "Bezier", 0., false);
    if (!shape) {
        return shape;
    }
    for (std::size_t i = 1; i < corners.size(); ++i) {
        shape->addControlPoint(corners[i].x, corners[i].y, 0.);
    }
    shape->setCurveFinished(true);
    context->deselect(RotoItemPtr(shape), RotoItem::eSelectionReasonOther);
    shape->setKeyframe(10.);
    shape->setKeyframe(40.);

    return shape;
}
} // anonymous namespace

// Both orientations, and both cases: the orientation at the old time was computed (10, moved to 20) or not (40, moved
// to 45). Each moved keyframe keeps the orientation of the shape, which has the same points at every keyframe.
TEST(BezierMoveKeyframe, KeepsTheOrientation)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const struct {
        const char* name;
        std::vector<Corner> corners;
    } polygons[] = {
        { "one way", { {10., 10.}, {50., 10.}, {50., 50.}, {10., 50.} } },
        { "the other way", { {10., 10.}, {10., 50.}, {50., 50.}, {50., 10.} } },
    };
    std::vector<bool> orientations;

    for (const auto& p : polygons) {
        SCOPED_TRACE(p.name);
        NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(roto);
        BezierPtr shape = makeKeyedPolygon(roto, p.corners);
        ASSERT_TRUE(shape);
        std::set<double> keyframes;
        shape->getKeyframeTimes(&keyframes);
        ASSERT_TRUE( keyframes.count(10.) && keyframes.count(40.) );

        const bool clockwise = shape->isFeatherPolygonClockwiseOriented(false, 10.); // computed at 10
        orientations.push_back(clockwise);
        shape->moveKeyframes({ { 10., 20. } });
        EXPECT_EQ( clockwise, shape->isFeatherPolygonClockwiseOriented(false, 20.) ) << "computed before the move";
        shape->moveKeyframes({ { 40., 45. } });
        EXPECT_EQ( clockwise, shape->isFeatherPolygonClockwiseOriented(false, 45.) ) << "not computed before the move";
    }
    ASSERT_EQ( 2u, orientations.size() );
    EXPECT_NE( orientations[0], orientations[1] ) << "the polygons do not have opposite orientations";
}

// Bezier::moveKeyframes() moves the keyframes of a drag or of a scale in an order where none lands on another keyframe
// of the list before that one has moved (#2720), whatever the order of the list: a shape with a keyframe on each of
// 150 frames (as a tracked shape has) is moved by one frame, both ways, then scaled by 2 and back, each time from a
// list in the worst order. Each keyframe keeps its points: the first control point is at x = 1000 + its frame before
// the moves. (The order is what is tested: a collision shows with any number of keyframes. The cost, O(n log n), is
// not timed.)
TEST(BezierMoveKeyframe, MovesManyKeyframesInAnyOrder)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    BezierPtr shape = makeKeyedPolygon(roto, { {10., 10.}, {50., 10.}, {50., 50.}, {10., 50.} });
    ASSERT_TRUE(shape);
    const int n = 150;
    BezierCPPtr first = shape->getControlPointAtIndex(0);
    ASSERT_TRUE(first);
    for (int t = 0; t < n; ++t) {
        shape->setKeyframe(t);
        first->setPositionAtTime(false, t, 1000. + t, 10.);
    }
    ASSERT_EQ( n, shape->getKeyframesCount() );

    // map: the move; from: the frame before all the moves of the keyframe now at a frame. The list is in the worst
    // order, where the keyframe at the new time of each one comes after it.
    auto moveAll = [&](double (*map)(double), double (*from)(double), const char* what) {
        SCOPED_TRACE(what);
        std::list<std::pair<double, double> > moves;
        std::set<double> times;
        shape->getKeyframeTimes(&times);
        for (std::set<double>::const_iterator it = times.begin(); it != times.end(); ++it) {
            moves.push_back( std::make_pair( *it, map(*it) ) );
        }
        if ( map(1.) < 1. ) {
            moves.reverse(); // from the last one
        }
        shape->moveKeyframes(moves);
        std::set<double> moved;
        shape->getKeyframeTimes(&moved);
        ASSERT_EQ( (std::size_t)n, moved.size() ) << "a keyframe landed on another one";
        for (std::set<double>::const_iterator it = moved.begin(); it != moved.end(); ++it) {
            double x, y;
            ASSERT_TRUE( first->getPositionAtTime(false, *it, ViewIdx(0), &x, &y) );
            ASSERT_EQ( 1000. + from(*it), x ) << "the keyframe at " << *it << " has the points of another one";
        }
    };
    moveAll([](double t) { return t + 1.; }, [](double t) { return t - 1.; }, "drag by one frame");
    moveAll([](double t) { return t - 1.; }, [](double t) { return t; }, "its undo");
    moveAll([](double t) { return 2. * t; }, [](double t) { return t / 2.; }, "scale by 2 around 0");
    moveAll([](double t) { return t / 2.; }, [](double t) { return t; }, "its undo");
}

// An edit of one point at a frame without a keyframe, with auto-keying on, keys the whole shape there: every control
// point and every feather point gets a keyframe at that frame, at its value there. Bezier::setKeyframe() returned early
// when the first point had a keyframe at that frame, and setPointAtIndex() (Python's setPointAtIndex() and
// setFeatherPointAtIndex()) keys the point it sets before it calls it: an edit of point 0 keyed only that point, and
// the other points, still interpolated between the keyframes around it, moved when those were edited. Tested for a
// control point (at 25) and for a feather point (at 30), both at index 0 and at index 2.
TEST(BezierMoveKeyframe, AnEditKeysTheWholeShape)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const RotoContextPtr context = roto->getRotoContext();
    ASSERT_TRUE(context);
    const bool autoKeying = context->isAutoKeyingEnabled();
    context->setAutoKeyingEnabled(true);
    struct Edit
    {
        bool feather;
        int index;
        double time;
    };
    for (const Edit& e : { Edit{ false, 0, 25. }, Edit{ true, 0, 30. }, Edit{ false, 2, 25. }, Edit{ true, 2, 30. } }) {
        SCOPED_TRACE( std::string(e.feather ? "feather point " : "control point ") + std::to_string(e.index) );
        BezierPtr shape = makeKeyedPolygon(roto, { {10., 10.}, {50., 10.}, {50., 50.}, {10., 50.} });
        ASSERT_TRUE(shape);
        const double x = (e.index == 0) ? 0. : 60., y = (e.index == 0) ? 0. : 60.;
        shape->setPointAtIndex(e.feather, e.index, e.time, x, y, x, y, x, y);
        const int n = shape->getControlPointsCount();
        ASSERT_EQ(4, n);
        for (int i = 0; i < n; ++i) {
            for (const BezierCPPtr& p : { shape->getControlPointAtIndex(i), shape->getFeatherPointAtIndex(i) }) {
                ASSERT_TRUE(p);
                EXPECT_TRUE( p->hasKeyFrameAtTime(false, e.time) ) << "point " << i;
            }
        }
        EXPECT_TRUE( shape->hasKeyframeOnEveryPoint(e.time) );
        double px, py;
        shape->getFeatherPointAtIndex(1)->getPositionAtTime(false, e.time, ViewIdx(0), &px, &py);
        EXPECT_EQ(50., px) << "the other points keep their value";
        EXPECT_EQ(10., py);
        context->removeItem(shape);
    }
    context->setAutoKeyingEnabled(autoKeying);
}

// A new shape is keyed before it has a point (RotoContext::makeBezier()): setKeyframe() still emits keyframeSet, which
// is how the Roto panel learns the keyframes of the shape that it shows in the timeline (test_roto_shape_keyframes.py:
// without it, the keyframe of a new shape was missing there). On a shape whose points are all keyed at a frame, it
// adds no keyframe there and emits nothing; at another frame, it emits once.
TEST(BezierMoveKeyframe, KeyingANewShapeEmitsKeyframeSet)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const RotoContextPtr context = roto->getRotoContext();
    ASSERT_TRUE(context);
    std::vector<double> emitted;
    const auto record = [&emitted](double time) {
        emitted.push_back(time);
    };
    // the context of the connections, destroyed before emitted: a shape that outlives the test (in the project or an
    // undo step) and emits later no longer calls record (F.53)
    QObject guard;

    const BezierPtr empty( new Bezier( context, "Empty", RotoLayerPtr(), false ) );
    ASSERT_EQ(0, empty->getControlPointsCount());
    QObject::connect(empty.get(), &Bezier::keyframeSet, &guard, record);
    empty->setKeyframe(7.);
    EXPECT_EQ(std::vector<double> { 7. }, emitted) << "a shape without points";

    BezierPtr keyed = makeKeyedPolygon(roto, { {10., 10.}, {50., 10.}, {50., 50.}, {10., 50.} });
    ASSERT_TRUE(keyed);
    ASSERT_TRUE( keyed->hasKeyframeOnEveryPoint(10.) );
    emitted.clear();
    QObject::connect(keyed.get(), &Bezier::keyframeSet, &guard, record);
    keyed->setKeyframe(10.);
    EXPECT_TRUE( emitted.empty() ) << "every point already has a keyframe at 10";
    keyed->setKeyframe(25.);
    EXPECT_EQ(std::vector<double> { 25. }, emitted) << "a new keyframe at 25";
    context->removeItem(keyed);
}
