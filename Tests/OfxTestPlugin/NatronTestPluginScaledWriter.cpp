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

// Writers for the renders to disk at a render scale (App.render(), NatronRenderer --render-scale, #2413;
// Tests/RenderScale_Test.cpp, Tests/gui/run_renderer_scale_test.py):
// - net.natron.test.ScaledWriter renders at any render scale (kOfxImageEffectPropRenderScale);
// - net.natron.test.FullSizeWriter renders only at scale 1: its actions fail at another scale, as those of openfx-io's
//   writers did before they supported render scale (GenericWriter's kSupportsRenderScale);
// - net.natron.test.ScaledMovieWriter and net.natron.test.FullSizeMovieWriter are the same, but render sequentially
//   (kOfxImageEffectInstancePropSequentialRender 1), as a movie writer: the host begins and ends the sequence render;
// - net.natron.test.NoProxyWriter renders at any render scale, but has no Proxy File and no Proxy Scale, and
//   net.natron.test.NoProxyScaleWriter has a Proxy File but no Proxy Scale: the host must refuse to render them at
//   a scale other than 1 (they would write to "filename"; NoProxyScaleWriter writes to its Proxy File).
// All six write the image of their Source clip, as the host gives it to the render action, to the file of their
// "filename" parameter (kOfxImageEffectFileParamName), where a "#" is replaced by the frame number: a binary PGM image
// (P5) of its bounds, whose values are its red channel. ScaledWriter and ScaledMovieWriter have a Proxy File, "proxy"
// (kOfxImageEffectProxyParamName), and a Proxy Scale, "proxyScale" (0.5 by default), as openfx-io's writers have since
// they render at a render scale: a render at a scale other than 1 writes to the Proxy File, never to "filename", and
// fails with a persistent message, before the sequence render begins for the movie writer, if the Proxy Scale (between
// 0 and 1) is 0 or 1, or is not its scale (relative tolerance 1e-6), or if the Proxy File is empty, has another
// extension than "filename", or is the same file (they count those failures in ".proxyFailures", and in
// ".proxyFailure.<reason>").
// They record, in the counters "<id>.width", ".height" and ".scale" (the render scale, times 1000), where <id> is the
// plug-in ID without "net.natron.test.", the size of the last image written and its render scale, and count their
// renders (".render"), the renders whose kOfxImageEffectPropInteractiveRenderStatus is 1 (".interactiveRender") or
// absent (".interactiveRenderMissing"), the actions with a render scale (kOfxImageEffectActionGetRegionOfDefinition,
// ...) called at another scale than 1 (".scaledActions", refused ones included) and their sequence renders begun at
// another scale than 1 (".beginScaled", refused ones included). The sequential ones also count the sequence renders
// begun and ended (".begin", ".end", refused ones included) and record their last render scales, times 1000
// (".beginScale", ".endScale").
// For Tests/gui/test_unlicensed_write_warning.py, their begin of a sequence render returns the status "<id>.beginStatus",
// and while "<id>.warn" is set, their render sets a persistent warning.

#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxMessage.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxMessageSuiteV2* gMessageSuite = 0;

// the render scale of the action whose arguments are inArgs is 1 (also when it has none)
bool
isScaleOne(OfxPropertySetHandle inArgs)
{
    double scale[2] = { 1., 1. };

    if (inArgs) {
        gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRenderScale, 2, scale);
    }

    return (scale[0] == 1.) && (scale[1] == 1.);
}

// the value of the string parameter name of effect, or an empty string if it has none
std::string
stringParam(OfxImageEffectHandle effect,
            const char* name)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    const char* value = 0;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) || !value ) {
        return std::string();
    }

    return value;
}

// the extension of the file name path, lower case, or an empty string
std::string
extension(const std::string& path)
{
    const std::string::size_type dot = path.rfind('.');
    const std::string::size_type slash = path.find_last_of("/\\");

    if ( (dot == std::string::npos) || ( (slash != std::string::npos) && (dot < slash) ) ) {
        return std::string();
    }
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) {
        c = (char)std::tolower( (unsigned char)c );
    }

    return ext;
}

