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

// A node that does not support inputs with different pixel aspect ratios (OFX image effects 3.8) gets the input
// whose PAR differs from its other inputs' resampled by a Reformat node (Engine/PixelAspectReformat.h), which the
// Node Graph proposes and Python's Effect.connectInputWithReformat() inserts:
// - computeBox(): the box keeps the displayed size of the input (the width scales by inputPAR / targetPAR);
// - getMismatch(): the PAR of the other connected inputs, the smallest one if they differ, and none for a node
//   that supports multiple PARs;
// - a Reformat configured by configure() or inserted by connectWithReformat() outputs the target PAR, and the
//   image keeps its place: a rectangle is rendered where it was, at the new PAR, also outside of the format;
// - NodeCollection::connectNodes() (the connections made by code) connects anyway, with one warning in the error log,
//   and without a check while a node tree is created (a project load, a paste: the PARs are not known yet);
// - a Python project that connects such inputs loads as saved, and the node gets its PAR warning.
// The rendering tests need openfx-misc's Rectangle, Merge and Reformat: they are skipped without them.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <iostream>
#include <list>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/PixelAspectReformat.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"

#include "TestUtils.h"

#define PLUGINID_OFX_RECTANGLE "net.sf.openfx.Rectangle"
#define PLUGINID_OFX_NOOP "net.sf.openfx.NoOpPlugin"

NATRON_NAMESPACE_USING
using NatronTest::NodeScope;
using NatronTest::requirePlugins;

namespace {
const double kTime = 1.;

// The rectangle, in canonical coordinates
const double kRectX1 = 100.;
const double kRectY1 = 200.;
const double kRectX2 = 500.;
const double kRectY2 = 500.;

bool
requireRenderPlugins()
{
    return requirePlugins({ PLUGINID_OFX_RECTANGLE, PLUGINID_OFX_MERGE, PLUGINID_OFX_REFORMAT }, "openfx-misc");
}

// A white opaque rectangle (kRectX1, kRectY1)-(kRectX2, kRectY2) over transparent black, in the project format
NodePtr
createRectangle(NodeScope& nodes)
{
    NodePtr rect = nodes.create(PLUGINID_OFX_RECTANGLE);

    if (!rect) {
        return rect;
    }
    KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( rect->getKnobByName("bottomLeft") );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( rect->getKnobByName("size") );
    EXPECT_TRUE(bottomLeft && size);
    if (bottomLeft && size) {
        bottomLeft->setValue(kRectX1, ViewSpec::all(), 0);
        bottomLeft->setValue(kRectY1, ViewSpec::all(), 1);
        size->setValue(kRectX2 - kRectX1, ViewSpec::all(), 0);
        size->setValue(kRectY2 - kRectY1, ViewSpec::all(), 1);
    }

    return rect;
}

double
parOf(const NodePtr& node)
{
    return node->getEffectInstance()->getAspectRatio(-1);
}

RectD
regionOfDefinition(const NodePtr& node)
{
    RectD rod;
    bool isProjectFormat = false;
    const StatusEnum stat = node->getEffectInstance()->getRegionOfDefinition_public(node->getHashValue(), kTime, RenderScale::fromMipmapLevel(0), ViewIdx(0), &rod, &isProjectFormat);

    return (stat == eStatusFailed) ? RectD() : rod;
}

// Renders the output of node over its region of definition, as an interactive render: a null image if it failed
ImagePtr
renderFrame(const NodePtr& node)
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const RectD rod = regionOfDefinition(node);

