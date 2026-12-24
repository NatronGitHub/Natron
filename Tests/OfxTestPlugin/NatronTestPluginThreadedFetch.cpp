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

// net.natron.test.ThreadedFetch (Tests/OfxMultiThreadSuite_Test.cpp, #2520): a filter whose render action calls
// multiThread() with 2 thread functions, each of which reads what the copy of the render's thread-local storage
// gives it: the Source image at the time of the render (clipGetImage), and its "value" parameter without a time
// (paramGetValue, which gives the value at the time of the render in a render action, kOfxParamSuite). The render
// then fills its output with 0. Counters ("ThreadedFetch.*"):
// - "image.<x1>_<y1>_<x2>_<y2>": a thread function that got a Source image, with these bounds;
// - "noImage": a thread function that got no Source image;
// - "value.<v>": a thread function that read the value v (rounded);
// - "otherThread": a thread function that ran in another thread than the render action;
// - "multiThread.failed": a multiThread() call that failed;
// - "pluginThread.image.<x1>_<y1>_<x2>_<y2>", "pluginThread.noImage": the render action also fetches the Source
//   image on a thread of its own, which the host doesn't know (not one of the multithread suite): whether it got an
//   image, and its bounds.
// - "render.image.<x1>_<y1>_<x2>_<y2>", "render.noImage": the Source image that the render action itself fetches,
//   before it calls multiThread(): the image of the view and mipmap level of the render, which the thread functions
//   must get too (#2603).

#include <cstring>
#include <sstream>
#include <string>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxMultiThread.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxMultiThreadSuiteV1* gThreadSuite = 0;

const std::string kPrefix("ThreadedFetch.");

// what the thread functions of a render need
struct RenderCall
{
    OfxImageEffectHandle effect;
    OfxTime time;
    std::thread::id callingThread;
};

// fetch the Source image at the time of the render, and count whether it was there
bool
fetchSource(const RenderCall* call,
            const std::string& counter)
{
    OfxImageClipHandle source = 0;
    OfxPropertySetHandle image = 0;

    if ( (gEffectSuite->clipGetHandle(call->effect, kOfxImageEffectSimpleSourceClipName, &source, 0) != kOfxStatOK) ||
         (gEffectSuite->clipGetImage(source, call->time, 0, &image) != kOfxStatOK) || !image ) {
        natronTestIncrementCounter(kPrefix + counter + "noImage");

        return false;
    }
    int bounds[4] = { 0, 0, 0, 0 };
    gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, bounds);
    std::ostringstream ss;
    ss << kPrefix << counter << "image." << bounds[0] << '_' << bounds[1] << '_' << bounds[2] << '_' << bounds[3];
    natronTestIncrementCounter( ss.str() );
    gEffectSuite->clipReleaseImage(image);

    return true;
}

void
fetchFunction(unsigned int /*threadIndex*/,
              unsigned int /*threadMax*/,
              void* customArg)
{
    const RenderCall* call = static_cast<const RenderCall*>(customArg);

    if (std::this_thread::get_id() != call->callingThread) {
        natronTestIncrementCounter(kPrefix + "otherThread");
    }
    fetchSource(call, "");
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double value = 0.;
    if ( (gEffectSuite->getParamSet(call->effect, &paramSet) == kOfxStatOK) &&
         (gParamSuite->paramGetHandle(paramSet, "value", &param, 0) == kOfxStatOK) &&
         (gParamSuite->paramGetValue(param, &value) == kOfxStatOK) ) {
        std::ostringstream ss;
        ss << kPrefix << "value." << (int)(value + 0.5);
        natronTestIncrementCounter( ss.str() );
    }
}

OfxStatus
threadedFetchMain(const char* action,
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
        gThreadSuite = (const OfxMultiThreadSuiteV1*)gHost->fetchSuite(gHost->host, kOfxMultiThreadSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite && gThreadSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ThreadedFetch");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        // one render call for the whole window, so that each render makes one multiThread() call
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        const char* clips[] = { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName };
        OfxPropertySetHandle props;
        for (int i = 0; i < 2; ++i) {
            OfxStatus stat = gEffectSuite->clipDefine(effect, clips[i], &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        }
        OfxParamSetHandle paramSet = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "value", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        RenderCall call;
        call.effect = effect;
        call.time = 0.;
        call.callingThread = std::this_thread::get_id();
        if (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &call.time) != kOfxStatOK) {
            natronTestIncrementCounter(kPrefix + "multiThread.failed");
        } else {
            (void)fetchSource(&call, "render.");
            if (gThreadSuite->multiThread(fetchFunction, 2, &call) != kOfxStatOK) {
                natronTestIncrementCounter(kPrefix + "multiThread.failed");
            }
        }
        std::thread pluginThread([&call]() {
            (void)fetchSource(&call, "pluginThread.");
        });
        pluginThread.join();

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ThreadedFetch", 1, 0, setHost, threadedFetchMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
