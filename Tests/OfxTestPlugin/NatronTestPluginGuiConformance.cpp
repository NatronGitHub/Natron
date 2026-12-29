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

// net.natron.test.GuiConformance (Tests/gui/test_parametric_background_time.py): an identity filter for the
// OpenFX rules that the GUI applies to interacts.
// - "curve" (parametric, 1 curve) has a background interact (kOfxParamPropParametricInteractBackground), whose Draw
//   actions are counted in "GuiConformance.backgroundDraw"; each one sets "GuiConformance.backgroundTime" to its
//   kOfxPropTime, times 1000 and rounded,.
// - "custom" (double) has a parameter interact (kOfxParamPropInteractV1), whose Draw actions are counted in
//   "GuiConformance.paramDraw"; each one sets "GuiConformance.paramTime" to its kOfxPropTime, times 1000 and rounded.

#include <cmath>
#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

// the actions of the interacts: Draw counts itself and records its time
OfxStatus
interactMain(const char* counterPrefix,
             const char* action,
             OfxPropertySetHandle inArgs)
{
    if ( (std::strcmp(action, kOfxActionDescribe) == 0) || (std::strcmp(action, kOfxActionCreateInstance) == 0) ||
         (std::strcmp(action, kOfxActionDestroyInstance) == 0) ) {
        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxInteractActionDraw) == 0) {
        const std::string prefix = std::string("GuiConformance.") + counterPrefix;
        double time = -1.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        natronTestSetCounter( prefix + "Time", static_cast<int>( std::lround(time * 1000.) ) );
        natronTestIncrementCounter(prefix + "Draw");

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
backgroundMain(const char* action,
               const void* /*handle*/,
               OfxPropertySetHandle inArgs,
               OfxPropertySetHandle /*outArgs*/)
{
    return interactMain("background", action, inArgs);
}

OfxStatus
paramInteractMain(const char* action,
                  const void* /*handle*/,
                  OfxPropertySetHandle inArgs,
                  OfxPropertySetHandle /*outArgs*/)
{
    return interactMain("param", action, inArgs);
}

OfxStatus
defineParams(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = 0;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    OfxPropertySetHandle props;
    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeParametric, "curve", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropParametricDimension, 0, 1);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 0, 0.);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 1, 1.);
    gPropSuite->propSetPointer(props, kOfxParamPropParametricInteractBackground, 0, (void*)&backgroundMain);
    gPropSuite->propSetInt(props, kOfxParamPropEvaluateOnChange, 0, 0);

    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "custom", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&paramInteractMain);
    const int interactSize[2] = { 100, 20 };
    gPropSuite->propSetIntN(props, kOfxParamPropInteractPreferedSize, 2, interactSize);

    return kOfxStatOK;
}

OfxStatus
guiConformancePluginMain(const char* action,
                         const void* handle,
                         OfxPropertySetHandle /*inArgs*/,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "GuiConformanceTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        const char* clips[] = { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName };
        for (int i = 0; i < 2; ++i) {
            OfxPropertySetHandle props;
            OfxStatus stat = gEffectSuite->clipDefine(effect, clips[i], &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        }

        return defineParams(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) {
        // the output is the input
        gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.GuiConformance", 1, 0, setHost, guiConformancePluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
