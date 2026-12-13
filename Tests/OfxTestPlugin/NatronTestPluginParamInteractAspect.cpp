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

// net.natron.test.ParamInteractAspect (Tests/gui/test_param_interact_aspect.py): an identity filter with four Double
// parameters that have a parameter interact (which draws nothing), with the minimum size 20.5x10.25
// (kOfxParamPropInteractMinimumSize) and different aspect ratios (kOfxParamPropInteractSizeAspect) and preferred sizes
// (kOfxParamPropInteractPreferedSize):
// - "fits": aspect 4, preferred 120x30, which fits in a settings panel;
// - "wide": aspect 4, preferred 4000x1000, wider than any settings panel;
// - "square": the default aspect (1), preferred 4000x1000;
// - "free": aspect 0 (no aspect ratio), preferred 4000x100.

#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

OfxStatus
interactMain(const char* action,
             const void* /*handle*/,
             OfxPropertySetHandle /*inArgs*/,
             OfxPropertySetHandle /*outArgs*/)
{
    if ( (std::strcmp(action, kOfxActionDescribe) == 0) || (std::strcmp(action, kOfxActionCreateInstance) == 0) ||
         (std::strcmp(action, kOfxActionDestroyInstance) == 0) ) {
        return kOfxStatOK;
    }

    return kOfxStatReplyDefault; // draws nothing
}

OfxStatus
defineParams(OfxImageEffectHandle effect)
{
    struct ParamSizes
    {
        const char* name;
        double aspect; // < 0: not set
        int preferred[2];
    };
    const ParamSizes params[] = {
        { "fits", 4., { 120, 30 } },
        { "wide", 4., { 4000, 1000 } },
        { "square", -1., { 4000, 1000 } },
        { "free", 0., { 4000, 100 } },
    };
    const double minimumSize[2] = { 20.5, 10.25 };
    OfxParamSetHandle paramSet = 0;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    for (const ParamSizes& p : params) {
        OfxPropertySetHandle props;
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, p.name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&interactMain);
        if (p.aspect >= 0.) {
            gPropSuite->propSetDouble(props, kOfxParamPropInteractSizeAspect, 0, p.aspect);
        }
        gPropSuite->propSetDoubleN(props, kOfxParamPropInteractMinimumSize, 2, minimumSize);
        gPropSuite->propSetIntN(props, kOfxParamPropInteractPreferedSize, 2, p.preferred);
    }

    return kOfxStatOK;
}

OfxStatus
paramInteractAspectPluginMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ParamInteractAspectTest");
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
    kOfxImageEffectPluginApi, 1, "net.natron.test.ParamInteractAspect", 1, 0, setHost, paramInteractAspectPluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
