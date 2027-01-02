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

// OFX test plug-in for the chains of OpenGL renders (Engine/GPUChain.h), used by Tests/GPUChain_Test.cpp.
//
// net.natron.test.GLChain has an OpenGL render and a CPU render. Its inputs, Source and Other (optional), and its output
// are RGBA, RGB or Alpha, float, short or byte. Output = 0.5 * Source(x + tx, y) + 0.5 * Other(x, y), outside the images: black, or for Source
// with the "repeat" parameter, the image repeated (OpenGL only). Integer parameters:
// - components: of the output, 0 those of Source (RGBA without Source), 1 RGBA, 2 RGB, 3 Alpha;
// - depth: of the output, 0 that of the inputs (float without inputs), 1 byte, 2 short;
// - gradient: 1, the output is ((x + 0.5) / 4096, (y + 0.5) / 4096, 0.25, 0.75) instead, without the inputs;
// - tx: the region of interest is moved by it, so that a render window asks for other pixels of Source;
// - repeat: see above. The plug-in leaves the sampling parameters that it sets on the texture;
// - defaults: 1, the OpenGL render samples the texture of Source with the parameters that it has when it gets it;
// - junk: 1, the OpenGL render also writes the channels of the output texture that its components lack;
// - linear: 1, it leaves GL_LINEAR_MIPMAP_LINEAR on the output texture, which has no mipmaps (reads black);
// - fetches: how many times the OpenGL render loads and frees the texture of Source, 1 by default: it draws the last one;
// - cpuFetch: 1, the OpenGL render gets Source with clipGetImage and draws nothing else than its first pixel; 2, it does so
//   in a function of the multi-thread suite; 3, as 1, after it loaded and freed the texture of Source;
// - outputImage: 1, the OpenGL render also gets its output with clipGetImage, and writes its first pixel, which is dropped;
// - fail: 1, the OpenGL render returns kOfxStatGPURenderFailed after it drew;
// - nan: 1, the OpenGL render clears its output to NaN;
// - dt: the render asks for Source at the render time + dt;
// - identity: 1, the identity action says that the output is Source (at the render time + dt);
// - onlyInChain: 1, the instance renders on the GPU only between nodes that do (kNatronOfxImageEffectPropGPUOnlyInChain);
// - decline: 1, the instance has no OpenGL render (kOfxImageEffectPropOpenGLRenderSupported "false").
// Counters: GLChain.glRenders, GLChain.cpuRenders, GLChain.textureFailed and GLChain.outputImages (got with their pixels).
// net.natron.test.GLChainHalf is the same plug-in, which asks for half float textures (kOfxOpenGLPropPixelDepth), and
// net.natron.test.GLChainNeeded the same without a CPU render; net.natron.test.GLChainHost has the host's mask, mix and
// channel boxes, and net.natron.test.GLChainNoTiles renders whole images only.

#include <atomic>
#include <cstring>
#include <cstdint>
#include <limits>
#include <string>
#include <thread>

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
#include <ofxMultiThread.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include <ofxNatron.h>

#include "NatronTestPluginRegistry.h"

#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER 0x812D
#endif

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxImageEffectOpenGLRenderSuiteV1* gGLSuite = 0;
const OfxMultiThreadSuiteV1* gThreadSuite = 0;

const char* const kOther = "Other";
const char* const kParams[] = { "components", "depth", "gradient", "tx", "repeat", "defaults", "junk", "linear", "fetches", "cpuFetch", "outputImage", "fail", "nan", "dt", "identity", "onlyInChain", "decline" };
const double kGradientScale = 4096.; // (OpenGL clamps the vertex colours to [0, 1])

struct Image
{
    OfxPropertySetHandle handle = 0;
    void* data = 0;
    int bounds[4] = { 0, 0, 0, 0 };
    int rowBytes = 0;
    int nComps = 0;
    int maxValue = 0; // of a component, 0 for float
};

OfxImageClipHandle
getClip(OfxImageEffectHandle effect,
        const char* name)
{
    OfxImageClipHandle clip = 0;

    return (gEffectSuite->clipGetHandle(effect, name, &clip, 0) == kOfxStatOK) ? clip : 0;
}

