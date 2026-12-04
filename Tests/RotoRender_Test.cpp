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

// What the Roto node renders, compared with the expected alpha:
// - the feather ramp of a shape, outward and inward (#157);
// - overlapping feathers (#147);
// - the Mask input, with and without Bg input (#367), also when the node renders at full scale then downscales (#2038),
//   and disabled (#2194);
// - a RotoPaint node without shapes, after an input whose RoD does not contain the origin (#2073);
// - the RoD of a stroke without points, which is empty, is not merged (#2144);
// - the mix with a Bg input whose RoD starts on an odd pixel, when the node renders at full scale then downscales (#2199);
// - a blending mode (multiply...) applies inside the shape only, as the reference host does (#2393).
//
// With a feather fall-off of 1, the alpha of a feather of width w at the distance d from the opaque edge is
// (1 - d / w)^2 (the feather patches interpolate 1 - d / w, and paintFeather() in Engine/RotoContext.cpp squares it).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/MergingEnum.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/TimeLine.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const double kTime = 1.;
const int kMaskInput = 10; // the Mask input of Roto and RotoPaint (ROTOPAINT_MASK_INPUT_INDEX)
// The rasterization of the feather patches (8 bits, sampled at pixel centers or close)
const double kRampTolerance = 0.02;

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

// The RoD of node at kTime, view 0 and the scale of mipmapLevel: a null rectangle if the action failed
RectD
regionOfDefinition(const NodePtr& node,
                   unsigned int mipmapLevel = 0)
{
    RectD rod;
    bool isProjectFormat = false;
    const StatusEnum stat = node->getEffectInstance()->getRegionOfDefinition_public(node->getHashValue(), kTime, RenderScale::fromMipmapLevel(mipmapLevel), ViewIdx(0), &rod, &isProjectFormat);

    return (stat == eStatusFailed) ? RectD() : rod;
}

// Renders the output of node over window (by default its RoD) at kTime, view 0 and the scale of mipmapLevel, as an
// interactive render: a null image if the render failed.
ImagePtr
renderFrame(const NodePtr& node,
            unsigned int mipmapLevel = 0,
            const RectI& window = RectI())
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    const RectD rod = regionOfDefinition(node, mipmapLevel);

    if ( rod.isNull() ) {
        return ImagePtr();
    }
    const RectI renderWindow = window.isNull() ? rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) ) : window;
    RenderingFlagSetter flagIsRendering(node);
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameRenderArgs( kTime, view,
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
    FrameRequestMap request;
    const StatusEnum stat = EffectInstance::computeRequestPass(kTime, view, mipmapLevel, rod, node, request);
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
    const EffectInstance::RenderRoIArgs renderArgs( kTime, scale, mipmapLevel, view,
                                                    true, // byPassCache
                                                    renderWindow, rod, planes,
                                                    effect->getBitDepth(-1),
                                                    false, // calledFromGetImage
                                                    effect.get(),
                                                    eStorageModeRAM, // returnStorage
                                                    kTime ); // callerRenderTime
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
featherRamp(double d,
            double width)
{
    const double v = std::min( std::max(1. - d / width, 0.), 1. );

    return v * v;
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
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0., { {50., 450.}, {450., 450.}, {450., 50.}, {50., 50.} }) ) );
    const Alpha alpha( renderFrame(roto) );

    const int y = 250;
    EXPECT_EQ(1., alpha.at(250, y));
    EXPECT_EQ(1., alpha.at(101, y));
    EXPECT_EQ(0., alpha.at(45, y));
    double previous = 0.;
    for (int x = 50; x < 100; ++x) {
        const double a = alpha.at(x, y);
        EXPECT_NEAR(featherRamp(100. - (x + 0.5), 50.), a, kRampTolerance) << "x=" << x;
        EXPECT_GE(a, previous) << "x=" << x;
        previous = a;
    }
}

// #157: a feather pulled inward, 50 px inside the square. The shape is opaque inside the feather, and fades out from
// there to the shape, which is transparent; it was opaque up to the shape.
TEST_F(RotoRenderTest, InwardFeatherRamp)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0., { {150., 350.}, {350., 350.}, {350., 150.}, {150., 150.} }) ) );
    const Alpha alpha( renderFrame(roto) );

    const int y = 250;
    EXPECT_EQ(1., alpha.at(250, y));
    EXPECT_EQ(1., alpha.at(151, y));
    EXPECT_EQ(0., alpha.at(95, y));
    double previous = 0.;
    for (int x = 100; x < 150; ++x) {
        const double a = alpha.at(x, y);
        EXPECT_NEAR(featherRamp(150. - (x + 0.5), 50.), a, kRampTolerance) << "x=" << x;
        EXPECT_GE(a, previous) << "x=" << x;
        previous = a;
    }
    // the same on the other sides
    EXPECT_NEAR( featherRamp(25., 50.), alpha.at(375, y), kRampTolerance );
    EXPECT_NEAR( featherRamp(25., 50.), alpha.at(250, 125), kRampTolerance );
    EXPECT_NEAR( featherRamp(25., 50.), alpha.at(250, 375), kRampTolerance );
}

