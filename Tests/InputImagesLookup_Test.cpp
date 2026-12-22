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

// A render looks up the images of a node first in the input images of the render (the images that the request pass
// rendered for the node being rendered, InputImagesMap), then in the cache
// (EffectInstance::getImageFromCacheAndConvertIfNeeded()). An ImageKey names a node's images, not one plane, so the
// lookup also checks the plane of each image (https://github.com/NatronGitHub/Natron/issues/2609):
// - when the input images hold images of the node, but none of the plane asked, or only another color plane with fewer
//   channels (its Alpha, converted for a mask input, when its RGBA is asked), the cache is looked up too, and when it
//   has nothing better than that Alpha, the Alpha is not taken: the node renders its RGBA. It wasn't: the node rendered
//   the plane again, into its cache entry, or the Alpha was converted up to RGBA. (Before an OfxImage
//   pinned its image instead of locking it, #2556, that render also waited for ever on the entry's lock when a
//   plug-in still held an image of it on that thread: a Write of all the layers behind an identity Blur of a layer.)
// - a plane converted to another plane (an identity node that returns its Source layer as its color plane,
//   EffectInstance::convertPlanesFormatsIfNeeded()) has a key of its own: it kept its source's key, so that a lookup
//   of the source's color plane in the input images took it, even on another input than the source's;
// - a conversion that keeps the plane (another depth, or another color plane: RGB to RGBA, RGBA to Alpha) keeps its
//   source's key, so that it is found among the input images (else a node whose output is not cached renders again),
//   and a lookup prefers the plane asked to another color plane of the node.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/ImageKey.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/MemoryPressure.h"
#include "Engine/Node.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// a cached image of key, plane and bounds, rendered and filled with value
ImagePtr
cachedImage(const ImageKey& key,
            const ImagePlaneDesc& plane,
            const RectD& rod,
            float value)
{
    const RectI bounds = rod.toPixelEnclosing(0, 1.);
    ImagePtr image;

    appPTR->getImageOrCreate(key, Image::makeParams(rod, bounds, 1., 0, false, plane, eImageBitDepthFloat,
                                                    eImagePremultiplicationPremultiplied, eImageFieldingOrderNone,
                                                    eStorageModeRAM), &image);
    if (!image) {
        return image;
    }
    image->allocateMemory();
    image->fill(bounds, value, value, value, value);
    image->markForRendered(bounds);

    return image;
}

// a 2-channel layer, as the "testLayer" of the EXR of headless.layers_asked_together
ImagePlaneDesc
testLayer()
{
    const std::vector<std::string> channels = { "X", "Y" };

    return ImagePlaneDesc("testLayer", "testLayer", "XY", channels);
}

// another 2-channel layer
ImagePlaneDesc
otherLayer()
{
    const std::vector<std::string> channels = { "U", "V" };

    return ImagePlaneDesc("otherLayer", "otherLayer", "UV", channels);
}

// the input of node whose label is label, -1 if none
int
inputNamed(const NodePtr& node,
           const std::string& label)
{
    for (int i = 0; i < node->getNInputs(); ++i) {
        if (node->getInputLabel(i) == label) {
            return i;
        }
    }

    return -1;
}

// a node of the test plug-ins, with an empty cache, whose cache entries are removed at the end
class InputImagesLookup
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE FINAL
    {
        appPTR->clearAllCaches();
        appPTR->waitForCacheThreads();
        if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
            GTEST_SKIP() << "the test plug-ins are missing";
        }
        _node = _nodes.create(kNatronTestPluginParams);
        ASSERT_TRUE( bool(_node) );
        _effect = _node->getEffectInstance();
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        appPTR->clearAllCaches();
    }

    NatronTest::ScopedMemoryPressure _keepAllRAM{eMemoryPressureLevelNormal};
    NatronTest::NodeScope _nodes;
    NodePtr _node;
    EffectInstancePtr _effect;
    const RectD _rod{0., 0., 16., 16.};
};
} // anonymous namespace

