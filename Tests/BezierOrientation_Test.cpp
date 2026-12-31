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

// The orientation of the feather polygon of a Roto shape (Bezier::isFeatherPolygonClockwiseOriented()), which gives the
// side its Feather parameter goes to, is computed once for each frame that asks for it. An edit that turns the polygon
// over changes it at every frame, those between the keyframes included; it used to be refreshed at the keyframes only
// (found in the review of https://github.com/NatronGitHub/Natron/pull/3409).

#include <Python.h>

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Engine/Bezier.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const double kFrames[] = { 1., 6., 11. }; // two keyframes, and a frame between them

// A rectangle of 200 x 20 pixels with keyframes at frames 1 and 11, its points counterclockwise, or clockwise
BezierPtr
makeRectangle(const NodePtr& roto,
              bool clockwise)
{
    const RotoContextPtr context = roto->getRotoContext();
    const BezierPtr shape = context->makeBezier(0., 0., "Bezier", 1., false);

    if (shape) {
        shape->addControlPoint(clockwise ? 0. : 200., clockwise ? 20. : 0., 1.);
        shape->addControlPoint(200., 20., 1.);
        shape->addControlPoint(clockwise ? 200. : 0., clockwise ? 0. : 20., 1.);
        shape->setCurveFinished(true);
        context->deselect(RotoItemPtr(shape), RotoItem::eSelectionReasonOther);
        shape->setKeyframe(11.);
    }

    return shape;
}

// Moves the feather points of a counterclockwise rectangle by width pixels out of its corners, in x and in y, at a
// keyframe. By -40, they are inside in x and beyond the opposite side in y: their polygon turns the other way.
void
moveFeatherOut(const BezierPtr& rectangle,
               double time,
               double width)
{
    rectangle->moveFeatherByIndex(0, time, -width, -width);
    rectangle->moveFeatherByIndex(1, time, width, -width);
    rectangle->moveFeatherByIndex(2, time, width, width);
    rectangle->moveFeatherByIndex(3, time, -width, width);
}

void
expectOrientation(const BezierPtr& shape,
                  bool clockwise,
                  const char* what)
{
    for (const double frame : kFrames) {
        EXPECT_EQ( clockwise, shape->isFeatherPolygonClockwiseOriented(false, frame) ) << what << ", frame " << frame;
        EXPECT_EQ( clockwise, shape->isFeatherPolygonClockwiseOriented(true, frame) ) << what << ", GUI curves, frame " << frame;
    }
}
} // anonymous namespace

TEST(BezierOrientation, AnEditRefreshesEveryFrame)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = makeRectangle(roto, false);
    ASSERT_TRUE(shape);
    const bool before = shape->isFeatherPolygonClockwiseOriented(false, 1.);
    expectOrientation(shape, before, "no feather");

    moveFeatherOut(shape, 1., -40.);
    moveFeatherOut(shape, 11., -40.);
    expectOrientation(shape, !before, "feather points moved");

    BezierShapeStates states;
    states.record(shape);
    shape->reverseFeather();
    expectOrientation(shape, before, "feather reversed");
    states.restore();
    expectOrientation(shape, !before, "undone");
}

// The keyframe at 11 only has the feather that turns the polygon over: frame 10 follows it until it is moved away
TEST(BezierOrientation, AMovedOrRemovedKeyframe)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    for (const bool remove : { false, true }) {
        const BezierPtr shape = makeRectangle(roto, false);
        ASSERT_TRUE(shape);
        const bool before = shape->isFeatherPolygonClockwiseOriented(false, 1.);
        moveFeatherOut(shape, 11., -40.);
        ASSERT_EQ( !before, shape->isFeatherPolygonClockwiseOriented(false, 10.) );
        if (remove) {
            shape->removeKeyframe(11.);
        } else {
            shape->moveKeyframes({ { 11., 101. } });
        }
        EXPECT_EQ( before, shape->isFeatherPolygonClockwiseOriented(false, 10.) ) << (remove ? "removed" : "moved");
        EXPECT_EQ( before, shape->isFeatherPolygonClockwiseOriented(true, 10.) ) << (remove ? "removed" : "moved");
    }
}

// Without a keyframe, one orientation for all the frames, which was "counterclockwise" until the shape was edited
TEST(BezierOrientation, ShapeWithoutKeyframe)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    for (const bool clockwise : { false, true }) {
        const BezierPtr shape = makeRectangle(roto, clockwise);
        ASSERT_TRUE(shape);
        const bool before = shape->isFeatherPolygonClockwiseOriented(false, 1.);
        shape->removeAnimation();
        ASSERT_EQ( 0, shape->getKeyframesCount() );
        expectOrientation(shape, before, clockwise ? "clockwise, animation removed" : "counterclockwise, animation removed");
    }
}

// During a render, the edit changes the GUI curves; the internal ones get their orientation after it
TEST(BezierOrientation, DuringARender)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = makeRectangle(roto, false);
    ASSERT_TRUE(shape);
    const bool before = shape->isFeatherPolygonClockwiseOriented(false, 1.);
    moveFeatherOut(shape, 1., 40.);
    moveFeatherOut(shape, 11., 40.);
    {
        const RenderingFlagSetter rendering(roto);
        shape->reverseFeather();
        for (const double frame : kFrames) {
            EXPECT_EQ( before, shape->isFeatherPolygonClockwiseOriented(false, frame) ) << "the render, frame " << frame;
            EXPECT_EQ( !before, shape->isFeatherPolygonClockwiseOriented(true, frame) ) << "the edit, frame " << frame;
        }
        // as if a render had ended after the points moved, before their orientation was refreshed
        EXPECT_TRUE( shape->dequeueGuiActions() );
        shape->refreshPolygonOrientation(true);
    }
    EXPECT_TRUE( shape->dequeueGuiActions() ) << "the orientation is not copied after the render";
    expectOrientation(shape, !before, "after the render");
}
