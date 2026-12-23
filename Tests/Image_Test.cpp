/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <future>
#include <list>
#include <memory>
#include <vector>
#include <gtest/gtest.h>

#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_USING

TEST(BitmapTest,
     SimpleRect)
{
    RectI rod(0, 0, 100, 100);
    Bitmap bm(rod);

    ///assert that the union of all the non rendered rects is the rod
    std::list<RectI> nonRenderedRects;

    bm.minimalNonMarkedRects(rod, nonRenderedRects);
    RectI nonRenderedRectsUnion;

    for (std::list<RectI>::iterator it = nonRenderedRects.begin(); it != nonRenderedRects.end(); ++it) {
        nonRenderedRectsUnion.merge(*it);
    }

    ASSERT_TRUE(rod == nonRenderedRectsUnion);

    ///assert that the "underlying" bitmap is clean
    const char* map = bm.getBitmap();
    ASSERT_TRUE( !std::memchr( map, 1, rod.area() ) );
    ASSERT_TRUE( bm.isNonMarked(rod) );

    RectI halfRoD(0, 0, 100, 50);
    bm.markForRendered(halfRoD);

    ///assert that non of the rendered rects interesect the non rendered half
    RectI nonRenderedHalf(0, 50, 100, 100);
    nonRenderedRects.clear();
    bm.minimalNonMarkedRects(rod, nonRenderedRects);
    for (std::list<RectI>::iterator it = nonRenderedRects.begin(); it != nonRenderedRects.end(); ++it) {
        ASSERT_TRUE( (*it).intersects(nonRenderedHalf) );
    }


    ///assert that the underlying bitmap is marked as expected
    const char* start = map;

    ///check that there are only ones in the rendered half
    ASSERT_TRUE( !memchr( start, 0, halfRoD.area() ) );

    ///check that there are only 0s in the non rendered half
    start = map + halfRoD.area();
    ASSERT_TRUE( !memchr( start, 1, halfRoD.area() ) );

    ///mark for renderer the other half of the rod
    bm.markForRendered(nonRenderedHalf);

    ///assert that the bm is rendered totally
    nonRenderedRects.clear();
    bm.minimalNonMarkedRects(rod, nonRenderedRects);
    ASSERT_TRUE( nonRenderedRects.empty() );
    ASSERT_TRUE( !memchr( map, 0, rod.area() ) );

    ///More complex example where A,B,C,D are not rendered check that both trimap & bitmap yield the same result
    // BBBBBBBBBBBBBB
    // BBBBBBBBBBBBBB
    // CXXXXXXXXXXDDD
    // CXXXXXXXXXXDDD
    // CXXXXXXXXXXDDD
    // CXXXXXXXXXXDDD
    // AAAAAAAAAAAAAA
    bm.clear(rod);

    RectI xBox(20, 20, 80, 80);
    bm.markForRendered(xBox);
    nonRenderedRects.clear();
    bm.minimalNonMarkedRects(rod, nonRenderedRects);
    EXPECT_TRUE(nonRenderedRects.size() == 4);
    nonRenderedRects.clear();
    bool beingRenderedElseWhere = false;
    bm.minimalNonMarkedRects_trimap(rod, nonRenderedRects, &beingRenderedElseWhere);
    EXPECT_TRUE(nonRenderedRects.size() == 4);
    ASSERT_TRUE(beingRenderedElseWhere == false);

    nonRenderedRects.clear();
    //Mark the A rectangle as being rendered
    RectI aBox(0, 0, 20, 20);
    bm.markForRendering(aBox);
    bm.minimalNonMarkedRects_trimap(rod, nonRenderedRects, &beingRenderedElseWhere);
    ASSERT_TRUE(beingRenderedElseWhere == true);
    EXPECT_TRUE(nonRenderedRects.size() == 3);
} // TEST

TEST(ImageKeyTest, Equality) {
    srand(2000);
    // coverity[dont_call]
    int randomHashKey1 = rand();
    SequenceTime time1 = 0;
    ViewIdx view1(0);
    double pa1 = 1.;
    ImageKey key1(0, randomHashKey1, false, time1, view1, pa1, false, false, false);
    U64 keyHash1 = key1.getHash();


    ///make a second ImageKey equal to the first
    int randomHashKey2 = randomHashKey1;
    SequenceTime time2 = time1;
    ViewIdx view2(view1);
    double pa2 = pa1;
    ImageKey key2(0, randomHashKey2, false, time2, view2, pa2, false, false, false);
    U64 keyHash2 = key2.getHash();
    ASSERT_TRUE(keyHash1 == keyHash2);
}

TEST(ImageKeyTest, Difference) {
    srand(2000);
    // coverity[dont_call]
    int randomHashKey1 = rand() % 100;
    SequenceTime time1 = 0;
    ViewIdx view1(0);
    double pa1 = 1.;
    ImageKey key1(0, randomHashKey1, false, time1, view1, pa1, false, false, false);
    U64 keyHash1 = key1.getHash();


    ///make a second ImageKey different to the first
    // coverity[dont_call]
    int randomHashKey2 = rand() % 1000  + 150;
    SequenceTime time2 = time1;
    ViewIdx view2(view1);
    double pa2 = pa1;
    ImageKey key2(0, randomHashKey2, false, time2, view2, pa2, false, false, false);
    U64 keyHash2 = key2.getHash();
    ASSERT_TRUE(keyHash1 != keyHash2);
}


// Fill img with a constant RGBA float value on its whole bounds.
static void
fillConstant(Image& img, float v)
{
    img.fill(img.getBounds(), v, v, v, v);
}