// The input images hold the node's color plane; the node's layer, asked, is in the cache (already rendered): the
// lookup finds it there, instead of nothing (the node would render it again into that entry).
TEST_F(InputImagesLookup, AnotherPlaneOfTheNodeIsLookedUpInTheCache)
{
    const ImageKey key( _node.get(), 0x2609260926092609ULL, false, 1., ViewIdx(0), 1., false, false, false );
    ImagePtr color = cachedImage(key, ImagePlaneDesc::getRGBAComponents(), _rod, 0.25f);
    ImagePtr layer = cachedImage(key, testLayer(), _rod, 0.75f);
    ASSERT_TRUE(color && layer);
    EffectInstance::InputImagesMap inputImages;
    inputImages[0].push_back(color);
    const RectI bounds = _rod.toPixelEnclosing(0, 1.);

    ImagePtr image;
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 testLayer(), inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(layer, image) << "the layer of the node, from the cache";

    // only the input images (lookupPersistentCache false): nothing, as before
    image.reset();
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 testLayer(), inputImages, RenderStatsPtr(), &image, false);
    EXPECT_FALSE( bool(image) );
}

// An identity node returns the node's layer converted to the color plane (convertPlanesFormatsIfNeeded()); that
// converted image is among the input images, on the input before the node's own color plane. A lookup of the node's
// color plane gets the node's color plane, not the converted layer: the converted image has a key of its own.
TEST_F(InputImagesLookup, AConvertedPlaneIsNotTakenForTheColorPlaneOfItsSource)
{
    const ImageKey key( _node.get(), 0x2609260926092610ULL, false, 1., ViewIdx(0), 1., false, false, false );
    const ImagePlaneDesc rgba = ImagePlaneDesc::getRGBAComponents();
    ImagePtr color = cachedImage(key, rgba, _rod, 0.25f);
    ImagePtr layer = cachedImage(key, testLayer(), _rod, 0.75f);
    ASSERT_TRUE(color && layer);
    const RectI bounds = _rod.toPixelEnclosing(0, 1.);
    ImagePtr converted = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), layer, bounds, rgba,
                                                                                eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                                eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(converted) );
    ASSERT_NE(layer, converted); // a conversion from 2 to 4 channels
    EXPECT_FALSE( converted->getKey() == key ) << "the converted layer has the key of its source";
    // the same conversion gives the same key (kOfxImagePropUniqueIdentifier is stable), another one another key
    ImagePtr again = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), layer, bounds, rgba,
                                                                            eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                            eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(again) );
    EXPECT_TRUE( again->getKey() == converted->getKey() );
    ImagePtr asRGB = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), layer, bounds,
                                                                            ImagePlaneDesc::getRGBComponents(),
                                                                            eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                            eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(asRGB) );
    EXPECT_FALSE( asRGB->getKey() == converted->getKey() );
    // another layer of the node, or another premultiplication: another image, another key
    ImagePtr other = cachedImage(key, otherLayer(), _rod, 0.5f);
    ASSERT_TRUE( bool(other) );
    ImagePtr otherConverted = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), other, bounds, rgba,
                                                                                     eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                                     eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(otherConverted) );
    EXPECT_FALSE( otherConverted->getKey() == converted->getKey() ) << "two layers of the node converted to RGBA";
    ImagePtr opaque = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), layer, bounds, rgba,
                                                                             eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                             eImagePremultiplicationOpaque, -1);
    ASSERT_TRUE( bool(opaque) );
    EXPECT_FALSE( opaque->getKey() == converted->getKey() ) << "another premultiplication";
    // the layer at another depth: the same plane of the node, the source's key
    ImagePtr layerShort = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), layer, bounds, testLayer(),
                                                                                 eImageBitDepthShort, false, eAlphaToColorBlack,
                                                                                 eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(layerShort) );
    ASSERT_NE(layer, layerShort); // a conversion from float to 16 bits
    EXPECT_TRUE( layerShort->getKey() == key ) << "a layer converted to another depth keeps its source's key";

    EffectInstance::InputImagesMap inputImages;
    inputImages[0].push_back(converted); // e.g. a Blur of size 0 whose Source layer is the layer
    inputImages[1].push_back(color); // the node itself
    ImagePtr image;
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 rgba, inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(color, image) << ( (image == converted) ? "the converted layer" : "another image" );

    // with only the converted layer among the input images, the color plane comes from the cache
    inputImages.erase(1);
    image.reset();
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 rgba, inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(color, image) << ( (image == converted) ? "the converted layer" : "another image" );
}

