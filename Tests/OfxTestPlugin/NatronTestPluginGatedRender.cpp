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

// net.natron.test.GatedRender (Tests/OfxHeldImage_Test.cpp, #2556): a filter (fully safe, with tiles, one render call
// per rectangle) that asks for no region of Source and fills its output with 0.5 (alpha 0.5, the Generator's value,
// which HeldFetch checks). When the render window contains the pixel (32, 32), the render action counts the render in
// "GatedRender.gateRenders", sets the counter "GatedRender.inRender" and waits (10 s at most) until the counter
// "GatedRender.go" is set (counting a timeout in "GatedRender.waitTimeout"), then fails if the counter "GatedRender.fail"
// was set when it started; the other renders count in "GatedRender.otherRenders".

#include <chrono>
#include <cstring>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

OfxStatus
render(OfxImageEffectHandle effect,
       OfxPropertySetHandle inArgs)
{
    OfxRectI window = { 0, 0, 0, 0 };

    if (gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &window.x1) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    if ( (window.x1 <= 32) && (32 < window.x2) && (window.y1 <= 32) && (32 < window.y2) ) {
        const bool fail = natronTestGetCounter("GatedRender.fail") != 0;
        natronTestIncrementCounter("GatedRender.gateRenders");
        natronTestSetCounter("GatedRender.inRender", 1);
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while ( (natronTestGetCounter("GatedRender.go") == 0) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
        }
        if (natronTestGetCounter("GatedRender.go") == 0) {
            natronTestIncrementCounter("GatedRender.waitTimeout");
        }
        if (fail) {
            return kOfxStatFailed;
        }
    } else {
        natronTestIncrementCounter("GatedRender.otherRenders");
    }

    return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.5f, 0.5f);
}

OfxStatus
gatedRenderMain(const char* action,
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

        return (gPropSuite && gEffectSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "GatedRender");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        // one render call per rectangle left to render, on the thread of the render
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        const char* clips[] = { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName };
        for (const char * clip : clips) {
            OfxPropertySetHandle props;
            OfxStatus stat = gEffectSuite->clipDefine(effect, clip, &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
            gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        // nothing: Source is not rendered
        const OfxRectD empty = { 0., 0., 0., 0. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, &empty.x1);

        return kOfxStatOK;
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.GatedRender", 1, 0, setHost, gatedRenderMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