bool
isConnected(OfxImageEffectHandle effect,
            const char* name)
{
    OfxPropertySetHandle props = 0;
    int connected = 0;
    if ( gEffectSuite->clipGetPropertySet(getClip(effect, name), &props) == kOfxStatOK ) {
        gPropSuite->propGetInt(props, kOfxImageClipPropConnected, 0, &connected);
    }

    return connected != 0;
}

int
getParam(OfxImageEffectHandle effect,
         const char* name)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    int v = 0;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) &&
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) == kOfxStatOK) ) {
        gParamSuite->paramGetValue(param, &v);
    }

    return v;
}

int
componentsCount(const char* components)
{
    return !components ? 0 : std::strcmp(components, kOfxImageComponentRGBA) == 0 ? 4 :
           std::strcmp(components, kOfxImageComponentRGB) == 0 ? 3 : std::strcmp(components, kOfxImageComponentAlpha) == 0 ? 1 : 0;
}

// the properties of an image or a texture
Image
describeImage(OfxPropertySetHandle handle)
{
    Image image;
    const char* components = 0;
    const char* depth = 0;
    image.handle = handle;
    gPropSuite->propGetPointer(handle, kOfxImagePropData, 0, &image.data);
    gPropSuite->propGetIntN(handle, kOfxImagePropBounds, 4, image.bounds);
    gPropSuite->propGetInt(handle, kOfxImagePropRowBytes, 0, &image.rowBytes);
    gPropSuite->propGetString(handle, kOfxImageEffectPropComponents, 0, &components);
    gPropSuite->propGetString(handle, kOfxImageEffectPropPixelDepth, 0, &depth);
    image.nComps = componentsCount(components);
    image.maxValue = !depth ? 0 : std::strcmp(depth, kOfxBitDepthByte) == 0 ? 255 : std::strcmp(depth, kOfxBitDepthShort) == 0 ? 65535 : 0;

    return image;
}

// component c of the pixel p of image
float
getComponent(const Image& image,
             const char* p,
             int c)
{
    return image.maxValue == 255 ? reinterpret_cast<const unsigned char*>(p)[c] / 255.f :
           image.maxValue == 65535 ? reinterpret_cast<const unsigned short*>(p)[c] / 65535.f : reinterpret_cast<const float*>(p)[c];
}

void
setComponent(const Image& image,
             char* p,
             int c,
             float v)
{
    const float clamped = v < 0.f ? 0.f : v > 1.f ? 1.f : v;
    if (image.maxValue == 255) {
        reinterpret_cast<unsigned char*>(p)[c] = (unsigned char)(clamped * 255.f + 0.5f);
    } else if (image.maxValue == 65535) {
        reinterpret_cast<unsigned short*>(p)[c] = (unsigned short)(clamped * 65535.f + 0.5f);
    } else {
        reinterpret_cast<float*>(p)[c] = v;
    }
}

char*
pixel(const Image& image,
      int x,
      int y)
{
    if ( !image.data || (x < image.bounds[0]) || (x >= image.bounds[2]) || (y < image.bounds[1]) || (y >= image.bounds[3]) ) {
        return 0;
    }

    const std::ptrdiff_t pixelBytes = image.nComps * (image.maxValue == 255 ? 1 : image.maxValue == 65535 ? 2 : 4);

    return static_cast<char*>(image.data) + (std::ptrdiff_t)(y - image.bounds[1]) * image.rowBytes + (x - image.bounds[0]) * pixelBytes;
}

// the RGBA value of a pixel, as in a texture: 0 for the colours that Alpha lacks, 1 for the alpha that RGB lacks
void
readPixel(const Image& image,
          int x,
          int y,
          float rgba[4])
{
    const char* const p = pixel(image, x, y);
    rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.f;
    if (!p) {
        return;
    }
    if (image.nComps == 1) {
        rgba[3] = getComponent(image, p, 0);
    } else {
        for (int c = 0; c < 4; ++c) {
            rgba[c] = c < image.nComps ? getComponent(image, p, c) : 1.f;
        }
    }
}

