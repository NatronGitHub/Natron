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
// - kFnOfxImageEffectActionGetTransform: a translation by 1 along x, on Source, and its "edges" parameter as
//   kNatronOfxImageEffectPropTransformEdges (ofxNatron.h). The parameter takes any integer, so that a test can set
//   a value that isn't valid. With its "fold" Boolean parameter off (on by default), the action returns
//   kOfxStatReplyDefault instead: the node isn't folded, and a chain of transforms breaks there.
// - kOfxImageEffectActionRender: fetches the Source image and sets the counters
//   "TransformEdges.render.edges" to its kNatronOfxImageEffectPropTransformEdges (-1 if it has none) and
//   "TransformEdges.render.tx" to the x translation of its kFnOfxPropMatrix2D, rounded (-1 if it has none). It
//   doesn't write the output image.

#include <cmath>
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
    }

    return kOfxStatOK;
}

OfxStatus
getTransform(OfxImageEffectHandle effect,
             OfxPropertySetHandle inArgs,
             OfxPropertySetHandle outArgs)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    OfxParamHandle foldParam = 0;
    double time = 0.;
    int edges = 0;
    int fold = 1;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamEdges, &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamFold, &foldParam, 0) != kOfxStatOK) ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &edges) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(foldParam, time, &fold) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (!fold) {
        return kOfxStatReplyDefault;
    }
    const double translation[9] = { 1., 0., 1., 0., 1., 0., 0., 0., 1. };
    gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);
    gPropSuite->propSetDoubleN(outArgs, kFnOfxPropMatrix2D, 9, translation);
    gPropSuite->propSetInt(outArgs, kNatronOfxImageEffectPropTransformEdges, 0, edges);

    return kOfxStatOK;
}

OfxStatus
render(OfxImageEffectHandle effect,
       OfxPropertySetHandle inArgs)
{
    OfxImageClipHandle clip = 0;
    OfxPropertySetHandle image = 0;
    double time = 0.;

    if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &clip, 0) != kOfxStatOK) ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->clipGetImage(clip, time, 0, &image) != kOfxStatOK) ) {
        return kOfxStatFailed;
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
    gEffectSuite->clipReleaseImage(image);

    return kOfxStatOK;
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

        return kOfxStatOK;
    }
    if (std::strcmp(action, kFnOfxImageEffectActionGetTransform) == 0) {
        return getTransform(effect, inArgs, outArgs);
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return render(effect, inArgs);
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
} // anonymous namespace
