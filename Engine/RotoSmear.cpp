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

#include "RotoSmear.h"

#include <algorithm> // copy, min, max
#include <cassert>
#include <cmath>
#include <stdexcept>
#include <vector>

#include <cairo/cairo.h>

#include "Engine/Node.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoContext.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

struct RotoSmearPrivate
{
    QMutex smearDataMutex;
    std::pair<Point, double> lastTickPoint, lastCur;
    double lastDistToNext;

    RotoSmearPrivate()
        : smearDataMutex()
        , lastTickPoint()
        , lastCur()
        , lastDistToNext(0)
    {
        lastCur.first.x = lastCur.first.y = std::numeric_limits<int>::min();
    }
};

RotoSmear::RotoSmear(NodePtr node)
    : EffectInstance(node)
    , _imp( new RotoSmearPrivate() )
{
    setSupportsRenderScaleMaybe(eSupportsYes);
}

RotoSmear::~RotoSmear()
{
}

void
RotoSmear::addAcceptedComponents(int /*inputNb*/,
                                 std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    comps->push_back( ImagePlaneDesc::getRGBComponents() );
    comps->push_back( ImagePlaneDesc::getXYComponents() );
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
}

void
RotoSmear::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
}

StatusEnum
RotoSmear::getRegionOfDefinition(U64 hash,
                                 double time,
                                 const RenderScale & scale,
                                 ViewIdx view,
                                 RectD* rod)
{
    StatusEnum st = EffectInstance::getRegionOfDefinition(hash, time, scale, view, rod);

    if (st == eStatusFailed) {
        // the RoD of the input failed: so does this one, as in RotoPaint::getRegionOfDefinition() (#2165)
        return st;
    }
    if (st != eStatusOK) {
        rod->x1 = rod->y1 = rod->x2 = rod->y2 = 0.;
    }

    RectD maskRod;
    NodePtr node = getNode();
    try {
        node->getPaintStrokeRoD(time, &maskRod);
    } catch (...) {
    }

    if ( rod->isNull() ) {
        *rod = maskRod;
    } else if ( !maskRod.isNull() ) {
        // a stroke without points has an empty RoD: merging it would add the origin (#2144)
        rod->merge(maskRod);
    }

    return eStatusOK;
}

bool
RotoSmear::isIdentity(double time,
                      const RenderScale & scale,
                      const RectI & roi,
                      ViewIdx view,
                      double* inputTime,
                      ViewIdx* inputView,
                      int* inputNb)
{
    *inputView = view;
    RectD maskRod;
    NodePtr node = getNode();
    node->getPaintStrokeRoD(time, &maskRod);

    const RectI maskPixelRod = maskRod.toPixelEnclosing(scale, getAspectRatio(-1));
    if ( !maskPixelRod.intersects(roi) ) {
        *inputTime = time;
        *inputNb = 0;

        return true;
    }

    return false;
}

// The fraction of the step between two dots by which the image under a dot moves. The offset is proportional to the
// step, so the total drag along a stroke does not depend on the brush spacing; with bilinear sampling, each dot is,
// to first order, a smudge that blends in the image under the previous dot with this strength. 0.5, sampled bilinearly,
// is the reference host's drag, measured on its renders of strokes over images whose values are x, y and an edge
// (#2612): brush sizes 8 to 33, hardness 0 to 1, opacity 0.5 and 1, spacings 0.05 to 0.33, horizontal and diagonal
// strokes; a model of these dots reproduces each render within an rms of 0.004. A stroke drags the colours under it by
// about half its brush size.
static const double kSmearDrag = 0.5;

