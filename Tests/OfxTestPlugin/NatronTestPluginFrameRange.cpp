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

// net.natron.test.FrameRange (Tests/OfxFrameRange_Test.cpp, #2439): a generator whose time domain is 10..20. In
// kOfxActionCreateInstance, before the host has initialized the instance, it reads the frame range of its Output
// clip, which asks the host for the frame range of the effect itself. It counts "FrameRange.readInCreate", and
// "FrameRange.defaultInCreate" if it read the default frame range of an effect without inputs, INT_MIN..INT_MAX
// (EffectInstance::getFrameRange()).
// net.natron.test.FrameRange30to40 (Tests/OfxFrameRange_Test.cpp, #3010): the same generator, with the time domain
// 30..40 and no counters, to tell two inputs' frame ranges apart.
// net.natron.test.FrameRangeFailed (Tests/OfxFrameRange_Test.cpp, #1913): the same generator, whose
// kOfxImageEffectActionGetTimeDomain returns kOfxStatFailed ("kOfxStatFailed" is one of its documented return
// codes, ofxImageEffect.h): the host must then use the default frame range.

#include <cstring>
#include <limits>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

// the plug-in whose time domain is first..last; counted: it counts its reads in kOfxActionCreateInstance
OfxStatus
frameRangePluginMain(double first,
                     double last,
                     bool counted,
                     OfxStatus timeDomainStatus,
                     const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0,
                                  counted ? "FrameRange" : (timeDomainStatus == kOfxStatOK) ? "FrameRange30to40" : "FrameRangeFailed");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

        return kOfxStatOK;
    }
    if ( counted && (std::strcmp(action, kOfxActionCreateInstance) == 0) ) {
        OfxImageClipHandle clip = 0;
        OfxPropertySetHandle clipProps = 0;
        double range[2] = { 0., 0. };
        if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectOutputClipName, &clip, &clipProps) == kOfxStatOK) &&
             (gPropSuite->propGetDoubleN(clipProps, kOfxImageEffectPropFrameRange, 2, range) == kOfxStatOK) ) {
            natronTestIncrementCounter("FrameRange.readInCreate");
            if ( (range[0] == std::numeric_limits<int>::min()) && (range[1] == std::numeric_limits<int>::max()) ) {
                natronTestIncrementCounter("FrameRange.defaultInCreate");
            }
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetTimeDomain) == 0) {
        if (timeDomainStatus != kOfxStatOK) {
            return timeDomainStatus;
        }
        double range[2] = { first, last };
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropFrameRange, 2, range);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
frameRangeMain(const char* action,
               const void* handle,
               OfxPropertySetHandle inArgs,
               OfxPropertySetHandle outArgs)
{
    return frameRangePluginMain(10., 20., true, kOfxStatOK, action, handle, inArgs, outArgs);
}

OfxStatus
frameRange30to40Main(const char* action,
                     const void* handle,
                     OfxPropertySetHandle inArgs,
                     OfxPropertySetHandle outArgs)
{
    return frameRangePluginMain(30., 40., false, kOfxStatOK, action, handle, inArgs, outArgs);
}

OfxStatus
frameRangeFailedMain(const char* action,
                     const void* handle,
                     OfxPropertySetHandle inArgs,
                     OfxPropertySetHandle outArgs)
{
    return frameRangePluginMain(30., 40., false, kOfxStatFailed, action, handle, inArgs, outArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.FrameRange", 1, 0, setHost, frameRangeMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.FrameRange30to40", 1, 0, setHost, frameRange30to40Main },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.FrameRangeFailed", 1, 0, setHost, frameRangeFailedMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
};
} // anonymous namespace
