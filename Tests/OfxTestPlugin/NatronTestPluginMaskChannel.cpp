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

// The mask channel menu of a node (Tests/MaskChannel_Test.cpp, #1685). They write a black output image.
// - net.natron.test.AlphaGenerator: a generator whose output is alpha-only;
// - net.natron.test.RGBGenerator: a generator whose output is RGB;
// - net.natron.test.Masked: a filter (Source, Output) with an optional Mask input (kOfxImageClipPropIsMask). Its render
//   action fetches the Source and Mask images of the inputs that are connected (Tests/InputImagesLookup_Test.cpp,
//   #2609), and counts them in "MaskedTest.SourceImage" and "MaskedTest.MaskImage" ("MaskedTest.SourceNoImage",
//   "MaskedTest.MaskNoImage" if the fetch fails);
// - net.natron.test.MaskedRequired: the same, whose Mask input is not optional (a mask clip without
//   kOfxImageClipPropOptional): its counters are "MaskedRequiredTest.*", and its renders are counted in
//   "MaskedRequiredTest.render" (Tests/OfxClipConnected_Test.cpp);
// - net.natron.test.MaskedAll: the same, which renders all the requested planes
//   (kFnOfxImageEffectPropPassThroughComponents 2, not multi-planar): Natron's "All" (processAllPlanes) is its default,
//   as for openfx-misc's LensDistortion (#3026). It fetches no input image.
// The renders of the generators are counted in "AlphaGeneratorTest.render" and "RGBGeneratorTest.render". RGBGenerator
// is frame varying (kOfxImageEffectFrameVarying), so that the host doesn't cache its output in a linear graph.
// All four return kOfxStatReplyDefault for kOfxImageEffectActionGetTimeDomain: Tests/OfxFrameRange_Test.cpp relies on
// it (AlphaGenerator and Masked) for the host's default frame range (#3010).

#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

OfxStatus
defineClip(OfxImageEffectHandle effect,
           const char* name,
           const char* components,
           bool isMask,
           bool optional = true)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, components);
    if (isMask) {
        gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, optional ? 1 : 0);
        gPropSuite->propSetInt(props, kOfxImageClipPropIsMask, 0, 1);
    }

    return kOfxStatOK;
}

// generatorComponents: the output components of a generator; nullptr for Masked, MaskedRequired and MaskedAll;
// renderAll: MaskedAll; maskRequired: MaskedRequired
OfxStatus
maskChannelPluginMain(const char* generatorComponents,
                      bool renderAll,
                      bool maskRequired,
                      const char* action,
                      OfxImageEffectHandle effect,
                      OfxPropertySetHandle inArgs,
                      OfxPropertySetHandle outArgs)
{
    const bool isGenerator = (generatorComponents != nullptr);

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
        const char* label = renderAll ? "MaskedAllTest" : maskRequired ? "MaskedRequiredTest" : !isGenerator ? "MaskedTest" :
                            (std::strcmp(generatorComponents, kOfxImageComponentRGB) == 0) ? "RGBGeneratorTest" : "AlphaGeneratorTest";
        gPropSuite->propSetString(props, kOfxPropLabel, 0, label);
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0,
                                  isGenerator ? kOfxImageEffectContextGenerator : kOfxImageEffectContextGeneral);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        if (renderAll) {
            gPropSuite->propSetInt(props, kFnOfxImageEffectPropPassThroughComponents, 0, 2);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        if (isGenerator) {
            return defineClip(effect, kOfxImageEffectOutputClipName, generatorComponents, false);
        }
        OfxStatus stat = defineClip(effect, kOfxImageEffectSimpleSourceClipName, kOfxImageComponentRGBA, false);
        if (stat == kOfxStatOK) {
            stat = defineClip(effect, "Mask", kOfxImageComponentAlpha, true, !maskRequired);
        }
        if (stat == kOfxStatOK) {
            stat = defineClip(effect, kOfxImageEffectOutputClipName, kOfxImageComponentRGBA, false);
        }

        return stat;
    }
    if ( isGenerator && (std::strcmp(generatorComponents, kOfxImageComponentRGB) == 0) &&
         (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) ) {
        gPropSuite->propSetInt(outArgs, kOfxImageEffectFrameVarying, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        if (isGenerator) {
            natronTestIncrementCounter( (std::strcmp(generatorComponents, kOfxImageComponentRGB) == 0) ?
                                        "RGBGeneratorTest.render" : "AlphaGeneratorTest.render" );
        } else if (!renderAll) {
            const std::string prefix = maskRequired ? "MaskedRequiredTest." : "MaskedTest.";
            if (maskRequired) {
                natronTestIncrementCounter(prefix + "render");
            }
            double time = 0.;
            gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
            for (const char * clipName : { kOfxImageEffectSimpleSourceClipName, "Mask" }) {
                OfxImageClipHandle clip = 0;
                OfxPropertySetHandle clipProps = 0;
                int connected = 0;
                if ( (gEffectSuite->clipGetHandle(effect, clipName, &clip, &clipProps) != kOfxStatOK) ||
                     (gPropSuite->propGetInt(clipProps, kOfxImageClipPropConnected, 0, &connected) != kOfxStatOK) || !connected ) {
                    continue;
                }
                OfxPropertySetHandle image = 0;
                if ( (gEffectSuite->clipGetImage(clip, time, 0, &image) == kOfxStatOK) && image ) {
                    natronTestIncrementCounter(prefix + clipName + "Image");
                    gEffectSuite->clipReleaseImage(image);
                } else {
                    natronTestIncrementCounter(prefix + clipName + "NoImage");
                }
            }
        }

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
alphaGeneratorMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    return maskChannelPluginMain(kOfxImageComponentAlpha, false, false, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
rgbGeneratorMain(const char* action,
                 const void* handle,
                 OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle outArgs)
{
    return maskChannelPluginMain(kOfxImageComponentRGB, false, false, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
maskedMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle outArgs)
{
    return maskChannelPluginMain(nullptr, false, false, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
maskedRequiredMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    return maskChannelPluginMain(nullptr, false, true, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
maskedAllMain(const char* action,
              const void* handle,
              OfxPropertySetHandle inArgs,
              OfxPropertySetHandle outArgs)
{
    return maskChannelPluginMain(nullptr, true, false, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.AlphaGenerator", 1, 0, setHost, alphaGeneratorMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.Masked", 1, 0, setHost, maskedMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.RGBGenerator", 1, 0, setHost, rgbGeneratorMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.MaskedAll", 1, 0, setHost, maskedAllMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.MaskedRequired", 1, 0, setHost, maskedRequiredMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
    NatronTestPluginRegistrar(&gPlugins[3]), NatronTestPluginRegistrar(&gPlugins[4]),
};
} // anonymous namespace
