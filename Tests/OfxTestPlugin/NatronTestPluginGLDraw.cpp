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

// OpenGL plug-ins that really draw (Tests/OpenGLRender_Test.cpp, #1984): filters, kOfxImageEffectRenderFullySafe,
// with tiles, kOfxImageEffectPropOpenGLRenderSupported "true", whose OpenGL and CPU renders give the same pixels:
// - net.natron.test.GLDraw, RGBA, its "mode" parameter:
//   0: output = 0.5 * Source (OpenGL: a quad over the render window textured with clipLoadTexture's Source, in
//      GL_MODULATE with the colour 0.5);
//   1: output = 0.5 * the Source pixel at the bottom-left of the render window, fetched with clipGetImage (a CPU
//      image) during the OpenGL render (OpenGL: glClear with that colour, into the framebuffer the host bound);
//      it asks for no region of Source in getRegionsOfInterest, so that Natron renders Source during the action;
//   2: a gradient, output = ((x + 0.5) / 4096, (y + 0.5) / 4096, 0.25, 1) (OpenGL: a quad with those colours at the
//      corners of the render window), Source unused;
//   its Source accepts a folded transform (kFnOfxImageEffectCanTransform), as the image or the texture of mode 0 gets it:
//   the plug-in doesn't apply it, but sets the counters sourceTx (the x translation of kFnOfxPropMatrix2D, rounded) and
//   sourceEdges (kNatronOfxImageEffectPropTransformEdges), -1 without the property;
// - net.natron.test.GLDrawXY: the same with a two-component (XY) output, which HostSupport can't give as an
//   OpenGL texture: Natron renders it on the CPU (zeros);
// - net.natron.test.GLDrawNeeded: GLDraw with kOfxImageEffectPropOpenGLRenderSupported "needed" (its CPU render fails);
// - net.natron.test.GLDrawMasked: GLDraw with the host's masking (kNatronOfxImageEffectPropHostMasking): Natron adds a
//   Mask input, with its "maskChannel_Mask" menu, and blends Source and the render with the mask (#2196);
// - net.natron.test.TileFetcher: a CPU filter rendered in tiles in parallel (kOfxImageEffectRenderFullySafe, host
//   frame threading), which asks for no region of Source in getRegionsOfInterest and fetches the render window of
//   Source in its render action, so that the tiles render Source (#1927). It counts its renders ("TileFetcher.renders")
//   and the threads they ran on ("TileFetcher.threads", reset when a test sets it to 0); output = Source.
// - net.natron.test.ThreadFetcher: a CPU filter without tiles whose render calls multiThread() with 2 threads
//   (#2131): it counts multiThreadNumCPUs() ("ThreadFetcher.numCPUs"), the threadMax its thread functions get
//   ("ThreadFetcher.nThreads") and their calls ("ThreadFetcher.calls"); output = Source.
// - net.natron.test.InputFetcher: a CPU filter whose kOfxActionInstanceChanged fetches the image of Source when Source
//   or its "fetch" parameter changed (#2201), and counts the images it got ("InputFetcher.fetched") and the fetches
//   that failed ("InputFetcher.fetchFailed"); output = Source.
// - net.natron.test.PairFetcher: a CPU filter without tiles with two inputs, Source and Other, which asks for no region
//   of them in getRegionsOfInterest and fetches the render window of Source, then of Other, in its render action, so
//   that Natron renders them there, one after the other (#2129); it fails if either fetch failed; output = Source.
// Counters ("<label>.*", the label is GLDraw, GLDrawXY, GLDrawNeeded or GLDrawMasked): glRenders, cpuRenders, attach,
// detach, and textureFailed (a clipLoadTexture or clipGetImage of mode 0 or 1 that failed); attachData, the attachments
// whose outArgs have Natron's context data (kNatronOfxImageEffectPropOpenGLContextData, ofxNatron.h, left NULL), and
// detachData, the detachments whose inArgs give it back (NULL). While the counter "<label>.messageInGLRender" (or
// "<label>.messageInDetach") is set, the OpenGL render (or kOfxActionOpenGLContextDetached) posts a message with the
// message suite, "<label>: a message in the OpenGL render" (or "... in Detached"), as a plug-in that reports a problem
// to the user: 1, an error on the instance; 2, a question on the instance; 3, a message (kOfxMessageMessage) with a
// NULL handle, on the host. It counts them (messages) and keeps the status of the last one (messageStatus).
// While the counter "<label>.failGLMode" is set, to a mode + 1, the OpenGL renders of the instances in that mode return
// kOfxStatGPURenderFailed after they drew.
// A test can give a function that the next kOfxActionDestroyInstance of one of them calls, once
// (NatronTestPluginSetGLDrawDestroyHook(), e.g. what a dialog opened there would do: run the host's event loop, #2133).

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#include <ofxCore.h>
#include <ofxGPURender.h>
#include <ofxImageEffect.h>
#include <ofxMessage.h>
#include <ofxMultiThread.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

