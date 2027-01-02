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
// its control point, tangents included, at each keyframe. The command (ReverseFeatherUndoCommand) also negates the Feather
// parameter.

#include <Python.h>

#include "Global/Macros.h"

#include <list>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/Curve.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"
#include "Engine/RotoUndoCommand.h"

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

// The offsets of the first feather point of shape, and of its left and right tangents, from those of the first control
// point, as they are drawn
std::vector<double>
drawnOffsets(const BezierPtr& shape)
{
    double c[6], f[6];
    const BezierCPPtr cp = shape->getControlPoints().front();
    const BezierCPPtr fp = shape->getFeatherPoints().front();

    cp->getPositionAtTime(false, 1., ViewIdx(0), &c[0], &c[1]);
    cp->getLeftBezierPointAtTime(false, 1., ViewIdx(0), &c[2], &c[3]);
    cp->getRightBezierPointAtTime(false, 1., ViewIdx(0), &c[4], &c[5]);
    fp->getPositionAtTime(false, 1., ViewIdx(0), &f[0], &f[1]);
    fp->getLeftBezierPointAtTime(false, 1., ViewIdx(0), &f[2], &f[3]);
    fp->getRightBezierPointAtTime(false, 1., ViewIdx(0), &f[4], &f[5]);
    std::vector<double> offsets;
    for (int i = 0; i < 6; ++i) {
        offsets.push_back(f[i] - c[i]);
    }

    return offsets;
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

// The tangents of the reversed feather point are drawn opposite to where they were. When they are not on a line through
// it, they are broken: the others are drawn moved onto such a line.
TEST(BezierReverseFeather, TangentsAsTheyAreDrawn)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const struct
    {
        const char* name;
        bool centerBroken;
        double c[6], f[6]; // the point, its left tangent, its right tangent
        bool broken; // the feather point, once it is reversed
    } cases[] = {
        { "a plain offset", false, { 0., 0., -10., 0., 10., 0. }, { -20., 20., -30., 20., 0., 20. }, false },
        { "broken control tangents", true, { 0., 0., -10., 0., 0., 10. }, { -20., 20., -30., 20., -10., 20. }, true },
        { "turned, of other lengths", false, { 0., 0., -10., 0., 30., 0. }, { -20., 20., -20., 0., -20., 30. }, true },
        { "feather tangents not on a line", false, { 0., 0., -10., 0., 10., 0. }, { -20., 20., -30., 24., -10., 24. }, false },
    };
    for (const auto& k : cases) {
        SCOPED_TRACE(k.name);
        const BezierPtr shape = makeTriangle( roto->getRotoContext() );
        ASSERT_TRUE(shape);
        shape->setPointAtIndex(false, 0, 1., k.c[0], k.c[1], k.c[2], k.c[3], k.c[4], k.c[5]);
        shape->setPointAtIndex(true, 0, 1., k.f[0], k.f[1], k.f[2], k.f[3], k.f[4], k.f[5]);
        shape->setPointBroken(false, 0, k.centerBroken);
        shape->setPointBroken(true, 0, false);
        const std::vector<double> before = drawnOffsets(shape);

        BezierShapeStates states;
        states.record(shape);
        shape->reverseFeather();
        const std::vector<double> reversed = drawnOffsets(shape);
        for (int i = 0; i < 6; ++i) {
            EXPECT_NEAR(-before[i], reversed[i], 1e-9) << "coordinate " << i;
        }
        EXPECT_EQ( k.broken, shape->isPointBroken(true, 0) );
        states.restore();
        EXPECT_EQ( before, drawnOffsets(shape) );
        EXPECT_FALSE( shape->isPointBroken(true, 0) );
    }
}

// The control point has a keyframe that its feather point does not have: the feather point gets it, to stay opposite to
// the control point there. The undo removes it.
TEST(BezierReverseFeather, KeyframeOfTheControlPointOnly)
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
    const BezierCPPtr cp = shape->getControlPoints().front();
    const BezierCPPtr fp = shape->getFeatherPoints().front();
    for (const bool gui : { false, true }) {
        cp->setPositionAtTime(gui, 11., 110., 10.);
        cp->setLeftBezierPointAtTime(gui, 11., 110., 10.);
        cp->setRightBezierPointAtTime(gui, 11., 110., 10.);
    }
    expectOffset(shape, false, 1., -10., -4., "before");
    expectOffset(shape, false, 11., -110., -4., "before");
    ASSERT_FALSE( fp->hasKeyFrameAtTime(false, 11.) );

    ReverseFeatherUndoCommand command({ shape });
    command.redo();
    for (const bool gui : { false, true }) {
        expectOffset(shape, gui, 1., 10., 4., "reversed");
        expectOffset(shape, gui, 11., 110., 4., "reversed");
        EXPECT_TRUE( fp->hasKeyFrameAtTime(gui, 11.) );
    }
    command.undo();
    for (const bool gui : { false, true }) {
        expectOffset(shape, gui, 1., -10., -4., "undone");
        expectOffset(shape, gui, 11., -110., -4., "undone");
        EXPECT_FALSE( fp->hasKeyFrameAtTime(gui, 11.) );
        EXPECT_TRUE( cp->hasKeyFrameAtTime(gui, 11.) );
    }
}

