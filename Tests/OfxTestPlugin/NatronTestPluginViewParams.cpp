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

// net.natron.test.ViewParams (Tests/OfxViewParams_Test.cpp): the view params of the Nuke OFX extension
// (nuke/fnOfxExtensions.h), a generator that writes a black output image. Params:
// - view: a view chooser (kFnOfxParamTypeViewChooser, a "1D int param"), default 0, as OneView's "view";
// - view1, view2: view choosers, defaults 0 and 1, as SideBySide's "view1" and "view2";
// - views: a view pair (kFnOfxParamTypeViewPair, a "2D int param"), default (0, 1);
// - a param of an unknown type (kNatronTestViewParamsUnknownType), which paramDefine must refuse.
// Counters ("ViewParams.*"): the status returned by paramDefine plus 1 (0 if it was not called), for the view
// chooser "view" (chooserStatus), the view pair (pairStatus) and the unknown type (unknownStatus); the number of
// kOfxActionInstanceChanged for "view" (changed.view) and "views" (changed.views).

#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

#define kNatronTestViewParamsUnknownType "net.natron.test.NoSuchParamType"

namespace {
OfxHost* gHost = nullptr;
const OfxPropertySuiteV1* gPropSuite = nullptr;
const OfxImageEffectSuiteV1* gEffectSuite = nullptr;
const OfxParameterSuiteV1* gParamSuite = nullptr;

// define a param, recording the status of paramDefine in the counter (if any); returns its properties, NULL if
// it failed
OfxPropertySetHandle
defineParam(OfxParamSetHandle paramSet,
            const char* type,
            const char* name,
            const char* counter)
{
    OfxPropertySetHandle props = nullptr;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, type, name, &props);

    if (counter) {
        natronTestSetCounter(counter, stat + 1);
    }

    return (stat == kOfxStatOK) ? props : nullptr;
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

    OfxParamSetHandle paramSet;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    props = defineParam(paramSet, kFnOfxParamTypeViewChooser, "view", "ViewParams.chooserStatus");
    if (props) {
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "View");
    }
    props = defineParam(paramSet, kFnOfxParamTypeViewChooser, "view1", nullptr);
    if (props) {
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "View 1");
    }
    props = defineParam(paramSet, kFnOfxParamTypeViewChooser, "view2", nullptr);
    if (props) {
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "View 2");
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 1);
    }
    props = defineParam(paramSet, kFnOfxParamTypeViewPair, "views", "ViewParams.pairStatus");
    if (props) {
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "Views");
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 1, 1);
    }
    defineParam(paramSet, kNatronTestViewParamsUnknownType, "unknown", "ViewParams.unknownStatus");

    return kOfxStatOK;
}

OfxStatus
instanceChanged(OfxPropertySetHandle inArgs)
{
    const char* name = nullptr;

    if ( !inArgs || (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ) {
        return kOfxStatReplyDefault;
    }
    if (std::strcmp(name, "view") == 0) {
        natronTestIncrementCounter("ViewParams.changed.view");
    } else if (std::strcmp(name, "views") == 0) {
        natronTestIncrementCounter("ViewParams.changed.views");
    }

    return kOfxStatOK;
}

OfxStatus
pluginMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ViewParamsTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        return instanceChanged(inArgs);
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ViewParams", 1, 0, setHost, pluginMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