#ifndef GL_TEXTURE_RECTANGLE
#define GL_TEXTURE_RECTANGLE 0x84F5
#endif

namespace {
// the function of NatronTestPluginSetGLDrawDestroyHook()
std::atomic<void (*)()> gDestroyHook{nullptr};
} // anonymous namespace

extern "C" {
// For the tests: hook is called by the next kOfxActionDestroyInstance of a GLDraw plug-in, once (nullptr: none).
OfxExport void NatronTestPluginSetGLDrawDestroyHook( void (*hook)() );

OfxExport void
NatronTestPluginSetGLDrawDestroyHook( void (*hook)() )
{
    gDestroyHook = hook;
}
} // extern "C"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxImageEffectOpenGLRenderSuiteV1* gGLSuite = 0;
const OfxMultiThreadSuiteV1* gThreadSuite = 0;
const OfxMessageSuiteV1* gMessageSuite = 0;

// (OpenGL clamps the vertex colours to [0, 1]: for images up to 4096 pixels)
const double kGradientScale = 4096.;

OfxImageClipHandle
getClip(OfxImageEffectHandle effect,
        const char* name)
{
    OfxImageClipHandle clip = 0;

    return (gEffectSuite->clipGetHandle(effect, name, &clip, 0) == kOfxStatOK) ? clip : 0;
}

int
getMode(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    int mode = 0;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) &&
         (gParamSuite->paramGetHandle(paramSet, "mode", &param, 0) == kOfxStatOK) ) {
        gParamSuite->paramGetValue(param, &mode);
    }

    return mode;
}

// the RGBA float pixel (x, y) of an image, nullptr if outside
const float*
pixel(OfxPropertySetHandle image,
      int x,
      int y)
{
    void* data = 0;
    int bounds[4] = { 0, 0, 0, 0 };
    int rowBytes = 0;

    gPropSuite->propGetPointer(image, kOfxImagePropData, 0, &data);
    gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, bounds);
    gPropSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &rowBytes);
    if ( !data || (x < bounds[0]) || (x >= bounds[2]) || (y < bounds[1]) || (y >= bounds[3]) ) {
        return 0;
    }

    return reinterpret_cast<const float*>( static_cast<const char*>(data) + (std::size_t)(y - bounds[1]) * rowBytes ) +
           (std::size_t)(x - bounds[0]) * 4;
}

// the counters of the transform attached to the Source image (or texture): <label>.sourceTx and <label>.sourceEdges
void
countSourceTransform(OfxPropertySetHandle source,
                     const std::string& label)
{
    double tx = -1.;
    int edges = -1;

    if (gPropSuite->propGetDouble(source, kFnOfxPropMatrix2D, 2, &tx) != kOfxStatOK) {
        tx = -1.;
    }
    if (gPropSuite->propGetInt(source, kNatronOfxImageEffectPropTransformEdges, 0, &edges) != kOfxStatOK) {
        edges = -1;
    }
    natronTestSetCounter( label + ".sourceTx", (int)std::lround(tx) );
    natronTestSetCounter(label + ".sourceEdges", edges);
}