// The mask of one dot of the smear, centred at center (in pixels), into mask (by rows from the bottom one); returns its
// bounds in the image. It is the dab of the other strokes, of that radius, hardness and opacity (#2469), or, for the
// strokes of a Natron 2.5 project, natron25Dot, the dot of Natron 2.5 ((brush size + 1) pixels wide, centred at half
// the brush size).
static RectI
renderSmearDotMask(const double radius,
                   const double hardness,
                   const double opacity,
                   const Point& center,
                   const CairoImageWrapper* natron25Dot,
                   const RectI& imageBounds,
                   std::vector<float>* mask)
{
    RectI dotBounds;

    if (natron25Dot) {
        const int maskWidth = cairo_image_surface_get_width(natron25Dot->cairoImg);
        const int maskHeight = cairo_image_surface_get_height(natron25Dot->cairoImg);
        const int maskStride = cairo_image_surface_get_stride(natron25Dot->cairoImg);
        const unsigned char* maskData = cairo_image_surface_get_data(natron25Dot->cairoImg);
        const int x1 = static_cast<int>( std::floor(center.x - (maskWidth - 1) / 2. + 0.5) );
        const int y1 = static_cast<int>( std::floor(center.y - (maskHeight - 1) / 2. + 0.5) );
        dotBounds = RectI(x1, y1, x1 + maskWidth, y1 + maskHeight).intersect(imageBounds);
        mask->assign(static_cast<std::size_t>( dotBounds.width() ) * dotBounds.height(), 0.f);
        for (int y = dotBounds.y1; y < dotBounds.y2; ++y) {
            for (int x = dotBounds.x1; x < dotBounds.x2; ++x) {
                (*mask)[static_cast<std::size_t>(y - dotBounds.y1) * dotBounds.width() + (x - dotBounds.x1)] =
                    Image::convertPixelDepth<unsigned char, float>(maskData[(y - y1) * maskStride + (x - x1)]);
            }
        }
    } else {
        dotBounds = RectI( static_cast<int>( std::floor(center.x - radius) ) - 1,
                           static_cast<int>( std::floor(center.y - radius) ) - 1,
                           static_cast<int>( std::ceil(center.x + radius) ) + 1,
                           static_cast<int>( std::ceil(center.y + radius) ) + 1 ).intersect(imageBounds);
        mask->assign(static_cast<std::size_t>( dotBounds.width() ) * dotBounds.height(), 0.f);
        if ( !dotBounds.isNull() ) {
            RotoContext::renderBrushDab(radius, hardness, opacity, center, dotBounds, mask);
        }
    }

    return dotBounds;
}