// The input images of a render hold a node's color plane converted to the planes that each input asked
// (renderRoI() returns them converted: RGBA to Alpha for a mask). Such a conversion keeps the node's key: a lookup of
// the node's color plane finds it there, also when the node's output is not in the cache (it is not cached), instead of
// nothing (the node would render again). When an input holds the plane asked, that one is preferred, on whichever input.
TEST_F(InputImagesLookup, AColorPlaneConvertedToAnotherColorPlaneIsFoundInTheInputImages)
{
    const ImageKey key( _node.get(), 0x2609260926092611ULL, false, 1., ViewIdx(0), 1., false, false, false );
    const ImagePlaneDesc rgba = ImagePlaneDesc::getRGBAComponents();
    const ImagePlaneDesc alpha = ImagePlaneDesc::getAlphaComponents();
    ImagePtr color = cachedImage(key, rgba, _rod, 0.25f);
    ASSERT_TRUE( bool(color) );
    const RectI bounds = _rod.toPixelEnclosing(0, 1.);
    ImagePtr asAlpha = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), color, bounds, alpha,
                                                                              eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                              eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(asAlpha) );
    ASSERT_NE(color, asAlpha);
    EXPECT_TRUE( asAlpha->getKey() == key ) << "a color plane converted to another color plane keeps its source's key";
    appPTR->clearAllCaches(); // the node's output is not cached
    appPTR->waitForCacheThreads();

    EffectInstance::InputImagesMap inputImages;
    inputImages[1].push_back(asAlpha); // the mask input
    ImagePtr image;
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 alpha, inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(asAlpha, image) << "the Alpha of the node, from the input images";

    // the node's RGBA on another input, after the mask in the lookup order: the RGBA, not the Alpha, for RGBA
    inputImages[0].push_back(asAlpha);
    inputImages[2].push_back(color);
    image.reset();
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 rgba, inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(color, image) << ( (image == asAlpha) ? "the Alpha converted for the mask" : "another image" );
}