    if ( rod.isNull() ) {
        return ImagePtr();
    }
    const RectI renderWindow = rod.toPixelEnclosing( 0, effect->getAspectRatio(-1) );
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
    if (EffectInstance::computeRequestPass(kTime, view, 0, rod, node, request) == eStatusFailed) {
        return ImagePtr();
    }
    frameRenderArgs.updateNodesRequest(request);

    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    const EffectInstance::RenderRoIArgs renderArgs( kTime, RenderScale::fromMipmapLevel(0), 0, view,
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

// The alpha of image at the canonical point (x, y), for an image of pixel aspect ratio par: 0 outside its bounds
double
alphaAt(const ImagePtr& image,
        double par,
        double x,
        double y)
{
    const int px = (int)std::floor(x / par);
    const int py = (int)std::floor(y);

    if ( !image || !image->getBounds().contains(px, py) ) {
        return 0.;
    }
    const int nComps = (int)image->getComponentsCount();
    Image::ReadAccess access = image->getReadRights();
    const float* pixel = reinterpret_cast<const float*>( access.pixelAt(px, py) );

    return pixel[nComps - 1];
}

// The rendered image of node has the PAR par, and the rectangle at its place: opaque inside, transparent outside,
// a margin from its edges (in canonical units), which allows for the filter of the resampling
void
expectRectangleAtItsPlace(const NodePtr& node,
                          double par,
                          const char* what)
{
    EXPECT_EQ( par, parOf(node) ) << what;
    const RectD rod = regionOfDefinition(node);
    EXPECT_NEAR(kRectX1, rod.x1, 2 * par) << what;
    EXPECT_NEAR(kRectX2, rod.x2, 2 * par) << what;
    EXPECT_NEAR(kRectY1, rod.y1, 2.) << what;
    EXPECT_NEAR(kRectY2, rod.y2, 2.) << what;
    ImagePtr image = renderFrame(node);
    ASSERT_TRUE(image) << what << ": the render failed";
    EXPECT_EQ( par, image->getPixelAspectRatio() ) << what;
    const double margin = 4 * std::max(par, 1.);
    const double inside[][2] = {
        { kRectX1 + margin, kRectY1 + margin }, { kRectX2 - margin, kRectY2 - margin }, { (kRectX1 + kRectX2) / 2, (kRectY1 + kRectY2) / 2 }
    };
    for (const auto& p : inside) {
        EXPECT_NEAR(1., alphaAt(image, par, p[0], p[1]), 0.02) << what << ": inside, at (" << p[0] << ", " << p[1] << ")";
    }
    const double outside[][2] = {
        { kRectX1 - margin, (kRectY1 + kRectY2) / 2 }, { kRectX2 + margin, (kRectY1 + kRectY2) / 2 },
        { (kRectX1 + kRectX2) / 2, kRectY1 - margin }, { (kRectX1 + kRectX2) / 2, kRectY2 + margin }
    };
    for (const auto& p : outside) {
        EXPECT_NEAR(0., alphaAt(image, par, p[0], p[1]), 0.02) << what << ": outside, at (" << p[0] << ", " << p[1] << ")";
    }
}
} // anon namespace

// The box keeps the displayed width: format width * inputPAR / targetPAR, rounded; the height and the
// PAR are the target's
TEST(PixelAspectReformat, ComputeBox)
{
    const struct
    {
        int width, height;
        double inputPAR, targetPAR;
        int expectedWidth;
    } cases[] = {
        { 1920, 1080, 1., 2., 960 },
        { 960, 1080, 2., 1., 1920 },
        { 720, 576, 1.0926, 1., 787 }, // PAL 4:3: 786.67
        { 1440, 1080, 4. / 3., 1., 1920 }, // HDV
        { 720, 480, 0.9, 1., 648 },
        { 1, 1, 1., 4., 1 }, // never empty
    };

    for (const auto& c : cases) {
        const PixelAspectReformat::Box box = PixelAspectReformat::computeBox(RectI(0, 0, c.width, c.height), c.inputPAR, c.targetPAR);
        EXPECT_EQ(c.expectedWidth, box.width) << c.width << "x" << c.height << " " << c.inputPAR << " to " << c.targetPAR;
        EXPECT_EQ(c.height, box.height);
        EXPECT_EQ(c.targetPAR, box.par);
    }
}

// A configured Reformat resamples to the target PAR, and the image keeps its place; connectWithReformat()
// inserts one between a Merge and its new input whose PAR differs, and only then
TEST(PixelAspectReformat, ResampleKeepsThePlace)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    NodeScope nodes;
    NodePtr rect = createRectangle(nodes);
    ASSERT_TRUE(rect);
    ASSERT_EQ( 1., parOf(rect) );
    const RectI format = rect->getEffectInstance()->getOutputFormat();
    ASSERT_FALSE( format.isNull() );