// #157: a feather pulled inward on one side of the square and outward on the other (25 px): each side fades as above.
TEST_F(RotoRenderTest, MixedInwardOutwardFeather)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), kSquare, 0., { {125., 400.}, {425., 400.}, {425., 100.}, {125., 100.} }) ) );
    const Alpha alpha( renderFrame(roto) );

    const int y = 250;
    // a 25 px ramp is twice as steep as a 50 px one
    const double tolerance = 2. * kRampTolerance;
    EXPECT_EQ(1., alpha.at(250, y));
    EXPECT_EQ(0., alpha.at(95, y));
    EXPECT_EQ(0., alpha.at(430, y));
    for (int x = 100; x < 125; ++x) {
        EXPECT_NEAR(featherRamp(125. - (x + 0.5), 25.), alpha.at(x, y), tolerance) << "x=" << x;
    }
    for (int x = 400; x < 425; ++x) {
        EXPECT_NEAR(featherRamp( (x + 0.5) - 400., 25. ), alpha.at(x, y), tolerance) << "x=" << x;
    }
}

// #157: with a feather fall-off other than 1, an inward feather is the mirror of the outward one.
TEST_F(RotoRenderTest, InwardFeatherFallOffMirrorsOutward)
{
    const double fallOff = 2.;
    NodePtr outward = makeRoto();
    ASSERT_TRUE( bool(outward) );
    BezierPtr outwardShape = makePolygon(outward->getRotoContext(), kSquare, 0., { {50., 450.}, {450., 450.}, {450., 50.}, {50., 50.} });
    ASSERT_TRUE( bool(outwardShape) );
    outwardShape->getFeatherFallOffKnob()->setValueAtTime(kTime, fallOff, ViewSpec::all(), 0);
    NodePtr inward = makeRoto();
    ASSERT_TRUE( bool(inward) );
    BezierPtr inwardShape = makePolygon(inward->getRotoContext(), kSquare, 0., { {150., 350.}, {350., 350.}, {350., 150.}, {150., 150.} });
    ASSERT_TRUE( bool(inwardShape) );
    inwardShape->getFeatherFallOffKnob()->setValueAtTime(kTime, fallOff, ViewSpec::all(), 0);
    const Alpha outwardAlpha( renderFrame(outward) );
    const Alpha inwardAlpha( renderFrame(inward) );

    // at the same distance from the opaque edge (100 outward, 150 inward), the same alpha, up to one pixel (the
    // mirror also mirrors where cairo samples the patches in a pixel)
    const int y = 250;
    for (int x = 100; x < 150; ++x) {
        const double a = outwardAlpha.at(x - 51, y);
        const double b = outwardAlpha.at(x - 49, y);
        EXPECT_GE( inwardAlpha.at(x, y), std::min(a, b) - kRampTolerance ) << "x=" << x;
        EXPECT_LE( inwardAlpha.at(x, y), std::max(a, b) + kRampTolerance ) << "x=" << x;
    }
    // and the fall-off changes the ramp
    EXPECT_GT( std::abs( inwardAlpha.at(125, y) - featherRamp(25., 50.) ), 0.05 );
}

// #157: on a self-intersecting shape, a bow tie whose two lobes turn opposite ways (and have different areas, so that
// the orientation of the whole shape is that of the larger lobe), feather points pulled 20 px outward are outward on
// both lobes.
TEST_F(RotoRenderTest, BowTieOutwardFeather)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    // the sides cross at (200, 200): a small lobe on the left, a large one on the right
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), { {100., 100.}, {400., 400.}, {400., 0.}, {100., 300.} }, 0.,
                                   { {80., 100.}, {420., 400.}, {420., 0.}, {80., 300.} }) ) );
    const Alpha alpha( renderFrame(roto) );

    const int y = 150;
    EXPECT_EQ(1., alpha.at(110, y));
    // near the diagonal side, where the feather is inside the small lobe but outward
    EXPECT_EQ(1., alpha.at(140, y));
    EXPECT_EQ(1., alpha.at(389, y));
    // a 20 px ramp is 2.5 times as steep as a 50 px one
    const double tolerance = 2.5 * kRampTolerance;
    for (int x = 80; x < 100; ++x) {
        EXPECT_NEAR(featherRamp(100. - (x + 0.5), 20.), alpha.at(x, y), tolerance) << "x=" << x;
    }
    for (int x = 400; x < 420; ++x) {
        EXPECT_NEAR(featherRamp( (x + 0.5) - 400., 20. ), alpha.at(x, y), tolerance) << "x=" << x;
    }
}

// #147: a U shape with a feather distance of 80 px; the feathers of the two sides of its 100 px wide gap overlap.
// The alpha in the gap is the largest of the two feathers, a continuous and symmetric profile; one feather used to
// cover the other, with a jump from 0 to 0.66 where it ended.
TEST_F(RotoRenderTest, OverlappingFeathers)
{
    NodePtr roto = makeRoto();
    ASSERT_TRUE( bool(roto) );
    const std::vector<XY> u = { {100., 100.}, {400., 100.}, {400., 400.}, {300., 400.}, {300., 200.}, {200., 200.}, {200., 400.}, {100., 400.} };
    const double width = 80.;
    ASSERT_TRUE( bool( makePolygon(roto->getRotoContext(), u, width) ) );
    const Alpha alpha( renderFrame(roto) );

    // away from the corners
    const int y = 350;
    for (int x = 200; x < 300; ++x) {
        const double center = x + 0.5;
        const double expected = std::max( featherRamp(center - 200., width), featherRamp(300. - center, width) );
        EXPECT_NEAR(expected, alpha.at(x, y), 0.02) << "x=" << x;
        EXPECT_NEAR(alpha.at(x, y), alpha.at(499 - x, y), 0.02) << "x=" << x;
    }
    // the outer side is not changed
    for (int x = 20; x < 100; ++x) {
        EXPECT_NEAR(featherRamp(100. - (x + 0.5), width), alpha.at(x, 250), 0.02) << "x=" << x;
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
    for (const char* process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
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
    for (const double* color : colors) {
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
        for (const char* process : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB" }) {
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
