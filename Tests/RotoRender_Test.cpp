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

// What the Roto node renders, compared with the expected alpha:
// - the feather ramp of a shape, outward and inward (#157), with the linear fall-off curve of new shapes and with the
//   Natron 2.5 one, which projects saved by Natron 2.5 keep (#2394);
// - overlapping feathers (#147);
// - the Mask input, with and without Bg input (#367), also when the node renders at full scale then downscales (#2038),
//   and disabled (#2194);
// - a RotoPaint node without shapes, after an input whose RoD does not contain the origin (#2073);
// - the RoD of a stroke without points, which is empty, is not merged (#2144);
// - the mix with a Bg input whose RoD starts on an odd pixel, when the node renders at full scale then downscales (#2199);
// - a blending mode (multiply...) applies inside the shape only, as the reference host does (#2393);
// - the colour of a blending-mode shape has the shape's bounding box, also outside the project format (#2449) and for
//   a shape that covers the format, over a smaller image (#2902);
// - the feather fall-off curves, the fall-off and the bevelled corners against the reference host's renders (#2394);
// - a negative feather distance, an inward feather (#2397);
// - the feather ramp is the same whichever way the shape goes, a feather that crosses the shape included (#2428);
// - the circle of the ellipse tool of Python (#2415);
// - an animated operator of shapes that would share one Merge node (#2406);
// - the antialiased edge of a shape without feather (#2395);
// - Premultiply multiplies by the alpha that the shapes and strokes draw over a transparent image, as the reference
//   host does (#2418);
// - a value set by a script on a parameter of a selected shape, which the other selected shapes keep (#2509);
// - a destroyed Roto node frees its shapes and their internal nodes (#2615).
// - the motion blur of a shape: off by default, the average of the renders at the reference host's sample times, and
//   a RoD over the shutter (#2400);
// - the Global mode of the motion blur: the whole tree averaged over the node's shutter, the shapes' own settings
//   ignored, overlapping shapes blurred together, the Bg held at the frame (#2400);
// - the expressions of the parameters of shapes: evaluated with the shape and its node, rendered, set on the selected
//   shapes from the node's parameter and kept after their deselection, undone, saved, and not loaded from a Natron 2.5
//   project (#3156).
//
// With a feather fall-off of 1, the alpha of a feather of width w at the distance d from the opaque edge is 1 - d / w
// with the Linear fall-off curve, the default, computed in floating point; with the Natron 2.5 curve, it is about
// (1 - d / w)^2 (the feather patches interpolate 1 - d / w, and paintFeather() in Engine/RotoContext.cpp squares it).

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
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/MergingEnum.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoItem.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoUndoCommand.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const double kTime = 1.;
const int kMaskInput = 10; // the Mask input of Roto and RotoPaint (ROTOPAINT_MASK_INPUT_INDEX)

// A feather fall-off curve, and the tolerance of its ramp
struct FeatherProfile
{
    RotoFeatherFallOffCurveEnum curve;
    const char* name;
    double tolerance;
};
// Linear is computed in floating point at the pixel centres; Natron 2.5 rasterizes the feather patches in 8 bits,
// sampled at pixel centres or close
const FeatherProfile kFeatherProfiles[] = {
    { eRotoFeatherFallOffCurveLinear, "Linear", 1e-5 },
    { eRotoFeatherFallOffCurveNatron25, "Natron 2.5", 0.02 },
};

// The alpha channel of a rendered image (0 outside its bounds, and everywhere if there is no image)
class Alpha
{
public:
    explicit Alpha(const ImagePtr& image)
        : _image(image)
    {
    }

    double at(int x,
              int y) const
    {
        return _image ? channel(x, y, (int)_image->getComponentsCount() - 1) : 0.;
    }

    // the first channel (red for RGBA), 0 outside the bounds
    double firstChannelAt(int x,
                          int y) const
    {
        return channel(x, y, 0);
    }

    // the channel c (0 to 3 for RGBA), 0 outside the bounds
    double channelAt(int x,
                     int y,
                     int c) const
    {
        return channel(x, y, c);
    }

private:
    double channel(int x,
                   int y,
                   int c) const
    {
        if ( !_image || !_image->getBounds().contains(x, y) ) {
            return 0.;
        }
        Image::ReadAccess access = _image->getReadRights();
        const float* pixel = reinterpret_cast<const float*>( access.pixelAt(x, y) );

        return pixel[c];
    }

    ImagePtr _image;
};

// NatronTestPlugin::regionOfDefinition() at time (kTime by default)
RectD
regionOfDefinition(const NodePtr& node,
                   unsigned int mipmapLevel = 0,
                   double time = kTime)
{
    return NatronTestPlugin::regionOfDefinition(node, time, mipmapLevel);
}

// Renders the output of node over window (by default its RoD) at time (kTime by default), view 0 and the scale of
// mipmapLevel, as an interactive render: a null image if the render failed.
ImagePtr
renderFrame(const NodePtr& node,
            unsigned int mipmapLevel = 0,
            const RectI& window = RectI(),
            double time = kTime)
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    const RectD rod = regionOfDefinition(node, mipmapLevel, time);

    if ( rod.isNull() ) {
        return ImagePtr();
    }
    const RectI renderWindow = window.isNull() ? rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) ) : window;
    RenderingFlagSetter flagIsRendering(node);
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameRenderArgs( time, view,
                                              true, // isRenderUserInteraction
                                              false, // isSequential
                                              abortInfo,
                                              node, // tree root
                                              0, // texture index
                                              node->getApp()->getTimeLine().get(),
                                              NodePtr(), // rotoPaint node
                                              false, // isAnalysis
                                              false, // isDraft
                                              RenderStatsPtr() );
    // the request pass gets the canonical render window, as from the viewer (ViewerInstance): with the RoD, every node
    // of the tree would be asked for all of it, which a huge shape doesn't fit in memory
    FrameRequestMap request;
    const RectD canonicalWindow = renderWindow.toCanonical( mipmapLevel, effect->getAspectRatio(-1), rod );
    const StatusEnum stat = EffectInstance::computeRequestPass(time, view, mipmapLevel, canonicalWindow, node, request);
    if (stat == eStatusFailed) {
        return ImagePtr();
    }
    frameRenderArgs.updateNodesRequest(request);

    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    const EffectInstance::RenderRoIArgs renderArgs( time, scale, mipmapLevel, view,
                                                    true, // byPassCache
                                                    renderWindow, rod, planes,
                                                    effect->getBitDepth(-1),
                                                    false, // calledFromGetImage
                                                    effect.get(),
                                                    eStorageModeRAM, // returnStorage
                                                    time ); // callerRenderTime
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;
    try {
        if ( (effect->renderRoI(renderArgs, &outputPlanes) != EffectInstance::eRenderRoIRetCodeOk) || outputPlanes.empty() ) {
            return ImagePtr();
        }
    } catch (const std::exception& e) {
        std::cerr << "renderFrame: " << e.what() << std::endl;

        return ImagePtr();
    }

    return outputPlanes.begin()->second;
} // renderFrame

struct XY
{
    double x;
    double y;
};

// A closed polygonal shape with the given feather distance. Its feather points are the control points, or feather
// if it is not empty.
BezierPtr
makePolygon(const RotoContextPtr& context,
            const std::vector<XY>& points,
            double featherDistance,
            const std::vector<XY>& feather = std::vector<XY>())
{
    BezierPtr shape = context->makeBezier(points[0].x, points[0].y, kRotoBezierBaseName, kTime, false);

    if (!shape) {
        return shape;
    }
    for (std::size_t i = 1; i < points.size(); ++i) {
        shape->addControlPoint(points[i].x, points[i].y, kTime);
    }
    shape->setCurveFinished(true);
    // the shape is animated (auto-keying): set the value of its keyframe
    shape->getFeatherKnob()->setValueAtTime(kTime, featherDistance, ViewSpec::all(), 0);
    EXPECT_EQ( featherDistance, shape->getFeatherDistance(kTime) );
    for (std::size_t i = 0; i < feather.size(); ++i) {
        shape->setPointAtIndex(true /*feather*/, (int)i, kTime, feather[i].x, feather[i].y, feather[i].x, feather[i].y, feather[i].x, feather[i].y);
    }

    return shape;
}

// The alpha of a feather of the given width at the distance d from its opaque edge (see the top of this file)
double
featherRamp(const FeatherProfile& profile,
            double d,
            double width)
{
    const double v = std::min( std::max(1. - d / width, 0.), 1. );

    return (profile.curve == eRotoFeatherFallOffCurveNatron25) ? v * v : v;
}

// Sets the fall-off curve of shape. A new shape is selected, and the parameters of the selected shapes follow the
// panel of the node (RotoContext::selectInternal()): deselect it first, as a script does.
void
setFallOffCurve(const BezierPtr& shape,
                RotoFeatherFallOffCurveEnum curve)
{
    shape->getContext()->clearSelection(RotoItem::eSelectionReasonOther);
    shape->getFeatherFallOffCurveKnob()->setValue( (int)curve );
    EXPECT_EQ( curve, shape->getFeatherFallOffCurve(kTime) );
}

class RotoRenderTest
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE FINAL
    {
        // Every shape is rendered by OpenFX nodes (see RotoDrawableItem::createNodes()).
        // Without them, the test is skipped: its body does not run.
        (void)NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO, PLUGINID_OFX_CONSTANT }, "openfx-misc");
    }

    // A Roto node, destroyed at the end of the test
    NodePtr makeRoto()
    {
        return _nodes.create(PLUGINID_NATRON_ROTO);
    }

    // A Constant through a Card3D (the settings of #2073), whose RoD does not contain the origin. A null node if
    // Card3D is missing (the test is then skipped) or cannot be set up (a failure is recorded).
    NodePtr makeCard3D()
    {
        if ( !NatronTest::requirePlugins({ "net.sf.openfx.Card3D" }, "openfx-misc") ) {
            return NodePtr();
        }
        NodePtr constant = _nodes.create(PLUGINID_OFX_CONSTANT);
        NodePtr card = _nodes.create("net.sf.openfx.Card3D");
        if ( !constant || !card || !card->connectInput(constant, 0) ) {
            ADD_FAILURE() << "cannot make the Card3D";

            return NodePtr();
        }
        KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( card->getKnobByName("cardRotate") );
        KnobDoublePtr uniformScale = std::dynamic_pointer_cast<KnobDouble>( card->getKnobByName("cardUniformScale") );
        if (!rotate || !uniformScale) {
            ADD_FAILURE() << "Card3D parameters not found";

            return NodePtr();
        }
        rotate->setValues(40., 40., 20., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        uniformScale->setValue(0.7);
        const RectD rod = regionOfDefinition(card);
        if ( rod.isNull() || (rod.x1 <= 0.) || (rod.y1 <= 0.) ) {
            ADD_FAILURE() << "the RoD of the Card3D contains the origin";

            return NodePtr();
        }

        return card;
    }

    NatronTest::ProjectResetScope _projectReset;
    NatronTest::NodeScope _nodes;
};

// The 300 px square from (100, 100) to (400, 400)
const std::vector<XY> kSquare = { {100., 400.}, {400., 400.}, {400., 100.}, {100., 100.} };
} // anonymous namespace

// A feather pulled outward, 50 px around the square: opaque inside, fading out to the feather (the reference for the
// inward feather below).
TEST_F(RotoRenderTest, OutwardFeatherRamp)
{
    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0., { {50., 450.}, {450., 450.}, {450., 50.}, {50., 50.} });
        ASSERT_TRUE( bool(shape) );
        setFallOffCurve(shape, profile.curve);
        const Alpha alpha( renderFrame(roto) );

        const int y = 250;
        EXPECT_EQ(1., alpha.at(250, y));
        EXPECT_EQ(1., alpha.at(101, y));
        EXPECT_EQ(0., alpha.at(45, y));
        double previous = 0.;
        for (int x = 50; x < 100; ++x) {
            const double a = alpha.at(x, y);
            EXPECT_NEAR(featherRamp(profile, 100. - (x + 0.5), 50.), a, profile.tolerance) << "x=" << x;
            EXPECT_GE(a, previous) << "x=" << x;
            previous = a;
        }
    }
}

// #2615: a destroyed Roto node frees its RotoContext, its shapes and their internal nodes. The Python attribute of every
// node (app1.Roto1) kept a reference that was never released, and its roto attribute kept the RotoContext: every Roto
// or RotoPaint node, closed with its project or deleted, left its shapes and their internal nodes alive, which made
// each test of this file slower than the previous one. The internal nodes are in the project: they are destroyed with
// their Roto node, and stayed there until the project closed.
TEST_F(RotoRenderTest, DestroyedNodeFreesItsShapesAndInternalNodes)
{
    std::weak_ptr<RotoContext> context;
    std::weak_ptr<Bezier> shape;
    NodeWPtr effectNode, mergeNode;
    {
        // not in _nodes, which would keep it until the end of the test
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        context = roto->getRotoContext();
        BezierPtr polygon = makePolygon(roto->getRotoContext(), kSquare, 10.);
        ASSERT_TRUE( bool(polygon) );
        shape = polygon;
        effectNode = polygon->getEffectNode();
        mergeNode = polygon->getMergeNode();
        ASSERT_TRUE( bool( effectNode.lock() ) && bool( mergeNode.lock() ) );
        EXPECT_TRUE( bool( renderFrame(roto) ) );
        roto->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    }
    EXPECT_TRUE( context.expired() ) << "the RotoContext is alive (" << context.use_count() << " references)";
    EXPECT_TRUE( shape.expired() ) << "the shape is alive (" << shape.use_count() << " references)";
    EXPECT_TRUE( effectNode.expired() ) << "the internal Roto node of the shape is alive";
    EXPECT_TRUE( mergeNode.expired() ) << "the internal Merge node of the shape is alive";
}

// #157: a feather pulled inward, 50 px inside the square. The shape is opaque inside the feather, and fades out from
// there to the shape, which is transparent; it was opaque up to the shape.
TEST_F(RotoRenderTest, InwardFeatherRamp)
{
    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0., { {150., 350.}, {350., 350.}, {350., 150.}, {150., 150.} });
        ASSERT_TRUE( bool(shape) );
        setFallOffCurve(shape, profile.curve);
        const Alpha alpha( renderFrame(roto) );

        const int y = 250;
        EXPECT_EQ(1., alpha.at(250, y));
        EXPECT_EQ(1., alpha.at(151, y));
        EXPECT_EQ(0., alpha.at(95, y));
        double previous = 0.;
        for (int x = 100; x < 150; ++x) {
            const double a = alpha.at(x, y);
            EXPECT_NEAR(featherRamp(profile, 150. - (x + 0.5), 50.), a, profile.tolerance) << "x=" << x;
            EXPECT_GE(a, previous) << "x=" << x;
            previous = a;
        }
        // the same on the other sides (the centres of these pixels are 25.5, 24.5 and 25.5 px from the opaque edge)
        EXPECT_NEAR( featherRamp(profile, 25.5, 50.), alpha.at(375, y), profile.tolerance );
        EXPECT_NEAR( featherRamp(profile, 24.5, 50.), alpha.at(250, 125), profile.tolerance );
        EXPECT_NEAR( featherRamp(profile, 25.5, 50.), alpha.at(250, 375), profile.tolerance );
    }
}

// #157: a feather pulled inward on one side of the square and outward on the other (25 px): each side fades as above.
TEST_F(RotoRenderTest, MixedInwardOutwardFeather)
{
    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0., { {125., 400.}, {425., 400.}, {425., 100.}, {125., 100.} });
        ASSERT_TRUE( bool(shape) );
        setFallOffCurve(shape, profile.curve);
        const Alpha alpha( renderFrame(roto) );

        const int y = 250;
        // a 25 px ramp is twice as steep as a 50 px one
        const double tolerance = 2. * profile.tolerance;
        EXPECT_EQ(1., alpha.at(250, y));
        EXPECT_EQ(0., alpha.at(95, y));
        EXPECT_EQ(0., alpha.at(430, y));
        for (int x = 100; x < 125; ++x) {
            EXPECT_NEAR(featherRamp(profile, 125. - (x + 0.5), 25.), alpha.at(x, y), tolerance) << "x=" << x;
        }
        for (int x = 400; x < 425; ++x) {
            EXPECT_NEAR(featherRamp( profile, (x + 0.5) - 400., 25. ), alpha.at(x, y), tolerance) << "x=" << x;
        }
    }
}

// #157: with a feather fall-off other than 1, an inward feather is the mirror of the outward one.
TEST_F(RotoRenderTest, InwardFeatherFallOffMirrorsOutward)
{
    const double fallOff = 2.;

    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr outward = makeRoto();
        ASSERT_TRUE( bool(outward) );
        BezierPtr outwardShape = makePolygon(outward->getRotoContext(), kSquare, 0., { {50., 450.}, {450., 450.}, {450., 50.}, {50., 50.} });
        ASSERT_TRUE( bool(outwardShape) );
        setFallOffCurve(outwardShape, profile.curve);
        outwardShape->getFeatherFallOffKnob()->setValueAtTime(kTime, fallOff, ViewSpec::all(), 0);
        NodePtr inward = makeRoto();
        ASSERT_TRUE( bool(inward) );
        BezierPtr inwardShape = makePolygon(inward->getRotoContext(), kSquare, 0., { {150., 350.}, {350., 350.}, {350., 150.}, {150., 150.} });
        ASSERT_TRUE( bool(inwardShape) );
        setFallOffCurve(inwardShape, profile.curve);
        inwardShape->getFeatherFallOffKnob()->setValueAtTime(kTime, fallOff, ViewSpec::all(), 0);
        const Alpha outwardAlpha( renderFrame(outward) );
        const Alpha inwardAlpha( renderFrame(inward) );

        // at the same distance from the opaque edge (100 outward, 150 inward), the same alpha, up to one pixel (the
        // mirror also mirrors where cairo samples the patches in a pixel, with the Natron 2.5 curve)
        const int y = 250;
        for (int x = 100; x < 150; ++x) {
            const double a = outwardAlpha.at(x - 51, y);
            const double b = outwardAlpha.at(x - 49, y);
            EXPECT_GE( inwardAlpha.at(x, y), std::min(a, b) - profile.tolerance ) << "x=" << x;
            EXPECT_LE( inwardAlpha.at(x, y), std::max(a, b) + profile.tolerance ) << "x=" << x;
            if (profile.curve != eRotoFeatherFallOffCurveNatron25) {
                EXPECT_NEAR( outwardAlpha.at(x - 50, y), inwardAlpha.at(x, y), profile.tolerance ) << "x=" << x;
            }
        }
        // and the fall-off changes the ramp
        EXPECT_GT( std::abs( inwardAlpha.at(125, y) - featherRamp(profile, 25., 50.) ), 0.05 );
    }
}

// #157: on a self-intersecting shape, a bow tie whose two lobes turn opposite ways (and have different areas, so that
// the orientation of the whole shape is that of the larger lobe), feather points pulled 20 px outward are outward on
// both lobes.
TEST_F(RotoRenderTest, BowTieOutwardFeather)
{
    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        // the sides cross at (200, 200): a small lobe on the left, a large one on the right
        BezierPtr shape = makePolygon(roto->getRotoContext(), { {100., 100.}, {400., 400.}, {400., 0.}, {100., 300.} }, 0.,
        { {80., 100.}, {420., 400.}, {420., 0.}, {80., 300.} });
        ASSERT_TRUE( bool(shape) );
        setFallOffCurve(shape, profile.curve);
        const Alpha alpha( renderFrame(roto) );

        const int y = 150;
        EXPECT_EQ(1., alpha.at(110, y));
        // near the diagonal side, where the feather is inside the small lobe but outward
        EXPECT_EQ(1., alpha.at(140, y));
        EXPECT_EQ(1., alpha.at(389, y));
        // a 20 px ramp is 2.5 times as steep as a 50 px one
        const double tolerance = 2.5 * profile.tolerance;
        for (int x = 80; x < 100; ++x) {
            EXPECT_NEAR(featherRamp(profile, 100. - (x + 0.5), 20.), alpha.at(x, y), tolerance) << "x=" << x;
        }
        for (int x = 400; x < 420; ++x) {
            EXPECT_NEAR(featherRamp( profile, (x + 0.5) - 400., 20. ), alpha.at(x, y), tolerance) << "x=" << x;
        }
    }
}

// #147: a U shape with a feather distance of 80 px; the feathers of the two sides of its 100 px wide gap overlap.
// The alpha in the gap is the largest of the two feathers, a continuous and symmetric profile; one feather used to
// cover the other, with a jump from 0 to 0.66 where it ended.
TEST_F(RotoRenderTest, OverlappingFeathers)
{
    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        const std::vector<XY> u = { {100., 100.}, {400., 100.}, {400., 400.}, {300., 400.}, {300., 200.}, {200., 200.}, {200., 400.}, {100., 400.} };
        const double width = 80.;
        BezierPtr shape = makePolygon(roto->getRotoContext(), u, width);
        ASSERT_TRUE( bool(shape) );
        setFallOffCurve(shape, profile.curve);
        const Alpha alpha( renderFrame(roto) );

        // away from the corners
        const int y = 350;
        for (int x = 200; x < 300; ++x) {
            const double center = x + 0.5;
            const double expected = std::max( featherRamp(profile, center - 200., width), featherRamp(profile, 300. - center, width) );
            EXPECT_NEAR(expected, alpha.at(x, y), profile.tolerance) << "x=" << x;
            EXPECT_NEAR(alpha.at(x, y), alpha.at(499 - x, y), profile.tolerance) << "x=" << x;
        }
        // the outer side is not changed
        for (int x = 20; x < 100; ++x) {
            EXPECT_NEAR(featherRamp(profile, 100. - (x + 0.5), width), alpha.at(x, 250), profile.tolerance) << "x=" << x;
        }
    }
}

// #367: the Mask input of Roto limits the shapes to the mask; outside the mask, the output is the Bg input.
TEST_F(RotoRenderTest, MaskInput)
{
    // Bg: transparent gray
    NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg) );
    KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
    ASSERT_TRUE( bool(color) );
    color->setValues(0.5, 0.5, 0.5, 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);

    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
    ASSERT_TRUE( roto->connectInput(bg, 0) );

    NodePtr mask = makeRoto();
    ASSERT_TRUE( bool(mask) );
    ASSERT_TRUE( bool( makePolygon(mask->getRotoContext(), { {250., 550.}, {550., 550.}, {550., 250.}, {250., 250.} }, 0.) ) );
    // over an RGBA Bg (transparent black), the mask is RGBA too: drawing only alpha with no colour input, a Roto node
    // outputs alpha only
    NodePtr maskBg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(maskBg) );
    ASSERT_TRUE( mask->connectInput(maskBg, 0) );
    {
        // the mask is in the alpha channel of its RGBA output, not in the red one (a Roto node draws only alpha by
        // default): the Roto node must extract the selected mask channel (Color.A)
        const Alpha maskAlpha( renderFrame(mask) );
        ASSERT_EQ(1., maskAlpha.at(300, 300));
        ASSERT_EQ(0., maskAlpha.firstChannelAt(300, 300));
    }

    {
        const Alpha alpha( renderFrame(roto) );
        EXPECT_EQ(1., alpha.at(150, 150));
        EXPECT_EQ(1., alpha.at(300, 300));
    }

    ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
    ASSERT_TRUE( roto->isMaskEnabled(kMaskInput) );
    {
        const Alpha alpha( renderFrame(roto) );
        EXPECT_EQ(1., alpha.at(300, 300)); // in the shape and in the mask
        EXPECT_EQ(0., alpha.at(150, 150)); // in the shape, not in the mask: Bg
        EXPECT_EQ(0.5, alpha.firstChannelAt(150, 150));
        EXPECT_EQ(0., alpha.at(500, 500)); // in the mask, not in the shape: Bg
        EXPECT_EQ(0.5, alpha.firstChannelAt(500, 500));
    }
}

// #2038: an effect that does not support render scale renders at full scale, then the result is downscaled. The host
// masking applies to the full-scale render: the mask, rendered at the requested scale, is upscaled first. At mipmap
// level 1, the output is that of MaskInput at half the coordinates.
TEST_F(RotoRenderTest, MaskInputFullScaleThenDownscale)
{
    // Bg: transparent gray
    NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg) );
    KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
    ASSERT_TRUE( bool(color) );
    color->setValues(0.5, 0.5, 0.5, 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);

    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
    ASSERT_TRUE( roto->connectInput(bg, 0) );
    NodePtr mask = makeRoto();
    ASSERT_TRUE( bool(mask) );
    ASSERT_TRUE( bool( makePolygon(mask->getRotoContext(), { {250., 550.}, {550., 550.}, {550., 250.}, {250., 250.} }, 0.) ) );
    ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
    ASSERT_TRUE( roto->isMaskEnabled(kMaskInput) );
    roto->getEffectInstance()->setSupportsRenderScaleMaybe(EffectInstance::eSupportsNo);

    const Alpha alpha( renderFrame(roto, 1) );
    EXPECT_EQ(1., alpha.at(150, 150)); // (300, 300) at full scale: in the shape and in the mask
    EXPECT_EQ(0., alpha.at(75, 75)); // (150, 150): in the shape, not in the mask: Bg
    EXPECT_EQ(0.5, alpha.firstChannelAt(75, 75));
    EXPECT_EQ(0., alpha.at(250, 250)); // (500, 500): in the mask, not in the shape: Bg
    EXPECT_EQ(0.5, alpha.firstChannelAt(250, 250));
}

// #367: without Bg input, outside the mask the output is transparent black.
TEST_F(RotoRenderTest, MaskInputWithoutBg)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
    NodePtr mask = makeRoto();
    ASSERT_TRUE( bool(mask) );
    ASSERT_TRUE( bool( makePolygon(mask->getRotoContext(), { {250., 550.}, {550., 550.}, {550., 250.}, {250., 250.} }, 0.) ) );
    ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
    ASSERT_TRUE( roto->isMaskEnabled(kMaskInput) );
    const Alpha alpha( renderFrame(roto) );
    EXPECT_EQ(1., alpha.at(300, 300)); // in the shape and in the mask
    EXPECT_EQ(0., alpha.at(150, 150)); // in the shape, not in the mask: transparent black
    EXPECT_EQ(0., alpha.firstChannelAt(150, 150));
}

// #2194: with the Mask input disabled (its checkbox off), the shapes are not limited to the mask. Where the RoD of the
// mask did not meet the render window, Roto was the identity of its Bg input even with the mask disabled, so the
// shapes were clipped to the RoD of the mask.
TEST_F(RotoRenderTest, DisabledMaskInput)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
    // a mask whose RoD (around (0, 0) to (50, 50)) does not meet the square
    NodePtr mask = makeRoto();
    ASSERT_TRUE( bool(mask) );
    ASSERT_TRUE( bool( makePolygon(mask->getRotoContext(), { {0., 50.}, {50., 50.}, {50., 0.}, {0., 0.} }, 0.) ) );
    ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
    ASSERT_TRUE( roto->isMaskEnabled(kMaskInput) );
    {
        // enabled: nothing of the square is in the mask
        const Alpha alpha( renderFrame(roto) );
        EXPECT_EQ(0., alpha.at(250, 250));
    }
    KnobBoolPtr enabled = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(kEnableMaskKnobName "_Mask") );
    ASSERT_TRUE( bool(enabled) );
    enabled->setValue(false);
    ASSERT_FALSE( roto->isMaskEnabled(kMaskInput) );
    {
        const ImagePtr image = renderFrame(roto);
        ASSERT_TRUE( bool(image) );
        const Alpha alpha(image);
        EXPECT_EQ(1., alpha.at(250, 250));
        EXPECT_EQ(1., alpha.at(150, 350));
    }
}

// #2073: a RotoPaint node without shapes is a pass-through. Its RoD was the RoD of its input merged with the empty
// RoD of its shapes, at the origin: after a Card3D whose RoD does not contain the origin, it was larger than the
// image the node renders (its input's). The viewer does not draw the tiles that the image does not cover entirely,
// which showed what was left in them, and that changed with the zoom (the mipmap level).
TEST_F(RotoRenderTest, NoShapeAfterCard3D)
{
    NodePtr card = makeCard3D();
    if (!card) {
        return;
    }
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    ASSERT_TRUE( rotoPaint->connectInput(card, 0) );

    const RectD cardRoD = regionOfDefinition(card);
    const RectD rod = regionOfDefinition(rotoPaint);
    EXPECT_EQ(cardRoD.x1, rod.x1);
    EXPECT_EQ(cardRoD.y1, rod.y1);
    EXPECT_EQ(cardRoD.x2, rod.x2);
    EXPECT_EQ(cardRoD.y2, rod.y2);

    // full scale, and mipmap levels 1 and 2 (the zoomed-out viewer of the issue)
    for (unsigned int mipmapLevel = 0; mipmapLevel <= 2; ++mipmapLevel) {
        const RectI window = regionOfDefinition(rotoPaint, mipmapLevel).toPixelEnclosing( mipmapLevel, rotoPaint->getEffectInstance()->getAspectRatio(-1) );
        const ImagePtr image = renderFrame(rotoPaint, mipmapLevel);
        ASSERT_TRUE( bool(image) ) << "mipmap level " << mipmapLevel;
        // the image covers what was asked for: the viewer would not draw a tile that it does not cover
        EXPECT_TRUE( image->getBounds().contains(window) ) << "mipmap level " << mipmapLevel << ": bounds "
                                                           << image->getBounds().x1 << ',' << image->getBounds().y1 << ' '
                                                           << image->getBounds().x2 << ',' << image->getBounds().y2
                                                           << ", window " << window.x1 << ',' << window.y1 << ' '
                                                           << window.x2 << ',' << window.y2;
    }
}

// #2144: a stroke without points (here a smear stroke, as at the start of a paint stroke) has an empty RoD, at the
// origin. It was merged with the RoD of the other shapes, and the RoD of the smear node of the stroke with the RoD
// of its input: both RoDs were extended to the origin.
TEST_F(RotoRenderTest, EmptyStrokeAfterCard3D)
{
    NodePtr card = makeCard3D();
    if (!card) {
        return;
    }
    const RectD cardRoD = regionOfDefinition(card);
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    ASSERT_TRUE( rotoPaint->connectInput(card, 0) );
    const RotoContextPtr context = rotoPaint->getRotoContext();
    ASSERT_TRUE( bool(context) );
    RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeSmear, "Empty", false);
    ASSERT_TRUE( bool(stroke) );
    // a paint stroke lives on the frame where it was painted (its life time is "Single" by default)
    stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
    ASSERT_TRUE( stroke->isActivated(kTime) );
    ASSERT_TRUE( stroke->getBoundingBox(kTime).isNull() );

    // the smear node is the first of the tree, after the input of RotoPaint
    NodePtr smear = stroke->getEffectNode();
    ASSERT_TRUE( bool(smear) );
    const RectD smearRoD = regionOfDefinition(smear);
    EXPECT_EQ(cardRoD.x1, smearRoD.x1);
    EXPECT_EQ(cardRoD.y1, smearRoD.y1);
    EXPECT_EQ(cardRoD.x2, smearRoD.x2);
    EXPECT_EQ(cardRoD.y2, smearRoD.y2);

    // with a shape, the RoD of the shapes is the RoD of that shape
    BezierPtr square = makePolygon(context, kSquare, 0.);
    ASSERT_TRUE( bool(square) );
    const RectD squareRoD = square->getBoundingBox(kTime);
    ASSERT_GT(squareRoD.x1, 0.);
    ASSERT_GT(squareRoD.y1, 0.);
    RectD maskRoD;
    context->getMaskRegionOfDefinition(kTime, ViewIdx(0), &maskRoD);
    EXPECT_EQ(squareRoD.x1, maskRoD.x1);
    EXPECT_EQ(squareRoD.y1, maskRoD.y1);
    EXPECT_EQ(squareRoD.x2, maskRoD.x2);
    EXPECT_EQ(squareRoD.y2, maskRoD.y2);
}

// #2199: an effect that does not support render scale renders at full scale, then the result is downscaled. Its mix
// with its Bg input uses Bg rendered at the requested scale, upscaled first. When the RoD of Bg starts on an odd pixel,
// the upscaled Bg doesn't cover the first full-scale column of the render window, which was then read uninitialized.
// Here Bg (an opaque black Constant: its red channel is 0) starts at x = 251; at mipmap level 1, the render window
// starts at x = 125, i.e. 250 at full scale. (The test covers the read by the mix, applyMaskMix(), not the copy of the channels
// that the effect does not process: Roto processes all four.) The uninitialized memory may happen to be zero, so the
// test may pass without the fix; the ctest test TestsUninitializedUpscale runs it with the allocator filling new
// memory (MallocScribble on macOS, MALLOC_PERTURB_ on Linux), which makes it fail without the fix.
TEST_F(RotoRenderTest, FullScaleThenDownscaleBgStartsOnOddPixel)
{
    // an RGBA Bg, so that the Roto node is RGBA too (a Roto node drawing only alpha over an alpha-only Bg outputs alpha
    // only)
    NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg) );
    {
        KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") );
        KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") );
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") );
        KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
        ASSERT_TRUE(extent && bottomLeft && size && color);
        extent->setValueFromID("size", 0);
        bottomLeft->setValues(251., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        size->setValues(200., 400., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        color->setValues(0., 0., 0., 1., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    }
    const RectD bgRoD = regionOfDefinition(bg);
    ASSERT_EQ(251., bgRoD.x1);

    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
    ASSERT_TRUE( roto->connectInput(bg, 0) );
    roto->getEffectInstance()->setSupportsRenderScaleMaybe(EffectInstance::eSupportsNo);
    KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName("hostMix") );
    ASSERT_TRUE( bool(mix) );
    mix->setValue(0.5);

    // a window inside the RoD of the Roto node (100..451 x 50..450 at full scale), starting at x = 250 at full scale;
    // small, so that its temporary images often reuse freed memory, and MallocScribble fills them
    const RectI window(125, 50, 130, 60);
    const Alpha alpha( renderFrame(roto, 1, window) );
    for (int y = window.y1; y < window.y2; ++y) {
        for (int x = window.x1; x < window.x2; ++x) {
            // the red channels of the Roto node and of Bg (or nothing, at x = 250 at full scale) are 0
            ASSERT_EQ(0., alpha.firstChannelAt(x, y)) << "x=" << x << " y=" << y;
        }
    }
    EXPECT_GT(alpha.at(window.x1, window.y1), 0.); // the window was rendered
}

namespace {
// A Roto node over a Constant of background, drawing R, G, B and A, destroyed with the scope
NodePtr
makeRotoOverBackground(NatronTest::NodeScope& nodes,
                       const char* pluginID,
                       const double background[4])
{
    NodePtr bg = nodes.create(PLUGINID_OFX_CONSTANT);
    KnobColorPtr bgColor = bg ? std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") ) : KnobColorPtr();
    NodePtr roto = nodes.create(pluginID);
    if (!bgColor || !roto) {
        ADD_FAILURE() << "cannot make the nodes";

        return NodePtr();
    }
    bgColor->setValues(background[0], background[1], background[2], background[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
        KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
        if (knob) {
            knob->setValue(true);
        }
    }
    if ( !roto->connectInput(bg, 0) ) {
        ADD_FAILURE() << "cannot connect the background";
    }

    return roto;
}
} // anonymous namespace

// #2393: the color of a selected blending-mode shape, set from the panel of the node (to which the parameters of the
// selected shapes are slaved), is the color that the shape blends; the item's own values were copied, which still
// held the color it had when it was selected. After the shape is deselected, the shape's own color.
TEST_F(RotoRenderTest, BlendingModeColorOfASelectedShape)
{
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    roto->getRotoContext()->select(shape, RotoItem::eSelectionReasonOther);
    KnobColorPtr panelColor = std::dynamic_pointer_cast<KnobColor>( roto->getKnobByName("color") );
    ASSERT_TRUE( bool(panelColor) );
    const RectI window(0, 0, 500, 500);
    const double colors[2][3] = { { 1., 0.5, 0.25 }, { 0.5, 0.5, 0.5 } };
    for (const double * color : colors) {
        panelColor->setValues(color[0], color[1], color[2], ViewSpec::all(), eValueChangedReasonUserEdited);
        const Alpha image( renderFrame(roto, 0, window) );
        for (int c = 0; c < 3; ++c) {
            EXPECT_NEAR(background[c] * color[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c;
        }
    }
    // deselected: the color that the shape has then (RotoContext::deselectInternal() decides whether it keeps the
    // panel's), whatever it is
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    double color[3];
    shape->getColor(kTime, color);
    const Alpha image( renderFrame(roto, 0, window) );
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(background[c] * color[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << ", deselected";
    }
}

// #2393: a solid paint stroke with a blending mode changes the image under the stroke only, as a shape does.
TEST_F(RotoRenderTest, BlendingModeSolidStroke)
{
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    NodePtr rotoPaint = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTOPAINT, background);
    ASSERT_TRUE( bool(rotoPaint) );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Multiply", false);
    ASSERT_TRUE( bool(stroke) );
    for (int i = 0; i <= 20; ++i) {
        Point p;
        p.x = 100. + 15. * i;
        p.y = 250.;
        ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
    }
    stroke->setStrokeFinished();
    stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
    stroke->getBrushSizeKnob()->setValue(40.);
    stroke->getBrushHardnessKnob()->setValue(1.);
    stroke->setColor(kTime, 1., 0.5, 0.25);
    stroke->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    ASSERT_EQ( (int)eMergeMultiply, stroke->getCompositingOperator() );
    EXPECT_TRUE( bool( stroke->getBlendNode() ) );

    const Alpha image( renderFrame(rotoPaint, 0, RectI(0, 0, 500, 500)) );
    const double color[3] = { 1., 0.5, 0.25 };
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(background[c] * color[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << " under the stroke";
        EXPECT_NEAR(background[c], image.channelAt(250, 350, c), 1e-6) << "channel " << c << " away from it";
    }
}

// #2393: a blending mode applies inside the shape only, as in the reference host: (1 - a) B + a op(B, colour) on the
// four channels (the colour is opaque), where a is the alpha of the shape with its opacity, B the image below as the A
// input of the operator and the colour as its B input; B is unchanged outside the shape. The Merge of the shape used
// to apply op(colour a, B) over the whole image: a multiply shape turned everything outside it black. The expected
// values are the renders of the reference host (#2330, cases roto_bg_<mode>: colour (1, 0.5, 0.25), opacity 0.8, over
// (0.1, 0.2, 0.3), at the centre of the shape). Over and screen are not blending modes (Merge::isMaskable()); plus
// and exclusion merge the premultiplied shape, which gives the same values.
// soft-light is left out: its formula is that of openfx-misc's Merge plug-in.
TEST_F(RotoRenderTest, BlendingModeInsideShapeOnly)
{
    struct Mode
    {
        MergingFunctionEnum op;
        double rgba[4]; // at the centre of the shape
    };
    const Mode modes[] = {
        { eMergeColorBurn, { 0.82, 0.04, 0.06, 1. } },
        { eMergeColorDodge, { 0.82, 0.54, 0.345714, 1. } },
        { eMergeDifference, { 0.74, 0.28, 0.1, 0.2 } },
        { eMergeExclusion, { 0.74, 0.44, 0.38, 0.2 } },
        { eMergeFrom, { 0.74, 0.28, 0.02, 0.2 } },
        { eMergeHardLight, { 0.18, 0.2, 0.18, 1. } },
        { eMergeMax, { 0.82, 0.44, 0.3, 1. } },
        { eMergeMin, { 0.1, 0.2, 0.26, 1. } },
        { eMergeMinus, { -0.7, -0.2, 0.1, 0.2 } },
        { eMergeMultiply, { 0.1, 0.12, 0.12, 1. } },
        { eMergeOver, { 0.82, 0.44, 0.26, 1. } },
        { eMergeOverlay, { 0.82, 0.2, 0.18, 1. } },
        { eMergePlus, { 0.9, 0.6, 0.5, 1.8 } },
        { eMergeScreen, { 0.82, 0.52, 0.44, 1. } },
    };
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    const double shapeColor[3] = { 1., 0.5, 0.25 };
    const double opacity = 0.8;
    const RectI window(0, 0, 500, 500);

    for (const Mode& mode : modes) {
        const std::string name = Merge::getOperatorString(mode.op);
        NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
        ASSERT_TRUE( bool(bg) );
        KnobColorPtr bgColor = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
        ASSERT_TRUE( bool(bgColor) );
        bgColor->setValues(background[0], background[1], background[2], background[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);

        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
            ASSERT_TRUE( bool(knob) ) << process;
            knob->setValue(true);
        }
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setColor(kTime, shapeColor[0], shapeColor[1], shapeColor[2]);
        shape->setOpacity(opacity, kTime);
        // as from the panel, which also rebuilds the tree of the RotoPaint node
        shape->getOperatorKnob()->setValue( (int)mode.op, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        ASSERT_EQ( (int)mode.op, shape->getCompositingOperator() ) << name;
        // plus and exclusion, linear in A, need no blending nodes
        EXPECT_EQ( Merge::isMaskable(mode.op) && (mode.op != eMergePlus) && (mode.op != eMergeExclusion), bool( shape->getBlendNode() ) ) << name;

        const Alpha image( renderFrame(roto, 0, window) );
        for (int c = 0; c < 4; ++c) {
            EXPECT_NEAR(mode.rgba[c], image.channelAt(250, 250, c), 1e-5) << name << ", channel " << c << " inside";
            EXPECT_NEAR(background[c], image.channelAt(50, 50, c), 1e-6) << name << ", channel " << c << " outside";
        }
    }
}

namespace {
// The project format, set to format, then given back with its auto-set when the test ends: the next tests render in the
// default format
struct ProjectFormatScope
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    Format saved;
    const bool autoSet = project->isAutoSetProjectFormatEnabled();
    explicit ProjectFormatScope(const Format& format)
    {
        project->getProjectDefaultFormat(&saved);
        // setOrAddProjectFormat() changes the format only if it may be auto-set, and disables the auto-set
        project->setAutoSetProjectFormatEnabled(true);
        project->setOrAddProjectFormat(format);
    }

    ~ProjectFormatScope()
    {
        project->setAutoSetProjectFormatEnabled(true);
        project->setOrAddProjectFormat(saved);
        project->setAutoSetProjectFormatEnabled(autoSet);
    }
};
} // anonymous namespace

// #2449: a blending-mode shape that reaches past the project format, over a background that is larger (overscan),
// blends the image there with its colour too. The colour of the shape (a Constant node, RotoDrawableItem::createBlendNodes())
// had the project format as its region of definition: outside it, the colour was 0, and a multiply shape turned that
// part of the image black. A 200x200 project, a 500x500 background and a multiply square from 100 to 400.
TEST_F(RotoRenderTest, BlendingModeOutsideTheProjectFormat)
{
    ProjectFormatScope projectFormat( Format(0, 0, 200, 200, "A1Overscan", 1.) );
    {
        Format f;
        projectFormat.project->getProjectDefaultFormat(&f);
        ASSERT_EQ( 200, f.width() );
        ASSERT_EQ( 200, f.height() );
    }
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(roto) );
    NodePtr bg = roto->getInput(0);
    ASSERT_TRUE( bool(bg) );
    KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") );
    KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") );
    ASSERT_TRUE(extent && bottomLeft && size);
    extent->setValueFromID("size", 0);
    bottomLeft->setValues(0., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    size->setValues(500., 500., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    // the output past the format, which Clip To Format (the default, #2330) would clip
    KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("clipType") );
    ASSERT_TRUE( bool(clipType) );
    clipType->setValueFromID("none", 0);
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    const double shapeColor[3] = { 1., 0.5, 0.25 };
    shape->setColor(kTime, shapeColor[0], shapeColor[1], shapeColor[2]);
    shape->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    ASSERT_TRUE( bool( shape->getBlendNode() ) );

    const Alpha image( renderFrame(roto, 0, RectI(0, 0, 500, 500)) );
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(background[c] * shapeColor[c], image.channelAt(150, 150, c), 1e-5) << "channel " << c << " inside the format";
        EXPECT_NEAR(background[c] * shapeColor[c], image.channelAt(300, 300, c), 1e-5) << "channel " << c << " outside the format";
        EXPECT_NEAR(background[c], image.channelAt(450, 450, c), 1e-6) << "channel " << c << " outside the shape";
    }
    // #2442: the colour and its blend are computed in the bounding box of the shape only, not in the whole image
    const RectD bbox = shape->getBoundingBox(kTime);
    for ( const NodePtr& node : { shape->getColorNode(), shape->getBlendNode() } ) {
        RectD rod;
        ASSERT_EQ( eStatusOK, node->getEffectInstance()->getRegionOfDefinition_public(node->getHashValue(), kTime, RenderScale::identity,
                                                                                      ViewIdx(0), &rod, nullptr) );
        EXPECT_NEAR(bbox.x1, rod.x1, 1.) << node->getScriptName();
        EXPECT_NEAR(bbox.y1, rod.y1, 1.) << node->getScriptName();
        EXPECT_NEAR(bbox.x2, rod.x2, 1.) << node->getScriptName();
        EXPECT_NEAR(bbox.y2, rod.y2, 1.) << node->getScriptName();
    }

    // a multiply shape that covers the project format: its colour has its bounding box too, not the RoD of the image
    // below it (#2902, see BlendingModeShapeCoveringTheFormatOverASmallerImage)
    BezierPtr large = makePolygon(roto->getRotoContext(), { {-50., -50.}, {550., -50.}, {550., 550.}, {-50., 550.} }, 0.);
    ASSERT_TRUE( bool(large) );
    large->setColor(kTime, 0.5, 0.5, 0.5);
    large->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    ASSERT_TRUE( bool( large->getColorNode() ) );
    {
        const NodePtr color = large->getColorNode();
        RectD rod;
        ASSERT_EQ( eStatusOK, color->getEffectInstance()->getRegionOfDefinition_public(color->getHashValue(), kTime, RenderScale::identity,
                                                                                       ViewIdx(0), &rod, nullptr) );
        const RectD largeBox = large->getBoundingBox(kTime);
        EXPECT_NEAR(largeBox.x1, rod.x1, 1.);
        EXPECT_NEAR(largeBox.y1, rod.y1, 1.);
        EXPECT_NEAR(largeBox.x2, rod.x2, 1.);
        EXPECT_NEAR(largeBox.y2, rod.y2, 1.);
    }
    const Alpha both( renderFrame(roto, 0, RectI(0, 0, 500, 500)) );
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(background[c] * shapeColor[c] * 0.5, both.channelAt(300, 300, c), 1e-5) << "channel " << c << " both shapes, outside the format";
        EXPECT_NEAR(background[c] * 0.5, both.channelAt(450, 450, c), 1e-5) << "channel " << c << " the large shape only";
    }
}

// #2902: a blending-mode shape that covers the project format takes the region of its colour from its own bounding box,
// as any other blending-mode shape, not from the image below it: where that image is smaller than the shape, the shape
// still blends its colour with the transparent background (max: op(0, colour) = colour). Before, the colour of a
// shape that covered the format had the region of the image below, so the shape rendered 0 outside that image, while a
// shape just inside the format rendered its colour there. A 200x200 project, a grey 100x100 background, a red max
// rectangle that covers the format, and one just inside it.
TEST_F(RotoRenderTest, BlendingModeShapeCoveringTheFormatOverASmallerImage)
{
    ProjectFormatScope projectFormat( Format(0, 0, 200, 200, "A1Square", 1.) );
    const double background[4] = { 0.5, 0.5, 0.5, 1. };
    const struct
    {
        const char* name;
        double x1, y1, x2, y2;
    } cases[] = {
        { "covers the format", -10., -10., 210., 210. },
        { "inside the format", 1., 1., 199., 199. },
    };
    for (const auto& box : cases) {
        SCOPED_TRACE(box.name);
        NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
        ASSERT_TRUE( bool(roto) );
        NodePtr bg = roto->getInput(0);
        ASSERT_TRUE( bool(bg) );
        KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") );
        KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") );
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") );
        ASSERT_TRUE(extent && bottomLeft && size);
        extent->setValueFromID("size", 0);
        bottomLeft->setValues(0., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        size->setValues(100., 100., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        BezierPtr shape = makePolygon(roto->getRotoContext(),
        { {box.x1, box.y2}, {box.x2, box.y2}, {box.x2, box.y1}, {box.x1, box.y1} }, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setColor(kTime, 1., 0., 0.);
        shape->getOperatorKnob()->setValue( (int)eMergeMax, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        ASSERT_TRUE( bool( shape->getBlendNode() ) );

        const Alpha image( renderFrame(roto, 0, RectI(0, 0, 200, 200)) );
        const double outsideTheBackground[4] = { 1., 0., 0., 1. }; // max(0, colour)
        const double overTheBackground[4] = { 1., 0.5, 0.5, 1. };  // max(0.5, colour)
        for (int c = 0; c < 4; ++c) {
            EXPECT_NEAR(outsideTheBackground[c], image.channelAt(150, 150, c), 1e-5) << "channel " << c << " outside the background";
            EXPECT_NEAR(overTheBackground[c], image.channelAt(50, 50, c), 1e-5) << "channel " << c << " over the background";
        }
    }
}

namespace {
// The 60 px square from (20, 20) to (80, 80), a 10 px feather and the given fall-off curve and fall-off: the shapes of
// the reference-host comparison (#2330, cases roto_feather_10, roto_falloff_*)
BezierPtr
makeReferenceSquare(const NodePtr& roto,
                    RotoFeatherFallOffCurveEnum curve,
                    double fallOff)
{
    BezierPtr shape = makePolygon(roto->getRotoContext(), { {20., 20.}, {80., 20.}, {80., 80.}, {20., 80.} }, 10.);

    if (shape) {
        setFallOffCurve(shape, curve);
        shape->getFeatherFallOffKnob()->setValueAtTime(kTime, fallOff, ViewSpec::all(), 0);
    }

    return shape;
}

// The Bezier1 shape of the Roto1 node of the loaded project
BezierPtr
loadedShape(const ProjectPtr& project)
{
    NodePtr roto = project->getNodeByName("Roto1");

    return roto ? std::dynamic_pointer_cast<Bezier>( roto->getRotoContext()->getItemByName("Bezier1") ) : BezierPtr();
}

// Copies Tests/data/RotoFeather-2.5.ntp to dir/name, with the version of Natron that saved it set to 2.minor
bool
copyFeatherProject(const QString& dir,
                   const QString& name,
                   int minor)
{
    QFile in( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/RotoFeather-2.5.ntp") );
    QFile out(dir + name);
    if ( !in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly) ) {
        return false;
    }
    QByteArray text = in.readAll();
    text.replace( "<VersionMinor>5</VersionMinor>", QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(minor).toUtf8() );

    return out.write(text) == text.size();
}
} // anonymous namespace

// #2394: the feather ramp, its fall-off curves and the fall-off as their exponent, as the reference host renders
// them: the alpha across the left side of the square (row 50, x = 10 to 19: from 0.5 to 9.5 px from the outer edge
// of the feather), in the renders of that host (#2330, and the same scene with each curve and fall-off).
TEST_F(RotoRenderTest, FeatherFallOffCurvesMatchReferenceHost)
{
    struct Case
    {
        RotoFeatherFallOffCurveEnum curve;
        double fallOff;
        double alpha[10];
    };
    const Case cases[] = {
        { eRotoFeatherFallOffCurveLinear, 1., { 0.05, 0.15, 0.25, 0.35, 0.45, 0.55, 0.65, 0.75, 0.85, 0.95 } },
        { eRotoFeatherFallOffCurveLinear, 2., { 0.0025, 0.0225, 0.0625, 0.1225, 0.2025, 0.3025, 0.4225, 0.5625, 0.7225, 0.9025 } },
        { eRotoFeatherFallOffCurveLinear, 0.5, { 0.223607, 0.387298, 0.5, 0.591608, 0.670820, 0.741620, 0.806226, 0.866025, 0.921955, 0.974679 } },
        { eRotoFeatherFallOffCurveEaseIn, 1., { 0.0025, 0.0225, 0.0625, 0.1225, 0.2025, 0.3025, 0.4225, 0.5625, 0.7225, 0.9025 } },
        { eRotoFeatherFallOffCurveEaseIn, 2., { 0.000006, 0.000506, 0.003906, 0.015006, 0.041006, 0.091506, 0.178506, 0.316406, 0.522006, 0.814507 } },
        { eRotoFeatherFallOffCurveEaseOut, 1., { 0.0975, 0.2775, 0.4375, 0.5775, 0.6975, 0.7975, 0.8775, 0.9375, 0.9775, 0.9975 } },
        { eRotoFeatherFallOffCurveEaseOut, 2., { 0.009506, 0.077006, 0.191406, 0.333506, 0.486506, 0.636006, 0.770006, 0.878906, 0.955506, 0.995006 } },
        { eRotoFeatherFallOffCurveSmooth, 1., { 0.00725, 0.06075, 0.15625, 0.28175, 0.42525, 0.57475, 0.71825, 0.84375, 0.93925, 0.99275 } },
        { eRotoFeatherFallOffCurveSmooth, 2., { 0.000053, 0.003691, 0.024414, 0.079383, 0.180838, 0.330338, 0.515883, 0.711914, 0.882191, 0.985553 } },
    };

    for (const Case& c : cases) {
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        ASSERT_TRUE( bool( makeReferenceSquare(roto, c.curve, c.fallOff) ) );
        const Alpha alpha( renderFrame(roto) );
        for (int x = 10; x < 20; ++x) {
            EXPECT_NEAR(c.alpha[x - 10], alpha.at(x, 50), 2e-6) << "curve " << c.curve << ", fall-off " << c.fallOff << ", x=" << x;
        }
        EXPECT_EQ( 0., alpha.at(9, 50) );
        EXPECT_EQ( 1., alpha.at(20, 50) );
    }
}

// #2394: at a convex corner, the feather is bevelled, as in the reference host: the lines of equal alpha join the two
// sides with a straight line, instead of a rounded arc (Natron 2.5). The renders of that host (case roto_feather_10)
// are, to 1e-6, 1 - (dx + dy) / 10 at the distances dx, dy from the sides near the corner (20, 20).
TEST_F(RotoRenderTest, FeatherCornerIsBevelled)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makeReferenceSquare(roto, eRotoFeatherFallOffCurveLinear, 1.) ) );
    const Alpha alpha( renderFrame(roto) );

    for (int y = 5; y < 25; ++y) {
        for (int x = 5; x < 25; ++x) {
            const double dx = std::max(20. - (x + 0.5), 0.);
            const double dy = std::max(20. - (y + 0.5), 0.);
            EXPECT_NEAR(std::max(1. - (dx + dy) / 10., 0.), alpha.at(x, y), 2e-6) << "x=" << x << " y=" << y;
        }
    }
}

namespace {
// #2428: the largest difference, over the box from (90, 90) to (410, 410), between the alpha of a polygon with the
// Linear fall-off curve and the given feather points, and the alpha of the same polygon drawn the other way round
// (from the same first point), each in a Roto node made by makeRoto; where is the pixel where it is reached, and alpha
// the alpha of the polygon.
double
largestDifferenceWithReversed(const std::function<NodePtr()>& makeRoto,
                              const std::vector<XY>& points,
                              const std::vector<XY>& feather,
                              std::unique_ptr<Alpha>* alpha,
                              std::string* where,
                              double featherDistance = 0.)
{
    std::vector<XY> reversedPoints(1, points[0]);
    reversedPoints.insert( reversedPoints.end(), points.rbegin(), std::prev( points.rend() ) );
    std::vector<XY> reversedFeather(1, feather[0]);
    reversedFeather.insert( reversedFeather.end(), feather.rbegin(), std::prev( feather.rend() ) );
    NodePtr roto = makeRoto();
    NodePtr reversedRoto = makeRoto();
    if (!roto || !reversedRoto) {
        ADD_FAILURE() << "makeRoto() failed";

        return 1.;
    }
    BezierPtr shape = makePolygon(roto->getRotoContext(), points, featherDistance, feather);
    BezierPtr reversed = makePolygon(reversedRoto->getRotoContext(), reversedPoints, featherDistance, reversedFeather);
    if (!shape || !reversed) {
        ADD_FAILURE() << "makePolygon() failed";

        return 1.;
    }
    setFallOffCurve(shape, eRotoFeatherFallOffCurveLinear);
    setFallOffCurve(reversed, eRotoFeatherFallOffCurveLinear);
    alpha->reset( new Alpha( renderFrame(roto) ) );
    const Alpha reversedAlpha( renderFrame(reversedRoto) );
    double largest = 0.;
    for (int y = 90; y < 410; ++y) {
        for (int x = 90; x < 410; ++x) {
            const double d = std::abs( reversedAlpha.at(x, y) - (*alpha)->at(x, y) );
            if (d > largest) {
                largest = d;
                *where = "x=" + std::to_string(x) + " y=" + std::to_string(y);
            }
        }
    }

    return largest;
}
} // anonymous namespace

// #2428: the feather ramp of a polygon is the same whichever way the polygon goes. The ramp of each side was two
// triangles, split along a diagonal of the quadrilateral between the side and its feather segment, which changed with
// the direction wherever the feather segment is not parallel to the side; it is now the bilinear patch of the four
// points, where the point s(u) + v (f(u) - s(u)) of the side s and the feather segment f has the alpha 1 - v.
// - A feather that crosses the shape, outside at one end of each side and inside at the other: the two directions were
//   up to 0.93 apart, near where the feather crosses a side.
// - Feather points all outside, dragged by uneven amounts: up to 0.009 apart.
TEST_F(RotoRenderTest, FeatherRampDoesNotDependOnTheDirection)
{
    const auto make = [this]() {
        return makeRoto();
    };
    const std::vector<XY> square = { {150., 150.}, {350., 150.}, {350., 350.}, {150., 350.} };
    {
        SCOPED_TRACE("crossing");
        std::unique_ptr<Alpha> alpha;
        std::string where;
        const std::vector<XY> feather = { {100., 100.}, {300., 200.}, {400., 400.}, {200., 300.} };
        EXPECT_LE(largestDifferenceWithReversed(make, square, feather, &alpha, &where), 1e-5) << "at " << where;
        // the feather crosses the bottom side at (200, 150): a ramp on both sides of it
        EXPECT_GT(alpha->at(190, 148), 0.5);
        EXPECT_LT(alpha->at(240, 151), 0.5);
    }
    {
        SCOPED_TRACE("uneven outward feather");
        std::unique_ptr<Alpha> alpha;
        std::string where;
        const std::vector<XY> feather = { {100., 100.}, {400., 100.}, {475., 475.}, {100., 400.} };
        EXPECT_LE(largestDifferenceWithReversed(make, square, feather, &alpha, &where), 1e-5) << "at " << where;
        // below the bottom side, the point of the patch at v is at y = 150 - 50 v, whatever u: the alpha at the centre
        // (x + 0.5, y + 0.5) of a pixel is 1 - v = (y + 0.5 - 100) / 50
        for (int y = 101; y < 150; y += 12) {
            EXPECT_NEAR( (y + 0.5 - 100.) / 50., alpha->at(250, y), 1e-5 ) << "y=" << y;
        }
    }
    {
        // each side crosses the shape off its middle, which is inside the shape, with a feather distance: the corners
        // (150, 150) and (350, 350), where the feather is outside at both ends that meet, are bevelled outside the
        // shape, in the wedges between the moved feather segments (about 1 - 27.6 / 40.8 at (130, 130) and (369, 369)).
        // Their side was that of the middles of the segments, inside, which left them out: alpha 0 there
        SCOPED_TRACE("asymmetric crossing with a feather distance");
        std::unique_ptr<Alpha> alpha;
        std::string where;
        const std::vector<XY> feather = { {120., 120.}, {300., 220.}, {380., 380.}, {200., 300.} };
        EXPECT_LE(largestDifferenceWithReversed(make, square, feather, &alpha, &where, 5.), 1e-5) << "at " << where;
        EXPECT_GT(alpha->at(130, 130), 0.2);
        EXPECT_GT(alpha->at(369, 369), 0.2);
    }
    {
        // a concave shape (a notch from the top down to (250, 250)) whose bottom side's feather crosses it, from
        // (50, 100) outside to (345, 340) inside, through the notch: the ramp of that side on its inner side lies over
        // the notch, outside the shape, which it set with the outward rule, and inside the shape beside the notch,
        // where the side, outward as a whole, left alpha 1. The notch keeps the ramp of its own sides (none here:
        // alpha 0), and the inside ramps down under the feather, as in the reference render of this case
        // (TestRotoParity's feather_points_concave_notch, the same shape at a fifth of the size)
        SCOPED_TRACE("concave shape, crossing feather");
        const std::vector<XY> notched = { {150., 150.}, {350., 150.}, {350., 350.}, {250., 250.}, {150., 350.} };
        std::unique_ptr<Alpha> alpha;
        std::string where;
        const std::vector<XY> feather = { {50., 100.}, {345., 340.}, {350., 350.}, {250., 250.}, {150., 350.} };
        EXPECT_LE(largestDifferenceWithReversed(make, notched, feather, &alpha, &where), 1e-5) << "at " << where;
        EXPECT_EQ( 0., alpha->at(255, 259) ) << "in the notch, under the feather segment";
        EXPECT_GT(alpha->at(300, 200), 0.) << "inside the shape, on the inner half of the patch";
        EXPECT_LT(alpha->at(280, 190), 0.9) << "inside the shape, under the inward feather beside the notch";
    }
}

// #2394: a new shape, also one made by a Python script, has the Linear fall-off curve.
TEST_F(RotoRenderTest, NewShapeHasLinearFallOffCurve)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 10.);
    ASSERT_TRUE( bool(shape) );
    EXPECT_EQ( eRotoFeatherFallOffCurveLinear, shape->getFeatherFallOffCurve(kTime) );
    EXPECT_EQ( (int)eRotoFeatherFallOffCurveLinear, shape->getFeatherFallOffCurveKnob()->getDefaultValue(0) );
    EXPECT_EQ( std::string("linear"), shape->getFeatherFallOffCurveKnob()->getActiveEntry().id );
}

// #2394: a project saved by Natron 2.5 (Tests/data/RotoFeather-2.5.ntp: the square with its feather points 50 px
// outward) opens with the Natron 2.5 fall-off curve, and renders the ramp it was made with; the same file with a 2.6
// header (as a development version of 2.6 saved it, before the fall-off curve existed) gets the default, Linear.
TEST_F(RotoRenderTest, ProjectWithoutFallOffCurve)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    for (int minor : { 5, 6 }) {
        SCOPED_TRACE(minor);
        const FeatherProfile& profile = kFeatherProfiles[(minor == 5) ? 1 : 0];
        const QString name = QString::fromUtf8("RotoFeather-2.%1.ntp").arg(minor);
        ASSERT_TRUE( copyFeatherProject(dir, name, 5) );
        if (minor == 6) {
            // saved by a development version of 2.6 before the fall-off curve existed: the project of 2.5 saved by
            // this version, its curve renamed, so that loading ignores it
            ASSERT_TRUE( project->loadProject(dir, name) );
            ASSERT_TRUE( project->saveProject(dir, name, 0, eProjectFileFormatText) );
            QByteArray text = NatronTest::readFile(dir + name);
            ASSERT_TRUE( text.contains("<Name>featherFallOffCurve</Name>") );
            text.replace( QByteArray("<Name>featherFallOffCurve</Name>"), QByteArray("<Name>notInNatron26dev</Name>") );
            ASSERT_TRUE( NatronTest::writeFile(dir + name, text) );
        }
        ASSERT_TRUE( project->loadProject(dir, name) );
        BezierPtr shape = loadedShape(project);
        ASSERT_TRUE( bool(shape) );
        EXPECT_EQ( profile.curve, shape->getFeatherFallOffCurve(kTime) );
        EXPECT_EQ( 0., shape->getFeatherDistance(kTime) );

        const Alpha alpha( renderFrame( project->getNodeByName("Roto1") ) );
        for (int x = 50; x < 100; ++x) {
            EXPECT_NEAR(featherRamp(profile, 100. - (x + 0.5), 50.), alpha.at(x, 250), profile.tolerance) << "x=" << x;
        }
    }
}

// #2394: the fall-off curve that a project saved is kept, whichever version of Natron saved the project: here a Linear
// shape and a Natron 2.5 shape saved by 2.6, also with the version of the project set to 2.5.
TEST_F(RotoRenderTest, SavedFallOffCurveIsKept)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        // not in _nodes: loading the project below destroys it
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 10.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName("Bezier1");
        setFallOffCurve(shape, profile.curve);
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("saved.ntp"), false, false, 0, 0, eProjectFileFormatText) );

        // as saved by 2.6, then by 2.5
        QFile file( dir + QString::fromUtf8("saved.ntp") );
        ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
        QByteArray text = file.readAll();
        file.close();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("saved.ntp") ) );
        ASSERT_TRUE( bool( loadedShape(project) ) );
        EXPECT_EQ( profile.curve, loadedShape(project)->getFeatherFallOffCurve(kTime) );

        const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
        ASSERT_TRUE( text.contains(minor) );
        text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
        QFile saved25( dir + QString::fromUtf8("saved-2.5.ntp") );
        ASSERT_TRUE( saved25.open(QIODevice::WriteOnly) );
        ASSERT_EQ( text.size(), saved25.write(text) );
        saved25.close();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("saved-2.5.ntp") ) );
        ASSERT_TRUE( bool( loadedShape(project) ) );
        EXPECT_EQ( profile.curve, loadedShape(project)->getFeatherFallOffCurve(kTime) );
        project->resetProject();
    }
}

// The Life Time of a shape saved by Natron 2.0 to 2.3 loads as saved (#2871,
// https://github.com/NatronGitHub/Natron/issues/2871). Those versions had the options Single, From start, To end and
// Custom; 2.4 put All first, so that the saved index of every option is one less than today's. Restored by index, a
// "Custom" shape loaded as "To end" and a "Single" one as "All": the menus of a shape are now restored by their saved
// option (RotoDrawableItem::load()). The project is one saved by this version, with the indices and the version of
// Natron 2.3 (Natron-Tests' integration/TestMergeMatte/issue1648.ntp, by Natron 2.0.5, saves the same Life Time).
TEST_F(RotoRenderTest, LifeTimeOfNatron23ProjectIsKept)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // not in _nodes: loading the project below destroys it
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    roto->setScriptName("Roto1");
    const char* const names[] = { "Bezier1", "Bezier2" };
    const int lifeTimes[] = { 4, 1 }; // Custom, Single (indices of this version)
    const char* const labels[] = { "Custom", "Single" };
    for (int i = 0; i < 2; ++i) {
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 10.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName(names[i]);
        KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( shape->getKnobByName("lifeTime") );
        ASSERT_TRUE( bool(lifeTime) );
        lifeTime->setValue(lifeTimes[i]);
        ASSERT_EQ( std::string(labels[i]), lifeTime->getEntry( lifeTime->getValue() ).id );
    }
    roto.reset();
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("saved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile file( dir + QString::fromUtf8("saved.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QString text = QString::fromUtf8( file.readAll() );
    file.close();

    // as Natron 2.3 saved it: each Life Time one index lower, with its option, and the version 2.3 (the knob of each
    // shape: no <Name> between its name and its option)
    for (int i = 0; i < 2; ++i) {
        const QRegularExpression item( QString::fromUtf8("(<Name>lifeTime</Name>(?:(?!<Name>).)*?<Value>)%1(</Value>(?:(?!<Name>).)*?<ChoiceLabel>%2</ChoiceLabel>)")
                                       .arg(lifeTimes[i]).arg( QString::fromUtf8(labels[i]) ),
                                       QRegularExpression::DotMatchesEverythingOption );
        const QRegularExpressionMatch match = item.match(text);
        ASSERT_TRUE( match.hasMatch() ) << labels[i] << ": " << text.toStdString();
        text.replace( match.capturedStart(), match.capturedLength(), match.captured(1) + QString::number(lifeTimes[i] - 1) + match.captured(2) );
    }
    const QString minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR);
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QString::fromUtf8("<VersionMinor>3</VersionMinor>") );
    QFile saved23( dir + QString::fromUtf8("saved-2.3.ntp") );
    ASSERT_TRUE( saved23.open(QIODevice::WriteOnly) );
    const QByteArray bytes = text.toUtf8();
    ASSERT_EQ( bytes.size(), saved23.write(bytes) );
    saved23.close();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("saved-2.3.ntp") ) );
    roto = project->getNodeByName("Roto1");
    ASSERT_TRUE( bool(roto) );
    for (int i = 0; i < 2; ++i) {
        RotoDrawableItemPtr shape = std::dynamic_pointer_cast<RotoDrawableItem>( roto->getRotoContext()->getItemByName(names[i]) );
        ASSERT_TRUE( bool(shape) ) << names[i];
        KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( shape->getKnobByName("lifeTime") );
        ASSERT_TRUE( bool(lifeTime) );
        EXPECT_EQ( lifeTimes[i], lifeTime->getValue() ) << names[i];
        EXPECT_EQ( std::string(labels[i]), lifeTime->getEntry( lifeTime->getValue() ).id ) << names[i];
    }
    roto.reset();
    project->resetProject();
}

// #2397: a negative feather distance puts the feather inside the shape, as in the reference host (case
// roto_feather_neg, and the same scene with other curves and fall-offs): transparent at the shape, opaque at that
// distance inside, with the lines of equal alpha meeting at the corners: min(dx, dy) / 10 at the distances dx, dy
// inside from the sides. The Feather parameter used to have a minimum of 0.
TEST_F(RotoRenderTest, NegativeFeatherDistanceIsInward)
{
    struct Case
    {
        RotoFeatherFallOffCurveEnum curve;
        double fallOff;
        double alpha[10]; // row 50, x = 20 to 29
    };
    const Case cases[] = {
        { eRotoFeatherFallOffCurveLinear, 1., { 0.05, 0.15, 0.25, 0.35, 0.45, 0.55, 0.65, 0.75, 0.85, 0.95 } },
        { eRotoFeatherFallOffCurveLinear, 2., { 0.0025, 0.0225, 0.0625, 0.1225, 0.2025, 0.3025, 0.4225, 0.5625, 0.7225, 0.9025 } },
        { eRotoFeatherFallOffCurveSmooth, 2., { 0.000053, 0.003691, 0.024414, 0.079383, 0.180838, 0.330338, 0.515883, 0.711914, 0.882191, 0.985553 } },
    };

    for (const Case& c : cases) {
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makeReferenceSquare(roto, c.curve, c.fallOff);
        ASSERT_TRUE( bool(shape) );
        // (makeReferenceSquare() deselected the shape)
        shape->getFeatherKnob()->setValueAtTime(kTime, -10., ViewSpec::all(), 0);
        ASSERT_EQ( -10., shape->getFeatherDistance(kTime) );
        // the panel of the node takes it too
        KnobDoublePtr panelFeather = std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName("feather") );
        ASSERT_TRUE( bool(panelFeather) );
        panelFeather->setValue(-10.);
        EXPECT_EQ( -10., panelFeather->getValue() );
        const RectD rod = regionOfDefinition(roto);
        EXPECT_LE(rod.x1, 20.);
        EXPECT_GE(rod.x2, 80.);
        const Alpha alpha( renderFrame(roto) );
        for (int x = 20; x < 30; ++x) {
            EXPECT_NEAR(c.alpha[x - 20], alpha.at(x, 50), 2e-6) << "curve " << c.curve << ", fall-off " << c.fallOff << ", x=" << x;
        }
        EXPECT_EQ( 0., alpha.at(19, 50) );
        EXPECT_EQ( 1., alpha.at(30, 50) );
        if ( (c.curve == eRotoFeatherFallOffCurveLinear) && (c.fallOff == 1.) ) {
            for (int y = 15; y < 45; ++y) {
                for (int x = 15; x < 45; ++x) {
                    const double dx = x + 0.5 - 20.;
                    const double dy = y + 0.5 - 20.;
                    const double expected = (dx < 0. || dy < 0.) ? 0. : std::min(std::min(dx, dy) / 10., 1.);
                    EXPECT_NEAR(expected, alpha.at(x, y), 2e-6) << "x=" << x << " y=" << y;
                }
            }
        }
    }

    // and with the Natron 2.5 curve, the feather of that version, inward
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeReferenceSquare(roto, eRotoFeatherFallOffCurveNatron25, 1.);
    ASSERT_TRUE( bool(shape) );
    shape->getFeatherKnob()->setValueAtTime(kTime, -10., ViewSpec::all(), 0);
    const Alpha alpha( renderFrame(roto) );
    EXPECT_EQ( 0., alpha.at(19, 50) );
    EXPECT_LT( alpha.at(21, 50), 0.1 );
    EXPECT_GT( alpha.at(28, 50), alpha.at(23, 50) );
    EXPECT_EQ( 1., alpha.at(35, 50) );
}

// #2415: RotoContext::makeEllipse() (Python's Roto.createEllipse()) makes a circle: its tangents are at
// 4/3 (sqrt(2) - 1) of the radius, as those of the viewer's ellipse tool, and as the reference host's circle (case
// tool_ellipse); they were at half the radius, 2.8 % inside the circle at 45 degrees. Not from its centre, (x, y) is
// the top-left corner of the square that encloses it: the shape was not an ellipse.
TEST_F(RotoRenderTest, EllipseIsACircle)
{
    // x, y, left tangent, right tangent of the 4 points of the circle of centre (50, 50) and radius 30
    const double expected[4][6] = {
        { 50., 20., 33.431, 20., 66.569, 20. },
        { 80., 50., 80., 33.431, 80., 66.569 },
        { 50., 80., 66.569, 80., 33.431, 80. },
        { 20., 50., 20., 66.569, 20., 33.431 },
    };

    for (bool fromCenter : { true, false }) {
        SCOPED_TRACE(fromCenter ? "from the centre" : "from the corner");
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        const BezierPtr circle = fromCenter ? roto->getRotoContext()->makeEllipse(50., 50., 60., true, kTime) :
                                 roto->getRotoContext()->makeEllipse(20., 80., 60., false, kTime);
        ASSERT_TRUE( bool(circle) );
        ASSERT_EQ( 4, circle->getControlPointsCount() );
        for (int i = 0; i < 4; ++i) {
            const BezierCPPtr cp = circle->getControlPointAtIndex(i);
            ASSERT_TRUE( bool(cp) );
            double values[6];
            cp->getPositionAtTime(false, kTime, ViewIdx(0), &values[0], &values[1]);
            cp->getLeftBezierPointAtTime(false, kTime, ViewIdx(0), &values[2], &values[3]);
            cp->getRightBezierPointAtTime(false, kTime, ViewIdx(0), &values[4], &values[5]);
            for (int k = 0; k < 6; ++k) {
                EXPECT_NEAR(expected[i][k], values[k], 1e-3) << "point " << i << ", value " << k;
            }
        }
        // the centre of pixel (71, 70) is 29.7 px from the centre of the circle, at about 45 degrees: in the circle,
        // which half-radius tangents left out; the centre of (71, 71) is 30.4 px from it. The edge is antialiased
        // (#2395): the alpha is the part of the pixel in the circle, 0.828 for (71, 70) and (28, 29), 0.091 for (71, 71).
        circle->getFeatherKnob()->setValueAtTime(kTime, 0., ViewSpec::all(), 0);
        const Alpha alpha( renderFrame(roto) );
        EXPECT_NEAR( 0.828, alpha.at(71, 70), 0.03 );
        EXPECT_NEAR( 0.828, alpha.at(28, 29), 0.03 );
        EXPECT_NEAR( 0.091, alpha.at(71, 71), 0.03 );
        EXPECT_EQ( 1., alpha.at(50, 50) );
    }
}

// A feathered shape has no notch on its edge at a render scale (#2413, the case proxy_shape of Natron-Tests'
// TestRotoParity): the fill that tells which pixels are inside the shape is the polygon that the feather ramp starts
// from. It was the curves, which cairo flattens into another polygon: a pixel centre between the two was in neither
// the fill nor the ramp, which made its alpha the part of the pixel in the shape, about 0.46 instead of 1, on 8 pixels
// of the edge of this circle at 1/2 (and a few hundredths at scale 1).
TEST_F(RotoRenderTest, FeatheredEdgeHasNoNotchAtARenderScale)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    // the circle of centre (50, 50) and radius 30 of proxy_shape (x, y, left tangent, right tangent of its points, its
    // feather points the same), with a feather of 6
    const double points[4][6] = {
        { 50., 20., 33.431, 20., 66.569, 20. },
        { 80., 50., 80., 33.431, 80., 66.569 },
        { 50., 80., 66.569, 80., 33.431, 80. },
        { 20., 50., 20., 66.569, 20., 33.431 },
    };
    const BezierPtr circle = roto->getRotoContext()->makeBezier(points[0][0], points[0][1], kRotoBezierBaseName, kTime, false);
    ASSERT_TRUE( bool(circle) );
    for (int i = 1; i < 4; ++i) {
        circle->addControlPoint(points[i][0], points[i][1], kTime);
    }
    circle->setCurveFinished(true);
    for (int i = 0; i < 4; ++i) {
        for (bool feather : { false, true }) {
            const double* p = points[i];
            circle->setPointAtIndex(feather, i, kTime, p[0], p[1], p[2], p[3], p[4], p[5]);
        }
    }
    circle->getFeatherKnob()->setValueAtTime(kTime, 6., ViewSpec::all(), 0);
    // its alpha only, as the case
    for (const char * name : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
        KnobBoolPtr process = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(name) );
        ASSERT_TRUE( bool(process) ) << name;
        process->setValue(false);
    }
    for (unsigned int mipmapLevel : { 1u, 0u }) {
        SCOPED_TRACE(mipmapLevel);
        // the mask of the shape is cached, and a render at a scale would downscale the one of a render at a higher
        // scale (RotoDrawableItem::renderMaskFromStroke()): none is cached
        appPTR->clearAllCaches();
        appPTR->waitForCacheThreads();
        const Alpha alpha( renderFrame(roto, mipmapLevel) );
        const double pixel = 1 << mipmapLevel; // the size of a pixel at scale 1
        double lowest = 1.;
        int lowestX = 0, lowestY = 0;
        for (int y = 0; y < (int)(100 / pixel); ++y) {
            for (int x = 0; x < (int)(100 / pixel); ++x) {
                // the pixels whose centre is in the circle: opaque, or nearly on the edge, where the rest of the
                // pixel is in the feather, which starts at 1 there
                const double r = std::hypot( (x + 0.5) * pixel - 50., (y + 0.5) * pixel - 50. );
                if ( (r <= 30.) && (alpha.at(x, y) < lowest) ) {
                    lowest = alpha.at(x, y);
                    lowestX = x;
                    lowestY = y;
                }
            }
        }
        EXPECT_GE(lowest, 0.9) << "at (" << lowestX << ", " << lowestY << ")";
    }
}

// The edge of a shape without feather is that of its curves, even where the 50 points per segment that the feather
// ramp starts from are too few. On this arch, a single segment with long tangents closed by a straight side, the chord
// between two of those points is up to 1.5 px inside the curve, at its rightmost turn. While the fill that tells which
// pixels are inside came from those points and the antialiased fill from the curves, a pixel that the curve covered
// but whose centre was outside the chord had alpha 0 (a hole in the edge), and in the shape that is the rest of a box
// around the arch, a pixel outside its curve whose centre was inside its polygon had alpha 1 (a stray opaque pixel).
// The points are now sampled more densely where they are that far from the curves.
TEST_F(RotoRenderTest, LargeCurvedEdgeHasNoHoleAndNoStrayPixel)
{
    // the arch, from p0 to p3, clockwise: its inside is on the right of the curve
    const Point arch[4] = { {2600., 100.}, {40., 580.}, {5480., 580.}, {2920., 100.} };
    const auto archAt = [&](double t) {
        const double u = 1. - t;
        Point p;
        p.x = u * u * u * arch[0].x + 3. * u * u * t * arch[1].x + 3. * u * t * t * arch[2].x + t * t * t * arch[3].x;
        p.y = u * u * u * arch[0].y + 3. * u * u * t * arch[1].y + 3. * u * t * t * arch[2].y + t * t * t * arch[3].y;

        return p;
    };
    // x, y, left tangent and right tangent of each point; the straight sides have their tangents at their points
    const std::vector<std::array<double, 6> > theArch = {
        { arch[0].x, arch[0].y, arch[0].x, arch[0].y, arch[1].x, arch[1].y },
        { arch[3].x, arch[3].y, arch[2].x, arch[2].y, arch[3].x, arch[3].y },
    };
    const std::vector<std::array<double, 6> > restOfTheBox = {
        { arch[0].x, arch[0].y, arch[0].x, arch[0].y, arch[1].x, arch[1].y },
        { arch[3].x, arch[3].y, arch[2].x, arch[2].y, arch[3].x, arch[3].y },
        { 3700., 100., 3700., 100., 3700., 100. },
        { 3700., 500., 3700., 500., 3700., 500. },
        { 1850., 500., 1850., 500., 1850., 500. },
        { 1850., 100., 1850., 100., 1850., 100. },
    };
    // the largest distance between the curve and the chords of 50 points, near (3623.5, 325.1)
    const double tFarthest = 0.8061;
    const Point farthest = archAt(tFarthest);
    const RectI window( (int)farthest.x - 12, (int)farthest.y - 12, (int)farthest.x + 12, (int)farthest.y + 12 );
    // the curve near the window, densely
    std::vector<Point> curve;
    for (int i = 0; i <= 6000; ++i) {
        curve.push_back( archAt(tFarthest - 0.03 + 0.06 * i / 6000.) );
    }

    for (bool isArch : { true, false }) {
        SCOPED_TRACE(isArch ? "the arch" : "the rest of the box");
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        // the window is past the project format, which Clip To Format (the default, #2330) would clip
        KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("clipType") );
        ASSERT_TRUE( bool(clipType) );
        clipType->setValueFromID("none", 0);
        const std::vector<std::array<double, 6> >& points = isArch ? theArch : restOfTheBox;
        const BezierPtr shape = roto->getRotoContext()->makeBezier(points[0][0], points[0][1], kRotoBezierBaseName, kTime, false);
        ASSERT_TRUE( bool(shape) );
        for (std::size_t i = 1; i < points.size(); ++i) {
            shape->addControlPoint(points[i][0], points[i][1], kTime);
        }
        shape->setCurveFinished(true);
        for (std::size_t i = 0; i < points.size(); ++i) {
            for (bool feather : { false, true }) {
                const std::array<double, 6>& p = points[i];
                shape->setPointAtIndex(feather, (int)i, kTime, p[0], p[1], p[2], p[3], p[4], p[5]);
            }
        }
        shape->getFeatherKnob()->setValueAtTime(kTime, 0., ViewSpec::all(), 0);
        appPTR->clearAllCaches();
        appPTR->waitForCacheThreads();
        const Alpha alpha( renderFrame(roto, 0, window) );

        int checked = 0;
        for (int y = window.y1; y < window.y2; ++y) {
            for (int x = window.x1; x < window.x2; ++x) {
                // the point of the curve nearest to the pixel centre, and the side of the curve the centre is on
                const Point c = { x + 0.5, y + 0.5 };
                double distance = std::numeric_limits<double>::infinity();
                std::size_t nearest = 0;
                for (std::size_t k = 0; k + 1 < curve.size(); ++k) {
                    const double d = std::hypot(c.x - curve[k].x, c.y - curve[k].y);
                    if (d < distance) {
                        distance = d;
                        nearest = k;
                    }
                }
                if (distance < 0.75) { // the curve crosses the pixel, or nearly
                    continue;
                }
                const Point& q = curve[nearest];
                const Point& next = curve[nearest + 1];
                const bool inArch = (next.x - q.x) * (c.y - q.y) - (next.y - q.y) * (c.x - q.x) < 0.; // on the right
                ++checked;
                if (inArch == isArch) {
                    EXPECT_GE(alpha.at(x, y), 0.99) << "a hole at (" << x << ", " << y << "), " << distance << " px inside the curve";
                } else {
                    EXPECT_LE(alpha.at(x, y), 0.01) << "a stray pixel at (" << x << ", " << y << "), " << distance << " px outside the curve";
                }
            }
        }
        EXPECT_GT(checked, 400);
    }
}

// #2393: in a project saved by Natron 2.5, "from" (B - A, with A the premultiplied shape) was B - a colour everywhere,
// which is now "minus": loading the project makes it "minus", so that it renders as before. In a project saved by
// 2.6 it stays "from". The rules of 2.5 projects apply only while such a project loads: a shape made after the load
// gets the 2.6 defaults.
TEST_F(RotoRenderTest, FromBecomesMinusInA25Project)
{
    // the Blur stroke renders with CImgBlur, the Clone stroke with Transform, TimeOffset and FrameHold (#2559)
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_BLURCIMG, PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_TIMEOFFSET, PLUGINID_OFX_FRAMEHOLD }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    const double shapeColor[3] = { 1., 0.5, 0.25 };
    const double opacity = 0.8;
    {
        // not in _nodes: loading the project below destroys them
        NodePtr bg = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        ASSERT_TRUE( bool(bg) );
        KnobColorPtr bgColor = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
        ASSERT_TRUE( bool(bgColor) );
        bgColor->setValues(background[0], background[1], background[2], background[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
            ASSERT_TRUE( bool(knob) ) << process;
            knob->setValue(true);
        }
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName("Bezier1");
        shape->setColor(kTime, shapeColor[0], shapeColor[1], shapeColor[2]);
        shape->setOpacity(opacity, kTime);
        shape->getOperatorKnob()->setValue( (int)eMergeFrom, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        // strokes that merge an effect: their operator means what it meant in 2.5, from stays from
        for (RotoStrokeType type : { eRotoStrokeTypeBlur, eRotoStrokeTypeClone }) {
            RotoStrokeItemPtr stroke = roto->getRotoContext()->makeStroke(type, "Stroke", false);
            ASSERT_TRUE( bool(stroke) );
            stroke->setScriptName( (type == eRotoStrokeTypeBlur) ? "Blur1" : "Clone1" );
            Point p;
            // away from the pixels that the test reads
            p.x = 470.;
            p.y = 470.;
            ASSERT_TRUE( stroke->appendPoint( true, RotoPoint(p, 1., 0.) ) );
            stroke->setStrokeFinished();
            stroke->getOperatorKnob()->setValue( (int)eMergeFrom, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
            ASSERT_EQ( (int)eMergeFrom, stroke->getCompositingOperator() );
        }
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("from.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("from.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    QFile file25( dir + QString::fromUtf8("from-2.5.ntp") );
    ASSERT_TRUE( file25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), file25.write(text) );
    file25.close();

    // saved by 2.6: from
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("from.ntp") ) );
    ASSERT_TRUE( bool( loadedShape(project) ) );
    EXPECT_EQ( (int)eMergeFrom, loadedShape(project)->getCompositingOperator() );

    // saved by 2.5: minus, B - a colour inside the shape (2.5's from), B outside; the strokes keep from
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("from-2.5.ntp") ) );
    BezierPtr shape = loadedShape(project);
    ASSERT_TRUE( bool(shape) );
    EXPECT_EQ( (int)eMergeMinus, shape->getCompositingOperator() );
    for (const char * name : { "Blur1", "Clone1" }) {
        RotoDrawableItemPtr stroke = std::dynamic_pointer_cast<RotoDrawableItem>( project->getNodeByName("Roto1")->getRotoContext()->getItemByName(name) );
        ASSERT_TRUE( bool(stroke) ) << name;
        EXPECT_EQ( (int)eMergeFrom, stroke->getCompositingOperator() ) << name;
    }
    const Alpha image( renderFrame( project->getNodeByName("Roto1"), 0, RectI(0, 0, 500, 500) ) );
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(background[c] - opacity * shapeColor[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << " inside";
        EXPECT_NEAR(background[c], image.channelAt(50, 50, c), 1e-6) << "channel " << c << " outside";
    }
    EXPECT_NEAR(background[3] - opacity, image.at(250, 250), 1e-5);

    // after the load: a new shape gets the defaults of 2.6, and keeps from
    BezierPtr newShape = makePolygon(project->getNodeByName("Roto1")->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(newShape) );
    EXPECT_EQ( eRotoFeatherFallOffCurveLinear, newShape->getFeatherFallOffCurve(kTime) );
    newShape->getOperatorKnob()->setValue( (int)eMergeFrom, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    EXPECT_EQ( (int)eMergeFrom, newShape->getCompositingOperator() );
    project->resetProject();
}

// The items of a copy (the clipboard) of Natron 2.5, whose nodes have the archive of Natron 2.5 in a project of Natron
// 2.6, render as in a project of Natron 2.5 (FromBecomesMinusInA25Project, the tests of the Natron 2.5 fall-off curve
// and brush): a closed shape gets the Natron 2.5 fall-off curve and from becomes minus, an open shape the Natron 2.5
// fall-off curve (painted as Natron 2.5 painted it, usesNatron25Brush()), a stroke the Natron 2.5 brush. So do the
// shapes that the script of a PyPlug exported by Natron 2.5 (exporter version 10) makes, not those of a PyPlug of
// Natron 2.6 (version 11) or written by hand. Before, they got the defaults of Natron 2.6.
TEST_F(RotoRenderTest, ItemsOfANatron25CopyOrPyPlugRenderAsInNatron25)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        // not in _nodes: loading the project below destroys it
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        const RotoContextPtr context = roto->getRotoContext();
        BezierPtr shape = makePolygon(context, kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName("Closed1");
        shape->getOperatorKnob()->setValue( (int)eMergeFrom, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        BezierPtr open = context->makeBezier(100., 100., "Open", kTime, true /*isOpenBezier*/);
        ASSERT_TRUE( bool(open) );
        open->setScriptName("Open1");
        open->addControlPoint(300., 300., kTime);
        RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
        ASSERT_TRUE( bool(stroke) );
        stroke->setScriptName("Stroke1");
        Point p;
        p.x = 50.;
        p.y = 50.;
        ASSERT_TRUE( stroke->appendPoint( true, RotoPoint(p, 1., 0.) ) );
        stroke->setStrokeFinished();
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("items.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QByteArray text = NatronTest::readFile( dir + QString::fromUtf8("items.ntp") );
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&text) );
    // Natron 2.5 had no fall-off curve and no Natron 2.5 brush parameter: renamed, so that loading ignores them
    ASSERT_TRUE( text.contains("<Name>featherFallOffCurve</Name>") && text.contains("<Name>natron25Brush</Name>") );
    text.replace( QByteArray("<Name>featherFallOffCurve</Name>"), QByteArray("<Name>notInNatron25a</Name>") );
    text.replace( QByteArray("<Name>natron25Brush</Name>"), QByteArray("<Name>notInNatron25b</Name>") );
    // the header of Natron 2.6 again: only the nodes are of Natron 2.5, as in a copy
    text.replace( QByteArray("<VersionMinor>5</VersionMinor>"), "<VersionMinor>" + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>" );
    ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8("items-2.5.ntp"), text) );
    for (const char* name : { "items.ntp", "items-2.5.ntp" }) {
        SCOPED_TRACE(name);
        const bool natron25 = std::string(name) == "items-2.5.ntp";
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        ASSERT_FALSE( project->isLoadingProjectOlderThan26() );
        NodePtr roto = project->getNodeByName("Roto1");
        ASSERT_TRUE( bool(roto) );
        const RotoContextPtr context = roto->getRotoContext();
        BezierPtr shape = std::dynamic_pointer_cast<Bezier>( context->getItemByName("Closed1") );
        BezierPtr open = std::dynamic_pointer_cast<Bezier>( context->getItemByName("Open1") );
        RotoStrokeItemPtr stroke = std::dynamic_pointer_cast<RotoStrokeItem>( context->getItemByName("Stroke1") );
        ASSERT_TRUE(shape && open && stroke);
        const RotoFeatherFallOffCurveEnum curve = natron25 ? eRotoFeatherFallOffCurveNatron25 : eRotoFeatherFallOffCurveLinear;
        EXPECT_EQ( curve, shape->getFeatherFallOffCurve(kTime) );
        EXPECT_EQ( natron25 ? (int)eMergeMinus : (int)eMergeFrom, shape->getCompositingOperator() );
        EXPECT_EQ( curve, open->getFeatherFallOffCurve(kTime) );
        EXPECT_EQ( natron25, stroke->getNatron25BrushKnob()->getValue() );
        // after the load, a new shape gets the defaults of Natron 2.6
        BezierPtr added = context->makeBezier(10, 10, kRotoBezierBaseName, kTime, false);
        ASSERT_TRUE( bool(added) );
        EXPECT_EQ( eRotoFeatherFallOffCurveLinear, added->getFeatherFallOffCurve(kTime) ) << "a shape added after the load";
    }
    project->resetProject();

    const std::string exported("# -*- coding: utf-8 -*-\n# DO NOT EDIT THIS FILE\n# Natron PyPlug\n"
                               "# This file was automatically generated by Natron PyPlug exporter version ");
    const struct
    {
        const char* id;
        std::string header;
        RotoFeatherFallOffCurveEnum curve;
    }
    cases[] = {
        { "net.natron.test.RotoItemsPyPlug25", exported + "10.\n", eRotoFeatherFallOffCurveNatron25 },
        { "net.natron.test.RotoItemsPyPlug26", exported + "11.\n", eRotoFeatherFallOffCurveLinear },
        { "net.natron.test.RotoItemsPyPlugByHand", std::string(), eRotoFeatherFallOffCurveLinear },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.id);
        const std::string id(c.id);
        const std::string moduleName = "NatronTest" + id.substr(id.rfind('.') + 1);
        // as the exporter of Natron 2.5 wrote a shape (NodeGroup.cpp of 2.5)
        const std::string script = c.header + "from NatronEngine import *\n"
                                              "def getPluginID():\n"
                                              "    return '" + id + "'\n"
                                              "def getLabel():\n"
                                              "    return '" + moduleName + "'\n"
                                              "def getVersion():\n"
                                              "    return 1\n"
                                              "def createInstance(app, group):\n"
                                              "    lastNode = app.createNode('" + std::string(PLUGINID_NATRON_ROTO) + "', -1, group)\n"
                                              "    lastNode.setScriptName('Roto1')\n"
                                              "    roto = lastNode.getRotoContext()\n"
                                              "    bezier = roto.createBezier(0, 0, 1)\n"
                                              "    bezier.setScriptName('Bezier1')\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromStdString(moduleName) + QString::fromUtf8(".py"), QByteArray::fromStdString(script) ) );
        NatronTest::ScopedPyPlugTestEnv env(dir);
        ASSERT_TRUE( env.isValid() );
        ASSERT_TRUE( env.registerPyPlug(id, moduleName) );
        NatronTest::NodeScope nodes;
        NodePtr pyPlug = nodes.create(id);
        ASSERT_TRUE( bool(pyPlug) );
        NodeGroup* group = pyPlug->isEffectGroup();
        ASSERT_TRUE(group);
        NodePtr roto = group->getNodeByName("Roto1");
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = std::dynamic_pointer_cast<Bezier>( roto->getRotoContext()->getItemByName("Bezier1") );
        ASSERT_TRUE( bool(shape) );
        EXPECT_EQ( c.curve, shape->getFeatherFallOffCurve(kTime) );
    }
}

// #2476: the conversion of FromBecomesMinusInA25Project, for an animated operator: in a project saved by Natron 2.5, a
// "from" keyframe at another frame than the current one stayed "from" (only the value at the current frame was
// converted), and rendered as 2.6's "from" there. A shape keyed multiply at frame 1 (the current frame) and from at
// frame 2: once loaded as saved by 2.5, its keyframe at frame 2 is minus, and frame 2 renders B - a colour.
TEST_F(RotoRenderTest, AnimatedFromBecomesMinusInA25Project)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    const double shapeColor[3] = { 1., 0.5, 0.25 };
    const double opacity = 0.8;
    {
        // not in _nodes: loading the project below destroys them
        NodePtr bg = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        ASSERT_TRUE( bool(bg) );
        KnobColorPtr bgColor = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
        ASSERT_TRUE( bool(bgColor) );
        bgColor->setValues(background[0], background[1], background[2], background[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
            ASSERT_TRUE( bool(knob) ) << process;
            knob->setValue(true);
        }
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName("Bezier1");
        shape->setColor(kTime, shapeColor[0], shapeColor[1], shapeColor[2]);
        shape->setOpacity(opacity, kTime);
        KnobChoicePtr op = shape->getOperatorKnob();
        op->setValueAtTime(1., (int)eMergeMultiply, ViewSpec::all(), 0);
        op->setValueAtTime(2., (int)eMergeFrom, ViewSpec::all(), 0);
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("from.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("from.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    QFile file25( dir + QString::fromUtf8("from-2.5.ntp") );
    ASSERT_TRUE( file25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), file25.write(text) );
    file25.close();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("from-2.5.ntp") ) );
    BezierPtr shape = loadedShape(project);
    ASSERT_TRUE( bool(shape) );
    KnobChoicePtr op = shape->getOperatorKnob();
    EXPECT_EQ( (int)eMergeMultiply, op->getValueAtTime(1.) );
    EXPECT_EQ( (int)eMergeMinus, op->getValueAtTime(2.) );
    const Alpha image( renderFrame( project->getNodeByName("Roto1"), 0, RectI(0, 0, 500, 500), 2. ) );
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR(background[c] - opacity * shapeColor[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << " inside, frame 2";
        EXPECT_NEAR(background[c], image.channelAt(50, 50, c), 1e-6) << "channel " << c << " outside, frame 2";
    }
    project->resetProject();
}

// A Roto drawing only A (the default), or R, G, B and A, over an RGB image: alpha 0 outside its shape, with or without
// the "Natron 2.5 Alpha to Color" setting, as in Natron 2.5 and in the reference host. Natron converts the RGB Bg with
// alpha 0 for the Merge 3 nodes of its tree, which read an RGB input as opaque (openfx-misc#742) and gave alpha 1. A
// Roto drawing R, G and B without A keeps the opaque alpha of the Bg, which it doesn't draw.
TEST_F(RotoRenderTest, RGBBgHasNoAlphaOutsideTheShapes)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const double plate[3] = { 0.2, 0.4, 0.6 };
    NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg) );
    KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("outputComponents") );
    ASSERT_TRUE( bool(components) );
    components->setValueFromID("RGB", 0);
    KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
    ASSERT_TRUE( bool(color) );
    color->setValues(plate[0], plate[1], plate[2], 1., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    ASSERT_EQ( 3, bg->getEffectInstance()->getMetadataNComps(-1) );
    KnobBoolPtr setting = std::dynamic_pointer_cast<KnobBool>( project->getKnobByName("natron25AlphaToColor") );
    ASSERT_TRUE( bool(setting) );
    // the channels drawn: A (the default), R, G, B and A, or R, G and B without A
    for (const char * draw : { "A", "RGBA", "RGB" }) {
        const std::string channels(draw);
        const bool drawsAlpha = (channels != "RGB");
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        for (const char * c : { "R", "G", "B", "A" }) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName( std::string("NatronOfxParamProcess") + c ) );
            ASSERT_TRUE( bool(knob) ) << c;
            knob->setValue( channels.find(c) != std::string::npos );
        }
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
        for (bool natron25 : { false, true }) {
            SCOPED_TRACE( channels + (natron25 ? ", setting checked" : "") );
            setting->setValue(natron25, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
            const Alpha image( renderFrame( roto, 0, RectI(0, 0, 500, 500) ) );
            // without A drawn, the alpha of the Bg, opaque (the Bg of the Roto node itself is not converted)
            EXPECT_NEAR( drawsAlpha ? 0. : 1., image.at(50, 50), 1e-6 ) << "alpha outside the shape";
            EXPECT_NEAR( 1., image.at(250, 250), 1e-6 ) << "alpha inside the shape";
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR( plate[c], image.channelAt(50, 50, c), 1e-6 ) << "channel " << c << " outside the shape";
            }
        }
        setting->setValue(false, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    }
}

// #2499: an alpha-only image that a node gets as RGB or RGBA has black R, G and B (#2351), but the alpha in R, G and B
// in a project saved by Natron 2.5 or earlier, as 2.5 rendered it (the "Natron 2.5 Alpha to Color" project setting):
// - a Merge of an alpha-only A (a Constant) over a plate: the A input of an OpenFX effect, a Merge 2 as a 2.5 project
//   has (from Merge 3, openfx-misc reads an Alpha input itself, as (0, 0, 0, a), whatever the host's conversion);
// - a Roto drawing R, G, B and A over the alpha-only Bg: R, G and B outside its shape, also with the Merge 3 nodes of
//   its tree (RotoContextPrivate.h), which get the Bg as RGBA from Natron (#3053, EffectInstance's
//   mapRotoTreeColorInputsToRGBA());
// - a Roto drawing only A, without an input: alpha-only in 2.6, RGBA in 2.5; over the alpha-only Bg, its R, G and B
//   (which it doesn't draw) are 0 either way.
// A new Merge (Merge 3) reads an Alpha A as (0, 0, 0, a) without the setting.
// The setting is saved with the project when it is checked (.ntp or Python), so that the 2.5 project saved again by 2.6
// keeps it; a new project doesn't have it. A node pasted from one project into the other converts as the project it is
// pasted into, and changing the setting in an open project renders again (no cached image of the other conversion).
// The setting is secret by default (#2777): hidden from the Project Settings panel in a new project and in a project
// that opens with it off, also after it was turned on by a script or the user. A project that opens with it on (saved
// by 2.5, or by 2.6 with it on, as .ntp or Python, also while it was visible, also when the load fails part-way) shows
// it, so that the user can turn it off and compare the renders, and it stays shown when turned off or reset to its
// default value, until another project opens or the project is reset (#2792). Its visible state is not saved: a
// project saves it only while it is on, with its default state (Secret 1).
TEST_F(RotoRenderTest, AlphaOnlyImagesAreGreyInA25Project)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const double bgAlpha = 0.3;
    const double plate[4] = { 0.2, 0.4, 0.6, 1. };
    const int outside[2] = { 50, 50 }; // outside the square
    const auto makeConstant = [](const char* name, const double color[4], bool alphaOnly) {
        NodePtr node = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        if (!node) {
            return node;
        }
        node->setScriptName(name);
        if (alphaOnly) {
            KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("outputComponents") );
            EXPECT_TRUE( bool(components) );
            if (components) {
                components->setValueFromID("Alpha", 0);
            }
        }
        KnobColorPtr knob = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("color") );
        EXPECT_TRUE( bool(knob) );
        if (knob) {
            knob->setValues(color[0], color[1], color[2], color[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        }

        return node;
    };
    {
        // not in _nodes: loading the project below destroys them
        const double matte[4] = { 0., 0., 0., bgAlpha };
        NodePtr bg = makeConstant("Bg", matte, true);
        NodePtr plateNode = makeConstant("Plate", plate, false);
        ASSERT_TRUE( bg && plateNode );
        NodePtr merge;
        {
            CreateNodeArgs args( PLUGINID_OFX_MERGE, project );
            args.setProperty<int>(kCreateNodeArgsPropPluginVersion, 2, 0);
            args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // an obsolete major, as a project loads it
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
            merge = project->getApplication()->createNode(args);
        }
        ASSERT_TRUE( bool(merge) );
        ASSERT_EQ( 2, merge->getMajorVersion() );
        merge->setScriptName("Merge1");
        ASSERT_TRUE( merge->connectInput(plateNode, 0) ); // B
        ASSERT_TRUE( merge->connectInput(bg, 1) ); // A
        // a new Merge, which reads an Alpha A itself (Merge 3 and later, openfx-misc#742)
        NodePtr merge3 = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE( bool(merge3) );
        ASSERT_GE( merge3->getMajorVersion(), 3 );
        merge3->setScriptName("Merge3");
        ASSERT_TRUE( merge3->connectInput(plateNode, 0) ); // B
        ASSERT_TRUE( merge3->connectInput(bg, 1) ); // A
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
            ASSERT_TRUE( bool(knob) ) << process;
            knob->setValue(true);
        }
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0.) ) );
        NodePtr rotoBgA = NatronTest::createNode(PLUGINID_NATRON_ROTO); // only A (the default), over the alpha-only Bg
        ASSERT_TRUE( bool(rotoBgA) );
        rotoBgA->setScriptName("RotoBgA");
        ASSERT_TRUE( rotoBgA->connectInput(bg, 0) );
        ASSERT_TRUE( bool( makePolygon(rotoBgA->getRotoContext(), kSquare, 0.) ) );
        NodePtr rotoA = NatronTest::createNode(PLUGINID_NATRON_ROTO); // only A (the default), no input
        ASSERT_TRUE( bool(rotoA) );
        rotoA->setScriptName("RotoA");
        ASSERT_TRUE( bool( makePolygon(rotoA->getRotoContext(), kSquare, 0.) ) );
        EXPECT_EQ( eAlphaToColorBlack, project->getAlphaToColor() );
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("alpha.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("alpha.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    // a new project doesn't save the setting (its default)
    EXPECT_FALSE( text.contains("natron25AlphaToColor") );
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    QFile file25( dir + QString::fromUtf8("alpha-2.5.ntp") );
    ASSERT_TRUE( file25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), file25.write(text) );
    file25.close();

    // The renders of the nodes named with prefix in the loaded project
    const auto check = [&](const std::string & prefix, AlphaToColorEnum expected) {
        const double color = (expected == eAlphaToColorCopyAlpha) ? bgAlpha : 0.;
        {
            const Alpha image( renderFrame( project->getNodeByName(prefix + "Roto1"), 0, RectI(0, 0, 500, 500) ) );
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR( color, image.channelAt(outside[0], outside[1], c), 1e-6 ) << "Roto, channel " << c;
            }
            EXPECT_NEAR( bgAlpha, image.at(outside[0], outside[1]), 1e-6 ) << "Roto";
            EXPECT_NEAR( 1., image.channelAt(250, 250, 0), 1e-6 ) << "Roto: the white shape";
        }
        {
            const Alpha image( renderFrame( project->getNodeByName(prefix + "Merge1"), 0, RectI(0, 0, 500, 500) ) );
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR( color + plate[c] * (1. - bgAlpha), image.channelAt(outside[0], outside[1], c), 1e-5 ) << "Merge, channel " << c;
            }
        }
    };
    // The setting of the loaded project, its Roto drawing only A, and its renders
    const auto checkProject = [&](const char* what, AlphaToColorEnum expected) {
        SCOPED_TRACE(what);
        EXPECT_EQ( expected, project->getAlphaToColor() );
        NodePtr rotoA = project->getNodeByName("RotoA");
        ASSERT_TRUE( bool(rotoA) );
        EXPECT_EQ( (expected == eAlphaToColorCopyAlpha) ? 4 : 1, rotoA->getEffectInstance()->getMetadataNComps(-1) );
        check("", expected);
        {
            // a Roto drawing only A over the alpha-only Bg: R, G and B, which it doesn't draw, are 0 (the colour
            // channels that a node does not process are 0 over an alpha-only source); with the setting, R is the Bg's
            // alpha, as Natron 2.5 copied it (#2618)
            NodePtr rotoBgA = project->getNodeByName("RotoBgA");
            ASSERT_TRUE( bool(rotoBgA) );
            // alpha-only in 2.6, RGBA in 2.5, as RotoA
            const int nComps = rotoBgA->getEffectInstance()->getMetadataNComps(-1);
            EXPECT_EQ( (expected == eAlphaToColorCopyAlpha) ? 4 : 1, nComps );
            const Alpha image( renderFrame( rotoBgA, 0, RectI(0, 0, 500, 500) ) );
            for (int c = 0; c < ( (nComps == 4) ? 3 : 0 ); ++c) {
                const double copied = ( (c == 0) && (expected == eAlphaToColorCopyAlpha) ) ? bgAlpha : 0.;
                EXPECT_NEAR( copied, image.channelAt(outside[0], outside[1], c), 1e-6 ) << "RotoBgA, channel " << c << " outside";
                EXPECT_NEAR( copied, image.channelAt(250, 250, c), 1e-6 ) << "RotoBgA, channel " << c << " inside";
            }
            EXPECT_NEAR( bgAlpha, image.at(outside[0], outside[1]), 1e-6 ) << "RotoBgA";
        }
        if (expected == eAlphaToColorBlack) {
            // the new Merge: an Alpha A is (0, 0, 0, a), as the host converts it without the setting
            const Alpha image( renderFrame( project->getNodeByName("Merge3"), 0, RectI(0, 0, 500, 500) ) );
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR( plate[c] * (1. - bgAlpha), image.channelAt(outside[0], outside[1], c), 1e-5 ) << "Merge 3, channel " << c;
            }
        }
    };
    // Copies of Bg, Plate, Merge1 and Roto1 of the loaded project, to paste into another project
    const auto copyNodes = [&]() {
        std::list<NodeSerializationPtr> copies;
        for (const char * name : { "Bg", "Plate", "Merge1", "Roto1" }) {
            NodePtr node = project->getNodeByName(name);
            EXPECT_TRUE( bool(node) ) << name;
            if (node) {
                copies.push_back( std::make_shared<NodeSerialization>(node) );
            }
        }

        return copies;
    };
    // Pastes the copies as "Pasted<name>" into the loaded project, connected as they were, and checks their renders
    const auto pasteAndCheck = [&](const std::list<NodeSerializationPtr>& copies, AlphaToColorEnum expected) {
        SCOPED_TRACE("pasted");
        for (const NodeSerializationPtr& copy : copies) {
            // with the version of the copy, as a paste creates it (NodeGraphPrivate::pasteNode())
            CreateNodeArgs args( copy->getPluginID(), project );
            args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, copy);
            args.setProperty<int>(kCreateNodeArgsPropPluginVersion, copy->getPluginMajorVersion(), 0);
            args.setProperty<int>(kCreateNodeArgsPropPluginVersion, copy->getPluginMinorVersion(), 1);
            args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
            NodePtr node = project->getApplication()->createNode(args);
            ASSERT_TRUE( bool(node) ) << copy->getNodeScriptName();
            node->setScriptName( "Pasted" + copy->getNodeScriptName() );
        }
        NodePtr bg = project->getNodeByName("PastedBg");
        NodePtr merge = project->getNodeByName("PastedMerge1");
        NodePtr roto = project->getNodeByName("PastedRoto1");
        ASSERT_TRUE( bg && merge && roto );
        ASSERT_TRUE( merge->connectInput(project->getNodeByName("PastedPlate"), 0) );
        ASSERT_TRUE( merge->connectInput(bg, 1) );
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        check("Pasted", expected);
    };

    // a new project, saved by 2.6: black
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha.ntp") ) );
    checkProject("saved by 2.6", eAlphaToColorBlack);
    const std::list<NodeSerializationPtr> copiesOf26 = copyNodes();

    // the setting checked in the open project: the alpha in R, G and B, not the cached black renders; it is saved
    KnobBoolPtr setting = std::dynamic_pointer_cast<KnobBool>( project->getKnobByName("natron25AlphaToColor") );
    ASSERT_TRUE( bool(setting) );
    // hidden from the panel, and its state is not a change that a project saves
    const auto expectHidden = [&](const char* what) {
        EXPECT_TRUE( setting->getIsSecret() ) << what;
        EXPECT_TRUE( setting->getDefaultIsSecret() ) << what;
    };
    // shown in the panel, still secret by default (Restore Defaults keeps it, a new project hides it)
    const auto expectShown = [&](const char* what) {
        EXPECT_FALSE( setting->getIsSecret() ) << what;
        EXPECT_TRUE( setting->getDefaultIsSecret() ) << what;
    };
    expectHidden("saved by 2.6");
    // its edits in the panel, where a project that comes from Natron 2.5 shows it, are undone
    EXPECT_TRUE( setting->getCanUndo() );
    setting->setValue(true, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    checkProject("saved by 2.6, setting checked", eAlphaToColorCopyAlpha);
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("alpha-checked.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    {
        QFile saved( dir + QString::fromUtf8("alpha-checked.ntp") );
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        EXPECT_TRUE( saved.readAll().contains("natron25AlphaToColor") );
    }
    EXPECT_TRUE( project->exportToPython().contains( QString::fromUtf8("natron25AlphaToColor") ) );
    expectHidden("saved by 2.6, setting checked"); // only a load shows it
    setting->setValue(false, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    checkProject("saved by 2.6, setting unchecked again", eAlphaToColorBlack);

    // saved by 2.6 with the setting checked: shown
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha-checked.ntp") ) );
    checkProject("saved by 2.6 with the setting checked", eAlphaToColorCopyAlpha);
    expectShown("saved by 2.6 with the setting checked");

    // saved by 2.5: the alpha in R, G and B; nodes pasted from the 2.6 project too
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha-2.5.ntp") ) );
    checkProject("saved by 2.5", eAlphaToColorCopyAlpha);
    expectShown("saved by 2.5");
    const std::list<NodeSerializationPtr> copiesOf25 = copyNodes();
    pasteAndCheck(copiesOf26, eAlphaToColorCopyAlpha);

    // unchecked by the user, or reset to its default value (as Reset to default in its right-click menu and Restore
    // Defaults do; Python's restoreDefaultValue() keeps the visible state of any parameter): still shown, and not saved
    // (.ntp or Python), as in a new project
    setting->setValue(false, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    expectShown("saved by 2.5, setting unchecked");
    setting->setValue(true, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    setting->resetToDefaultValue(0);
    EXPECT_FALSE( setting->getValue() );
    expectShown("saved by 2.5, setting reset to its default value");
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("alpha-2.5-unchecked.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    {
        QFile saved( dir + QString::fromUtf8("alpha-2.5-unchecked.ntp") );
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        EXPECT_FALSE( saved.readAll().contains("natron25AlphaToColor") ) << "saved while shown and unchecked";
    }
    EXPECT_FALSE( project->exportToPython().contains( QString::fromUtf8("natron25AlphaToColor") ) ) << "saved while shown and unchecked";
    setting->setValue(true, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    expectShown("saved by 2.5, setting checked again");

    // the afterProjectLoad callback of the loads below already sees it shown
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("def natronTestRecordShown25(app):\n"
                                                                                  "    global natronTestShown25\n"
                                                                                  "    natronTestShown25 = app.getProjectParam('natron25AlphaToColor').getIsVisible()\n",
                                                                                  &err, &output) ) << err;
    {
        KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( project->getKnobByName("afterProjectLoad") );
        ASSERT_TRUE( bool(callback) );
        callback->setValue("natronTestRecordShown25");
    }
    // (the output of a script is not captured outside of the GUI: the script checks it)
    const auto expectShownInCallback = [&](const char* what) {
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestWasShown25, natronTestShown25 = natronTestShown25, None\n"
                                                                                      "assert natronTestWasShown25 is True, repr(natronTestWasShown25)\n",
                                                                                      &err, &output) ) << what << ": " << err;
    };
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestShown25 = None\n", &err, &output) ) << err;

    // the 2.5 project saved by 2.6, as .ntp or Python, with the setting: loaded again, still the alpha in R, G and B
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("alpha-2.5-saved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QByteArray savedText;
    {
        QFile saved( dir + QString::fromUtf8("alpha-2.5-saved.ntp") );
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        savedText = saved.readAll();
        EXPECT_TRUE( savedText.contains(minor) );
        EXPECT_TRUE( savedText.contains("natron25AlphaToColor") );
    }
    EXPECT_TRUE( project->exportToPython().contains( QString::fromUtf8("natron25AlphaToColor") ) );
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("alpha-2.5-saved.py"), nullptr, eProjectFileFormatPython ) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha-2.5-saved.ntp") ) );
    checkProject("saved by 2.5, then by 2.6", eAlphaToColorCopyAlpha);
    expectShown("saved by 2.5, then by 2.6");
    expectShownInCallback("saved by 2.5, then by 2.6");
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha-2.5-saved.py") ) );
    checkProject("saved by 2.5, then by 2.6 as Python", eAlphaToColorCopyAlpha);
    expectShown("saved by 2.5, then by 2.6 as Python");
    expectShownInCallback("saved by 2.5, then by 2.6 as Python");

    // the same Python project, whose script fails after it set the setting: the project loaded so far stays open, with
    // the setting on and shown, as after a load that succeeds
    {
        QFile py( dir + QString::fromUtf8("alpha-2.5-saved.py") );
        ASSERT_TRUE( py.open(QIODevice::ReadOnly) );
        const QByteArray script = py.readAll() + QByteArray("\nraise RuntimeError(\"a damaged project\")\n");
        QFile failing( dir + QString::fromUtf8("alpha-2.5-failing.py") );
        ASSERT_TRUE( failing.open(QIODevice::WriteOnly) );
        ASSERT_EQ( script.size(), failing.write(script) );
    }
    EXPECT_FALSE( project->loadProject( dir, QString::fromUtf8("alpha-2.5-failing.py") ) );
    EXPECT_EQ( eAlphaToColorCopyAlpha, project->getAlphaToColor() );
    expectShown("a Python project that fails after it set the setting");

    // saved by a 2.6 version that showed the setting in the panel (its Secret 0), whereas the save above, while it was
    // shown, has its default state (Secret 1): loaded on, and shown as any project that opens with it on
    {
        const QByteArray name("<Name>natron25AlphaToColor</Name>");
        const QByteArray secret("<Secret>1</Secret>");
        const auto at = savedText.indexOf(name);
        ASSERT_GE(at, 0);
        const auto secretAt = savedText.indexOf(secret, at);
        ASSERT_GT(secretAt, at);
        ASSERT_LT( secretAt, savedText.indexOf(QByteArray("</item>"), at) ) << "the Secret of the setting";
        savedText.replace( secretAt, secret.size(), QByteArray("<Secret>0</Secret>") );
        QFile visible( dir + QString::fromUtf8("alpha-visible.ntp") );
        ASSERT_TRUE( visible.open(QIODevice::WriteOnly) );
        ASSERT_EQ( savedText.size(), visible.write(savedText) );
    }
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha-visible.ntp") ) );
    checkProject("saved while the setting was visible", eAlphaToColorCopyAlpha);
    expectShown("saved while the setting was visible");
    expectShownInCallback("saved while the setting was visible");
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestRecordShown25, natronTestShown25, natronTestWasShown25\n", &err, &output) ) << err;

    // the 2.6 project again: black, and nodes pasted from the 2.5 project too
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("alpha.ntp") ) );
    checkProject("saved by 2.6, after the 2.5 project", eAlphaToColorBlack);
    expectHidden("saved by 2.6, after the 2.5 project");
    pasteAndCheck(copiesOf25, eAlphaToColorBlack);

    // the genuine Natron 2.5.0 save of Tests/data
    ASSERT_TRUE( copyFeatherProject(dir, QString::fromUtf8("feather-2.5.ntp"), 5) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("feather-2.5.ntp") ) );
    EXPECT_EQ( eAlphaToColorCopyAlpha, project->getAlphaToColor() );
    expectShown("the genuine 2.5.0 save");

    // a new project
    project->resetProject();
    EXPECT_EQ( eAlphaToColorBlack, project->getAlphaToColor() );
    expectHidden("a new project");
}

// #2406: two shapes over the same operator share one Merge node; the operator of the second one is animated, over at
// frame 1 and plus at frame 2 (neither is a blending mode). The operator of the shared Merge was the one of the last
// tree rebuild, for every frame. With an animated operator, every shape has its own Merge, and the animated one gets
// the keyframes of the operator: each frame renders with its operator, whatever the current frame (here frame 2 is
// rendered while the timeline is at frame 1).
TEST_F(RotoRenderTest, AnimatedOperatorOfShapesSharingAMerge)
{
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(roto) );
    const RotoContextPtr context = roto->getRotoContext();
    BezierPtr left = makePolygon(context, { {100., 200.}, {200., 200.}, {200., 100.}, {100., 100.} }, 0.);
    BezierPtr right = makePolygon(context, { {300., 200.}, {400., 200.}, {400., 100.}, {300., 100.} }, 0.);
    ASSERT_TRUE(left && right);
    for (const BezierPtr& shape : { left, right }) {
        shape->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        shape->setColor(kTime, 1., 1., 1.);
    }
    ASSERT_TRUE( context->isRotoPaintTreeConcatenatable() ) << "the shapes share a Merge";
    KnobChoicePtr op = right->getOperatorKnob();
    op->setValueAtTime(1., (int)eMergeOver, ViewSpec::all(), 0);
    op->setValueAtTime(2., (int)eMergePlus, ViewSpec::all(), 0);
    EXPECT_FALSE( context->isRotoPaintTreeConcatenatable() );

    const RectI window(0, 0, 500, 500);
    for (double time : { 1., 2. }) {
        SCOPED_TRACE(time);
        const Alpha image( renderFrame(roto, 0, window, time) );
        // over: the white shape; plus: white plus the background
        EXPECT_NEAR( (time == 1.) ? 1. : 1. + background[0], image.channelAt(350, 150, 0), 1e-5 ) << "the right shape";
        EXPECT_NEAR(1., image.channelAt(150, 150, 0), 1e-5) << "the left shape";
        EXPECT_NEAR(background[0], image.channelAt(250, 150, 0), 1e-6) << "between them";
    }
}

// #2475: an operator animated from a non-blending one to a blending mode, or the reverse (over at frame 1, multiply at
// frame 2, and the other way), then plus at frame 3: each frame renders with its operator, whatever the current frame,
// as an operator animated with one kind does (#2406). The tree of the item depends on whether its operator blends the
// colour inside it (rotoBlendsColor()): the item has both trees and its Merge picks one per frame. Before, the item
// kept the operator of the frame of the last tree rebuild (giving its Merge the keyframes made frame 2 black outside
// the shape, over then multiply, or the shape vanish, multiply then over). The left shape and the background between
// the shapes stay intact. The item is a shape, and a solid paint stroke. The same once the project is saved and
// loaded (the nodes of both trees are made by the first tree refresh after the load), then with only one kind left:
// without the multiply keyframe (the item merged with the image), or with it alone (the blend).
TEST_F(RotoRenderTest, AnimatedOperatorAcrossBlendingModes)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    const RectI window(0, 0, 500, 500);
    // over: the grey 0.5; multiply: the background times 0.5; plus: the grey plus the background
    const std::map<int, double> red = {
        { (int)eMergeOver, 0.5 }, { (int)eMergeMultiply, background[0] * 0.5 }, { (int)eMergePlus, 0.5 + background[0] },
    };
    // renders frames 1, 2, 3, then 1 again, the operator of the right item constant between its keyframes
    const auto checkFrames = [&](const NodePtr & roto, const std::map<double, int>& keys) {
        for (double time : { 1., 2., 3., 1. }) {
            SCOPED_TRACE(time);
            std::map<double, int>::const_iterator key = keys.upper_bound(time);
            const int op = (key == keys.begin() ? key : --key)->second;
            const Alpha image( renderFrame(roto, 0, window, time) );
            EXPECT_NEAR(red.at(op), image.channelAt(350, 150, 0), 1e-5) << "the right item, with the operator of the frame";
            EXPECT_NEAR(0.5, image.channelAt(150, 150, 0), 1e-5) << "the left shape";
            EXPECT_NEAR(background[0], image.channelAt(250, 150, 0), 1e-6) << "between them";
            EXPECT_NEAR(background[0], image.channelAt(450, 150, 0), 1e-6) << "right of the right item";
            EXPECT_NEAR(background[1], image.channelAt(350, 300, 1), 1e-6) << "above the right item";
        }
    };
    const auto loadRight = [&](RotoContextPtr * context) -> RotoDrawableItemPtr {
        if ( !project->loadProject( dir, QString::fromUtf8("animated.ntp") ) ) {
            return RotoDrawableItemPtr();
        }
        NodePtr roto = project->getNodeByName("Roto1");
        *context = roto ? roto->getRotoContext() : RotoContextPtr();

        return *context ? std::dynamic_pointer_cast<RotoDrawableItem>( (*context)->getItemByName("Right") ) : RotoDrawableItemPtr();
    };

    for (bool stroke : { false, true }) {
        for (bool overFirst : { true, false }) {
            SCOPED_TRACE(stroke ? "a solid stroke" : "a shape");
            SCOPED_TRACE(overFirst ? "over, then multiply" : "multiply, then over");
            const int first = overFirst ? (int)eMergeOver : (int)eMergeMultiply;
            const int second = overFirst ? (int)eMergeMultiply : (int)eMergeOver;
            const std::map<double, int> keys = { { 1., first }, { 2., second }, { 3., (int)eMergePlus } };
            project->resetProject(); // (the nodes of the previous case's project)
            {
                // not in _nodes: loading the project below destroys them
                NodePtr bg = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
                ASSERT_TRUE( bool(bg) );
                KnobColorPtr bgColor = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
                ASSERT_TRUE( bool(bgColor) );
                bgColor->setValues(background[0], background[1], background[2], background[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
                NodePtr roto = NatronTest::createNode(stroke ? PLUGINID_NATRON_ROTOPAINT : PLUGINID_NATRON_ROTO);
                ASSERT_TRUE( bool(roto) );
                roto->setScriptName("Roto1");
                for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
                    KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
                    ASSERT_TRUE( bool(knob) ) << process;
                    knob->setValue(true);
                }
                ASSERT_TRUE( roto->connectInput(bg, 0) );
                const RotoContextPtr context = roto->getRotoContext();
                BezierPtr left = makePolygon(context, { {100., 200.}, {200., 200.}, {200., 100.}, {100., 100.} }, 0.);
                ASSERT_TRUE( bool(left) );
                RotoDrawableItemPtr right;
                if (stroke) {
                    // a horizontal line, 40 pixels wide, from x = 300 to 400 at y = 150
                    RotoStrokeItemPtr s = context->makeStroke(eRotoStrokeTypeSolid, "Right", false);
                    ASSERT_TRUE( bool(s) );
                    for (int i = 0; i <= 10; ++i) {
                        Point p;
                        p.x = 300. + 10. * i;
                        p.y = 150.;
                        ASSERT_TRUE( s->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
                    }
                    s->setStrokeFinished();
                    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( s->getKnobByName("lifeTime") );
                    ASSERT_TRUE( bool(lifeTime) );
                    lifeTime->setValue(0); // All
                    s->getBrushSizeKnob()->setValue(40.);
                    s->getBrushHardnessKnob()->setValue(1.);
                    right = s;
                } else {
                    right = makePolygon(context, { {300., 200.}, {400., 200.}, {400., 100.}, {300., 100.} }, 0.);
                    ASSERT_TRUE( bool(right) );
                }
                right->setScriptName("Right");
                for (const RotoDrawableItemPtr& item : { RotoDrawableItemPtr(left), right }) {
                    item->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
                    item->setColor(kTime, 0.5, 0.5, 0.5);
                }
                KnobChoicePtr op = right->getOperatorKnob();
                for (const std::pair<const double, int>& k : keys) {
                    op->setValueAtTime(k.first, k.second, ViewSpec::all(), 0);
                }
                EXPECT_TRUE( right->isOperatorAnimatedPerFrame() );
                EXPECT_FALSE( context->isRotoPaintTreeConcatenatable() );
                {
                    SCOPED_TRACE("made in this session");
                    checkFrames(roto, keys);
                }
                ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("animated.ntp"), false, false, 0, 0, eProjectFileFormatText) );
            }

            RotoContextPtr context;
            RotoDrawableItemPtr right = loadRight(&context);
            ASSERT_TRUE( bool(right) );
            {
                SCOPED_TRACE("saved and loaded");
                EXPECT_EQ( 3, right->getOperatorKnob()->getKeyFramesCount(ViewSpec::current(), 0) );
                checkFrames(context->getNode(), keys);
            }

            // without the multiply keyframe: over and plus, the item merged with the image
            {
                SCOPED_TRACE("without the multiply keyframe");
                const double multiplyTime = overFirst ? 2. : 1.;
                static_cast<KnobI*>( right->getOperatorKnob().get() )->deleteValueAtTime(eCurveChangeReasonInternal, multiplyTime, ViewSpec::all(), 0, true);
                std::map<double, int> remaining = keys;
                remaining.erase(multiplyTime);
                checkFrames(context->getNode(), remaining);
            }

            // the multiply keyframe alone: the blend at every frame
            right = loadRight(&context);
            ASSERT_TRUE( bool(right) );
            {
                SCOPED_TRACE("the multiply keyframe alone");
                const double multiplyTime = overFirst ? 2. : 1.;
                std::map<double, int> remaining;
                for (const std::pair<const double, int>& k : keys) {
                    if (k.first == multiplyTime) {
                        remaining.insert(k);
                    } else {
                        static_cast<KnobI*>( right->getOperatorKnob().get() )->deleteValueAtTime(eCurveChangeReasonInternal, k.first, ViewSpec::all(), 0, true);
                    }
                }
                EXPECT_EQ( 1, right->getOperatorKnob()->getKeyFramesCount(ViewSpec::current(), 0) );
                checkFrames(context->getNode(), remaining);
            }
        }
    }
}

// #2395: a shape without feather is antialiased, as in the reference host: a square whose left and right sides are in
// pixel columns, from x = 100.4 to x = 300.4, covers 0.6 of the column 100 and 0.4 of the column 300. Shapes were drawn
// without antialiasing (a pixel was in the shape if its centre was). Sides on pixel edges (y = 100 and 300) are
// unchanged, and the Natron 2.5 fall-off curve keeps the former render.
TEST_F(RotoRenderTest, ShapeWithoutFeatherIsAntialiased)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), { {100.4, 300.}, {300.4, 300.}, {300.4, 100.}, {100.4, 100.} }, 0.);
    ASSERT_TRUE( bool(shape) );
    {
        const Alpha alpha( renderFrame(roto) );
        for (int y : { 101, 200, 299 }) {
            EXPECT_EQ(0., alpha.at(99, y)) << "y=" << y;
            EXPECT_NEAR(0.6, alpha.at(100, y), 0.01) << "y=" << y;
            EXPECT_EQ(1., alpha.at(101, y)) << "y=" << y;
            EXPECT_NEAR(0.4, alpha.at(300, y), 0.01) << "y=" << y;
            EXPECT_EQ(0., alpha.at(301, y)) << "y=" << y;
        }
        for (int x : { 102, 200, 299 }) {
            EXPECT_EQ(1., alpha.at(x, 100)) << "x=" << x;
            EXPECT_EQ(0., alpha.at(x, 99)) << "x=" << x;
            EXPECT_EQ(1., alpha.at(x, 299)) << "x=" << x;
            EXPECT_EQ(0., alpha.at(x, 300)) << "x=" << x;
        }
    }
    setFallOffCurve(shape, eRotoFeatherFallOffCurveNatron25);
    const Alpha alpha( renderFrame(roto) );
    EXPECT_EQ(1., alpha.at(100, 200)) << "the Natron 2.5 curve: the centre of the pixel is in the shape";
    EXPECT_EQ(0., alpha.at(300, 200)) << "the Natron 2.5 curve: the centre of the pixel is out of the shape";
}

// #2418: with Premultiply checked, a Roto node multiplied its red, green and blue by its output alpha, the background's
// included. As in the reference host (the TestRotoParity case roto_premult), it multiplies them by the alpha of the
// shapes only: a shape of opacity 0.5, colour (0.2, 0.6, 1), over a background (0.6, 0.4, 0.2) of alpha 0.5 is
// (0.4, 0.5, 0.6) x 0.5 = (0.2, 0.25, 0.3) inside (alpha 0.75), and black outside (alpha 0.5). A project saved by
// Natron 2.5 (here the same project, its version set to 2.5, without the new parameter) keeps the output alpha:
// (0.3, 0.375, 0.45) inside, the background times 0.5 outside.
TEST_F(RotoRenderTest, PremultiplyByTheShapes)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const double background[4] = { 0.6, 0.4, 0.2, 0.5 };
    {
        // not in _nodes: loading the project below destroys them
        NodePtr bg = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        ASSERT_TRUE( bool(bg) );
        KnobColorPtr bgColor = std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") );
        ASSERT_TRUE( bool(bgColor) );
        bgColor->setValues(background[0], background[1], background[2], background[3], ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        for (const char * process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) );
            ASSERT_TRUE( bool(knob) ) << process;
            knob->setValue(true);
        }
        KnobBoolPtr premultiply = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName("premultiply") );
        ASSERT_TRUE( bool(premultiply) );
        premultiply->setValue(true);
        KnobChoicePtr premultiplyBy = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("premultiplyBy") );
        ASSERT_TRUE( bool(premultiplyBy) );
        EXPECT_EQ( std::string("shapes"), premultiplyBy->getActiveEntry().id ) << "a new node";
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName("Bezier1");
        shape->setColor(kTime, 0.2, 0.6, 1.);
        shape->setOpacity(0.5, kTime);
        shape->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );

        const Alpha image( renderFrame(roto, 0, RectI(0, 0, 500, 500)) );
        const double inside[4] = { 0.2, 0.25, 0.3, 0.75 };
        const double outside[4] = { 0., 0., 0., 0.5 };
        for (int c = 0; c < 4; ++c) {
            EXPECT_NEAR(inside[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << " inside";
            EXPECT_NEAR(outside[c], image.channelAt(50, 50, c), 1e-5) << "channel " << c << " outside";
        }
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("premult.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("premult.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    // (Premultiply by is not saved at its default value: the project is as Natron 2.5 saved it)
    ASSERT_FALSE( text.contains("premultiplyBy") );
    QFile file25( dir + QString::fromUtf8("premult-2.5.ntp") );
    ASSERT_TRUE( file25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), file25.write(text) );
    file25.close();

    // loaded as saved by 2.5: Output alpha, and the former values; saved again by 2.6 and loaded: still Output alpha
    for (const char * name : { "premult-2.5.ntp", "premult-resaved.ntp" }) {
        SCOPED_TRACE(name);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        NodePtr roto = project->getNodeByName("Roto1");
        ASSERT_TRUE( bool(roto) );
        KnobChoicePtr premultiplyBy = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("premultiplyBy") );
        ASSERT_TRUE( bool(premultiplyBy) );
        EXPECT_EQ( std::string("outputAlpha"), premultiplyBy->getActiveEntry().id );
        const Alpha image( renderFrame(roto, 0, RectI(0, 0, 500, 500)) );
        const double inside[4] = { 0.3, 0.375, 0.45, 0.75 };
        for (int c = 0; c < 4; ++c) {
            EXPECT_NEAR(inside[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << " inside, Natron 2.5";
            EXPECT_NEAR( (c < 3) ? background[c] * background[3] : background[3], image.channelAt(50, 50, c), 1e-5 ) << "channel " << c << " outside, Natron 2.5";
        }
        if ( std::string(name) == "premult-2.5.ntp" ) {
            ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("premult-resaved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
        }
    }

    // the same project saved by 2.6 keeps premultiplying by the shapes
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("premult.ntp") ) );
    NodePtr roto = project->getNodeByName("Roto1");
    ASSERT_TRUE( bool(roto) );
    const Alpha image( renderFrame(roto, 0, RectI(0, 0, 500, 500)) );
    const double inside[4] = { 0.2, 0.25, 0.3, 0.75 };
    for (int c = 0; c < 4; ++c) {
        EXPECT_NEAR(inside[c], image.channelAt(250, 250, c), 1e-5) << "channel " << c << " inside, saved by 2.6";
        EXPECT_NEAR( (c < 3) ? 0. : background[3], image.channelAt(50, 50, c), 1e-5 ) << "channel " << c << " outside, saved by 2.6";
    }
}

namespace {
// The RoD of node, as "(x1, y1)-(x2, y2)"
std::string
rodString(const NodePtr& node)
{
    const RectD rod = regionOfDefinition(node);
    std::ostringstream os;
    os << '(' << rod.x1 << ", " << rod.y1 << ")-(" << rod.x2 << ", " << rod.y2 << ')';

    return os.str();
}

// The Roto node roto (its hash), its items (render order, operator, merge node) and its tree of internal nodes from the
// bottom merge (each node with its hash and inputs), for the log of a failure that hasn't come back (#2614). With
// withRoDs, each node also gets its RoD: only after the renders, since the RoD action caches its result by hash, and
// the render would then read the RoDs computed here instead of computing them itself.
std::string
rotoTreeDump(const NodePtr& roto,
             bool withRoDs)
{
    std::ostringstream os;
    os << roto->getScriptName_mt_safe() << ": hash " << roto->getHashValue();
    if (withRoDs) {
        os << ", RoD " << rodString(roto);
    }
    os << '\n';
    const RotoContextPtr context = roto->getRotoContext();
    for (const RotoDrawableItemPtr& item : context->getCurvesByRenderOrder(false)) {
        const NodePtr merge = item->getMergeNode();
        os << "item " << item->getScriptName() << ": operator "
           << Merge::getOperatorString( (MergingFunctionEnum)item->getCompositingOperator() ) << ", activated "
           << item->isActivated(kTime) << ", merge " << ( merge ? merge->getScriptName_mt_safe() : std::string("none") ) << '\n';
    }
    std::vector<NodePtr> stack( 1, context->getRotoPaintBottomMergeNode() );
    std::set<const Node*> visited;
    while ( !stack.empty() ) {
        const NodePtr node = stack.back();
        stack.pop_back();
        if ( !node || !visited.insert( node.get() ).second ) {
            continue;
        }
        os << node->getScriptName_mt_safe() << " (" << node->getPluginID() << "), hash " << node->getHashValue();
        if (withRoDs) {
            os << ", RoD " << rodString(node);
        }
        os << ", inputs";
        for (int i = 0; i < node->getNInputs(); ++i) {
            const NodePtr input = node->getInput(i);
            if (input) {
                os << ' ' << i << ':' << input->getScriptName_mt_safe();
                stack.push_back(input);
            }
        }
        os << '\n';
    }

    return os.str();
}
} // anonymous namespace

namespace {
// The option of the menu knobName of the Roto node of each kind of file of Natron 2.5 that Natron 2.6 opens, a knob that
// Natron 2.6 added (Natron 2.5 doesn't save it): value25 for a node of a copy of Natron 2.5 (the clipboard; here a project
// of Natron 2.6 whose nodes have the archive of Natron 2.5), also after Natron 2.6 saves it again, and for the node that
// the script of a PyPlug exported by Natron 2.5 (exporter version 10) creates; the default, value26, for a PyPlug
// exported by Natron 2.6 (version 11) and one written by hand (no exporter line)
void
expectNatron25ValueOfCopiesAndPyPlugs(const char* knobName,
                                      const std::string& value25,
                                      const std::string& value26)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const auto option = [knobName](const NodePtr& node) -> std::string {
        KnobChoicePtr knob = node ? std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(knobName) ) : KnobChoicePtr();

        return knob ? knob->getActiveEntry().id : std::string("(no knob)");
    };
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    {
        // not in a NodeScope: loading the project below destroys it
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        EXPECT_EQ( value26, option(roto) ) << "a new node";
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("copy.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QByteArray text = NatronTest::readFile( dir + QString::fromUtf8("copy.ntp") );
    ASSERT_FALSE( text.contains(knobName) ) << "saved at its default";
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&text) );
    // the header of Natron 2.6 again: only the nodes are of Natron 2.5, as in a copy
    text.replace( QByteArray("<VersionMinor>5</VersionMinor>"), "<VersionMinor>" + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>" );
    ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8("copy-2.5.ntp"), text) );
    for (const char* name : { "copy-2.5.ntp", "copy-resaved.ntp" }) {
        SCOPED_TRACE(name);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        ASSERT_FALSE( project->isLoadingProjectOlderThan26() );
        EXPECT_EQ( value25, option( project->getNodeByName("Roto1") ) ) << "a node of Natron 2.5";
        if ( std::string(name) == "copy-2.5.ntp" ) {
            ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("copy-resaved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
        }
    }
    project->resetProject();

    const std::string exported("# -*- coding: utf-8 -*-\n# DO NOT EDIT THIS FILE\n# Natron PyPlug\n"
                               "# This file was automatically generated by Natron PyPlug exporter version ");
    const struct
    {
        const char* id;
        std::string header;
        std::string value;
    }
    cases[] = {
        { "net.natron.test.RotoPyPlug25", exported + "10.\n", value25 },
        { "net.natron.test.RotoPyPlug26", exported + "11.\n", value26 },
        { "net.natron.test.RotoPyPlugByHand", std::string(), value26 },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.id);
        const std::string id(c.id);
        const std::string moduleName = "NatronTest" + id.substr(id.rfind('.') + 1) + knobName;
        const std::string script = c.header + "from NatronEngine import *\n"
                                              "def getPluginID():\n"
                                              "    return '" + id + "'\n"
                                              "def getLabel():\n"
                                              "    return '" + moduleName + "'\n"
                                              "def getVersion():\n"
                                              "    return 1\n"
                                              "def createInstance(app, group):\n"
                                              "    lastNode = app.createNode('" + std::string(PLUGINID_NATRON_ROTO) + "', -1, group)\n"
                                              "    lastNode.setScriptName('Roto1')\n";
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromStdString(moduleName) + QString::fromUtf8(".py"), QByteArray::fromStdString(script) ) );
        NatronTest::ScopedPyPlugTestEnv env(dir);
        ASSERT_TRUE( env.isValid() );
        ASSERT_TRUE( env.registerPyPlug(id, moduleName) );
        NatronTest::NodeScope nodes;
        NodePtr pyPlug = nodes.create(id);
        ASSERT_TRUE( bool(pyPlug) );
        NodeGroup* group = pyPlug->isEffectGroup();
        ASSERT_TRUE(group);
        EXPECT_EQ( c.value, option( group->getNodeByName("Roto1") ) );
    }
}
} // anonymous namespace

// #2418: Premultiply by of a copy (the clipboard) of Natron 2.5 and of a PyPlug exported by Natron 2.5 is Output alpha,
// as for a project of Natron 2.5 (PremultiplyByTheShapes); before, it was Shapes, so their nodes rendered differently
// than in Natron 2.5
TEST_F(RotoRenderTest, PremultiplyByOfANatron25CopyOrPyPlug)
{
    expectNatron25ValueOfCopiesAndPyPlugs("premultiplyBy", "outputAlpha", "shapes");
}

// #2418: Premultiply by the shapes multiplies by the alpha that the items draw over a transparent image, as the
// reference host does. A shape of opacity 0.5 over the middle of a square of opacity 0.6: with over, and with the
// blending modes of the reference host (exclusion here), the matte is 0.5 + 0.6 x 0.5 = 0.8; the operators that the
// reference host doesn't have take the alpha of the Merge plug-in (stencil 0.3, xor 0.5, matte 0.55, conjoint-over
// 0.6, disjoint-over 1). The paint strokes count as coverage, as in the reference host: on an eraser stroke across the
// square, the background it shows keeps its colour (0.6, 0.4, 0.2), alpha 0.5. Each colour is checked against the
// render without Premultiply times the expected matte.
TEST_F(RotoRenderTest, PremultiplyByShapesWithOperatorsAndStrokes)
{
    const double background[4] = { 0.6, 0.4, 0.2, 0.5 };
    const RectI window(0, 0, 500, 500);
    // a point (x, y) of the render and the matte expected there
    struct MattePoint
    {
        double matte;
        int x, y;
    };
    // one render without Premultiply and one with it, compared at each point; at the first failed check, the tree of
    // the node from before the first render (without the RoDs) and the tree after the failure (with them) are logged
    // (#2614)
    bool treeLogged = false;
    const auto expectPremultipliedBy = [&](const NodePtr & roto, const KnobBoolPtr & premultiply, std::initializer_list<MattePoint> points) {
        premultiply->setValue(false);
        const std::string treeBefore = rotoTreeDump(roto, false);
        const Alpha plain( renderFrame(roto, 0, window) );
        premultiply->setValue(true);
        const Alpha premultiplied( renderFrame(roto, 0, window) );
        for (const MattePoint& p : points) {
            SCOPED_TRACE( "at (" + std::to_string(p.x) + ", " + std::to_string(p.y) + ")" );
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR(plain.channelAt(p.x, p.y, c) * p.matte, premultiplied.channelAt(p.x, p.y, c), 1e-4) << "channel " << c;
            }
            EXPECT_NEAR(plain.channelAt(p.x, p.y, 3), premultiplied.channelAt(p.x, p.y, 3), 1e-6) << "the alpha is unchanged";
        }
        if ( HasFailure() && !treeLogged ) {
            treeLogged = true;
            std::cout << "the tree before the renders (Premultiply off):\n" << treeBefore
                      << "the tree after the failed check (Premultiply on):\n" << rotoTreeDump(roto, true);
        }
    };
    {
        NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
        ASSERT_TRUE( bool(roto) );
        KnobBoolPtr premultiply = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName("premultiply") );
        ASSERT_TRUE( bool(premultiply) );
        const RotoContextPtr context = roto->getRotoContext();
        BezierPtr square = makePolygon(context, kSquare, 0.);
        ASSERT_TRUE( bool(square) );
        square->setColor(kTime, 0.2, 0.6, 1.);
        square->setOpacity(0.6, kTime);
        square->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        BezierPtr middle = makePolygon(context, { {200., 300.}, {300., 300.}, {300., 200.}, {200., 200.} }, 0.);
        ASSERT_TRUE( bool(middle) );
        middle->setColor(kTime, 1., 0.2, 0.4);
        middle->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        ASSERT_NEAR( 1., Alpha( renderFrame(roto, 0, window) ).channelAt(250, 250, 0), 1e-5 ) << "the middle shape is on top";
        middle->setOpacity(0.5, kTime);
        const struct
        {
            MergingFunctionEnum op;
            double matte;
        } cases[] = {
            { eMergeOver, 0.8 }, { eMergeExclusion, 0.8 }, { eMergeStencil, 0.3 }, { eMergeXOR, 0.5 }, { eMergeMatte, 0.55 },
            { eMergeConjointOver, 0.6 }, { eMergeDisjointOver, 1. },
        };
        for (const auto& c : cases) {
            SCOPED_TRACE( Merge::getOperatorString(c.op) );
            middle->getOperatorKnob()->setValue( (int)c.op, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
            // the middle shape over the square, the square only, and outside (black)
            expectPremultipliedBy( roto, premultiply, { { c.matte, 250, 250 }, { 0.6, 150, 150 }, { 0., 50, 50 } } );
        }
    }
    {
        // an eraser stroke across a square of RotoPaint, along y = 250
        NodePtr paint = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTOPAINT, background);
        ASSERT_TRUE( bool(paint) );
        KnobBoolPtr premultiply = std::dynamic_pointer_cast<KnobBool>( paint->getKnobByName("premultiply") );
        ASSERT_TRUE( bool(premultiply) );
        const RotoContextPtr context = paint->getRotoContext();
        BezierPtr square = makePolygon(context, kSquare, 0.);
        ASSERT_TRUE( bool(square) );
        square->setColor(kTime, 0.2, 0.6, 1.);
        square->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        RotoStrokeItemPtr eraser = context->makeStroke(eRotoStrokeTypeEraser, "Eraser", false);
        ASSERT_TRUE( bool(eraser) );
        for (int i = 0; i <= 20; ++i) {
            Point p;
            p.x = 50. + 20. * i;
            p.y = 250.;
            ASSERT_TRUE( eraser->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
        }
        eraser->setStrokeFinished();
        eraser->getLifeTimeFrameKnob()->setValue( (int)kTime );
        eraser->getBrushSizeKnob()->setValue(40.);
        eraser->getBrushHardnessKnob()->setValue(1.);
        premultiply->setValue(true);
        const Alpha image( renderFrame(paint, 0, window) );
        for (int x : { 75, 250 }) { // outside the square, and inside it
            for (int c = 0; c < 4; ++c) {
                EXPECT_NEAR(background[c], image.channelAt(x, 250, c), 1e-4) << "channel " << c << ", on the eraser at x = " << x;
            }
        }
        EXPECT_NEAR(0.2, image.channelAt(150, 150, 0), 1e-5) << "the square";
        EXPECT_NEAR(0., image.channelAt(50, 50, 0), 1e-6) << "outside";
    }
}

namespace {
// z = 1 - x (1 - 1e-12) / 400: kSquare's right side (x = 400) goes to 4e14 px, close to the line at infinity
const Transform::Matrix3x3 kNearInfinity(1., 0., 0., 0., 1., 0., -(1. - 1e-12) / 400., 0., 1.);

// The mask of item over roi (pixels at mipmapLevel), or over its whole box without roi
ImagePtr
maskOver(const RotoDrawableItemPtr& item,
         unsigned int mipmapLevel,
         const RectI* roi)
{
    const RectD canonical = roi ? roi->toCanonical_noClipping(mipmapLevel, 1.) : RectD();

    return item->renderMaskFromStroke(ImagePlaneDesc::getAlphaComponents(), kTime, ViewIdx(0), eImageBitDepthFloat, mipmapLevel,
                                      roi ? &canonical : NULL);
}

std::string
toString(const RectI& r)
{
    return "(" + std::to_string(r.x1) + ", " + std::to_string(r.y1) + ", " + std::to_string(r.x2) + ", " + std::to_string(r.y2) + ")";
}

// A square from (x, 100) to (x + 2e5, 2e5 + 100): a box of 4e10 pixels, far larger than any render window or format,
// within the range of cairo's coordinates
std::vector<XY>
hugeSquare(double x)
{
    return { {x, 2e5 + 100.}, {x + 2e5, 2e5 + 100.}, {x + 2e5, 100.}, {x, 100.} };
}
} // anonymous namespace

// #1942: a perspective extra matrix that sends a shape close to the line at infinity (z = 1e-12 on its right side)
// gives it a finite but huge box, beyond the range of int. Converting the box to pixels was undefined (on x86-64, it
// gave INT_MIN), and the mask was allocated over the whole box. The box is now infinite in pixels, and the mask covers
// only the part of the box that the render needs, at every mipmap level. A cached mask is returned if it covers the
// pixels needed, else the mask is rendered again over both, or only over the new ones if the two are far apart.
TEST_F(RotoRenderTest, MaskOfAShapeNearTheLineAtInfinityCoversTheRoI)
{
    for (unsigned int mipmapLevel : { 0u, 1u }) {
        SCOPED_TRACE( "mipmap level " + std::to_string(mipmapLevel) );
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setExtraMatrix(false, kTime, kNearInfinity);
        const RectD box = shape->getBoundingBox(kTime);
        ASSERT_GT(box.x2, 1e14);
        ASSERT_GT(box.y2, 1e14);
        const RectI pixelBox = box.toPixelEnclosing(mipmapLevel, 1.);
        EXPECT_EQ(kOfxFlagInfiniteMax, pixelBox.x2);
        EXPECT_EQ(kOfxFlagInfiniteMax, pixelBox.y2);
        const int corner = (mipmapLevel == 0) ? 133 : 66; // 100 / 0.75, at the scale of the level
        EXPECT_EQ(corner, pixelBox.x1);
        EXPECT_EQ(corner, pixelBox.y1);

        const RectI window(0, 0, 500, 500);
        const ImagePtr mask = maskOver(shape, mipmapLevel, &window);
        ASSERT_TRUE( bool(mask) );
        EXPECT_EQ( RectI(corner, corner, 500, 500), mask->getBounds() ) << toString( mask->getBounds() );
        // a larger window: the cached mask is rendered again over both
        const RectI larger(0, 0, 800, 600);
        const ImagePtr largerMask = maskOver(shape, mipmapLevel, &larger);
        ASSERT_TRUE( bool(largerMask) );
        EXPECT_EQ( RectI(corner, corner, 800, 600), largerMask->getBounds() ) << toString( largerMask->getBounds() );
        // the first window again: the larger mask covers it
        EXPECT_EQ( largerMask, maskOver(shape, mipmapLevel, &window) );
        // a window far from it: the mask covers it alone (not the 10^10 pixels between them), and replaces the cached one
        const RectI distant(100000, 100000, 100300, 100300);
        const ImagePtr distantMask = maskOver(shape, mipmapLevel, &distant);
        ASSERT_TRUE( bool(distantMask) );
        EXPECT_EQ( distant, distantMask->getBounds() ) << toString( distantMask->getBounds() );
        const ImagePtr again = maskOver(shape, mipmapLevel, &window);
        ASSERT_TRUE( bool(again) );
        EXPECT_NE(largerMask, again) << "rendered again";
        EXPECT_EQ( RectI(corner, corner, 500, 500), again->getBounds() ) << toString( again->getBounds() );
        // no pixel needed: no mask
        const RectI empty;
        EXPECT_FALSE( bool( maskOver(shape, mipmapLevel, &empty) ) );
        // without a window, the part of the box in the project format, not the cached mask of a smaller window
        const RectI small(200, 200, 210, 210);
        ASSERT_TRUE( bool( maskOver(shape, mipmapLevel, &small) ) );
        Format format;
        roto->getApp()->getProject()->getProjectDefaultFormat(&format);
        const ImagePtr formatMask = maskOver(shape, mipmapLevel, NULL);
        ASSERT_TRUE( bool(formatMask) );
        EXPECT_TRUE( formatMask->getBounds().contains( format.toCanonicalFormat().toPixelEnclosing(mipmapLevel, 1.).intersect(pixelBox) ) )
                << toString( formatMask->getBounds() );

        // the node renders over a window
        EXPECT_TRUE( bool( renderFrame(roto, mipmapLevel, window) ) );
    }
}

// An ordinary shape keeps one mask over its whole box, cached for the renders of any part of it, as it always did
// (#1942 clips only the masks of huge or infinite boxes).
TEST_F(RotoRenderTest, MaskOfAnOrdinaryShapeCoversItsBox)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    const RectI pixelBox = shape->getBoundingBox(kTime).toPixelEnclosing(0, 1.);
    const RectI tile(0, 0, 150, 150);
    const ImagePtr mask = maskOver(shape, 0, &tile);
    ASSERT_TRUE( bool(mask) );
    EXPECT_EQ( pixelBox, mask->getBounds() ) << toString( mask->getBounds() );
    const RectI other(300, 300, 500, 500);
    EXPECT_EQ( mask, maskOver(shape, 0, &other) ) << "cached";
    EXPECT_EQ( mask, maskOver(shape, 0, NULL) ) << "cached";
}

// Premultiply by the shapes (#2418) with a render window, or a tile, that doesn't meet the box of an In shape: the In
// shape still cuts the matte there, to 0, as in the full-frame render. A shape over on the left, a shape In from its
// right part (x = 125) to the right; the In shape is an ordinary one, or a huge one whose mask is clipped to the render
// window (#1942), and is then null in a window that doesn't meet it.
TEST_F(RotoRenderTest, PremultiplyByShapesOutsideAnInShape)
{
    const double background[4] = { 0.6, 0.4, 0.2, 0.5 };
    for (bool huge : { false, true }) {
        SCOPED_TRACE(huge ? "huge In shape" : "ordinary In shape");
        NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
        ASSERT_TRUE( bool(roto) );
        KnobBoolPtr premultiply = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName("premultiply") );
        ASSERT_TRUE( bool(premultiply) );
        premultiply->setValue(true);
        const RotoContextPtr context = roto->getRotoContext();
        BezierPtr left = makePolygon(context, { {50., 300.}, {150., 300.}, {150., 200.}, {50., 200.} }, 0.);
        ASSERT_TRUE( bool(left) );
        left->getOperatorKnob()->setValue( (int)eMergeOver, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        BezierPtr right = makePolygon(context, huge ? hugeSquare(125.) : std::vector<XY> { {125., 300.}, {450., 300.}, {450., 200.}, {125., 200.} }, 0.);
        ASSERT_TRUE( bool(right) );
        right->getOperatorKnob()->setValue( (int)eMergeIn, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        const ImagePtr fullImage = renderFrame( roto, 0, RectI(0, 0, 500, 500) );
        ASSERT_TRUE( bool(fullImage) );
        const Alpha full(fullImage);
        EXPECT_NEAR(0., full.channelAt(100, 250, 0), 1e-6) << "the In shape cuts the shape on the left";
        EXPECT_GT(full.channelAt(140, 250, 0), 0.1) << "where both shapes are";
        for ( const RectI& window : { RectI(0, 0, 250, 500), RectI(0, 0, 200, 300), RectI(80, 220, 120, 280) } ) {
            SCOPED_TRACE( "window " + toString(window) );
            const ImagePtr windowImage = renderFrame(roto, 0, window);
            ASSERT_TRUE( bool(windowImage) );
            const Alpha image(windowImage);
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR(full.channelAt(100, 250, c), image.channelAt(100, 250, c), 1e-6) << "channel " << c;
            }
        }
    }
}

// Premultiply by the shapes asks for the Alpha mask of every item over the render window, the effect of an item its
// RGBA mask where it draws. A window that doesn't meet a shape (80 to 120, the shape from 125 on) left only its Alpha
// mask in the cache, which a later render, which needs its RGBA mask, converted up with black colour channels: the
// shape drew black there, with the right alpha. Each render after a smaller window equals the one of the same node
// rendered first.
TEST_F(RotoRenderTest, PremultiplyByShapesAfterASmallerWindow)
{
    const double background[4] = { 0.6, 0.4, 0.2, 0.5 };
    const auto makeNode = [&]() {
        NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
        if (!roto) {
            return roto;
        }
        KnobBoolPtr premultiply = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName("premultiply") );
        EXPECT_TRUE( bool(premultiply) );
        if (premultiply) {
            premultiply->setValue(true);
        }
        const RotoContextPtr context = roto->getRotoContext();
        EXPECT_TRUE( bool( makePolygon(context, { {50., 300.}, {150., 300.}, {150., 200.}, {50., 200.} }, 0.) ) );
        EXPECT_TRUE( bool( makePolygon(context, { {125., 300.}, {450., 300.}, {450., 200.}, {125., 200.} }, 0.) ) );

        return roto;
    };
    const RectI full(0, 0, 500, 500);
    NodePtr first = makeNode();
    ASSERT_TRUE( bool(first) );
    const Alpha expected( renderFrame(first, 0, full) );
    EXPECT_NEAR(1., expected.channelAt(300, 250, 0), 1e-6) << "in the shape on the right";
    NodePtr later = makeNode();
    ASSERT_TRUE( bool(later) );
    ASSERT_TRUE( bool( renderFrame( later, 0, RectI(80, 220, 120, 280) ) ) );
    const Alpha image( renderFrame(later, 0, full) );
    for (int x : { 100, 140, 300 }) {
        SCOPED_TRACE( "x = " + std::to_string(x) );
        for (int c = 0; c < 4; ++c) {
            EXPECT_NEAR(expected.channelAt(x, 250, c), image.channelAt(x, 250, c), 1e-6) << "channel " << c;
        }
    }
}

// The neat render that follows a paint stroke, with a huge shape (4e10 pixels): the masks of the items other than the
// stroke being painted are clipped to the RoI, as in the other renders; the whole box of every item was asked for
// (#1942). Without a viewer, the pen-up leaves no neat render asked for: the next render was taken for it.
TEST_F(RotoRenderTest, NeatRenderWithAHugeShape)
{
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    const RotoContextPtr context = rotoPaint->getRotoContext();
    BezierPtr shape = makePolygon(context, hugeSquare(200.), 0.);
    ASSERT_TRUE( bool(shape) );
    RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    for (int i = 0; i <= 10; ++i) {
        Point p;
        p.x = 50. + 10. * i;
        p.y = 50.;
        ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
    }
    stroke->setStrokeFinished();
    stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
    stroke->getBrushSizeKnob()->setValue(20.);
    // the pen-up (RotoContext::evaluateNeatStrokeRender()): no viewer renders the node, so no neat render started, and
    // none stays asked for, which the next render would take for it
    context->evaluateNeatStrokeRender();
    EXPECT_FALSE( context->mustDoNeatRender() );
    EXPECT_FALSE( context->isDoingNeatRender() );
    // no stroke is being painted (headless): the mask of the shape covers the window, which a smaller request then
    // gets from the cache; the mask of the whole box, clipped to the format, was rendered
    const RectI window(250, 150, 350, 250);
    ASSERT_TRUE( bool( renderFrame(rotoPaint, 0, window) ) );
    const RectI inside(280, 180, 320, 220);
    const ImagePtr mask = maskOver(shape, 0, &inside);
    ASSERT_TRUE( bool(mask) );
    EXPECT_TRUE( mask->getBounds().contains(inside) );
    EXPECT_TRUE( window.contains( mask->getBounds() ) ) << "the mask covers " << toString( mask->getBounds() );
    const Alpha image( renderFrame(rotoPaint, 0, RectI(0, 0, 500, 500)) );
    EXPECT_EQ(1., image.at(300, 200) ) << "in the shape";
    EXPECT_GT(image.at(100, 50), 0.5) << "on the stroke";
    EXPECT_EQ(0., image.at(300, 50) ) << "outside";
    EXPECT_EQ(0., image.at(150, 200) ) << "outside";
}

// A huge shape (4e10 pixels), rendered with a pixel aspect ratio of 0.9: its mask is clipped to the RoI (#1942), and
// read by pixel index over the pixels of the consumer, whose RoI in pixels is 1 / 0.9 times as wide as in canonical
// coordinates. The mask was clipped to the RoI converted with a pixel aspect ratio of 1, and lacked the right tenth of
// the window.
TEST_F(RotoRenderTest, MaskOfAHugeShapeWithAPixelAspectRatio)
{
    ProjectFormatScope projectFormat( Format(0, 0, 556, 500, "PAR09", 0.9) );
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_EQ( 0.9, roto->getEffectInstance()->getAspectRatio(-1) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), hugeSquare(200.), 0.);
    ASSERT_TRUE( bool(shape) );
    const Alpha alpha( renderFrame(roto, 0, RectI(0, 0, 556, 500)) );
    // the mask's pixel (x, y) is the shape at (x, y): the mask has a pixel aspect ratio of 1
    for (int x : { 300, 520, 550 }) {
        SCOPED_TRACE( "x = " + std::to_string(x) );
        EXPECT_EQ(1., alpha.at(x, 300) ) << "inside";
        EXPECT_EQ(0., alpha.at(x, 50) ) << "outside";
    }
    EXPECT_EQ(0., alpha.at(150, 300) ) << "outside";
}

namespace {
// z = 1 + 0.001 x: a mild perspective, which divides the right side of kSquare (x = 400) by 1.4
const Transform::Matrix3x3 kPerspective(1., 0., 0., 0., 1., 0., 0.001, 0., 1.);

// the image of points by kPerspective
std::vector<XY>
perspectiveImage(const std::vector<XY>& points)
{
    std::vector<XY> image;

    for (const XY& p : points) {
        XY q = {0., 0.};
        EXPECT_TRUE( Transform::mapPoint(kPerspective, p.x, p.y, &q.x, &q.y) );
        image.push_back(q);
    }

    return image;
}
} // anonymous namespace

// #1943: with a perspective extra matrix, the fill of a shape was the shape without the perspective divide, while its
// feather had it. A shape transformed by a perspective renders as the shape made of the images of its points (its
// segments are straight, and stay so): its fill and its feather agree.
TEST_F(RotoRenderTest, PerspectiveExtraMatrixFillAndFeatherAgree)
{
    const std::vector<XY> feather = { {50., 450.}, {450., 450.}, {450., 50.}, {50., 50.} };
    const RectI window(0, 0, 500, 500);

    for (const FeatherProfile& profile : kFeatherProfiles) {
        SCOPED_TRACE(profile.name);
        NodePtr roto = makeRoto();
        NodePtr imageRoto = makeRoto();
        ASSERT_TRUE( bool(roto) && bool(imageRoto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0., feather);
        BezierPtr imageShape = makePolygon( imageRoto->getRotoContext(), perspectiveImage(kSquare), 0., perspectiveImage(feather) );
        ASSERT_TRUE( bool(shape) && bool(imageShape) );
        setFallOffCurve(shape, profile.curve);
        setFallOffCurve(imageShape, profile.curve);
        shape->setExtraMatrix(false, kTime, kPerspective);
        const Alpha alpha( renderFrame(roto, 0, window) );
        const Alpha expected( renderFrame(imageRoto, 0, window) );

        EXPECT_EQ(1., alpha.at(200, 250)) << "inside";
        EXPECT_EQ(0., alpha.at(330, 250)) << "outside the feather (450 / 1.45 = 310)";
        EXPECT_GT(alpha.at(295, 250), 0.) << "in the feather (the side of the shape is at 400 / 1.4 = 286)";
        EXPECT_LT(alpha.at(295, 250), 1.) << "in the feather";
        int differences = 0;
        double largest = 0.;
        for (int y = window.y1; y < window.y2; ++y) {
            for (int x = window.x1; x < window.x2; ++x) {
                const double d = std::abs( alpha.at(x, y) - expected.at(x, y) );
                largest = std::max(largest, d);
                differences += (d > profile.tolerance) ? 1 : 0;
            }
        }
        EXPECT_EQ(0, differences) << "largest difference " << largest;
    }
}

// #1943: the hit tests and the moves of a shape transformed by a perspective extra matrix are where the shape is
// drawn, with the perspective divide. A click on the image of a control point, or of a point of a segment, hits it;
// a point moved by (10, 0) has its image moved by (10, 0).
TEST_F(RotoRenderTest, PerspectiveExtraMatrixHitTestsAndMoves)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->setExtraMatrix(false, kTime, kPerspective);
    ASSERT_EQ( kTime, shape->getContext()->getTimelineCurrentTime() );
    const std::vector<XY> image = perspectiveImage(kSquare);

    int index = -1;
    const std::pair<BezierCPPtr, BezierCPPtr> hit = shape->isNearbyControlPoint(image[1].x, image[1].y, 2., Bezier::eControlPointSelectionPrefWhateverFirst, &index);
    EXPECT_TRUE( bool(hit.first) ) << "the image of the point (400, 400) is at " << image[1].x << ", " << image[1].y;
    EXPECT_EQ(1, index);
    EXPECT_FALSE( bool( shape->isNearbyControlPoint(400., 400., 2., Bezier::eControlPointSelectionPrefWhateverFirst, &index).first ) )
            << "nothing is drawn at the point without the perspective";
    double t = -1.;
    bool isFeather = true;
    EXPECT_EQ( 0, shape->isPointOnCurve( (image[0].x + image[1].x) / 2., (image[0].y + image[1].y) / 2., 2., &t, &isFeather ) )
            << "the middle of the image of the first segment";
    EXPECT_NEAR(0.5, t, 0.05);

    shape->movePointByIndex(1, kTime, 10., 0.);
    double x, y;
    shape->getControlPointAtIndex(1)->getPositionAtTime(false, kTime, ViewIdx(0), &x, &y);
    XY moved = {0., 0.};
    ASSERT_TRUE( Transform::mapPoint(kPerspective, x, y, &moved.x, &moved.y) );
    EXPECT_NEAR(image[1].x + 10., moved.x, 1e-9);
    EXPECT_NEAR(image[1].y, moved.y, 1e-9);
}

// #1943: a shape whose points are on both sides of the line at infinity of its perspective transform (z = 1 - x / 250:
// 0.6 at x = 100, -0.6 at x = 400) renders nothing (Bezier::hasFiniteImageAtTime()). Its points, which each have an
// image, were still hit and moved where they map, as if the shape were drawn.
TEST_F(RotoRenderTest, ShapeAcrossTheLineAtInfinityHasNothingToHit)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    const Transform::Matrix3x3 across(1., 0., 0., 0., 1., 0., -1. / 250., 0., 1.);
    shape->setExtraMatrix(false, kTime, across);
    ASSERT_FALSE( shape->hasFiniteImageAtTime(true, kTime) );
    double x, y;
    ASSERT_TRUE( Transform::mapPoint(across, 100., 100., &x, &y) ); // the point (100, 100) has an image, (166.7, 166.7)
    int index = -1;
    EXPECT_FALSE( bool( shape->isNearbyControlPoint(x, y, 2., Bezier::eControlPointSelectionPrefWhateverFirst, &index).first ) );
    double t = -1.;
    bool isFeather = true;
    EXPECT_EQ( -1, shape->isPointOnCurve(x, y + 20., 2., &t, &isFeather) ) << "on the image of the left side";
    const BezierCPPtr cp = shape->getControlPointAtIndex(3);
    EXPECT_EQ( -1, cp->isNearbyTangent(true, kTime, ViewIdx(0), x, y, 2.) );
    shape->movePointByIndex(3, kTime, 10., 0.);
    shape->smoothPointAtIndex( 3, kTime, std::make_pair(1., 1.) );
    double px, py, leftX, leftY;
    cp->getPositionAtTime(false, kTime, ViewIdx(0), &px, &py);
    cp->getLeftBezierPointAtTime(false, kTime, ViewIdx(0), &leftX, &leftY);
    EXPECT_EQ(100., px) << "not moved";
    EXPECT_EQ(100., py) << "not moved";
    EXPECT_EQ(100., leftX) << "not smoothed";
    EXPECT_EQ(100., leftY) << "not smoothed";
}

// A transform that flattens a shape (a scale of 0 in x) has no inverse: a move where the shape is drawn can't be
// brought back to where its points are. Transform::matInverse() gives the identity then, and moving a point by (10, 0)
// stored its drawn position: (100, 400) became (10, 400).
TEST_F(RotoRenderTest, FlattenedShapeIsNotMoved)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->setExtraMatrix( false, kTime, Transform::Matrix3x3(0., 0., 0., 0., 1., 0., 0., 0., 1.) );
    shape->movePointByIndex(0, kTime, 10., 0.);
    double x, y;
    shape->getControlPointAtIndex(0)->getPositionAtTime(false, kTime, ViewIdx(0), &x, &y);
    EXPECT_EQ(100., x);
    EXPECT_EQ(400., y);
}

// Smoothing a point of a shape that has a transform: the smoothed tangents were computed where the shape is drawn, and
// stored as they were, where the shape is not transformed (the inverse transform was computed, but not applied). With
// a translation of (100, 0), the tangents of the point (100, 400) were around (200, 400).
TEST_F(RotoRenderTest, SmoothedPointOfATransformedShapeKeepsItsPlace)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->setExtraMatrix( false, kTime, Transform::Matrix3x3(1., 0., 100., 0., 1., 0., 0., 0., 1.) );
    shape->smoothPointAtIndex( 0, kTime, std::make_pair(1., 1.) );
    const BezierCPPtr cp = shape->getControlPointAtIndex(0);
    double x, y, leftX, leftY, rightX, rightY;
    cp->getPositionAtTime(false, kTime, ViewIdx(0), &x, &y);
    cp->getLeftBezierPointAtTime(false, kTime, ViewIdx(0), &leftX, &leftY);
    cp->getRightBezierPointAtTime(false, kTime, ViewIdx(0), &rightX, &rightY);
    EXPECT_EQ(100., x);
    EXPECT_EQ(400., y);
    EXPECT_GT( std::abs(rightX - leftX) + std::abs(rightY - leftY), 1. ) << "the tangents are smoothed";
    EXPECT_NEAR(x, (leftX + rightX) / 2., 1e-9) << "the tangents are around the point";
    EXPECT_NEAR(y, (leftY + rightY) / 2., 1e-9) << "the tangents are around the point";
}

// Smoothing a point of a shape that its transform flattens (a scale of 0 in x, no inverse): the smoothed tangents can't
// be brought back to where the points are, and stay as they were.
TEST_F(RotoRenderTest, FlattenedShapeIsNotSmoothed)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->setExtraMatrix( false, kTime, Transform::Matrix3x3(0., 0., 0., 0., 1., 0., 0., 0., 1.) );
    shape->smoothPointAtIndex( 0, kTime, std::make_pair(1., 1.) );
    double leftX, leftY;
    shape->getControlPointAtIndex(0)->getLeftBezierPointAtTime(false, kTime, ViewIdx(0), &leftX, &leftY);
    EXPECT_EQ(100., leftX);
    EXPECT_EQ(400., leftY);
}

namespace {
// The winding number of the closed polygon around p (Bezier::point_line_intersection())
int
windingNumber(const std::vector<Point>& polygon,
              const Point& p)
{
    int winding = 0;

    for (std::size_t i = 0, n = polygon.size(); i < n; ++i) {
        Bezier::point_line_intersection(polygon[i], polygon[(i + 1) % n], p, &winding);
    }

    return winding;
}

// The edges of the closed polygon that may change the winding number of a point of box: those whose y range meets it
// and which are not all to the right of it (point_line_intersection() counts the crossings on the left)
std::vector<std::pair<Point, Point> >
edgesNear(const std::vector<Point>& polygon,
          const RectD& box)
{
    std::vector<std::pair<Point, Point> > edges;

    for (std::size_t i = 0, n = polygon.size(); i < n; ++i) {
        const Point& p = polygon[i];
        const Point& q = polygon[(i + 1) % n];
        if ( (std::max(p.y, q.y) >= box.y1) && (std::min(p.y, q.y) <= box.y2) && (std::min(p.x, q.x) <= box.x2) ) {
            edges.push_back( std::make_pair(p, q) );
        }
    }

    return edges;
}

int
windingNumber(const std::vector<std::pair<Point, Point> >& edges,
              const Point& p)
{
    int winding = 0;

    for (const std::pair<Point, Point>& e : edges) {
        Bezier::point_line_intersection(e.first, e.second, p, &winding);
    }

    return winding;
}

// The distance from p to the nearest of edges
double
distanceToEdges(const std::vector<std::pair<Point, Point> >& edges,
                const Point& p)
{
    double best = std::numeric_limits<double>::infinity();

    for (const std::pair<Point, Point>& e : edges) {
        const double dx = e.second.x - e.first.x;
        const double dy = e.second.y - e.first.y;
        const double l2 = dx * dx + dy * dy;
        const double t = (l2 > 0.) ? std::min( std::max( ( (p.x - e.first.x) * dx + (p.y - e.first.y) * dy ) / l2, 0. ), 1. ) : 0.;
        best = std::min( best, std::hypot(e.first.x + t * dx - p.x, e.first.y + t * dy - p.y) );
    }

    return best;
}

// The image by kNearInfinity of the point (x, y) of a render at mipmapLevel: its inverse image, (x', y') / (1 + a x')
// in canonical coordinates
Point
nearInfinityPreimage(double x,
                     double y,
                     unsigned int mipmapLevel = 0)
{
    const double a = (1. - 1e-12) / 400.;
    const double scale = 1 << mipmapLevel;
    const double z = 1. + a * x * scale;
    Point p;

    p.x = x * scale / z;
    p.y = y * scale / z;

    return p;
}

// The images by kNearInfinity of points
std::vector<Point>
nearInfinityImage(const std::vector<XY>& points)
{
    std::vector<Point> image;

    for (const XY& p : points) {
        Point q = {0., 0.};
        EXPECT_TRUE( Transform::mapPoint(kNearInfinity, p.x, p.y, &q.x, &q.y) );
        image.push_back(q);
    }

    return image;
}

std::vector<Point>
toPoints(const std::vector<XY>& points)
{
    std::vector<Point> result;

    for (const XY& p : points) {
        Point q = {p.x, p.y};
        result.push_back(q);
    }

    return result;
}

// The pixels of a render of the shape made of the straight segments between points, transformed by kNearInfinity
// (none outside the half-plane where z > 0), with the given feather distance, that differ from the fill with the
// nonzero winding rule: those entirely inside it or outside it (their four corners on the same side, and their centre
// a pixel or more from its edges, which a sharp corner may cross between them) without feather;
// those farther than the feather distance and 2 pixels from the image of the shape with feather. Also counts the
// pixels that are compared and inside.
int
nearInfinityFillDifferences(const Alpha& alpha,
                            const RectI& window,
                            unsigned int mipmapLevel,
                            const std::vector<XY>& points,
                            double featherDistance,
                            int* insidePixels)
{
    const std::vector<Point> polygon = toPoints(points);
    const auto inside = [&](double x, double y) {
        return windingNumber( polygon, nearInfinityPreimage(x, y, mipmapLevel) ) != 0;
    };
    const double scale = 1 << mipmapLevel;
    const std::vector<Point> image = nearInfinityImage(points);
    std::vector<std::pair<Point, Point> > edges;
    for (std::size_t i = 0, n = image.size(); i < n; ++i) {
        Point p = image[i], q = image[(i + 1) % n];
        p.x /= scale;
        p.y /= scale;
        q.x /= scale;
        q.y /= scale;
        edges.push_back( std::make_pair(p, q) );
    }
    int differences = 0;
    *insidePixels = 0;
    for (int y = window.y1; y < window.y2; ++y) {
        for (int x = window.x1; x < window.x2; ++x) {
            bool in;
            if (featherDistance == 0.) {
                const int corners = inside(x, y) + inside(x + 1, y) + inside(x, y + 1) + inside(x + 1, y + 1);
                const Point c = { x + 0.5, y + 0.5 };
                // a sharp corner of the image may enter a pixel whose four corners are outside it
                if ( ( (corners != 0) && (corners != 4) ) || (distanceToEdges(edges, c) < 1.) ) {
                    continue; // on the edge
                }
                in = corners == 4;
            } else {
                const Point c = { x + 0.5, y + 0.5 };
                if (distanceToEdges(edges, c) <= featherDistance / scale + 2.) {
                    continue; // in the feather
                }
                in = inside(c.x, c.y);
            }
            *insidePixels += in ? 1 : 0;
            if ( alpha.at(x, y) != (in ? 1. : 0.) ) {
                if (differences < 5) {
                    ADD_FAILURE() << "pixel (" << x << ", " << y << "): " << alpha.at(x, y) << " instead of " << in;
                }
                ++differences;
            }
        }
    }

    return differences;
}
} // anonymous namespace

// #1954: a shape close to the line at infinity of a perspective extra matrix (its right side at 4e14 px) renders as its
// image, the image of kSquare, a quadrilateral: its fill was drawn by cairo from control points beyond the range of
// its fixed-point coordinates. Every pixel that is entirely inside the image or entirely outside it (its four corners
// on the same side) has the alpha 1 or 0, at mipmap levels 0 and 1.
TEST_F(RotoRenderTest, ShapeNearTheLineAtInfinityRendersItsImage)
{
    for (unsigned int mipmapLevel : { 0u, 1u }) {
        SCOPED_TRACE( "mipmap level " + std::to_string(mipmapLevel) );
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setExtraMatrix(false, kTime, kNearInfinity);
        const RectI window(0, 0, 500, 500);
        const Alpha alpha( renderFrame(roto, mipmapLevel, window) );
        const std::vector<XY> square = { {100., 400.}, {400., 400.}, {400., 100.}, {100., 100.} };
        int insidePixels = 0;
        EXPECT_EQ( 0, nearInfinityFillDifferences(alpha, window, mipmapLevel, square, 0., &insidePixels) );
        // x > 133, y between 133 and x (the image of the diagonal y = x), at the scale of the level
        EXPECT_GT(insidePixels, (mipmapLevel == 0) ? 100000 : 50000);
    }
}

// #1954: self-intersecting shapes close to the line at infinity, with and without feather, fill the window with the
// nonzero winding rule (as cairo's CAIRO_FILL_RULE_WINDING does for the other shapes): a bow tie whose crossing is in
// the window and whose right lobe goes to 4e14 px, and a pentagram, whose centre has a winding number of 2.
TEST_F(RotoRenderTest, SelfIntersectingShapesNearTheLineAtInfinity)
{
    const struct
    {
        const char* name;
        std::vector<XY> points;
    } shapes[] = {
        // its sides cross at (180, 200), whose image is (327, 364)
        { "bow tie", { {100., 150.}, {400., 337.5}, {400., 62.5}, {100., 250.} } },
        // centred at (200, 250), of radius 200, its first point at x = 400
        { "pentagram", { {400., 250.}, {38.1966, 367.5571}, {261.8034, 59.7887}, {261.8034, 440.2113}, {38.1966, 132.4429} } },
    };
    const RectI window(0, 0, 500, 500);
    for (const auto& s : shapes) {
        for (double featherDistance : { 0., 10. }) {
            SCOPED_TRACE( std::string(s.name) + ", feather " + std::to_string(featherDistance) );
            NodePtr roto = makeRoto();
            ASSERT_TRUE( bool(roto) );
            BezierPtr shape = makePolygon(roto->getRotoContext(), s.points, featherDistance);
            ASSERT_TRUE( bool(shape) );
            shape->setExtraMatrix(false, kTime, kNearInfinity);
            ASSERT_GT(shape->getBoundingBox(kTime).x2, 1e14);
            const Alpha alpha( renderFrame(roto, 0, window) );
            int insidePixels = 0;
            EXPECT_EQ( 0, nearInfinityFillDifferences(alpha, window, 0, s.points, featherDistance, &insidePixels) );
            EXPECT_GT(insidePixels, 10000);
        }
    }
}

// #1954: a shape with one point sent far away (1e9 px, beyond the window's margin, Bezier::kSamplingSafeMargin) is
// sampled near the window. Its other segments, a circle of radius 20000 px through the window, were sampled at 50
// points each, as if all the segments were near: chords 640 px long, up to 2.5 px inside the curve. Every segment is now
// sampled near the window, one point per pixel: the fill is the curve's, compared with the curve sampled densely.
TEST_F(RotoRenderTest, CurvedShapeWithAFarPointKeepsItsCurve)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    // the top half of a circle of radius r centred at (250, 250 - r), closed by straight segments through (250, -1e9)
    const double r = 20000.;
    const double k = r * 0.55228474983; // the tangents of a quarter circle
    const XY left = {250. - r, 250. - r}, top = {250., 250.}, right = {250. + r, 250. - r}, distant = {250., -1e9};
    BezierPtr shape = makePolygon(roto->getRotoContext(), { left, top, right, distant }, 0.);
    ASSERT_TRUE( bool(shape) );
    for (bool feather : { false, true }) {
        shape->setPointAtIndex(feather, 0, kTime, left.x, left.y, left.x, left.y, left.x, left.y + k);
        shape->setPointAtIndex(feather, 1, kTime, top.x, top.y, top.x - k, top.y, top.x + k, top.y);
        shape->setPointAtIndex(feather, 2, kTime, right.x, right.y, right.x, right.y + k, right.x, right.y);
    }
    const RectI window(0, 0, 500, 500);
    const Alpha alpha( renderFrame(roto, 0, window) );

    // The two quarter circles, densely sampled (0.3 px apart): in the window, a curve y(x) of slope at most 0.0125, under
    // which the shape is (it is closed far below by the straight segments). A pixel more than 1.5 px from it vertically
    // is more than 1 px from it.
    const int n = 100000;
    const Point arcs[2][4] = {
        { {left.x, left.y}, {left.x, left.y + k}, {top.x - k, top.y}, {top.x, top.y} },
        { {top.x, top.y}, {top.x + k, top.y}, {right.x, right.y + k}, {right.x, right.y} },
    };
    std::vector<Point> curve;
    for (const auto& arc : arcs) {
        for (int i = 0; i <= n; ++i) {
            Point p;
            Bezier::bezierPoint(arc[0], arc[1], arc[2], arc[3], i / (double)n, &p);
            curve.push_back(p);
        }
    }
    int insidePixels = 0;
    int differences = 0;
    std::size_t i = 0;
    for (int x = window.x1; x < window.x2; ++x) {
        const double cx = x + 0.5;
        while ( (i + 1 < curve.size()) && (curve[i + 1].x <= cx) ) {
            ++i;
        }
        ASSERT_LT(i + 1, curve.size());
        const double a = (cx - curve[i].x) / (curve[i + 1].x - curve[i].x);
        const double curveY = curve[i].y + a * (curve[i + 1].y - curve[i].y);
        for (int y = window.y1; y < window.y2; ++y) {
            const double cy = y + 0.5;
            if (std::abs(cy - curveY) <= 1.5) {
                continue; // on the edge
            }
            const bool in = cy < curveY;
            insidePixels += in ? 1 : 0;
            if ( alpha.at(x, y) != (in ? 1. : 0.) ) {
                if (differences < 5) {
                    ADD_FAILURE() << "pixel (" << x << ", " << y << "): " << alpha.at(x, y) << " instead of " << in << ", the curve at " << curveY;
                }
                ++differences;
            }
        }
    }
    EXPECT_EQ(0, differences);
    EXPECT_GT(insidePixels, 100000); // y below about 249
}

// #1954: the samples of a shape close to the line at infinity (its right side at 4e14 px) follow its part near the
// render window: a bounded number of them (one per 4 px of control polygon would be 1e14), and the orientation of the
// shape comes from its control points (the projective transform has a positive determinant: kSquare's).
TEST_F(RotoRenderTest, ShapeNearTheLineAtInfinityHasBoundedSamples)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    std::list<ParametricPoint> plainShape, plainFeather;
    double plainArea = 0.;
    const RectD window(-2., -2., 502., 502.);
    EXPECT_TRUE( shape->evaluateShapeAndFeatherInWindow(kTime, 0, 50, window, &plainShape, &plainFeather, &plainArea) );
    EXPECT_EQ(196u, plainShape.size()); // 50 points for each of the 4 segments, the last one of which starts the next
    shape->setExtraMatrix(false, kTime, kNearInfinity);
    std::list<ParametricPoint> samples, featherSamples;
    double area = 0.;
    EXPECT_FALSE( shape->evaluateShapeAndFeatherInWindow(kTime, 0, 50, window, &samples, &featherSamples, &area) );
    EXPECT_EQ( samples.size(), featherSamples.size() );
    EXPECT_GT(samples.size(), 4u);
    EXPECT_LT(samples.size(), 20000u);
    EXPECT_GT(area * plainArea, 0.) << "the same orientation";
    for (const ParametricPoint& p : samples) {
        EXPECT_TRUE( std::isfinite(p.x) && std::isfinite(p.y) );
    }
}


// #1954: sampleSegmentInWindow() keeps the winding number (the fill) of every pixel of the window, for a curved segment
// that goes far out of it (its control points 3e5 px away) and comes back through it, closed by a chord. The reference
// is the segment sampled densely, one point per pixel of its control polygon (1.6e6 points): the two fills differ at
// most at the pixels whose centre is within a pixel of the curve, and the adaptive samples are far fewer.
TEST(BezierSampling, SegmentInWindowKeepsTheFill)
{
    const Point segment[4] = { { -3e5, 50. }, { 100., 4e5 }, { 200., -4e5 }, { 3e5, 60. } };
    const RectD window(0., 0., 200., 200.);
    const RectD expanded(window.x1 - 2., window.y1 - 2., window.x2 + 2., window.y2 + 2.);
    ASSERT_FALSE( Bezier::segmentIsNearWindow(segment, NULL, expanded) );
    std::vector<double> parameters;
    Bezier::sampleSegmentInWindow(segment, NULL, 1., expanded, &parameters);
    ASSERT_GE(parameters.size(), 2u);
    EXPECT_EQ(0., parameters.front());
    EXPECT_EQ(1., parameters.back());
    EXPECT_TRUE( std::is_sorted( parameters.begin(), parameters.end() ) );
    ASSERT_LT(parameters.size(), 20000u);

    const auto polygon = [&](const std::vector<double>& ts) {
        std::vector<Point> points;
        for (double t : ts) {
            Point p;
            Bezier::bezierPoint(segment[0], segment[1], segment[2], segment[3], t, &p);
            points.push_back(p);
        }

        return points; // closed by the chord from the last point to the first
    };
    const int n = 1600000;
    std::vector<double> dense(n + 1);
    for (int i = 0; i <= n; ++i) {
        dense[i] = i / (double)n;
    }
    const std::vector<std::pair<Point, Point> > adaptiveEdges = edgesNear(polygon(parameters), window);
    const std::vector<std::pair<Point, Point> > denseEdges = edgesNear(polygon(dense), window);
    int insidePixels = 0;
    int differences = 0;
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            const Point c = { x + 0.5, y + 0.5 };
            const int winding = windingNumber(denseEdges, c);
            insidePixels += (winding != 0) ? 1 : 0;
            if ( ( (winding != 0) != (windingNumber(adaptiveEdges, c) != 0) ) &&
                 (std::min( distanceToEdges(denseEdges, c), distanceToEdges(adaptiveEdges, c) ) > 1.) ) {
                ++differences;
            }
        }
    }
    EXPECT_EQ(0, differences);
    EXPECT_GT(insidePixels, 1000);
    EXPECT_LT(insidePixels, 39000);
}

namespace {
// The dabs that the brush draws one by one along strokes (points in pixels), spacing apart, for a render of bounds: the
// dabs of the long segments outside it are skipped at once (RotoContext::strokeDabsToSkip()), margin being the
// distance from a dab's centre within which it draws. A bound on the work of the render, counted without rendering.
// It re-implements the loop of the dabs over strokeDabsToSkip(): a renderer that stopped calling strokeDabsToSkip()
// would still pass this count, and only the render itself, which then never ends, catches it.
double
dabsDrawnOneByOne(const std::list<std::list<std::pair<Point, double> > >& strokes,
                  double spacing,
                  double margin,
                  const RectI& bounds)
{
    double count = 0.;

    for (const std::list<std::pair<Point, double> >& points : strokes) {
        double distToNext = 0.;
        std::list<std::pair<Point, double> >::const_iterator it = points.begin();
        std::list<std::pair<Point, double> >::const_iterator next = it;
        for (++next; next != points.end(); ++it, ++next) {
            const double dist = std::hypot(next->first.x - it->first.x, next->first.y - it->first.y);
            distToNext += RotoContext::strokeDabsToSkip(it->first, next->first, dist, distToNext, spacing, margin, bounds) * spacing;
            if (distToNext <= dist) {
                const double n = std::floor( (dist - distToNext) / spacing ) + 1.;
                count += n;
                distToNext += n * spacing;
            }
            distToNext -= dist;
        }
    }

    return count;
}
} // anonymous namespace

// #1954: a paint stroke close to the line at infinity (its end at 4e14 px) is sampled near the render window: a
// bounded number of points, where without a window a segment gets up to 100000. Its render, with the brush and with
// the Natron 2.5 brush, is bounded too (the dabs of the part far from the image were placed one by one along 4e14 px):
// the stroke is drawn along the image of the line y = 250. The counts are checked before the render, so that a
// regression fails instead of hanging the tests.
TEST_F(RotoRenderTest, StrokeNearTheLineAtInfinityHasBoundedSamples)
{
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    for (int i = 0; i <= 20; ++i) {
        Point p;
        p.x = 100. + 15. * i;
        p.y = 250.;
        ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
    }
    stroke->setStrokeFinished();
    stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
    stroke->getBrushSizeKnob()->setValue(20.);
    stroke->setExtraMatrix(false, kTime, kNearInfinity);
    std::list<std::list<std::pair<Point, double> > > unbounded, bounded;
    stroke->evaluateStroke(0, kTime, &unbounded);
    const RectI image(0, 0, 500, 500);
    const RectD window = image.toCanonical_noClipping(0, 1.);
    stroke->evaluateStroke(0, kTime, &bounded, NULL, &window);
    ASSERT_EQ(1u, unbounded.size());
    ASSERT_EQ(1u, bounded.size());
    EXPECT_GT(unbounded.front().size(), 100000u);
    ASSERT_LT(bounded.front().size(), 20000u);
    // the points in the window are on the image of the line y = 250: y' = 250 / z, where z = 1 - a x = 1 / (1 + a x')
    const double a = (1. - 1e-12) / 400.;
    int inWindow = 0;
    for (const std::pair<Point, double>& p : bounded.front()) {
        if ( (p.first.x >= 0.) && (p.first.x <= 500.) ) {
            ++inWindow;
            EXPECT_NEAR(250. * (1. + a * p.first.x), p.first.y, 1e-6);
        }
    }
    EXPECT_GT(inWindow, 50);
    const double spacing = 20. * stroke->getBrushSpacingKnob()->getValue();
    ASSERT_GT(spacing, 0.);
    ASSERT_LT( dabsDrawnOneByOne(bounded, spacing, 10. + 3., image), 1e5 );

    for (bool natron25 : { false, true }) {
        SCOPED_TRACE(natron25 ? "Natron 2.5 brush" : "brush");
        stroke->getNatron25BrushKnob()->setValue(natron25);
        const Alpha alpha( renderFrame(rotoPaint, 0, image) );
        EXPECT_GT(alpha.at(250, 406), 0.5) << "on the stroke";
        EXPECT_EQ(0., alpha.at(250, 300)) << "away from it";
    }
}

// #1954: the mask of a stroke whose box is unreasonable (#1942) keeps the box of the stroke as its region of definition,
// whatever window it was rendered for. The box of its samples for a window leaves out the parts of the stroke beyond
// the chords of the pieces far from the window, here the top of an arch 6e5 px wide: the mask that a window at its
// left end cached had that smaller box, and a window on the top of the arch, outside it, got that mask, without the
// stroke.
TEST_F(RotoRenderTest, MaskOfAHugeStrokeKeepsItsBox)
{
    NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    const XY points[] = { {-300000., 500.}, {-100000., 200000.}, {100000., 200000.}, {300000., 500.} };
    for (int i = 0; i < 4; ++i) {
        Point p;
        p.x = points[i].x;
        p.y = points[i].y;
        ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
    }
    stroke->setStrokeFinished();
    stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
    stroke->getBrushSizeKnob()->setValue(20.);

    // the top of the arch, from the samples without a window
    std::list<std::list<std::pair<Point, double> > > all;
    stroke->evaluateStroke(0, kTime, &all);
    ASSERT_EQ(1u, all.size());
    Point top = all.front().front().first;
    for (const std::pair<Point, double>& p : all.front()) {
        if (p.first.y > top.y) {
            top = p.first;
        }
    }
    const RectI left(-300050, 450, -299950, 550);
    const RectD leftCanonical = left.toCanonical_noClipping(0, 1.);
    std::list<std::list<std::pair<Point, double> > > nearLeft;
    RectD nearLeftBox;
    stroke->evaluateStroke(0, kTime, &nearLeft, &nearLeftBox, &leftCanonical);
    ASSERT_LT(nearLeftBox.y2, top.y - 100.) << "the samples for the left window leave out the top of the arch";

    ASSERT_TRUE( bool( maskOver(stroke, 0, &left) ) );
    // within the brush radius (10) of the top: inside the box of the stroke
    const RectI onTop( (int)top.x - 50, (int)top.y - 5, (int)top.x + 50, (int)top.y + 5 );
    const ImagePtr mask = maskOver(stroke, 0, &onTop);
    ASSERT_TRUE( bool(mask) );
    EXPECT_TRUE( mask->getBounds().contains(onTop) ) << "the mask covers " << toString( mask->getBounds() );
    EXPECT_GT(Alpha(mask).at( (int)top.x, (int)top.y ), 0.5) << "on the stroke";
}

// #1954: an open curve, drawn with the brush, close to the line at infinity (its end and the right tangent of its start
// at 4e14 px) is sampled near the render window, and drawn along the image of the line y = 250. Without a window, its
// segment got 100000 points, the second one already 1e10 px away, and the dabs of the piece between them, which
// crosses the window, were drawn one by one. The curve is painted with the brush, as an open shape of Natron 2.5 (a
// new one is a ribbon: OpenShapeRibbonNearTheLineAtInfinityRendersItsImage).
TEST_F(RotoRenderTest, OpenCurveNearTheLineAtInfinityRendersItsImage)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr curve = roto->getRotoContext()->makeBezier(100., 250., kRotoOpenBezierBaseName, kTime, true);
    ASSERT_TRUE( bool(curve) );
    curve->addControlPoint(400., 250., kTime);
    curve->setCurveFinished(true);
    ASSERT_TRUE( curve->isOpenBezier() );
    curve->setPointAtIndex(false, 0, kTime, 100., 250., 100., 250., 400., 250.);
    setFallOffCurve(curve, eRotoFeatherFallOffCurveNatron25); // painted with the brush
    curve->getBrushSizeKnob()->setValue(20.);
    curve->setExtraMatrix(false, kTime, kNearInfinity);
    const RectI image(0, 0, 500, 500);
    const RectD window(-20., -20., 520., 520.);
    std::list<std::list<ParametricPoint> > points;
    curve->evaluateAtTime_DeCasteljau_autoNbPoints(false, kTime, 0, &points, NULL, &window);
    ASSERT_EQ(1u, points.size());
    ASSERT_LT(points.front().size(), 20000u);
    std::list<std::list<std::pair<Point, double> > > strokes(1);
    for (const ParametricPoint& p : points.front()) {
        Point q = {p.x, p.y};
        strokes.front().push_back( std::make_pair(q, 1.) );
    }
    const double spacing = 20. * curve->getBrushSpacingKnob()->getValue();
    ASSERT_GT(spacing, 0.);
    ASSERT_LT( dabsDrawnOneByOne(strokes, spacing, 10. + 3., image), 1e5 );

    // the render samples the curve for its mask: without the window, it took minutes instead of a fraction of a
    // second, which no count of the render shows
    const auto start = std::chrono::steady_clock::now();
    const Alpha alpha( renderFrame(roto, 0, image) );
    EXPECT_LT(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count(), 20);
    EXPECT_GT(alpha.at(250, 406), 0.5) << "on the curve";
    EXPECT_EQ(0., alpha.at(250, 300)) << "away from it";
}

namespace {
// The sample of a curve or a stroke without a window at which its Visible portion [s, 1] starts, the first one past
// x = 250 (on the image of the line y = 250 by kNearInfinity, at (250, 406)), and s: by count of the samples with the
// Natron 2.5 brush, else by length along them
std::pair<Point, double>
visibleStartPast250(const std::vector<Point>& samples,
                    bool byCount)
{
    std::size_t i = 0;

    while ( (i + 1 < samples.size()) && (samples[i].x < 250.) ) {
        ++i;
    }
    if (byCount) {
        return std::make_pair( samples[i], (i + 0.5) / samples.size() );
    }
    double along = 0., length = 0.;
    for (std::size_t j = 1; j < samples.size(); ++j) {
        length += std::hypot(samples[j].x - samples[j - 1].x, samples[j].y - samples[j - 1].y);
        if (j == i) {
            along = length;
        }
    }

    return std::make_pair(samples[i], along / length);
}
} // anonymous namespace

// #1954: the Visible portion of an open curve or of a stroke near the line at infinity is cut where it is cut without
// a render window, whatever the window. Its segment far from the window has fewer samples there, and a shorter length
// along them, than without a window, and both change with the window: the cut, at a fraction of the count of the
// samples (the Natron 2.5 brush) or of the length along them, moved from a render tile to the next, here to the start
// of the curve with the Natron 2.5 brush (the length along them changes far less: the cut by length didn't move
// measurably). The curve and the stroke go along y = 250 from x = 100 to x = 400, which is sent near the line at
// infinity: their last segment (from x = 200 for the curve, 385 for the stroke) is far from the window. Their Visible
// portion starts on the part near the window. Their mask rendered for a tile, then for the whole image, has the same
// pixels in the tile, and starts where the samples without a window start. The project format is 100x100, so that
// each tile is sampled in its own window (inside the format, every tile is sampled in the whole format:
// DabsAfterAFarSegmentDependOnTheWindowOnlyByRounding).
TEST_F(RotoRenderTest, VisiblePortionNearTheLineAtInfinityDoesNotDependOnTheWindow)
{
    const RectI tile(0, 0, 300, 500);
    const RectI whole(0, 0, 500, 500);
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "Small", 1.) );
    const struct
    {
        const char* name;
        bool isCurve;
        bool ribbon;
        bool natron25; // the Natron 2.5 brush, which cuts by count of samples
    }
    kinds[] = {
        { "open curve, Natron 2.5 brush", true, false, true },
        { "open curve, ribbon", true, true, false },
        { "stroke", false, false, false },
        { "stroke, Natron 2.5 brush", false, false, true },
    };

    for (const auto& kind : kinds) {
        SCOPED_TRACE(kind.name);
        const bool byCount = kind.natron25;
        NodePtr node = kind.isCurve ? makeRoto() : _nodes.create(PLUGINID_NATRON_ROTOPAINT);
        ASSERT_TRUE( bool(node) );
        RotoDrawableItemPtr item;
        std::vector<Point> samples; // without a window
        if (kind.isCurve) {
            BezierPtr curve = node->getRotoContext()->makeBezier(100., 250., kRotoOpenBezierBaseName, kTime, true);
            ASSERT_TRUE( bool(curve) );
            curve->addControlPoint(200., 250., kTime);
            curve->addControlPoint(400., 250., kTime);
            curve->setCurveFinished(true);
            ASSERT_TRUE( curve->isOpenBezier() );
            // straight from x = 100 to 200, then to 400 with the tangent at 200 to 300
            curve->setPointAtIndex(false, 0, kTime, 100., 250., 100., 250., 100., 250.);
            curve->setPointAtIndex(false, 1, kTime, 200., 250., 200., 250., 300., 250.);
            curve->setPointAtIndex(false, 2, kTime, 400., 250., 400., 250., 400., 250.);
            if (kind.ribbon) {
                ASSERT_NE( eRotoFeatherFallOffCurveNatron25, curve->getFeatherFallOffCurve(kTime) ) << "a ribbon";
                curve->getOpenSplineWidthKnob()->setValue(10.);
            } else {
                setFallOffCurve(curve, eRotoFeatherFallOffCurveNatron25); // painted with the brush
                curve->getBrushSizeKnob()->setValue(20.);
            }
            curve->setExtraMatrix(false, kTime, kNearInfinity);
            std::list<std::list<ParametricPoint> > segments;
            curve->evaluateAtTime_DeCasteljau_autoNbPoints(false, kTime, 0, &segments, NULL);
            for (const std::list<ParametricPoint>& segment : segments) {
                for (const ParametricPoint& p : segment) {
                    const Point q = { p.x, p.y };
                    samples.push_back(q);
                }
            }
            item = curve;
        } else {
            RotoStrokeItemPtr stroke = node->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
            ASSERT_TRUE( bool(stroke) );
            for (int i = 0; i <= 20; ++i) {
                Point p;
                p.x = 100. + 15. * i;
                p.y = 250.;
                ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
            }
            stroke->setStrokeFinished();
            stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
            stroke->getBrushSizeKnob()->setValue(20.);
            stroke->getNatron25BrushKnob()->setValue(kind.natron25);
            stroke->setExtraMatrix(false, kTime, kNearInfinity);
            std::list<std::list<std::pair<Point, double> > > strokes;
            stroke->evaluateStroke(0, kTime, &strokes);
            ASSERT_EQ(1u, strokes.size());
            for (const std::pair<Point, double>& p : strokes.front()) {
                samples.push_back(p.first);
            }
            item = stroke;
        }
        ASSERT_GT(samples.size(), 100000u) << "the samples of the segment near the line at infinity";
        const std::pair<Point, double> start = visibleStartPast250(samples, byCount);
        ASSERT_LT(start.first.x, 260.);
        ASSERT_GT(start.second, 0.);
        item->getBrushVisiblePortionKnob()->setValue(start.second, ViewSpec::all(), 0);

        // the tile first: the mask for the whole image then covers it, instead of the cached mask of the tile
        const ImagePtr tileMask = maskOver(item, 0, &tile);
        ASSERT_TRUE( bool(tileMask) );
        const ImagePtr wholeMask = maskOver(item, 0, &whole);
        ASSERT_TRUE( bool(wholeMask) );
        ASSERT_NE( tileMask.get(), wholeMask.get() );
        const Alpha inTile(tileMask), inWhole(wholeMask);
        int differences = 0;
        for (int y = tile.y1; y < tile.y2; ++y) {
            for (int x = tile.x1; x < tile.x2; ++x) {
                if ( inTile.at(x, y) != inWhole.at(x, y) ) {
                    if (differences < 5) {
                        ADD_FAILURE() << "pixel (" << x << ", " << y << "): " << inTile.at(x, y) << " for the tile, "
                                      << inWhole.at(x, y) << " for the whole image";
                    }
                    ++differences;
                }
            }
        }
        EXPECT_EQ(0, differences);
        // 15 px before and after the start along the image of y = 250, the line y = 250 + 0.625 x: past the radius
        // of the brush (10) and the width of the ribbon (10)
        const double dx = 15. / std::hypot(1., 0.625);
        const double dy = 0.625 * dx;
        for (int ofWhole = 0; ofWhole < 2; ++ofWhole) {
            SCOPED_TRACE(ofWhole ? "the whole image" : "the tile");
            const Alpha& alpha = ofWhole ? inWhole : inTile;
            EXPECT_EQ( 0., alpha.at( (int)(start.first.x - dx), (int)(start.first.y - dy) ) ) << "before the start";
            EXPECT_GT(alpha.at( (int)(start.first.x + dx), (int)(start.first.y + dy) ), 0.5) << "after it";
        }
    }
}

// #1954: the dabs of a stroke after a segment far from the render window, which crosses it, are where they are for
// another window, the same inside the format, and up to rounding past it. That segment, from x = 400 (near the line at
// infinity) to (150, 160), has its pieces far from the window replaced by their chords, which are a little shorter than
// the curve, and differently for each window: the length along the stroke, and so the places of the dabs after it,
// change with the window. The mask of a tile that meets the format of the node is sampled in the whole format, joined
// with the tile (samplingWindow() in RotoContext.cpp): two tiles inside the format are identical. A tile that reaches
// past the format (No Clip, or a region grown by a Mask or a Mix), one that straddles its edge included, is sampled in
// its own window. Measured there: up to 1.8e-6 of alpha (spacings 0.05 and 1), and for the Natron 2.5 brush, which
// paints in 8 bits, one pixel off by one step (1/255). The mask rendered for a tile, then for a larger window, is
// bounded just above that in the tile.
TEST_F(RotoRenderTest, DabsAfterAFarSegmentDependOnTheWindowOnlyByRounding)
{
    const RectI tile(0, 0, 300, 500);
    const RectI whole(0, 0, 500, 500);

    for (bool insideTheFormat : { true, false }) {
        SCOPED_TRACE(insideTheFormat ? "tiles inside the format" : "tiles that reach past the format");
        // the default format, which contains whole, or a 100x100 one, which both tiles go past
        std::unique_ptr<ProjectFormatScope> projectFormat;
        if (!insideTheFormat) {
            projectFormat.reset( new ProjectFormatScope( Format(0, 0, 100, 100, "Small", 1.) ) );
        }
        {
            Format f;
            appPTR->getTopLevelInstance()->getProject()->getProjectDefaultFormat(&f);
            const RectI format = f.toCanonicalFormat().toPixelEnclosing(0, 1.);
            ASSERT_EQ( insideTheFormat, format.contains(whole) );
        }
        for (bool natron25 : { false, true }) {
            SCOPED_TRACE(natron25 ? "Natron 2.5 brush" : "brush");
            NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
            ASSERT_TRUE( bool(rotoPaint) );
            RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
            ASSERT_TRUE( bool(stroke) );
            for (int i = 0; i <= 10; ++i) {
                Point p;
                p.x = (i == 0) ? 400. : 155. - 5. * i;
                p.y = (i == 1) ? 160. : 250.;
                ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
            }
            stroke->setStrokeFinished();
            stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
            stroke->getBrushSizeKnob()->setValue(20.);
            stroke->getNatron25BrushKnob()->setValue(natron25);
            stroke->setExtraMatrix(false, kTime, kNearInfinity);
            // the far segment crosses the whole image outside the tile: it has more samples for it
            std::list<std::list<std::pair<Point, double> > > forTile, forWhole;
            const RectD tileCanonical = tile.toCanonical_noClipping(0, 1.);
            const RectD wholeCanonical = whole.toCanonical_noClipping(0, 1.);
            stroke->evaluateStroke(0, kTime, &forTile, NULL, &tileCanonical);
            stroke->evaluateStroke(0, kTime, &forWhole, NULL, &wholeCanonical);
            ASSERT_EQ(1u, forTile.size());
            ASSERT_EQ(1u, forWhole.size());
            ASSERT_LT( forTile.front().size(), forWhole.front().size() );

            // the tile first: the mask for the whole image then covers it, instead of the cached mask of the tile
            const ImagePtr tileMask = maskOver(stroke, 0, &tile);
            ASSERT_TRUE( bool(tileMask) );
            const ImagePtr wholeMask = maskOver(stroke, 0, &whole);
            ASSERT_TRUE( bool(wholeMask) );
            ASSERT_NE( tileMask.get(), wholeMask.get() );
            const Alpha inTile(tileMask), inWhole(wholeMask);
            int covered = 0, differ = 0, beyond = 0;
            double largest = 0.;
            for (int y = tile.y1; y < tile.y2; ++y) {
                for (int x = tile.x1; x < tile.x2; ++x) {
                    const double d = std::abs( inTile.at(x, y) - inWhole.at(x, y) );
                    covered += (inWhole.at(x, y) > 0.5) ? 1 : 0;
                    largest = std::max(largest, d);
                    differ += (d > 0.) ? 1 : 0;
                    beyond += (d > 1e-5) ? 1 : 0;
                }
            }
            EXPECT_GT(covered, 1000) << "the stroke is in the tile";
            if (insideTheFormat) {
                EXPECT_EQ(0, differ) << "pixels that differ; the largest difference is " << largest;
            } else if (natron25) {
                EXPECT_LE(beyond, 5) << "pixels off by more than rounding";
                EXPECT_LE(largest, 1. / 255. + 1e-6);
            } else {
                EXPECT_EQ(0, beyond) << "pixels off by more than 1e-5; the largest difference is " << largest;
            }
        }
    }
}

// #1954: the mask of a stroke near the line at infinity is sampled in the format of the node (samplingWindow() in
// RotoContext.cpp), which is in no hash of the tree's nodes. When the project format changes, the mask cached in the old
// format is not used again (RotoPaint::onMetadataRefreshed() gives every item new node ages): the tile rendered again
// is the same as that of a new node, rendered only in the new format. The stroke is that of
// DabsAfterAFarSegmentDependOnTheWindowOnlyByRounding, whose dabs after its far segment move with the window, by
// rounding: the default format contains the tile, and a 100x100 one makes the tile its own window.
TEST_F(RotoRenderTest, MaskOfAStrokeNearTheLineAtInfinityFollowsTheProjectFormat)
{
    const RectI tile(0, 0, 300, 500);
    // a stroke of a new RotoPaint node (_nodes keeps it), or null
    auto makeStroke = [this]() {
        const NodePtr rotoPaint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
        RotoStrokeItemPtr stroke;
        if (rotoPaint) {
            stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
        }
        if (!stroke) {
            return stroke;
        }
        for (int i = 0; i <= 10; ++i) {
            Point p;
            p.x = (i == 0) ? 400. : 155. - 5. * i;
            p.y = (i == 1) ? 160. : 250.;
            stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) );
        }
        stroke->setStrokeFinished();
        stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
        stroke->getBrushSizeKnob()->setValue(20.);
        stroke->setExtraMatrix(false, kTime, kNearInfinity);

        return stroke;
    };

    const RotoStrokeItemPtr stroke = makeStroke();
    ASSERT_TRUE( bool(stroke) );
    const ImagePtr inTheDefaultFormat = maskOver(stroke, 0, &tile);
    ASSERT_TRUE( bool(inTheDefaultFormat) );
    const Alpha before(inTheDefaultFormat);

    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "Small", 1.) );
    const RotoStrokeItemPtr fresh = makeStroke();
    ASSERT_TRUE( bool(fresh) );
    const ImagePtr freshMask = maskOver(fresh, 0, &tile);
    ASSERT_TRUE( bool(freshMask) );
    const ImagePtr again = maskOver(stroke, 0, &tile);
    ASSERT_TRUE( bool(again) );
    const Alpha expected(freshMask), inTheNewFormat(again);
    int covered = 0, moved = 0, differ = 0;
    for (int y = tile.y1; y < tile.y2; ++y) {
        for (int x = tile.x1; x < tile.x2; ++x) {
            covered += (expected.at(x, y) > 0.5) ? 1 : 0;
            moved += ( before.at(x, y) != expected.at(x, y) ) ? 1 : 0;
            differ += ( inTheNewFormat.at(x, y) != expected.at(x, y) ) ? 1 : 0;
        }
    }
    EXPECT_GT(covered, 1000) << "the stroke is in the tile";
    ASSERT_GT(moved, 0) << "the dabs of the two formats are where they are for the other: the test shows nothing";
    EXPECT_EQ(0, differ) << "pixels of the mask rendered again that differ from the new node's";
}

// The same curve drawn as a ribbon, as a new open shape is (#2330), of width 10: the ribbon is sampled near the render
// window too (RotoContext.cpp, sampleOpenSpline()), and its pieces that reach beyond the range of int are clipped to
// the window before their pixels are converted to int (drawOpenSpline()). Before, the piece from the start of the curve,
// which crosses the window, reached 1e10 px: its range of pixels overflowed (INT_MIN on x86-64), and the ribbon drew
// nothing but its rounded start.
TEST_F(RotoRenderTest, OpenShapeRibbonNearTheLineAtInfinityRendersItsImage)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr curve = roto->getRotoContext()->makeBezier(100., 250., kRotoOpenBezierBaseName, kTime, true);
    ASSERT_TRUE( bool(curve) );
    curve->addControlPoint(400., 250., kTime);
    curve->setCurveFinished(true);
    ASSERT_TRUE( curve->isOpenBezier() );
    curve->setPointAtIndex(false, 0, kTime, 100., 250., 100., 250., 400., 250.);
    curve->getOpenSplineWidthKnob()->setValue(10.);
    curve->setExtraMatrix(false, kTime, kNearInfinity);
    ASSERT_NE( eRotoFeatherFallOffCurveNatron25, curve->getFeatherFallOffCurve(kTime) ) << "a ribbon";
    const RectI image(0, 0, 500, 500);
    const auto start = std::chrono::steady_clock::now();
    const Alpha alpha( renderFrame(roto, 0, image) );
    EXPECT_LT(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count(), 20);
    // the image of y = 250 is the line y = 250 + 0.625 x, from (133.3, 333.3), the image of the start, on
    EXPECT_GT(alpha.at(250, 406), 0.5) << "on the curve";
    // the ribbon's width (10) on each side: (350, 462) is 5.7 px from the line, (350, 440) 24 px
    EXPECT_EQ(1., alpha.at(350, 462)) << "inside the ribbon";
    EXPECT_EQ(0., alpha.at(350, 440)) << "past its edge";
    EXPECT_EQ(0., alpha.at(250, 300)) << "away from it";
    EXPECT_EQ(0., alpha.at(100, 250)) << "before its start";
}

namespace {
// Sets the Clip To of a Roto or RotoPaint node (#2330) to the option of that ID; false if it has none
bool
setClipType(const NodePtr& roto,
            const char* id)
{
    KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("clipType") );

    if (!clipType) {
        return false;
    }
    clipType->setValueFromID(id, 0);

    return clipType->getActiveEntry().id == id;
}

void
expectRect(const RectD& expected,
           const RectD& actual,
           const char* what)
{
    EXPECT_EQ(expected.x1, actual.x1) << what << ", x1";
    EXPECT_EQ(expected.y1, actual.y1) << what << ", y1";
    EXPECT_EQ(expected.x2, actual.x2) << what << ", x2";
    EXPECT_EQ(expected.y2, actual.y2) << what << ", y2";
}
} // anonymous namespace

// #2330: Clip To clips the output of a Roto or RotoPaint node as the reference host does. Measured with it (17.1v3),
// the bbox of its output is the union of the Bg input's bbox B and of the shapes S, clipped to: nothing (No Clip),
// B (BBox; no clip without a Bg input), the format F of the Bg input (Format; the node's format, the project's,
// without a Bg), the union of B and F (F without a Bg), or their intersection (F without a Bg). Without any shape
// drawn at the frame, the Bg input is passed through, unclipped. Here a 200x200 project; a Bg of format 200x200
// whose RoD is (50, -20)-(350, 80); a shape from x -50 to 450, y 20 to 60, which goes past both.
TEST_F(RotoRenderTest, ClipToMatchesReferenceHost)
{
    ProjectFormatScope projectFormat( Format(0, 0, 200, 200, "ClipTo", 1.) );
    for ( const char* pluginID : { PLUGINID_NATRON_ROTO, PLUGINID_NATRON_ROTOPAINT } ) {
        SCOPED_TRACE(pluginID);
        const double background[4] = { 0.2, 0.4, 0.6, 1. };
        NodePtr roto = makeRotoOverBackground(_nodes, pluginID, background);
        ASSERT_TRUE( bool(roto) );
        NodePtr bg = roto->getInput(0);
        ASSERT_TRUE( bool(bg) );
        KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") );
        KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") );
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") );
        ASSERT_TRUE(extent && bottomLeft && size);
        extent->setValueFromID("size", 0);
        bottomLeft->setValues(50., -20., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        size->setValues(300., 100., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        const RectD bgRod(50., -20., 350., 80.);
        expectRect( bgRod, regionOfDefinition(bg), "the Bg" );
        ASSERT_EQ( RectI(0, 0, 200, 200), bg->getEffectInstance()->getOutputFormat() ) << "the format of the Bg";

        KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("clipType") );
        ASSERT_TRUE( bool(clipType) );
        EXPECT_EQ( std::string("format"), clipType->getActiveEntry().id ) << "a new node: the default of the reference host";

        // without a shape, the Bg passes through whatever Clip To is
        for ( const char* id : { "none", "bbox", "format", "union", "intersect" } ) {
            SCOPED_TRACE(id);
            ASSERT_TRUE( setClipType(roto, id) );
            expectRect( bgRod, regionOfDefinition(roto), "no shape" );
        }

        BezierPtr shape = makePolygon(roto->getRotoContext(), { {-50., 60.}, {450., 60.}, {450., 20.}, {-50., 20.} }, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setColor(kTime, 1., 0.5, 0.25);
        ASSERT_TRUE( setClipType(roto, "none") );
        const RectD unclipped = regionOfDefinition(roto);
        EXPECT_LE(unclipped.x1, -50.);
        EXPECT_GE(unclipped.x2, 450.);
        EXPECT_EQ(-20., unclipped.y1);
        EXPECT_EQ(80., unclipped.y2);
        const struct
        {
            const char* id;
            RectD rod;
        } cases[] = {
            { "none", unclipped },
            { "bbox", bgRod },
            { "format", RectD(0., 0., 200., 80.) },
            { "union", RectD(0., -20., 350., 80.) },
            { "intersect", RectD(50., 0., 200., 80.) },
        };
        for (const auto& c : cases) {
            SCOPED_TRACE(c.id);
            ASSERT_TRUE( setClipType(roto, c.id) );
            expectRect( c.rod, regionOfDefinition(roto), "with the shape" );
            // the shape is drawn inside the region, and the output is black outside it
            const Alpha image( renderFrame( roto, 0, RectI(-100, -50, 500, 250) ) );
            for (int x : { -40, 10, 60, 190, 210, 340, 360, 440 }) {
                const bool inside = (c.rod.x1 <= x) && (x < c.rod.x2);
                EXPECT_EQ(inside ? 1. : 0., image.at(x, 40)) << "x=" << x << ", in the shape";
                EXPECT_EQ(inside ? 1. : 0., image.channelAt(x, 40, 0)) << "x=" << x << ", the red of the shape";
            }
        }

        // without a Bg: BBox doesn't clip, the others clip to the project format
        roto->disconnectInput(0);
        ASSERT_FALSE( roto->getInput(0) );
        ASSERT_TRUE( setClipType(roto, "none") );
        const RectD shapeOnly = regionOfDefinition(roto);
        EXPECT_LE(shapeOnly.x1, -50.);
        EXPECT_GE(shapeOnly.x2, 450.);
        ASSERT_TRUE( setClipType(roto, "bbox") );
        expectRect( shapeOnly, regionOfDefinition(roto), "BBox without a Bg" );
        for ( const char* id : { "format", "union", "intersect" } ) {
            SCOPED_TRACE(id);
            ASSERT_TRUE( setClipType(roto, id) );
            expectRect( RectD(0., shapeOnly.y1, 200., shapeOnly.y2), regionOfDefinition(roto), "without a Bg" );
        }
        // a shape not drawn at the frame (its life time is another frame) is as no shape: no clip, as in the
        // reference host
        roto->connectInput(bg, 0);
        shape->getLifeTimeKnob()->setValueFromID("Single", 0);
        shape->getLifeTimeFrameKnob()->setValue( (int)kTime + 4 );
        ASSERT_TRUE( setClipType(roto, "format") );
        expectRect( bgRod, regionOfDefinition(roto), "a shape drawn at another frame" );
        expectRect( RectD(0., 0., 200., 80.), regionOfDefinition(roto, 0, kTime + 4), "at the frame of the shape" );
        // and so is a shape that is not activated (the reference host's disabled shape)
        shape->getLifeTimeKnob()->setValueFromID("All", 0);
        expectRect( RectD(0., 0., 200., 80.), regionOfDefinition(roto), "the shape at every frame" );
        shape->setGloballyActivated(false, true);
        expectRect( bgRod, regionOfDefinition(roto), "a shape that is not activated" );
        roto->getRotoContext()->removeItem(shape);
    }
}

// #2330: Natron 2.5 and earlier never clipped the output of a Roto node (Clip To, No Clip). A project saved by Natron
// 2.5 (here a project saved by this Natron, its version set to 2.5, without the new parameter) opens with No Clip, and
// keeps it when saved again; a new node and a project saved by 2.6 clip to the format. A shape past the 200x200
// project format, over a Bg of the format.
TEST_F(RotoRenderTest, ClipToOfA25ProjectIsNoClip)
{
    ProjectFormatScope projectFormat( Format(0, 0, 200, 200, "ClipTo25", 1.) );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        // not in _nodes: loading the project below destroys them
        NodePtr bg = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        ASSERT_TRUE( bool(bg) );
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        roto->setScriptName("Roto1");
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("clipType") );
        ASSERT_TRUE( bool(clipType) );
        EXPECT_EQ( std::string("format"), clipType->getActiveEntry().id ) << "a new node";
        BezierPtr shape = makePolygon(roto->getRotoContext(), { {100., 150.}, {300., 150.}, {300., 50.}, {100., 50.} }, 0.);
        ASSERT_TRUE( bool(shape) );
        EXPECT_EQ( 200., regionOfDefinition(roto).x2 );
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("clip.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("clip.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    // (Clip To is not saved at its default value: the project is as Natron 2.5 saved it)
    ASSERT_FALSE( text.contains("clipType") );
    QFile file25( dir + QString::fromUtf8("clip-2.5.ntp") );
    ASSERT_TRUE( file25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), file25.write(text) );
    file25.close();

    // loaded as saved by 2.5: No Clip, the shape is drawn past the format; saved again by 2.6 and loaded: still No Clip
    for (const char* name : { "clip-2.5.ntp", "clip-resaved.ntp" }) {
        SCOPED_TRACE(name);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        NodePtr roto = project->getNodeByName("Roto1");
        ASSERT_TRUE( bool(roto) );
        KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("clipType") );
        ASSERT_TRUE( bool(clipType) );
        EXPECT_EQ( std::string("none"), clipType->getActiveEntry().id );
        EXPECT_LE( 300., regionOfDefinition(roto).x2 );
        const Alpha image( renderFrame( roto, 0, RectI(0, 0, 400, 200) ) );
        EXPECT_EQ( 1., image.at(250, 100) ) << "past the format";
        if ( std::string(name) == "clip-2.5.ntp" ) {
            ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("clip-resaved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
        }
    }

    // the same project saved by 2.6 clips to the format
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("clip.ntp") ) );
    NodePtr roto = project->getNodeByName("Roto1");
    ASSERT_TRUE( bool(roto) );
    EXPECT_EQ( 200., regionOfDefinition(roto).x2 );
    const Alpha image( renderFrame( roto, 0, RectI(0, 0, 400, 200) ) );
    EXPECT_EQ( 1., image.at(150, 100) ) << "inside the format";
    EXPECT_EQ( 0., image.at(250, 100) ) << "past the format";
}

// #2330: Clip To of a copy (the clipboard) and of a PyPlug of Natron 2.5 is No Clip, as for a project of Natron 2.5
// (ClipToOfA25ProjectIsNoClip): Natron 2.5 never clipped
TEST_F(RotoRenderTest, ClipToOfANatron25CopyOrPyPlugIsNoClip)
{
    expectNatron25ValueOfCopiesAndPyPlugs("clipType", "none", "format");
}

// #2330: Clip To Format clips to the format of the Bg input, not to the project's, as the reference host does (its
// 60x40 source over a 100x100 project, in its measurements): here a Bg of size (0, 0)-(60, 40), reformatted to
// it, under a shape from x -50 to 450, y 20 to 60, in a 200x200 project. Each option gives (0, 0)-(60, 40), BBox too;
// the project format would give x 0 to 200.
TEST_F(RotoRenderTest, ClipToTheFormatOfTheBg)
{
    ProjectFormatScope projectFormat( Format(0, 0, 200, 200, "ClipToBgFormat", 1.) );
    for ( const char* pluginID : { PLUGINID_NATRON_ROTO, PLUGINID_NATRON_ROTOPAINT } ) {
        SCOPED_TRACE(pluginID);
        const double background[4] = { 0.2, 0.4, 0.6, 1. };
        NodePtr roto = makeRotoOverBackground(_nodes, pluginID, background);
        ASSERT_TRUE( bool(roto) );
        // the Constant of the Bg, of size 60x40 and reformatted to it
        NodePtr constant = roto->getInput(0);
        ASSERT_TRUE( bool(constant) );
        KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( constant->getKnobByName("extent") );
        KnobBoolPtr reformat = std::dynamic_pointer_cast<KnobBool>( constant->getKnobByName("reformat") );
        KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( constant->getKnobByName("bottomLeft") );
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( constant->getKnobByName("size") );
        ASSERT_TRUE(extent && reformat && bottomLeft && size);
        extent->setValueFromID("size", 0);
        reformat->setValue(true);
        bottomLeft->setValues(0., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        size->setValues(60., 40., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        ASSERT_EQ( RectI(0, 0, 60, 40), constant->getEffectInstance()->getOutputFormat() ) << "the format of the Bg";
        BezierPtr shape = makePolygon(roto->getRotoContext(), { {-50., 60.}, {450., 60.}, {450., 20.}, {-50., 20.} }, 0.);
        ASSERT_TRUE( bool(shape) );
        for ( const char* id : { "bbox", "format", "union", "intersect" } ) {
            SCOPED_TRACE(id);
            ASSERT_TRUE( setClipType(roto, id) );
            expectRect( RectD(0., 0., 60., 40.), regionOfDefinition(roto), "with the shape" );
        }
    }
}

// #2330: as in the reference host, Clip To also clips the paint strokes, and where a Mask input mixes the output with
// the Bg, the region of definition covers the Bg's too. Measured with it: a paint stroke from x -20 to 130 over a
// 100x100 project, without a Bg, has the bbox of the stroke with No Clip and BBox, and x 0 to 100 with the three
// others; with a Bg from x 30 to 130, a Mask and Format (through a Transform after the node, TestRotoParity's
// clip_mask_island_past), the bbox covers the Bg, and past the format the output is black where the Mask is 1 (neither
// the Bg nor a shape wholly past the format, at x 104 to 110) and the Bg where it is 0. Here a stroke from x -50 to 450
// over the 200x200 project, and the Bg of ClipToMatchesReferenceHost, (50, -20)-(350, 80). A Mix below 1 mixes the
// output with the Bg as a Mask does, and a shape that draws nothing (a single point) leaves the Bg unclipped, in the
// region of definition and in the render alike.
TEST_F(RotoRenderTest, ClipToClipsTheStrokesAndTheMaskedOutput)
{
    ProjectFormatScope projectFormat( Format(0, 0, 200, 200, "ClipToStroke", 1.) );
    NodePtr paint = _nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(paint) );
    RotoStrokeItemPtr stroke = paint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE( bool(stroke) );
    std::vector<RotoPoint> points;
    for (int i = 0; i <= 50; ++i) {
        points.push_back( RotoPoint(-50. + 10. * i, 40., 1., 0.01 * i) ); // 10 ms apart
    }
    stroke->addStroke(points);
    stroke->setStrokeFinished();
    KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("lifeTime") );
    ASSERT_TRUE( bool(lifeTime) );
    lifeTime->setValue(0); // All
    stroke->getBrushSizeKnob()->setValue(20.);
    stroke->getBrushHardnessKnob()->setValue(1.);
    ASSERT_TRUE( setClipType(paint, "none") );
    const RectD unclipped = regionOfDefinition(paint);
    EXPECT_LE(unclipped.x1, -50.);
    EXPECT_GE(unclipped.x2, 450.);
    for ( const char* id : { "none", "bbox", "format", "union", "intersect" } ) {
        SCOPED_TRACE(id);
        ASSERT_TRUE( setClipType(paint, id) );
        const bool clips = std::string(id) != "none" && std::string(id) != "bbox";
        expectRect( clips ? RectD(0., unclipped.y1, 200., unclipped.y2) : unclipped, regionOfDefinition(paint), "the stroke" );
        const Alpha image( renderFrame( paint, 0, RectI(-100, 0, 500, 100) ) );
        EXPECT_EQ(1., image.at(100, 40)) << "in the format";
        EXPECT_EQ(clips ? 0. : 1., image.at(300, 40)) << "past the format";
    }

    // a Bg past the format, and a Mask input (a square of a Roto node from (100, 0) to (300, 60))
    const double background[4] = { 0.2, 0.4, 0.6, 1. };
    NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(roto) );
    NodePtr bg = roto->getInput(0);
    KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") );
    KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") );
    ASSERT_TRUE(extent && bottomLeft && size);
    extent->setValueFromID("size", 0);
    bottomLeft->setValues(50., -20., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    size->setValues(300., 100., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    const RectD bgRod(50., -20., 350., 80.);
    // a shape from x 60 to 380, past the format and past the Bg
    BezierPtr shape = makePolygon(roto->getRotoContext(), { {60., 30.}, {380., 30.}, {380., 10.}, {60., 10.} }, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->setColor(kTime, 1., 0.5, 0.25);
    ASSERT_TRUE( setClipType(roto, "format") );
    expectRect( RectD(50., 0., 200., 80.), regionOfDefinition(roto), "without the mask" );
    // the host's mix of the clipped output with the Bg (mix: the mix, or the mask's 1): in the shape, in the Bg and past
    // the format (250, 20), where Format and Intersect clip the shape, (1 - mix) * Bg with a Mix and nothing with the
    // Mask (1 there), else the shape mixed with the Bg; in the shape, past the Bg (370, 20), nothing where the shape is
    // clipped (the Bg is transparent there); in the Bg, past the format (250, 70), out of the mask: the Bg with the Mask
    const auto expectOutput = [&](const std::string& id, double mix, bool masked) {
        const bool clips = id != "none";
        const bool clipsInTheBg = id == "format" || id == "intersect";
        expectRect( clips ? RectD(50., -20., 350., 80.) : RectD(50., -20., 380., 80.), regionOfDefinition(roto), "the RoD" );
        const Alpha image( renderFrame( roto, 0, RectI(0, -20, 400, 100) ) );
        const double bgInTheMask = masked ? 0. : 1. - mix; // the Bg's share where the shape is clipped, at (250, 20)
        const double bgOutOfTheMask = masked ? 1. : 1. - mix; // and at (250, 70)
        EXPECT_NEAR(clipsInTheBg ? bgInTheMask : 1., image.at(250, 20), 1e-6) << "in the Bg";
        EXPECT_NEAR(clipsInTheBg ? bgInTheMask * 0.2 : mix + (1. - mix) * 0.2, image.channelAt(250, 20, 0), 1e-6) << "in the Bg: the Bg, or the shape mixed with it";
        EXPECT_NEAR(clips ? 0. : mix, image.at(370, 20), 1e-6) << "past the Bg";
        EXPECT_NEAR(clipsInTheBg ? bgOutOfTheMask : 1., image.at(250, 70), 1e-6) << "the Bg";
        EXPECT_NEAR(clipsInTheBg ? bgOutOfTheMask * 0.2 : 0.2, image.channelAt(250, 70, 0), 1e-6) << "the Bg";
    };
    // a Mix of 0.5 (the identity window below needs a Mask)
    KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName("hostMix") );
    ASSERT_TRUE( bool(mix) );
    mix->setValue(0.5);
    for ( const char* id : { "none", "bbox", "format", "union", "intersect" } ) {
        SCOPED_TRACE( std::string("mix 0.5, ") + id );
        ASSERT_TRUE( setClipType(roto, id) );
        expectOutput(id, 0.5, false);
    }
    mix->setValue(1.);
    // a Mask input, a square of a Roto node from (100, 0) to (400, 60)
    NodePtr mask = makeRoto();
    ASSERT_TRUE( bool(mask) );
    ASSERT_TRUE( bool( makePolygon(mask->getRotoContext(), { {100., 60.}, {400., 60.}, {400., 0.}, {100., 0.} }, 0.) ) );
    ASSERT_TRUE( setClipType(mask, "none") ); // the mask past the format too
    ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
    ASSERT_TRUE( roto->isMaskEnabled(kMaskInput) );
    for ( const char* id : { "none", "bbox", "format", "union", "intersect" } ) {
        SCOPED_TRACE( std::string("mask, ") + id );
        ASSERT_TRUE( setClipType(roto, id) );
        expectOutput(id, 1., true);
        // a render window that the mask doesn't reach (the identity on the Bg) gives the same
        const Alpha outOfTheMask( renderFrame( roto, 0, RectI(210, 65, 340, 80) ) );
        EXPECT_EQ(1., outOfTheMask.at(250, 70)) << "the identity";
    }
    // Premultiply by Shapes doesn't apply to the Bg where the mask mixes it in: it passes through
    KnobBoolPtr premultiply = std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName("premultiply") );
    KnobChoicePtr premultiplyBy = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("premultiplyBy") );
    ASSERT_TRUE(premultiply && premultiplyBy);
    premultiply->setValue(true);
    premultiplyBy->setValueFromID("shapes", 0);
    ASSERT_TRUE( setClipType(roto, "format") );
    {
        const Alpha image( renderFrame( roto, 0, RectI(0, -20, 400, 100) ) );
        EXPECT_NEAR(0., image.channelAt(250, 20, 0), 1e-6) << "premultiplied: past the format, in the mask";
        EXPECT_NEAR(0.2, image.channelAt(250, 70, 0), 1e-6) << "premultiplied: the Bg, past the format, out of the mask";
        EXPECT_NEAR(0.25, image.channelAt(150, 20, 2), 1e-6) << "premultiplied: the shape, in the format";
    }
    premultiply->setValue(false);

    // a shape that draws nothing: the Bg passes through unclipped, in the RoD and in the render
    NodePtr single = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(single) );
    NodePtr singleBg = single->getInput(0);
    std::dynamic_pointer_cast<KnobChoice>( singleBg->getKnobByName("extent") )->setValueFromID("size", 0);
    std::dynamic_pointer_cast<KnobDouble>( singleBg->getKnobByName("bottomLeft") )->setValues(50., -20., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::dynamic_pointer_cast<KnobDouble>( singleBg->getKnobByName("size") )->setValues(300., 100., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    BezierPtr point = single->getRotoContext()->makeBezier(60., 10., kRotoBezierBaseName, kTime, false);
    ASSERT_TRUE( bool(point) );
    ASSERT_TRUE( setClipType(single, "format") );
    expectRect( bgRod, regionOfDefinition(single), "a single point" );
    const Alpha image( renderFrame( single, 0, RectI(0, -20, 400, 100) ) );
    EXPECT_EQ(1., image.at(250, 70)) << "a single point, past the format";
}

namespace {
// The parameter of the node of the given name, which the parameters of the selected shapes follow
KnobDoublePtr
panelKnob(const NodePtr& roto,
          const std::string& name)
{
    return std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName(name) );
}

KnobColorPtr
panelColorKnob(const NodePtr& roto)
{
    return std::dynamic_pointer_cast<KnobColor>( roto->getKnobByName("color") );
}

// Sets the color of a shape as the Python ColorParam.set() does
void
setColor(const KnobColorPtr& knob,
         double r,
         double g,
         double b)
{
    knob->beginChanges();
    knob->setValue(r, ViewSpec::current(), 0);
    knob->setValue(g, ViewSpec::current(), 1);
    knob->setValue(b, ViewSpec::current(), 2);
    knob->endChanges();
}

// Expects the color of shape at time
void
expectColor(const RotoDrawableItemPtr& shape,
            double time,
            double r,
            double g,
            double b,
            const char* what)
{
    double color[3];
    shape->getColor(time, color);
    EXPECT_DOUBLE_EQ(r, color[0]) << what << ", red";
    EXPECT_DOUBLE_EQ(g, color[1]) << what << ", green";
    EXPECT_DOUBLE_EQ(b, color[2]) << what << ", blue";
}

// The selected shapes of the tests of #2509, a and b, on a Roto node
class RotoSelectionTest
    : public RotoRenderTest
{
protected:
    // a and b, selected if select
    bool makeShapes(bool select = true)
    {
        roto = makeRoto();
        if (!roto) {
            return false;
        }
        context = roto->getRotoContext();
        a = makePolygon(context, kSquare, 0.);
        b = makePolygon(context, kSquare, 0.);
        if (!a || !b) {
            return false;
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);
        if (select) {
            selectBoth();
        }

        return true;
    }

    void selectBoth()
    {
        context->select(a, RotoItem::eSelectionReasonOther);
        context->select(b, RotoItem::eSelectionReasonOther);
    }

    NodePtr roto;
    RotoContextPtr context;
    BezierPtr a, b;
};

const double kKeyTime = 5.;
} // anonymous namespace

// #2509: a value set from a script on a parameter of one of several selected shapes (the Python Param.set(),
// setValueAtTime() and reset() call these KnobDouble functions) is that shape's only: the other selected shapes keep
// their values, also after the selection is cleared. The panel of the node still sets every selected shape.
TEST_F(RotoSelectionTest, ValueSetOnOneOfSeveralSelectedShapes)
{
    ASSERT_TRUE( makeShapes() );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    const KnobDoublePtr panelFallOff = panelKnob(roto, "featherFallOff");
    const KnobColorPtr panelColor = panelColorKnob(roto);
    ASSERT_TRUE(panelOpacity && panelFallOff && panelColor);

    // the panel sets both shapes
    panelOpacity->setValue(0.8, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    panelFallOff->setValue(2., ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    for (const BezierPtr& shape : { a, b }) {
        EXPECT_DOUBLE_EQ( 0.8, shape->getOpacity(kTime) );
        EXPECT_DOUBLE_EQ( 2., shape->getFeatherFallOff(kTime) );
    }

    // a value: Param.set()
    a->getOpacityKnob()->setValue(0.25, ViewSpec::current(), 0);
    // a keyframe: Param.setValueAtTime()
    b->getColorKnob()->setValueAtTime(kKeyTime, 0.5, ViewSpec::current(), 0);
    // the default value: Param.reset()
    b->getFeatherFallOffKnob()->resetToDefaultValueWithoutSecretNessAndEnabledNess(0);

    const auto check = [&](const char* when) {
        SCOPED_TRACE(when);
        EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(kTime) ) << "the value set";
        EXPECT_DOUBLE_EQ( 0.8, b->getOpacity(kTime) ) << "the other shape";
        expectColor(b, kKeyTime, 0.5, 1., 1., "the keyframe set");
        EXPECT_TRUE( b->getColorKnob()->isAnimated(0) );
        expectColor(a, kKeyTime, 1., 1., 1., "the other shape");
        EXPECT_FALSE( a->getColorKnob()->isAnimated(0) ) << "the other shape";
        EXPECT_DOUBLE_EQ( 1., b->getFeatherFallOff(kTime) ) << "the default value";
        EXPECT_DOUBLE_EQ( 2., a->getFeatherFallOff(kTime) ) << "the other shape";
    };
    check("selected");
    EXPECT_DOUBLE_EQ( 0.8, panelOpacity->getValue() ) << "the panel";
    EXPECT_FALSE( panelColor->isAnimated(0) ) << "the panel";
    EXPECT_DOUBLE_EQ( 2., panelFallOff->getValue() ) << "the panel";
    context->clearSelection(RotoItem::eSelectionReasonOther);
    check("deselected");
}

// #2509: a value set from a script on a parameter of the only selected shape is its value: it goes to the parameter of
// the node, which the shape follows, also when it is a keyframe or the default value (#2352).
TEST_F(RotoSelectionTest, ValueSetOnTheOnlySelectedShape)
{
    ASSERT_TRUE( makeShapes(false) );
    context->select(a, RotoItem::eSelectionReasonOther);
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    const KnobDoublePtr panelFallOff = panelKnob(roto, "featherFallOff");
    const KnobColorPtr panelColor = panelColorKnob(roto);
    ASSERT_TRUE(panelOpacity && panelFallOff && panelColor);

    panelFallOff->setValue(2., ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_DOUBLE_EQ( 2., a->getFeatherFallOff(kTime) );
    a->getOpacityKnob()->setValue(0.25, ViewSpec::current(), 0);
    a->getColorKnob()->setValueAtTime(kKeyTime, 0.5, ViewSpec::current(), 0);
    a->getFeatherFallOffKnob()->resetToDefaultValueWithoutSecretNessAndEnabledNess(0);

    EXPECT_DOUBLE_EQ( 0.25, panelOpacity->getValue() ) << "the panel";
    EXPECT_TRUE( panelColor->isAnimated(0) ) << "the panel";
    EXPECT_DOUBLE_EQ( 0.5, panelColor->getValueAtTime(kKeyTime, 0) ) << "the panel";
    EXPECT_DOUBLE_EQ( 1., panelFallOff->getValue() ) << "the panel";
    const auto check = [&](const char* when) {
        SCOPED_TRACE(when);
        EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(kTime) );
        expectColor(a, kKeyTime, 0.5, 1., 1., "the keyframe");
        EXPECT_DOUBLE_EQ( 1., a->getFeatherFallOff(kTime) );
    };
    check("selected");
    context->clearSelection(RotoItem::eSelectionReasonOther);
    check("deselected");
}

// #2509: shapes with different values keep them when they are selected together; the selection of a shape gave its
// values to the panel, and so to the shapes already selected. The panel shows the first one's, and an edit of the
// panel sets them all.
TEST_F(RotoSelectionTest, ShapesKeepTheirValuesWhenSelectedTogether)
{
    ASSERT_TRUE( makeShapes(false) );
    a->getOpacityKnob()->setValue(0.3);
    b->getOpacityKnob()->setValue(0.7);
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    selectBoth();
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(kTime) ) << "selected";
    EXPECT_DOUBLE_EQ( 0.7, b->getOpacity(kTime) ) << "selected";
    EXPECT_DOUBLE_EQ( 0.3, panelOpacity->getValue() ) << "the panel";
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(kTime) ) << "deselected";
    EXPECT_DOUBLE_EQ( 0.7, b->getOpacity(kTime) ) << "deselected";

    selectBoth();
    panelOpacity->setValue(0.5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_DOUBLE_EQ( 0.5, a->getOpacity(kTime) ) << "after an edit of the panel";
    EXPECT_DOUBLE_EQ( 0.5, b->getOpacity(kTime) ) << "after an edit of the panel";
    panelOpacity->setValue(0.4, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.4, a->getOpacity(kTime) ) << "after another edit, deselected";
    EXPECT_DOUBLE_EQ( 0.4, b->getOpacity(kTime) ) << "after another edit, deselected";
}

// #2533: the undo of a panel edit of shapes selected together gives each its own value back. The undo commands of the
// GUI that edit a parameter of a node (Gui/KnobUndoCommand.h and .cpp: an edit in the panel, an overlay drag, a paste,
// Reset to default; Gui/CurveEditorUndoRedo.cpp: Set Key, Remove Key) record the shapes that keep their own value with
// RotoItemKnobStates::record() before the edit, and after they set the panel back on undo, give them their value back
// (RotoItemKnobStates::restore()). A and B have opacities 0.3 and 0.7, the panel sets 0.6, Undo: 0.3 and 0.7, not the
// panel's former 0.3 for both; Redo: 0.6 for both again. C's opacity is linked to a parameter of another node: the
// edit doesn't change it, and the undo leaves the link.
TEST_F(RotoSelectionTest, PanelEditUndoGivesTheShapesTheirOwnValues)
{
    ASSERT_TRUE( makeShapes(false) );
    a->getOpacityKnob()->setValue(0.3);
    b->getOpacityKnob()->setValue(0.7);
    const BezierPtr c = makePolygon(context, kSquare, 0.);
    const NodePtr other = makeRoto();
    ASSERT_TRUE(c && other);
    const KnobDoublePtr otherOpacity = panelKnob(other, "opacity");
    ASSERT_TRUE(otherOpacity);
    otherOpacity->setValue(0.2);
    context->clearSelection(RotoItem::eSelectionReasonOther); // a new shape is selected
    ASSERT_TRUE( c->getOpacityKnob()->slaveTo(0, otherOpacity, 0) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    selectBoth();
    context->select(c, RotoItem::eSelectionReasonOther);
    ASSERT_DOUBLE_EQ( 0.3, panelOpacity->getValue() ) << "the panel";

    // the panel's edit (redo() of the undo command)
    RotoItemKnobStates states;
    states.record(panelOpacity);
    panelOpacity->setValue(0.6, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_DOUBLE_EQ( 0.6, a->getOpacity(kTime) ) << "after an edit of the panel";
    EXPECT_DOUBLE_EQ( 0.6, b->getOpacity(kTime) ) << "after an edit of the panel";
    EXPECT_DOUBLE_EQ( 0.2, c->getOpacity(kTime) ) << "linked to the other node";
    // its undo
    panelOpacity->setValue(0.3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    states.restore();
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(kTime) ) << "after the undo";
    EXPECT_DOUBLE_EQ( 0.7, b->getOpacity(kTime) ) << "after the undo";
    EXPECT_EQ( KnobIPtr(otherOpacity), c->getOpacityKnob()->getMaster(0).second ) << "after the undo, the user's link";
    // its redo
    states.record(panelOpacity); // nothing: already recorded
    panelOpacity->setValue(0.6, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_DOUBLE_EQ( 0.6, a->getOpacity(kTime) ) << "after the redo";
    EXPECT_DOUBLE_EQ( 0.6, b->getOpacity(kTime) ) << "after the redo";
    // a second undo
    panelOpacity->setValue(0.3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    states.restore();
    EXPECT_DOUBLE_EQ( 0.7, b->getOpacity(kTime) ) << "after the second undo";
    panelOpacity->setValue(0.6, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.6, b->getOpacity(kTime) ) << "after the redo, deselected";
    EXPECT_EQ( KnobIPtr(otherOpacity), c->getOpacityKnob()->getMaster(0).second ) << "deselected, the user's link";
}

// #2509: a part of a parameter (the red of a color) set from a script on one selected shape, then the whole color on
// the other one: each shape keeps what was set on it. The whole color is set as the Python ColorParam.set() does (one
// dimension at a time), or with setValues() (the shape list's color swatch, RotoPanel); either way it is set on the
// only selected shape that still follows the panel, so it goes to the panel, with the part that the other shape no
// longer follows.
TEST_F(RotoSelectionTest, PartsOfAColorSetOnEachShape)
{
    const struct
    {
        const char* name;
        std::function<void (const KnobColorPtr&)> setWholeColor;
    } cases[] = {
        { "set()", [](const KnobColorPtr & k) { setColor(k, 0.5, 0.6, 1.); } },
        {   "setValues()", [](const KnobColorPtr & k) {
                k->setValues(0.5, 0.6, 1., ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
            }
        },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.name);
        ASSERT_TRUE( makeShapes() );
        b->getColorKnob()->setValue(0.2, ViewSpec::current(), 0);
        c.setWholeColor( a->getColorKnob() );
        const auto check = [&](const char* when) {
            SCOPED_TRACE(when);
            expectColor(a, kTime, 0.5, 0.6, 1., "a");
            expectColor(b, kTime, 0.2, 1., 1., "b");
        };
        check("selected");
        context->clearSelection(RotoItem::eSelectionReasonOther);
        check("deselected");
    }
}

// #2509: a script that changes an existing keyframe of a selected shape (setValueAtTime() at its time, which emits no
// keyFrameSet, only valueChanged) changes that shape's, also when it is the only selected shape, and the change stays
// after the selection is cleared.
TEST_F(RotoSelectionTest, ExistingKeyFrameChangedOnASelectedShape)
{
    for (const bool both : { false, true }) {
        SCOPED_TRACE(both ? "a and b selected" : "a selected");
        ASSERT_TRUE( makeShapes(false) );
        for (const BezierPtr& shape : { a, b }) {
            shape->getOpacityKnob()->setValueAtTime(kKeyTime, 0.2, ViewSpec::all(), 0);
        }
        context->select(a, RotoItem::eSelectionReasonOther);
        if (both) {
            context->select(b, RotoItem::eSelectionReasonOther);
        }
        a->getOpacityKnob()->setValueAtTime(kKeyTime, 0.6, ViewSpec::current(), 0);
        const auto check = [&](const char* when) {
            SCOPED_TRACE(when);
            EXPECT_DOUBLE_EQ( 0.6, a->getOpacity(kKeyTime) ) << "the keyframe changed";
            EXPECT_DOUBLE_EQ( 0.2, b->getOpacity(kKeyTime) ) << "the other shape";
        };
        check("selected");
        context->clearSelection(RotoItem::eSelectionReasonOther);
        check("deselected");
    }
}

// #2509: keyframes set from scripts on parts of the colors of two selected shapes stay on the shape and the part set.
TEST_F(RotoSelectionTest, KeyFramesSetOnPartsOfTheParameters)
{
    ASSERT_TRUE( makeShapes() );
    b->getColorKnob()->setValueAtTime(kKeyTime, 0.5, ViewSpec::current(), 1);
    a->getColorKnob()->setValueAtTime(kKeyTime, 0.7, ViewSpec::current(), 0);
    b->getColorKnob()->setValueAtTime(kKeyTime, 0.9, ViewSpec::current(), 0);
    const auto check = [&](const char* when) {
        SCOPED_TRACE(when);
        expectColor(a, kKeyTime, 0.7, 1., 1., "a");
        EXPECT_FALSE( a->getColorKnob()->isAnimated(1) ) << "the green of a";
        expectColor(b, kKeyTime, 0.9, 0.5, 1., "b");
    };
    check("selected");
    context->clearSelection(RotoItem::eSelectionReasonOther);
    check("deselected");
}

// #2509: when the other selected shapes are deselected, the panel shows the values of the one left, those that a
// script set on it included, and edits it.
TEST_F(RotoSelectionTest, PanelEditsTheShapeLeftSelected)
{
    ASSERT_TRUE( makeShapes() );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    a->getOpacityKnob()->setValue(0.25, ViewSpec::current(), 0);
    context->deselect(b, RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.25, panelOpacity->getValue() ) << "the panel";
    panelOpacity->setValue(0.6, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_DOUBLE_EQ( 0.6, a->getOpacity(kTime) );
    EXPECT_DOUBLE_EQ( 1., b->getOpacity(kTime) ) << "the deselected shape";
}

// #2509: the color swatch of the shape list sets the color of each selected shape, then the panel's (RotoPanel); the
// shapes still follow the panel's later edits. A guard of the way a panel edit links the selected shapes again
// (RotoContext::linkPanelItemsTo()): when a shape stopped following the panel as soon as its color differed, the
// swatch, which sets the shapes before the panel, left shapes off the panel. It passes without this pull request too.
TEST_F(RotoSelectionTest, ShapeListColorKeepsTheShapesOnThePanel)
{
    ASSERT_TRUE( makeShapes() );
    const KnobColorPtr panelColor = panelColorKnob(roto);
    ASSERT_TRUE(panelColor);
    for (const BezierPtr& shape : { a, b }) {
        shape->getColorKnob()->setValues(0.1, 0.2, 0.3, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    }
    panelColor->setValues(0.1, 0.2, 0.3, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    expectColor(a, kTime, 0.1, 0.2, 0.3, "a, from the shape list");
    expectColor(b, kTime, 0.1, 0.2, 0.3, "b, from the shape list");
    panelColor->setValues(0.4, 0.5, 0.6, ViewSpec::all(), eValueChangedReasonUserEdited);
    expectColor(a, kTime, 0.4, 0.5, 0.6, "a, from the panel");
    expectColor(b, kTime, 0.4, 0.5, 0.6, "b, from the panel");
}

// #2509: strokes as shapes: a value set from a script on one of two selected strokes is that stroke's.
TEST_F(RotoSelectionTest, ValueSetOnOneOfTwoSelectedStrokes)
{
    NodePtr node = makeRoto();
    ASSERT_TRUE( bool(node) );
    const RotoContextPtr ctx = node->getRotoContext();
    const RotoStrokeItemPtr s1 = ctx->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    const RotoStrokeItemPtr s2 = ctx->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE(s1 && s2);
    ctx->clearSelection(RotoItem::eSelectionReasonOther);
    ctx->select(s1, RotoItem::eSelectionReasonOther);
    ctx->select(s2, RotoItem::eSelectionReasonOther);
    s1->getOpacityKnob()->setValue(0.25, ViewSpec::current(), 0);
    EXPECT_DOUBLE_EQ( 0.25, s1->getOpacity(kTime) ) << "selected";
    EXPECT_DOUBLE_EQ( 1., s2->getOpacity(kTime) ) << "selected";
    ctx->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.25, s1->getOpacity(kTime) ) << "deselected";
    EXPECT_DOUBLE_EQ( 1., s2->getOpacity(kTime) ) << "deselected";
}

// #2445: the colour of the selected shapes set twice from the panel, (1, 0.5, 0.25) then (0.5, 0.5, 0.5): once they are
// deselected, they keep the colour that the panel gave them last. A shape had (1, 1, 0.5), neither colour of the
// panel nor its own (RotoContext::deselectInternal() copied the panel's state into some dimensions only). A alone,
// then A and B.
TEST_F(RotoSelectionTest, DeselectedShapesKeepThePanelColor)
{
    for (bool both : { false, true }) {
        SCOPED_TRACE(both ? "A and B selected" : "A selected");
        ASSERT_TRUE( makeShapes(false) );
        context->select(a, RotoItem::eSelectionReasonOther);
        if (both) {
            context->select(b, RotoItem::eSelectionReasonOther);
        }
        const KnobColorPtr panelColor = panelColorKnob(roto);
        ASSERT_TRUE(panelColor);
        panelColor->setValues(1., 0.5, 0.25, ViewSpec::all(), eValueChangedReasonUserEdited);
        panelColor->setValues(0.5, 0.5, 0.5, ViewSpec::all(), eValueChangedReasonUserEdited);
        expectColor(a, kTime, 0.5, 0.5, 0.5, "A, selected");
        context->clearSelection(RotoItem::eSelectionReasonOther);
        expectColor(a, kTime, 0.5, 0.5, 0.5, "A, deselected");
        if (both) {
            expectColor(b, kTime, 0.5, 0.5, 0.5, "B, deselected");
        } else {
            expectColor(b, kTime, 1., 1., 1., "B, never selected");
        }
    }
}

namespace {
// An open shape through points (absolute, without tangents), of width (its Width), with square ends if square
BezierPtr
makeOpenShape(const RotoContextPtr& context,
              const std::vector<XY>& points,
              double width,
              bool square)
{
    BezierPtr shape = context->makeBezier(points[0].x, points[0].y, "Open", kTime, true /*isOpenBezier*/);

    if (!shape) {
        return shape;
    }
    for (std::size_t i = 1; i < points.size(); ++i) {
        shape->addControlPoint(points[i].x, points[i].y, kTime);
    }
    shape->getOpenSplineWidthKnob()->setValue(width);
    shape->getOpenSplineStartTypeKnob()->setValue( square ? (int)eRotoOpenSplineEndTypeSquare : (int)eRotoOpenSplineEndTypeRounded );
    shape->getOpenSplineEndTypeKnob()->setValue( square ? (int)eRotoOpenSplineEndTypeSquare : (int)eRotoOpenSplineEndTypeRounded );

    return shape;
}
} // anonymous namespace

// #2330: an open shape is drawn as the reference host draws an open spline: a ribbon of its Width on each side of the
// curve, with rounded or square ends and rounded corners. Measured with it (17.1v3, 100x100): a segment from (20, 50)
// to (80, 50) of width 10 with rounded ends covers rows 40 to 59, and x 11 to 88 on row 50, with 0.942 at x = 10 and
// 0.951 at x = 89; from (20.25, 50.5) to (79.75, 50.5) with square ends, x 21 to 78, with 0.75 at x = 20 and x = 79;
// the corner of (20, 30), (50, 60), (80, 30) at width 10 is 1 up to y = 68 above the corner, then 0.947, 0.936 and
// 0.829 at x = 49, 50 and 51 on y = 69, then 0. Every other pixel matches within 1e-6. The antialiased pixels of the
// round ends and of the corner are the only ones that differ: Natron's coverage there is a little higher than the
// reference's (by 0.036 to 0.053 at the ends and the corner apex), hence one tolerance of 0.06 for them.
// The width and the ends follow the curve, not the brush: the brush size is left at another value. At a render scale of
// 0.5, the width is halved.
TEST_F(RotoRenderTest, OpenShapeRibbonMatchesReferenceHost)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OpenShapeRibbon", 1.) );
    const double kTol = 0.06; // the antialiased pixels of the round ends and of the corner (all the others within 1e-6)
    {
        NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makeOpenShape(roto->getRotoContext(), { {20., 50.}, {80., 50.} }, 10., false);
        ASSERT_TRUE( bool(shape) );
        shape->getBrushSizeKnob()->setValue(4.);
        const RectD rod = regionOfDefinition(roto);
        EXPECT_LE(rod.x1, 10.);
        EXPECT_GE(rod.x2, 90.);
        EXPECT_LE(rod.y1, 40.);
        EXPECT_GE(rod.y2, 60.);
        const Alpha alpha( renderFrame(roto) );
        for (int x = 0; x < 100; ++x) {
            const double expected = (x < 10 || x > 89) ? 0. : (x == 10) ? 0.942 : (x == 89) ? 0.951 : 1.;
            EXPECT_NEAR(expected, alpha.at(x, 50), (x == 10 || x == 89) ? kTol : 1e-6) << "rounded, row 50, x = " << x;
        }
        for (int y = 30; y < 70; ++y) {
            EXPECT_NEAR( (y >= 40 && y < 60) ? 1. : 0., alpha.at(50, y), 1e-6 ) << "rounded, column 50, y = " << y;
        }
        // at half the resolution, half the width
        const Alpha half( renderFrame(roto, 1) );
        for (int y = 15; y < 35; ++y) {
            EXPECT_NEAR( (y >= 20 && y < 30) ? 1. : 0., half.at(25, y), 1e-6 ) << "render scale 0.5, column 25, y = " << y;
        }
    }
    {
        NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        ASSERT_TRUE( bool( makeOpenShape(roto->getRotoContext(), { {20.25, 50.5}, {79.75, 50.5} }, 10., true) ) );
        const Alpha alpha( renderFrame(roto) );
        for (int x = 0; x < 100; ++x) {
            const double expected = (x < 20 || x > 79) ? 0. : (x == 20 || x == 79) ? 0.75 : 1.;
            EXPECT_NEAR(expected, alpha.at(x, 50), 1e-5) << "square, row 50, x = " << x;
        }
    }
    {
        NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        ASSERT_TRUE( bool( makeOpenShape(roto->getRotoContext(), { {20., 30.}, {50., 60.}, {80., 30.} }, 10., false) ) );
        const Alpha alpha( renderFrame(roto) );
        for (int y = 60; y < 75; ++y) {
            EXPECT_NEAR( (y < 69) ? 1. : 0., alpha.at(50, y), (y == 69) ? 1. : 1e-6 ) << "corner, column 50, y = " << y;
        }
        const double reference[3] = { 0.947, 0.936, 0.829 }; // x = 49, 50, 51 on y = 69
        for (int x = 49; x <= 51; ++x) {
            EXPECT_NEAR(reference[x - 49], alpha.at(x, 69), kTol) << "corner, row 69, x = " << x;
        }
    }
}

// #531, #2330: the Visible portion of an open shape draws that part of its length (Natron's write-on, as for the paint
// strokes): 0 to 0.5 of the segment from (20, 50) to (80, 50) ends at x = 50, with its round end; 0.5 to 1 starts
// there; an empty portion draws nothing.
TEST_F(RotoRenderTest, OpenShapeVisiblePortionDrawsThatPart)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OpenShapeVisiblePortion", 1.) );
    struct Case { double start, end; } cases[] = { { 0., 0.5 }, { 0.5, 1. }, { 0.3, 0.3 } };
    for (const Case& c : cases) {
        SCOPED_TRACE( std::to_string(c.start) + ".." + std::to_string(c.end) );
        NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makeOpenShape(roto->getRotoContext(), { {20., 50.}, {80., 50.} }, 5., false);
        ASSERT_TRUE( bool(shape) );
        shape->getBrushVisiblePortionKnob()->setValue(c.start, ViewSpec::all(), 0);
        shape->getBrushVisiblePortionKnob()->setValue(c.end, ViewSpec::all(), 1);
        const Alpha alpha( renderFrame(roto) );
        if (c.end <= c.start) {
            for (int x = 0; x < 100; x += 5) {
                EXPECT_EQ(0., alpha.at(x, 50)) << "x = " << x;
            }
            continue;
        }
        const double x1 = 20. + 60. * c.start, x2 = 20. + 60. * c.end;
        for (int x = 0; x < 100; ++x) {
            const double cx = x + 0.5;
            if ( (cx > x1 - 4.) && (cx < x2 + 4.) ) {
                EXPECT_EQ(1., alpha.at(x, 50)) << "in the visible part (with its round ends), x = " << x;
            } else if ( (cx < x1 - 6.) || (cx > x2 + 6.) ) {
                EXPECT_EQ(0., alpha.at(x, 50)) << "outside the visible part, x = " << x;
            }
        }
        EXPECT_EQ(1., alpha.at( (int)x1 + 1, 54 )) << "full width at the start of the visible part";
    }
}

// #2330: the width and the feather of an open shape's ribbon may vary along it: each point's width multiplies the
// shape's Width, and its feather adds a ramp outside it, both interpolated between the points. A segment from (10, 50)
// to (90, 50) of Width 10 with a width of 1 at its start and 0.2 at its end is 10 px wide on each side at x = 10, 2 px
// at x = 90, and 6 px at x = 50; a feather of 8 at the end adds a ramp of 8 px there, with half the coverage 4 px past
// the core.
TEST_F(RotoRenderTest, OpenShapePointWidthAndFeather)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OpenShapePointWidth", 1.) );
    NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeOpenShape(roto->getRotoContext(), { {10., 50.}, {90., 50.} }, 10., true);
    ASSERT_TRUE( bool(shape) );
    shape->setPointOpenSplineWidth(1, 0.2);
    EXPECT_EQ( 1., shape->getPointOpenSplineWidth(0) );
    EXPECT_EQ( 0.2, shape->getPointOpenSplineWidth(1) );
    {
        const Alpha alpha( renderFrame(roto) );
        // at x = 50.5, the half-width is 10 - 8 * 40.5 / 80 = 5.95: rows 44 to 55 inside, 43 and 56 outside or nearly
        EXPECT_EQ( 1., alpha.at(50, 45) );
        EXPECT_EQ( 1., alpha.at(50, 54) );
        EXPECT_GT( alpha.at(50, 44), 0.4 );
        EXPECT_LT( alpha.at(50, 43), 0.1 );
        EXPECT_LT( alpha.at(50, 56), 0.1 );
        // near the end, the half-width is about 2
        EXPECT_EQ( 1., alpha.at(88, 51) );
        EXPECT_EQ( 0., alpha.at(88, 54) );
        // near the start, the half-width is about 10
        EXPECT_EQ( 1., alpha.at(11, 58) );
    }
    shape->setPointOpenSplineFeather(1, 8.);
    EXPECT_EQ( 8., shape->getPointOpenSplineFeather(1) );
    {
        const Alpha alpha( renderFrame(roto) );
        // at x = 88.5, the half-width is about 2.15 and the feather about 7.85: a ramp from y = 52.15 to y = 60
        EXPECT_EQ( 1., alpha.at(88, 51) );
        // the width and the feather are interpolated by the curve's parameter t, not by arc length: the points have no
        // tangents, so x = 10 + 80 (3t^2 - 2t^3), and x = 88.5 is at t = 0.919, where w = 10 - 8t = 2.65 and f = 8t =
        // 7.35: the pixel centre (88.5, 55.5), 5.5 px from the curve, gets (w + f - 5.5) / f = 0.612 (0.573 if they
        // were interpolated by arc length)
        const double half = alpha.at(88, 55);
        EXPECT_NEAR(0.612, half, 0.01);
        EXPECT_GT( alpha.at(88, 53), half );
        EXPECT_LT( alpha.at(88, 58), half );
        EXPECT_EQ( 0., alpha.at(88, 62) );
        // the start has no feather
        EXPECT_LT( alpha.at(11, 62), 0.1 );
    }
    // the Viewer's Widen Ribbon at Selected Point(s) (RotoPaintInteract::scaleRibbonWidthOfSelectedPoints()), its undo
    // and its redo
    {
        RibbonWidthUndoCommand::Point point;
        point.curve = shape;
        point.index = 0;
        point.oldWidth = 1.;
        point.newWidth = 1.25;
        RibbonWidthUndoCommand command( std::list<RibbonWidthUndoCommand::Point>(1, point) );
        command.redo();
        EXPECT_EQ( 1.25, shape->getPointOpenSplineWidth(0) );
        EXPECT_EQ( 1., Alpha( renderFrame(roto) ).at(11, 61) ) << "12.5 px wide at the start";
        command.undo();
        EXPECT_EQ( 1., shape->getPointOpenSplineWidth(0) );
        command.redo();
        EXPECT_EQ( 1.25, shape->getPointOpenSplineWidth(0) );
    }
    EXPECT_THROW( shape->setPointOpenSplineWidth(2, 1.), std::invalid_argument );
    EXPECT_THROW( shape->setPointOpenSplineFeather(-1, 1.), std::invalid_argument );
    // negative and non-finite values are refused
    for ( double bad : { -1., std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() } ) {
        EXPECT_THROW( shape->setPointOpenSplineWidth(0, bad), std::invalid_argument ) << bad;
        EXPECT_THROW( shape->setPointOpenSplineFeather(0, bad), std::invalid_argument ) << bad;
    }
    EXPECT_EQ( 1.25, shape->getPointOpenSplineWidth(0) );
    EXPECT_EQ( 0., shape->getPointOpenSplineFeather(0) );
    // a point inserted at the middle of the segment gets the values interpolated there: the shape keeps its look
    const double before = Alpha( renderFrame(roto) ).at(50, 56);
    ASSERT_TRUE( bool( shape->addControlPointAfterIndex(0, 0.5) ) );
    ASSERT_EQ( 3, shape->getControlPointsCount() );
    EXPECT_DOUBLE_EQ( 0.5 * (1.25 + 0.2), shape->getPointOpenSplineWidth(1) );
    EXPECT_DOUBLE_EQ( 4., shape->getPointOpenSplineFeather(1) );
    EXPECT_NEAR( before, Alpha( renderFrame(roto) ).at(50, 56), 0.02 );
}

// #2330: an open shape whose points all coincide draws nothing, and has no bounding box: the ribbon's width doesn't pad
// a point into a box, which Clip To would clip the output to (RotoPaint::getClipRegion()).
TEST_F(RotoRenderTest, PointLikeOpenShapeHasNoRibbonBounds)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "PointLikeOpenShape", 1.) );
    NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeOpenShape(roto->getRotoContext(), { {50., 50.}, {50., 50.} }, 10., false);
    ASSERT_TRUE( bool(shape) );
    const RectD bbox = shape->getBoundingBox(kTime);
    EXPECT_LE(bbox.width(), 0.) << bbox.x1 << " " << bbox.x2;
    const Alpha alpha( renderFrame(roto) );
    EXPECT_EQ( 0., alpha.at(50, 50) );
}

// #2330: the open shapes of a file of Natron 2.5 (their Natron 2.5 fall-off curve) are painted with the brush, as in
// Natron 2.5, not drawn as a ribbon: a brush of size 20 reaches 10 px from the curve, where the ribbon of width 3 would
// not.
TEST_F(RotoRenderTest, OpenShapeOfNatron25IsPaintedWithTheBrush)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OpenShapeBrush", 1.) );
    for (bool natron25 : { false, true }) {
        SCOPED_TRACE(natron25);
        NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makeOpenShape(roto->getRotoContext(), { {20., 50.}, {80., 50.} }, 3., false);
        ASSERT_TRUE( bool(shape) );
        shape->getBrushSizeKnob()->setValue(20.);
        shape->getBrushHardnessKnob()->setValue(1.);
        if (natron25) {
            shape->getFeatherFallOffCurveKnob()->setValue( (int)eRotoFeatherFallOffCurveNatron25 );
        }
        const Alpha alpha( renderFrame(roto) );
        EXPECT_EQ(1., alpha.at(50, 50)) << "on the curve";
        if (natron25) {
            EXPECT_GT(alpha.at(50, 57), 0.5) << "7 px from the curve, in the brush";
        } else {
            EXPECT_EQ(0., alpha.at(50, 57)) << "7 px from the curve, past the ribbon";
            EXPECT_EQ(1., alpha.at(50, 52)) << "2 px from the curve, in the ribbon";
        }
    }
}

namespace {
// Sets the Output Format of a Roto or RotoPaint node (#2804): Project, or a format of size width x height
void
setOutputFormat(const NodePtr& roto,
                int width = 0,
                int height = 0)
{
    KnobChoicePtr type = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("outputFormatType") );
    ASSERT_TRUE( bool(type) );
    type->setValueFromID(width > 0 ? "format" : "project", 0);
    if (width > 0) {
        KnobIntPtr size = std::dynamic_pointer_cast<KnobInt>( roto->getKnobByName(kNatronParamFormatSize) );
        ASSERT_TRUE( bool(size) );
        size->setValues(width, height, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    }
}
} // anonymous namespace

// #2804: an inverted shape draws 1 outside it and 0 inside it, within the format of the node, as the reference host
// does (measured, rendered to a file: a square from 20 to 80 in a 100x100 project gives a region of definition of the
// format, 0 inside and 1 outside; over a Bg cropped to x 30 to 70, the Bg shows inside the shape and BBox clips to the
// Bg, x 29 to 71 and y -1 to 101 with the one-pixel black border of the reference host's Crop).
// Both nodes, through the tree of the shape (an inverted shape is not concatenated), with no double inversion.
TEST_F(RotoRenderTest, InvertedShapeCoversTheFormatOutsideIt)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "InvertedShape", 1.) );
    for ( const char* pluginID : { PLUGINID_NATRON_ROTO, PLUGINID_NATRON_ROTOPAINT } ) {
        SCOPED_TRACE(pluginID);
        NodePtr roto = _nodes.create(pluginID);
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), { {20., 80.}, {80., 80.}, {80., 20.}, {20., 20.} }, 0.);
        ASSERT_TRUE( bool(shape) );
        KnobBoolPtr inverted = shape->getInvertedKnob();
        ASSERT_TRUE( bool(inverted) );
        inverted->setValue(true);
        EXPECT_TRUE( shape->getInverted(kTime) );
        for ( const char* id : { "none", "format" } ) {
            SCOPED_TRACE(id);
            ASSERT_TRUE( setClipType(roto, id) );
            expectRect( RectD(0., 0., 100., 100.), regionOfDefinition(roto), "the format" );
            const Alpha alpha( renderFrame( roto, 0, RectI(-10, -10, 110, 110) ) );
            EXPECT_EQ(0., alpha.at(50, 50)) << "inside the shape";
            EXPECT_EQ(1., alpha.at(10, 10)) << "outside the shape";
            EXPECT_EQ(1., alpha.at(90, 50)) << "outside the shape";
            EXPECT_EQ(0., alpha.at(105, 50)) << "past the format";
        }
        inverted->setValue(false);
        const Alpha alpha( renderFrame(roto) );
        EXPECT_EQ(1., alpha.at(50, 50)) << "not inverted";
        EXPECT_EQ(0., alpha.at(10, 10)) << "not inverted";
    }

    // over a Bg from x 30 to 70 (y 0 to 100): the Bg inside the shape; BBox clips to the Bg
    const double background[4] = { 0.2, 0.4, 0.6, 1. };
    NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(roto) );
    NodePtr bg = roto->getInput(0);
    std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") )->setValueFromID("size", 0);
    std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") )->setValues(30., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") )->setValues(40., 100., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    BezierPtr shape = makePolygon(roto->getRotoContext(), { {20., 80.}, {80., 80.}, {80., 20.}, {20., 20.} }, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->getInvertedKnob()->setValue(true);
    ASSERT_TRUE( setClipType(roto, "none") );
    expectRect( RectD(0., 0., 100., 100.), regionOfDefinition(roto), "the format, over the Bg" );
    {
        const Alpha image( renderFrame(roto) );
        EXPECT_NEAR(0.2, image.channelAt(50, 50, 0), 1e-6) << "the Bg inside the shape";
        EXPECT_EQ(1., image.at(50, 50)) << "the Bg inside the shape";
        EXPECT_EQ(1., image.at(10, 10)) << "outside the shape";
        EXPECT_EQ(1., image.channelAt(10, 10, 0)) << "outside the shape";
    }
    ASSERT_TRUE( setClipType(roto, "bbox") );
    expectRect( RectD(30., 0., 70., 100.), regionOfDefinition(roto), "BBox" );

    // an open shape is not inverted: its parameter is disabled
    NodePtr open = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(open) );
    BezierPtr ribbon = makeOpenShape(open->getRotoContext(), { {20., 50.}, {80., 50.} }, 3., false);
    ASSERT_TRUE( bool(ribbon) );
    ribbon->getInvertedKnob()->setValue(true);
    EXPECT_FALSE( ribbon->getInverted(kTime) );
    const Alpha alpha( renderFrame(open) );
    EXPECT_EQ(1., alpha.at(50, 50)) << "on the open shape";
    EXPECT_EQ(0., alpha.at(50, 80)) << "off the open shape";
}

// #2804: without a Bg input, Output Format gives the node a format of its own, as the reference host's format
// parameter does (measured, rendered to a file: a Roto of format 60x60 in a 100x100 project has that format, and Clip
// To Format clips to it); with a Bg input, the node has the Bg's format. Project, the default, is the project format.
TEST_F(RotoRenderTest, OutputFormatWithoutABg)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OutputFormat", 1.) );
    NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    KnobChoicePtr type = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("outputFormatType") );
    ASSERT_TRUE( bool(type) );
    EXPECT_EQ( std::string("project"), type->getActiveEntry().id );
    BezierPtr shape = makePolygon(roto->getRotoContext(), { {10., 90.}, {90., 90.}, {90., 10.}, {10., 10.} }, 0.);
    ASSERT_TRUE( bool(shape) );
    ASSERT_TRUE( setClipType(roto, "format") );
    EffectInstancePtr effect = roto->getEffectInstance();
    EXPECT_EQ( RectI(0, 0, 100, 100), effect->getOutputFormat() ) << "the project format";
    expectRect( RectD(10., 10., 90., 90.), regionOfDefinition(roto), "inside the project format" );

    setOutputFormat(roto, 60, 60);
    EXPECT_EQ( RectI(0, 0, 60, 60), effect->getOutputFormat() ) << "the chosen format";
    expectRect( RectD(10., 10., 60., 60.), regionOfDefinition(roto), "clipped to the chosen format" );
    {
        const Alpha alpha( renderFrame( roto, 0, RectI(0, 0, 100, 100) ) );
        EXPECT_EQ(1., alpha.at(50, 50)) << "in the chosen format";
        EXPECT_EQ(0., alpha.at(70, 50)) << "past the chosen format";
    }
    // an inverted shape covers the chosen format
    shape->getInvertedKnob()->setValue(true);
    ASSERT_TRUE( setClipType(roto, "none") );
    expectRect( RectD(0., 0., 60., 60.), regionOfDefinition(roto), "an inverted shape" );
    shape->getInvertedKnob()->setValue(false);

    // with a Bg input, the Bg's format
    NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg) );
    ASSERT_TRUE( roto->connectInput(bg, 0) );
    ASSERT_TRUE( setClipType(roto, "format") );
    EXPECT_EQ( RectI(0, 0, 100, 100), effect->getOutputFormat() ) << "the Bg's format";
    expectRect( RectD(0., 0., 100., 100.), regionOfDefinition(roto), "the Bg, clipped to its format" );
    roto->disconnectInput(0);

    setOutputFormat(roto);
    EXPECT_EQ( RectI(0, 0, 100, 100), effect->getOutputFormat() ) << "the project format again";
}

// #2804: with Output Format set to Project and no Bg input, the node has the project format, also with a Mask input
// of another format, which Clip To Format and the inverted shapes don't use either (before, the node took the format
// of the Mask). With Inputs, the format of the first connected input, in input order: a Bg2 of 80x30 before the Mask.
TEST_F(RotoRenderTest, OutputFormatProjectIgnoresTheMask)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OutputFormatMask", 1.) );
    NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    NodePtr mask = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(mask) );
    std::dynamic_pointer_cast<KnobChoice>( mask->getKnobByName("extent") )->setValueFromID("size", 0);
    std::dynamic_pointer_cast<KnobDouble>( mask->getKnobByName("size") )->setValues(200., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::dynamic_pointer_cast<KnobBool>( mask->getKnobByName("reformat") )->setValue(true);
    ASSERT_EQ( RectI(0, 0, 200, 50), mask->getEffectInstance()->getOutputFormat() );
    ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
    EXPECT_EQ( RectI(0, 0, 100, 100), roto->getEffectInstance()->getOutputFormat() ) << "the project format";
    setOutputFormat(roto, 60, 60);
    EXPECT_EQ( RectI(0, 0, 60, 60), roto->getEffectInstance()->getOutputFormat() ) << "the chosen format";
    // Inputs, which the nodes of Natron 2.5 files get (OutputFormatOfANatron25ProjectIsInputs): the Mask's, as in 2.5
    std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("outputFormatType") )->setValueFromID("inputs", 0);
    EXPECT_EQ( RectI(0, 0, 200, 50), roto->getEffectInstance()->getOutputFormat() ) << "the format of the Mask";
    NodePtr bg2 = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg2) );
    std::dynamic_pointer_cast<KnobChoice>( bg2->getKnobByName("extent") )->setValueFromID("size", 0);
    std::dynamic_pointer_cast<KnobDouble>( bg2->getKnobByName("size") )->setValues(80., 30., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::dynamic_pointer_cast<KnobBool>( bg2->getKnobByName("reformat") )->setValue(true);
    ASSERT_EQ( RectI(0, 0, 80, 30), bg2->getEffectInstance()->getOutputFormat() );
    ASSERT_TRUE( roto->connectInput(bg2, 1) );
    EXPECT_EQ( RectI(0, 0, 80, 30), roto->getEffectInstance()->getOutputFormat() ) << "Bg2 comes before the Mask";
}

// #2804: without a Bg, Natron 2.5 gave a Roto node the format of its first connected input (Bg2 to Bg10, then the
// Mask). A project saved by Natron 2.5 (a project saved by this Natron, its version set to 2.5, without the new
// parameter) opens with Output Format Inputs, which keeps that format, also when it is saved again; a project saved by
// 2.6 has the project format. A 100x100 project and a Mask of 200x50. Copies and PyPlugs: OutputFormatOfANatron25CopyOrPyPlugIsInputs.
TEST_F(RotoRenderTest, OutputFormatOfANatron25ProjectIsInputs)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "OutputFormat25", 1.) );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const auto outputFormatType = [](const NodePtr& roto) {
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("outputFormatType") );

        return knob ? knob->getActiveEntry().id : std::string("(no knob)");
    };
    {
        // not in _nodes: loading the project below destroys them
        NodePtr mask = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(mask && roto);
        roto->setScriptName("Roto1");
        std::dynamic_pointer_cast<KnobChoice>( mask->getKnobByName("extent") )->setValueFromID("size", 0);
        std::dynamic_pointer_cast<KnobDouble>( mask->getKnobByName("size") )->setValues(200., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        std::dynamic_pointer_cast<KnobBool>( mask->getKnobByName("reformat") )->setValue(true);
        ASSERT_TRUE( roto->connectInput(mask, kMaskInput) );
        EXPECT_EQ( std::string("project"), outputFormatType(roto) ) << "a new node";
        EXPECT_EQ( RectI(0, 0, 100, 100), roto->getEffectInstance()->getOutputFormat() ) << "a new node";
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("format.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("format.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    // (Output Format is not saved at its default value: the project is as Natron 2.5 saved it)
    ASSERT_FALSE( text.contains("outputFormatType") );
    QFile file25( dir + QString::fromUtf8("format-2.5.ntp") );
    ASSERT_TRUE( file25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), file25.write(text) );
    file25.close();

    for (const char* name : { "format-2.5.ntp", "format-resaved.ntp" }) {
        SCOPED_TRACE(name);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        NodePtr roto = project->getNodeByName("Roto1");
        ASSERT_TRUE( bool(roto) );
        EXPECT_EQ( std::string("inputs"), outputFormatType(roto) );
        EXPECT_EQ( RectI(0, 0, 200, 50), roto->getEffectInstance()->getOutputFormat() ) << "the format of the Mask";
        if ( std::string(name) == "format-2.5.ntp" ) {
            ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("format-resaved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
        }
    }

    // the same project saved by 2.6 has the project format
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("format.ntp") ) );
    NodePtr roto = project->getNodeByName("Roto1");
    ASSERT_TRUE( bool(roto) );
    EXPECT_EQ( std::string("project"), outputFormatType(roto) );
    EXPECT_EQ( RectI(0, 0, 100, 100), roto->getEffectInstance()->getOutputFormat() );
}

// #2804: Output Format of a copy (the clipboard) and of a PyPlug of Natron 2.5 is Inputs, as for a project of Natron 2.5
// (OutputFormatOfANatron25ProjectIsInputs)
TEST_F(RotoRenderTest, OutputFormatOfANatron25CopyOrPyPlugIsInputs)
{
    expectNatron25ValueOfCopiesAndPyPlugs("outputFormatType", "inputs", "project");
}

// #2804: an inverted shape with a blending mode (multiply) blends outside the shape, within the format of the node, as
// an inverted Over shape draws there. The mask of its Merge is the mask of the item, which renderMaskFromStroke()
// inverts: the Merge must not invert it again. Before, a change of Inverted (in the panel, from Python) also checked the
// Merge's mask inversion, but a project load didn't: after the change the blend landed inside the shape and past the
// format, after a load outside the shape. An open shape whose Inverted is set from Python is not inverted. A 100x100
// project, a Bg of 0.5 from -20 to 120, and a square from 20 to 80 of colour 0.5, for both nodes.
TEST_F(RotoRenderTest, InvertedShapeWithABlendingModeIsInvertedOnce)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "InvertedBlend", 1.) );
    // not in _nodes: loading the project below destroys them
    const auto makeOverBg = [](const char* pluginID, const std::string& name) {
        NodePtr bg = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        NodePtr roto = NatronTest::createNode(pluginID);
        if (!bg || !roto) {
            ADD_FAILURE() << "cannot make the nodes";

            return NodePtr();
        }
        roto->setScriptName(name);
        std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") )->setValues(0.5, 0.5, 0.5, 1., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") )->setValueFromID("size", 0);
        std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("bottomLeft") )->setValues(-20., -20., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") )->setValues(140., 140., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        for (const char* process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
            std::dynamic_pointer_cast<KnobBool>( roto->getKnobByName(process) )->setValue(true);
        }
        EXPECT_TRUE( roto->connectInput(bg, 0) );
        EXPECT_TRUE( setClipType(roto, "none") );

        return roto;
    };
    // inside the shape, the Bg; outside it in the format, multiplied by 0.5; past the format, the Bg
    const auto expectInvertedMultiply = [](const NodePtr& roto, const std::string& what) {
        const Alpha image( renderFrame( roto, 0, RectI(-20, -20, 120, 120) ) );
        EXPECT_NEAR(0.5, image.channelAt(50, 50, 0), 1e-5) << what << ": the Bg inside the shape";
        EXPECT_NEAR(0.25, image.channelAt(10, 10, 0), 1e-5) << what << ": multiplied outside the shape";
        EXPECT_NEAR(0.25, image.channelAt(90, 50, 0), 1e-5) << what << ": multiplied outside the shape";
        EXPECT_NEAR(0.5, image.channelAt(110, 50, 0), 1e-5) << what << ": the Bg past the format";
        EXPECT_NEAR(1., image.at(10, 10), 1e-6) << what << ": the alpha of the Bg";
    };
    const std::vector<std::pair<const char*, std::string> > nodes = {
        { PLUGINID_NATRON_ROTO, "InvertedRoto" }, { PLUGINID_NATRON_ROTOPAINT, "InvertedRotoPaint" }
    };
    for (const auto& n : nodes) {
        SCOPED_TRACE(n.second);
        NodePtr roto = makeOverBg(n.first, n.second);
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = makePolygon(roto->getRotoContext(), { {20., 80.}, {80., 80.}, {80., 20.}, {20., 20.} }, 0.);
        ASSERT_TRUE( bool(shape) );
        shape->setScriptName("Square");
        shape->setColor(kTime, 0.5, 0.5, 0.5);
        shape->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        // as the Inverted column of the panel sets it (RotoPanel::onItemClicked())
        shape->getInvertedKnob()->setValue(true, ViewSpec::all(), 0);
        expectInvertedMultiply(roto, "after a change");
    }
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("inverted.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("inverted.ntp") ) );
    for (const auto& n : nodes) {
        SCOPED_TRACE(n.second);
        NodePtr roto = project->getNodeByName(n.second);
        ASSERT_TRUE( bool(roto) );
        BezierPtr shape = std::dynamic_pointer_cast<Bezier>( roto->getRotoContext()->getItemByName("Square") );
        ASSERT_TRUE( bool(shape) );
        EXPECT_TRUE( shape->getInverted(kTime) );
        expectInvertedMultiply(roto, "after a load");
    }

    // an open shape with multiply, whose Inverted is set from Python: not inverted
    NodePtr open = makeOverBg(PLUGINID_NATRON_ROTO, "OpenRoto");
    ASSERT_TRUE( bool(open) );
    BezierPtr ribbon = makeOpenShape(open->getRotoContext(), { {20., 50.}, {80., 50.} }, 3., false);
    ASSERT_TRUE( bool(ribbon) );
    ribbon->setScriptName("Open");
    ribbon->setColor(kTime, 0.5, 0.5, 0.5);
    ribbon->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     appPTR->getTopLevelInstance()->getAppIDString() + ".getNode('OpenRoto').getRotoContext()"
                     ".getItemByName('Open').getParam('inverted').set(True)\n", &err, &output) ) << err;
    EXPECT_TRUE( ribbon->getInvertedKnob()->getValue() );
    EXPECT_FALSE( ribbon->getInverted(kTime) );
    {
        const Alpha image( renderFrame( open, 0, RectI(-20, -20, 120, 120) ) );
        EXPECT_NEAR(0.25, image.channelAt(50, 50, 0), 1e-5) << "on the open shape: multiplied";
        EXPECT_NEAR(0.5, image.channelAt(50, 80, 0), 1e-5) << "off the open shape: the Bg";
        EXPECT_NEAR(0.5, image.channelAt(10, 10, 0), 1e-5) << "off the open shape: the Bg";
    }
    project->resetProject();
}

// #2804: an inverted shape follows the format of the node when it changes: the Output Format without a Bg input, a Bg
// input of another format, and the project format. The format is in no hash of the nodes of the tree, so the region of
// definition and the mask of the inverted shape were those cached for the former format
// (RotoPaint::onMetadataRefreshed()).
TEST_F(RotoRenderTest, InvertedShapeFollowsTheFormatOfTheNode)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "InvertedFormat", 1.) );
    NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), { {20., 80.}, {80., 80.}, {80., 20.}, {20., 20.} }, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->getInvertedKnob()->setValue(true);
    ASSERT_TRUE( setClipType(roto, "none") );
    const RectI window(-10, -10, 250, 250);
    expectRect( RectD(0., 0., 100., 100.), regionOfDefinition(roto), "the project format" );
    {
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(1., alpha.at(90, 50)) << "the project format";
        EXPECT_EQ(0., alpha.at(50, 50)) << "inside the shape";
    }

    // the Output Format, without a Bg
    setOutputFormat(roto, 60, 60);
    expectRect( RectD(0., 0., 60., 60.), regionOfDefinition(roto), "the Output Format" );
    {
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(0., alpha.at(70, 50)) << "past the Output Format";
        EXPECT_EQ(1., alpha.at(10, 10)) << "the Output Format";
    }

    // a Bg of format 200x200, transparent
    NodePtr bg = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(bg) );
    std::dynamic_pointer_cast<KnobColor>( bg->getKnobByName("color") )->setValues(0., 0., 0., 0., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::dynamic_pointer_cast<KnobChoice>( bg->getKnobByName("extent") )->setValueFromID("size", 0);
    std::dynamic_pointer_cast<KnobDouble>( bg->getKnobByName("size") )->setValues(200., 200., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    std::dynamic_pointer_cast<KnobBool>( bg->getKnobByName("reformat") )->setValue(true);
    ASSERT_EQ( RectI(0, 0, 200, 200), bg->getEffectInstance()->getOutputFormat() );
    ASSERT_TRUE( roto->connectInput(bg, 0) );
    expectRect( RectD(0., 0., 200., 200.), regionOfDefinition(roto), "the Bg's format" );
    {
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(1., alpha.at(150, 150)) << "the Bg's format";
        EXPECT_EQ(0., alpha.at(50, 50)) << "inside the shape";
    }
    roto->disconnectInput(0);
    expectRect( RectD(0., 0., 60., 60.), regionOfDefinition(roto), "the Output Format again" );
    {
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(0., alpha.at(150, 150)) << "past the Output Format";
        EXPECT_EQ(0., alpha.at(70, 50)) << "past the Output Format";
    }

    // the project format
    setOutputFormat(roto);
    expectRect( RectD(0., 0., 100., 100.), regionOfDefinition(roto), "the project format again" );
    {
        ProjectFormatScope larger( Format(0, 0, 150, 150, "InvertedFormatLarger", 1.) );
        expectRect( RectD(0., 0., 150., 150.), regionOfDefinition(roto), "the new project format" );
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(1., alpha.at(120, 50)) << "the new project format";
        EXPECT_EQ(0., alpha.at(170, 50)) << "past the new project format";
    }
}

// #2804: Clip To Format clips to the format of the node, which is in no hash of the nodes of the tree. Without a Bg, a
// change of the project format kept the region of definition and the image cached for the old format, unless the node
// had an inverted shape: RotoPaint::onMetadataRefreshed() now gives the node a new age when its format changes.
TEST_F(RotoRenderTest, ClipToFormatFollowsTheProjectFormat)
{
    ProjectFormatScope projectFormat( Format(0, 0, 100, 100, "ClipToFormatSmall", 1.) );
    NodePtr roto = _nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), { {10., 60.}, {140., 60.}, {140., 40.}, {10., 40.} }, 0.) ) );
    ASSERT_TRUE( setClipType(roto, "format") );
    const RectI window(-10, -10, 250, 250);
    expectRect( RectD(10., 40., 100., 60.), regionOfDefinition(roto), "clipped to the project format" );
    {
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(1., alpha.at(90, 50)) << "inside the project format";
        EXPECT_EQ(0., alpha.at(120, 50)) << "past the project format";
    }
    {
        ProjectFormatScope larger( Format(0, 0, 150, 150, "ClipToFormatLarger", 1.) );
        expectRect( RectD(10., 40., 140., 60.), regionOfDefinition(roto), "the whole shape, in the new project format" );
        const Alpha alpha( renderFrame(roto, 0, window) );
        EXPECT_EQ(1., alpha.at(120, 50)) << "inside the new project format";
    }
    expectRect( RectD(10., 40., 100., 60.), regionOfDefinition(roto), "clipped to the project format again" );
}

namespace {
// Sets expr on dimension of knob as the Python Param.setExpression() does: it fails on an invalid expression, then the
// change is evaluated (AnimatedParam::setExpression()). An empty expr removes the expression.
void
setExpressionAsPython(const KnobIPtr& knob,
                      const std::string& expr,
                      bool hasRet = false,
                      int dimension = 0)
{
    knob->setExpression(dimension, expr, hasRet, !expr.empty());
    knob->evaluateValueChange(dimension, knob->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronInternalEdited);
}
} // anonymous namespace

// #3156: a parameter of a shape has its own expression, evaluated in the context of its Roto node: thisNode is the
// node, thisItem the shape, thisParam (and curve()) the shape's parameter, whose keyframes stay under the expression,
// and a parameter of the node that the expression reads gives the shape a new value when it changes.
TEST_F(RotoSelectionTest, ExpressionOnAShapeParameter)
{
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr opacity = a->getOpacityKnob();
    opacity->setValueAtTime(1., 0.3, ViewSpec::all(), 0);
    opacity->setValueAtTime(10., 0.5, ViewSpec::all(), 0);

    ASSERT_NO_THROW( setExpressionAsPython(opacity, "0.25") );
    EXPECT_EQ( "0.25", opacity->getExpression(0) );
    EXPECT_TRUE( opacity->isExpressionValid(0, NULL) );
    EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(1.) );
    EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(10.) );
    EXPECT_EQ( 2, opacity->getKeyFramesCount(ViewIdx(0), 0) ) << "the keyframes under the expression";
    EXPECT_EQ( "", b->getOpacityKnob()->getExpression(0) ) << "B";
    EXPECT_DOUBLE_EQ( 1., b->getOpacity(kTime) ) << "B keeps its value";

    ASSERT_NO_THROW( setExpressionAsPython(opacity, "0.1 if thisItem.getScriptName() == \"" + a->getScriptName() +
                                           "\" and thisNode.getScriptName() == \"" + roto->getScriptName() + "\" else 0.9") );
    EXPECT_DOUBLE_EQ( 0.1, a->getOpacity(kTime) ) << "thisItem and thisNode";

    ASSERT_NO_THROW( setExpressionAsPython(opacity, "curve(frame) + 0.1") );
    EXPECT_DOUBLE_EQ( 0.4, a->getOpacity(1.) ) << "the shape's own curve";
    EXPECT_DOUBLE_EQ( 0.6, a->getOpacity(10.) ) << "the shape's own curve";

    const KnobDoublePtr panelFallOff = panelKnob(roto, "featherFallOff");
    ASSERT_TRUE(panelFallOff);
    panelFallOff->setValue(2.);
    ASSERT_NO_THROW( setExpressionAsPython(opacity, "thisNode.featherFallOff.get() / 4") );
    EXPECT_DOUBLE_EQ( 0.5, a->getOpacity(kTime) ) << "a parameter of the node";
    panelFallOff->setValue(1.);
    EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(kTime) ) << "after a change of the parameter of the node";
}

// #3156: a script that sets an expression on the parameter of a shape that is selected alone: the node's parameter,
// which the shape follows, shows it, and the shape keeps it when it is deselected.
TEST_F(RotoSelectionTest, ExpressionOnTheShapeSelectedAloneIsShownOnTheNode)
{
    ASSERT_TRUE( makeShapes(false) );
    context->select(b, RotoItem::eSelectionReasonOther);
    ASSERT_NO_THROW( setExpressionAsPython(b->getOpacityKnob(), "0.75") );
    EXPECT_DOUBLE_EQ( 0.75, b->getOpacity(kTime) );
    EXPECT_EQ( "0.75", panelKnob(roto, "opacity")->getExpression(0) ) << "the node's Opacity";
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_EQ( "0.75", b->getOpacityKnob()->getExpression(0) ) << "deselected";
    EXPECT_DOUBLE_EQ( 0.75, b->getOpacity(kTime) ) << "deselected";
}

// #3156: a shape renders with the value of its expression, at the frame of the render.
TEST_F(RotoRenderTest, ShapeRendersItsExpression)
{
    const NodePtr roto = makeRoto();
    ASSERT_TRUE(roto);
    const BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE(shape);
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    ASSERT_NO_THROW( setExpressionAsPython(shape->getOpacityKnob(), "frame / 10.") );
    for (double time : { 1., 5. }) {
        const Alpha alpha( renderFrame(roto, 0, RectI(), time) );
        EXPECT_NEAR(time / 10., alpha.at(250, 250), 1e-5) << "frame " << time;
        EXPECT_NEAR(0., alpha.at(50, 50), 1e-6) << "outside the shape, frame " << time;
    }
}

// #3156: the compiled function of a shape's expression holds the shape (thisItem, its argument), which holds it: a
// destroyed Roto node releases those functions, so that its shapes are freed as without an expression (see
// DestroyedNodeFreesItsShapesAndInternalNodes).
TEST_F(RotoRenderTest, DestroyedNodeFreesItsShapesWithExpressions)
{
    std::weak_ptr<RotoContext> context;
    std::weak_ptr<Bezier> shape;
    {
        // not in _nodes, which would keep it until the end of the test
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( bool(roto) );
        context = roto->getRotoContext();
        BezierPtr polygon = makePolygon(roto->getRotoContext(), kSquare, 0.);
        ASSERT_TRUE( bool(polygon) );
        shape = polygon;
        roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
        ASSERT_NO_THROW( setExpressionAsPython(polygon->getOpacityKnob(), "0.5 if thisItem.getScriptName() else 0.") );
        EXPECT_DOUBLE_EQ( 0.5, polygon->getOpacity(kTime) );
        roto->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    }
    EXPECT_TRUE( context.expired() ) << "the RotoContext is alive (" << context.use_count() << " references)";
    EXPECT_TRUE( shape.expired() ) << "the shape is alive (" << shape.use_count() << " references)";
}

// #3156: an expression set on the node's parameter, from a script or from the panel (SetExpressionCommand), with two
// shapes selected, goes to each shape's own parameter, as in the reference host: each keeps it when they are
// deselected, and its own value and keyframes under it (curve()), B too, which kept its own value: unlike a value, an
// expression doesn't link B to the node's parameter (see RotoContext::linkPanelItemsTo()). The node's parameter then
// shows the expression of the shape that is selected, and none for a shape without one.
TEST_F(RotoSelectionTest, ExpressionOnTheNodeGoesToTheSelectedShapes)
{
    ASSERT_TRUE( makeShapes(false) );
    a->getOpacityKnob()->setValueAtTime(1., 0.3, ViewSpec::all(), 0);
    a->getOpacityKnob()->setValueAtTime(10., 0.5, ViewSpec::all(), 0);
    b->getOpacityKnob()->setValue(0.7);
    const BezierPtr c = makePolygon(context, kSquare, 0.);
    ASSERT_TRUE(c);
    context->clearSelection(RotoItem::eSelectionReasonOther); // a new shape is selected
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    selectBoth();

    setExpressionAsPython(panelOpacity, "curve(frame) / 2");
    const auto expectExpression = [&](const char* when) {
        for (const BezierPtr& shape : { a, b }) {
            EXPECT_EQ( "curve(frame) / 2", shape->getOpacityKnob()->getExpression(0) ) << shape->getScriptName() << ", " << when;
        }
        EXPECT_DOUBLE_EQ( 0.15, a->getOpacity(1.) ) << when << ", A's own animation under the expression";
        EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(10.) ) << when << ", A's own animation under the expression";
        EXPECT_EQ( 2, a->getOpacityKnob()->getKeyFramesCount(ViewIdx(0), 0) ) << when << ", A's keyframes";
        EXPECT_DOUBLE_EQ( 0.35, b->getOpacity(1.) ) << when << ", B's own value under the expression";
        EXPECT_DOUBLE_EQ( 0.35, b->getOpacity(10.) ) << when << ", B's own value under the expression";
        EXPECT_EQ( 0, b->getOpacityKnob()->getKeyFramesCount(ViewIdx(0), 0) ) << when << ", B has no keyframes";
    };
    expectExpression("with the expression on the node's Opacity");
    context->clearSelection(RotoItem::eSelectionReasonOther);
    expectExpression("after the deselection");
    EXPECT_EQ( "", c->getOpacityKnob()->getExpression(0) ) << "C was not selected";

    context->select(b, RotoItem::eSelectionReasonOther);
    EXPECT_EQ( "curve(frame) / 2", panelOpacity->getExpression(0) ) << "the panel shows B's expression";
    context->clearSelection(RotoItem::eSelectionReasonOther);
    context->select(c, RotoItem::eSelectionReasonOther);
    EXPECT_EQ( "", panelOpacity->getExpression(0) ) << "the panel shows C, without an expression";
    EXPECT_DOUBLE_EQ( 1., panelOpacity->getValue() ) << "the panel shows C's opacity";
    context->clearSelection(RotoItem::eSelectionReasonOther);

    // the expression removed from the node's parameter, A and B selected: removed from both, which have their own
    // values again
    selectBoth();
    EXPECT_EQ( "curve(frame) / 2", panelOpacity->getExpression(0) ) << "the panel shows A's expression";
    setExpressionAsPython(panelOpacity, "");
    context->clearSelection(RotoItem::eSelectionReasonOther);
    for (const BezierPtr& shape : { a, b }) {
        EXPECT_EQ( "", shape->getOpacityKnob()->getExpression(0) ) << shape->getScriptName() << ", removed";
    }
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(1.) ) << "A's animation";
    EXPECT_DOUBLE_EQ( 0.5, a->getOpacity(10.) ) << "A's animation";
    EXPECT_DOUBLE_EQ( 0.7, b->getOpacity(1.) ) << "B's own value";
}

// #3156: the undo of an expression set on the node's parameter, with two shapes selected, gives each shape its own
// expression back: B, which kept its own, its own, and A, which followed the node's parameter, none. As the panel's
// Set expression... and Clear expression (SetExpressionCommand) and a Python undo group do: the node's former
// expression, then the shapes' own states (RotoItemKnobStates).
TEST_F(RotoSelectionTest, ExpressionUndoGivesTheShapesTheirOwnExpressions)
{
    ASSERT_TRUE( makeShapes(false) );
    a->getOpacityKnob()->setValue(0.3);
    ASSERT_NO_THROW( setExpressionAsPython(b->getOpacityKnob(), "0.6") );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    selectBoth();
    ASSERT_EQ( "", panelOpacity->getExpression(0) ) << "the panel shows A";

    RotoItemKnobStates states;
    states.record(panelOpacity);
    setExpressionAsPython(panelOpacity, "0.25");
    EXPECT_EQ( "0.25", a->getOpacityKnob()->getExpression(0) );
    EXPECT_EQ( "0.25", b->getOpacityKnob()->getExpression(0) );
    const auto undo = [&](const char* when) {
        setExpressionAsPython(panelOpacity, ""); // the node's former expression, none
        states.restore();
        EXPECT_EQ( "", a->getOpacityKnob()->getExpression(0) ) << when;
        EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(kTime) ) << when;
        EXPECT_EQ( "0.6", b->getOpacityKnob()->getExpression(0) ) << when;
        EXPECT_DOUBLE_EQ( 0.6, b->getOpacity(kTime) ) << when;
    };
    undo("after the undo");
    setExpressionAsPython(panelOpacity, "0.25");
    EXPECT_EQ( "0.25", b->getOpacityKnob()->getExpression(0) ) << "after the redo";
    undo("after the second undo");
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_EQ( "0.6", b->getOpacityKnob()->getExpression(0) ) << "deselected";
}

// #3156: the expressions of the shapes are saved in the .ntp and loaded, but not those of a project or a copy (the
// clipboard) of Natron 2.5, which copied the node's expression into its selected shapes, where it was never evaluated
// nor loaded: the shape keeps the value that 2.5 rendered.
TEST_F(RotoRenderTest, ShapeExpressionsAreLoadedExceptFromANatron25Project)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // not in _nodes: loading the project below destroys it
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    roto->setScriptName("Roto1");
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    shape->setScriptName("Bezier1");
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    shape->getOpacityKnob()->setValue(0.7);
    ASSERT_NO_THROW( setExpressionAsPython(shape->getOpacityKnob(), "thisItem.getScriptName() == \"Bezier1\" and 0.25") );
    shape.reset();
    roto.reset();
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("saved.ntp"), false, false, 0, 0, eProjectFileFormatText) );

    QFile file( dir + QString::fromUtf8("saved.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("saved.ntp") ) );
    shape = loadedShape(project);
    ASSERT_TRUE( bool(shape) );
    EXPECT_EQ( "thisItem.getScriptName() == \"Bezier1\" and 0.25", shape->getOpacityKnob()->getExpression(0) );
    EXPECT_DOUBLE_EQ( 0.25, shape->getOpacity(kTime) );
    EXPECT_NEAR( 0.25, Alpha( renderFrame( project->getNodeByName("Roto1") ) ).at(250, 250), 1e-5 );
    shape.reset();

    // a copy (the clipboard) of Natron 2.5: a project of Natron 2.6 whose nodes have the archive of Natron 2.5
    // (expectNatron25ValueOfCopiesAndPyPlugs()), loaded without the expression, as 2.5 did; a copy of Natron 2.6 has
    // the archive of saved.ntp, loaded with it above
    {
        QByteArray copy25 = text;
        ASSERT_TRUE( NatronTest::markSavedByNatron25(&copy25) );
        copy25.replace( QByteArray("<VersionMinor>5</VersionMinor>"), "<VersionMinor>" + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>" );
        ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8("copy-2.5.ntp"), copy25) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("copy-2.5.ntp") ) );
        ASSERT_FALSE( project->isLoadingProjectOlderThan26() ) << "a project of Natron 2.6";
        shape = loadedShape(project);
        ASSERT_TRUE( bool(shape) );
        EXPECT_EQ( "", shape->getOpacityKnob()->getExpression(0) ) << "a copy of Natron 2.5";
        EXPECT_DOUBLE_EQ( 0.7, shape->getOpacity(kTime) ) << "a copy of Natron 2.5";
        shape.reset();
    }

    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    ASSERT_TRUE( text.contains(minor) );
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    QFile saved25( dir + QString::fromUtf8("saved-2.5.ntp") );
    ASSERT_TRUE( saved25.open(QIODevice::WriteOnly) );
    ASSERT_EQ( text.size(), saved25.write(text) );
    saved25.close();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("saved-2.5.ntp") ) );
    shape = loadedShape(project);
    ASSERT_TRUE( bool(shape) );
    EXPECT_EQ( "", shape->getOpacityKnob()->getExpression(0) ) << "a Natron 2.5 project";
    EXPECT_DOUBLE_EQ( 0.7, shape->getOpacity(kTime) ) << "a Natron 2.5 project";
    shape.reset();
    project->resetProject();
}

namespace {

// The parameter named name of item
KnobIPtr
itemKnob(const RotoDrawableItem& item,
         const std::string& name)
{
    for (const KnobIPtr& k : item.getKnobs()) {
        if (k->getName() == name) {
            return k;
        }
    }

    return KnobIPtr();
}

// Whether the expression of dimension 0 of knob has its compiled Python function (KnobHelper::validateExpressionInternal())
bool
hasExpressionFunction(const KnobIPtr& knob)
{
    const KnobHelper* helper = dynamic_cast<const KnobHelper*>( knob.get() );

    return helper && helper->hasExpressionFunction(0);
}
} // anonymous namespace

// #3156: the parameters that the render reads with the Roto locks held before (Translate, Activated, Life Time, Life
// Time Frame, Feather) have expressions that call the Roto context (getItemByName()) and the shape (getLabel()), which
// take those locks: the shape renders, without a deadlock (CP.22). The watchdog fails the test if it hangs.
TEST_F(RotoRenderTest, ShapeExpressionsThatCallTheRotoContextRender)
{
    const NodePtr roto = makeRoto();
    ASSERT_TRUE(roto);
    const RotoContextPtr context = roto->getRotoContext();
    const BezierPtr shape = makePolygon(context, kSquare, 0.);
    ASSERT_TRUE(shape);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    const std::string found = "thisNode.getRotoContext().getItemByName(\"" + shape->getScriptName() + "\") is not None";
    const NatronTest::Watchdog watchdog("RotoRenderTest.ShapeExpressionsThatCallTheRotoContextRender");

    // Translate: 200 to the right
    const KnobIPtr translate = itemKnob(*shape, "translate");
    ASSERT_TRUE(translate);
    ASSERT_NO_THROW( setExpressionAsPython(translate, "200 if " + found + " and thisItem.getLabel() else 0") );
    {
        const Alpha alpha( renderFrame(roto) );
        EXPECT_NEAR(0., alpha.at(150, 250), 1e-6) << "Translate";
        EXPECT_NEAR(1., alpha.at(450, 250), 1e-6) << "Translate";
    }
    ASSERT_NO_THROW( setExpressionAsPython(translate, "") );

    // Feather: 20, which the bounding box of the shape includes
    ASSERT_NO_THROW( setExpressionAsPython(shape->getFeatherKnob(), "20 if " + found + " and thisItem.getLabel() else 0") );
    EXPECT_DOUBLE_EQ( 20., shape->getFeatherDistance(kTime) );
    EXPECT_LE( shape->getBoundingBox(kTime).x2, 400. + 20. + 1. );
    EXPECT_GE( shape->getBoundingBox(kTime).x2, 400. + 20. );
    EXPECT_NEAR( 1., Alpha( renderFrame(roto) ).at(250, 250), 1e-6 ) << "Feather";
    ASSERT_NO_THROW( setExpressionAsPython(shape->getFeatherKnob(), "") );

    // Life Time Custom, and Activated: off at frame 3
    const KnobIPtr lifeTime = itemKnob(*shape, "lifeTime");
    ASSERT_TRUE(lifeTime);
    ASSERT_NO_THROW( setExpressionAsPython(lifeTime, "4 if " + found + " else 0") ); // Custom
    ASSERT_NO_THROW( setExpressionAsPython(shape->getActivatedKnob(), "frame != 3 and " + found) );
    for (double time : { 1., 3. }) {
        EXPECT_EQ( time != 3., shape->isActivated(time) ) << "Activated, frame " << time;
        EXPECT_NEAR(time != 3. ? 1. : 0., Alpha( renderFrame(roto, 0, RectI(), time) ).at(250, 250), 1e-6) << "Activated, frame " << time;
    }

    // Life Time Single, at the Life Time Frame: the frame of the render
    ASSERT_NO_THROW( setExpressionAsPython(lifeTime, "1 if " + found + " else 0") ); // Single
    ASSERT_NO_THROW( setExpressionAsPython(shape->getLifeTimeFrameKnob(), "frame if thisItem.getLabel() else -100") );
    EXPECT_TRUE( shape->isActivated(3.) ) << "Life Time Frame";
    EXPECT_NEAR( 1., Alpha( renderFrame(roto, 0, RectI(), 3.) ).at(250, 250), 1e-6 ) << "Life Time Frame";
}

// #3156: an animated Life Time Frame without an expression is read at frame 0, as Natron 2.5 read it (Natron 2.5.0
// doesn't render a shape whose Life Time is Single and whose Life Time Frame is 1 at frame 1 and 20 at frame 20, at
// frame 20): its projects render the same. With an expression, which only Natron 2.6 has, at the frame of the render.
TEST_F(RotoRenderTest, AnimatedLifeTimeFrameIsReadAsInNatron25)
{
    const NodePtr roto = makeRoto();
    ASSERT_TRUE(roto);
    const BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE(shape);
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    const KnobChoicePtr lifeTime = std::dynamic_pointer_cast<KnobChoice>( itemKnob(*shape, "lifeTime") );
    ASSERT_TRUE(lifeTime);
    lifeTime->setValue(1); // Single
    const KnobIntPtr frame = shape->getLifeTimeFrameKnob();
    frame->setValueAtTime(1., 1, ViewSpec::all(), 0);
    frame->setValueAtTime(20., 20, ViewSpec::all(), 0);
    EXPECT_TRUE( shape->isActivated(1.) );
    EXPECT_FALSE( shape->isActivated(20.) ) << "as in Natron 2.5: the Life Time Frame at frame 0, 1";
    EXPECT_NEAR( 0., Alpha( renderFrame(roto, 0, RectI(), 20.) ).at(250, 250), 1e-6 );
    ASSERT_NO_THROW( setExpressionAsPython(frame, "frame") );
    EXPECT_TRUE( shape->isActivated(20.) ) << "an expression: at the frame of the render";
    EXPECT_NEAR( 1., Alpha( renderFrame(roto, 0, RectI(), 20.) ).at(250, 250), 1e-6 );
}

// #3156: the Color of a shape that blends (its colour goes through an internal Constant node) with an expression that
// reads the shape (thisItem) renders with the expression's value at each frame: the Constant node follows the shape's
// Color. A copy of the expression on the Constant node, whose thisItem doesn't exist, was invalid there, and the
// Constant node had the shape's own value.
TEST_F(RotoRenderTest, ColorExpressionOfABlendingShapeRenders)
{
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    NodePtr roto = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTO, background);
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE( bool(shape) );
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    shape->getOperatorKnob()->setValue( (int)eMergeMultiply, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    ASSERT_NO_THROW( setExpressionAsPython(shape->getColorKnob(), "0.25 * frame if thisItem.getScriptName() else 1") );
    // the Constant node's colour follows the shape's, with no copy of its expression, which would be compiled with the
    // Constant node, fail on thisItem (a NameError printed), and stay in the list of invalid expressions
    const NodePtr constant = shape->getColorNode();
    ASSERT_TRUE(constant);
    const KnobIPtr constantColor = constant->getKnobByName("color");
    ASSERT_TRUE(constantColor);
    EXPECT_EQ( KnobIPtr( shape->getColorKnob() ), constantColor->getMaster(0).second ) << "it follows the shape's Color";
    for (int i = 0; i < constantColor->getDimension(); ++i) {
        EXPECT_EQ( "", constantColor->getExpression(i) ) << "dimension " << i;
    }
    EXPECT_FALSE( roto->getApp()->isInvalidExpressionKnob( constantColor.get() ) );
    const RectI window(0, 0, 500, 500);
    for (double time : { 1., 2. }) {
        const Alpha image( renderFrame(roto, 0, window, time) );
        EXPECT_NEAR(background[0] * 0.25 * time, image.channelAt(250, 250, 0), 1e-5) << "red, frame " << time;
        EXPECT_NEAR(background[1], image.channelAt(250, 250, 1), 1e-5) << "green, frame " << time;
    }
    EXPECT_FALSE( roto->getApp()->isInvalidExpressionKnob( constantColor.get() ) ) << "after the renders";
    // without the expression, the shape's own value again
    ASSERT_NO_THROW( setExpressionAsPython(shape->getColorKnob(), "") );
    shape->getColorKnob()->setValue(0.5, ViewSpec::all(), 0);
    EXPECT_NEAR( background[0] * 0.5, Alpha( renderFrame(roto, 0, window, 2.) ).channelAt(250, 250, 0), 1e-5 );
}

// #3156: the bounding box of a closed shape reads the parameters that it uses (the feather), not the brush size,
// which only an open shape uses: an expression on it is not evaluated for nothing. The expression counts its
// evaluations in the builtins module (the output of a script is not captured outside of the GUI: the scripts check).
TEST_F(RotoRenderTest, BoundingBoxOfAClosedShapeDoesntEvaluateItsBrushSize)
{
    const NodePtr roto = makeRoto();
    ASSERT_TRUE(roto);
    const BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE(shape);
    ASSERT_FALSE( shape->isOpenBezier() );
    const std::string builtins = "__import__('builtins').__dict__";
    ASSERT_NO_THROW( setExpressionAsPython(shape->getBrushSizeKnob(), builtins + ".__setitem__('natronTestBrushSizeReads', " + builtins +
                                           ".get('natronTestBrushSizeReads', 0) + 1) or 10") );
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import builtins\nbuiltins.natronTestBrushSizeReads = 0\n", &err, &output) ) << err;
    (void)shape->getBoundingBox(kTime);
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import builtins\nassert builtins.natronTestBrushSizeReads == 0, builtins.natronTestBrushSizeReads\n", &err, &output) )
            << "the bounding box of a closed shape evaluated its brush size: " << err;
    EXPECT_DOUBLE_EQ( 10., shape->getBrushSizeKnob()->getValueAtTime(kTime) );
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import builtins\nassert builtins.natronTestBrushSizeReads >= 1\n", &err, &output) )
            << "the counter of the expression: " << err;
}

// #3156: a shape whose expression reads a node that is then deleted gives its own value: the deletion makes the
// expression invalid, as on a parameter of a node (Node::deactivate() used to skip the parameters of the shapes, which
// have no holder), and its result computed before is not given any more; the undo of the deletion (Node::activate())
// makes it valid again.
TEST_F(RotoRenderTest, ShapeExpressionReadingADeletedNodeGivesTheShapesValue)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NodePtr roto = makeRoto();
    ASSERT_TRUE(roto);
    const BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE(shape);
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    NodePtr other = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(other);
    other->setScriptName("DeletedReadByTheShape");
    std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") )->setValue(0.4);
    shape->getOpacityKnob()->setValue(0.6);
    ASSERT_NO_THROW( setExpressionAsPython(shape->getOpacityKnob(), "DeletedReadByTheShape.mix.get() / 2") );
    EXPECT_DOUBLE_EQ( 0.2, shape->getOpacity(kTime) );
    // the deletion of the node in the node graph, and its undo (RemoveMultipleNodesCommand)
    other->deactivate(NodesList(), false /*disconnectAll*/, true /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    EXPECT_FALSE( shape->getOpacityKnob()->isExpressionValid(0, NULL) ) << "the node read was deleted";
    EXPECT_DOUBLE_EQ( 0.6, shape->getOpacity(kTime) ) << "the node read was deleted";
    other->activate(NodesList(), false /*restoreAll*/, false /*triggerRender*/);
    EXPECT_TRUE( shape->getOpacityKnob()->isExpressionValid(0, NULL) ) << "the deletion undone";
    EXPECT_DOUBLE_EQ( 0.2, shape->getOpacity(kTime) ) << "the deletion undone";

    other->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    other.reset();
    EXPECT_FALSE( shape->getOpacityKnob()->isExpressionValid(0, NULL) ) << "the node read was destroyed";
    EXPECT_DOUBLE_EQ( 0.6, shape->getOpacity(kTime) ) << "the node read was destroyed";
}

// #3156: selecting shapes links their parameters to the node's own, which the node walks: the render set-up doesn't
// walk the parameters of every shape for that (KnobHolder::getAllExpressionDependenciesRecursive()), as it would for
// each of the thousands of strokes of a RotoPaint node; it walks them once one has an expression that reads a
// parameter.
TEST_F(RotoSelectionTest, SelectedShapesAreNotWalkedByTheRenderSetUp)
{
    ASSERT_TRUE( makeShapes() );
    const auto holdersWalkedByARender = [this]() {
        const unsigned long long before = KnobHolder::getExpressionDependenciesHoldersWalkedCount();
        (void)renderFrame(roto);

        return KnobHolder::getExpressionDependenciesHoldersWalkedCount() - before;
    };
    EXPECT_EQ( 0ULL, holdersWalkedByARender() ) << "two shapes selected";
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_EQ( 0ULL, holdersWalkedByARender() ) << "deselected";

    ASSERT_NO_THROW( setExpressionAsPython(a->getOpacityKnob(), "thisNode.hostMix.get() / 2") );
    EXPECT_DOUBLE_EQ( 0.5, a->getOpacity(kTime) );
    EXPECT_LE( 1ULL, holdersWalkedByARender() ) << "a shape's expression reads a parameter";
}

// #3156: a stroke's Brush Size, read with the stroke locked before, has an expression that calls the stroke and the
// Roto context: the stroke renders, without a deadlock.
TEST_F(RotoRenderTest, StrokeExpressionThatCallsTheRotoContextRenders)
{
    const double background[4] = { 0.1, 0.2, 0.3, 1. };
    const NodePtr rotoPaint = makeRotoOverBackground(_nodes, PLUGINID_NATRON_ROTOPAINT, background);
    ASSERT_TRUE( rotoPaint && rotoPaint->getRotoContext() );
    const RotoContextPtr context = rotoPaint->getRotoContext();
    const RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE(stroke);
    for (int i = 0; i <= 20; ++i) {
        Point p;
        p.x = 100. + 15. * i;
        p.y = 250.;
        ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
    }
    stroke->setStrokeFinished();
    stroke->getLifeTimeFrameKnob()->setValue( (int)kTime );
    stroke->getBrushHardnessKnob()->setValue(1.);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    const NatronTest::Watchdog watchdog("RotoRenderTest.StrokeExpressionThatCallsTheRotoContextRenders");
    ASSERT_NO_THROW( setExpressionAsPython(stroke->getBrushSizeKnob(), "40 if thisNode.getRotoContext().getItemByName(\"" +
                                           stroke->getScriptName() + "\") is not None and thisItem.getLabel() else 1") );
    const RectD bbox = stroke->getBoundingBox(kTime);
    EXPECT_LE(bbox.y2, 250. + 20. + 2.) << "half the brush size of the expression";
    EXPECT_GE(bbox.y2, 250. + 20.) << "half the brush size of the expression";
    const ImagePtr rendered = renderFrame( rotoPaint, 0, RectI(0, 0, 500, 500) );
    ASSERT_TRUE( bool(rendered) ) << "the render";
    const Alpha image(rendered);
    EXPECT_GT(image.channelAt(250, 262, 0), 0.9) << "inside the brush size of the expression";
    EXPECT_NEAR(background[0], image.channelAt(250, 300, 0), 1e-6) << "outside the stroke";
}

// #3156: an expression of a shape that reads another node, which the render's frame tree doesn't otherwise reach, gets
// its value at the frame of the render, not at the timeline's (the shape's parameters are in the dependencies that
// get render arguments, KnobHolder::getAllExpressionDependenciesRecursive()). A parameter of a shape read without a
// time (Param.get(), getValue()) is read at the timeline's frame.
TEST_F(RotoRenderTest, ShapeExpressionReadsAnotherNodeAtTheFrameOfTheRender)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NodePtr roto = makeRoto();
    const NodePtr other = _nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(roto && other);
    const KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") );
    ASSERT_TRUE(mix);
    mix->setValueAtTime(1., 0.2, ViewSpec::all(), 0);
    mix->setValueAtTime(5., 0.8, ViewSpec::all(), 0);
    const BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE(shape);
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    const TimeLinePtr timeline = roto->getApp()->getTimeLine();
    const SequenceTime savedTime = timeline->currentFrame();
    timeline->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
    ASSERT_NO_THROW( setExpressionAsPython(shape->getOpacityKnob(), other->getScriptName() + ".mix.get()") );
    EXPECT_NEAR( 0.8, Alpha( renderFrame(roto, 0, RectI(), 5.) ).at(250, 250), 1e-5 ) << "frame 5, the timeline at 1";
    EXPECT_NEAR( 0.2, Alpha( renderFrame(roto, 0, RectI(), 1.) ).at(250, 250), 1e-5 ) << "frame 1";

    ASSERT_NO_THROW( setExpressionAsPython(shape->getOpacityKnob(), "frame / 10.") );
    timeline->seekFrame(5, false, NULL, eTimelineChangeReasonOtherSeek);
    EXPECT_DOUBLE_EQ( 0.5, shape->getOpacityKnob()->getValue() ) << "getValue(), the timeline at 5";
    timeline->seekFrame(savedTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

// #3156: a shape's expression that reads a shape of another Roto node, which reads a third node, renders at the frame
// of the render: the other Roto node and the node that its shape reads get the render's arguments (the dependencies
// of a parameter of a shape, which has no holder, are its Roto node's, KnobHelper::getExpressionHolder()).
TEST_F(RotoRenderTest, ShapeExpressionReadsAShapeOfAnotherRotoNodeAtTheFrameOfTheRender)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NodePtr roto = makeRoto();
    const NodePtr otherRoto = makeRoto();
    const NodePtr other = _nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(roto && otherRoto && other);
    const KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") );
    ASSERT_TRUE(mix);
    mix->setValueAtTime(1., 0.2, ViewSpec::all(), 0);
    mix->setValueAtTime(5., 0.8, ViewSpec::all(), 0);
    const BezierPtr shape = makePolygon(roto->getRotoContext(), kSquare, 0.);
    const BezierPtr otherShape = makePolygon(otherRoto->getRotoContext(), kSquare, 0.);
    ASSERT_TRUE(shape && otherShape);
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    otherRoto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    const TimeLinePtr timeline = roto->getApp()->getTimeLine();
    const SequenceTime savedTime = timeline->currentFrame();
    timeline->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
    ASSERT_NO_THROW( setExpressionAsPython(otherShape->getOpacityKnob(), other->getScriptName() + ".mix.get()") );
    ASSERT_NO_THROW( setExpressionAsPython(shape->getOpacityKnob(), otherRoto->getScriptName() + ".getRotoContext().getItemByName(\"" +
                                           otherShape->getScriptName() + "\").getOpacityParam().getValueAtTime(frame)") );
    EXPECT_NEAR( 0.8, Alpha( renderFrame(roto, 0, RectI(), 5.) ).at(250, 250), 1e-5 ) << "frame 5, the timeline at 1";
    EXPECT_NEAR( 0.2, Alpha( renderFrame(roto, 0, RectI(), 1.) ).at(250, 250), 1e-5 ) << "frame 1";
    timeline->seekFrame(savedTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

// #3156: a script's Param.setExpression() on a parameter of a shape returns True and sets it (the script checks the
// return value: its output is not captured outside of the GUI).
TEST_F(RotoSelectionTest, PythonSetExpressionOnAShapeParameter)
{
    ASSERT_TRUE( makeShapes(false) );
    const std::string item = roto->getApp()->getAppIDString() + "." + roto->getFullyQualifiedName() + ".getRotoContext().getItemByName(\"" +
                             a->getScriptName() + "\")";
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "assert " + item + ".getParam(\"opacity\").setExpression(\"thisItem.getScriptName() and 0.35\", False, 0) is True\n",
                     &err, &output) ) << err;
    EXPECT_EQ( "thisItem.getScriptName() and 0.35", a->getOpacityKnob()->getExpression(0) );
    EXPECT_DOUBLE_EQ( 0.35, a->getOpacity(kTime) );
}

// #3156: the expressions of a shape are compiled with its name and the name of its node: after a rename of the shape
// (compiled again with its new name), of the Roto node, or of a node that the expression reads, the shape still
// evaluates its expression.
TEST_F(RotoSelectionTest, ShapeExpressionsAfterRenames)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE( makeShapes(false) );
    const NodePtr other = _nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(other);
    other->setScriptName("ReadByTheShape");
    std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") )->setValue(0.4);
    ASSERT_NO_THROW( setExpressionAsPython(a->getOpacityKnob(), "ReadByTheShape.mix.get() / 2 if thisItem.getScriptName() == \"Renamed\" else 0.9") );
    EXPECT_DOUBLE_EQ( 0.9, a->getOpacity(kTime) );
    EXPECT_TRUE( hasExpressionFunction( a->getOpacityKnob() ) );

    a->setScriptName("Renamed");
    EXPECT_DOUBLE_EQ( 0.2, a->getOpacity(kTime) ) << "the shape renamed";
    EXPECT_TRUE( hasExpressionFunction( a->getOpacityKnob() ) );

    roto->setScriptName("RotoRenamed");
    std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") )->setValue(0.6);
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(kTime) ) << "the Roto node renamed";
    EXPECT_TRUE( hasExpressionFunction( a->getOpacityKnob() ) );

    other->setScriptName("ReadRenamed");
    EXPECT_EQ( "ReadRenamed.mix.get() / 2 if thisItem.getScriptName() == \"Renamed\" else 0.9", a->getOpacityKnob()->getExpression(0) );
    std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") )->setValue(0.8);
    EXPECT_DOUBLE_EQ( 0.4, a->getOpacity(kTime) ) << "the node read renamed";
}

// #3156: a copy of a shape (the shape panel's duplicate and paste: RotoContext::makeItemCopy(), then addItem())
// evaluates its expression with itself (thisItem), and the original with itself; removing the copy removes its
// functions, and its undo (addItem() again) compiles them again.
TEST_F(RotoSelectionTest, CopyOfAShapeEvaluatesItsExpressionWithItself)
{
    ASSERT_TRUE( makeShapes(false) );
    const std::string expr = "0.1 if thisItem.getScriptName() == \"" + a->getScriptName() + "\" else 0.9";
    ASSERT_NO_THROW( setExpressionAsPython(a->getOpacityKnob(), expr) );
    const RotoLayerPtr layer = a->getParentLayer();
    ASSERT_TRUE(layer);
    const std::string copyName = context->getItemCopyName(a);
    const BezierPtr copy = std::dynamic_pointer_cast<Bezier>( RotoContext::makeItemCopy(a, copyName, layer) );
    ASSERT_TRUE(copy);
    context->addItem(layer, 0, copy, RotoItem::eSelectionReasonOther);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_EQ( expr, copy->getOpacityKnob()->getExpression(0) );
    EXPECT_DOUBLE_EQ( 0.9, copy->getOpacity(kTime) ) << "the copy";
    EXPECT_DOUBLE_EQ( 0.1, a->getOpacity(kTime) ) << "the original";
    EXPECT_TRUE( hasExpressionFunction( copy->getOpacityKnob() ) );

    context->removeItem(copy, RotoItem::eSelectionReasonOther);
    EXPECT_FALSE( hasExpressionFunction( copy->getOpacityKnob() ) ) << "removed";
    EXPECT_DOUBLE_EQ( 0.1, a->getOpacity(kTime) ) << "the original";
    context->addItem(layer, 0, copy, RotoItem::eSelectionReasonOther);
    EXPECT_TRUE( hasExpressionFunction( copy->getOpacityKnob() ) ) << "back";
    EXPECT_DOUBLE_EQ( 0.9, copy->getOpacity(kTime) ) << "the copy back";
}

// #3156: a shape moved to another layer (removeItem(), then addItem(), as the Roto panel and Python's Layer.addItem()
// do) keeps its expression, compiled again, and evaluates it with itself; a copy of the Roto node (a paste or a
// duplicate: a node made from its serialization) evaluates the expression of its shape with its own shape (thisItem),
// and the original with the original's; an expression that names the Roto node names the copy in the copy.
TEST_F(RotoSelectionTest, MovedShapeAndCopiedNodeEvaluateTheirExpressionsWithTheirShapes)
{
    ASSERT_TRUE( makeShapes(false) );
    const std::string expr = "thisItem.getFeatherDistanceParam().get() / 100";
    a->getFeatherKnob()->setValueAtTime(kTime, 10., ViewSpec::all(), 0); // its keyframe (makePolygon())
    ASSERT_NO_THROW( setExpressionAsPython(a->getOpacityKnob(), expr) );
    EXPECT_DOUBLE_EQ( 0.1, a->getOpacity(kTime) );
    const std::string bExpr = roto->getScriptName() + ".hostMix.get() / 2"; // renamed in the copy
    ASSERT_NO_THROW( setExpressionAsPython(b->getOpacityKnob(), bExpr) );
    EXPECT_DOUBLE_EQ( 0.5, b->getOpacity(kTime) );

    const RotoLayerPtr layer = context->addLayer();
    ASSERT_TRUE(layer);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    context->removeItem(a, RotoItem::eSelectionReasonOther);
    context->addItem(layer, 0, a, RotoItem::eSelectionReasonOther);
    ASSERT_EQ( layer, a->getParentLayer() );
    EXPECT_EQ( expr, a->getOpacityKnob()->getExpression(0) );
    EXPECT_TRUE( hasExpressionFunction( a->getOpacityKnob() ) ) << "compiled again in its new layer";
    a->getFeatherKnob()->setValueAtTime(kTime, 20., ViewSpec::all(), 0); // its keyframe (makePolygon())
    EXPECT_DOUBLE_EQ( 0.2, a->getOpacity(kTime) ) << "moved";

    const NodeSerializationPtr copy = std::make_shared<NodeSerialization>(roto);
    CreateNodeArgs args( copy->getPluginID(), roto->getApp()->getProject() );
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, copy);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    const NodePtr copied = roto->getApp()->createNode(args);
    ASSERT_TRUE( copied && copied->getRotoContext() );
    ASSERT_NE( roto->getScriptName(), copied->getScriptName() );
    {
        // then its links and expressions, as a paste or a duplicate restores them, with the names of the nodes that
        // the copy renamed (NodeGraph::copyNodesAndCreateInGroup())
        std::map<std::string, std::string> renames;
        renames[roto->getScriptName()] = copied->getScriptName();
        NodesList allNodes;
        roto->getApp()->getProject()->getActiveNodesExpandGroups(&allNodes);
        copied->storeKnobsLinks(*copy, renames);
        copied->restoreKnobsLinks(allNodes, renames, false);
    }
    const BezierPtr copiedA = std::dynamic_pointer_cast<Bezier>( copied->getRotoContext()->getItemByName( a->getScriptName() ) );
    ASSERT_TRUE(copiedA);
    EXPECT_EQ( expr, copiedA->getOpacityKnob()->getExpression(0) );
    copiedA->getFeatherKnob()->setValueAtTime(kTime, 30., ViewSpec::all(), 0);
    EXPECT_DOUBLE_EQ( 0.3, copiedA->getOpacity(kTime) ) << "the copy's shape";
    EXPECT_DOUBLE_EQ( 0.2, a->getOpacity(kTime) ) << "the original's";
    const BezierPtr copiedB = std::dynamic_pointer_cast<Bezier>( copied->getRotoContext()->getItemByName( b->getScriptName() ) );
    ASSERT_TRUE(copiedB);
    EXPECT_EQ( copied->getScriptName() + ".hostMix.get() / 2", copiedB->getOpacityKnob()->getExpression(0) ) << "renamed";
    std::dynamic_pointer_cast<KnobDouble>( copied->getKnobByName("hostMix") )->setValue(0.6);
    EXPECT_DOUBLE_EQ( 0.3, copiedB->getOpacity(kTime) ) << "the copy's shape reads the copy";
    EXPECT_DOUBLE_EQ( 0.5, b->getOpacity(kTime) ) << "the original's reads the original";
    copied->destroyNode(true, false);
    EXPECT_DOUBLE_EQ( 0.2, a->getOpacity(kTime) ) << "the original, once the copy is destroyed";
}

// #3156: a selected shape whose expression fails gives its own value, to itself and to the node's parameter that
// shows its expression (which used to read the shape, which read the node's parameter, its master, again, until the
// stack overflowed): an expression that raises at every frame, kept as invalid as a loaded project keeps it, and an
// expression that reads a node that was deleted since.
TEST_F(RotoSelectionTest, ASelectedShapeWhoseExpressionFailsGivesItsOwnValue)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    a->getOpacityKnob()->setValue(0.3);
    a->getOpacityKnob()->setExpression(0, "1 / (frame - frame)", false, false /*failIfInvalid*/);
    context->select(a, RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.3, a->getOpacity(kTime) ) << "an expression that raises";
    EXPECT_DOUBLE_EQ( 0.3, panelOpacity->getValueAtTime(kTime) ) << "an expression that raises, on the node";
    context->clearSelection(RotoItem::eSelectionReasonOther);

    NodePtr other = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(other);
    other->setScriptName("DeletedReadByTheShape");
    std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") )->setValue(0.4);
    b->getOpacityKnob()->setValue(0.6);
    ASSERT_NO_THROW( setExpressionAsPython(b->getOpacityKnob(), "DeletedReadByTheShape.mix.get() / 2") );
    EXPECT_DOUBLE_EQ( 0.2, b->getOpacity(kTime) );
    other->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    other.reset();
    context->select(b, RotoItem::eSelectionReasonOther);
    EXPECT_DOUBLE_EQ( 0.6, b->getOpacity(kTime) ) << "an expression that reads a deleted node";
    EXPECT_DOUBLE_EQ( 0.6, panelOpacity->getValueAtTime(kTime) ) << "an expression that reads a deleted node, on the node";
    context->clearSelection(RotoItem::eSelectionReasonOther);
}

// #3156: a link to a parameter of a shape, from a node's parameter (Param.slaveTo() in Python) or from another shape's,
// is saved as no link, with its value, in a project and in a Python project (Project::exportToPython()): the shape is
// no node (its parameters have no holder). Saving one aborted (a null holder, in ValueSerialization::setMasterFrom()).
TEST_F(RotoSelectionTest, LinksToAShapeParameterAreSavedAsValues)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE( makeShapes(false) );
    NodePtr other = _nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(other);
    const KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") );
    ASSERT_TRUE(mix);
    a->getOpacityKnob()->setValue(0.3);
    ASSERT_TRUE( mix->slaveTo(0, a->getOpacityKnob(), 0) ) << "a node's parameter";
    ASSERT_TRUE( b->getOpacityKnob()->slaveTo(0, a->getOpacityKnob(), 0) ) << "another shape's";
    EXPECT_DOUBLE_EQ( 0.3, mix->getValue() );
    EXPECT_DOUBLE_EQ( 0.3, b->getOpacity(kTime) );

    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("shape-links.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile file( dir + QString::fromUtf8("shape-links.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    const QString text = QString::fromUtf8( file.readAll() );
    EXPECT_FALSE( text.contains( QString::fromUtf8("<MasterKnobName>opacity</MasterKnobName>") ) ) << "saved as no link";

    QString py;
    ASSERT_NO_THROW( py = project->exportToPython() );
    EXPECT_FALSE( py.contains( QString::fromUtf8("slaveTo(") ) ) << py.toStdString();
    EXPECT_TRUE( py.contains( QString::fromUtf8("getParam(\"mix\")") ) ) << "the value of mix: " << py.toStdString();
    EXPECT_DOUBLE_EQ( 0.3, mix->getValue() ) << "still linked in the session";
    EXPECT_DOUBLE_EQ( 0.3, b->getOpacity(kTime) );
    mix->unSlave(0, false);
}

// #3156: a parameter of another node linked to a parameter of the Roto node (Param.slaveTo()) follows its value, and
// doesn't take the expression that it shows, the selected shape's: it would evaluate it with itself, where thisItem
// doesn't exist (an invalid expression, instead of the value it follows). The unlink doesn't copy it either.
TEST_F(RotoSelectionTest, LinkToTheNodesParameterTakesNoShownExpression)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    NodePtr other = _nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(other);
    const KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") );
    ASSERT_TRUE(mix);
    const std::string expr = "0.25 if thisItem.getScriptName() else 0.75";
    a->getOpacityKnob()->setExpression(0, expr, false, true);
    context->select(a, RotoItem::eSelectionReasonOther);
    ASSERT_EQ( expr, panelOpacity->getExpression(0) ) << "shown by the node";

    ASSERT_TRUE( mix->slaveTo(0, panelOpacity, 0) );
    EXPECT_EQ( "", mix->getExpression(0) ) << "linked";
    EXPECT_FALSE( other->getApp()->isInvalidExpressionKnob( mix.get() ) ) << "linked";
    EXPECT_DOUBLE_EQ( 0.25, mix->getValueAtTime(kTime) ) << "the value shown, the selected shape's";
    mix->unSlave(0, true /*copyState*/);
    EXPECT_EQ( "", mix->getExpression(0) ) << "unlinked";
    EXPECT_FALSE( other->getApp()->isInvalidExpressionKnob( mix.get() ) ) << "unlinked";
    context->clearSelection(RotoItem::eSelectionReasonOther);
}

// #3156: the rule for the scripts written for Natron 2.5 (a value that a script sets on the node's parameter, with no
// shape selected, goes to the last shape that it made, as 2.5 selected it) lasts only as long as the script: it ends
// when the script returns to the event loop, and on an edit in the properties panel, so that no later edit reaches a
// shape that the panel doesn't show as selected.
TEST_F(RotoSelectionTest, Natron25ScriptRuleEndsWithTheScript)
{
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);

    // during the script (Roto.createBezier() calls onShapeMadeByScript()): the shape takes the value
    context->onShapeMadeByScript(a);
    panelOpacity->setValue(0.4, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
    EXPECT_DOUBLE_EQ( 0.4, a->getOpacity(kTime) ) << "during the script";

    // the script returned
    QCoreApplication::processEvents();
    panelOpacity->setValue(0.6, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
    EXPECT_DOUBLE_EQ( 0.4, a->getOpacity(kTime) ) << "after the script";

    // an edit in the panel, then a script's edit
    context->onShapeMadeByScript(b);
    panelOpacity->setValue(0.7, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_DOUBLE_EQ( 1., b->getOpacity(kTime) ) << "a panel edit";
    panelOpacity->setValue(0.8, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
    EXPECT_DOUBLE_EQ( 1., b->getOpacity(kTime) ) << "after a panel edit";
    QCoreApplication::processEvents();
}

// #3156: the rule for the scripts written for Natron 2.5 ends when the outermost script returns, not in an event loop
// that the script runs meanwhile (app.waitForRenders() here; app.loadProject(), a progress bar), where Natron 2.5 kept
// the new shape selected.
TEST_F(RotoSelectionTest, Natron25ScriptRuleLastsThroughANestedEventLoop)
{
    ASSERT_TRUE( makeShapes(false) );
    const std::string app = roto->getApp()->getAppIDString();
    const std::string node = app + "." + roto->getFullyQualifiedName();
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "natronTestShape = " + node + ".getRotoContext().createRectangle(0, 0, 100, 0)\n"
                     "natronTestShape.setScriptName('NestedLoopShape')\n"
                     + app + ".waitForRenders()\n"
                     + node + ".getParam('opacity').set(0.4)\n"
                     "del natronTestShape\n", &err, &output) ) << err;
    const RotoItemPtr item = context->getItemByName("NestedLoopShape");
    const Bezier* shape = dynamic_cast<const Bezier*>( item.get() );
    ASSERT_TRUE(shape);
    EXPECT_DOUBLE_EQ( 0.4, shape->getOpacity(kTime) ) << "set after the nested event loop";
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(node + ".getParam('opacity').set(0.6)\n", &err, &output) ) << err;
    EXPECT_DOUBLE_EQ( 0.4, shape->getOpacity(kTime) ) << "set by the next script";
}

// #3156: an expression that a script written for Natron 2.5 sets on the node's parameter after Roto.createLayer(), for
// the next shape, is not kept when the script makes none: Natron 2.5 saved it on the node, which no shape followed.
// The error log says so when the script returns.
TEST_F(RotoSelectionTest, Natron25ScriptExpressionThatNoShapeGotIsLogged)
{
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    const std::string warning = "The expression 0.5 of the parameter opacity, which a script set after it made a layer";
    const int warningsBefore = NatronTest::errorLogCount(warning);
    context->onLayerMadeByScript();
    ASSERT_NO_THROW( panelOpacity->setExpression(0, "0.5", false, true) ) << "kept on the node";
    EXPECT_EQ( "0.5", panelOpacity->getExpression(0) );
    EXPECT_EQ( warningsBefore, NatronTest::errorLogCount(warning) ) << "during the script";
    QCoreApplication::processEvents(); // the script returned
    EXPECT_EQ( warningsBefore + 1, NatronTest::errorLogCount(warning) ) << "the error log says that it is not kept";
    panelOpacity->clearExpression(0, true);
}

// #3156: a script's expression on the node's parameter goes to the selected shapes: Param.setExpression() refuses it,
// and returns False, when no shape is selected (it would go nowhere) or when it is invalid, as on any parameter. An
// expression that only a shape can evaluate (thisItem) is valid: it is checked with the first selected shape.
TEST_F(RotoSelectionTest, ScriptExpressionOnTheNodesParameterNeedsASelectedShape)
{
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    const std::string param = roto->getApp()->getAppIDString() + "." + roto->getFullyQualifiedName() + ".getParam(\"opacity\")";
    std::string err, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert " + param + ".setExpression(\"0.5\", False) is False\n", &err, &output) )
            << "no shape selected: " << err;
    EXPECT_EQ( "", panelOpacity->getExpression(0) );

    context->select(a, RotoItem::eSelectionReasonOther);
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert " + param + ".setExpression(\"0.5 +\", False) is False\n", &err, &output) )
            << "a syntax error: " << err;
    EXPECT_EQ( "", a->getOpacityKnob()->getExpression(0) ) << "a syntax error";

    const std::string expr = "0.25 if thisItem.getScriptName() == '" + a->getScriptName() + "' else 0.75";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert " + param + ".setExpression(\"" + expr + "\", False) is True\n", &err, &output) )
            << "thisItem: " << err;
    EXPECT_EQ( expr, a->getOpacityKnob()->getExpression(0) );
    EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(kTime) );
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_EQ( expr, a->getOpacityKnob()->getExpression(0) ) << "deselected";
}

// #3156: the expression editor and the fields of the node's parameter (EditExpressionDialog, SpinBox) check an
// expression with validateExpression(), which checks it with the first selected shape, where it goes, so that the GUI
// accepts and previews thisItem as Python does; with no shape selected, it says why it goes nowhere.
TEST_F(RotoSelectionTest, ExpressionOnTheNodesParameterIsCheckedWithTheSelectedShape)
{
    ASSERT_TRUE( makeShapes(false) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    const std::string expr = "0.25 if thisItem.getScriptName() == \"" + a->getScriptName() + "\" else 0.75";
    std::string result, compiled;
    EXPECT_THROW( compiled = panelOpacity->validateExpression(expr, 0, false, &result), std::exception ) << "no shape selected";
    context->select(a, RotoItem::eSelectionReasonOther);
    ASSERT_NO_THROW( compiled = panelOpacity->validateExpression(expr, 0, false, &result) );
    // the function compiled with the shape (KnobHelper::validateExpressionInternal())
    EXPECT_NE( std::string::npos, compiled.find(".getRotoContext().getItemByName(\"" + a->getScriptName() + "\")") ) << compiled;
    EXPECT_DOUBLE_EQ( 0.25, std::stod(result) );
    EXPECT_EQ( "", a->getOpacityKnob()->getExpression(0) ) << "only checked";
    context->clearSelection(RotoItem::eSelectionReasonOther);
}

// #3156: the parameters of a Roto node that no shape has (Interactive, the buttons) are not the shapes': with shapes
// selected, an expression on Interactive is its own, evaluated and saved, as on any parameter of a node.
TEST_F(RotoSelectionTest, NodeParameterThatNoShapeHasKeepsItsExpression)
{
    ASSERT_TRUE( makeShapes() );
    const KnobIPtr interactive = roto->getKnobByName("RotoTransformInteractive");
    ASSERT_TRUE(interactive);
    EXPECT_FALSE( interactive->areExpressionsShownOnly() );
    EXPECT_TRUE( roto->getKnobByName("opacity")->areExpressionsShownOnly() ) << "a parameter that the shapes have";
    const std::string param = roto->getApp()->getAppIDString() + "." + roto->getFullyQualifiedName() + ".getParam(\"RotoTransformInteractive\")";
    const std::string expr = "frame != -1234";
    std::string err, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert " + param + ".setExpression(\"" + expr + "\", False) is True\n", &err, &output) )
            << err;
    EXPECT_EQ( expr, interactive->getExpression(0) );
    EXPECT_TRUE( interactive->isExpressionValid(0, NULL) );

    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = roto->getApp()->getProject();
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("interactive.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile file( dir + QString::fromUtf8("interactive.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    EXPECT_TRUE( file.readAll().contains( QByteArray( expr.c_str() ) ) ) << "saved";
    context->clearSelection(RotoItem::eSelectionReasonOther);
}

// #3156, the copy that the node's parameter shows of the expression of a selected shape: an expression that only the
// shape can evaluate (thisItem) is valid there, and isn't evaluated with the node: the node's value is the shape's.
TEST_F(RotoSelectionTest, TheNodeShowsTheExpressionOfTheSelectedShape)
{
    ASSERT_TRUE( makeShapes(false) );
    const std::string expr = "0.25 if thisItem.getScriptName() == \"" + a->getScriptName() + "\" else 0.75";
    ASSERT_NO_THROW( setExpressionAsPython(a->getOpacityKnob(), expr) );
    const KnobDoublePtr panelOpacity = panelKnob(roto, "opacity");
    ASSERT_TRUE(panelOpacity);
    context->select(a, RotoItem::eSelectionReasonOther);
    EXPECT_EQ( expr, panelOpacity->getExpression(0) );
    std::string error;
    EXPECT_TRUE( panelOpacity->isExpressionValid(0, &error) ) << error;
    EXPECT_TRUE( panelOpacity->areExpressionsShownOnly() );
    EXPECT_DOUBLE_EQ( 0.25, a->getOpacity(kTime) );
    EXPECT_DOUBLE_EQ( 0.25, panelOpacity->getValueAtTime(kTime) ) << "the node's value is the shape's";
    context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_EQ( expr, a->getOpacityKnob()->getExpression(0) );
}

// #3156: a project saved with two shapes selected, A with an expression and B with its own value and none, loads as
// saved: the node's parameter, which showed A's expression, doesn't give it to B. A Natron 2.5 project whose node's
// parameter had an expression (2.5 saved it, and none on the shapes) renders as in Natron 2.5, where the selected
// shapes followed the node's parameter: each of them gets the expression (Natron 2.5.0 renders a selected shape with
// the Translate expression "frame * 10" at 200 on frame 20). Without a selected shape, no shape gets it, as in 2.5,
// and the error log says that it is not kept.
TEST_F(RotoRenderTest, ProjectWithSelectedShapesLoadsTheirOwnExpressions)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // not in _nodes: loading the project below destroys it
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE( bool(roto) );
    roto->setScriptName("Roto1");
    RotoContextPtr context = roto->getRotoContext();
    BezierPtr a = makePolygon(context, kSquare, 0.);
    BezierPtr b = makePolygon(context, kSquare, 0.);
    ASSERT_TRUE(a && b);
    a->setScriptName("Bezier1");
    b->setScriptName("Bezier2");
    context->clearSelection(RotoItem::eSelectionReasonOther);
    const std::string expr = "0.25 + 0 * 7";
    ASSERT_NO_THROW( setExpressionAsPython(a->getOpacityKnob(), expr) );
    b->getOpacityKnob()->setValue(0.7);
    context->select(a, RotoItem::eSelectionReasonOther);
    context->select(b, RotoItem::eSelectionReasonOther);
    ASSERT_EQ( expr, roto->getKnobByName("opacity")->getExpression(0) ) << "the node shows A's expression";
    a.reset();
    b.reset();
    context.reset();
    roto.reset();
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("selected.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile file( dir + QString::fromUtf8("selected.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    EXPECT_EQ( 1, text.count( QByteArray(expr.c_str()) ) ) << "A's expression, not the copy that the node shows";

    const auto loaded = [&](const char* name, BezierPtr * loadedA, BezierPtr * loadedB) {
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        const NodePtr r = project->getNodeByName("Roto1");
        ASSERT_TRUE( r && r->getRotoContext() );
        *loadedA = std::dynamic_pointer_cast<Bezier>( r->getRotoContext()->getItemByName("Bezier1") );
        *loadedB = std::dynamic_pointer_cast<Bezier>( r->getRotoContext()->getItemByName("Bezier2") );
        ASSERT_TRUE(*loadedA && *loadedB);
        EXPECT_EQ( 2, (int)r->getRotoContext()->getSelectedCurves().size() ) << name << ": the selection is loaded";
    };
    BezierPtr la, lb;
    loaded("selected.ntp", &la, &lb);
    ASSERT_TRUE(la && lb);
    EXPECT_EQ( expr, la->getOpacityKnob()->getExpression(0) );
    EXPECT_DOUBLE_EQ( 0.25, la->getOpacity(kTime) );
    EXPECT_EQ( "", lb->getOpacityKnob()->getExpression(0) ) << "B";
    EXPECT_DOUBLE_EQ( 0.7, lb->getOpacity(kTime) ) << "B";
    EXPECT_EQ( expr, project->getNodeByName("Roto1")->getKnobByName("opacity")->getExpression(0) ) << "the node shows A's";
    la.reset();
    lb.reset();

    // Natron 2.5, with an expression on the node's Translate (2.5 saved those of its persistent parameters)
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&text) );
    const int nodeTranslate = text.indexOf("<Name>translate</Name>");
    ASSERT_LT( 0, nodeTranslate );
    ASSERT_LT( nodeTranslate, text.indexOf("<RotoContext") ) << "the node's Translate comes first";
    const QByteArray emptyExpression("<Expression></Expression>");
    const int exprAt = text.indexOf(emptyExpression, nodeTranslate);
    ASSERT_LT(0, exprAt);
    text.replace( exprAt, emptyExpression.size(), QByteArray("<Expression>frame * 10</Expression>") );
    const auto write = [&](const char* name, const QByteArray & contents) {
        QFile f( dir + QString::fromUtf8(name) );
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        ASSERT_EQ( contents.size(), f.write(contents) );
    };
    write("selected-2.5.ntp", text);
    loaded("selected-2.5.ntp", &la, &lb);
    ASSERT_TRUE(la && lb);
    for (const BezierPtr& shape : { la, lb }) {
        const KnobIPtr translate = itemKnob(*shape, "translate");
        ASSERT_TRUE(translate);
        EXPECT_EQ( "frame * 10", translate->getExpression(0) ) << shape->getScriptName() << ", a Natron 2.5 project";
        EXPECT_DOUBLE_EQ( 200., std::dynamic_pointer_cast<KnobDouble>(translate)->getValueAtTime(20., 0) ) << shape->getScriptName();
        EXPECT_DOUBLE_EQ( 0., std::dynamic_pointer_cast<KnobDouble>(translate)->getValueAtTime(20., 1) ) << shape->getScriptName();
    }
    EXPECT_EQ( "", la->getOpacityKnob()->getExpression(0) ) << "a Natron 2.5 project";
    la.reset();
    lb.reset();

    // the same project without a selected shape (the names of the selection are those of no shape)
    QByteArray unselected = text;
    unselected.replace( QByteArray("<item>Bezier1</item>"), QByteArray("<item>NoSuchShape1</item>") );
    unselected.replace( QByteArray("<item>Bezier2</item>"), QByteArray("<item>NoSuchShape2</item>") );
    write("unselected-2.5.ntp", unselected);
    const std::string warning = "The expression frame * 10 of the parameter translate, which no shape follows";
    const int warningsBefore = NatronTest::errorLogCount(warning);
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("unselected-2.5.ntp") ) );
    const NodePtr r = project->getNodeByName("Roto1");
    ASSERT_TRUE( r && r->getRotoContext() );
    EXPECT_TRUE( r->getRotoContext()->getSelectedCurves().empty() );
    for (const char * name : { "Bezier1", "Bezier2" }) {
        const RotoItemPtr shape = r->getRotoContext()->getItemByName(name);
        const RotoDrawableItem* drawable = dynamic_cast<const RotoDrawableItem*>( shape.get() );
        ASSERT_TRUE(drawable) << name;
        const KnobIPtr translate = itemKnob(*drawable, "translate");
        ASSERT_TRUE(translate);
        EXPECT_EQ( "", translate->getExpression(0) ) << name;
        EXPECT_DOUBLE_EQ( 0., std::dynamic_pointer_cast<KnobDouble>(translate)->getValueAtTime(20., 0) ) << name;
    }
    EXPECT_EQ( warningsBefore + 1, NatronTest::errorLogCount(warning) ) << "the error log says that it is not kept";

    // A Natron 2.5 project whose saved selection is a layer alone, as a script leaves it (a 2.6 project loads it alone):
    // its load selects the layer's shapes, those of its layer too, as 2.5's did, and not the layer nor its stroke, which
    // keeps its own value; the shapes get the node's expression
    project->resetProject();
    {
        // not in _nodes: loading the project below destroys it
        const NodePtr paint = NatronTest::createNode(PLUGINID_NATRON_ROTOPAINT);
        ASSERT_TRUE(paint);
        paint->setScriptName("Paint1");
        const RotoContextPtr paintContext = paint->getRotoContext();
        const RotoLayerPtr layer = paintContext->addLayer();
        const RotoLayerPtr inner = paintContext->addLayer();
        ASSERT_TRUE(layer && inner);
        ASSERT_TRUE( layer->setScriptName("Outer") );
        ASSERT_TRUE( inner->setScriptName("Inner") );
        ASSERT_EQ( layer, inner->getParentLayer() ) << "a layer made in the selected layer";
        for (const std::pair<const char *, RotoLayerPtr>& shape : { std::make_pair("E", layer), std::make_pair("F", inner) }) {
            const BezierPtr b = makePolygon(paintContext, kSquare, 0.);
            ASSERT_TRUE(b);
            b->setScriptName(shape.first);
            paintContext->removeItem(b, RotoItem::eSelectionReasonOther);
            paintContext->addItem(shape.second, 0, b, RotoItem::eSelectionReasonOther);
        }
        const RotoStrokeItemPtr stroke = paintContext->makeStroke(eRotoStrokeTypeSolid, "Brush", false);
        ASSERT_TRUE(stroke);
        stroke->setScriptName("Brush1");
        for (int i = 0; i <= 10; ++i) {
            Point p;
            p.x = 100. + 30. * i;
            p.y = 250.;
            ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
        }
        stroke->setStrokeFinished();
        paintContext->removeItem(stroke, RotoItem::eSelectionReasonOther);
        paintContext->addItem(layer, 0, stroke, RotoItem::eSelectionReasonOther);
        std::dynamic_pointer_cast<KnobDouble>( itemKnob(*stroke, "translate") )->setValue(5., ViewSpec::all(), 0);
        for (const char * name : { "E", "F", "Brush1", "Inner" }) {
            ASSERT_TRUE( paintContext->getItemByName(name) ) << name;
        }
        ASSERT_EQ( inner, paintContext->getItemByName("F")->getParentLayer() );
        ASSERT_EQ( layer, paintContext->getItemByName("Brush1")->getParentLayer() );
        // the layer alone and E, so that the node's parameters are saved (they follow E); E is then taken out of the
        // saved selection
        paintContext->clearSelection(RotoItem::eSelectionReasonOther);
        paintContext->selectAlone(layer, RotoItem::eSelectionReasonOther);
        paintContext->selectAlone(paintContext->getItemByName("E"), RotoItem::eSelectionReasonOther);
        ASSERT_EQ( 2u, paintContext->getSelectedItems().size() );
    }
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("layer.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile layerFile( dir + QString::fromUtf8("layer.ntp") );
    ASSERT_TRUE( layerFile.open(QIODevice::ReadOnly) );
    QByteArray layerText = layerFile.readAll();
    layerFile.close();
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&layerText) );
    {
        const int node = layerText.indexOf("<Plugin_script_name>Paint1</Plugin_script_name>");
        ASSERT_LT(0, node);
        const int paintTranslate = layerText.indexOf("<Name>translate</Name>", node);
        ASSERT_LT(node, paintTranslate);
        ASSERT_LT( paintTranslate, layerText.indexOf("<RotoContext", node) ) << "the node's Translate comes first";
        const int exprAt = layerText.indexOf(emptyExpression, paintTranslate);
        ASSERT_LT(0, exprAt);
        layerText.replace( exprAt, emptyExpression.size(), QByteArray("<Expression>frame * 10</Expression>") );
        // the saved selection: the layer alone
        const int selection = layerText.indexOf("<Selection", node);
        const int selectionEnd = layerText.indexOf("</Selection>", selection);
        ASSERT_LT(0, selection);
        ASSERT_LT(selection, selectionEnd);
        QByteArray block = layerText.mid(selection, selectionEnd - selection);
        ASSERT_EQ( 1, block.count("<count>2</count>") ) << block.constData();
        ASSERT_EQ( 1, block.count("<item>Outer</item>") ) << block.constData();
        ASSERT_EQ( 1, block.count("<item>E</item>") ) << block.constData();
        block.replace( QByteArray("<count>2</count>"), QByteArray("<count>1</count>") );
        block.replace( QByteArray("<item>E</item>"), QByteArray() );
        layerText.replace(selection, selectionEnd - selection, block);
    }
    write("layer-2.5.ntp", layerText);
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("layer-2.5.ntp") ) );
    {
        const NodePtr paint = project->getNodeByName("Paint1");
        ASSERT_TRUE( paint && paint->getRotoContext() );
        const RotoContextPtr paintContext = paint->getRotoContext();
        std::vector<std::string> selected;
        for (const RotoItemPtr& item : paintContext->getSelectedItems()) {
            selected.push_back( item->getScriptName() );
        }
        std::sort( selected.begin(), selected.end() );
        EXPECT_EQ( std::vector<std::string>({ "E", "F" }), selected ) << "the shapes of the layer, not the layer nor its stroke";
        for (const char * name : { "E", "F" }) {
            const RotoDrawableItem* shape = dynamic_cast<const RotoDrawableItem*>( paintContext->getItemByName(name).get() );
            ASSERT_TRUE(shape) << name;
            const KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( itemKnob(*shape, "translate") );
            ASSERT_TRUE(translate);
            EXPECT_EQ( "frame * 10", translate->getExpression(0) ) << name << ", a shape of the selected layer";
            EXPECT_DOUBLE_EQ( 200., translate->getValueAtTime(20., 0) ) << name;
        }
        const RotoDrawableItem* stroke = dynamic_cast<const RotoDrawableItem*>( paintContext->getItemByName("Brush1").get() );
        ASSERT_TRUE(stroke);
        const KnobDoublePtr strokeTranslate = std::dynamic_pointer_cast<KnobDouble>( itemKnob(*stroke, "translate") );
        ASSERT_TRUE(strokeTranslate);
        EXPECT_EQ( "", strokeTranslate->getExpression(0) ) << "the stroke of the selected layer";
        EXPECT_DOUBLE_EQ( 5., strokeTranslate->getValueAtTime(20., 0) ) << "the stroke keeps its own value";
    }
    project->resetProject();
}

// #3156: the items that get the expression of a node's parameter from a Natron 2.5 project are those that the load of
// Natron 2.5 selected, so that they followed the node's parameter: the Beziers of a selected layer, also those whose
// own values differ (which 2.6 doesn't link to the node's parameter when it selects them), and not a selected stroke,
// which 2.5 didn't select again, and which kept its own values. Natron 2.5.0 renders a selected layer's two
// rectangles, one with Translate 10 and one with 50, both moved by 200 at frame 20, with the node's Translate
// expression "frame * 10". The error log says that the stroke's node's expression is not kept.
TEST_F(RotoRenderTest, Natron25ProjectGivesTheNodesExpressionToTheItemsThatNatron25Selected)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        // not in _nodes: loading the project below destroys them
        const NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        const NodePtr paint = NatronTest::createNode(PLUGINID_NATRON_ROTOPAINT);
        ASSERT_TRUE(roto && paint);
        roto->setScriptName("Roto1");
        paint->setScriptName("Paint1");
        const RotoContextPtr context = roto->getRotoContext();
        const RotoLayerPtr layer = context->addLayer();
        ASSERT_TRUE(layer);
        layer->setScriptName("Layer1");
        for (const std::pair<const char *, double>& shape : { std::make_pair("C", 10.), std::make_pair("D", 50.) }) {
            const BezierPtr b = makePolygon(context, kSquare, 0.);
            ASSERT_TRUE(b);
            b->setScriptName(shape.first);
            context->removeItem(b, RotoItem::eSelectionReasonOther);
            context->addItem(layer, 0, b, RotoItem::eSelectionReasonOther);
            std::dynamic_pointer_cast<KnobDouble>( itemKnob(*b, "translate") )->setValue(shape.second, ViewSpec::all(), 0);
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);
        context->select(layer, RotoItem::eSelectionReasonOther);
        const RotoContextPtr paintContext = paint->getRotoContext();
        const RotoStrokeItemPtr stroke = paintContext->makeStroke(eRotoStrokeTypeSolid, "Brush", false);
        ASSERT_TRUE(stroke);
        stroke->setScriptName("Brush1");
        for (int i = 0; i <= 10; ++i) {
            Point p;
            p.x = 100. + 30. * i;
            p.y = 250.;
            ASSERT_TRUE( stroke->appendPoint( i == 0, RotoPoint(p, 1., 0.01 * i) ) );
        }
        stroke->setStrokeFinished();
        paintContext->clearSelection(RotoItem::eSelectionReasonOther);
        paintContext->select(stroke, RotoItem::eSelectionReasonOther);
    }
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("selected.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile file( dir + QString::fromUtf8("selected.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QByteArray text = file.readAll();
    file.close();
    // as Natron 2.5 saved it, with an expression on the Translate of both nodes (2.5 saved it, and none on the items)
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&text) );
    for (const char * name : { "Roto1", "Paint1" }) {
        const int node = text.indexOf( QByteArray("<Plugin_script_name>") + name + "</Plugin_script_name>" );
        ASSERT_LT(0, node) << name;
        const int nodeTranslate = text.indexOf("<Name>translate</Name>", node);
        ASSERT_LT(node, nodeTranslate) << name;
        ASSERT_LT( nodeTranslate, text.indexOf("<RotoContext", node) ) << name << ": the node's Translate comes first";
        const QByteArray emptyExpression("<Expression></Expression>");
        const int exprAt = text.indexOf(emptyExpression, nodeTranslate);
        ASSERT_LT(0, exprAt) << name;
        text.replace( exprAt, emptyExpression.size(), QByteArray("<Expression>frame * 10</Expression>") );
    }
    {
        QFile f( dir + QString::fromUtf8("selected-2.5.ntp") );
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        ASSERT_EQ( text.size(), f.write(text) );
    }
    const std::string warning = "The expression frame * 10 of the parameter translate, which no shape follows";
    const int warningsBefore = NatronTest::errorLogCount(warning);
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("selected-2.5.ntp") ) );
    const NodePtr roto = project->getNodeByName("Roto1");
    const NodePtr paint = project->getNodeByName("Paint1");
    ASSERT_TRUE( roto && roto->getRotoContext() && paint && paint->getRotoContext() );
    for (const char * name : { "C", "D" }) {
        const RotoDrawableItem* shape = dynamic_cast<const RotoDrawableItem*>( roto->getRotoContext()->getItemByName(name).get() );
        ASSERT_TRUE(shape) << name;
        const KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( itemKnob(*shape, "translate") );
        ASSERT_TRUE(translate);
        EXPECT_EQ( "frame * 10", translate->getExpression(0) ) << name << ", a Bezier of the selected layer";
        EXPECT_DOUBLE_EQ( 200., translate->getValueAtTime(20., 0) ) << name;
    }
    const RotoDrawableItem* stroke = dynamic_cast<const RotoDrawableItem*>( paint->getRotoContext()->getItemByName("Brush1").get() );
    ASSERT_TRUE(stroke);
    const KnobDoublePtr strokeTranslate = std::dynamic_pointer_cast<KnobDouble>( itemKnob(*stroke, "translate") );
    ASSERT_TRUE(strokeTranslate);
    EXPECT_EQ( "", strokeTranslate->getExpression(0) ) << "a selected stroke";
    EXPECT_DOUBLE_EQ( 0., strokeTranslate->getValueAtTime(20., 0) ) << "a selected stroke";
    EXPECT_EQ( warningsBefore + 1, NatronTest::errorLogCount(warning) ) << "the error log says that the stroke's isn't kept";
    project->resetProject();
}

namespace {
// The square from (200, 200) to (300, 300), without feather, moving right by 40 px a frame: keys of its Translate from
// frame -1 to 3, on one line, so that between frames 0 and 2 it moves at a constant speed. Not selected, so that its
// parameters keep their own values (RotoContext::selectInternal()).
BezierPtr
makeMovingSquare(const RotoContextPtr& context)
{
    BezierPtr shape = makePolygon(context, { {200., 300.}, {300., 300.}, {300., 200.}, {200., 200.} }, 0.);

    if (!shape) {
        return shape;
    }
    context->clearSelection(RotoItem::eSelectionReasonOther);
    setFallOffCurve(shape, eRotoFeatherFallOffCurveLinear);
    KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( shape->getKnobByName("translate") );
    EXPECT_TRUE( bool(translate) );
    if (translate) {
        for (int t = -1; t <= 3; ++t) {
            translate->setValueAtTime(t, 40. * (t - kTime), ViewSpec::all(), 0);
        }
    }

    return shape;
}

// Turns the motion blur of shape on, with the given Samples, Shutter and Shutter Offset
void
setMotionBlur(const BezierPtr& shape,
              double samples,
              double shutter,
              RotoMotionBlurShutterOffsetEnum offset,
              double customOffset = 0.)
{
    shape->getMotionBlurOnKnob()->setValue(true);
    shape->getMotionBlurSamplesKnob()->setValue(samples);
    shape->getMotionBlurShutterKnob()->setValue(shutter);
    shape->getMotionBlurShutterOffsetKnob()->setValue( (int)offset );
    shape->getMotionBlurCustomShutterOffsetKnob()->setValue(customOffset);
}
} // anonymous namespace

// #2400: a shape is not motion blurred unless its Motion Blur is on, off by default and in the shapes of a Natron 2.5
// project. The parameters, the names that Python's getParam() reads, have the defaults of the reference host's
// shapes: Samples 1, Shutter 0.5 frame, Shutter Offset Centered (measured black-box: a new shape, made by Python or read
// from a script that doesn't set it, has the centred shutter, although the panel shows Start while no shape is
// selected).
TEST_F(RotoRenderTest, MotionBlurIsOffByDefault)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeMovingSquare( roto->getRotoContext() );
    ASSERT_TRUE( bool(shape) );
    std::vector<std::string> names;
    names.push_back("motionBlurOn");
    names.push_back("motionBlur");
    names.push_back("motionBlurShutter");
    names.push_back("motionBlurShutterOffset");
    names.push_back("motionBlurCustomShutterOffset");
    for (const std::string& name : names) {
        EXPECT_TRUE( bool( shape->getKnobByName(name) ) ) << name;
        EXPECT_TRUE( bool( roto->getKnobByName(name) ) ) << name << " on the node's panel";
    }
    EXPECT_FALSE( shape->getMotionBlurOnKnob()->getValue() );
    EXPECT_EQ( 1., shape->getMotionBlurSamplesKnob()->getValue() );
    EXPECT_EQ( 0.5, shape->getMotionBlurShutterKnob()->getValue() );
    EXPECT_EQ( 100., shape->getMotionBlurSamplesKnob()->getMaximum() );
    EXPECT_EQ( (int)eRotoMotionBlurShutterOffsetCentered, shape->getMotionBlurShutterOffsetKnob()->getValue() );
    {
        // the node panel's copy, which edits the selected shapes
        KnobChoicePtr panelOffset = std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("motionBlurShutterOffset") );
        ASSERT_TRUE( bool(panelOffset) );
        EXPECT_EQ( (int)eRotoMotionBlurShutterOffsetCentered, panelOffset->getDefaultValue(0) );
    }
    // the options of the OpenFX plug-ins' Shutter Offset (SupportExt's ofxsShutter), in its order
    const char* const offsetIds[] = { "centered", "start", "end", "custom" };
    ASSERT_EQ( 4, shape->getMotionBlurShutterOffsetKnob()->getNumEntries() );
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ( std::string(offsetIds[i]), shape->getMotionBlurShutterOffsetKnob()->getEntry(i).id ) << "i=" << i;
    }
    EXPECT_EQ( 0, (int)eRotoMotionBlurShutterOffsetCentered );
    EXPECT_EQ( 0., shape->getMotionBlurCustomShutterOffsetKnob()->getValue() );
    EXPECT_EQ( std::vector<double>(1, kTime), shape->getMotionBlurSampleTimes(kTime) );

    // the square at frame 1, sharp
    std::unique_ptr<Alpha> alpha( new Alpha( renderFrame(roto) ) );
    EXPECT_EQ( 1., alpha->at(200, 250) );
    EXPECT_EQ( 0., alpha->at(199, 250) );
    EXPECT_EQ( 1., alpha->at(299, 250) );
    EXPECT_EQ( 0., alpha->at(300, 250) );

    // the genuine Natron 2.5.0 save of Tests/data: no motion blur
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( copyFeatherProject(dir, QString::fromUtf8("feather-2.5.ntp"), 5) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("feather-2.5.ntp") ) );
    BezierPtr loaded = loadedShape(project);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_FALSE( loaded->getMotionBlurOnKnob()->getValue() );
    EXPECT_EQ( (int)eRotoMotionBlurShutterOffsetCentered, loaded->getMotionBlurShutterOffsetKnob()->getValue() );
    EXPECT_EQ( std::vector<double>(1, kTime), loaded->getMotionBlurSampleTimes(kTime) );
    project->resetProject();
}

// #2400: the times at which a motion-blurred shape is rendered, as the reference host renders them (black-box renders
// of a moving square): floor(20 x Samples) times, whatever the speed and the shutter, at the middles of as many
// equal parts of the shutter, which opens at the frame (Start), half a shutter before it (Centered), a shutter before
// it (End) or at the Custom Offset from it. A shutter of 0, or Samples below 0.05 (no render), renders the frame alone:
// the reference host renders a square with Samples 0 or 0.04 at the frame with Start and End, not a quarter frame
// later or earlier, and one with Samples 0.06 once, at the middle of the shutter.
TEST_F(RotoRenderTest, MotionBlurSampleTimes)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeMovingSquare( roto->getRotoContext() );
    ASSERT_TRUE( bool(shape) );
    const struct
    {
        double samples;
        double shutter;
        RotoMotionBlurShutterOffsetEnum offset;
        double customOffset;
        std::size_t count;
        double open; // when the shutter opens, from the frame
    } cases[] = {
        { 1., 0.5, eRotoMotionBlurShutterOffsetStart, 0., 20, 0. },
        { 1., 1., eRotoMotionBlurShutterOffsetCentered, 0., 20, -0.5 },
        { 0.5, 1., eRotoMotionBlurShutterOffsetEnd, 0., 10, -1. },
        { 0.25, 2., eRotoMotionBlurShutterOffsetCustom, -0.25, 5, -0.25 },
        { 0.1, 1., eRotoMotionBlurShutterOffsetStart, 0., 2, 0. },
        { 0.175, 1., eRotoMotionBlurShutterOffsetStart, 0., 3, 0. },
        { 0.15, 1., eRotoMotionBlurShutterOffsetStart, 0., 3, 0. },
        { 0.07, 1., eRotoMotionBlurShutterOffsetStart, 0., 1, 0. },
        { 0.06, 0.5, eRotoMotionBlurShutterOffsetStart, 0., 1, 0. },
        { 1.5, 0.5, eRotoMotionBlurShutterOffsetStart, 0., 30, 0. },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE( "samples " + std::to_string(c.samples) + ", shutter " + std::to_string(c.shutter) + ", offset " +
                      std::to_string( (int)c.offset ) );
        setMotionBlur(shape, c.samples, c.shutter, c.offset, c.customOffset);
        const std::vector<double> times = shape->getMotionBlurSampleTimes(kTime);
        ASSERT_EQ( c.count, times.size() );
        for (std::size_t i = 0; i < times.size(); ++i) {
            EXPECT_NEAR(kTime + c.open + (i + 0.5) * c.shutter / c.count, times[i], 1e-12) << "i=" << i;
        }
    }
    setMotionBlur(shape, 1., 0., eRotoMotionBlurShutterOffsetCentered);
    EXPECT_EQ( std::vector<double>(1, kTime), shape->getMotionBlurSampleTimes(kTime) );
    for (double samples : { 0., 0.04 }) {
        for ( RotoMotionBlurShutterOffsetEnum offset : { eRotoMotionBlurShutterOffsetStart, eRotoMotionBlurShutterOffsetEnd } ) {
            setMotionBlur(shape, samples, 0.5, offset);
            EXPECT_EQ( std::vector<double>(1, kTime), shape->getMotionBlurSampleTimes(kTime) ) << "samples " << samples
                                                                                               << ", offset " << (int)offset;
        }
    }
}

// #2400: a motion-blurred shape is the average of the shape rendered at each time, not their union, and its RoD covers
// the shutter. The square moves by 40 px a frame; with a centred shutter of 1 frame and 20 times, it is rendered moved
// by -19, -17, ..., 19 px, whole pixels, so that each render has an alpha of 0 or 1: the alpha of a pixel is the number
// of renders that cover it, divided by 20. The mask rendered before the motion blur is turned on, at the same frame, is
// not reused.
TEST_F(RotoRenderTest, MotionBlurAveragesTheRenders)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeMovingSquare( roto->getRotoContext() );
    ASSERT_TRUE( bool(shape) );
    const RectD sharp = regionOfDefinition(roto);
    EXPECT_GT(sharp.x1, 190.);
    EXPECT_LT(sharp.x2, 310.);
    {
        // rendered first without motion blur, at the same frame: turning it on renders the mask again
        Alpha before( renderFrame(roto) );
        EXPECT_EQ( 1., before.at(200, 250) );
        EXPECT_EQ( 0., before.at(199, 250) );
    }

    setMotionBlur(shape, 1., 1., eRotoMotionBlurShutterOffsetCentered);
    const RectD blurred = regionOfDefinition(roto);
    EXPECT_LE(blurred.x1, 181.);
    EXPECT_GT(blurred.x1, 170.);
    EXPECT_GE(blurred.x2, 319.);
    EXPECT_LT(blurred.x2, 330.);
    EXPECT_EQ(sharp.y1, blurred.y1);
    EXPECT_EQ(sharp.y2, blurred.y2);

    Alpha alpha( renderFrame(roto) );
    for (int x = 170; x < 330; ++x) {
        int covering = 0;
        for (int i = 0; i < 20; ++i) {
            const int d = 2 * i - 19; // the shift of render i
            covering += ( (200 + d <= x) && (x + 1 <= 300 + d) ) ? 1 : 0;
        }
        EXPECT_NEAR(covering / 20., alpha.at(x, 250), 1e-6) << "x=" << x;
    }
    EXPECT_NEAR(0.5, alpha.at(200, 250), 1e-6); // half of the renders, not all of them (a union would give 1)
    // a pixel that every render covers is exactly opaque (the 20 alphas of 1 are summed, then divided once: added as
    // 20 x 0.05 in float, they were 1.0000001), and exactly transparent if the shape is inverted
    EXPECT_EQ( 1., alpha.at(250, 250) );
    shape->getInvertedKnob()->setValue(true);
    EXPECT_EQ( 0., Alpha( renderFrame(roto) ).at(250, 250) );
}

// #2400: Reset Center centres the transform of a motion-blurred shape on the shape at the current frame, not on the
// box that its motion sweeps over the shutter (which the region of definition covers).
TEST_F(RotoRenderTest, ResetCenterOfAMotionBlurredShape)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeMovingSquare( roto->getRotoContext() );
    ASSERT_TRUE( bool(shape) );
    setMotionBlur(shape, 1., 1., eRotoMotionBlurShutterOffsetStart); // from frame 1 to 2: a box from x = 200 to 340
    const TimeLinePtr timeline = roto->getApp()->getTimeLine();
    const SequenceTime savedTime = timeline->currentFrame();
    timeline->seekFrame( (SequenceTime)kTime, false, NULL, eTimelineChangeReasonOtherSeek );
    EXPECT_GE(shape->getBoundingBox(kTime).x2, 339.);
    const RectD atFrame = shape->getBoundingBoxAtFrame(kTime);
    EXPECT_NEAR(200., atFrame.x1, 1e-6);
    EXPECT_NEAR(300., atFrame.x2, 1e-6);
    shape->resetTransformCenter();
    EXPECT_NEAR( 250., shape->getCenterKnob()->getValueAtTime(kTime, 0), 1e-6 ) << "x";
    EXPECT_NEAR( 250., shape->getCenterKnob()->getValueAtTime(kTime, 1), 1e-6 ) << "y";
    timeline->seekFrame(savedTime, false, NULL, eTimelineChangeReasonOtherSeek);
}

// #2400: the motion blur averages the renders at the sample times for every kind of shape: a closed shape with a
// feather (the Linear fall-off curve, and the Natron 2.5 one, painted by cairo) and an open shape drawn as a ribbon.
// Two times (Samples 0.1), with a Start shutter of 1 frame: 1.25 and 1.75.
TEST_F(RotoRenderTest, MotionBlurOfEachKindOfShape)
{
    const struct
    {
        const char* name;
        bool open;
        RotoFeatherFallOffCurveEnum curve;
    } kinds[] = {
        { "closed, Linear", false, eRotoFeatherFallOffCurveLinear },
        { "closed, Natron 2.5", false, eRotoFeatherFallOffCurveNatron25 },
        { "open ribbon", true, eRotoFeatherFallOffCurveLinear },
    };
    for (const auto& kind : kinds) {
        SCOPED_TRACE(kind.name);
        NodePtr roto = makeRoto();
        ASSERT_TRUE( bool(roto) );
        RotoContextPtr context = roto->getRotoContext();
        BezierPtr shape;
        if (kind.open) {
            shape = makeOpenShape(context, { {200., 250.}, {300., 280.} }, 10., false);
        } else {
            shape = makePolygon(context, { {200., 300.}, {300., 300.}, {300., 200.}, {200., 200.} }, 10.);
        }
        ASSERT_TRUE( bool(shape) );
        context->clearSelection(RotoItem::eSelectionReasonOther);
        setFallOffCurve(shape, kind.curve);
        KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( shape->getKnobByName("translate") );
        ASSERT_TRUE( bool(translate) );
        for (int t = -1; t <= 3; ++t) {
            translate->setValueAtTime(t, 15. * (t - kTime), ViewSpec::all(), 0);
            translate->setValueAtTime(t, 6. * (t - kTime), ViewSpec::all(), 1);
        }

        setMotionBlur(shape, 0.1, 1., eRotoMotionBlurShutterOffsetStart);
        const RectD rod = regionOfDefinition(roto);
        ASSERT_FALSE( rod.isNull() );
        const RectI window = rod.toPixelEnclosing(0, 1.);
        Alpha blurred( renderFrame(roto, 0, window) );
        shape->getMotionBlurOnKnob()->setValue(false);
        Alpha first( renderFrame(roto, 0, window, kTime + 0.25) );
        Alpha second( renderFrame(roto, 0, window, kTime + 0.75) );
        double largest = 0.;
        double darkest = 1.;
        for (int y = window.y1; y < window.y2; ++y) {
            for (int x = window.x1; x < window.x2; ++x) {
                const double expected = ( first.at(x, y) + second.at(x, y) ) / 2.;
                largest = std::max( largest, std::abs( expected - blurred.at(x, y) ) );
                if ( (first.at(x, y) == 1.) || (second.at(x, y) == 1.) ) {
                    darkest = std::min( darkest, blurred.at(x, y) );
                }
            }
        }
        EXPECT_LE(largest, 1e-6);
        EXPECT_LT(darkest, 0.75) << "a pixel opaque at one time only is about half transparent";
    }
}

namespace {
// The Global motion-blur parameters of the node roto (#2400)
struct GlobalMotionBlurKnobs
{
    KnobChoicePtr mode;
    KnobDoublePtr samples;
    KnobDoublePtr shutter;
    KnobChoicePtr offset;
    KnobDoublePtr customOffset;

    explicit GlobalMotionBlurKnobs(const NodePtr& roto)
        : mode( std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("motionBlurMode") ) )
        , samples( std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName("globalMotionBlur") ) )
        , shutter( std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName("globalMotionBlurShutter") ) )
        , offset( std::dynamic_pointer_cast<KnobChoice>( roto->getKnobByName("globalMotionBlurShutterOffset") ) )
        , customOffset( std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName("globalMotionBlurCustomShutterOffset") ) )
    {
    }

    bool valid() const
    {
        return mode && samples && shutter && offset && customOffset;
    }

    // the Global mode, with the given Samples, Shutter and Shutter Offset
    void setGlobal(double samplesValue,
                   double shutterValue,
                   RotoMotionBlurShutterOffsetEnum offsetValue,
                   double customOffsetValue = 0.)
    {
        mode->setValue( static_cast<int>(eRotoMotionBlurModeGlobal) );
        samples->setValue(samplesValue);
        shutter->setValue(shutterValue);
        offset->setValue( static_cast<int>(offsetValue) );
        customOffset->setValue(customOffsetValue);
    }
};

// The shifts, in pixels, of a square moving by 40 px a frame at the given sample times of frame kTime
std::vector<int>
shiftsAt(const std::vector<double>& times)
{
    std::vector<int> shifts;
    for (double t : times) {
        shifts.push_back( static_cast<int>( std::lround( 40. * (t - kTime) ) ) );
    }

    return shifts;
}

// The alpha of pixel x of the 100 px square of makeMovingSquare(), at x 200 to 300 at kTime, rendered moved by each of
// shifts (whole pixels: each render is 0 or 1 there) and averaged
double
averageCoverage(const std::vector<int>& shifts,
                int x)
{
    int covering = 0;
    for (int d : shifts) {
        covering += ( (200 + d <= x) && (x + 1 <= 300 + d) ) ? 1 : 0;
    }

    return covering / static_cast<double>( shifts.size() );
}
} // anonymous namespace

// #2400: the Global mode of the motion blur, as in the reference host: the node's Mode (Per-Shape by default) and its
// Global parameters, enabled in the Global mode only, with the defaults of the reference host (Samples 1, Shutter 0.5,
// Shutter Offset Centered, as the shapes'). The sample times are those of a shape (floor(20 x Samples) at the
// middles of as many parts of the shutter), and the frame alone with Samples 0 or 0.04 or a shutter of 0, also with the
// Start and End offsets. The shapes' own sample times are ignored in the Global mode.
TEST_F(RotoRenderTest, GlobalMotionBlurParameters)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    RotoContextPtr context = roto->getRotoContext();
    BezierPtr shape = makeMovingSquare(context);
    ASSERT_TRUE( bool(shape) );
    GlobalMotionBlurKnobs knobs(roto);
    ASSERT_TRUE( knobs.valid() );
    EXPECT_EQ( static_cast<int>(eRotoMotionBlurModePerShape), knobs.mode->getValue() );
    ASSERT_EQ( 2, knobs.mode->getNumEntries() );
    EXPECT_EQ( std::string("shape"), knobs.mode->getEntry(0).id );
    EXPECT_EQ( std::string("global"), knobs.mode->getEntry(1).id );
    EXPECT_EQ( 1., knobs.samples->getValue() );
    EXPECT_EQ( 0.5, knobs.shutter->getValue() );
    EXPECT_EQ( static_cast<int>(eRotoMotionBlurShutterOffsetCentered), knobs.offset->getValue() );
    EXPECT_EQ( 0., knobs.customOffset->getValue() );
    EXPECT_EQ( eRotoMotionBlurModePerShape, context->getMotionBlurMode() );
    EXPECT_FALSE( knobs.samples->isEnabled(0) ) << "disabled in the Per-Shape mode";
    EXPECT_EQ( std::vector<double>(1, kTime), context->getGlobalMotionBlurSampleTimes(kTime) );

    setMotionBlur(shape, 1., 1., eRotoMotionBlurShutterOffsetStart);
    EXPECT_EQ( 20u, shape->getMotionBlurSampleTimes(kTime).size() );
    knobs.mode->setValue( static_cast<int>(eRotoMotionBlurModeGlobal) );
    EXPECT_EQ( eRotoMotionBlurModeGlobal, context->getMotionBlurMode() );
    EXPECT_TRUE( knobs.samples->isEnabled(0) );
    EXPECT_TRUE( knobs.shutter->isEnabled(0) );
    EXPECT_TRUE( knobs.offset->isEnabled(0) );
    EXPECT_TRUE( knobs.customOffset->isEnabled(0) );
    EXPECT_EQ( std::vector<double>(1, kTime), shape->getMotionBlurSampleTimes(kTime) ) << "the shape's own are ignored";

    const struct
    {
        double samples;
        double shutter;
        RotoMotionBlurShutterOffsetEnum offset;
        double customOffset;
        std::size_t count;
        double open; // when the shutter opens, from the frame
    } cases[] = {
        { 1., 0.5, eRotoMotionBlurShutterOffsetCentered, 0., 20, -0.25 },
        { 0.25, 1., eRotoMotionBlurShutterOffsetStart, 0., 5, 0. },
        { 0.25, 1., eRotoMotionBlurShutterOffsetEnd, 0., 5, -1. },
        { 0.25, 1., eRotoMotionBlurShutterOffsetCustom, -0.25, 5, -0.25 },
        { 0.175, 0.5, eRotoMotionBlurShutterOffsetCentered, 0., 3, -0.25 },
        { 0.5, 0.5, eRotoMotionBlurShutterOffsetCentered, 0., 10, -0.25 },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE( "samples " + std::to_string(c.samples) + ", shutter " + std::to_string(c.shutter) + ", offset " +
                      std::to_string( static_cast<int>(c.offset) ) );
        knobs.setGlobal(c.samples, c.shutter, c.offset, c.customOffset);
        const std::vector<double> times = context->getGlobalMotionBlurSampleTimes(kTime);
        ASSERT_EQ( c.count, times.size() );
        for (std::size_t i = 0; i < times.size(); ++i) {
            EXPECT_NEAR(kTime + c.open + (i + 0.5) * c.shutter / c.count, times[i], 1e-12) << "i=" << i;
        }
    }
    knobs.setGlobal(1., 0., eRotoMotionBlurShutterOffsetCentered);
    EXPECT_EQ( std::vector<double>(1, kTime), context->getGlobalMotionBlurSampleTimes(kTime) );
    for (double samples : { 0., 0.04 }) {
        for ( RotoMotionBlurShutterOffsetEnum offset : { eRotoMotionBlurShutterOffsetStart, eRotoMotionBlurShutterOffsetEnd } ) {
            knobs.setGlobal(samples, 0.5, offset);
            EXPECT_EQ( std::vector<double>(1, kTime), context->getGlobalMotionBlurSampleTimes(kTime) ) << "samples " << samples
                                                                                                       << ", offset " << static_cast<int>(offset);
        }
    }
    knobs.mode->setValue( static_cast<int>(eRotoMotionBlurModePerShape) );
    EXPECT_FALSE( knobs.samples->isEnabled(0) );
    EXPECT_EQ( 20u, shape->getMotionBlurSampleTimes(kTime).size() ) << "the shape's own again";
}

// #2400: in the Global mode, the output is the average of the tree rendered at the node's sample times, with every
// offset type, whatever the shapes' own motion blur (on here, with other settings, and ignored), and its RoD covers the
// shutter; the Per-Shape mode, with the shape's blur off, renders the square sharp again. The square moves by 40 px a
// frame: the shifts are whole pixels (5 or 20 renders over a shutter of 1 frame), so that each render is
// 0 or 1 at a pixel. Samples 0 renders the frame alone, sharp, also with Start and End.
TEST_F(RotoRenderTest, GlobalMotionBlurAveragesTheTree)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    RotoContextPtr context = roto->getRotoContext();
    BezierPtr shape = makeMovingSquare(context);
    ASSERT_TRUE( bool(shape) );
    GlobalMotionBlurKnobs knobs(roto);
    ASSERT_TRUE( knobs.valid() );
    setMotionBlur(shape, 2., 2., eRotoMotionBlurShutterOffsetStart); // ignored in the Global mode

    const struct
    {
        double samples;
        double shutter;
        RotoMotionBlurShutterOffsetEnum offset;
        double customOffset;
    } cases[] = {
        { 1., 1., eRotoMotionBlurShutterOffsetCentered, 0. },
        { 0.25, 1., eRotoMotionBlurShutterOffsetStart, 0. },
        { 0.25, 1., eRotoMotionBlurShutterOffsetEnd, 0. },
        { 0.25, 1., eRotoMotionBlurShutterOffsetCustom, -0.25 },
        { 0.25, 1., eRotoMotionBlurShutterOffsetCentered, 0. },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE( "samples " + std::to_string(c.samples) + ", shutter " + std::to_string(c.shutter) + ", offset " +
                      std::to_string( static_cast<int>(c.offset) ) );
        knobs.setGlobal(c.samples, c.shutter, c.offset, c.customOffset);
        const std::vector<int> shifts = shiftsAt( context->getGlobalMotionBlurSampleTimes(kTime) );
        const int lowest = *std::min_element( shifts.begin(), shifts.end() );
        const int highest = *std::max_element( shifts.begin(), shifts.end() );
        const RectD rod = regionOfDefinition(roto);
        EXPECT_LE(rod.x1, 200. + lowest);
        EXPECT_GE(rod.x2, 300. + highest);
        Alpha alpha( renderFrame(roto, 0, RectI(150, 240, 350, 260)) );
        for (int x = 150; x < 350; ++x) {
            EXPECT_NEAR(averageCoverage(shifts, x), alpha.at(x, 250), 1e-6) << "x=" << x;
        }
    }
    for ( RotoMotionBlurShutterOffsetEnum offset : { eRotoMotionBlurShutterOffsetStart, eRotoMotionBlurShutterOffsetEnd } ) {
        SCOPED_TRACE("Samples 0, offset " + std::to_string( static_cast<int>(offset) ));
        knobs.setGlobal(0., 0.5, offset);
        Alpha alpha( renderFrame(roto, 0, RectI(150, 240, 350, 260)) );
        EXPECT_EQ( 0., alpha.at(199, 250) );
        EXPECT_EQ( 1., alpha.at(200, 250) );
        EXPECT_EQ( 1., alpha.at(299, 250) );
        EXPECT_EQ( 0., alpha.at(300, 250) );
    }
    knobs.setGlobal(1., 0.5, eRotoMotionBlurShutterOffsetCentered);
    knobs.mode->setValue( static_cast<int>(eRotoMotionBlurModePerShape) );
    shape->getMotionBlurOnKnob()->setValue(false);
    Alpha sharp( renderFrame(roto, 0, RectI(150, 240, 350, 260)) );
    EXPECT_EQ( 0., sharp.at(199, 250) );
    EXPECT_EQ( 1., sharp.at(200, 250) );
}

// #2400: the Global mode blurs the composite of the shapes, not each shape: two identical squares moving together,
// merged with over, give at each time an alpha of 0 or 1, so their average is that of one square; blurred each on its
// own (Per-Shape), the two half-transparent blurs over each other give 1 - (1 - a)^2.
TEST_F(RotoRenderTest, GlobalMotionBlurBlursOverlappingShapesTogether)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    RotoContextPtr context = roto->getRotoContext();
    BezierPtr first = makeMovingSquare(context);
    BezierPtr second = makeMovingSquare(context);
    ASSERT_TRUE(first && second);
    GlobalMotionBlurKnobs knobs(roto);
    ASSERT_TRUE( knobs.valid() );
    knobs.setGlobal(0.25, 1., eRotoMotionBlurShutterOffsetCentered);
    const std::vector<int> shifts = shiftsAt( context->getGlobalMotionBlurSampleTimes(kTime) );
    Alpha global( renderFrame(roto, 0, RectI(150, 240, 350, 260)) );
    knobs.mode->setValue( static_cast<int>(eRotoMotionBlurModePerShape) );
    setMotionBlur(first, 0.25, 1., eRotoMotionBlurShutterOffsetCentered);
    setMotionBlur(second, 0.25, 1., eRotoMotionBlurShutterOffsetCentered);
    Alpha perShape( renderFrame(roto, 0, RectI(150, 240, 350, 260)) );
    for (int x = 150; x < 350; ++x) {
        const double a = averageCoverage(shifts, x);
        EXPECT_NEAR(a, global.at(x, 250), 1e-6) << "x=" << x;
        EXPECT_NEAR(1. - (1. - a) * (1. - a), perShape.at(x, 250), 1e-6) << "x=" << x;
    }
    // 1 of the 5 renders (shifts -16, -8, 0, 8, 16) covers x = 190: 0.2, where the shapes blurred each on its own give
    // 1 - 0.8^2 = 0.36
    EXPECT_NEAR(0.2, global.at(190, 250), 1e-6);
    EXPECT_NEAR(0.36, perShape.at(190, 250), 1e-6);
}

namespace {
// Keeps the images of the nodes of roto's tree in the cache, as when its settings panel is open in the GUI, or with
// the Aggressive Caching preference (Node::shouldCacheOutput(): a node with one output whose image varies with the
// frame isn't cached otherwise). The renders of two frames whose shutters share sample times could then reuse each
// other's images, but for the frame in their hash (RotoPaint::render()). The number of nodes set.
int
forceCachingOfTheTree(const NodePtr& roto)
{
    NodesList nodes;
    roto->getRotoContext()->getRotoPaintTreeNodes(&nodes);
    int count = 0;
    for (const NodePtr& node : nodes) {
        if ( KnobBoolPtr force = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("forceCaching") ) ) {
            force->setValue(true);
            ++count;
        }
    }

    return count;
}
} // anonymous namespace

// #2400: the Global mode doesn't blur the background (the Bg input): it is held at the frame, as in the reference
// host, by the RenderTimeHold node of the tree, which gets the render args of the frame like the other nodes of the
// tree (without them it would hold nothing, and the Bg would be blurred). The Bg is a square moving by 40 px a frame
// (another Roto node, sharp), the node a static square far from it; frames 1 and 2 are rendered one after the other,
// with shutters that overlap (2 frames, Centered: frame 1 asks the tree from 0.05 to 1.95, frame 2 from 1.05 to 2.95),
// and each has its Bg at its own frame. With the shapes' operator over, they share a Merge; with max, a blending mode,
// the shape has its own nodes.
TEST_F(RotoRenderTest, GlobalMotionBlurHoldsTheBackground)
{
    for ( MergingFunctionEnum op : { eMergeOver, eMergeMax } ) {
        SCOPED_TRACE( std::string("operator ") + ( (op == eMergeOver) ? "over" : "max" ) );
        NodePtr bg = makeRoto();
        NodePtr roto = makeRoto();
        ASSERT_TRUE(bg && roto);
        ASSERT_TRUE( bool( makeMovingSquare( bg->getRotoContext() ) ) );
        RotoContextPtr context = roto->getRotoContext();
        BezierPtr still = makePolygon(context, { {500., 300.}, {600., 300.}, {600., 200.}, {500., 200.} }, 0.);
        // a second shape, outside the rows checked: with max, the merge of the first one reads the Bg and isn't the
        // bottom node of the tree, whose cached image the render bypasses (renderFrame())
        BezierPtr other = makePolygon(context, { {700., 300.}, {750., 300.}, {750., 200.}, {700., 200.} }, 0.);
        ASSERT_TRUE(still && other);
        context->clearSelection(RotoItem::eSelectionReasonOther);
        for (const BezierPtr& shape : { still, other }) {
            shape->getOperatorKnob()->setValue( static_cast<int>(op), ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
        }
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        EXPECT_EQ( op == eMergeOver, context->isRotoPaintTreeConcatenatable() );
        GlobalMotionBlurKnobs knobs(roto);
        ASSERT_TRUE( knobs.valid() );
        EXPECT_FALSE( bool( context->getBackgroundHoldNode() ) ) << "made by the Global mode only";
        knobs.setGlobal(1., 2., eRotoMotionBlurShutterOffsetCentered);
        ASSERT_TRUE( bool( context->getBackgroundHoldNode() ) );
        EXPECT_EQ( context->getBackgroundHoldNode(), context->getTreeBackgroundNode() );
        // frames 1 and 2 share ten sample times (1.05 to 1.95, the same doubles): frame 2 reads frame 1's images of
        // the tree from the cache unless the frame is in their hash
        ASSERT_GT(forceCachingOfTheTree(roto), 0);
        for (int frame : { 1, 2 }) {
            SCOPED_TRACE("frame " + std::to_string(frame));
            const int x1 = 200 + 40 * (frame - static_cast<int>(kTime));
            Alpha alpha( renderFrame(roto, 0, RectI(150, 240, 650, 260), frame) );
            EXPECT_EQ( 0., alpha.at(x1 - 1, 250) );
            EXPECT_EQ( 1., alpha.at(x1, 250) ) << "the Bg at the frame, not blurred";
            EXPECT_EQ( 1., alpha.at(x1 + 99, 250) );
            EXPECT_EQ( 0., alpha.at(x1 + 100, 250) );
            EXPECT_EQ( 1., alpha.at(550, 250) ) << "the still square";
        }
        // the Per-Shape mode reads the Bg directly
        knobs.mode->setValue( static_cast<int>(eRotoMotionBlurModePerShape) );
        EXPECT_EQ( bg, context->getTreeBackgroundNode() );
        EXPECT_FALSE( bool( context->getBackgroundHoldNode()->getInput(0) ) );
    }
}

namespace {
// Gives the TimeOffset node timeOffset the offset given, in frames (an integer parameter before TimeOffset 2)
bool
setTimeOffset(const NodePtr& timeOffset,
              double offset)
{
    const KnobIPtr knob = timeOffset->getKnobByName("timeOffset");
    if ( KnobDoublePtr d = std::dynamic_pointer_cast<KnobDouble>(knob) ) {
        d->setValue(offset);

        return true;
    }
    if ( KnobIntPtr i = std::dynamic_pointer_cast<KnobInt>(knob) ) {
        i->setValue( static_cast<int>(offset) );

        return true;
    }

    return false;
}

// Whether the alpha of row 250 of image is the 100 px square of makeMovingSquare() at frame, sharp, and the still
// square at x 500 to 600
::testing::AssertionResult
isTheBgAtFrame(const Alpha& alpha,
               int frame)
{
    const int x1 = 200 + 40 * ( frame - static_cast<int>(kTime) );
    const struct
    {
        int x;
        double value;
    } expected[] = { { x1 - 1, 0. }, { x1, 1. }, { x1 + 99, 1. }, { x1 + 100, 0. }, { 550, 1. } };
    for (const auto& e : expected) {
        if ( alpha.at(e.x, 250) != e.value ) {
            return ::testing::AssertionFailure() << "alpha " << alpha.at(e.x, 250) << " at x = " << e.x << ", not " << e.value;
        }
    }

    return ::testing::AssertionSuccess();
}
} // anonymous namespace

// #2400: the Global mode holds the Bg at the time the node renders at, which is not the time of the root of the render
// when a time node is downstream: through a TimeOffset of -1 (its output at t is its input at t - offset), frame 1
// renders the node at frame 2, its shapes over the shutter of frame 2 and its Bg at frame 2 (the hold kept the render
// args of frame 1). The images of the tree, cached here (two shapes with max, forceCachingOfTheTree()), are keyed by
// that frame: a render of the node itself at frame 2 afterwards, which reuses them, has its Bg at frame 2 too, and one
// at frame 1, whose sample times are partly the same, its Bg at frame 1.
TEST_F(RotoRenderTest, GlobalMotionBlurHoldsTheBackgroundAtTheTimeOfTheNode)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TIMEOFFSET }, "openfx-misc") ) {
        return;
    }
    NodePtr bg = makeRoto();
    NodePtr roto = makeRoto();
    NodePtr timeOffset = _nodes.create(PLUGINID_OFX_TIMEOFFSET);
    ASSERT_TRUE(bg && roto && timeOffset);
    ASSERT_TRUE( bool( makeMovingSquare( bg->getRotoContext() ) ) );
    BezierPtr still = makePolygon(roto->getRotoContext(), { {500., 300.}, {600., 300.}, {600., 200.}, {500., 200.} }, 0.);
    // two shapes with max, cached, as in GlobalMotionBlurHoldsTheBackground: the merge of the first one, which reads
    // the Bg, is cached and reused
    BezierPtr other = makePolygon(roto->getRotoContext(), { {700., 300.}, {750., 300.}, {750., 200.}, {700., 200.} }, 0.);
    ASSERT_TRUE(still && other);
    roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
    for (const BezierPtr& shape : { still, other }) {
        shape->getOperatorKnob()->setValue( static_cast<int>(eMergeMax), ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    }
    ASSERT_TRUE( roto->connectInput(bg, 0) );
    ASSERT_TRUE( timeOffset->connectInput(roto, 0) );
    ASSERT_TRUE( setTimeOffset(timeOffset, -1.) );
    GlobalMotionBlurKnobs knobs(roto);
    ASSERT_TRUE( knobs.valid() );
    knobs.setGlobal(1., 2., eRotoMotionBlurShutterOffsetCentered);
    ASSERT_GT(forceCachingOfTheTree(roto), 0);
    const RectI window(150, 240, 650, 260);
    EXPECT_TRUE( isTheBgAtFrame(Alpha( renderFrame(timeOffset, 0, window, 1.) ), 2) ) << "through the TimeOffset";
    EXPECT_TRUE( isTheBgAtFrame(Alpha( renderFrame(roto, 0, window, 2.) ), 2) ) << "the node itself, afterwards";
    EXPECT_TRUE( isTheBgAtFrame(Alpha( renderFrame(roto, 0, window, 1.) ), 1) ) << "the node itself at frame 1";
}

// #2400: in the Global mode, the lifetime of a shape is judged at the frame, not at the sample times, as in the
// reference host (measured black-box: a moving shape that exists at frame 2 only, from the start to frame 2, or from
// frame 2 on, rendered at frame 2, is blurred over the whole shutter, as one that always exists; one that exists at
// frame 3 only is not drawn at frame 2). No sample time is a whole frame: the shape would vanish, or fade. The region
// of definition, which renderFrame() computes outside a render, without render args, judges them at the frame too.
TEST_F(RotoRenderTest, GlobalMotionBlurJudgesLifetimesAtTheFrame)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    BezierPtr shape = makeMovingSquare( roto->getRotoContext() );
    ASSERT_TRUE( bool(shape) );
    GlobalMotionBlurKnobs knobs(roto);
    ASSERT_TRUE( knobs.valid() );
    knobs.setGlobal(0.25, 1., eRotoMotionBlurShutterOffsetCentered);
    const RectI window(150, 240, 350, 260);
    const Alpha always( renderFrame(roto, 0, window) );
    ASSERT_NEAR(0.2, always.at(190, 250), 1e-6) << "blurred";
    // the options of the Life Time parameter (RotoPaintItemLifeTimeTypeEnum)
    const int single = 1;
    const int fromStart = 2;
    const int toEnd = 3;
    const struct
    {
        int type;
        int frame;
        bool drawn;
    } lifetimes[] = {
        { single, static_cast<int>(kTime), true },
        { fromStart, static_cast<int>(kTime), true },
        { toEnd, static_cast<int>(kTime), true },
        { single, static_cast<int>(kTime) + 1, false },
    };
    ASSERT_EQ( std::string("Single"), shape->getLifeTimeKnob()->getEntry(single).id );
    ASSERT_EQ( std::string("To end"), shape->getLifeTimeKnob()->getEntry(toEnd).id );
    for (const auto& l : lifetimes) {
        SCOPED_TRACE( "lifetime " + std::to_string(l.type) + ", frame " + std::to_string(l.frame) );
        shape->getLifeTimeKnob()->setValue(l.type);
        shape->getLifeTimeFrameKnob()->setValue(l.frame);
        const Alpha alpha( renderFrame(roto, 0, window) );
        for (int x = window.x1; x < window.x2; ++x) {
            EXPECT_EQ(l.drawn ? always.at(x, 250) : 0., alpha.at(x, 250)) << "x=" << x;
        }
    }
}

// #2400: a project saved with a node in the Global mode loads in the Global mode, with its Bg read through the hold at
// the frame: the knobs are loaded before the items and the connections that build the tree.
TEST_F(RotoRenderTest, GlobalMotionBlurSurvivesAProjectRoundTrip)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        // not in _nodes: loading the project below destroys them
        NodePtr bg = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(bg && roto);
        bg->setScriptName("Bg1");
        roto->setScriptName("Roto1");
        ASSERT_TRUE( bool( makeMovingSquare( bg->getRotoContext() ) ) );
        BezierPtr still = makePolygon(roto->getRotoContext(), { {500., 300.}, {600., 300.}, {600., 200.}, {500., 200.} }, 0.);
        ASSERT_TRUE( bool(still) );
        roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
        ASSERT_TRUE( roto->connectInput(bg, 0) );
        GlobalMotionBlurKnobs knobs(roto);
        ASSERT_TRUE( knobs.valid() );
        knobs.setGlobal(1., 2., eRotoMotionBlurShutterOffsetCentered);
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("global.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("global.ntp") ) );
    NodePtr roto = project->getNodeByName("Roto1");
    ASSERT_TRUE( roto && roto->getRotoContext() );
    RotoContextPtr context = roto->getRotoContext();
    EXPECT_EQ(eRotoMotionBlurModeGlobal, context->getMotionBlurMode());
    ASSERT_TRUE( bool( context->getBackgroundHoldNode() ) );
    EXPECT_EQ( context->getBackgroundHoldNode(), context->getTreeBackgroundNode() );
    EXPECT_EQ( project->getNodeByName("Bg1"), context->getBackgroundHoldNode()->getInput(0) );
    EXPECT_TRUE( isTheBgAtFrame(Alpha( renderFrame(roto, 0, RectI(150, 240, 650, 260), 2.) ), 2) );
    project->resetProject();
}
