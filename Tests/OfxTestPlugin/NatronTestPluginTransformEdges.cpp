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

// net.natron.test.TransformEdges (Tests/OfxTransformEdges_Test.cpp): a filter that Natron can fold into a chain of
// transforms (kFnOfxImageEffectCanTransform on the effect) and that receives the folded transform on its Source
// (kFnOfxImageEffectCanTransform on the clip), as the Transform plug-in of openfx-misc.
// - kFnOfxImageEffectActionGetTransform: a rotation by its "rotate" parameter (degrees about the origin, 0 by default)
//   followed by a translation by its "tx" and "ty" parameters (1 and 0 by default, in pixels at render scale 1: the
//   matrix, in pixels at the render scale of the action, translates by them times that scale), on Source, and its
//   "edges" parameter as kNatronOfxImageEffectPropTransformEdges (ofxNatron.h). The parameter takes any integer, so
//   that a test can set a value that isn't valid. With its "fold" Boolean parameter off (on by default), the action
//   returns kOfxStatReplyDefault instead: the node isn't folded, and a chain of transforms breaks there.
// - kOfxImageEffectActionGetRegionsOfInterest: with its "roi" Boolean parameter on (off by default), the region of
//   interest on Source is the bounding box of the requested region mapped by the inverse of that transform (at render
//   scale 1 and pixel aspect ratio 1, where pixel and canonical coordinates are the same), not clamped to the edge of
//   Source: openfx-supportext's Transform on a host that clamps it (kNatronOfxImageEffectHostPropSupportsTransformEdges).
//   Off, the host's default (the requested region). With its "directRight" Boolean parameter on (off by default), the
//   region of interest on Direct (below) is the right half of the requested region: away from the low x edge of a
//   source that Direct reads too. With its "sourceLeft" Boolean parameter on (off by default, and "roi" off), the
//   region of interest on Source is the left half of the requested region.
// - kOfxImageEffectActionRender with its "counters" Boolean parameter off (on by default): copies Source, as below,
//   and sets no counter, so that the counters are those of another node of the graph.
// - kOfxImageEffectActionRender: fetches the Source image and sets the counters
//   "TransformEdges.render.edges" to its kNatronOfxImageEffectPropTransformEdges (-1 if it has none) and
//   "TransformEdges.render.tx" to the x translation of its kFnOfxPropMatrix2D, rounded (-1 if it has none), and
//   "TransformEdges.render.x1", ".y1", ".x2" and ".y2" to the bounds of the image, and "TransformEdges.render.pixel" to
//   the red value of its pixel (x1, y1) times 1000, rounded. Without an image (the host gave it
//   no source pixels), it sets "TransformEdges.render.noSource" to 1 and the other counters are unchanged. It copies
//   the source pixels to the output image, as EdgeCopy (below) does, without applying its transform: when Natron
//   doesn't fold it, a node below reads that output. It doesn't support tiles: its region of interest is its region
//   of definition. If its optional input Direct, which can't transform (the second input of a Merge), is connected,
//   it also fetches the Direct image and sets "TransformEdges.render.directX1" and ".directX2" to its x bounds, and
//   "TransformEdges.render.directPixel" to the red value of its pixel at the last column and first row of the render
//   window times 1000, rounded (-1 if the image has no such pixel).
//
// net.natron.test.TransformEdgesFullSize: the same, but its actions fail at a render scale other than 1, as a plug-in
// that doesn't support render scale: Natron renders it at scale 1 and downscales its output.
//
// net.natron.test.TransformEdgesTiles: the same, but it supports tiles: Natron renders it over its region of
// interest, not its whole region of definition. Each render adds the area of its render window to the counter
// "TransformEdgesTiles.render.pixels".
//
// net.natron.test.TransformEdgesApplies: the same, but the effect doesn't set kFnOfxImageEffectCanTransform: Natron
// doesn't fold it into a chain, but folds the transforms upstream into its Source (which accepts them), as a masked
// Transform or CornerPin of openfx-misc. Its transform action still gives its own transform and edge handling.
//
// net.natron.test.EdgeCopy: a float RGBA filter that supports tiles, with the default region of interest (its render
// window), and copies Source to Output in its render window: black where Source has no pixels (no image, or outside
// its bounds). It can't transform. Between the source and a folded transform, it shows whether the host rendered it
// with its source (Tests/OfxTransformEdges_Test.cpp).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

