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

// net.natron.test.ClipRoDView (Tests/OfxClipRoDView_Test.cpp): a view-aware filter
// (kFnOfxImageEffectPropViewAware, nuke/fnOfxExtensions.h) that reads the region of definition of its
// source clip in its getRegionOfDefinition and render actions, and keeps the right edge (x2) of each
// in a counter "ClipRoDView.<action>.<view>.<what>", <view> being the view of the action and <action>
// "rod" or "render", <what>:
// - "v1": clipGetRegionOfDefinition of OfxImageEffectSuiteV1 (no view);
// - "planeV2.<v>": clipGetRegionOfDefinition of FnOfxImageEffectPlaneSuiteV2
//   at the view v, for v in 0 and 1.
// A clip RoD that couldn't be read is kept as -1. Its region of definition is the default (that of the
// source). Its render action fills the output image with 0 (#2571).

#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const FnOfxImageEffectPlaneSuiteV2* gPlaneSuite = 0;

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

    return kOfxStatOK;
}

void
keep(const std::string& name,
     OfxStatus stat,
     const OfxRectD& rod)
{
    natronTestSetCounter( name, (stat == kOfxStatOK) ? (int)(rod.x2 + 0.5) : -1 );
}

// read the RoDs of the source clip in the action (see the top of the file)
void
readSourceRoDs(OfxImageEffectHandle effect,
               OfxPropertySetHandle inArgs,
               const char* action)
{
    double time = 0.;
    int view = 0;
    OfxImageClipHandle source = 0;

    if ( (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &source, 0) != kOfxStatOK) ) {
        return;
    }
    if (gPropSuite->propGetInt(inArgs, kFnOfxImageEffectPropView, 0, &view) != kOfxStatOK) {
        view = -1;
    }
    const std::string prefix = std::string("ClipRoDView.") + action + '.' + std::to_string(view) + '.';
    OfxRectD rod = { 0., 0., 0., 0. };
    keep(prefix + "v1", gEffectSuite->clipGetRegionOfDefinition(source, time, &rod), rod);
    for (int v = 0; v < 2; ++v) {
        rod = OfxRectD{ 0., 0., 0., 0. };
        keep( prefix + "planeV2." + std::to_string(v), gPlaneSuite->clipGetRegionOfDefinition(source, time, v, &rod), rod );
    }
}

OfxStatus
clipRoDViewMain(const char* action,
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
        gPlaneSuite = (const FnOfxImageEffectPlaneSuiteV2*)gHost->fetchSuite(gHost->host, kFnOfxImageEffectPlaneSuite, 2);

        return (gPropSuite && gEffectSuite && gPlaneSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ClipRoDView");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kFnOfxImageEffectPropViewAware, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClip(effect, kOfxImageEffectSimpleSourceClipName);
        if (stat != kOfxStatOK) {
            return stat;
        }

        return defineClip(effect, kOfxImageEffectOutputClipName);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        readSourceRoDs(effect, inArgs, "rod");

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        readSourceRoDs(effect, inArgs, "render");

        // the test reads the RoDs only, but the host reads the output (#2571)
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ClipRoDView", 1, 0, setHost, clipRoDViewMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