// for a render at a scale other than 1 (inArgs): a persistent message, and false, if the Proxy Scale of effect is not
// between 0 and 1 (excluded) or is not the render scale, or if its Proxy File is empty, has another extension than its
// File, or is the same file, counted in "<id>.proxyFailures" and "<id>.proxyFailure.<reason>" (range, scale, empty,
// extension, same: the message of a refused render in background mode is only printed)
bool
checkProxyFile(OfxImageEffectHandle effect,
               OfxPropertySetHandle inArgs,
               const std::string& id)
{
    double scale[2] = { 1., 1. };

    gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRenderScale, 2, scale);
    if ( (scale[0] == 1.) && (scale[1] == 1.) ) {
        return true;
    }
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle proxyScaleParam = 0;
    double proxyScale = 0.;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "proxyScale", &proxyScaleParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(proxyScaleParam, &proxyScale) != kOfxStatOK) ) {
        return false;
    }
    const std::string proxy = stringParam(effect, kOfxImageEffectProxyParamName);
    const std::string file = stringParam(effect, kOfxImageEffectFileParamName);
    char error[256];
    const char* reason = 0; // the counter of the failure
    if ( !( (0. < proxyScale) && (proxyScale < 1.) ) ) {
        std::snprintf(error, sizeof(error), "The Proxy Scale is %g: set it between 0 and 1 (excluded) to render at a reduced scale", proxyScale);
        reason = "range";
    } else if ( std::fabs(scale[0] - proxyScale) > 1e-6 * proxyScale ) {
        std::snprintf(error, sizeof(error), "The render scale %g is not the Proxy Scale %g", scale[0], proxyScale);
        reason = "scale";
    } else if ( proxy.empty() ) {
        std::snprintf(error, sizeof(error), "The Proxy File is empty: a render at a render scale writes to the Proxy File");
        reason = "empty";
    } else if ( extension(proxy) != extension(file) ) {
        std::snprintf(error, sizeof(error), "The Proxy File has another extension than the File");
        reason = "extension";
    } else if (proxy == file) {
        std::snprintf(error, sizeof(error), "The Proxy File is the same as the File: a render at a render scale would overwrite it");
        reason = "same";
    } else {
        return true;
    }
    natronTestIncrementCounter(id + ".proxyFailures");
    natronTestIncrementCounter(id + ".proxyFailure." + reason);
    gMessageSuite->setPersistentMessage(effect, kOfxMessageError, "", "%s", error);

    return false;
}

// writes the image of the Source clip at the time of the render action whose arguments are inArgs to the file of the
// "filename" parameter, or of the "proxy" parameter at a scale other than 1 if hasProxy, and records its size and render
// scale in the counters of id
OfxStatus
writeSource(OfxImageEffectHandle effect,
            OfxPropertySetHandle inArgs,
            bool hasProxy,
            const std::string& id)
{
    OfxTime time = 0.;
    double scale[2] = { 1., 1. };
    OfxImageClipHandle source = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle fileParam = 0;
    const char* filename = 0;
    if ( (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRenderScale, 2, scale) != kOfxStatOK) ||
         (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &source, 0) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, ( !hasProxy || ( (scale[0] == 1.) && (scale[1] == 1.) ) ) ? kOfxImageEffectFileParamName
                                      : kOfxImageEffectProxyParamName, &fileParam, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(fileParam, time, &filename) != kOfxStatOK) || !filename || !*filename ) {
        return kOfxStatFailed;
    }
    OfxPropertySetHandle image = 0;
    if ( (gEffectSuite->clipGetImage(source, time, 0, &image) != kOfxStatOK) || !image ) {
        return kOfxStatFailed;
    }
    void* data = 0;
    OfxRectI bounds = { 0, 0, 0, 0 };
    int rowBytes = 0;
    const char* components = 0;
    const char* depth = 0;
    OfxStatus stat = kOfxStatOK;
    if ( (gPropSuite->propGetPointer(image, kOfxImagePropData, 0, &data) != kOfxStatOK) ||
         (gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, &bounds.x1) != kOfxStatOK) ||
         (gPropSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &rowBytes) != kOfxStatOK) ||
         (gPropSuite->propGetString(image, kOfxImageEffectPropComponents, 0, &components) != kOfxStatOK) ||
         (gPropSuite->propGetString(image, kOfxImageEffectPropPixelDepth, 0, &depth) != kOfxStatOK) || !data ||
         (std::strcmp(components, kOfxImageComponentRGBA) != 0) || (std::strcmp(depth, kOfxBitDepthFloat) != 0) ) {
        stat = kOfxStatFailed;
    } else {
        const int width = bounds.x2 - bounds.x1;
        const int height = bounds.y2 - bounds.y1;
        // "#": the frame number, which tells the frames rendered apart (Tests/gui/test_render_scale_restart.py)
        std::string path(filename);
        const std::string::size_type hash = path.find('#');
        if (hash != std::string::npos) {
            path.replace( hash, 1, std::to_string( (int)time ) );
        }
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (!file) {
            stat = kOfxStatFailed;
        } else {
            std::fprintf(file, "P5\n%d %d\n255\n", width, height);
            // the rows from the top
            for (int y = bounds.y2 - 1; y >= bounds.y1; --y) {
                const float* row = (const float*)( (const char*)data + (std::ptrdiff_t)(y - bounds.y1) * rowBytes );
                for (int x = 0; x < width; ++x) {
                    const float v = row[4 * x];
                    std::fputc( v <= 0.f ? 0 : v >= 1.f ? 255 : (int)(v * 255.f + 0.5f), file );
                }
            }
            if (std::fclose(file) != 0) {
                stat = kOfxStatFailed;
            }
            natronTestSetCounter(id + ".width", width);
            natronTestSetCounter(id + ".height", height);
            natronTestSetCounter(id + ".scale", (int)(scale[0] * 1000. + 0.5));
        }
    }
    gEffectSuite->clipReleaseImage(image);

    return stat;
}