// the CPU render of the render window
OfxStatus
renderCPU(OfxImageEffectHandle effect,
          OfxTime time,
          const int window[4],
          int mode,
          bool xy,
          const std::string& label)
{
    OfxPropertySetHandle output = 0;
    if (gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectOutputClipName), time, 0, &output) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    OfxPropertySetHandle source = 0;
    if (mode != 2) {
        gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectSimpleSourceClipName), time, 0, &source);
    }
    if ( source && (mode == 0) ) {
        countSourceTransform(source, label);
    }
    void* data = 0;
    int bounds[4] = { 0, 0, 0, 0 };
    int rowBytes = 0;
    gPropSuite->propGetPointer(output, kOfxImagePropData, 0, &data);
    gPropSuite->propGetIntN(output, kOfxImagePropBounds, 4, bounds);
    gPropSuite->propGetInt(output, kOfxImagePropRowBytes, 0, &rowBytes);
    const int nComps = xy ? 2 : 4;
    const float* corner = source ? pixel(source, window[0], window[1]) : 0;
    for (int y = window[1]; y < window[3]; ++y) {
        if ( (y < bounds[1]) || (y >= bounds[3]) || !data ) {
            continue;
        }
        float* dst = reinterpret_cast<float*>( static_cast<char*>(data) + (std::size_t)(y - bounds[1]) * rowBytes );
        for (int x = window[0]; x < window[2]; ++x) {
            if ( (x < bounds[0]) || (x >= bounds[2]) ) {
                continue;
            }
            float* p = dst + (std::size_t)(x - bounds[0]) * nComps;
            if (xy) {
                p[0] = p[1] = 0.f;
                continue;
            }
            const float* src = (mode == 0 && source) ? pixel(source, x, y) : (mode == 1 ? corner : 0);
            for (int c = 0; c < 4; ++c) {
                if (mode == 2) {
                    const float v[4] = { (float)( (x + 0.5) / kGradientScale ), (float)( (y + 0.5) / kGradientScale ), 0.25f, 1.f };
                    p[c] = v[c];
                } else {
                    p[c] = src ? 0.5f * src[c] : 0.f;
                }
            }
        }
    }
    if (source) {
        gEffectSuite->clipReleaseImage(source);
    }
    gEffectSuite->clipReleaseImage(output);

    return kOfxStatOK;
}

// the message that the counter label + counter asks for (see above), "<label>: a message <where>"
void
postMessage(OfxImageEffectHandle effect,
            const std::string& label,
            const char* counter,
            const char* where)
{
    const int kind = natronTestGetCounter(label + counter);

    if ( !gMessageSuite || (kind < 1) || (kind > 3) ) {
        return;
    }
    const char* const type = kind == 1 ? kOfxMessageError : (kind == 2 ? kOfxMessageQuestion : kOfxMessageMessage);
    void* const handle = kind == 3 ? 0 : (void*)effect;
    const OfxStatus stat = gMessageSuite->message(handle, type, 0, "%s: a message %s", label.c_str(), where);
    natronTestSetCounter(label + ".messageStatus", stat);
    natronTestIncrementCounter(label + ".messages");
}