// the translation in pixels at the render scale
int
translation(OfxImageEffectHandle effect,
            OfxPropertySetHandle inArgs)
{
    double scale = 1.;
    gPropSuite->propGetDouble(inArgs, kOfxImageEffectPropRenderScale, 0, &scale);

    return (int)(getParam(effect, "tx") * scale);
}

OfxStatus
renderCPU(OfxImageEffectHandle effect,
          OfxTime time,
          const int window[4],
          int tx)
{
    OfxPropertySetHandle handles[3] = { 0, 0, 0 };
    const bool gradient = getParam(effect, "gradient") != 0;
    if (gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectOutputClipName), time, 0, &handles[0]) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    const Image output = describeImage(handles[0]);
    Image inputs[2];
    const char* const names[2] = { kOfxImageEffectSimpleSourceClipName, kOther };
    for (int i = 0; !gradient && (i < 2); ++i) {
        if ( isConnected(effect, names[i]) && (gEffectSuite->clipGetImage(getClip(effect, names[i]), i == 0 ? time + getParam(effect, "dt") : time, 0, &handles[i + 1]) == kOfxStatOK) ) {
            inputs[i] = describeImage(handles[i + 1]);
        }
    }
    for (int y = window[1]; y < window[3]; ++y) {
        for (int x = window[0]; x < window[2]; ++x) {
            char* dst = pixel(output, x, y);
            if (!dst) {
                continue;
            }
            float v[4] = { (float)( (x + 0.5) / kGradientScale ), (float)( (y + 0.5) / kGradientScale ), 0.25f, 0.75f };
            if (!gradient) {
                float a[4], b[4];
                readPixel(inputs[0], x + tx, y, a);
                readPixel(inputs[1], x, y, b);
                for (int c = 0; c < 4; ++c) {
                    v[c] = 0.5f * (a[c] + b[c]);
                }
            }
            if (output.nComps == 1) {
                setComponent(output, dst, 0, v[3]);
            } else {
                for (int c = 0; c < output.nComps; ++c) {
                    setComponent(output, dst, c, v[c]);
                }
            }
        }
    }
    for (OfxPropertySetHandle handle : handles) {
        if (handle) {
            gEffectSuite->clipReleaseImage(handle);
        }
    }

    return kOfxStatOK;
}

// adds 0.5 * the texture of clip, moved by tx, to the output
OfxStatus
drawInput(OfxImageEffectHandle effect,
          const char* clip,
          OfxTime time,
          const int window[4],
          int tx,
          int fetches,
          bool repeat,
          bool defaults)
{
    for (int i = 0; i < fetches; ++i) {
        OfxPropertySetHandle texture = 0;
        if (gGLSuite->clipLoadTexture(getClip(effect, clip), time, 0, 0, &texture) != kOfxStatOK) {
            natronTestIncrementCounter("GLChain.textureFailed");

            return kOfxStatErrMemory;
        }
        if (i == fetches - 1) {
            const Image image = describeImage(texture);
            int index = 0, target = GL_TEXTURE_2D;
            gPropSuite->propGetInt(texture, kOfxImageEffectPropOpenGLTextureIndex, 0, &index);
            gPropSuite->propGetInt(texture, kOfxImageEffectPropOpenGLTextureTarget, 0, &target);
            const double w = image.bounds[2] - image.bounds[0], h = image.bounds[3] - image.bounds[1];
            const double s1 = (window[0] + tx - image.bounds[0]) / w, s2 = (window[2] + tx - image.bounds[0]) / w;
            const double t1 = (window[1] - image.bounds[1]) / h, t2 = (window[3] - image.bounds[1]) / h;
            const float black[4] = { 0.f, 0.f, 0.f, 0.f };
            glEnable(target);
            glBindTexture(target, index);
            if (!defaults) {
                glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(target, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_BORDER);
                glTexParameteri(target, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_BORDER);
                glTexParameterfv(target, GL_TEXTURE_BORDER_COLOR, black);
            }
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            glColor4f(0.5f, 0.5f, 0.5f, 0.5f);
            glBegin(GL_QUADS);
            glTexCoord2d(s1, t1); glVertex2d(window[0], window[1]);
            glTexCoord2d(s2, t1); glVertex2d(window[2], window[1]);
            glTexCoord2d(s2, t2); glVertex2d(window[2], window[3]);
            glTexCoord2d(s1, t2); glVertex2d(window[0], window[3]);
            glEnd();
            glDisable(GL_BLEND);
            glBindTexture(target, 0);
            glDisable(target);
        }
        gGLSuite->clipFreeTexture(texture);
    }

    return kOfxStatOK;
}

