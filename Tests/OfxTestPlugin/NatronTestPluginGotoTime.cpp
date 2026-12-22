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

// The plug-in of Tests/OfxGotoTime_Test.cpp: net.natron.test.GotoTime, a generator that calls gotoTime
// (OfxTimeLineSuiteV1, ofxTimeLine.h) in its actions, and records the status of each call, getTime and the value of its
// animated "value" parameter right after it, in counters (times and values rounded to integers, statuses as OfxStatus;
// the tests set the "...Status" counters and "GotoTime.triggerTimeChanged" to -1 first):
// - kOfxActionInstanceChanged of its "trigger" parameter, if "GotoTime.target" is not 0: gotoTime(that), as TrackerPM
//   does while it tracks; "GotoTime.triggerStatus", "GotoTime.triggerTime", "GotoTime.triggerValue", and
//   "GotoTime.triggerTimeChanged", the "GotoTime.timeChanged" count at the end of the action.
// - kOfxActionInstanceChanged of its "file" parameter (a file path), with the reason kOfxChangeTime, which Natron sends
//   on a time change: counts them ("GotoTime.timeChanged") and records the time ("GotoTime.timeChangedTime"); if
//   "GotoTime.nestedTarget" is not 0, gotoTime(that) in it: "GotoTime.nestedStatus", "GotoTime.nestedTime".
// - kOfxActionInstanceChanged of its "triggerMT" parameter: multiThread() with 2 thread functions, the last of which
//   (the one that runs on the calling thread, here the main thread, see OfxHost::multiThread()) calls
//   gotoTime("GotoTime.target"): "GotoTime.mtStatus", and how long the call took, "GotoTime.mtMilliseconds". (The
//   other runs on a spawned thread, whose copy of the caller's thread-local storage makes it fail as in an action.)
// - kOfxImageEffectActionRender, if "GotoTime.renderTarget" is not 0: gotoTime(that), "GotoTime.renderStatus".
// A reader variant, which the Read node wraps as its decoder, does the same: the Read node only wraps the bundled readers
// (ReadNode::isBundledReader()), so it has the ID of ReadKrita (openfx-arena), with a major above the real one's (no
// test uses the real one), and only the "natrontestgototime" file extension; its "file" parameter is its file name
// (kOfxImageEffectFileParamName). Warning: in the processes that load this bundle (the Tests binary, the NatronRenderer
// tests and the GUI tests), this is the newest ReadKrita, which reads nothing.

#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxMultiThread.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <ofxTimeLine.h>
#include <tuttle/ofxReadWrite.h>

#include "NatronTestPluginRegistry.h"

namespace
{
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxTimeLineSuiteV1* gTimeLineSuite = 0;
const OfxMultiThreadSuiteV1* gMultiThreadSuite = 0;

OfxParamHandle
getParam(OfxImageEffectHandle effect,
         const char* name)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ) {
        return 0;
    }

    return param;
}

int
rounded(double v)
{
    return (int)std::lround(v);
}

// gotoTime(target), then records its status, getTime and "value" (without a time) in the counters prefix + "Status",
// "Time" and "Value"
void
gotoTimeAndRecord(OfxImageEffectHandle effect,
                  int target,
                  const std::string& prefix)
{
    const OfxStatus stat = gTimeLineSuite->gotoTime(effect, target);
    double time = -1000.;
    gTimeLineSuite->getTime(effect, &time);
    double value = -1000.;
    OfxParamHandle param = getParam(effect, "value");
    if (param) {
        gParamSuite->paramGetValue(param, &value);
    }
    natronTestSetCounter(prefix + "Time", rounded(time));
    natronTestSetCounter(prefix + "Value", rounded(value));
    natronTestSetCounter(prefix + "Status", (int)stat);
}

// the thread function of "triggerMT": the last one, which runs on the thread that called multiThread(), calls gotoTime
void
gotoTimeThreadFunction(unsigned int threadIndex,
                       unsigned int threadMax,
                       void* customArg)
{
    if (threadIndex + 1 != threadMax) {
        return;
    }
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const OfxStatus stat = gTimeLineSuite->gotoTime( (OfxImageEffectHandle)customArg, natronTestGetCounter("GotoTime.target") );
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    natronTestSetCounter("GotoTime.mtMilliseconds", (int)ms);
    natronTestSetCounter("GotoTime.mtStatus", (int)stat);
}

