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

// Plug-ins with many secret parameters, as a plug-in that stores a grid of points in its parameters (one animatable
// 2D parameter per point, hidden from the panel). net.natron.test.ManyParams1000 and net.natron.test.ManyParams4000
// are generators with one page: a visible "amount", two closed groups "grid0" and "grid1" that hold the N secret
// Double2D parameters "p<k>" (k in [0, N), the first half in grid0), a secret Double2D "pageHidden" in the page, a
// visible Double2D "after", a secret Integer "intHidden", and a tab "tabs" that holds a secret Double "inTab" and a
// visible Double "tabShown". They write black.
// The tests that use them, in Tests/gui:
// - test_panel_many_params.py: the settings panel opens in a time about linear in N, with its bottom spacer last;
// - test_curve_editor_many_params.py: the first keyframe, which selects the node in the Curve Editor, takes a time
//   about linear in N, and selects the curves of the node;
// - test_dope_sheet_many_params.py: adding the node to the Dope Sheet expands its rows a number of times that does
//   not grow with N;
// - test_panel_lazy_secret_widgets.py: the secret parameters get their widgets, in their rows (in the page, in a
//   group, in a tab), when they are first shown, and the widgets show the edits made before;
// - test_group_shown_secret_children.py uses ManyParams1000 only as a node to hold user parameters.

#include <cstdio>
#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <nuke/fnPublicOfxExtensions.h> // kFnOfxParamPropGroupIsTab

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

OfxStatus
defineParams(OfxImageEffectHandle effect,
             int count)
{
    OfxParamSetHandle paramSet;
    OfxPropertySetHandle page = 0, amount = 0, pageHidden = 0, after = 0, intHidden = 0, tabs = 0, inTab = 0, tabShown = 0;
    OfxPropertySetHandle groups[2] = {0, 0};
    const char* const groupNames[2] = {"grid0", "grid1"};

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypePage, "controlsPage", &page) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "amount", &amount) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeGroup, groupNames[0], &groups[0]) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeGroup, groupNames[1], &groups[1]) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetString(page, kOfxParamPropPageChild, 0, "amount");
    for (int g = 0; g < 2; ++g) {
        gPropSuite->propSetInt(groups[g], kOfxParamPropGroupOpen, 0, 0);
        gPropSuite->propSetString(page, kOfxParamPropPageChild, g + 1, groupNames[g]);
    }
    for (int k = 0; k < count; ++k) {
        char name[32];
        std::snprintf(name, sizeof name, "p%d", k);
        OfxPropertySetHandle props;
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble2D, name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropSecret, 0, 1);
        gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1);
        gPropSuite->propSetString(props, kOfxParamPropParent, 0, groupNames[k < count / 2 ? 0 : 1]);
    }
    if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble2D, "pageHidden", &pageHidden) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble2D, "after", &after) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "intHidden", &intHidden) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeGroup, "tabs", &tabs) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "inTab", &inTab) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "tabShown", &tabShown) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(pageHidden, kOfxParamPropSecret, 0, 1);
    gPropSuite->propSetInt(intHidden, kOfxParamPropSecret, 0, 1);
    gPropSuite->propSetInt(tabs, kFnOfxParamPropGroupIsTab, 0, 1);
    gPropSuite->propSetInt(inTab, kOfxParamPropSecret, 0, 1);
    gPropSuite->propSetString(inTab, kOfxParamPropParent, 0, "tabs");
    gPropSuite->propSetString(tabShown, kOfxParamPropParent, 0, "tabs");
    gPropSuite->propSetString(page, kOfxParamPropPageChild, 3, "pageHidden");
    gPropSuite->propSetString(page, kOfxParamPropPageChild, 4, "after");
    gPropSuite->propSetString(page, kOfxParamPropPageChild, 5, "intHidden");
    gPropSuite->propSetString(page, kOfxParamPropPageChild, 6, "tabs");

    return kOfxStatOK;
}

OfxStatus
manyParamsMain(const char* action,
               const void* handle,
               OfxPropertySetHandle inArgs,
               int count)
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ManyParamsTest");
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
        if (stat == kOfxStatOK) {
            stat = defineParams(effect, count);
        }

        return stat;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
manyParams1000Main(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle /*outArgs*/)
{
    return manyParamsMain(action, handle, inArgs, 1000);
}

OfxStatus
manyParams4000Main(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle /*outArgs*/)
{
    return manyParamsMain(action, handle, inArgs, 4000);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin1000 = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ManyParams1000", 1, 0, setHost, manyParams1000Main
};
OfxPlugin gPlugin4000 = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ManyParams4000", 1, 0, setHost, manyParams4000Main
};
NatronTestPluginRegistrar gRegistrar1000(&gPlugin1000);
NatronTestPluginRegistrar gRegistrar4000(&gPlugin4000);
} // anonymous namespace