// Paints one dot of the smear: under mask (of bounds dotBounds, see renderSmearDotMask()), the image moves by offset
// (in pixels, sampled bilinearly: the offset is a fraction of a pixel for the usual brush spacings, #2396).
static void
renderSmearDot(const std::vector<float>& mask,
               const RectI& dotBounds,
               const Point& offset,
               const int nComps,
               const ImagePtr& outputImage)
{
    const RectI imageBounds = outputImage->getBounds();

    if ( dotBounds.isNull() ) {
        return;
    }
    const int maskWidth = dotBounds.width();
    // a copy of the image under the dot before it moves, one more pixel around for the interpolation
    const RectI srcBounds = RectI( static_cast<int>( std::floor(dotBounds.x1 - offset.x) ) - 1,
                                   static_cast<int>( std::floor(dotBounds.y1 - offset.y) ) - 1,
                                   static_cast<int>( std::ceil(dotBounds.x2 - offset.x) ) + 1,
                                   static_cast<int>( std::ceil(dotBounds.y2 - offset.y) ) + 1 ).intersect(imageBounds);
    if ( srcBounds.isNull() ) {
        return;
    }
    const int srcWidth = srcBounds.width();
    std::vector<float> src( static_cast<std::size_t>(srcWidth) * srcBounds.height() * nComps );
    Image::WriteAccess wacc( outputImage.get() );
    for (int y = srcBounds.y1; y < srcBounds.y2; ++y) {
        const float* row = reinterpret_cast<const float*>( wacc.pixelAt(srcBounds.x1, y) );
        assert(row);
        std::copy(row, row + srcWidth * nComps, &src[static_cast<std::size_t>(y - srcBounds.y1) * srcWidth * nComps]);
    }
    // the source pixel of (x, y), clamped to the copy
    const auto srcPixel = [&](int x, int y) {
        x = std::min(std::max(x, srcBounds.x1), srcBounds.x2 - 1);
        y = std::min(std::max(y, srcBounds.y1), srcBounds.y2 - 1);

        return &src[( static_cast<std::size_t>(y - srcBounds.y1) * srcWidth + (x - srcBounds.x1) ) * nComps];
    };

    for (int y = dotBounds.y1; y < dotBounds.y2; ++y) {
        const float* maskRow = &mask[static_cast<std::size_t>(y - dotBounds.y1) * maskWidth];
        float* dstPixels = reinterpret_cast<float*>( wacc.pixelAt(dotBounds.x1, y) );
        assert(dstPixels);
        const double sy = y - offset.y;
        const int sy0 = static_cast<int>( std::floor(sy) );
        const float fy = static_cast<float>(sy - sy0);
        for (int x = dotBounds.x1; x < dotBounds.x2; ++x, dstPixels += nComps) {
            const float maskScale = maskRow[x - dotBounds.x1];
            if (maskScale <= 0.f) {
                continue;
            }
            const double sx = x - offset.x;
            const int sx0 = static_cast<int>( std::floor(sx) );
            const float fx = static_cast<float>(sx - sx0);
            const float* p00 = srcPixel(sx0, sy0);
            const float* p10 = srcPixel(sx0 + 1, sy0);
            const float* p01 = srcPixel(sx0, sy0 + 1);
            const float* p11 = srcPixel(sx0 + 1, sy0 + 1);
            for (int k = 0; k < nComps; ++k) {
                const float moved = (p00[k] * (1.f - fx) + p10[k] * fx) * (1.f - fy) + (p01[k] * (1.f - fx) + p11[k] * fx) * fy;
                dstPixels[k] = moved * maskScale + dstPixels[k] * (1.f - maskScale);
            }
        }
    }
} // renderSmearDot