// One undo step for two shapes, undone during a render: shown at once, and rendered after it
TEST(BezierReverseFeather, UndoOfTwoShapesDuringARender)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shapes[] = { makeTriangle( roto->getRotoContext() ), makeTriangle( roto->getRotoContext() ) };
    ASSERT_TRUE(shapes[0] && shapes[1]);
    for (const BezierPtr& shape : shapes) {
        shape->moveFeatherByIndex(0, 1., -10., -4.);
    }
    ReverseFeatherUndoCommand command({ shapes[0], shapes[1] });
    command.redo();
    for (const BezierPtr& shape : shapes) {
        expectOffset(shape, false, 1., 10., 4., "reversed");
    }
    {
        const RenderingFlagSetter rendering(roto);
        command.undo();
        for (const BezierPtr& shape : shapes) {
            expectOffset(shape, true, 1., -10., -4., "undone during the render, GUI curves");
        }
    }
    for (const BezierPtr& shape : shapes) {
        EXPECT_TRUE( shape->dequeueGuiActions() );
        expectOffset(shape, false, 1., -10., -4., "undone, after the render");
    }
}

// The command negates the Feather parameter of two shapes, one with keyframes, whose interpolation and slopes stay, one
// without. The undo gives back the exact values.
TEST(BezierReverseFeather, FeatherParameter)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shapes[] = { makeTriangle( roto->getRotoContext() ), makeTriangle( roto->getRotoContext() ) };
    ASSERT_TRUE(shapes[0] && shapes[1]);
    const KnobDoublePtr animated = shapes[0]->getFeatherKnob();
    const CurvePtr curve = animated->getCurve(ViewIdx(0), 0);
    ASSERT_TRUE( bool(curve) );
    curve->addKeyFrame( KeyFrame(1., 10., 0., 0., eKeyframeTypeLinear) );
    curve->addKeyFrame( KeyFrame(11., -30., 0., 0., eKeyframeTypeConstant) );
    curve->addKeyFrame( KeyFrame(21., 0., 3., 5., eKeyframeTypeBroken) );
    curve->addKeyFrame( KeyFrame(31., 8., 0., 0., eKeyframeTypeSmooth) );
    shapes[1]->getFeatherKnob()->setValue(6.);
    const double times[] = { 1., 3.5, 6., 11., 15., 21., 24., 27., 31. };
    std::vector<double> before;
    for (const double time : times) {
        before.push_back( animated->getValueAtTime(time) );
    }
    const KeyFrameSet keys = curve->getKeyFrames_mt_safe();

    ReverseFeatherUndoCommand command({ shapes[0], shapes[1] });
    for (int step = 0; step < 3; ++step) {
        const bool reversed = (step != 1);
        SCOPED_TRACE(step == 0 ? "reversed" : step == 1 ? "undone" : "redone");
        if (reversed) {
            command.redo();
        } else {
            command.undo();
        }
        const double sign = reversed ? -1. : 1.;
        for (std::size_t i = 0; i < before.size(); ++i) {
            EXPECT_NEAR(sign * before[i], animated->getValueAtTime(times[i]), reversed ? 1e-9 : 0.) << "frame " << times[i];
        }
        const KeyFrameSet now = animated->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe();
        ASSERT_EQ( keys.size(), now.size() );
        for (KeyFrameSet::const_iterator a = keys.begin(), b = now.begin(); a != keys.end(); ++a, ++b) {
            EXPECT_EQ( a->getTime(), b->getTime() );
            EXPECT_EQ( a->getInterpolation(), b->getInterpolation() ) << "frame " << a->getTime();
        }
        EXPECT_EQ( sign * 6., shapes[1]->getFeatherKnob()->getValue() );
    }
}

// A Feather parameter that an expression or a link to another parameter drives stays as it is: only the feather points are
// reversed, and there is nothing to do for a shape without feather points off its outline.
TEST(BezierReverseFeather, DrivenFeatherParameter)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr source = makeTriangle( roto->getRotoContext() );
    ASSERT_TRUE( bool(source) );
    source->getFeatherKnob()->setValue(7.);
    for (const bool link : { false, true }) {
        SCOPED_TRACE(link ? "link" : "expression");
        const BezierPtr shape = makeTriangle( roto->getRotoContext() );
        ASSERT_TRUE( bool(shape) );
        const KnobDoublePtr feather = shape->getFeatherKnob();
        EXPECT_TRUE( ReverseFeatherUndoCommand::canReverse(shape) ) << "the default Feather";
        if (link) {
            ASSERT_TRUE( feather->slaveTo(0, source->getFeatherKnob(), 0) );
        } else {
            feather->setExpression(0, "7", false, true);
        }
        ASSERT_EQ( 7., feather->getValue() );
        EXPECT_FALSE( ReverseFeatherUndoCommand::canReverse(shape) );

        shape->moveFeatherByIndex(0, 1., -10., -4.);
        EXPECT_TRUE( ReverseFeatherUndoCommand::canReverse(shape) );
        ReverseFeatherUndoCommand command({ shape });
        command.redo();
        expectOffset(shape, false, 1., 10., 4., "reversed");
        EXPECT_EQ( 7., feather->getValue() );
        command.undo();
        expectOffset(shape, false, 1., -10., -4., "undone");
        EXPECT_EQ( 7., feather->getValue() );
        EXPECT_EQ( link, bool( feather->getMaster(0).second ) );
        EXPECT_EQ( link, feather->getExpression(0).empty() );
    }
    EXPECT_EQ( 7., source->getFeatherKnob()->getValue() ) << "the parameter that the link reads";
}