// the render scale of the action whose arguments are inArgs, times 1000
int
scaleCounter(OfxPropertySetHandle inArgs)
{
    double scale[2] = { 1., 1. };

    gPropSuite->propGetDoubleN(inArgs, kOfxImageEffectPropRenderScale, 2, scale);

    return (int)(scale[0] * 1000. + 0.5);
}

// what a test writer does
struct WriterKind
{
    const char* id; // the plug-in ID without "net.natron.test."
    bool supportsRenderScale;
    bool sequential;
    bool hasProxy; // a Proxy File, "proxy"
    bool hasProxyScale; // a Proxy Scale, "proxyScale"
};

OfxStatus
writerMain(const WriterKind& kind,
           const char* action,
           OfxImageEffectHandle effect,
           OfxPropertySetHandle inArgs)
{
    const std::string id = kind.id;
    const bool supportsRenderScale = kind.supportsRenderScale;
    const bool sequential = kind.sequential;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
        gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
        gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
        gMessageSuite = (const OfxMessageSuiteV2*)gHost->fetchSuite(gHost->host, kOfxMessageSuite, 2);

        return (gPropSuite && gEffectSuite && gParamSuite && gMessageSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, (id + "Test").c_str());
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextWriter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        // the whole image in one render action, as openfx-io's writers
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        if (sequential) {
            gPropSuite->propSetInt(props, kOfxImageEffectInstancePropSequentialRender, 0, 1);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, 0);
        OfxParamSetHandle paramSet;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kOfxImageEffectFileParamName, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropStringMode, 0, kOfxParamStringIsFilePath);
        gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, 0);
        if (kind.hasProxy) {
            if (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kOfxImageEffectProxyParamName, &props) != kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetString(props, kOfxPropLabel, 0, "Proxy File");
            gPropSuite->propSetString(props, kOfxParamPropStringMode, 0, kOfxParamStringIsFilePath);
            gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, 0);
        }
        if (kind.hasProxyScale) {
            if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "proxyScale", &props) != kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetString(props, kOfxPropLabel, 0, "Proxy Scale");
            gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 0.5);
            // as openfx-io's writers: 0 and 1 are refused at render
            gPropSuite->propSetDouble(props, kOfxParamPropMin, 0, 0.);
            gPropSuite->propSetDouble(props, kOfxParamPropMax, 0, 1.);
            gPropSuite->propSetDouble(props, kOfxParamPropDisplayMin, 0, 0.);
            gPropSuite->propSetDouble(props, kOfxParamPropDisplayMax, 0, 1.);
        }

        return kOfxStatOK;
    }
    // the actions that have a render scale
    const bool hasScale = (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) ||
                          (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) ||
                          (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) ||
                          (std::strcmp(action, kOfxImageEffectActionBeginSequenceRender) == 0) ||
                          (std::strcmp(action, kOfxImageEffectActionEndSequenceRender) == 0) ||
                          (std::strcmp(action, kOfxImageEffectActionRender) == 0);
    const bool isBegin = (std::strcmp(action, kOfxImageEffectActionBeginSequenceRender) == 0);
    const bool isEnd = (std::strcmp(action, kOfxImageEffectActionEndSequenceRender) == 0);
    // counted before a refusal: the counters tell whether the host asked
    if ( hasScale && !isScaleOne(inArgs) ) {
        natronTestIncrementCounter(id + ".scaledActions");
    }
    if ( isBegin && !isScaleOne(inArgs) ) {
        natronTestIncrementCounter(id + ".beginScaled");
    }
    if (sequential && isBegin) {
        natronTestIncrementCounter(id + ".begin");
        natronTestSetCounter( id + ".beginScale", scaleCounter(inArgs) );
    }
    if (sequential && isEnd) {
        natronTestIncrementCounter(id + ".end");
        natronTestSetCounter( id + ".endScale", scaleCounter(inArgs) );
    }
    if ( hasScale && !supportsRenderScale && !isScaleOne(inArgs) ) {
        return kOfxStatFailed;
    }
    if ( (isBegin && sequential) && kind.hasProxyScale && !checkProxyFile(effect, inArgs, id) ) {
        return kOfxStatFailed;
    }
    if (isBegin) {
        return (OfxStatus)natronTestGetCounter(id + ".beginStatus");
    }
    if (isEnd) {
        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        natronTestIncrementCounter(id + ".render");
        if ( natronTestGetCounter(id + ".warn") ) {
            gMessageSuite->setPersistentMessage(effect, kOfxMessageWarning, "", "%s", "the warning of the writer");
        }
        int interactiveRender = 0;
        if (gPropSuite->propGetInt(inArgs, kOfxImageEffectPropInteractiveRenderStatus, 0, &interactiveRender) != kOfxStatOK) {
            natronTestIncrementCounter(id + ".interactiveRenderMissing");
        } else if (interactiveRender) {
            natronTestIncrementCounter(id + ".interactiveRender");
        }
        const OfxStatus stat = ( !kind.hasProxyScale || checkProxyFile(effect, inArgs, id) ) ? writeSource(effect, inArgs, kind.hasProxy, id) : kOfxStatFailed;
        // the host reads the output image (#2571)
        const OfxStatus fillStat = natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);

        return (stat != kOfxStatOK) ? stat : fillStat;
    }

    return kOfxStatReplyDefault;
}