namespace {
const char* const kParamEdges = "edges";
const char* const kParamFold = "fold";
const char* const kParamTx = "tx";
const char* const kParamTy = "ty";
const char* const kParamRotate = "rotate";
const char* const kParamRoI = "roi";
const char* const kParamDirectRight = "directRight";
const char* const kParamSourceLeft = "sourceLeft";
const char* const kParamCounters = "counters";
const char* const kClipDirect = "Direct";

OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

OfxStatus
defineClip(OfxImageEffectHandle effect,
           const char* name)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    if (std::strcmp(name, kOfxImageEffectSimpleSourceClipName) == 0) {
        gPropSuite->propSetInt(props, kFnOfxImageEffectCanTransform, 0, 1);
    } else if (std::strcmp(name, kClipDirect) == 0) {
        gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
    }

    return kOfxStatOK;
}

// the transform of the node at time, row-major (kFnOfxPropMatrix2D), and its "edges" and "fold" parameters
bool
getMatrix(OfxImageEffectHandle effect,
          double time,
          double matrix[9],
          int* edges,
          int* fold)
{
    OfxParamSetHandle paramSet = 0;
    double tx = 0., ty = 0., rotate = 0.;
    const char* const names[] = { kParamTx, kParamTy, kParamRotate };
    double* values[] = { &tx, &ty, &rotate };

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        OfxParamHandle param = 0;
        if ( (gParamSuite->paramGetHandle(paramSet, names[i], &param, 0) != kOfxStatOK) ||
             (gParamSuite->paramGetValueAtTime(param, time, values[i]) != kOfxStatOK) ) {
            return false;
        }
    }
    OfxParamHandle edgesParam = 0;
    OfxParamHandle foldParam = 0;
    if ( (gParamSuite->paramGetHandle(paramSet, kParamEdges, &edgesParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamFold, &foldParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(edgesParam, time, edges) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(foldParam, time, fold) != kOfxStatOK) ) {
        return false;
    }
    const double a = rotate * 3.14159265358979323846 / 180.;
    const double c = std::cos(a);
    const double s = std::sin(a);
    const double m[9] = { c, -s, tx, s, c, ty, 0., 0., 1. };
    std::copy(m, m + 9, matrix);

    return true;
}

OfxStatus
getRegionsOfInterest(OfxImageEffectHandle effect,
                     OfxPropertySetHandle inArgs,
                     OfxPropertySetHandle outArgs)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle roiParam = 0;
    OfxParamHandle directRightParam = 0;
    OfxParamHandle sourceLeftParam = 0;
    double time = 0.;
    int roi = 0;
    int directRight = 0;
    int sourceLeft = 0;
    double r[4];

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamRoI, &roiParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamDirectRight, &directRightParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamSourceLeft, &sourceLeftParam, 0) != kOfxStatOK) ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(roiParam, time, &roi) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(directRightParam, time, &directRight) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(sourceLeftParam, time, &sourceLeft) != kOfxStatOK) ||
         (gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRegionOfInterest, 4, r) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (directRight) {
        const double right[4] = { 0.5 * (r[0] + r[2]), r[1], r[2], r[3] };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_Direct", 4, right);
    }
    if (!roi) {
        if (sourceLeft) {
            const double left[4] = { r[0], r[1], 0.5 * (r[0] + r[2]), r[3] };
            gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, left);

            return kOfxStatOK;
        }
        // the requested region on Source, as the host's default
        if (directRight) {
            gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, r);

            return kOfxStatOK;
        }

        return kOfxStatReplyDefault;
    }
    double m[9];
    int edges = 0;
    int fold = 1;
    if ( !getMatrix(effect, time, m, &edges, &fold) ) {
        return kOfxStatFailed;
    }
    // the inverse of the rotation and translation: p = R^-1 (q - t)
    double box[4] = { 1e300, 1e300, -1e300, -1e300 };
    const double corners[4][2] = { { r[0], r[1] }, { r[2], r[1] }, { r[0], r[3] }, { r[2], r[3] } };
    for (const auto& q : corners) {
        const double dx = q[0] - m[2];
        const double dy = q[1] - m[5];
        const double x = m[0] * dx + m[3] * dy;
        const double y = m[1] * dx + m[4] * dy;
        box[0] = (std::min)(box[0], x);
        box[1] = (std::min)(box[1], y);
        box[2] = (std::max)(box[2], x);
        box[3] = (std::max)(box[3], y);
    }
    gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, box);

    return kOfxStatOK;
}

