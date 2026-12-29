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
// - with the "handOff" parameter on, the thread functions don't do the above: thread function 0 fetches the Source
//   image and hands it to thread function 1, which releases it on its own thread while thread function 0 keeps
//   fetching and releasing Source images (as HostSupport releases an image on the thread that waits for the GPU
//   copy of it): "handOff.released" when thread function 1 released it, "handOff.otherThread" when that was on
//   another thread than the one that fetched it, "handOff.notTaken" when thread function 1 didn't take it within 10 s
//   (thread function 0 then released it).

#include <atomic>
#include <chrono>
#include <cstring>
#include <sstream>
#include <string>
#include <thread>

// RUNNING_ON_VALGRIND, where valgrind's header was there at build time (as in Tests/TestUtils.h, which the plug-in
// doesn't include)
#if defined(__has_include)
#if __has_include(<valgrind/valgrind.h>)
#include <valgrind/valgrind.h>
#endif
#endif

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
    bool handOff = false;
    // with handOff: the image that thread function 0 fetched, until thread function 1 takes it; the thread that
    // fetched it; and whether thread function 1 released it
    std::atomic<OfxPropertySetHandle> handedImage { nullptr };
    std::thread::id fetchingThread;
    std::atomic<bool> released { false };
};

// Whether the plug-in runs under valgrind, which runs one thread at a time (false where valgrind's header was not there
// at build time)
bool
runningOnValgrind()
{
#ifdef RUNNING_ON_VALGRIND

    return RUNNING_ON_VALGRIND != 0;
#else

    return false;
#endif
}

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

// the "handOff" variant of the thread functions (see the top of the file)
void
handOffFunction(unsigned int threadIndex,
                RenderCall* call)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    OfxImageClipHandle source = 0;

    if (gEffectSuite->clipGetHandle(call->effect, kOfxImageEffectSimpleSourceClipName, &source, 0) != kOfxStatOK) {
        natronTestIncrementCounter(kPrefix + "noImage");

        return;
    }
    if (threadIndex == 0) {
        OfxPropertySetHandle image = 0;
        if ( (gEffectSuite->clipGetImage(source, call->time, 0, &image) != kOfxStatOK) || !image ) {
            natronTestIncrementCounter(kPrefix + "noImage");

            return;
        }
        call->fetchingThread = std::this_thread::get_id();
        call->handedImage.store(image);
        // fetch and release other images of this thread while the other thread function releases the first one. Under
        // valgrind, which runs one thread at a time, this loop kept the turn from thread function 1 for the whole 10 s
        // on the GitHub runner: there, it sleeps 1 ms at each turn until thread function 1 takes the image (a yield can
        // leave it the turn, a sleep can't).
        const bool waitForTaker = runningOnValgrind();
        while ( !call->released.load() && (std::chrono::steady_clock::now() < deadline) ) {
            if ( waitForTaker && call->handedImage.load() ) {
                std::this_thread::sleep_for( std::chrono::milliseconds(1) );
            }
            OfxPropertySetHandle other = 0;
            if ( (gEffectSuite->clipGetImage(source, call->time, 0, &other) == kOfxStatOK) && other ) {
                gEffectSuite->clipReleaseImage(other);
            }
        }
        OfxPropertySetHandle notTaken = call->handedImage.exchange(nullptr);
        if (notTaken) {
            natronTestIncrementCounter(kPrefix + "handOff.notTaken");
            gEffectSuite->clipReleaseImage(notTaken);
        }

        return;
    }
    if (threadIndex == 1) {
        OfxPropertySetHandle image = 0;
        while ( !( image = call->handedImage.exchange(nullptr) ) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::yield();
        }
        if (image) {
            if (std::this_thread::get_id() != call->fetchingThread) {
                natronTestIncrementCounter(kPrefix + "handOff.otherThread");
            }
            gEffectSuite->clipReleaseImage(image);
            natronTestIncrementCounter(kPrefix + "handOff.released");
            call->released.store(true);
        }
    }
}

void
fetchFunction(unsigned int threadIndex,
              unsigned int /*threadMax*/,
              void* customArg)
{
    RenderCall* call = static_cast<RenderCall*>(customArg);

    if (call->handOff) {
        handOffFunction(threadIndex, call);

        return;
    }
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
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "value", &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "handOff", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        RenderCall call;
        call.effect = effect;
        call.time = 0.;
        call.callingThread = std::this_thread::get_id();
        OfxParamSetHandle paramSet = 0;
        OfxParamHandle handOff = 0;
        int handOffValue = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) &&
             (gParamSuite->paramGetHandle(paramSet, "handOff", &handOff, 0) == kOfxStatOK) &&
             (gParamSuite->paramGetValue(handOff, &handOffValue) == kOfxStatOK) ) {
            call.handOff = (handOffValue != 0);
        }
        if (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &call.time) != kOfxStatOK) {
            natronTestIncrementCounter(kPrefix + "multiThread.failed");
        } else {
            if (!call.handOff) {
                (void)fetchSource(&call, "render.");
            }
            if (gThreadSuite->multiThread(fetchFunction, 2, &call) != kOfxStatOK) {
                natronTestIncrementCounter(kPrefix + "multiThread.failed");
            }
        }
        if (!call.handOff) {
            std::thread pluginThread([&call]() {
                (void)fetchSource(&call, "pluginThread.");
            });
            pluginThread.join();
        }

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
