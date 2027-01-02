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

// net.natron.test.ParamUI (Tests/OfxParamUI_Test.cpp): a generator whose parameters test what the host shows of them.
// - Parametric parameters and their kOfxParamPropParametricUIColour: "curvesUnset" (3 curves, no colour),
//   "curvesPartial" (2 curves, the colour of the first one only: red) and "curvesSet" (1 curve, (0, 0.5, 1)).
// - Custom parameters: "customPlain" (no interact) and "customInteract" (kOfxParamPropInteractV1, an interact that
//   does nothing).
// - In-viewer parameters: "viewerA", "viewerB" and "viewerC" (Double), listed in
//   kNatronOfxImageEffectPropInViewerContextParamsOrder in the order viewerC, viewerA, viewerB.

#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = nullptr;
const OfxPropertySuiteV1* gPropSuite = nullptr;
const OfxImageEffectSuiteV1* gEffectSuite = nullptr;
const OfxParameterSuiteV1* gParamSuite = nullptr;

OfxStatus
interactMain(const char* /*action*/,
             const void* /*handle*/,
             OfxPropertySetHandle /*inArgs*/,
             OfxPropertySetHandle /*outArgs*/)
{
    return kOfxStatReplyDefault;
}

OfxStatus
defineParametric(OfxParamSetHandle paramSet,
                 const char* name,
                 int dimension,
                 const double* colours,
                 int colourCount)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeParametric, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetInt(props, kOfxParamPropParametricDimension, 0, dimension);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 0, 0.);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 1, 1.);
    if (colourCount > 0) {
        gPropSuite->propSetDoubleN(props, kOfxParamPropParametricUIColour, colourCount, colours);
    }

    return kOfxStatOK;
}

OfxStatus
describeInContext(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    OfxParamSetHandle paramSet = nullptr;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    const double red[3] = { 1., 0., 0. };
    const double blue[3] = { 0., 0.5, 1. };
    if ( (defineParametric(paramSet, "curvesUnset", 3, nullptr, 0) != kOfxStatOK) ||
         (defineParametric(paramSet, "curvesPartial", 2, red, 3) != kOfxStatOK) ||
         (defineParametric(paramSet, "curvesSet", 1, blue, 3) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypeCustom, "customPlain", &props) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeCustom, "customInteract", &props) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&interactMain);
    const char* const viewerParams[] = { "viewerA", "viewerB", "viewerC" };
    for (const char * name : viewerParams) {
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
    }
    // the viewer interface shows them in this order, not the order of their definitions
    OfxPropertySetHandle effectProps;
    stat = gEffectSuite->getPropertySet(effect, &effectProps);
    if (stat != kOfxStatOK) {
        return stat;
    }
    const char* const viewerOrder[] = { "viewerC", "viewerA", "viewerB" };
    for (int i = 0; i < 3; ++i) {
        gPropSuite->propSetString(effectProps, kNatronOfxImageEffectPropInViewerContextParamsOrder, i, viewerOrder[i]);
    }

    return kOfxStatOK;
}

OfxStatus
paramUIMain(const char* action,
            const void* handle,
            OfxPropertySetHandle inArgs,
            OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = static_cast<OfxImageEffectHandle>( const_cast<void*>(handle) );

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = static_cast<const OfxPropertySuiteV1*>( gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1) );
        gEffectSuite = static_cast<const OfxImageEffectSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1) );
        gParamSuite = static_cast<const OfxParameterSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1) );

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ParamUITest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ParamUI", 1, 0, setHost, paramUIMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