// Count the pixels of img inside rect that differ from v (all components).
static int
countDifferent(const Image& img, const RectI& rect, float v)
{
    int n = 0;
    Image::ReadAccess acc( &img );
    for (int y = rect.y1; y < rect.y2; ++y) {
        for (int x = rect.x1; x < rect.x2; ++x) {
            const float* p = (const float*)acc.pixelAt(x, y);
            for (int c = 0; c < 4; ++c) {
                if (p[c] != v) {
                    ++n;
                    break;
                }
            }
        }
    }
    return n;
}

// Bounds that start (or end) left of / below the origin, like the RoD of an
// AdjustRoD node that enlarges an image (see issue #623), at mipmap levels 1-3.
static std::vector<RectI>
negativeTestBounds()
{
    std::vector<RectI> ret;
    const int x1s[] = { -88, -87, -3, -2, -1, 0, 1 };
    const int x2s[] = { 64, 65, 67 };
    for (int x1 : x1s) {
        for (int x2 : x2s) {
            ret.push_back( RectI(x1, x1 - 5, x2, x2 + 3) );
        }
    }
    // entirely in the negative quadrant
    ret.push_back( RectI(-67, -45, -3, -2) );
    ret.push_back( RectI(-68, -46, -4, -1) );

    return ret;
}

