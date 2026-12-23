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

// net.natron.test.HeldFetch (Tests/OfxHeldImage_Test.cpp, #2556): a filter (fully safe, without tiles) that asks for
// no region of Source in getRegionsOfInterest, so that only its render action renders Source. The action fetches the
// regions (0, 0, 16, 16) and (48, 48, 64, 64) of Source at the render time and keeps both images, sets the counter
// "HeldFetch.holding", waits (10 s at most) until the counter "HeldFetch.go" is set (counting a timeout in
// "HeldFetch.waitTimeout"), checks that the two images it holds still have the Generator's value (0.5) in every
// component of their bounds (counting each one that doesn't in "HeldFetch.heldChanged"), then fetches the region (16,
// 16, 48, 48) between them, and releases the three images. It counts the images it got in "HeldFetch.fetched", and
// fills its output with 0.

#include <chrono>
#include <cstddef>
#include <cstring>
#include <string>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

// the image of region of Source at time, counted in "HeldFetch.fetched" (NULL if none)
OfxPropertySetHandle
fetch(OfxImageEffectHandle effect,
      OfxTime time,
      const OfxRectD& region)
{
    OfxImageClipHandle source = 0;
    OfxPropertySetHandle image = 0;

    if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &source, 0) != kOfxStatOK) ||
         (gEffectSuite->clipGetImage(source, time, &region, &image) != kOfxStatOK) || !image ) {
        return 0;
    }
    natronTestIncrementCounter("HeldFetch.fetched");

    return image;
}

// true if every component of image (RGBA float) is 0.5 over its bounds
bool
hasGeneratorValue(OfxPropertySetHandle image)
{
    void* data = 0;
    int bounds[4] = { 0, 0, 0, 0 };
    int rowBytes = 0;

    if ( (gPropSuite->propGetPointer(image, kOfxImagePropData, 0, &data) != kOfxStatOK) || !data ||
         (gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, bounds) != kOfxStatOK) ||
         (gPropSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &rowBytes) != kOfxStatOK) ) {
        return false;
    }
    for (int y = bounds[1]; y < bounds[3]; ++y) {
        const float* row = reinterpret_cast<const float*>(static_cast<const char*>(data) + (std::ptrdiff_t)(y - bounds[1]) * rowBytes);
        for (int i = 0; i < (bounds[2] - bounds[0]) * 4; ++i) {
            if (row[i] != 0.5f) {
                return false;
            }
        }
    }

    return true;
}

OfxStatus
render(OfxImageEffectHandle effect,
       OfxPropertySetHandle inArgs)
{
    OfxTime time = 0.;

    gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    const OfxRectD first = { 0., 0., 16., 16. };
    const OfxRectD second = { 48., 48., 64., 64. };
    const OfxRectD between = { 16., 16., 48., 48. };
    OfxPropertySetHandle held[2] = { fetch(effect, time, first), fetch(effect, time, second) };
    natronTestSetCounter("HeldFetch.holding", 1);
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ( (natronTestGetCounter("HeldFetch.go") == 0) && (std::chrono::steady_clock::now() < deadline) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }
    if (natronTestGetCounter("HeldFetch.go") == 0) {
        natronTestIncrementCounter("HeldFetch.waitTimeout");
    }
    for (OfxPropertySetHandle image : held) {
        if ( image && !hasGeneratorValue(image) ) {
            natronTestIncrementCounter("HeldFetch.heldChanged");
        }
    }
    OfxPropertySetHandle middle = fetch(effect, time, between);
    for (OfxPropertySetHandle image : { middle, held[0], held[1] }) {
        if (image) {
            gEffectSuite->clipReleaseImage(image);
        }
    }

    return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
}

OfxStatus
heldFetchMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "HeldFetch");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        // one render call for the whole window
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);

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
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        // nothing: only the render action renders Source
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.HeldFetch", 1, 0, setHost, heldFetchMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