// the OpenGL render of the render window: the host bound the output texture as the render target, with the viewport
// on it, and Natron set an orthographic projection of the render window
OfxStatus
renderGL(OfxImageEffectHandle effect,
         OfxTime time,
         const int window[4],
         int mode,
         const std::string& label)
{
    const double x1 = window[0], y1 = window[1], x2 = window[2], y2 = window[3];

    postMessage(effect, label, ".messageInGLRender", "in the OpenGL render");
    if (mode == 0) {
        OfxPropertySetHandle texture = 0;
        if ( gGLSuite->clipLoadTexture(getClip(effect, kOfxImageEffectSimpleSourceClipName), time, kOfxBitDepthFloat, 0, &texture) !=
             kOfxStatOK ) {
            natronTestIncrementCounter(label + ".textureFailed");

            return kOfxStatErrMemory;
        }
        countSourceTransform(texture, label);
        int index = 0, target = GL_TEXTURE_2D;
        int tb[4] = { 0, 0, 0, 0 };
        gPropSuite->propGetInt(texture, kOfxImageEffectPropOpenGLTextureIndex, 0, &index);
        gPropSuite->propGetInt(texture, kOfxImageEffectPropOpenGLTextureTarget, 0, &target);
        gPropSuite->propGetIntN(texture, kOfxImagePropBounds, 4, tb);
        const double w = tb[2] - tb[0], h = tb[3] - tb[1];
        // texture coordinates of the render window corners (normalized, or in pixels for a rectangle texture)
        double s1 = x1 - tb[0], t1 = y1 - tb[1], s2 = x2 - tb[0], t2 = y2 - tb[1];
        if ( (target != GL_TEXTURE_RECTANGLE) && (w > 0) && (h > 0) ) {
            s1 /= w; s2 /= w; t1 /= h; t2 /= h;
        }
        glEnable(target);
        glBindTexture(target, index);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glColor4f(0.5f, 0.5f, 0.5f, 0.5f);
        glBegin(GL_QUADS);
        glTexCoord2d(s1, t1); glVertex2d(x1, y1);
        glTexCoord2d(s2, t1); glVertex2d(x2, y1);
        glTexCoord2d(s2, t2); glVertex2d(x2, y2);
        glTexCoord2d(s1, t2); glVertex2d(x1, y2);
        glEnd();
        glBindTexture(target, 0);
        glDisable(target);
        gGLSuite->clipFreeTexture(texture);
    } else if (mode == 1) {
        // a CPU image in the OpenGL render: Natron renders Source now, maybe with OpenGL on this context
        OfxPropertySetHandle source = 0;
        if (gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectSimpleSourceClipName), time, 0, &source) != kOfxStatOK) {
            natronTestIncrementCounter(label + ".textureFailed");

            return kOfxStatErrMemory;
        }
        const float* p = pixel(source, window[0], window[1]);
        const float c[4] = { p ? p[0] : 0.f, p ? p[1] : 0.f, p ? p[2] : 0.f, p ? p[3] : 0.f };
        gEffectSuite->clipReleaseImage(source);
        // into the framebuffer and the viewport the host bound (again, after the fetch)
        glClearColor(0.5f * c[0], 0.5f * c[1], 0.5f * c[2], 0.5f * c[3]);
        glClear(GL_COLOR_BUFFER_BIT);
    } else {
        glDisable(GL_TEXTURE_2D);
        glBegin(GL_QUADS);
        glColor4d(x1 / kGradientScale, y1 / kGradientScale, 0.25, 1.); glVertex2d(x1, y1);
        glColor4d(x2 / kGradientScale, y1 / kGradientScale, 0.25, 1.); glVertex2d(x2, y1);
        glColor4d(x2 / kGradientScale, y2 / kGradientScale, 0.25, 1.); glVertex2d(x2, y2);
        glColor4d(x1 / kGradientScale, y2 / kGradientScale, 0.25, 1.); glVertex2d(x1, y2);
        glEnd();
    }
    glFinish();

    return kOfxStatOK;
}

OfxStatus
loadSuites()
{
    if (!gHost) {
        return kOfxStatErrMissingHostFeature;
    }
    gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
    gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
    gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
    gGLSuite = (const OfxImageEffectOpenGLRenderSuiteV1*)gHost->fetchSuite(gHost->host, kOfxOpenGLRenderSuite, 1);
    gThreadSuite = (const OfxMultiThreadSuiteV1*)gHost->fetchSuite(gHost->host, kOfxMultiThreadSuite, 1);
    gMessageSuite = (const OfxMessageSuiteV1*)gHost->fetchSuite(gHost->host, kOfxMessageSuite, 1);

    return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
}