    // an anamorphic version of the rectangle: a Reformat to PAR 2
    NodePtr anamorphic = nodes.create(PLUGINID_OFX_REFORMAT);
    ASSERT_TRUE(anamorphic);
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, format, 1., 2.) );
    ASSERT_TRUE( anamorphic->connectInput(rect, 0) );
    EXPECT_EQ( format.width() / 2, anamorphic->getEffectInstance()->getOutputFormat().width() );
    expectRectangleAtItsPlace(anamorphic, 2., "the Reformat to PAR 2");

    // the Merge has the square-pixel rectangle on B: its A gets a Reformat back to PAR 1
    NodePtr merge = nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(merge);
    ASSERT_FALSE( merge->getEffectInstance()->supportsMultipleClipPARs() );
    const int bIndex = merge->getInputNumberFromLabel("B");
    const int aIndex = merge->getInputNumberFromLabel("A");
    ASSERT_TRUE(aIndex >= 0 && bIndex >= 0);
    bool ok = false;
    EXPECT_FALSE( PixelAspectReformat::connectWithReformat(merge, bIndex, rect, &ok) ) << "a first input needs no Reformat";
    EXPECT_TRUE(ok);
    EXPECT_EQ( rect, merge->getRealInput(bIndex) );

    double inputPAR = 0., targetPAR = 0.;
    ASSERT_TRUE( PixelAspectReformat::getMismatch(*merge, anamorphic, aIndex, &inputPAR, &targetPAR) );
    EXPECT_EQ(2., inputPAR);
    EXPECT_EQ(1., targetPAR);
    EXPECT_EQ( Node::eCanConnectInput_differentPars, merge->canConnectInput(anamorphic, aIndex) );
    NodePtr reformat = nodes.add( PixelAspectReformat::connectWithReformat(merge, aIndex, anamorphic, &ok) );
    ASSERT_TRUE(ok);
    ASSERT_TRUE(reformat);
    EXPECT_EQ( std::string(PLUGINID_OFX_REFORMAT), reformat->getPluginID() );
    EXPECT_EQ( reformat, merge->getRealInput(aIndex) );
    EXPECT_EQ( anamorphic, reformat->getRealInput(0) );
    EXPECT_NE( std::string::npos, reformat->getLabel().find("PAR 2 to 1") ) << reformat->getLabel();
    EXPECT_EQ( format.width(), reformat->getEffectInstance()->getOutputFormat().width() );
    EXPECT_EQ( format.height(), reformat->getEffectInstance()->getOutputFormat().height() );
    expectRectangleAtItsPlace(reformat, 1., "the inserted Reformat to PAR 1");
    // the Merge now has inputs of the same PAR
    EXPECT_EQ( parOf(merge->getRealInput(aIndex)), parOf(merge->getRealInput(bIndex)) );
}

// A Reformat configured by configure() keeps the origin of the input format ("Keep Origin", Reformat 3 of openfx-misc,
// openfx-misc#617), so that an input whose format doesn't start at (0, 0) keeps its place; an older Reformat, without
// the parameter, is still configured (and the test is skipped)
TEST(PixelAspectReformat, KeepsTheOriginOfTheFormat)
{
    if ( !requirePlugins({ PLUGINID_OFX_REFORMAT }, "openfx-misc") ) {
        return;
    }
    NodeScope nodes;
    NodePtr anamorphic = nodes.create(PLUGINID_OFX_REFORMAT);
    ASSERT_TRUE(anamorphic);
    KnobBoolPtr keepOrigin = std::dynamic_pointer_cast<KnobBool>( anamorphic->getKnobByName("keepOrigin") );
    if (keepOrigin) {
        ASSERT_FALSE( keepOrigin->getValue() ) << "off by default";
    }
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, RectI(0, 0, 640, 480), 1., 2.) );
    if (!keepOrigin) {
        NatronTest::skip("this openfx-misc's Reformat (version " + std::to_string( anamorphic->getMajorVersion() ) +
                         ") has no keepOrigin parameter: it predates openfx-misc#807, which added it");

        return;
    }
    EXPECT_TRUE( keepOrigin->getValue() );
}

