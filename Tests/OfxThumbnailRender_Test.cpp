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

// The render of a node preview is a thumbnail render (OFX 1.5.1 kOfxImageEffectPropThumbnailRender, ofxImageEffect.h:
// "the host considers the render to be a "thumbnail", defined as a low-resolution image for use in the host's user
// interface"), #1385: the previewed OpenFX effect gets "true" in the inArgs of its actions, the preview is sized by the
// region of definition it gives in a thumbnail render, the nodes upstream render ordinary images, and what the plug-in
// answers in a thumbnail render (its images, region of definition, identity, frames needed) is never used by an
// ordinary render, nor the reverse. The test plug-in net.natron.test.Thumbnail
// (Tests/OfxTestPlugin/NatronTestPluginThumbnail.cpp) answers each of these otherwise in a thumbnail render.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Lut.h"
#include "Engine/Node.h"

#include "OfxTestPlugin.h"

#define kThumbnailPluginID "net.natron.test.Thumbnail"

NATRON_NAMESPACE_USING

namespace {
const char* const kCounters[] = {
    "Thumbnail.regionOfDefinitionThumbnail", "Thumbnail.regionsOfInterestThumbnail", "Thumbnail.framesNeededThumbnail",
    "Thumbnail.framesNeededOrdinary", "Thumbnail.isIdentityThumbnail", "Thumbnail.beginSequenceRenderThumbnail",
    "Thumbnail.renderThumbnail", "Thumbnail.renderOrdinary", "Thumbnail.endSequenceRenderThumbnail",
    "Thumbnail.renderWindowX2", "Thumbnail.renderWindowY2"
};

void
resetCounters()
{
    for (auto name : kCounters) {
        NatronTestPlugin::setCounter(name, 0);
    }
}

// the preview of node at time, 64x64 pixels; *centerRed: the red value of its center pixel (BGRA, 8 bits)
bool
makePreview(const NodePtr& node,
            double time,
            int* centerRed)
{
    int w = 64;
    int h = 64;
    std::vector<unsigned int> buf(w * h, 0);

    if ( !node->makePreviewImage(time, &w, &h, &buf.front()) ) {
        return false;
    }
    // the preview keeps the aspect ratio of the image (Node.cpp renderPreview()): square here
    EXPECT_EQ(64, w);
    EXPECT_EQ(64, h);
    *centerRed = (buf[(h / 2) * w + w / 2] >> 16) & 0xff;

    return true;
}

// the red value, 8 bits, of the preview of a float value: converted to sRGB in a linear project (Node.cpp
// renderPreview())
int
previewRed(const NodePtr& node,
           float value)
{
    const bool toSrgb = node->getApp()->getDefaultColorSpaceForBitDepth(eImageBitDepthFloat) == eViewerColorSpaceLinear;

    return Color::floatToInt<256>( toSrgb ? Color::to_func_srgb(value) : value );
}

// the red value of the ordinary render of node at time, at (x,y); -1 if the render failed or doesn't cover it
float
renderedValue(const NodePtr& node,
              double time = 1.,
              int x = 32,
              int y = 32)
{
    ImagePtr image = NatronTestPlugin::renderFrame(node, time);

    if ( !image || (image->getBitDepth() != eImageBitDepthFloat) || !image->getBounds().contains(x, y) ) {
        return -1.f;
    }
    Image::ReadAccess access = image->getReadRights();

    return *reinterpret_cast<const float*>( access.pixelAt(x, y) );
}

// the width of the region of definition of node at time 1 outside a render (as the Viewer asks for it); -1 on failure
double
ordinaryRoDWidth(const NodePtr& node)
{
    RectD rod;
    bool isProjectFormat = false;
    StatusEnum stat = node->getEffectInstance()->getRegionOfDefinition_public(node->getHashValue(), 1., RenderScale::identity,
                                                                              ViewIdx(0), &rod, &isProjectFormat);

    return (stat == eStatusFailed) ? -1. : rod.width();
}

class OfxThumbnailRender
    : public ::testing::Test
{
protected:
    void SetUp() OVERRIDE
    {
        resetCounters();
        // missing: the test fails or is skipped (reportMissing())
        _available = NatronTestPlugin::requireTestPlugins({ kThumbnailPluginID });
    }

    void TearDown() OVERRIDE
    {
        for (const NodePtr& node : _nodes) {
            node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
    }

    NodePtr createNode()
    {
        NodePtr node = _available ? NatronTestPlugin::createNode(kThumbnailPluginID) : NodePtr();
        if (node) {
            _nodes.push_back(node);
            // its images are cached, as they are when the node has several outputs or a viewer: the image of a
            // thumbnail render and that of an ordinary render must not be found under the same key
            KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("forceCaching") );
            EXPECT_TRUE( bool(forceCaching) );
            if (forceCaching) {
                forceCaching->setValue(true);
            }
        }

        return node;
    }

private:
    bool _available = false;
    std::vector<NodePtr> _nodes;
};
} // anonymous namespace

