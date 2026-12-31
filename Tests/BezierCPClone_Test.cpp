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

// Regression test for https://github.com/NatronGitHub/Natron/issues/2714: while a Roto node renders, an edit of a
// shape's points changes only their GUI curves, which the internal curves (the ones the render reads) get at the end of
// the render (Bezier::dequeueGuiActions()). A copy of a point (BezierCP::clone() and the copy constructor) copied only
// the internal curves: a snapshot taken during a render (BezierShapeStates, the record of the undo commands) had the
// point from before the edit, and its restore put that back.

#include <Python.h>

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const double kTime = 1.;

// The position of the first control point of shape at kTime, from its internal curves (gui false, what a render
// reads) or its GUI curves (gui true, what the viewer and the panels show)
Point
firstPoint(const BezierPtr& shape,
           bool gui)
{
    Point p = { 0., 0. };
    const std::list<BezierCPPtr>& points = shape->getControlPoints();
    if ( !points.empty() ) {
        points.front()->getPositionAtTime(gui, kTime, ViewIdx(0), &p.x, &p.y);
    }

    return p;
}
} // anonymous namespace

TEST(BezierCPClone, SnapshotDuringARenderKeepsTheEditedPoints)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const RotoContextPtr context = roto->getRotoContext();
    const BezierPtr shape = context->makeBezier(10., 10., "Bezier", kTime, false);
    ASSERT_TRUE(shape);
    shape->addControlPoint(50., 10., kTime);
    shape->addControlPoint(50., 50., kTime);
    shape->setCurveFinished(true);
    context->deselect(RotoItemPtr(shape), RotoItem::eSelectionReasonOther);
    ASSERT_DOUBLE_EQ( 10., firstPoint(shape, false).x );

    BezierShapeStates snapshot;
    {
        const RenderingFlagSetter rendering(roto);
        shape->setPointByIndex(0, kTime, 20., 10.);
        ASSERT_DOUBLE_EQ( 20., firstPoint(shape, true).x ) << "the edit, in the GUI curves";
        ASSERT_DOUBLE_EQ( 10., firstPoint(shape, false).x ) << "the render reads the point from before the edit";
        snapshot.record(shape); // as an undo command records it
    }
    EXPECT_TRUE( shape->dequeueGuiActions() ) << "the end of the render";
    EXPECT_DOUBLE_EQ( 20., firstPoint(shape, false).x );

    shape->setPointByIndex(0, kTime, 30., 10.);
    snapshot.restore();
    EXPECT_DOUBLE_EQ( 20., firstPoint(shape, true).x ) << "the restore of the snapshot, GUI curves";
    EXPECT_DOUBLE_EQ( 20., firstPoint(shape, false).x ) << "the restore of the snapshot, internal curves";

    // the same restore while the node renders: the GUI curves get the snapshot at once, the internal ones at the end
    shape->setPointByIndex(0, kTime, 30., 10.);
    {
        const RenderingFlagSetter rendering(roto);
        snapshot.restore();
        EXPECT_DOUBLE_EQ( 20., firstPoint(shape, true).x ) << "restored during a render, GUI curves";
    }
    shape->dequeueGuiActions();
    EXPECT_DOUBLE_EQ( 20., firstPoint(shape, false).x ) << "restored during a render, internal curves after it";
}

// The node gives the edit to the render's curves itself, at the end of the render (Node::dequeueActions()). It waited for
// itself forever there: the lock of the Roto context, held during the copy, is also taken by the hash of the node.
TEST(BezierCPClone, EditDuringARenderIsDequeuedByTheNode)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NatronTest::NodeScope nodes;
    const NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const BezierPtr shape = roto->getRotoContext()->makeBezier(10., 10., "Bezier", kTime, false);
    ASSERT_TRUE(shape);
    shape->addControlPoint(50., 10., kTime);
    shape->addControlPoint(50., 50., kTime);
    shape->setCurveFinished(true);
    {
        const RenderingFlagSetter rendering(roto);
        shape->setPointByIndex(0, kTime, 20., 10.);
    }
    ASSERT_DOUBLE_EQ( 10., firstPoint(shape, false).x );
    const U64 hash = roto->getHashValue();
    roto->dequeueActions();
    EXPECT_DOUBLE_EQ( 20., firstPoint(shape, false).x );
    EXPECT_NE( hash, roto->getHashValue() ) << "the node is not rendered again";
}