// the test writers, in the order of gPlugins
const WriterKind gKinds[] = {
    { "ScaledWriter", true, false, true, true },
    { "FullSizeWriter", false, false, false, false },
    { "ScaledMovieWriter", true, true, true, true },
    { "FullSizeMovieWriter", false, true, false, false },
    { "NoProxyWriter", true, false, false, false },
    { "NoProxyScaleWriter", true, false, true, false },
};

template <int index>
OfxStatus
kindMain(const char* action,
         const void* handle,
         OfxPropertySetHandle inArgs,
         OfxPropertySetHandle /*outArgs*/)
{
    return writerMain(gKinds[index], action, (OfxImageEffectHandle)handle, inArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ScaledWriter", 1, 0, setHost, kindMain<0> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.FullSizeWriter", 1, 0, setHost, kindMain<1> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ScaledMovieWriter", 1, 0, setHost, kindMain<2> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.FullSizeMovieWriter", 1, 0, setHost, kindMain<3> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.NoProxyWriter", 1, 0, setHost, kindMain<4> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.NoProxyScaleWriter", 1, 0, setHost, kindMain<5> },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]),
    NatronTestPluginRegistrar(&gPlugins[2]), NatronTestPluginRegistrar(&gPlugins[3]),
    NatronTestPluginRegistrar(&gPlugins[4]), NatronTestPluginRegistrar(&gPlugins[5]),
};
} // anonymous namespace