// output = Source in window, Source fetched (rendered) now
OfxStatus
copySource(OfxImageEffectHandle effect,
           OfxTime time,
           const int window[4])
{
    // the render window of Source, rendered now (not before the action)
    const OfxRectD region = { (double)window[0], (double)window[1], (double)window[2], (double)window[3] };
    OfxPropertySetHandle source = 0;
    OfxPropertySetHandle output = 0;
    if ( (gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectSimpleSourceClipName), time, &region, &source) != kOfxStatOK) ||
         (gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectOutputClipName), time, 0, &output) != kOfxStatOK) ) {
        if (source) {
            gEffectSuite->clipReleaseImage(source);
        }

        return kOfxStatFailed;
    }
    void* data = 0;
    int bounds[4] = { 0, 0, 0, 0 };
    int rowBytes = 0;
    gPropSuite->propGetPointer(output, kOfxImagePropData, 0, &data);
    gPropSuite->propGetIntN(output, kOfxImagePropBounds, 4, bounds);
    gPropSuite->propGetInt(output, kOfxImagePropRowBytes, 0, &rowBytes);
    for (int y = window[1]; y < window[3]; ++y) {
        for (int x = window[0]; x < window[2]; ++x) {
            const float* src = pixel(source, x, y);
            if ( !data || (x < bounds[0]) || (x >= bounds[2]) || (y < bounds[1]) || (y >= bounds[3]) ) {
                continue;
            }
            float* dst = reinterpret_cast<float*>( static_cast<char*>(data) + (std::size_t)(y - bounds[1]) * rowBytes ) +
                         (std::size_t)(x - bounds[0]) * 4;
            for (int c = 0; c < 4; ++c) {
                dst[c] = src ? src[c] : 0.f;
            }
        }
    }
    gEffectSuite->clipReleaseImage(source);
    gEffectSuite->clipReleaseImage(output);

    return kOfxStatOK;
}

std::mutex gTileMutex;
std::set<std::thread::id> gTileThreads; // guarded by gTileMutex

// net.natron.test.TileFetcher
OfxStatus
tileFetcherMain(const char* action,
                const void* handle,
                OfxPropertySetHandle inArgs,
                OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "TileFetcher");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultiResolution, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        if ( (gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        const OfxRectD empty = { 0., 0., 0., 0. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, &empty.x1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int window[4] = { 0, 0, 0, 0 };
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);
        {
            std::lock_guard<std::mutex> k(gTileMutex);
            if (natronTestGetCounter("TileFetcher.threads") == 0) {
                gTileThreads.clear();
            }
            gTileThreads.insert( std::this_thread::get_id() );
            natronTestSetCounter( "TileFetcher.threads", (int)gTileThreads.size() );
        }
        natronTestIncrementCounter("TileFetcher.renders");
        return copySource(effect, time, window);
    }

    return kOfxStatReplyDefault;
}

// net.natron.test.ThreadFetcher: thread functions of the multi-thread suite
void
threadFetcherFunction(unsigned int /*threadIndex*/,
                      unsigned int threadMax,
                      void* /*customArg*/)
{
    natronTestIncrementCounter("ThreadFetcher.calls");
    natronTestSetCounter("ThreadFetcher.nThreads", (int)threadMax);
}

OfxStatus
threadFetcherMain(const char* action,
                  const void* handle,
                  OfxPropertySetHandle inArgs,
                  OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        const OfxStatus stat = loadSuites();

        return ( (stat == kOfxStatOK) && !gThreadSuite ) ? kOfxStatErrMissingHostFeature : stat;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ThreadFetcher");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultiResolution, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        if ( (gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int window[4] = { 0, 0, 0, 0 };
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);
        unsigned int nCPUs = 0;
        if (gThreadSuite->multiThreadNumCPUs(&nCPUs) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        natronTestSetCounter("ThreadFetcher.numCPUs", (int)nCPUs);
        // 2 threads, whatever multiThreadNumCPUs gave
        if (gThreadSuite->multiThread(threadFetcherFunction, 2, 0) != kOfxStatOK) {
            return kOfxStatFailed;
        }

        return copySource(effect, time, window);
    }

    return kOfxStatReplyDefault;
}

// what distinguishes the GLDraw plug-ins
struct GLDrawVariant
{
    std::string label;                          // of the plug-in, and the prefix of its counters
    bool xy = false;                            // a two-component (XY) output
    const char* openGLRenderSupported = "true"; // kOfxImageEffectPropOpenGLRenderSupported
    bool hostMasking = false;                   // kNatronOfxImageEffectPropHostMasking
};