StatusEnum
RotoSmear::render(const RenderActionArgs& args)
{
    NodePtr node = getNode();
    RotoDrawableItemPtr item = node->getAttachedRotoItem();
    RotoStrokeItemPtr stroke = std::dynamic_pointer_cast<RotoStrokeItem>(item);
    RotoContextPtr context = stroke->getContext();

    assert(context);
    bool duringPainting = isDuringPaintStrokeCreationThreadLocal();
    unsigned int mipmapLevel = args.originalScale.toMipmapLevel();
    std::list<std::list<std::pair<Point, double> > > strokes;
    int strokeIndex;
    node->getLastPaintStrokePoints(args.time, mipmapLevel, &strokes, &strokeIndex);


    bool isFirstStrokeTick = false;
    std::pair<Point, double> lastCur;
    if (!duringPainting) {
        QMutexLocker k(&_imp->smearDataMutex);
        _imp->lastCur.first.x = std::numeric_limits<int>::min();
        _imp->lastCur.first.y = std::numeric_limits<int>::min();
        lastCur = _imp->lastCur;
    } else {
        QMutexLocker k(&_imp->smearDataMutex);
        isFirstStrokeTick = _imp->lastCur.first.x == std::numeric_limits<int>::min() && _imp->lastCur.first.y == std::numeric_limits<int>::min();
        lastCur = _imp->lastCur;
    }


    EffectInstance::ComponentsNeededMap neededComps;
    std::list<ImagePlaneDesc> ptPlanes;
    bool processAll = false;
    std::bitset<4> processChannels;
    double ptTime = args.time;
    int ptView = args.view;
    int ptInput = -1;
    if (getComponentsNeededAndProduced_public(getRenderHash(), args.time, args.view, &neededComps, &ptPlanes, &processAll, &ptTime, &ptView, &processChannels, &ptInput) != eStatusOK) {
        return eStatusFailed;
    }


    EffectInstance::ComponentsNeededMap::iterator foundBg = neededComps.find(0);
    RectI bgImgRoI;
    double brushHardness = stroke->getBrushHardnessKnob()->getValueAtTime(args.time);
    double brushSize = stroke->getBrushSizeKnob()->getValueAtTime(args.time);
    double brushSpacing = stroke->getBrushSpacingKnob()->getValueAtTime(args.time);
    double opacity = stroke->getOpacity(args.time);
    brushSpacing = std::max(brushSpacing, 0.05);

    double brushSizePixel = brushSize;
    if (mipmapLevel != 0) {
        brushSizePixel = std::max( 1., brushSizePixel / (1 << mipmapLevel) );
    }

    // The distance between the dots, in pixels (the points are in pixels at the mipmap level)
    const double maxDistPerSegment = brushSizePixel * brushSpacing;
    double writeOnStart = stroke->getBrushVisiblePortionKnob()->getValueAtTime(args.time, 0);
    double writeOnEnd = stroke->getBrushVisiblePortionKnob()->getValueAtTime(args.time, 1);

    // prev is the last dot, cur the last point reached along the stroke (the last dot, or a point of the stroke after
    // it); both are recorded for the next call to render while the smear is being painted
    std::pair<Point, double> prev, cur;
    bool bgInitialized = false;
    const double brushRadius = brushSizePixel / 2.;
    // the Smear strokes of a Natron 2.5 project keep the dot of Natron 2.5, as the other strokes keep its dab (#2469)
    CairoImageWrapper natron25Dot;
    const bool natron25Brush = stroke->getNatron25BrushKnob()->getValueAtTime(args.time);
    if ( natron25Brush && !RotoContext::allocateAndRenderSingleDotStroke(brushSizePixel, brushHardness, opacity, natron25Dot) ) {
        return eStatusFailed;
    }
    std::vector<float> dotMask;

    for (std::list<std::list<std::pair<Point, double> > >::const_iterator itStroke = strokes.begin(); itStroke != strokes.end(); ++itStroke) {
        int firstPoint = (int)std::floor( (itStroke->size() * writeOnStart) );
        int endPoint = (int)std::ceil( (itStroke->size() * writeOnEnd) );
        assert( firstPoint >= 0 && firstPoint < (int)itStroke->size() && endPoint > firstPoint && endPoint <= (int)itStroke->size() );

        std::list<std::pair<Point, double> > visiblePortion;
        std::list<std::pair<Point, double> >::const_iterator startingIt = itStroke->begin();
        std::list<std::pair<Point, double> >::const_iterator endingIt = itStroke->begin();
        std::advance(startingIt, firstPoint);
        std::advance(endingIt, endPoint);
        for (std::list<std::pair<Point, double> >::const_iterator it = startingIt; it != endingIt; ++it) {
            visiblePortion.push_back(*it);
        }

        // whether the dots of this stroke start at its first point (else, where the previous tick of the painting
        // stopped), and whether its points were walked (its state is then saved for the next tick)
        const bool startsHere = isFirstStrokeTick || !duringPainting;
        bool walked = false;
        double distToNext = 0.;
        ImagePtr bgImg;

        if (strokeIndex == 0) {
            ///For the first multi-stroke, init background
            if ( foundBg != neededComps.end() ) {
                bgImg = getImage(0, args.time, args.mappedScale, args.view, 0, 0, false /*mapToClipPrefs*/, false /*dontUpscale*/, eStorageModeRAM /*returnOpenGLtexture*/, 0 /*textureDepth*/, &bgImgRoI);
            }
        }


        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
             plane != args.outputPlanes.end(); ++plane) {
            assert(plane->second->getMipmapLevel() == mipmapLevel);

            distToNext = 0.;
            int nComps = plane->first.getNumComponents();


            if ( !bgImg && !bgInitialized && (strokeIndex == 0) ) {
                plane->second->fillZero(args.roi);
                bgInitialized = true;
                continue;
            }

            // First copy the source image if this is the first stroke tick

            if ( startsHere && !bgInitialized && (strokeIndex == 0) ) {
                // Make sure all areas are black and transparent
                plane->second->fillZero(args.roi);
                plane->second->pasteFrom(*bgImg, args.roi, false);
                bgInitialized = true;
            }

            if ( (brushSpacing == 0) || ( (writeOnEnd - writeOnStart) <= 0. ) || visiblePortion.empty() || (itStroke->size() <= 1) ) {
                continue;
            }


            std::list<std::pair<Point, double> >::iterator it = visiblePortion.begin();


            if (startsHere) {
                // The first dot is at the first point: nothing moves there yet
                prev = *it;
                cur = *it;
                ++it;
            } else {
                QMutexLocker k(&_imp->smearDataMutex);
                prev = _imp->lastTickPoint;
                distToNext = _imp->lastDistToNext;
                cur = _imp->lastCur;
            }

            walked = true;

            while ( it != visiblePortion.end() ) {
                if ( aborted() ) {
                    return eStatusOK;
                }

                // A dot every maxDistPerSegment pixels along the stroke (the spacing is a fraction of the brush size,
                // at least 0.05: 1 for dots that touch). distToNext is the length of the stroke from the last dot to
                // cur.
                double dx = it->first.x - cur.first.x;
                double dy = it->first.y - cur.first.y;
                double dist = std::sqrt(dx * dx + dy * dy);

                if ( (distToNext + dist < maxDistPerSegment) || (dist == 0) ) {
                    distToNext += dist;
                    cur = *it;
                    ++it;
                    continue;
                }

                // at most 1: distToNext + dist >= maxDistPerSegment may hold only by rounding
                const double a = std::min(1., (maxDistPerSegment - distToNext) / dist);
                assert(a >= 0 && a <= 1);
                std::pair<Point, double> renderPoint;
                renderPoint.first.x = dx * a + cur.first.x;
                renderPoint.first.y = dy * a + cur.first.y;
                renderPoint.second = (it->second - cur.second) * a + cur.second;

                // The image under the dot moves by kSmearDrag times the step from the previous dot, at most
                // kSmearDrag times the spacing (prev may be far: the end of the previous stroke of a multi-stroke)
                Point offset;
                offset.x = (renderPoint.first.x - prev.first.x) * kSmearDrag;
                offset.y = (renderPoint.first.y - prev.first.y) * kSmearDrag;
                const double offsetLength = std::sqrt(offset.x * offset.x + offset.y * offset.y);
                const double maxOffset = maxDistPerSegment * kSmearDrag;
                if (offsetLength > maxOffset) {
                    offset.x *= maxOffset / offsetLength;
                    offset.y *= maxOffset / offsetLength;
                }
                const RectI dotBounds = renderSmearDotMask(brushRadius, brushHardness, opacity, renderPoint.first,
                                                           natron25Brush ? &natron25Dot : nullptr,
                                                           plane->second->getBounds(), &dotMask);
                renderSmearDot(dotMask, dotBounds, offset, nComps, plane->second);
                prev = renderPoint;
                cur = renderPoint;
                distToNext = 0;
            } // while (it!=visiblePortion.end()) {
        } // for (std::list<std::pair<ImagePlaneDesc,ImagePtr> >::const_iterator plane = args.outputPlanes.begin();

        isFirstStrokeTick = false;
        if (duringPainting && walked) {
            QMutexLocker k(&_imp->smearDataMutex);
            _imp->lastTickPoint = prev;
            _imp->lastDistToNext = distToNext;
            _imp->lastCur = cur;
        }
    } // for (std::list<std::list<std::pair<Point,double> > >::const_iterator itStroke = strokes.begin(); itStroke!=strokes.end(); ++itStroke) {
    return eStatusOK;
} // RotoSmear::render

NATRON_NAMESPACE_EXIT