OfxStatus
defineParam(OfxParamSetHandle paramSet,
            const char* type,
            const char* name,
            OfxPropertySetHandle* props)
{
    return paramSet ? gParamSuite->paramDefine(paramSet, type, name, props) : kOfxStatFailed;
}

OfxStatus
gotoTimeMain(bool isReader,
             const char* action,
             OfxImageEffectHandle effect,
             OfxPropertySetHandle inArgs)
{
    const char* const fileParam = isReader ? kOfxImageEffectFileParamName : "file";

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
        gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
        gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
        gTimeLineSuite = (const OfxTimeLineSuiteV1*)gHost->fetchSuite(gHost->host, kOfxTimeLineSuite, 1);
        gMultiThreadSuite = (const OfxMultiThreadSuiteV1*)gHost->fetchSuite(gHost->host, kOfxMultiThreadSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite && gTimeLineSuite && gMultiThreadSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, isReader ? "ReadGotoTimeTest" : "GotoTimeTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0,
                                  isReader ? kOfxImageEffectContextReader : kOfxImageEffectContextGenerator);
        if (isReader) {
            gPropSuite->propSetString(props, kTuttleOfxImageEffectPropSupportedExtensions, 0, "natrontestgototime");
            gPropSuite->propSetDouble(props, kTuttleOfxImageEffectPropEvaluation, 0, 50.);
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        OfxParamSetHandle paramSet = 0;
        gEffectSuite->getParamSet(effect, &paramSet);
        if ( (defineParam(paramSet, kOfxParamTypeDouble, "value", &props) != kOfxStatOK) ||
             (defineParam(paramSet, kOfxParamTypeInteger, "trigger", &props) != kOfxStatOK) ||
             (defineParam(paramSet, kOfxParamTypeInteger, "triggerMT", &props) != kOfxStatOK) ||
             (defineParam(paramSet, kOfxParamTypeString, fileParam, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropStringMode, 0, kOfxParamStringIsFilePath);
        gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, 1);

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        const char* reason = 0;
        double time = 0.;
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);
        gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason);
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        if (!name || !reason) {
            return kOfxStatFailed;
        }
        if ( (std::strcmp(name, "trigger") == 0) && (std::strcmp(reason, kOfxChangeTime) != 0) ) {
            const int target = natronTestGetCounter("GotoTime.target");
            if (target != 0) {
                gotoTimeAndRecord(effect, target, "GotoTime.trigger");
                natronTestSetCounter( "GotoTime.triggerTimeChanged", natronTestGetCounter("GotoTime.timeChanged") );
            }
        } else if ( (std::strcmp(name, "triggerMT") == 0) && (std::strcmp(reason, kOfxChangeTime) != 0) ) {
            gMultiThreadSuite->multiThread(gotoTimeThreadFunction, 2, (void*)effect);
        } else if ( (std::strcmp(name, fileParam) == 0) && (std::strcmp(reason, kOfxChangeTime) == 0) ) {
            natronTestIncrementCounter("GotoTime.timeChanged");
            natronTestSetCounter( "GotoTime.timeChangedTime", rounded(time) );
            const int nestedTarget = natronTestGetCounter("GotoTime.nestedTarget");
            if (nestedTarget != 0) {
                gotoTimeAndRecord(effect, nestedTarget, "GotoTime.nested");
            }
        }

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        const int renderTarget = natronTestGetCounter("GotoTime.renderTarget");
        if (renderTarget != 0) {
            natronTestSetCounter( "GotoTime.renderStatus", (int)gTimeLineSuite->gotoTime(effect, renderTarget) );
        }

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
generatorMain(const char* action,
              const void* handle,
              OfxPropertySetHandle inArgs,
              OfxPropertySetHandle /*outArgs*/)
{
    return gotoTimeMain(false, action, (OfxImageEffectHandle)handle, inArgs);
}

OfxStatus
readerMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle /*outArgs*/)
{
    return gotoTimeMain(true, action, (OfxImageEffectHandle)handle, inArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.GotoTime", 1, 0, setHost, generatorMain
};
// the ID of PLUGINID_OFX_READKRITA (Engine/EffectInstance.h), above the real one's major
OfxPlugin gReaderPlugin = {
    kOfxImageEffectPluginApi, 1, "fr.inria.openfx.ReadKrita", 90, 0, setHost, readerMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
NatronTestPluginRegistrar gReaderRegistrar(&gReaderPlugin);
} // anonymous namespace