// the first pixel of Source, with clipGetImage
struct CPUFetch
{
    OfxImageEffectHandle effect;
    OfxTime time;
    std::thread::id renderThread;
    float rgba[4];
    std::atomic<int> failed; // fetches that failed, or ran on another thread than the render's
};

void
fetchOnCPU(unsigned int threadIndex,
           unsigned int /*threadMax*/,
           void* customArg)
{
    CPUFetch& fetch = *static_cast<CPUFetch*>(customArg);
    OfxPropertySetHandle handle = 0;
    const OfxStatus stat = gEffectSuite->clipGetImage(getClip(fetch.effect, kOfxImageEffectSimpleSourceClipName), fetch.time, 0, &handle);
    if ( (stat != kOfxStatOK) || (std::this_thread::get_id() != fetch.renderThread) ) {
        ++fetch.failed;
    }
    if (stat == kOfxStatOK) {
        if (threadIndex == 0) {
            const Image source = describeImage(handle);
            readPixel(source, source.bounds[0], source.bounds[1], fetch.rgba);
        }
        gEffectSuite->clipReleaseImage(handle);
    }
}

OfxStatus
renderGL(OfxImageEffectHandle effect,
         OfxTime time,
         const int window[4],
         int tx)
{
    // the channels that the output lacks: as the host clears them for its own textures, or junk
    OfxPropertySetHandle output = 0;
    if (gGLSuite->clipLoadTexture(getClip(effect, kOfxImageEffectOutputClipName), time, 0, 0, &output) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    const int nComps = describeImage(output).nComps;
    int outputIndex = 0;
    gPropSuite->propGetInt(output, kOfxImageEffectPropOpenGLTextureIndex, 0, &outputIndex);
    if ( getParam(effect, "outputImage") ) {
        OfxPropertySetHandle handle = 0;
        const OfxStatus imageStat = gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectOutputClipName), time, 0, &handle);
        void* const data = (imageStat == kOfxStatOK) ? describeImage(handle).data : 0;
        if (data) {
            *static_cast<unsigned char*>(data) = 255;
            natronTestIncrementCounter("GLChain.outputImages");
        }
        if (handle) {
            gEffectSuite->clipReleaseImage(handle);
        }
    }

    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glClearColor(0.f, 0.f, 0.f, 0.f);
    glClear(GL_COLOR_BUFFER_BIT);
    OfxStatus stat = kOfxStatOK;
    if ( getParam(effect, "nan") ) {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        glClearColor(nan, nan, nan, nan);
        glClear(GL_COLOR_BUFFER_BIT);
    } else if ( getParam(effect, "gradient") ) {
        const double x1 = window[0], y1 = window[1], x2 = window[2], y2 = window[3];
        glBegin(GL_QUADS);
        glColor4d(x1 / kGradientScale, y1 / kGradientScale, 0.25, 0.75); glVertex2d(x1, y1);
        glColor4d(x2 / kGradientScale, y1 / kGradientScale, 0.25, 0.75); glVertex2d(x2, y1);
        glColor4d(x2 / kGradientScale, y2 / kGradientScale, 0.25, 0.75); glVertex2d(x2, y2);
        glColor4d(x1 / kGradientScale, y2 / kGradientScale, 0.25, 0.75); glVertex2d(x1, y2);
        glEnd();
    } else if ( getParam(effect, "cpuFetch") ) {
        OfxPropertySetHandle texture = 0;
        if ( (getParam(effect, "cpuFetch") == 3) &&
             (gGLSuite->clipLoadTexture(getClip(effect, kOfxImageEffectSimpleSourceClipName), time, 0, 0, &texture) == kOfxStatOK) ) {
            gGLSuite->clipFreeTexture(texture);
        }
        CPUFetch fetch = { effect, time, std::this_thread::get_id(), { 0.f, 0.f, 0.f, 0.f }, { 0 } };
        if (getParam(effect, "cpuFetch") == 2) {
            if (gThreadSuite->multiThread(fetchOnCPU, 4, &fetch) != kOfxStatOK) {
                ++fetch.failed;
            }
        } else {
            fetchOnCPU(0, 1, &fetch);
        }
        if (fetch.failed) {
            stat = kOfxStatErrMemory;
        } else {
            const float* const c = fetch.rgba;
            glClearColor(c[0], c[1], c[2], c[3]);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    } else {
        if ( isConnected(effect, kOfxImageEffectSimpleSourceClipName) ) {
            stat = drawInput( effect, kOfxImageEffectSimpleSourceClipName, time + getParam(effect, "dt"), window, tx, getParam(effect, "fetches"), getParam(effect, "repeat") != 0,
                              getParam(effect, "defaults") != 0 );
        }
        if ( (stat == kOfxStatOK) && isConnected(effect, kOther) ) {
            stat = drawInput(effect, kOther, time, window, 0, 1, false, false);
        }
    }
    if ( getParam(effect, "junk") && (nComps != 4) ) {
        glColorMask(nComps == 1, nComps == 1, nComps == 1, nComps == 3);
        glClearColor(0.9f, 0.8f, 0.7f, 0.6f);
        glClear(GL_COLOR_BUFFER_BIT);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    if ( getParam(effect, "linear") ) {
        glBindTexture(GL_TEXTURE_2D, outputIndex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glClearColor(0.f, 0.f, 0.f, 0.f);
    gGLSuite->clipFreeTexture(output);

    return (stat == kOfxStatOK && getParam(effect, "fail")) ? kOfxStatGPURenderFailed : stat;
}

enum class Variant { Normal, Half, Needed, Host, NoTiles };

OfxStatus
describe(OfxImageEffectHandle effect,
         Variant variant)
{
    OfxPropertySetHandle props;
    const OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxPropLabel, 0, variant == Variant::Normal ? "GLChain" : variant == Variant::Half ? "GLChainHalf" :
                              variant == Variant::Needed ? "GLChainNeeded" : variant == Variant::Host ? "GLChainHost" : "GLChainNoTiles");
    gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGeneral);
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
    if (variant == Variant::Normal) {
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 1, kOfxBitDepthShort);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 2, kOfxBitDepthByte);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultipleClipDepths, 0, 1);
    }
    gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
    gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);
    gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, variant != Variant::NoTiles);
    gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultiResolution, 0, 1);
    gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, !gGLSuite ? "false" : variant == Variant::Needed ? "needed" : "true");
    if (variant == Variant::Half) {
        gPropSuite->propSetString(props, kOfxOpenGLPropPixelDepth, 0, kOfxBitDepthHalf);
    }
    if (variant == Variant::Host) {
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropHostMasking, 0, 1);
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropHostMixing, 0, 1);
    }
    gPropSuite->propSetString(props, kNatronOfxImageEffectPropChannelSelector, 0, variant == Variant::Host ? kOfxImageComponentRGBA : kOfxImageComponentNone);

    return kOfxStatOK;
}