// A Reformat configured by configure() keeps what lies outside of the format ("Preserve BBox"), as the other
// inputs of the node do: a rectangle wider than the format keeps its region of definition, at the new PAR
TEST(PixelAspectReformat, KeepsWhatLiesOutsideOfTheFormat)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    NodeScope nodes;
    NodePtr rect = createRectangle(nodes);
    ASSERT_TRUE(rect);
    const RectI format = rect->getEffectInstance()->getOutputFormat();
    ASSERT_FALSE( format.isNull() );
    // from 200 left of the format to 200 right of it
    const double x1 = format.x1 - 200., x2 = format.x2 + 200.;
    KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( rect->getKnobByName("bottomLeft") );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( rect->getKnobByName("size") );
    ASSERT_TRUE(bottomLeft && size);
    bottomLeft->setValue(x1, ViewSpec::all(), 0);
    size->setValue(x2 - x1, ViewSpec::all(), 0);
    ASSERT_NEAR( x1, regionOfDefinition(rect).x1, 1. );
    ASSERT_NEAR( x2, regionOfDefinition(rect).x2, 1. );

    NodePtr anamorphic = nodes.create(PLUGINID_OFX_REFORMAT);
    ASSERT_TRUE(anamorphic);
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, format, 1., 2.) );
    ASSERT_TRUE( anamorphic->connectInput(rect, 0) );
    ASSERT_EQ( 2., parOf(anamorphic) );
    const RectD rod = regionOfDefinition(anamorphic);
    EXPECT_NEAR(x1, rod.x1, 4.) << "cropped to the format on the left";
    EXPECT_NEAR(x2, rod.x2, 4.) << "cropped to the format on the right";
    ImagePtr image = renderFrame(anamorphic);
    ASSERT_TRUE(image);
    EXPECT_NEAR(1., alphaAt(image, 2., x1 + 20., (kRectY1 + kRectY2) / 2), 0.02) << "left of the format";
    EXPECT_NEAR(1., alphaAt(image, 2., x2 - 20., (kRectY1 + kRectY2) / 2), 0.02) << "right of the format";
}