OfxStatus
getTransform(OfxImageEffectHandle effect,
             OfxPropertySetHandle inArgs,
             OfxPropertySetHandle outArgs)
{
    double time = 0.;
    double matrix[9];
    int edges = 0;
    int fold = 1;
    double scale[2] = { 1., 1. };

    if ( (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         !getMatrix(effect, time, matrix, &edges, &fold) ) {
        return kOfxStatFailed;
    }
    if (!fold) {
        return kOfxStatReplyDefault;
    }
    // the matrix is in pixels at the render scale of the action
    gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRenderScale, 2, scale);
    matrix[2] *= scale[0];
    matrix[5] *= scale[1];
    gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);
    gPropSuite->propSetDoubleN(outArgs, kFnOfxPropMatrix2D, 9, matrix);
    gPropSuite->propSetInt(outArgs, kNatronOfxImageEffectPropTransformEdges, 0, edges);

    return kOfxStatOK;
}

OfxStatus edgeCopyRender(OfxImageEffectHandle effect, OfxPropertySetHandle inArgs);

OfxStatus
render(OfxImageEffectHandle effect,
       OfxPropertySetHandle inArgs)
{
    OfxImageClipHandle clip = 0;
    OfxPropertySetHandle image = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle countersParam = 0;
    double time = 0.;
    int counters = 1;

    if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &clip, 0) != kOfxStatOK) ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamCounters, &countersParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(countersParam, time, &counters) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (!counters) {
        return edgeCopyRender(effect, inArgs);
    }
    if ( (gEffectSuite->clipGetImage(clip, time, 0, &image) != kOfxStatOK) || !image ) {
        natronTestSetCounter("TransformEdges.render.noSource", 1);

        return edgeCopyRender(effect, inArgs);
    }
    int edges = -1;
    if (gPropSuite->propGetInt(image, kNatronOfxImageEffectPropTransformEdges, 0, &edges) != kOfxStatOK) {
        edges = -1;
    }
    natronTestSetCounter("TransformEdges.render.edges", edges);
    double tx = -1.;
    if (gPropSuite->propGetDouble(image, kFnOfxPropMatrix2D, 2, &tx) != kOfxStatOK) {
        tx = -1.;
    }
    natronTestSetCounter( "TransformEdges.render.tx", (int)std::lround(tx) );
    OfxRectI bounds = { 0, 0, 0, 0 };
    void* data = 0;
    int rowBytes = 0;
    if ( (gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, &bounds.x1) == kOfxStatOK) &&
         (gPropSuite->propGetPointer(image, kOfxImagePropData, 0, &data) == kOfxStatOK) &&
         (gPropSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &rowBytes) == kOfxStatOK) ) {
        natronTestSetCounter("TransformEdges.render.x1", bounds.x1);
        natronTestSetCounter("TransformEdges.render.y1", bounds.y1);
        natronTestSetCounter("TransformEdges.render.x2", bounds.x2);
        natronTestSetCounter("TransformEdges.render.y2", bounds.y2);
        if ( data && (bounds.x1 < bounds.x2) && (bounds.y1 < bounds.y2) ) {
            // the pixel (x1, y1) is the first of the data (kOfxImagePropData: the bottom left pixel of the bounds)
            natronTestSetCounter( "TransformEdges.render.pixel", (int)std::lround(*(const float*)data * 1000.) );
        }
    }
    gEffectSuite->clipReleaseImage(image);
    OfxImageClipHandle direct = 0;
    OfxPropertySetHandle directProps = 0;
    int connected = 0;
    if ( (gEffectSuite->clipGetHandle(effect, kClipDirect, &direct, &directProps) == kOfxStatOK) &&
         (gPropSuite->propGetInt(directProps, kOfxImageClipPropConnected, 0, &connected) == kOfxStatOK) && connected &&
         (gEffectSuite->clipGetImage(direct, time, 0, &image) == kOfxStatOK) && image ) {
        OfxRectI window = { 0, 0, 0, 0 };
        int directPixel = -1;
        if (gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, &bounds.x1) == kOfxStatOK) {
            natronTestSetCounter("TransformEdges.render.directX1", bounds.x1);
            natronTestSetCounter("TransformEdges.render.directX2", bounds.x2);
            if ( (gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &window.x1) == kOfxStatOK) &&
                 (gPropSuite->propGetPointer(image, kOfxImagePropData, 0, &data) == kOfxStatOK) &&
                 (gPropSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &rowBytes) == kOfxStatOK) && data &&
                 (bounds.x1 <= window.x2 - 1) && (window.x2 - 1 < bounds.x2) && (bounds.y1 <= window.y1) &&
                 (window.y1 < bounds.y2) ) {
                const char* row = (const char*)data + (std::ptrdiff_t)(window.y1 - bounds.y1) * rowBytes;
                const float* p = (const float*)row + 4 * (window.x2 - 1 - bounds.x1);
                directPixel = (int)std::lround(*p * 1000.);
            }
        }
        natronTestSetCounter("TransformEdges.render.directPixel", directPixel);
        gEffectSuite->clipReleaseImage(image);
    }

    return edgeCopyRender(effect, inArgs);
}