// net.natron.test.InputFetcher. "Images may be fetched from an attached clip in the following situations... in the
// kOfxImageEffectActionRender action; in the kOfxActionInstanceChanged and kOfxActionEndInstanceChanged actions with a
// kOfxPropChangeReason of kOfxChangeUserEdited" (Documentation/sources/Reference/ofxImageClip.rst)
OfxStatus
inputFetcherMain(const char* action,
                 const void* handle,
                 OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "InputFetcher");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultiResolution, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        if ( (gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        OfxParamSetHandle paramSet = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "fetch", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* type = 0;
        const char* name = 0;
        const char* reason = 0;
        OfxTime time = 0.;
        gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type);
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);
        gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason);
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        if ( !reason || (std::strcmp(reason, kOfxChangeUserEdited) != 0) ) {
            return kOfxStatReplyDefault;
        }
        const bool sourceChanged = type && name && (std::strcmp(type, kOfxTypeClip) == 0) &&
                                   (std::strcmp(name, kOfxImageEffectSimpleSourceClipName) == 0);
        const bool fetchChanged = type && name && (std::strcmp(type, kOfxTypeParameter) == 0) && (std::strcmp(name, "fetch") == 0);
        if (!sourceChanged && !fetchChanged) {
            return kOfxStatReplyDefault;
        }
        OfxImageClipHandle source = getClip(effect, kOfxImageEffectSimpleSourceClipName);
        int connected = 0;
        OfxPropertySetHandle clipProps = 0;
        if ( source && (gEffectSuite->clipGetPropertySet(source, &clipProps) == kOfxStatOK) ) {
            gPropSuite->propGetInt(clipProps, kOfxImageClipPropConnected, 0, &connected);
        }
        if (!connected) {
            return kOfxStatOK; // (disconnected)
        }
        OfxPropertySetHandle image = 0;
        if ( (gEffectSuite->clipGetImage(source, time, 0, &image) == kOfxStatOK) && image ) {
            natronTestIncrementCounter("InputFetcher.fetched");
            gEffectSuite->clipReleaseImage(image);
        } else {
            natronTestIncrementCounter("InputFetcher.fetchFailed");
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int window[4] = { 0, 0, 0, 0 };
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);

        return copySource(effect, time, window);
    }

    return kOfxStatReplyDefault;
}

// net.natron.test.PairFetcher, and PairFetcherNoMultiResolution, the same without multi-resolution support
#define kPairFetcherOtherClipName "Other"
template <bool MultiResolution>
OfxStatus
pairFetcherMain(const char* action,
                const void* handle,
                OfxPropertySetHandle inArgs,
                OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, MultiResolution ? "PairFetcher" : "PairFetcherNoMultiResolution");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGeneral);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPluginPropHostFrameThreading, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultiResolution, 0, MultiResolution ? 1 : 0);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        for (const char * name : { kOfxImageEffectSimpleSourceClipName, kPairFetcherOtherClipName, kOfxImageEffectOutputClipName }) {
            if (gEffectSuite->clipDefine(effect, name, &props) != kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
            gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        const OfxRectD empty = { 0., 0., 0., 0. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, &empty.x1);
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kPairFetcherOtherClipName, 4, &empty.x1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int window[4] = { 0, 0, 0, 0 };
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);
        // Source (and the output), rendered now, then Other, whether Source rendered or not
        const OfxStatus stat = copySource(effect, time, window);
        const OfxRectD region = { (double)window[0], (double)window[1], (double)window[2], (double)window[3] };
        OfxPropertySetHandle other = 0;
        if ( (gEffectSuite->clipGetImage(getClip(effect, kPairFetcherOtherClipName), time, &region, &other) != kOfxStatOK) ||
             !other ) {
            return kOfxStatFailed;
        }
        gEffectSuite->clipReleaseImage(other);

        return stat;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
pluginMain(const char* action,
           OfxImageEffectHandle effect,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle outArgs,
           const GLDrawVariant& variant)
{
    const std::string& label = variant.label;
    const bool xy = variant.xy;
    const char* const openGLRenderSupported = variant.openGLRenderSupported;
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        if ( void (*hook)() = gDestroyHook.exchange(nullptr) ) {
            hook();
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, label.c_str());
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultiResolution, 0, 1);
        gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, gGLSuite ? openGLRenderSupported : "false");
        if (variant.hostMasking) {
            gPropSuite->propSetInt(props, kNatronOfxImageEffectPropHostMasking, 0, 1);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageClipPropIsMask, 0, 0);
        gPropSuite->propSetInt(props, kFnOfxImageEffectCanTransform, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, xy ? kNatronOfxImageComponentXY : kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        OfxParamSetHandle paramSet = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "mode", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 0);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionOpenGLContextAttached) == 0) {
        natronTestIncrementCounter(label + ".attach");
        // Natron's context data (ofxNatron.h) is in outArgs. The plug-in leaves it NULL: a plug-in with context data
        // is attached to several contexts at once (HostSupport's OpenGL::Attachment), which the other tests don't want
        void* contextData = 0;
        if ( outArgs &&
             (gPropSuite->propGetPointer(outArgs, kNatronOfxImageEffectPropOpenGLContextData, 0, &contextData) == kOfxStatOK) ) {
            natronTestIncrementCounter(label + ".attachData");
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionOpenGLContextDetached) == 0) {
        natronTestIncrementCounter(label + ".detach");
        postMessage(effect, label, ".messageInDetach", "in Detached");
        void* contextData = 0;
        if ( inArgs &&
             (gPropSuite->propGetPointer(inArgs, kNatronOfxImageEffectPropOpenGLContextData, 0, &contextData) == kOfxStatOK) &&
             !contextData ) {
            natronTestIncrementCounter(label + ".detachData");
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        if (getMode(effect) != 1) {
            return kOfxStatReplyDefault;
        }
        // nothing: Natron renders Source only when the action fetches it
        const OfxRectD empty = { 0., 0., 0., 0. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, &empty.x1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int window[4] = { 0, 0, 0, 0 };
        int openGLEnabled = 0;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);
        gPropSuite->propGetInt(inArgs, kOfxImageEffectPropOpenGLEnabled, 0, &openGLEnabled);
        const int mode = getMode(effect);
        if (openGLEnabled && gGLSuite) {
            natronTestIncrementCounter(label + ".glRenders");

            const OfxStatus stat = renderGL(effect, time, window, mode, label);

            return (natronTestGetCounter(label + ".failGLMode") == mode + 1) ? kOfxStatGPURenderFailed : stat;
        }
        natronTestIncrementCounter(label + ".cpuRenders");
        if (std::strcmp(openGLRenderSupported, "needed") == 0) {
            return kOfxStatFailed; // no CPU render
        }

        return renderCPU(effect, time, window, mode, xy, label);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
glDrawMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle outArgs)
{
    static const GLDrawVariant variant{ "GLDraw" };

    return pluginMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, variant);
}