// The target PAR is the PAR of the other connected inputs, the smallest one if they differ; the input being
// replaced does not count, and a node that supports multiple PARs has no mismatch
TEST(PixelAspectReformat, Mismatch)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    NodeScope nodes;
    NodePtr rect = createRectangle(nodes);
    ASSERT_TRUE(rect);
    const RectI format = rect->getEffectInstance()->getOutputFormat();
    NodePtr par2 = nodes.create(PLUGINID_OFX_REFORMAT);
    NodePtr par3 = nodes.create(PLUGINID_OFX_REFORMAT);
    ASSERT_TRUE(par2 && par3);
    ASSERT_TRUE( PixelAspectReformat::configure(par2, format, 1., 2.) );
    ASSERT_TRUE( PixelAspectReformat::configure(par3, format, 1., 3.) );
    ASSERT_TRUE( par2->connectInput(rect, 0) && par3->connectInput(rect, 0) );
    ASSERT_EQ( 2., parOf(par2) );
    ASSERT_EQ( 3., parOf(par3) );

    NodePtr merge = nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(merge);
    const int bIndex = merge->getInputNumberFromLabel("B");
    const int aIndex = merge->getInputNumberFromLabel("A");
    const int a2Index = merge->getInputNumberFromLabel("A2");
    ASSERT_TRUE(aIndex >= 0 && bIndex >= 0 && a2Index >= 0);
    EXPECT_FALSE( PixelAspectReformat::getMismatch(*merge, par2, bIndex, NULL, NULL) ) << "no other input";
    // inputs of PARs 3 and 2, connected without a check
    ASSERT_TRUE( merge->connectInput(par3, bIndex) && merge->connectInput(par2, aIndex) );
    double inputPAR = 0., targetPAR = 0.;
    ASSERT_TRUE( PixelAspectReformat::getMismatch(*merge, rect, a2Index, &inputPAR, &targetPAR) );
    EXPECT_EQ(1., inputPAR);
    EXPECT_EQ(2., targetPAR) << "the smallest PAR of the other inputs";
    // replacing A (PAR 2) by a PAR-3 input: only B counts, which has PAR 3
    EXPECT_FALSE( PixelAspectReformat::getMismatch(*merge, par3, aIndex, NULL, NULL) );
    EXPECT_FALSE( PixelAspectReformat::getMismatch(*merge, par2, bIndex, NULL, NULL) ) << "B is replaced: A has PAR 2";
    ASSERT_TRUE( PixelAspectReformat::getMismatch(*merge, rect, bIndex, &inputPAR, &targetPAR) );
    EXPECT_EQ(1., inputPAR);
    EXPECT_EQ(2., targetPAR) << "B is replaced: A's PAR";
    // Reformat supports multiple PARs: never a mismatch
    ASSERT_TRUE( par2->getEffectInstance()->supportsMultipleClipPARs() );
}

