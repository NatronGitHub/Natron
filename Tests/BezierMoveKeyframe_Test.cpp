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

// Regression test, found while fixing https://github.com/NatronGitHub/Natron/issues/2720: Bezier::moveKeyframe(), which
// the Curve Editor uses to move and scale a Roto shape's keyframes, gave the new time a wrong orientation of the shape
// (the side its feather goes to): the old time converted to a bool (clockwise at any time but 0) when the orientation
// at the old time was known, "not clockwise" otherwise. The new time now gets the orientation of the old
// one, or none, which is then computed from the points.

// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>

#include "Global/Macros.h"

#include <set>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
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
        shape->moveKeyframe(10., 20.);
        EXPECT_EQ( clockwise, shape->isFeatherPolygonClockwiseOriented(false, 20.) ) << "computed before the move";
        shape->moveKeyframe(40., 45.);
        EXPECT_EQ( clockwise, shape->isFeatherPolygonClockwiseOriented(false, 45.) ) << "not computed before the move";
    }
    ASSERT_EQ( 2u, orientations.size() );
    EXPECT_NE( orientations[0], orientations[1] ) << "the polygons do not have opposite orientations";
}
