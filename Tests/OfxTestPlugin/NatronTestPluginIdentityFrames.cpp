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

// net.natron.test.IdentityFrames (Tests/IdentityFramesNeeded_Test.cpp, Tests/gui/test_overlay_time_identity.py, #254):
// a temporal filter whose identity answer and frames needed disagree, as those of a plug-in with a bug (FrameBlend
// of openfx-misc gave the time asked as its identity time, and the frame of its range as the frame needed, when its
// range was a single frame). kOfxImageEffectActionIsIdentity always returns Source, at the time t + "identityOffset"
// (t: the time of the action); kOfxImageEffectActionGetFramesNeeded asks for the frame "neededFrame" of Source only.
// Its region of definition is that of Source at its identity time. Its render action, which the host never needs to
// call (it is an identity everywhere), counts "IdentityFrames.render" and writes a black output image.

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

// the value of a Double parameter at time, 0 if it can't be read
double
paramAtTime(OfxImageEffectHandle effect,
            const char* name,
            OfxTime time)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double value = 0.;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return 0.;
    }

    return value;
}

OfxStatus
defineDouble(OfxParamSetHandle paramSet,
             const char* name)
{
    OfxPropertySetHandle props = 0;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxPropLabel, 0, name);
    gPropSuite->propSetDouble(props, kOfxParamPropMin, 0, -1000.);
    gPropSuite->propSetDouble(props, kOfxParamPropMax, 0, 1000.);

    return kOfxStatOK;
}

OfxStatus
identityFramesMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "IdentityFrames");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);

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
            if (i == 0) {
                gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);
            }
        }
        OfxParamSetHandle paramSet = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (defineDouble(paramSet, "identityOffset") != kOfxStatOK) ||
             (defineDouble(paramSet, "neededFrame") != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }
    OfxTime time = 0.;
    if ( inArgs && (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ) {
        time = 0.;
    }
    if (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) {
        gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);
        gPropSuite->propSetDouble(outArgs, kOfxPropTime, 0, time + paramAtTime(effect, "identityOffset", time));

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetFramesNeeded) == 0) {
        const double needed = paramAtTime(effect, "neededFrame", time);
        const double range[2] = { needed, needed };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropFrameRange_" kOfxImageEffectSimpleSourceClipName, 2, range);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        OfxImageClipHandle source = 0;
        OfxRectD rod;
        if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &source, 0) != kOfxStatOK) ||
             (gEffectSuite->clipGetRegionOfDefinition(source, time + paramAtTime(effect, "identityOffset", time), &rod) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, &rod.x1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        natronTestIncrementCounter("IdentityFrames.render");

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.IdentityFrames", 1, 0, setHost, identityFramesMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