TEST(ImageMipmapTest, DownscaleNegativeBounds)
{
    const std::vector<RectI> boundsList = negativeTestBounds();
    for (const RectI& bounds : boundsList) {
        const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
        Image src(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., eImageBitDepthFloat,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        fillConstant(src, 0.5f);
        for (unsigned int level = 1; level <= 3; ++level) {
            const RectI dstBounds = rod.toPixelEnclosing(level, 1.);
            ASSERT_EQ( dstBounds, bounds.downscalePowerOfTwoSmallestEnclosing(level) );
            Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, level, 1., eImageBitDepthFloat,
                      eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
            fillConstant(dst, -1.f);
            src.downscaleMipmap(rod, bounds, 0, level, false, &dst);
            // the roi is the whole RoD, so downscaleMipmap() computes every pixel of dstBounds, those across the
            // edges of the RoD too, from their source pixels inside the RoD (see Image.h): all are 0.5.
            EXPECT_EQ( 0, countDifferent(dst, dstBounds, 0.5f) )
                << "bounds=(" << bounds.x1 << "," << bounds.y1 << "," << bounds.x2 << "," << bounds.y2 << ") level=" << level;
        }
    }
}

TEST(ImageMipmapTest, UpscaleNegativeBounds)
{
    const std::vector<RectI> boundsList = negativeTestBounds();
    for (const RectI& fullBounds : boundsList) {
        const RectD rod( fullBounds.x1, fullBounds.y1, fullBounds.x2, fullBounds.y2 );
        for (unsigned int level = 1; level <= 3; ++level) {
            const RectI srcBounds = rod.toPixelEnclosing(level, 1.);
            Image src(ImagePlaneDesc::getRGBAComponents(), rod, srcBounds, level, 1., eImageBitDepthFloat,
                      eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
            fillConstant(src, 0.5f);
            // output covering the whole RoD, and outputs cropped on each side
            std::vector<RectI> dstBoundsList;
            dstBoundsList.push_back(fullBounds);
            dstBoundsList.push_back( RectI(fullBounds.x1 + 3, fullBounds.y1, fullBounds.x2, fullBounds.y2) );
            dstBoundsList.push_back( RectI(fullBounds.x1, fullBounds.y1 + 3, fullBounds.x2, fullBounds.y2) );
            dstBoundsList.push_back( RectI(fullBounds.x1, fullBounds.y1, fullBounds.x2 - 3, fullBounds.y2) );
            dstBoundsList.push_back( RectI(fullBounds.x1 + 5, fullBounds.y1 + 7, fullBounds.x2 - 3, fullBounds.y2 - 1) );
            for (const RectI& dstBounds : dstBoundsList) {
                Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, 0, 1., eImageBitDepthFloat,
                          eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
                fillConstant(dst, -1.f);
                src.upscaleMipmap(srcBounds, level, 0, &dst);
                EXPECT_EQ( 0, countDifferent(dst, dstBounds, 0.5f) )
                    << "rod=(" << fullBounds.x1 << "," << fullBounds.y1 << "," << fullBounds.x2 << "," << fullBounds.y2 << ")"
                    << " dst=(" << dstBounds.x1 << "," << dstBounds.y1 << "," << dstBounds.x2 << "," << dstBounds.y2 << ") level=" << level;
            }
        }
    }
}

// Downscaling an image that is one pixel wide or high goes through Image::halve1DImage().
// dst pixel p must be the average of the src pixels 2p and 2p+1, also when the image starts
// at an odd or negative coordinate.
static void
checkDownscale1D(bool column, int start, int other)
{
    const int len = 15;
    const RectI bounds = column ? RectI(other, start, other + 1, start + len) : RectI(start, other, start + len, other + 1);
    const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
    Image src(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., eImageBitDepthFloat,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
    for (int i = start; i < start + len; ++i) {
        const RectI pix = column ? RectI(other, i, other + 1, i + 1) : RectI(i, other, i + 1, other + 1);
        src.fill(pix, i, i, i, i);
    }
    const RectI dstBounds = bounds.downscalePowerOfTwoSmallestEnclosing(1);
    Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, 1, 1., eImageBitDepthFloat,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
    fillConstant(dst, -1.f);
    src.downscaleMipmap(rod, bounds, 0, 1, false, &dst);
    // the largest enclosed range along the long dimension (the pixels at its ends, across the edges of the RoD,
    // are checked by ImageMipmapTest.DownscaleOneRowComputesThePixelsAcrossTheEdgesOfTheRoD)
    const RectI enclosed = bounds.downscalePowerOfTwoLargestEnclosed(1);
    const int p1 = column ? enclosed.y1 : enclosed.x1;
    const int p2 = column ? enclosed.y2 : enclosed.x2;
    const int q = other >> 1;
    ASSERT_LT(p1, p2);
    Image::ReadAccess acc( &dst );
    for (int p = p1; p < p2; ++p) {
        const float* pix = (const float*)( column ? acc.pixelAt(q, p) : acc.pixelAt(p, q) );
        for (int c = 0; c < 4; ++c) {
            // average of the source pixels 2p and 2p+1
            EXPECT_EQ(2 * p + 0.5f, pix[c]) << "column=" << column << " start=" << start << " other=" << other << " p=" << p << " c=" << c;
        }
    }
}

TEST(ImageMipmapTest, DownscaleOneColumn)
{
    const int starts[] = { -4, -3, 0, 7 };
    const int others[] = { -3, 0, 7 };
    for (int start : starts) {
        for (int other : others) {
            checkDownscale1D(true, start, other);
        }
    }
}

TEST(ImageMipmapTest, DownscaleOneRow)
{
    const int starts[] = { -4, -3, 0, 7 };
    const int others[] = { -3, 0, 7 };
    for (int start : starts) {
        for (int other : others) {
            checkDownscale1D(false, start, other);
        }
    }
}

// Downscaling by several levels, where an intermediate level is 1x1, must not assert
// (halveRoIForDepth used to assert on a 1x1 RoI, and left the pixel unwritten in release).
TEST(ImageMipmapTest, DownscaleThrough1x1)
{
    // A single pixel stays the same at every level.
    {
        const RectI bounds(-3, 5, -2, 6);
        const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
        Image src(ImagePlaneDesc::getRGBComponents(), rod, bounds, 0, 1., eImageBitDepthByte,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        src.fill(bounds, 0.4, 0.4, 0.4, 1.);
        const RectI dstBounds = bounds.downscalePowerOfTwoSmallestEnclosing(3);
        ASSERT_EQ( 1, dstBounds.area() );
        Image dst(ImagePlaneDesc::getRGBComponents(), rod, dstBounds, 3, 1., eImageBitDepthByte,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        dst.fill(dstBounds, 1., 1., 1., 1.);
        src.downscaleMipmap(rod, bounds, 0, 3, false, &dst);
        Image::ReadAccess sacc( &src );
        Image::ReadAccess dacc( &dst );
        const unsigned char* s = (const unsigned char*)sacc.pixelAt(bounds.x1, bounds.y1);
        const unsigned char* d = (const unsigned char*)dacc.pixelAt(dstBounds.x1, dstBounds.y1);
        for (int c = 0; c < 3; ++c) {
            EXPECT_EQ(s[c], d[c]) << "c=" << c;
        }
    }
    // Reviewer's case: 4x2 at level 1 downscaled to level 5 goes through a 1x1 level.
    // The result is outside the largest enclosed rectangle, so only check that it runs.
    {
        const RectI bounds(-13, 8, -9, 10);
        const RectD rod = bounds.toCanonical_noClipping(1, 1.);
        Image src(ImagePlaneDesc::getRGBComponents(), rod, bounds, 1, 1., eImageBitDepthByte,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        src.fill(bounds, 0.4, 0.4, 0.4, 1.);
        const RectI dstBounds = bounds.downscalePowerOfTwoSmallestEnclosing(4);
        Image dst(ImagePlaneDesc::getRGBComponents(), rod, dstBounds, 5, 1., eImageBitDepthByte,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        src.downscaleMipmap(rod, bounds, 1, 5, false, &dst);
    }
}

// Count the pixels of img inside rect that are equal to v (all components).
static int
countEqual(const Image& img, const RectI& rect, float v)
{
    return rect.area() - countDifferent(img, rect, v);
}

// The output covers the whole RoD, but the source only covers part of it (e.g. an image that
// was only rendered in part of its RoD, or a roto stroke that extends left of the previous RoD).
// Pixels outside the upscaled source must not be written.
TEST(ImageMipmapTest, UpscaleIntoLargerOutput)
{
    const RectD rod(-40, -30, 40, 30);
    const RectI srcBoundsList[] = {
        RectI(2, 1, 10, 8),   // top-right of the RoD
        RectI(-3, -2, 10, 8), // top-right, starting left of / below the origin
        RectI(-7, -8, 4, 3),  // bottom-left
        RectI(-4, -3, 5, 4),  // center
    };
    const unsigned int level = 2;
    const RectI dstBounds = rod.toPixelEnclosing(0, 1.);
    for (const RectI& srcBounds : srcBoundsList) {
        Image src(ImagePlaneDesc::getRGBAComponents(), rod, srcBounds, level, 1., eImageBitDepthFloat,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        fillConstant(src, 0.5f);
        Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, 0, 1., eImageBitDepthFloat,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        fillConstant(dst, -1.f);
        src.upscaleMipmap(srcBounds, level, 0, &dst);
        const RectI covered = srcBounds.upscalePowerOfTwo(level).intersect(dstBounds);
        ASSERT_FALSE( covered.isNull() );
        EXPECT_EQ( 0, countDifferent(dst, covered, 0.5f) )
            << "src=(" << srcBounds.x1 << "," << srcBounds.y1 << "," << srcBounds.x2 << "," << srcBounds.y2 << ")";
        // everything else is still the sentinel
        EXPECT_EQ( dstBounds.area() - covered.area(), countEqual(dst, dstBounds, -1.f) )
            << "src=(" << srcBounds.x1 << "," << srcBounds.y1 << "," << srcBounds.x2 << "," << srcBounds.y2 << ")";
    }
}

// The pixel at (x, y) of a 4-component float image
static const float*
floatPixel(const Image::ReadAccess& acc,
           int x,
           int y)
{
    return reinterpret_cast<const float*>( acc.pixelAt(x, y) );
}

// Whether the pixel at (x, y) of img is marked rendered in its bitmap
static bool
isRendered(const Image& img,
           int x,
           int y)
{
    std::list<RectI> rest;
    img.getRestToRender(RectI(x, y, x + 1, y + 1), rest);

    return rest.empty();
}

// #2595: downscaling the whole RoD computes every pixel of the coarser RoD, including those that straddle its edges
// when its size or its origin is odd, as the average of their source pixels inside the RoD (the image is not
// defined outside it), and marks them rendered. Before, those pixels were neither computed nor marked rendered, and
// an image served from a finer level of the cache was rendered again along its edges, with the graph above it.
// An opaque image stays opaque (alpha 1 at the edges, not averaged with black).
TEST(ImageMipmapTest, DownscaleComputesThePixelsAcrossTheEdgesOfTheRoD)
{
    const RectI boundsList[] = {
        RectI(0, 0, 201, 101),
        RectI(-3, -5, 14, 8),
        RectI(1, 2, 18, 17),
    };
    unsigned int seed = 2595;
    for (const RectI& bounds : boundsList) {
        const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
        Image src(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., eImageBitDepthFloat,
                  eImagePremultiplicationOpaque, eImageFieldingOrderNone, true);
        {
            Image::WriteAccess acc( &src );
            for (int y = bounds.y1; y < bounds.y2; ++y) {
                float* p = reinterpret_cast<float*>( acc.pixelAt(bounds.x1, y) );
                for (int x = bounds.x1; x < bounds.x2; ++x, p += 4) {
                    for (int c = 0; c < 3; ++c) {
                        seed = seed * 1103515245u + 12345u;
                        p[c] = ( (seed >> 16) % 1001 ) / 1000.f;
                    }
                    p[3] = 1.f;
                }
            }
        }
        src.markForRendered(bounds);
        for (unsigned int level = 1; level <= 3; ++level) {
            const RectI dstBounds = rod.toPixelEnclosing(level, 1.);
            Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, level, 1., eImageBitDepthFloat,
                      eImagePremultiplicationOpaque, eImageFieldingOrderNone, true);
            fillConstant(dst, -1.f);
            src.downscaleMipmap(rod, bounds, 0, level, true, &dst);
            Image::ReadAccess sacc( &src );
            Image::ReadAccess dacc( &dst );
            const int scale = 1 << level;
            for (int y = dstBounds.y1; y < dstBounds.y2; ++y) {
                for (int x = dstBounds.x1; x < dstBounds.x2; ++x) {
                    const float* d = floatPixel(dacc, x, y);
                    EXPECT_TRUE( isRendered(dst, x, y) ) << "level " << level << " (" << x << "," << y << ")";
                    EXPECT_EQ(1.f, d[3]) << "level " << level << " (" << x << "," << y << ")";
                    // at level 1, the exact mean of the source pixels inside the RoD (at more levels, the weights
                    // are not equal along the edges, see Image::downscaleMipmap())
                    const RectI covered = RectI(x * scale, y * scale, (x + 1) * scale, (y + 1) * scale).intersect(bounds);
                    ASSERT_FALSE( covered.isNull() );
                    for (int c = 0; c < 3; ++c) {
                        double sum = 0.;
                        float lo = 1.f, hi = 0.f;
                        for (int sy = covered.y1; sy < covered.y2; ++sy) {
                            for (int sx = covered.x1; sx < covered.x2; ++sx) {
                                const float v = floatPixel(sacc, sx, sy)[c];
                                sum += v;
                                lo = std::min(lo, v);
                                hi = std::max(hi, v);
                            }
                        }
                        if (level == 1) {
                            EXPECT_NEAR(sum / covered.area(), d[c], 1e-6) << "(" << x << "," << y << ") c=" << c;
                        } else {
                            // a weighted mean of these pixels
                            EXPECT_GE(d[c], lo - 1e-6f) << "level " << level << " (" << x << "," << y << ") c=" << c;
                            EXPECT_LE(d[c], hi + 1e-6f) << "level " << level << " (" << x << "," << y << ") c=" << c;
                        }
                    }
                }
            }
        }
    }
}

// #2595: where the image stops inside its RoD (it was only rendered in part of it), the pixels across that edge are
// not marked rendered (they need source pixels that the image does not have), so that they are rendered; across the
// edges of the RoD they are computed and marked rendered.
TEST(ImageMipmapTest, DownscaleDoesNotComputeMissingPixelsInsideTheRoD)
{
    const RectD rod(0., 0., 21., 11.);
    // stops at x = 17 (odd) inside the RoD; reaches the RoD at x = 0 and on y
    const RectI bounds(0, 0, 17, 11);
    Image src(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., eImageBitDepthFloat,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
    fillConstant(src, 0.5f);
    src.markForRendered(bounds);
    const RectI dstBounds = rod.toPixelEnclosing(1, 1.);
    ASSERT_EQ( RectI(0, 0, 11, 6), dstBounds );
    Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, 1, 1., eImageBitDepthFloat,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
    fillConstant(dst, -1.f);
    src.downscaleMipmap(rod, bounds, 0, 1, true, &dst);
    // x < 8: computed, with the top row (y = 5, from the source row 10 only, at the edge of the RoD)
    const RectI computed(0, 0, 8, 6);
    EXPECT_EQ( 0, countDifferent(dst, computed, 0.5f) );
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 8; ++x) {
            EXPECT_TRUE( isRendered(dst, x, y) ) << "(" << x << "," << y << ")";
        }
        // x = 8 covers the source columns 16 and 17, and the image has no column 17
        EXPECT_FALSE( isRendered(dst, 8, y) ) << "y=" << y;
    }

    // The same across the short side of thin images inside a larger RoD (Image::halve1DImage() and the 1x1 case of
    // Image::halveRoIForDepth(), reached directly or at an intermediate level): a row, a column, a pixel, and a strip
    // 4 pixels high that is 1 pixel high at level 2, at an odd position. Their coarse pixels across that side need
    // source pixels that the image does not have: they are not marked rendered.
    struct ThinCase
    {
        RectI bounds;
        unsigned int level;
    };
    const ThinCase thinCases[] = {
        { RectI(2, 5, 19, 6), 1 }, // a row at an odd y: level-1 row 2 needs the rows 4 and 5
        { RectI(5, 2, 6, 9), 1 }, // a column at an odd x
        { RectI(5, 5, 6, 6), 1 }, // a pixel
        { RectI(2, 4, 19, 8), 3 }, // rows 4-7: level-2 row 1 is 1 row high, level-3 row 0 needs the rows 0-7
    };
    const RectD bigRoD(0., 0., 21., 11.);
    for (const ThinCase& thin : thinCases) {
        Image thinSrc(ImagePlaneDesc::getRGBAComponents(), bigRoD, thin.bounds, 0, 1., eImageBitDepthFloat,
                      eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
        fillConstant(thinSrc, 0.5f);
        thinSrc.markForRendered(thin.bounds);
        const RectI thinDstBounds = thin.bounds.downscalePowerOfTwoSmallestEnclosing(thin.level);
        Image thinDst(ImagePlaneDesc::getRGBAComponents(), bigRoD, thinDstBounds, thin.level, 1., eImageBitDepthFloat,
                      eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
        thinSrc.downscaleMipmap(bigRoD, thin.bounds, 0, thin.level, true, &thinDst);
        for (int y = thinDstBounds.y1; y < thinDstBounds.y2; ++y) {
            for (int x = thinDstBounds.x1; x < thinDstBounds.x2; ++x) {
                EXPECT_FALSE( isRendered(thinDst, x, y) ) << "bounds=(" << thin.bounds.x1 << "," << thin.bounds.y1 << ","
                                                          << thin.bounds.x2 << "," << thin.bounds.y2 << ") level "
                                                          << thin.level << " (" << x << "," << y << ")";
            }
        }
    }
    // a row at the top edge of the RoD (y = 10): its partner row 11 is outside the RoD, so it is complete
    {
        const RectI rowBounds(0, 10, 21, 11);
        Image rowSrc(ImagePlaneDesc::getRGBAComponents(), bigRoD, rowBounds, 0, 1., eImageBitDepthFloat,
                     eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
        fillConstant(rowSrc, 0.5f);
        rowSrc.markForRendered(rowBounds);
        const RectI rowDstBounds = rowBounds.downscalePowerOfTwoSmallestEnclosing(1);
        Image rowDst(ImagePlaneDesc::getRGBAComponents(), bigRoD, rowDstBounds, 1, 1., eImageBitDepthFloat,
                     eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
        rowSrc.downscaleMipmap(bigRoD, rowBounds, 0, 1, true, &rowDst);
        for (int x = rowDstBounds.x1; x < rowDstBounds.x2; ++x) {
            EXPECT_TRUE( isRendered(rowDst, x, 5) ) << "x=" << x;
        }
    }
}

// The same for a row (Image::halve1DImage()): the pixels at both ends of a row that starts and ends at odd
// coordinates, at the edges of the RoD, are the source pixels they cover inside the RoD, and are marked rendered.
TEST(ImageMipmapTest, DownscaleOneRowComputesThePixelsAcrossTheEdgesOfTheRoD)
{
    const RectI bounds(3, 7, 17, 8);
    const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
    Image src(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., eImageBitDepthFloat,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
    for (int x = bounds.x1; x < bounds.x2; ++x) {
        src.fill(RectI(x, bounds.y1, x + 1, bounds.y2), x, x, x, x);
    }
    src.markForRendered(bounds);
    const RectI dstBounds = rod.toPixelEnclosing(1, 1.);
    ASSERT_EQ( RectI(1, 3, 9, 4), dstBounds );
    Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, 1, 1., eImageBitDepthFloat,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true);
    fillConstant(dst, -1.f);
    src.downscaleMipmap(rod, bounds, 0, 1, true, &dst);
    Image::ReadAccess acc( &dst );
    for (int x = dstBounds.x1; x < dstBounds.x2; ++x) {
        // x = 1 covers the source pixel 3 only (2 is outside the RoD), x = 8 the pixel 16 only (17 is outside),
        // the others the pixels 2x and 2x + 1
        const float expected = (x == 1) ? 3.f : (x == 8) ? 16.f : (2 * x + 0.5f);
        EXPECT_EQ(expected, floatPixel(acc, x, 3)[0]) << "x=" << x;
        EXPECT_TRUE( isRendered(dst, x, 3) ) << "x=" << x;
    }
}

// Fill a 4-component image with pseudo-random integer codes in [0, maxValue].
template <typename PIX>
static void
fillCodes(Image& img, int maxValue, unsigned int seed)
{
    const RectI& b = img.getBounds();
    Image::WriteAccess acc( &img );
    for (int y = b.y1; y < b.y2; ++y) {
        PIX* p = (PIX*)acc.pixelAt(b.x1, y);
        for (int i = 0; i < b.width() * 4; ++i) {
            seed = seed * 1103515245u + 12345u;
            p[i] = PIX( (seed >> 16) % (unsigned int)(maxValue + 1) );
        }
    }
}

// Downscale an 8- or 16-bit RGBA image of random codes and compare each pixel with the exact mean
// of the source pixels it covers, computed here (issue #1549: "garbage stripes at mipmap level >= 1"
// for 8/16-bit images); the result may only differ by its rounding.
template <typename PIX>
static void
checkDownscaleIntegerDepth(ImageBitDepthEnum depth, int maxValue)
{
    // odd and even widths and heights, bounds starting at even, odd and negative coordinates,
    // and one row or column (Image::halve1DImage())
    std::vector<RectI> boundsList;
    const int x1s[] = { -3, 0, 1, 6 };
    const int widths[] = { 16, 17, 33 };
    for (int x1 : x1s) {
        for (int w : widths) {
            // heights 19, 20 and 36: at level 3, the largest enclosed rectangle is at least 1 pixel high
            boundsList.push_back( RectI(x1, 1 - x1, x1 + w, 1 - x1 + w + 3) );
        }
    }
    boundsList.push_back( RectI(3, 2, 40, 3) );
    boundsList.push_back( RectI(-5, 3, -4, 30) );
    // mean errors per level, pooled over all bounds (see below), for 2D images ([0]) and for rows and columns ([1])
    double sumError[2][4] = { { 0., 0., 0., 0. }, { 0., 0., 0., 0. } };
    int n[2][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
    unsigned int seed = 1549;
    for (const RectI& bounds : boundsList) {
        const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
        Image src(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., depth,
                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        fillCodes<PIX>(src, maxValue, seed);
        ++seed;
        const int is1D = (bounds.width() == 1) || (bounds.height() == 1);
        for (unsigned int level = 1; level <= 3; ++level) {
            const RectI dstBounds = bounds.downscalePowerOfTwoSmallestEnclosing(level);
            Image dst(ImagePlaneDesc::getRGBAComponents(), rod, dstBounds, level, 1., depth,
                      eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
            src.downscaleMipmap(rod, bounds, 0, level, false, &dst);
            // The roi is the whole RoD, so every pixel of dstBounds is computed, those across the edges of the RoD
            // from their source pixels inside it (see Image::downscaleMipmap()). At level 1 they are the exact mean
            // of those pixels, and they are checked; at more levels the weights of the source pixels along the edges
            // are not equal, so only the largest enclosed rectangle is checked there.
            // A row or column stays in the dst row or column that contains it. Set the coordinates one by one: for
            // a row or column, downscalePowerOfTwoLargestEnclosed() may return y2 < y1 (or x2 < x1), which the RectI
            // copy constructor asserts against.
            const int scale = 1 << level;
            RectI enclosed;
            if (level == 1) {
                enclosed = dstBounds;
            } else {
                enclosed.x1 = (bounds.width() == 1) ? (bounds.x1 >> level) : ( (bounds.x1 + scale - 1) >> level );
                enclosed.x2 = (bounds.width() == 1) ? (enclosed.x1 + 1) : (bounds.x2 >> level);
                enclosed.y1 = (bounds.height() == 1) ? (bounds.y1 >> level) : ( (bounds.y1 + scale - 1) >> level );
                enclosed.y2 = (bounds.height() == 1) ? (enclosed.y1 + 1) : (bounds.y2 >> level);
            }
            ASSERT_FALSE( enclosed.isNull() );
            Image::ReadAccess sacc( &src );
            Image::ReadAccess dacc( &dst );
            double maxError = 0.;
            for (int y = enclosed.y1; y < enclosed.y2; ++y) {
                // the source pixels covered by dst pixel (x, y), clipped to the source image (its RoD)
                const int sy1 = std::max(bounds.y1, y * scale);
                const int sy2 = std::min(bounds.y2, (y + 1) * scale);
                for (int x = enclosed.x1; x < enclosed.x2; ++x) {
                    const int sx1 = std::max(bounds.x1, x * scale);
                    const int sx2 = std::min(bounds.x2, (x + 1) * scale);
                    const PIX* d = (const PIX*)dacc.pixelAt(x, y);
                    for (int c = 0; c < 4; ++c) {
                        double sum = 0.;
                        for (int sy = sy1; sy < sy2; ++sy) {
                            for (int sx = sx1; sx < sx2; ++sx) {
                                sum += ( (const PIX*)sacc.pixelAt(sx, sy) )[c];
                            }
                        }
                        const double e = double(d[c]) - sum / ( (sx2 - sx1) * (sy2 - sy1) );
                        maxError = std::max( maxError, std::abs(e) );
                        sumError[is1D][level] += e;
                        ++n[is1D][level];
                    }
                }
            }
            // each level rounds once, to the nearest value, so the error grows by at most 1/2 code per level
            // (truncating gives up to 3/4 code per level)
            EXPECT_LE(maxError, 0.5 * level) << "depth=" << (int)depth << " bounds=(" << bounds.x1 << "," << bounds.y1 << ","
                                             << bounds.x2 << "," << bounds.y2 << ") level=" << level;
        }
    }
    // The error is not biased towards black: truncating gives a mean error of -3/8 code per level for
    // 2D images (averages of 4 codes) and -1/4 for rows and columns (averages of 2 codes), rounding to
    // nearest with ties to even none.
    for (unsigned int level = 1; level <= 3; ++level) {
        ASSERT_GT(n[0][level], 0);
        ASSERT_GT(n[1][level], 0);
        EXPECT_LE(std::abs(sumError[0][level] / n[0][level]), 0.25 * level) << "2D depth=" << (int)depth << " level=" << level;
        EXPECT_LE(std::abs(sumError[1][level] / n[1][level]), 0.125 * level) << "1D depth=" << (int)depth << " level=" << level;
    }
}

TEST(ImageMipmapTest, DownscaleByteMatchesExactMean)
{
    checkDownscaleIntegerDepth<unsigned char>(eImageBitDepthByte, 255);
}

TEST(ImageMipmapTest, DownscaleShortMatchesExactMean)
{
    checkDownscaleIntegerDepth<unsigned short>(eImageBitDepthShort, 65535);
}

// An alpha-only image converted to RGB or RGBA (the host mapping an alpha-only input to the RGBA a plug-in asks for,
// e.g. Merge's A) has no colour: R, G and B are 0 and RGBA gets the alpha, as in the reference host. They were the
// alpha before, so an alpha-only Roto merged over a plate gave a white matte instead of a black one (#170). In the
// nodes of a project saved by Natron 2.5 or earlier, they are still the alpha (eAlphaToColorCopyAlpha, #2499).
template <typename PIX>
static void
checkAlphaConversion(ImageBitDepthEnum depth,
                     float maxValue,
                     AlphaToColorEnum alphaToColor)
{
    const RectI bounds(-2, -1, 6, 5);
    const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
    Image src(ImagePlaneDesc::getAlphaComponents(), rod, bounds, 0, 1., depth,
              eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
    const float alpha = 0.6f;
    src.fill(bounds, alpha, alpha, alpha, alpha);
    float expectedAlpha;
    {
        Image::ReadAccess srcAcc( &src );
        expectedAlpha = *(const PIX*)srcAcc.pixelAt(bounds.x1, bounds.y1) / maxValue; // alpha in the source depth
    }
    ASSERT_NEAR(alpha, expectedAlpha, 1. / 255);
    const ImagePlaneDesc dstComps[] = { ImagePlaneDesc::getRGBAComponents(), ImagePlaneDesc::getRGBComponents() };
    for (const ImagePlaneDesc& comps : dstComps) {
        const int nComps = comps.getNumComponents();
        Image dst(comps, rod, bounds, 0, 1., depth, eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, false);
        dst.fill(bounds, 1., 1., 1., 1.);
        src.convertToFormat(bounds, eViewerColorSpaceLinear, eViewerColorSpaceLinear, -1, false, false, alphaToColor, &dst);
        Image::ReadAccess acc( &dst );
        for (int y = bounds.y1; y < bounds.y2; ++y) {
            for (int x = bounds.x1; x < bounds.x2; ++x) {
                const PIX* p = (const PIX*)acc.pixelAt(x, y);
                for (int c = 0; c < 3; ++c) {
                    if (alphaToColor == eAlphaToColorCopyAlpha) {
                        ASSERT_NEAR(expectedAlpha, p[c] / maxValue, 1e-6) << "nComps=" << nComps << " channel " << c << " at (" << x << "," << y << ")";
                    } else {
                        ASSERT_EQ(0, p[c]) << "nComps=" << nComps << " channel " << c << " at (" << x << "," << y << ")";
                    }
                }
                if (nComps == 4) {
                    ASSERT_NEAR(expectedAlpha, p[3] / maxValue, 1e-6) << "alpha at (" << x << "," << y << ")";
                }
            }
        }
    }
}

TEST(ImageConvertTest, AlphaToColourIsBlackFloat)
{
    checkAlphaConversion<float>(eImageBitDepthFloat, 1.f, eAlphaToColorBlack);
}

TEST(ImageConvertTest, AlphaToColourCopiesAlphaFloat)
{
    checkAlphaConversion<float>(eImageBitDepthFloat, 1.f, eAlphaToColorCopyAlpha);
}

TEST(ImageConvertTest, AlphaToColourIsBlackByte)
{
    checkAlphaConversion<unsigned char>(eImageBitDepthByte, 255.f, eAlphaToColorBlack);
}

TEST(ImageConvertTest, AlphaToColourCopiesAlphaByte)
{
    checkAlphaConversion<unsigned char>(eImageBitDepthByte, 255.f, eAlphaToColorCopyAlpha);
}

TEST(ImageConvertTest, AlphaToColourIsBlackShort)
{
    checkAlphaConversion<unsigned short>(eImageBitDepthShort, 65535.f, eAlphaToColorBlack);
}

TEST(ImageConvertTest, AlphaToColourCopiesAlphaShort)
{
    checkAlphaConversion<unsigned short>(eImageBitDepthShort, 65535.f, eAlphaToColorCopyAlpha);
}

// A one-channel plane that isn't alpha (depth.Z) converted to RGBA, RGB or XY has its value in every channel, the alpha
// of RGBA included, as in Natron 2.5 and the reference host, also with a 0 alpha for RGB to RGBA (useAlpha0, the
// Roto background) and in a project saved by Natron 2.5 (eAlphaToColorCopyAlpha). Natron 2.6 made it black before
// #2554, as an alpha-only image.
template <typename PIX>
static void
checkOneChannelConversion(ImageBitDepthEnum depth,
                          float maxValue,
                          AlphaToColorEnum alphaToColor,
                          bool useAlpha0)
{
    const RectI bounds(-2, -1, 6, 5);
    const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
    const ImagePlaneDesc depthPlane( "depth", "depth", "Z", std::vector<std::string>(1, "Z") );
    ASSERT_FALSE( depthPlane.isAlphaOnly() );
    Image src(depthPlane, rod, bounds, 0, 1., depth, eImagePremultiplicationOpaque, eImageFieldingOrderNone, false);
    const float value = 0.6f;
    src.fill(bounds, value, value, value, value);
    float expected;
    {
        Image::ReadAccess srcAcc( &src );
        expected = *(const PIX*)srcAcc.pixelAt(bounds.x1, bounds.y1) / maxValue; // the value in the source depth
    }
    ASSERT_NEAR(value, expected, 1. / 255);
    const ImagePlaneDesc dstComps[] = {
        ImagePlaneDesc::getRGBAComponents(), ImagePlaneDesc::getRGBComponents(), ImagePlaneDesc::getXYComponents()
    };
    for (const ImagePlaneDesc& comps : dstComps) {
        const int nComps = comps.getNumComponents();
        Image dst(comps, rod, bounds, 0, 1., depth, eImagePremultiplicationOpaque, eImageFieldingOrderNone, false);
        dst.fill(bounds, 1., 1., 1., 1.);
        if (useAlpha0) {
            src.convertToFormatAlpha0(bounds, eViewerColorSpaceLinear, eViewerColorSpaceLinear, -1, false, false, alphaToColor, &dst);
        } else {
            src.convertToFormat(bounds, eViewerColorSpaceLinear, eViewerColorSpaceLinear, -1, false, false, alphaToColor, &dst);
        }
        Image::ReadAccess acc( &dst );
        for (int y = bounds.y1; y < bounds.y2; ++y) {
            for (int x = bounds.x1; x < bounds.x2; ++x) {
                const PIX* p = (const PIX*)acc.pixelAt(x, y);
                for (int c = 0; c < nComps; ++c) {
                    ASSERT_NEAR(expected, p[c] / maxValue, 1e-6) << "nComps=" << nComps << " channel " << c << " at (" << x << "," << y << ")";
                }
            }
        }
    }
}

TEST(ImageConvertTest, OneChannelToColourEveryChannelFloat)
{
    checkOneChannelConversion<float>(eImageBitDepthFloat, 1.f, eAlphaToColorBlack, false);
    checkOneChannelConversion<float>(eImageBitDepthFloat, 1.f, eAlphaToColorBlack, true);
    checkOneChannelConversion<float>(eImageBitDepthFloat, 1.f, eAlphaToColorCopyAlpha, false);
}

TEST(ImageConvertTest, OneChannelToColourEveryChannelByte)
{
    checkOneChannelConversion<unsigned char>(eImageBitDepthByte, 255.f, eAlphaToColorBlack, false);
    checkOneChannelConversion<unsigned char>(eImageBitDepthByte, 255.f, eAlphaToColorBlack, true);
    checkOneChannelConversion<unsigned char>(eImageBitDepthByte, 255.f, eAlphaToColorCopyAlpha, false);
}

TEST(ImageConvertTest, OneChannelToColourEveryChannelShort)
{
    checkOneChannelConversion<unsigned short>(eImageBitDepthShort, 65535.f, eAlphaToColorBlack, false);
    checkOneChannelConversion<unsigned short>(eImageBitDepthShort, 65535.f, eAlphaToColorBlack, true);
    checkOneChannelConversion<unsigned short>(eImageBitDepthShort, 65535.f, eAlphaToColorCopyAlpha, false);
}

// R, G and B of a one-channel plane that isn't alpha go through the colour-space conversion of RGB; its alpha
// doesn't: a float depth.Z of 0.6 converted from linear to an sRGB byte RGBA image gives sRGB(0.6) = 203 in R, G
// and B (dithered, so within 1) and 0.6 * 255 = 153 in the alpha
TEST(ImageConvertTest, OneChannelToColourColorSpace)
{
    const RectI bounds(0, 0, 8, 4);
    const RectD rod( bounds.x1, bounds.y1, bounds.x2, bounds.y2 );
    const ImagePlaneDesc depthPlane( "depth", "depth", "Z", std::vector<std::string>(1, "Z") );
    Image src(depthPlane, rod, bounds, 0, 1., eImageBitDepthFloat, eImagePremultiplicationOpaque, eImageFieldingOrderNone, false);
    src.fill(bounds, 0.6f, 0.6f, 0.6f, 0.6f);
    Image dst(ImagePlaneDesc::getRGBAComponents(), rod, bounds, 0, 1., eImageBitDepthByte, eImagePremultiplicationOpaque, eImageFieldingOrderNone, false);
    dst.fill(bounds, 0., 0., 0., 0.);
    src.convertToFormat(bounds, eViewerColorSpaceLinear, eViewerColorSpaceSRGB, -1, false, false, eAlphaToColorBlack, &dst);
    Image::ReadAccess acc( &dst );
    for (int y = bounds.y1; y < bounds.y2; ++y) {
        for (int x = bounds.x1; x < bounds.x2; ++x) {
            const unsigned char* p = (const unsigned char*)acc.pixelAt(x, y);
            for (int c = 0; c < 3; ++c) {
                ASSERT_NEAR(203, p[c], 1) << "channel " << c << " at (" << x << "," << y << ")";
            }
            ASSERT_EQ(153, p[3]) << "alpha at (" << x << "," << y << ")";
        }
    }
}

// Image::ensureBounds() with bounds that the image already contains returns at once, also while another thread reads
// the image (holds its ReadAccess, as a downstream render does while it waits for other renders): it doesn't wait for
// the write lock. Larger bounds grow the image once its readers are gone.
TEST(ImageEnsureBounds, ContainedBoundsDoNotWaitForTheReaders)
{
    ImagePtr img = std::make_shared<Image>( ImagePlaneDesc::getRGBAComponents(), RectD(0., 0., 64., 64.), RectI(0, 0, 64, 64), 0, 1.,
                                            eImageBitDepthFloat, eImagePremultiplicationPremultiplied, eImageFieldingOrderNone );
    std::future<bool> contained;
    {
        Image::ReadAccess reading = img->getReadRights();
        contained = std::async(std::launch::async, [img]() {
            return img->ensureBounds( RectI(8, 8, 32, 32) );
        });
        // the reader goes away after the wait in any case, so that a call that waits for it still returns
        EXPECT_EQ( std::future_status::ready, contained.wait_for( std::chrono::seconds(5) ) ) << "ensureBounds() waited for the reader";
    }
    EXPECT_FALSE( contained.get() );
    EXPECT_TRUE( img->ensureBounds( RectI(-16, 0, 64, 80) ) );
    EXPECT_TRUE( img->getBounds().contains( RectI(-16, 0, 64, 80) ) );
    EXPECT_TRUE( img->getBounds().contains( RectI(0, 0, 64, 64) ) );
}