OfxStatus
describeInContext(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    for (const char * name : { kOfxImageEffectSimpleSourceClipName, kOther, kOfxImageEffectOutputClipName }) {
        if (gEffectSuite->clipDefine(effect, name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 1, kOfxImageComponentRGB);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 2, kOfxImageComponentAlpha);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 1);
        if (std::strcmp(name, kOfxImageEffectOutputClipName) != 0) {
            gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
            gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);
        }
    }
    OfxParamSetHandle paramSet = 0;
    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    for (const char * name : kParams) {
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, std::strcmp(name, "fetches") == 0 ? 1 : 0);
    }
    if (gParamSuite->paramSetGetPropertySet(paramSet, &props) == kOfxStatOK) {
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 0, "components");
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 1, "depth");
    }

    return kOfxStatOK;
}

OfxStatus
getClipPreferences(OfxImageEffectHandle effect,
                   OfxPropertySetHandle outArgs)
{
    const int components = getParam(effect, "components");
    const int depth = getParam(effect, "depth");
    if ( (components >= 1) && (components <= 3) ) {
        const char* const names[3] = { kOfxImageComponentRGBA, kOfxImageComponentRGB, kOfxImageComponentAlpha };
        gPropSuite->propSetString(outArgs, "OfxImageClipPropComponents_" kOfxImageEffectOutputClipName, 0, names[components - 1]);
    }
    if ( (depth == 1) || (depth == 2) ) {
        gPropSuite->propSetString(outArgs, "OfxImageClipPropDepth_" kOfxImageEffectOutputClipName, 0, depth == 1 ? kOfxBitDepthByte : kOfxBitDepthShort);
    }

    return (components || depth) ? kOfxStatOK : kOfxStatReplyDefault;
}