// The preview of a node renders a thumbnail of it: its actions get kOfxImageEffectPropThumbnailRender "true", and the
// preview shows the thumbnail image
TEST_F(OfxThumbnailRender, PreviewIsAThumbnailRender)
{
    NodePtr node = createNode();
    ASSERT_TRUE(node);
    int red = -1;
    ASSERT_TRUE( makePreview(node, 1., &red) );
    EXPECT_EQ(previewRed(node, 0.25f), red);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.regionOfDefinitionThumbnail"), 1);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.framesNeededThumbnail"), 1);
    EXPECT_EQ(0, NatronTestPlugin::counter("Thumbnail.framesNeededOrdinary"));
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.isIdentityThumbnail"), 1);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.beginSequenceRenderThumbnail"), 1);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.renderThumbnail"), 1);
    EXPECT_EQ(0, NatronTestPlugin::counter("Thumbnail.renderOrdinary"));
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.endSequenceRenderThumbnail"), 1);
}

// The preview renders the region of definition of the thumbnail render, and the region of definition of the node
// outside a preview (the Viewer's) stays the ordinary one
TEST_F(OfxThumbnailRender, PreviewRendersTheThumbnailRegionOfDefinition)
{
    NodePtr node = createNode();
    ASSERT_TRUE(node);
    int red = -1;
    ASSERT_TRUE( makePreview(node, 1., &red) );
    EXPECT_EQ(32, NatronTestPlugin::counter("Thumbnail.renderWindowX2"));
    EXPECT_EQ(32, NatronTestPlugin::counter("Thumbnail.renderWindowY2"));
    EXPECT_EQ(64., ordinaryRoDWidth(node));
}

// A preview after the ordinary region of definition is known still asks for the region of definition of the thumbnail
TEST_F(OfxThumbnailRender, PreviewAfterOrdinaryRegionOfDefinition)
{
    NodePtr node = createNode();
    ASSERT_TRUE(node);
    EXPECT_EQ(64., ordinaryRoDWidth(node));
    int red = -1;
    ASSERT_TRUE( makePreview(node, 1., &red) );
    EXPECT_EQ(32, NatronTestPlugin::counter("Thumbnail.renderWindowX2"));
}

