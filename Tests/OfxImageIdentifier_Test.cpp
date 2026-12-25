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

// kOfxImagePropUniqueIdentifier "allows a plug-in to differentiate between images ... If a user connects a different
// clip to the analysed input, or the image has changed in some way then the plugin can detect this via an identifier
// change" (ofxImageEffect.h). Natron gave the hash of the image's cache key, which doesn't depend on the mipmap level:
// the images of the same frame at two render scales had the same identifier, and so had the planes, the depths and the
// premultiplications of an image that the cache keeps under one key (#1913). The test plug-in is
// Tests/OfxTestPlugin/NatronTestPluginImageId.cpp; its Source is net.natron.test.FrameRange, a generator.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/Image.h"
#include "Engine/ImageKey.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/Node.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginImageId "net.natron.test.ImageId"
#define kNatronTestPluginFrameRange "net.natron.test.FrameRange"

NATRON_NAMESPACE_USING

// The same image fetched twice in a render action has the same identifier; the image of the same frame at another
// render scale has another one. (The render at scale 1/2 comes first: the one at scale 1 can't come from its cache.)
TEST(OfxImageIdentifier, DiffersBetweenRenderScales)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginImageId, kNatronTestPluginFrameRange }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr source = nodes.create(kNatronTestPluginFrameRange);
    NodePtr node = nodes.create(kNatronTestPluginImageId);
    ASSERT_TRUE(source && node);
    ASSERT_TRUE( node->connectInput(source, 0) );

    const int changed = NatronTestPlugin::counter("ImageId.changed");
    int ids[2] = { 0, 0 };
    for (unsigned int level : { 1u, 0u }) {
        SCOPED_TRACE(level);
        const std::string name = "ImageId.level" + std::to_string(level);
        NatronTestPlugin::setCounter(name, 0);
        const int fetched = NatronTestPlugin::counter("ImageId.fetched");
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(node, 12., true, AbortableRenderInfoPtr(), nullptr, 0, true, false, level) ) );
        ASSERT_EQ( fetched + 1, NatronTestPlugin::counter("ImageId.fetched") );
        ids[level] = NatronTestPlugin::counter(name);
        EXPECT_NE(0, ids[level]);
    }
    EXPECT_EQ( changed, NatronTestPlugin::counter("ImageId.changed") );
    EXPECT_NE(ids[0], ids[1]);
}

namespace {
// an image of key, with this plane, depth and premultiplication, as the cache keeps them under one key
ImagePtr
imageOf(const ImageKey& key,
        const ImagePlaneDesc& plane,
        ImageBitDepthEnum depth,
        ImagePremultiplicationEnum premult)
{
    const RectD rod(0., 0., 16., 16.);
    const RectI bounds = rod.toPixelEnclosing(0, 1.);
    ImagePtr image = std::make_shared<Image>( key, Image::makeParams(rod, bounds, 1., 0, false, plane, depth, premult,
                                                                     eImageFieldingOrderNone, eStorageModeRAM) );

    image->allocateMemory();

    return image;
}

// the kOfxImagePropUniqueIdentifier that a plug-in gets for image
std::string
identifierOf(const ImagePtr& image)
{
    const RectI bounds = image->getBounds();
    OfxImage ofxImage(OfxClipInstance::RenderActionDataPtr(), image, OfxImageCommon::eAccessRead, bounds,
                      Transform::Matrix3x3Ptr(), 0, kOfxImageComponentRGBA, 4, 1.);

    return ofxImage.getStringProperty(kOfxImagePropUniqueIdentifier);
}
} // anonymous namespace

// The images that the cache keeps under one key (node, time, view: the planes, depths and premultiplications of one
// render) have different identifiers; the same image has the same identifier each time.
TEST(OfxImageIdentifier, DiffersBetweenPlanesDepthsAndPremultiplications)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    const ImageKey key( node.get(), 0x1913191319131913ULL, false, 1., ViewIdx(0), 1., false, false, false );
    const std::vector<std::string> channels = { "X", "Y" };
    const ImagePlaneDesc layer("testLayer", "testLayer", "XY", channels);
    const ImagePlaneDesc rgba = ImagePlaneDesc::getRGBAComponents();
    const ImagePtr images[] = {
        imageOf(key, rgba, eImageBitDepthFloat, eImagePremultiplicationPremultiplied),
        imageOf(key, layer, eImageBitDepthFloat, eImagePremultiplicationPremultiplied),
        imageOf(key, rgba, eImageBitDepthByte, eImagePremultiplicationPremultiplied),
        imageOf(key, rgba, eImageBitDepthFloat, eImagePremultiplicationUnPremultiplied),
    };
    std::vector<std::string> ids;
    for (const ImagePtr& image : images) {
        ASSERT_TRUE( bool(image) );
        ids.push_back( identifierOf(image) );
        EXPECT_FALSE( ids.back().empty() );
        EXPECT_EQ( ids.back(), identifierOf(image) ) << "the same image";
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
        for (std::size_t j = i + 1; j < ids.size(); ++j) {
            EXPECT_NE(ids[i], ids[j]) << "images " << i << " and " << j;
        }
    }
}