// The input images hold only the node's Alpha (its RGBA converted for a mask input), and its RGBA is asked: a render
// would convert the Alpha up, a wrong RGBA. The lookup gets the RGBA from the cache; or the RGB in the cache, which has
// more channels than the Alpha; or, when the cache has neither, nothing, so that the node renders its RGBA (the node's
// own color plane, RGBA, has more channels than the Alpha: the Alpha is a conversion of its output).
TEST_F(InputImagesLookup, AnAlphaOnlyInputImageIsNotTakenForTheRGBA)
{
    const ImageKey key( _node.get(), 0x2609260926092612ULL, false, 1., ViewIdx(0), 1., false, false, false );
    const ImagePlaneDesc rgba = ImagePlaneDesc::getRGBAComponents();
    const ImagePlaneDesc rgb = ImagePlaneDesc::getRGBComponents();
    const ImagePlaneDesc alpha = ImagePlaneDesc::getAlphaComponents();
    ImagePlaneDesc ownPlane, ownPairedPlane;
    _effect->getMetadataComponents(-1, &ownPlane, &ownPairedPlane);
    ASSERT_EQ(4, ownPlane.getNumComponents()) << "the node's output is RGBA";
    ImagePtr color = cachedImage(key, rgba, _rod, 0.25f);
    ASSERT_TRUE( bool(color) );
    const RectI bounds = _rod.toPixelEnclosing(0, 1.);
    ImagePtr asAlpha = EffectInstance::convertPlanesFormatsIfNeededForTesting(_node->getApp(), color, bounds, alpha,
                                                                              eImageBitDepthFloat, false, eAlphaToColorBlack,
                                                                              eImagePremultiplicationPremultiplied, -1);
    ASSERT_TRUE( bool(asAlpha) );
    ASSERT_NE(color, asAlpha);
    ASSERT_TRUE( asAlpha->getKey() == key ) << "a color plane converted to another color plane keeps its source's key";

    EffectInstance::InputImagesMap inputImages;
    inputImages[1].push_back(asAlpha); // the mask input
    ImagePtr image;
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 rgba, inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(color, image) << ( (image == asAlpha) ? "the Alpha of the input images" : "another image" );

    // the cache has the node's RGB, not its RGBA: the RGB, which has more channels than the Alpha (the images are
    // released first: the cache keeps an entry that is still used)
    image.reset();
    color.reset();
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    ImagePtr asRGB = cachedImage(key, rgb, _rod, 0.5f);
    ASSERT_TRUE( bool(asRGB) );
    image.reset();
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 rgba, inputImages, RenderStatsPtr(), &image);
    EXPECT_EQ(asRGB, image) << ( (image == asAlpha) ? "the Alpha of the input images" : "another image" );

    // the cache has neither: nothing, so that the node renders its RGBA
    image.reset();
    asRGB.reset();
    appPTR->clearAllCaches();
    appPTR->waitForCacheThreads();
    _effect->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, key, 0, &bounds, &_rod, eImageBitDepthFloat,
                                                 rgba, inputImages, RenderStatsPtr(), &image);
    EXPECT_FALSE( bool(image) ) << ( (image == asAlpha) ? "the Alpha of the input images" : "another image" );
}

// An RGB generator whose output is not cached feeds the Source input of a node that supports only RGBA there and that
// fetches it: the request pass renders the generator once, converted to the components of the clip (RGB to RGBA), and
// the node's fetch gets that render from the input images of the render, without a second render of the generator.
TEST_F(InputImagesLookup, AnInputConvertedToItsClipComponentsIsRenderedOncePerFrame)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.RGBGenerator", "net.natron.test.Masked" }) ) {
        return;
    }
    NodePtr generator = _nodes.create("net.natron.test.RGBGenerator");
    NodePtr masked = _nodes.create("net.natron.test.Masked");
    ASSERT_TRUE(generator && masked);
    const int source = inputNamed(masked, "Source");
    ASSERT_GE(source, 0);
    ASSERT_TRUE( masked->connectInput(generator, source) );
    // RGBGenerator is frame varying: a linear graph doesn't cache its output (Node::shouldCacheOutput())
    ASSERT_FALSE( generator->shouldCacheOutput(generator->getEffectInstance()->isFrameVaryingOrAnimated_Recursive(), 1., ViewIdx(0), 1) )
            << "the generator's output is cached: the test can't see a second render";

    for (int frame = 1; frame <= 3; ++frame) {
        appPTR->clearAllCaches();
        appPTR->waitForCacheThreads();
        const int renders = NatronTestPlugin::counter("RGBGeneratorTest.render");
        const int images = NatronTestPlugin::counter("MaskedTest.SourceImage");
        const int noImage = NatronTestPlugin::counter("MaskedTest.SourceNoImage");
        EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(masked, frame) ) ) << "frame " << frame;
        EXPECT_EQ( images + 1, NatronTestPlugin::counter("MaskedTest.SourceImage") ) << "frame " << frame;
        EXPECT_EQ( noImage, NatronTestPlugin::counter("MaskedTest.SourceNoImage") ) << "frame " << frame;
        EXPECT_EQ( renders + 1, NatronTestPlugin::counter("RGBGeneratorTest.render") ) << "frame " << frame << ": renders of the generator";
    }
}