// A Group has the PAR of its Output node's input, not its first input's: a Group made of Input, a Reformat to PAR 2,
// and Output has PAR 2, also after a change inside it, and a Merge whose other input has PAR 1 has a mismatch when
// the Group is connected to it; a Group that holds such a Group has its PAR too (#2765)
TEST(PixelAspectReformat, GroupHasThePAROfItsOutput)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    NodeScope nodes;
    NodePtr rect = createRectangle(nodes);
    ASSERT_TRUE(rect);
    const RectI format = rect->getEffectInstance()->getOutputFormat();
    NodePtr groupNode = nodes.add( NatronTest::createNode(PLUGINID_NATRON_GROUP, rect->getApp()->getProject(), NatronTest::GroupInitialNodes::eNone) );
    ASSERT_TRUE(groupNode);
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE(group);
    NodePtr input = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, NatronTest::GroupInitialNodes::eNone);
    NodePtr anamorphic = NatronTest::createNode(PLUGINID_OFX_REFORMAT, group, NatronTest::GroupInitialNodes::eNone);
    NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(input && anamorphic && output);
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, format, 1., 2.) );
    ASSERT_TRUE( anamorphic->connectInput(input, 0) && output->connectInput(anamorphic, 0) );
    ASSERT_TRUE( groupNode->connectInput(rect, 0) );
    ASSERT_EQ( 2., parOf(anamorphic) );
    EXPECT_EQ( 2., parOf(groupNode) ) << "the PAR of the input of the Group";

    NodePtr merge = nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(merge);
    const int bIndex = merge->getInputNumberFromLabel("B");
    const int aIndex = merge->getInputNumberFromLabel("A");
    ASSERT_TRUE(aIndex >= 0 && bIndex >= 0);
    ASSERT_TRUE( merge->connectInput(rect, bIndex) );
    double inputPAR = 0., targetPAR = 0.;
    EXPECT_TRUE( PixelAspectReformat::getMismatch(*merge, groupNode, aIndex, &inputPAR, &targetPAR) );
    EXPECT_EQ(2., inputPAR);
    EXPECT_EQ(1., targetPAR);

    // a change inside the Group
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, format, 1., 3.) );
    ASSERT_EQ( 3., parOf(anamorphic) );
    EXPECT_EQ( 3., parOf(groupNode) ) << "after a change of the Reformat inside the Group";

    // without its Output node (deleted: deactivated, as by the Node Graph), the Group has its input's PAR; with it again
    // (the undo), the PAR of the Output node's input
    output->deactivate();
    EXPECT_EQ( 1., parOf(groupNode) ) << "after the deletion of the Output node";
    output->activate();
    EXPECT_EQ( 3., parOf(groupNode) ) << "after the undo of the deletion of the Output node";

    // a Group inside another one: Input, the Group, Output
    NodePtr outerNode = nodes.add( NatronTest::createNode(PLUGINID_NATRON_GROUP, rect->getApp()->getProject(), NatronTest::GroupInitialNodes::eNone) );
    ASSERT_TRUE(outerNode);
    NodeGroupPtr outer = std::dynamic_pointer_cast<NodeGroup>( outerNode->getEffectInstance() );
    ASSERT_TRUE(outer);
    NodePtr outerInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, outer, NatronTest::GroupInitialNodes::eNone);
    NodePtr innerNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, outer, NatronTest::GroupInitialNodes::eNone);
    NodePtr outerOutput = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, outer, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(outerInput && innerNode && outerOutput);
    NodeGroupPtr inner = std::dynamic_pointer_cast<NodeGroup>( innerNode->getEffectInstance() );
    ASSERT_TRUE(inner);
    NodePtr innerInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, inner, NatronTest::GroupInitialNodes::eNone);
    NodePtr innerReformat = NatronTest::createNode(PLUGINID_OFX_REFORMAT, inner, NatronTest::GroupInitialNodes::eNone);
    NodePtr innerOutput = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, inner, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(innerInput && innerReformat && innerOutput);
    ASSERT_TRUE( PixelAspectReformat::configure(innerReformat, format, 1., 2.) );
    ASSERT_TRUE( innerReformat->connectInput(innerInput, 0) && innerOutput->connectInput(innerReformat, 0) );
    ASSERT_TRUE( innerNode->connectInput(outerInput, 0) && outerOutput->connectInput(innerNode, 0) );
    ASSERT_TRUE( outerNode->connectInput(rect, 0) );
    EXPECT_EQ( 2., parOf(innerNode) ) << "the Group inside";
    EXPECT_EQ( 2., parOf(outerNode) ) << "the Group outside";
    ASSERT_TRUE( PixelAspectReformat::configure(innerReformat, format, 1., 3.) );
    EXPECT_EQ( 3., parOf(innerNode) ) << "the Group inside, after a change of its Reformat";
    EXPECT_EQ( 3., parOf(outerNode) ) << "the Group outside, after a change of the Reformat of the Group inside it";
}

// A Group saved in a project has, once loaded, the PAR of its Output node's input: the nodes inside it are created
// with it, and the refresh of the node trees refreshes it (#2765)
TEST(PixelAspectReformat, LoadedGroupHasThePAROfItsOutput)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    // declared after dir, so that the project is reset before the directory is removed
    NatronTest::ProjectResetScope resetProject;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NodePtr rect = NatronTest::createNode(PLUGINID_OFX_RECTANGLE, project);
    ASSERT_TRUE(rect);
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(groupNode);
    groupNode->setScriptName("ParGroup");
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE(group);
    NodePtr input = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, NatronTest::GroupInitialNodes::eNone);
    NodePtr anamorphic = NatronTest::createNode(PLUGINID_OFX_REFORMAT, group, NatronTest::GroupInitialNodes::eNone);
    NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(input && anamorphic && output);
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, rect->getEffectInstance()->getOutputFormat(), 1., 2.) );
    ASSERT_TRUE( anamorphic->connectInput(input, 0) && output->connectInput(anamorphic, 0) );
    ASSERT_TRUE( groupNode->connectInput(rect, 0) );
    ASSERT_EQ( 2., parOf(groupNode) );
    output.reset();
    anamorphic.reset();
    input.reset();
    group.reset();
    groupNode.reset();
    rect.reset();

    const QString path = dir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("ParGroup.ntp");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(path, name, &savedPath) );
    ASSERT_TRUE( project->loadProject(path, name) );
    groupNode = project->getNodeByName("ParGroup");
    ASSERT_TRUE(groupNode);
    EXPECT_EQ( 2., parOf(groupNode) ) << "the loaded Group";
}