// An ordinary render is not a thumbnail render, and doesn't get the image of a preview from the cache
TEST_F(OfxThumbnailRender, OrdinaryRenderAfterPreview)
{
    NodePtr node = createNode();
    ASSERT_TRUE(node);
    int red = -1;
    ASSERT_TRUE( makePreview(node, 1., &red) );
    EXPECT_EQ(0.75f, renderedValue(node));
    // also inside the region of definition of the thumbnail render, (0,0)-(32,32), where a cached thumbnail image
    // would cover the ordinary render
    EXPECT_EQ( 0.75f, renderedValue(node, 1., 16, 16) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.renderOrdinary"), 1);
}

// A preview after an ordinary render still renders a thumbnail: it doesn't get the ordinary image from the cache
TEST_F(OfxThumbnailRender, PreviewAfterOrdinaryRender)
{
    NodePtr node = createNode();
    ASSERT_TRUE(node);
    EXPECT_EQ(0.75f, renderedValue(node));
    EXPECT_EQ(0, NatronTestPlugin::counter("Thumbnail.renderThumbnail"));
    int red = -1;
    ASSERT_TRUE( makePreview(node, 1., &red) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.renderThumbnail"), 1);
    EXPECT_EQ(previewRed(node, 0.25f), red);
    // and the ordinary image is still the ordinary one
    EXPECT_EQ(0.75f, renderedValue(node));
}

// Only the previewed node renders a thumbnail: the nodes upstream render the ordinary images of its inputs. Its
// identity in a thumbnail render is not the identity of its ordinary renders (the actions cache).
TEST_F(OfxThumbnailRender, OnlyThePreviewedNodeIsAThumbnail)
{
    NodePtr upstream = createNode();
    NodePtr node = createNode();
    ASSERT_TRUE(upstream);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->connectInput(upstream, 0) );
    int red = -1;
    ASSERT_TRUE( makePreview(node, 1., &red) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.isIdentityThumbnail"), 1);
    // node is an identity on upstream, whose render is ordinary
    EXPECT_EQ(0, NatronTestPlugin::counter("Thumbnail.renderThumbnail"));
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.renderOrdinary"), 1);
    EXPECT_EQ(previewRed(node, 0.75f), red);
    // the ordinary render of node is not an identity
    EXPECT_EQ(0.5f, renderedValue(node));
}

// With its Source connected (at time 2, where it is not an identity), the previewed node gets "true" in its regions of
// interest and frames needed too, and the render upstream follows its thumbnail frames needed: only the render time
TEST_F(OfxThumbnailRender, ThumbnailRenderWithSource)
{
    NodePtr upstream = createNode();
    NodePtr node = createNode();
    ASSERT_TRUE(upstream);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->connectInput(upstream, 0) );
    int red = -1;
    ASSERT_TRUE( makePreview(node, 2., &red) );
    EXPECT_EQ(previewRed(node, 0.25f), red);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.regionsOfInterestThumbnail"), 1);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.framesNeededThumbnail"), 1);
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.renderThumbnail"), 1);
    // upstream: one ordinary frame (2), not the two of an ordinary render of node (1 and 2)
    EXPECT_EQ(1, NatronTestPlugin::counter("Thumbnail.renderOrdinary"));
}

// The frames needed of a thumbnail render and those of an ordinary render are never taken one for the other from the
// actions cache, in either order
TEST_F(OfxThumbnailRender, FramesNeededAfterOrdinaryRender)
{
    NodePtr upstream = createNode();
    NodePtr node = createNode();
    ASSERT_TRUE(upstream);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->connectInput(upstream, 0) );
    EXPECT_EQ( 0.5f, renderedValue(node, 2.) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.framesNeededOrdinary"), 1);
    resetCounters();
    int red = -1;
    ASSERT_TRUE( makePreview(node, 2., &red) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.framesNeededThumbnail"), 1);
}

TEST_F(OfxThumbnailRender, OrdinaryFramesNeededAfterPreview)
{
    NodePtr upstream = createNode();
    NodePtr node = createNode();
    ASSERT_TRUE(upstream);
    ASSERT_TRUE(node);
    ASSERT_TRUE( node->connectInput(upstream, 0) );
    int red = -1;
    ASSERT_TRUE( makePreview(node, 2., &red) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.framesNeededThumbnail"), 1);
    resetCounters();
    EXPECT_EQ( 0.5f, renderedValue(node, 2.) );
    EXPECT_GE(NatronTestPlugin::counter("Thumbnail.framesNeededOrdinary"), 1);
}