OfxStatus
transformEdgesMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
        gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
        gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "TransformEdges");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        // one render call per frame, so that the counters are those of the last render
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderInstanceSafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        gPropSuite->propSetInt(props, kFnOfxImageEffectCanTransform, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClip(effect, kOfxImageEffectSimpleSourceClipName);
        if (stat == kOfxStatOK) {
            stat = defineClip(effect, kClipDirect);
        }
        if (stat == kOfxStatOK) {
            stat = defineClip(effect, kOfxImageEffectOutputClipName);
        }
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxParamSetHandle paramSet = 0;
        OfxPropertySetHandle props = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, kParamEdges, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, kParamFold, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 1);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, kParamTx, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 1.);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, kParamTy, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 0.);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, kParamRotate, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 0.);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, kParamRoI, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, kParamDirectRight, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, kParamSourceLeft, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, kParamCounters, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kFnOfxImageEffectActionGetTransform) == 0) {
        return getTransform(effect, inArgs, outArgs);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        return getRegionsOfInterest(effect, inArgs, outArgs);
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return render(effect, inArgs);
    }

    return kOfxStatReplyDefault;
}

// net.natron.test.TransformEdgesApplies: TransformEdges without kFnOfxImageEffectCanTransform on the effect
OfxStatus
transformEdgesAppliesMain(const char* action,
                          const void* handle,
                          OfxPropertySetHandle inArgs,
                          OfxPropertySetHandle outArgs)
{
    const OfxStatus stat = transformEdgesMain(action, handle, inArgs, outArgs);

    if ( (stat == kOfxStatOK) && (std::strcmp(action, kOfxActionDescribe) == 0) ) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet( (OfxImageEffectHandle)handle, &props ) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "TransformEdgesApplies");
        gPropSuite->propSetInt(props, kFnOfxImageEffectCanTransform, 0, 0);
    }

    return stat;
}

// net.natron.test.TransformEdgesFullSize: TransformEdges whose actions fail at a render scale other than 1
OfxStatus
transformEdgesFullSizeMain(const char* action,
                           const void* handle,
                           OfxPropertySetHandle inArgs,
                           OfxPropertySetHandle outArgs)
{
    double scale[2] = { 1., 1. };

    if ( gPropSuite && inArgs &&
         (gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRenderScale, 2, scale) == kOfxStatOK) &&
         ( (scale[0] != 1.) || (scale[1] != 1.) ) ) {
        return kOfxStatFailed;
    }
    const OfxStatus stat = transformEdgesMain(action, handle, inArgs, outArgs);
    if ( (stat == kOfxStatOK) && (std::strcmp(action, kOfxActionDescribe) == 0) ) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet( (OfxImageEffectHandle)handle, &props ) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "TransformEdgesFullSize");
    }

    return stat;
}

// net.natron.test.TransformEdgesTiles: TransformEdges that supports tiles
OfxStatus
transformEdgesTilesMain(const char* action,
                        const void* handle,
                        OfxPropertySetHandle inArgs,
                        OfxPropertySetHandle outArgs)
{
    OfxRectI window = { 0, 0, 0, 0 };

    if ( (std::strcmp(action, kOfxImageEffectActionRender) == 0) &&
         (gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &window.x1) == kOfxStatOK) ) {
        natronTestIncrementCounter( "TransformEdgesTiles.render.pixels",
                                    (window.x2 - window.x1) * (window.y2 - window.y1) );
    }
    const OfxStatus stat = transformEdgesMain(action, handle, inArgs, outArgs);
    if ( (stat == kOfxStatOK) && (std::strcmp(action, kOfxActionDescribe) == 0) ) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet( (OfxImageEffectHandle)handle, &props ) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "TransformEdgesTiles");
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
    }

    return stat;
}

