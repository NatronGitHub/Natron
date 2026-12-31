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

// Bezier::reverseFeather() (https://github.com/NatronGitHub/Natron/issues/91): each feather point goes to the other side of
// its control point, tangents included, at each keyframe.

#include <Python.h>

#include "Global/Macros.h"

#include <list>
#include <utility>

#include <gtest/gtest.h>

#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
Point
position(const BezierCPPtr& point,
         bool gui,
         double time)
{
    Point p = { 0., 0. };

    point->getPositionAtTime(gui, time, ViewIdx(0), &p.x, &p.y);

    return p;
}

// The first feather point of shape is at (dx, dy) from the first control point
void
expectOffset(const BezierPtr& shape,
             bool gui,
             double time,
             double dx,
             double dy,
             const char* what)
{
    const Point cp = position(shape->getControlPoints().front(), gui, time);
    const Point fp = position(shape->getFeatherPoints().front(), gui, time);

    EXPECT_NEAR(dx, fp.x - cp.x, 1e-9) << what << ", frame " << time;
    EXPECT_NEAR(dy, fp.y - cp.y, 1e-9) << what << ", frame " << time;
}

// A triangle, with a keyframe at frame 1
BezierPtr
makeTriangle(const RotoContextPtr& context)
{
    const BezierPtr shape = context->makeBezier(10., 10., "Bezier", 1., false);

    if (shape) {
        shape->addControlPoint(50., 10., 1.);
        shape->addControlPoint(50., 50., 1.);
        shape->setCurveFinished(true);
        context->deselect(RotoItemPtr(shape), RotoItem::eSelectionReasonOther);
    }

    return shape;
}
} // anonymous namespace

TEST(BezierReverseFeather, EachKeyframeAndItsInterpolation)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = makeTriangle( roto->getRotoContext() );
    ASSERT_TRUE(shape);
    shape->setKeyframe(11.);
    shape->movePointByIndex(0, 11., 100., 0.);
    shape->moveFeatherByIndex(0, 1., -10., -4.);
    shape->moveFeatherByIndex(0, 11., -30., -4.);
    const BezierCPPtr fp = shape->getFeatherPoints().front();
    const BezierCPPtr cp = shape->getControlPoints().front();
    for (int i = 0; i < 2; ++i) {
        fp->setKeyFrameInterpolation(false, eKeyframeTypeLinear, i);
        cp->setKeyFrameInterpolation(false, eKeyframeTypeLinear, i);
        fp->setKeyFrameInterpolation(true, eKeyframeTypeLinear, i);
        cp->setKeyFrameInterpolation(true, eKeyframeTypeLinear, i);
    }
    const Point before = position(cp, false, 11.);
    expectOffset(shape, false, 6., -20., -4., "before");

    shape->reverseFeather();
    for (int gui = 0; gui < 2; ++gui) {
        expectOffset(shape, gui, 1., 10., 4., "reversed");
        expectOffset(shape, gui, 6., 20., 4., "reversed");
        expectOffset(shape, gui, 11., 30., 4., "reversed");
        std::list<std::pair<double, KeyframeTypeEnum> > keys;
        fp->getKeyFrames(gui, &keys);
        ASSERT_EQ( 2u, keys.size() );
        EXPECT_EQ(eKeyframeTypeLinear, keys.front().second);
        EXPECT_EQ(eKeyframeTypeLinear, keys.back().second);
    }
    EXPECT_DOUBLE_EQ(before.x, position(cp, false, 11.).x) << "the control points don't move";

    // the feather points on their control points stay there
    const Point other = position(shape->getFeatherPoints().back(), false, 1.);
    EXPECT_DOUBLE_EQ(50., other.x);
    EXPECT_DOUBLE_EQ(50., other.y);
}

TEST(BezierReverseFeather, DuringARender)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = makeTriangle( roto->getRotoContext() );
    ASSERT_TRUE(shape);
    shape->moveFeatherByIndex(0, 1., -10., -4.);
    {
        const RenderingFlagSetter rendering(roto);
        shape->reverseFeather();
        expectOffset(shape, true, 1., 10., 4., "during the render, GUI curves");
        expectOffset(shape, false, 1., -10., -4., "during the render, the curves that it reads");
    }
    EXPECT_TRUE( shape->dequeueGuiActions() );
    expectOffset(shape, false, 1., 10., 4., "after the render");
}

TEST(BezierReverseFeather, ShapeWithoutKeyframe)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = makeTriangle( roto->getRotoContext() );
    ASSERT_TRUE(shape);
    shape->moveFeatherByIndex(0, 1., -10., -4.);
    shape->removeAnimation();
    ASSERT_EQ( 0, shape->getKeyframesCount() );
    shape->reverseFeather();
    expectOffset(shape, false, 1., 10., 4., "reversed");
    expectOffset(shape, true, 1., 10., 4., "reversed");
    EXPECT_EQ( 0, shape->getKeyframesCount() );
}

// An interpolation set during a render (Bezier::setKeyFrameInterpolation(), as the Curve Editor does) went to the curves
// that the render reads only, which then got the previous one back from the GUI curves, reversed or not
TEST(BezierReverseFeather, InterpolationSetDuringARender)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = makeTriangle( roto->getRotoContext() );
    ASSERT_TRUE(shape);
    shape->setKeyframe(11.);
    shape->moveFeatherByIndex(0, 1., -10., -4.);
    shape->moveFeatherByIndex(0, 11., -30., -4.);
    {
        const RenderingFlagSetter rendering(roto);
        shape->setKeyFrameInterpolation( eKeyframeTypeLinear, shape->getKeyFrameIndex(1.) );
        shape->setKeyFrameInterpolation( eKeyframeTypeLinear, shape->getKeyFrameIndex(11.) );
        shape->reverseFeather();
    }
    EXPECT_TRUE( shape->dequeueGuiActions() );
    for (int gui = 0; gui < 2; ++gui) {
        for ( const BezierCPPtr& point : { shape->getControlPoints().front(), shape->getFeatherPoints().front() } ) {
            std::list<std::pair<double, KeyframeTypeEnum> > keys;
            point->getKeyFrames(gui, &keys);
            ASSERT_EQ( 2u, keys.size() );
            EXPECT_EQ(eKeyframeTypeLinear, keys.front().second);
            EXPECT_EQ(eKeyframeTypeLinear, keys.back().second);
        }
        expectOffset(shape, gui, 6., 20., 4., "reversed");
    }
}