OfxStatus
glDrawXYMain(const char* action,
             const void* handle,
             OfxPropertySetHandle inArgs,
             OfxPropertySetHandle outArgs)
{
    static const GLDrawVariant variant{ "GLDrawXY", true };

    return pluginMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, variant);
}

OfxStatus
glDrawNeededMain(const char* action,
                 const void* handle,
                 OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle outArgs)
{
    static const GLDrawVariant variant{ "GLDrawNeeded", false, "needed" };

    return pluginMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, variant);
}

OfxStatus
glDrawMaskedMain(const char* action,
                 const void* handle,
                 OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle outArgs)
{
    static const GLDrawVariant variant{ "GLDrawMasked", false, "true", true };

    return pluginMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, variant);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLDraw", 1, 0, setHost, glDrawMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLDrawXY", 1, 0, setHost, glDrawXYMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLDrawNeeded", 1, 0, setHost, glDrawNeededMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.TileFetcher", 1, 0, setHost, tileFetcherMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ThreadFetcher", 1, 0, setHost, threadFetcherMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLDrawMasked", 1, 0, setHost, glDrawMaskedMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.InputFetcher", 1, 0, setHost, inputFetcherMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.PairFetcher", 1, 0, setHost, pairFetcherMain<true> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.PairFetcherNoMultiResolution", 1, 0, setHost, pairFetcherMain<false> },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]),
    NatronTestPluginRegistrar(&gPlugins[2]), NatronTestPluginRegistrar(&gPlugins[3]),
    NatronTestPluginRegistrar(&gPlugins[4]), NatronTestPluginRegistrar(&gPlugins[5]),
    NatronTestPluginRegistrar(&gPlugins[6]), NatronTestPluginRegistrar(&gPlugins[7]),
    NatronTestPluginRegistrar(&gPlugins[8]),
};
} // anonymous namespace