OfxStatus
edgeCopyRender(OfxImageEffectHandle effect,
               OfxPropertySetHandle inArgs)
{
    OfxImageClipHandle srcClip = 0;
    OfxImageClipHandle dstClip = 0;
    OfxPropertySetHandle dst = 0;
    double time = 0.;
    OfxRectI window = { 0, 0, 0, 0 };
    OfxRectI dstBounds = { 0, 0, 0, 0 };
    void* dstData = 0;
    int dstRowBytes = 0;

    if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &srcClip, 0) != kOfxStatOK) ||
         (gEffectSuite->clipGetHandle(effect, kOfxImageEffectOutputClipName, &dstClip, 0) != kOfxStatOK) ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &window.x1) != kOfxStatOK) ||
         (gEffectSuite->clipGetImage(dstClip, time, 0, &dst) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if ( (gPropSuite->propGetIntN(dst, kOfxImagePropBounds, 4, &dstBounds.x1) != kOfxStatOK) ||
         (gPropSuite->propGetPointer(dst, kOfxImagePropData, 0, &dstData) != kOfxStatOK) ||
         (gPropSuite->propGetInt(dst, kOfxImagePropRowBytes, 0, &dstRowBytes) != kOfxStatOK) || !dstData ) {
        gEffectSuite->clipReleaseImage(dst);

        return kOfxStatFailed;
    }
    OfxPropertySetHandle src = 0;
    OfxRectI srcBounds = { 0, 0, 0, 0 };
    void* srcData = 0;
    int srcRowBytes = 0;
    if ( (gEffectSuite->clipGetImage(srcClip, time, 0, &src) != kOfxStatOK) || !src ||
         (gPropSuite->propGetIntN(src, kOfxImagePropBounds, 4, &srcBounds.x1) != kOfxStatOK) ||
         (gPropSuite->propGetPointer(src, kOfxImagePropData, 0, &srcData) != kOfxStatOK) ||
         (gPropSuite->propGetInt(src, kOfxImagePropRowBytes, 0, &srcRowBytes) != kOfxStatOK) ) {
        srcData = 0; // no source pixels: black
    }
    for (int y = (std::max)(window.y1, dstBounds.y1); y < (std::min)(window.y2, dstBounds.y2); ++y) {
        float* d = (float*)( (char*)dstData + (std::ptrdiff_t)(y - dstBounds.y1) * dstRowBytes );
        for (int x = (std::max)(window.x1, dstBounds.x1); x < (std::min)(window.x2, dstBounds.x2); ++x) {
            float* dp = d + 4 * (x - dstBounds.x1);
            const bool inside = srcData && (srcBounds.x1 <= x) && (x < srcBounds.x2) && (srcBounds.y1 <= y) && (y < srcBounds.y2);
            const float* sp = inside ? (const float*)( (const char*)srcData + (std::ptrdiff_t)(y - srcBounds.y1) * srcRowBytes ) +
                              4 * (x - srcBounds.x1) : 0;
            for (int c = 0; c < 4; ++c) {
                dp[c] = sp ? sp[c] : 0.f;
            }
        }
    }
    if (src) {
        gEffectSuite->clipReleaseImage(src);
    }
    gEffectSuite->clipReleaseImage(dst);

    return kOfxStatOK;
}

OfxStatus
edgeCopyMain(const char* action,
             const void* handle,
             OfxPropertySetHandle inArgs,
             OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return transformEdgesMain(action, handle, inArgs, 0);
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "EdgeCopy");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        for (const char* name : { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName }) {
            OfxPropertySetHandle props;
            OfxStatus stat = gEffectSuite->clipDefine(effect, name, &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
            gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return edgeCopyRender(effect, inArgs);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.TransformEdges", 1, 0, setHost, transformEdgesMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
OfxPlugin gFullSizePlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.TransformEdgesFullSize", 1, 0, setHost, transformEdgesFullSizeMain };
NatronTestPluginRegistrar gFullSizeRegistrar(&gFullSizePlugin);
OfxPlugin gTilesPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.TransformEdgesTiles", 1, 0, setHost, transformEdgesTilesMain };
NatronTestPluginRegistrar gTilesRegistrar(&gTilesPlugin);
OfxPlugin gAppliesPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.TransformEdgesApplies", 1, 0, setHost, transformEdgesAppliesMain };
NatronTestPluginRegistrar gAppliesRegistrar(&gAppliesPlugin);
OfxPlugin gEdgeCopyPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.EdgeCopy", 1, 0, setHost, edgeCopyMain };
NatronTestPluginRegistrar gEdgeCopyRegistrar(&gEdgeCopyPlugin);
} // anonymous namespace
