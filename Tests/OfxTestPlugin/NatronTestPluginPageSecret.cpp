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

// The secret and enabled states that a plug-in sets on a page parameter (Tests/OfxPageSecret_Test.cpp).
// net.natron.test.PageSecret is a generator with two pages: "controlsPage" holds the "hideExtra" and "disableExtra"
// checkboxes, and "extraPage" holds the "amount" parameter. While "hideExtra" is checked, the plug-in makes extraPage
// secret (kOfxParamPropSecret 1); while "disableExtra" is checked, it disables it (kOfxParamPropEnabled 0). A change of
// one checkbox sets only its own property. It writes black. Tests/gui/test_page_secret_tab.py checks the tab.

#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

const char* const kParamHideExtra = "hideExtra";
const char* const kParamDisableExtra = "disableExtra";
const char* const kParamAmount = "amount";
const char* const kPageControls = "controlsPage";
const char* const kPageExtra = "extraPage";

OfxStatus
defineBoolean(OfxParamSetHandle paramSet,
              const char* name)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }

    return gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);
}

OfxStatus
definePage(OfxParamSetHandle paramSet,
           const char* name,
           const char* const* children,
           int childCount)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, kOfxParamTypePage, name, &props);

    for (int i = 0; i < childCount && stat == kOfxStatOK; ++i) {
        stat = gPropSuite->propSetString(props, kOfxParamPropPageChild, i, children[i]);
    }

    return stat;
}

// extraPage is secret while hideExtra is checked (if secret), and disabled while disableExtra is checked (if enabled):
// the plug-in sets only the property of the checkbox that changed, so that the test sees what each one changes
OfxStatus
refreshExtraPage(OfxImageEffectHandle effect,
                 bool secret,
                 bool enabled)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle hide, disable, page;
    OfxPropertySetHandle pageProps;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamHideExtra, &hide, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamDisableExtra, &disable, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kPageExtra, &page, &pageProps) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    int hideValue = 0, disableValue = 0;
    if ( (gParamSuite->paramGetValue(hide, &hideValue) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(disable, &disableValue) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    OfxStatus stat = kOfxStatOK;
    if (secret) {
        stat = gPropSuite->propSetInt(pageProps, kOfxParamPropSecret, 0, hideValue ? 1 : 0);
    }
    if ( enabled && (stat == kOfxStatOK) ) {
        stat = gPropSuite->propSetInt(pageProps, kOfxParamPropEnabled, 0, disableValue ? 0 : 1);
    }

    return stat;
}

OfxStatus
pageSecretMain(const char* action,
               const void* handle,
               OfxPropertySetHandle inArgs,
               OfxPropertySetHandle /*outArgs*/)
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "PageSecretTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat == kOfxStatOK) {
            stat = gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        }
        OfxParamSetHandle paramSet;
        if (stat == kOfxStatOK) {
            stat = gEffectSuite->getParamSet(effect, &paramSet);
        }
        if (stat == kOfxStatOK) {
            stat = defineBoolean(paramSet, kParamHideExtra);
        }
        if (stat == kOfxStatOK) {
            stat = defineBoolean(paramSet, kParamDisableExtra);
        }
        if (stat == kOfxStatOK) {
            stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, kParamAmount, &props);
        }
        const char* const controls[2] = {kParamHideExtra, kParamDisableExtra};
        const char* const extra[1] = {kParamAmount};
        if (stat == kOfxStatOK) {
            stat = definePage(paramSet, kPageControls, controls, 2);
        }
        if (stat == kOfxStatOK) {
            stat = definePage(paramSet, kPageExtra, extra, 1);
        }

        return stat;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        return refreshExtraPage(effect, true, true);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        if ( (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ) {
            return kOfxStatReplyDefault;
        }
        if (std::strcmp(name, kParamHideExtra) == 0) {
            return refreshExtraPage(effect, true, false);
        }
        if (std::strcmp(name, kParamDisableExtra) == 0) {
            return refreshExtraPage(effect, false, true);
        }

        return kOfxStatReplyDefault;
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.PageSecret", 1, 0, setHost, pageSecretMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