OfxStatus
mainEntry(Variant variant,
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
        gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
        gGLSuite = (const OfxImageEffectOpenGLRenderSuiteV1*)gHost->fetchSuite(gHost->host, kOfxOpenGLRenderSuite, 1);
        gThreadSuite = (const OfxMultiThreadSuiteV1*)gHost->fetchSuite(gHost->host, kOfxMultiThreadSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite && gThreadSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, variant);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        return getClipPreferences(effect, outArgs);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        OfxPropertySetHandle props = 0;
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);
        if ( name && (std::strcmp(name, "decline") == 0) && (gEffectSuite->getPropertySet(effect, &props) == kOfxStatOK) ) {
            gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, getParam(effect, "decline") || !gGLSuite ? "false" : "true");
        }

        if ( name && (std::strcmp(name, "onlyInChain") == 0) && (gEffectSuite->getPropertySet(effect, &props) == kOfxStatOK) ) {
            gPropSuite->propSetInt( props, kNatronOfxImageEffectPropGPUOnlyInChain, 0, getParam(effect, "onlyInChain") );
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        double roi[4] = { 0., 0., 0., 0. };
        gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRegionOfInterest, 4, roi);
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_Other", 4, roi);
        const int tx = getParam(effect, "tx");
        roi[0] += tx;
        roi[2] += tx;
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, roi);

        return kOfxStatOK;
    }
    if ( (std::strcmp(action, kOfxImageEffectActionGetFramesNeeded) == 0) && getParam(effect, "dt") ) {
        double time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        double range[2] = { time, time };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropFrameRange_Other", 2, range);
        range[0] += getParam(effect, "dt");
        range[1] = range[0];
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropFrameRange_" kOfxImageEffectSimpleSourceClipName, 2, range);

        return kOfxStatOK;
    }
    if ( (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) && getParam(effect, "identity") ) {
        double time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);
        gPropSuite->propSetDouble(outArgs, kOfxPropTime, 0, time + getParam(effect, "dt"));

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int window[4] = { 0, 0, 0, 0 };
        int openGLEnabled = 0;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);
        gPropSuite->propGetInt(inArgs, kOfxImageEffectPropOpenGLEnabled, 0, &openGLEnabled);
        if (openGLEnabled && gGLSuite) {
            natronTestIncrementCounter("GLChain.glRenders");

            return renderGL( effect, time, window, translation(effect, inArgs) );
        }
        natronTestIncrementCounter("GLChain.cpuRenders");

        return (variant == Variant::Needed) ? kOfxStatFailed : renderCPU( effect, time, window, translation(effect, inArgs) );
    }

    return kOfxStatReplyDefault;
}

template <Variant V>
OfxStatus
entry(const char* action,
      const void* handle,
      OfxPropertySetHandle inArgs,
      OfxPropertySetHandle outArgs)
{
    return mainEntry(V, action, handle, inArgs, outArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLChain", 1, 0, setHost, entry<Variant::Normal> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLChainHalf", 1, 0, setHost, entry<Variant::Half> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLChainNeeded", 1, 0, setHost, entry<Variant::Needed> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLChainHost", 1, 0, setHost, entry<Variant::Host> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GLChainNoTiles", 1, 0, setHost, entry<Variant::NoTiles> },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
    NatronTestPluginRegistrar(&gPlugins[3]), NatronTestPluginRegistrar(&gPlugins[4]),
};
} // anonymous namespace