// NodeCollection::connectNodes() (the connections made by code) connects inputs with different
// PARs, with one warning naming both nodes and their PARs
TEST(PixelAspectReformat, ConnectNodesWarnsOnce)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    NodeScope nodes;
    NodePtr rect = createRectangle(nodes);
    ASSERT_TRUE(rect);
    NodePtr anamorphic = nodes.create(PLUGINID_OFX_REFORMAT);
    ASSERT_TRUE(anamorphic);
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, rect->getEffectInstance()->getOutputFormat(), 1., 2.) );
    ASSERT_TRUE( anamorphic->connectInput(rect, 0) );
    NodePtr merge = nodes.create(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(merge);
    const int bIndex = merge->getInputNumberFromLabel("B");
    const int aIndex = merge->getInputNumberFromLabel("A");
    NodeCollectionPtr project = merge->getApp()->getProject();
    ASSERT_TRUE( project->connectNodes(bIndex, rect, merge) );
    const std::string expected = anamorphic->getLabel() + " has a pixel aspect ratio of 2, but the other inputs of " +
                                 merge->getLabel() + " have 1";
    const int before = NatronTest::errorLogCount(expected);
    ASSERT_TRUE( project->connectNodes(aIndex, anamorphic, merge) );
    EXPECT_EQ( anamorphic, merge->getRealInput(aIndex) );
    EXPECT_EQ( before + 1, NatronTest::errorLogCount(expected) ) << "one warning, naming the nodes and their PARs: " << expected;

    // while a node tree is created (a project load, a paste), the PARs are those of the nodes' creation: no check,
    // no warning (the node's own PAR warning is set when the tree is refreshed)
    ASSERT_EQ( aIndex, merge->disconnectInput(aIndex) );
    {
        CreatingNodeTreeFlag_RAII creatingTree( merge->getApp() );
        ASSERT_TRUE( project->connectNodes(aIndex, anamorphic, merge) );
    }
    EXPECT_EQ( anamorphic, merge->getRealInput(aIndex) );
    EXPECT_EQ( before + 1, NatronTest::errorLogCount(expected) ) << "a warning while a node tree was created";
}

// The PAR warning of a node (eStreamWarningPixelAspectRatio) is for the OpenFX effects only, as the check of the
// connections: a Group and a RotoPaint give their inputs to nodes inside them, which handle their PARs
TEST(PixelAspectReformat, BuiltInNodesHaveNoParWarning)
{
    if ( !requireRenderPlugins() ) {
        return;
    }
    NodeScope nodes;
    NodePtr rect = createRectangle(nodes);
    ASSERT_TRUE(rect);
    NodePtr anamorphic = nodes.create(PLUGINID_OFX_REFORMAT);
    ASSERT_TRUE(anamorphic);
    ASSERT_TRUE( PixelAspectReformat::configure(anamorphic, rect->getEffectInstance()->getOutputFormat(), 1., 2.) );
    ASSERT_TRUE( anamorphic->connectInput(rect, 0) );

    NodePtr group = nodes.add( NatronTest::createNode( PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone ) );
    ASSERT_TRUE(group);
    NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
    ASSERT_TRUE(collection);
    NodePtr input1 = NatronTest::createNode(PLUGINID_NATRON_INPUT, collection);
    NodePtr input2 = NatronTest::createNode(PLUGINID_NATRON_INPUT, collection);
    NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, collection);
    ASSERT_TRUE(input1 && input2 && output);
    ASSERT_TRUE( output->connectInput(input1, 0) );
    ASSERT_EQ( 2, group->getNInputs() );
    ASSERT_TRUE( group->connectInput(rect, 0) && group->connectInput(anamorphic, 1) );

    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE(roto);
    ASSERT_TRUE( roto->getNInputs() > 1 );
    ASSERT_TRUE( roto->connectInput(anamorphic, 0) && roto->connectInput(rect, 1) );

    for (const NodePtr& node : { group, roto }) {
        std::map<Node::StreamWarningEnum, QString> warnings;
        node->getStreamWarnings(&warnings);
        const QString& warning = warnings[Node::eStreamWarningPixelAspectRatio];
        EXPECT_TRUE( warning.isEmpty() ) << node->getPluginID() << " has a PAR warning: " << warning.toStdString();
    }
}

