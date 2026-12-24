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

// The warning next to the RGBA checkboxes of a node (Tests/gui/test_premult_warning_alpha_disabled.py).
// net.natron.test.PremultCheckboxes is a filter (Source, Output) with its own R, G, B and A checkboxes
// (kNatronOfxParamProcessR... of ofxNatron.h) and a "premult" checkbox, as the colour correctors of openfx-misc:
// while "premult" is checked, it greys out A (kOfxParamPropEnabled 0), because it then leaves the alpha unchanged.
// Its output is premultiplied RGBA; it writes black.

#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include <ofxNatron.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

const char* const kParamPremult = "premult";

OfxStatus
defineClip(OfxImageEffectHandle effect,
           const char* name)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }

    return gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
}

OfxStatus
defineBoolean(OfxParamSetHandle paramSet,
              const char* name,
              int defaultValue)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }

    return gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, defaultValue);
}

// grey out A while "premult" is checked
OfxStatus
refreshAlphaEnabled(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle premult, alpha;
    OfxPropertySetHandle alphaProps;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamPremult, &premult, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kNatronOfxParamProcessA, &alpha, &alphaProps) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    int premultValue = 0;
    if (gParamSuite->paramGetValue(premult, &premultValue) != kOfxStatOK) {
        return kOfxStatFailed;
    }

    return gPropSuite->propSetInt(alphaProps, kOfxParamPropEnabled, 0, premultValue ? 0 : 1);
}

OfxStatus
premultCheckboxesMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "PremultCheckboxesTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGeneral);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        // its own R, G, B and A checkboxes, not the host's channel selector
        gPropSuite->propSetString(props, kNatronOfxImageEffectPropChannelSelector, 0, kOfxImageComponentNone);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClip(effect, kOfxImageEffectSimpleSourceClipName);
        if (stat == kOfxStatOK) {
            stat = defineClip(effect, kOfxImageEffectOutputClipName);
        }
        OfxParamSetHandle paramSet;
        if (stat == kOfxStatOK) {
            stat = gEffectSuite->getParamSet(effect, &paramSet);
        }
        const char* const channels[4] = {kNatronOfxParamProcessR, kNatronOfxParamProcessG, kNatronOfxParamProcessB, kNatronOfxParamProcessA};
        for (int i = 0; i < 4 && stat == kOfxStatOK; ++i) {
            stat = defineBoolean(paramSet, channels[i], 1);
        }
        if (stat == kOfxStatOK) {
            stat = defineBoolean(paramSet, kParamPremult, 0);
        }

        return stat;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        return refreshAlphaEnabled(effect);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        if ( (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) == kOfxStatOK) && name &&
             (std::strcmp(name, kParamPremult) == 0) ) {
            return refreshAlphaEnabled(effect);
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        gPropSuite->propSetString(outArgs, kOfxImageEffectPropPreMultiplication, 0, kOfxImagePreMultiplied);

        return kOfxStatOK;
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.PremultCheckboxes", 1, 0, setHost, premultCheckboxesMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
