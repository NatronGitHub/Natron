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

// net.natron.test.ImageId (Tests/OfxImageIdentifier_Test.cpp, #1913): a filter whose render action fetches its whole
// Source image at the render time and stores a hash of its kOfxImagePropUniqueIdentifier in the counter
// "ImageId.level<l>", where l is the mipmap level of the render (render scale 1/2^l), and counts its fetches in
// "ImageId.fetched". It fetches the image a second time, and counts in "ImageId.changed" a second identifier that
// differs from the first. It fills its output with 0.

#include <cmath>
#include <cstring>
#include <functional>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

// the kOfxImagePropUniqueIdentifier of the whole Source image at time, "" if it can't be fetched
std::string
identifier(OfxImageEffectHandle effect,
           OfxTime time)
{
    OfxImageClipHandle source = 0;
    OfxPropertySetHandle image = 0;
    const char* id = 0;
    std::string ret;

    if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &source, 0) == kOfxStatOK) &&
         (gEffectSuite->clipGetImage(source, time, 0, &image) == kOfxStatOK) && image ) {
        if ( (gPropSuite->propGetString(image, kOfxImagePropUniqueIdentifier, 0, &id) == kOfxStatOK) && id ) {
            ret = id;
        }
        gEffectSuite->clipReleaseImage(image);
    }

    return ret;
}

OfxStatus
render(OfxImageEffectHandle effect,
       OfxPropertySetHandle inArgs)
{
    OfxTime time = 0.;
    double scale = 1.;

    gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    gPropSuite->propGetDouble(inArgs, kOfxImageEffectPropRenderScale, 0, &scale);
    const std::string first = identifier(effect, time);
    if ( !first.empty() ) {
        natronTestIncrementCounter("ImageId.fetched");
        const int level = (int)std::lround( -std::log2(scale) );
        natronTestSetCounter( "ImageId.level" + std::to_string(level), (int)( std::hash<std::string>()(first) & 0x7fffffff ) );
        if (identifier(effect, time) != first) {
            natronTestIncrementCounter("ImageId.changed");
        }
    }

    return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
}

OfxStatus
imageIdMain(const char* action,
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

        return (gPropSuite && gEffectSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ImageId");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ImageId", 1, 0, setHost, imageIdMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