// A Python project that connects inputs with different PARs, one of them through a node whose PAR comes from
// upstream (a NoOp below the anamorphic Reformat: its PAR is the project's until the tree is refreshed), loads
// with the connections as saved, without raising, and the Merge then has its PAR warning
TEST(PixelAspectReformat, PythonProjectLoadKeepsTheConnections)
{
    if ( !requireRenderPlugins() || !requirePlugins({ PLUGINID_OFX_NOOP }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    // declared after dir, so that the project is reset before the directory is removed
    NatronTest::ProjectResetScope resetProject;
    const QString path = dir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("ParMismatch.py");
    ASSERT_TRUE( NatronTest::writeFile( path + name, QByteArray(
                                            "# Natron Project\n"
                                            "def set_option(param, option):\n"
                                            "    param.set(list(param.getOptions()).index(option))\n"
                                            "\n"
                                            "def createProject(app):\n"
                                            "    rect = app.createNode('net.sf.openfx.Rectangle', -1, app)\n"
                                            "    rect.setScriptName('Rect')\n"
                                            "    anamorphic = app.createNode('net.sf.openfx.Reformat', -1, app)\n"
                                            "    anamorphic.setScriptName('Anamorphic')\n"
                                            "    set_option(anamorphic.getParam('reformatType'), 'box')\n"
                                            "    set_option(anamorphic.getParam('resize'), 'distort')\n"
                                            "    anamorphic.getParam('boxSize').set(960, 1080)\n"
                                            "    anamorphic.getParam('boxPar').set(2.)\n"
                                            "    anamorphic.getParam('boxFixed').set(True)\n"
                                            "    anamorphic.connectInput(0, rect)\n"
                                            "    noop = app.createNode('" PLUGINID_OFX_NOOP "', -1, app)\n"
                                            "    noop.setScriptName('NoOp')\n"
                                            "    noop.connectInput(0, anamorphic)\n"
                                            "    merge = app.createNode('" PLUGINID_OFX_MERGE "', -1, app)\n"
                                            "    merge.setScriptName('Merge')\n"
                                            "    merge.connectInput(0, rect)\n"
                                            "    if not merge.connectInput(1, noop):\n"
                                            "        raise RuntimeError('Merge.A was not connected')\n"
                                            "\n"
                                            "if __name__ == '__main__':\n"
                                            "    createProject(app)\n") ) );
    const int before = NatronTest::errorLogCount("has a pixel aspect ratio of");
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( project->loadProject(path, name) );
    const NodePtr merge = project->getNodeByName("Merge");
    const NodePtr noop = project->getNodeByName("NoOp");
    const NodePtr rect = project->getNodeByName("Rect");
    ASSERT_TRUE(merge && noop && rect);
    EXPECT_EQ( noop, merge->getRealInput(1) );
    EXPECT_EQ( rect, merge->getRealInput(0) );
    EXPECT_EQ( 2., parOf(noop) ) << "the NoOp has the PAR of its input once the tree is refreshed";
    std::map<Node::StreamWarningEnum, QString> warnings;
    merge->getStreamWarnings(&warnings);
    EXPECT_FALSE( warnings[Node::eStreamWarningPixelAspectRatio].isEmpty() ) << "the Merge has no PAR warning";
    EXPECT_EQ( before, NatronTest::errorLogCount("has a pixel aspect ratio of") ) << "a warning from the PARs of the load";
}
