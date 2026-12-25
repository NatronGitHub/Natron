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

// The default clip preferences of the clips (Tests/OfxClipComponents_Test.cpp). They write a black output image.
// - net.natron.test.ComponentsRGBA, net.natron.test.ComponentsRGB, net.natron.test.ComponentsAlpha: generators (the
//   General context, without inputs, where the plug-in may set the output components) whose output has these
//   components;
// - net.natron.test.ComponentsFilter: the Filter context, with an optional input "Extra";
// - net.natron.test.ComponentsGeneral: the same clips in the General context;
// - net.natron.test.ComponentsTransition: the Transition context, with an optional input "Extra";
// - net.natron.test.ComponentsPaint: the Paint context (Source, Brush, which only supports Alpha, as the spec says),
//   with an optional input "Extra";
// - net.natron.test.ComponentsGeneralMask: the General context, with an optional mask "Mask" (Alpha only);
// - net.natron.test.ComponentsGeneralMaskFirst: the same, with Mask defined before Source;
// - net.natron.test.ComponentsFromExtra: as ComponentsGeneral, but its clip preferences give Output the unmapped
//   components of "Extra", as some plug-ins give it those of an input that may be unconnected.
// - net.natron.test.ComponentsGenerator: the Generator context, no input.
// Every clip but Brush supports RGBA, RGB and Alpha. In their clip preferences action,
// they write what they read on each input clip in counters: "<plugin>.<clip>.components" and
// "<plugin>.<clip>.unmapped" (kOfxImageEffectPropComponents, kOfxImageClipPropUnmappedComponents) and
// "<plugin>.<clip>.connected" (kOfxImageClipPropConnected), with the components coded as their number (0 for
// kOfxImageComponentNone, -1 for any other value), and "<plugin>.<clip>.depth" and "<plugin>.<clip>.unmappedDepth"
// (kOfxImageEffectPropPixelDepth, kOfxImageClipPropUnmappedPixelDepth), coded as their number of bits (0 for
// kOfxBitDepthNone, -1 for any other value).
// ComponentsFilter, ComponentsGenerator, ComponentsTransition and ComponentsPaint support 8-bit and float images,
// multiple clip depths and multiple clip PARs. While the counter "<plugin>.request" is not 0, their clip preferences
// request Alpha on Output and on every input but Brush, and 8 bits and a pixel aspect ratio on every clip: 2 if the
// counter is 1, else 0 (2), -1 (3), infinity (4) or NaN (5).
// The General context plug-ins give Output Alpha, RGB or RGBA while the counter "<plugin>.output" is 1, 3 or 4 (an
// output may be remapped in that context). Every plug-in counts its render actions in "<plugin>.render".
// None of them traps kOfxImageEffectActionGetTimeDomain: Tests/OfxFrameRange_Test.cpp relies on it (ComponentsGeneral,
// ComponentsFilter and ComponentsTransition) for the host's default frame range in each context (#3010).

#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

struct ComponentsPlugin
{
    const char* name; // label and counter prefix
    const char* context;
    const char* outputComponents; // set in the clip preferences action, or NULL (the host's default)
    std::vector<const char*> inputs; // the input clips
    const char* optionalInput; // one of them is optional, or NULL
    const char* outputFromInput; // the clip preferences give Output the unmapped components of this input, or NULL
    bool multiple; // 8-bit and float, multiple clip depths and PARs, and the "<plugin>.request" counter
};

const ComponentsPlugin gRGBA = { "ComponentsRGBA", kOfxImageEffectContextGeneral, kOfxImageComponentRGBA, {}, 0, 0, false };
const ComponentsPlugin gRGB = { "ComponentsRGB", kOfxImageEffectContextGeneral, kOfxImageComponentRGB, {}, 0, 0, false };
const ComponentsPlugin gAlpha = { "ComponentsAlpha", kOfxImageEffectContextGeneral, kOfxImageComponentAlpha, {}, 0, 0, false };
const ComponentsPlugin gFilter = { "ComponentsFilter", kOfxImageEffectContextFilter, 0,
                                   { kOfxImageEffectSimpleSourceClipName, "Extra" }, "Extra", 0, true };
const ComponentsPlugin gGeneral = { "ComponentsGeneral", kOfxImageEffectContextGeneral, 0,
                                    { kOfxImageEffectSimpleSourceClipName, "Extra" }, "Extra", 0, false };
const ComponentsPlugin gGeneralMask = { "ComponentsGeneralMask", kOfxImageEffectContextGeneral, 0,
                                        { kOfxImageEffectSimpleSourceClipName, "Mask" }, "Mask", 0, false };
const ComponentsPlugin gGeneralMaskFirst = { "ComponentsGeneralMaskFirst", kOfxImageEffectContextGeneral, 0,
                                             { "Mask", kOfxImageEffectSimpleSourceClipName }, "Mask", 0, false };
const ComponentsPlugin gFromExtra = { "ComponentsFromExtra", kOfxImageEffectContextGeneral, 0,
                                      { kOfxImageEffectSimpleSourceClipName, "Extra" }, "Extra", "Extra", false };
const ComponentsPlugin gGenerator = { "ComponentsGenerator", kOfxImageEffectContextGenerator, 0, {}, 0, 0, true };
const ComponentsPlugin gPaint = { "ComponentsPaint", kOfxImageEffectContextPaint, 0,
                                  { kOfxImageEffectSimpleSourceClipName, "Brush", "Extra" }, "Extra", 0, true };
const ComponentsPlugin gTransition = { "ComponentsTransition", kOfxImageEffectContextTransition, 0,
                                       { kOfxImageEffectTransitionSourceFromClipName, kOfxImageEffectTransitionSourceToClipName, "Extra" },
                                       "Extra", 0, true };

int
componentsCode(const char* components)
{
    if (!components) {
        return -1;
    }
    if (std::strcmp(components, kOfxImageComponentNone) == 0) {
        return 0;
    }
    if (std::strcmp(components, kOfxImageComponentAlpha) == 0) {
        return 1;
    }
    if (std::strcmp(components, kOfxImageComponentRGB) == 0) {
        return 3;
    }
    if (std::strcmp(components, kOfxImageComponentRGBA) == 0) {
        return 4;
    }

    return -1;
}

int
depthCode(const char* depth)
{
    if (!depth) {
        return -1;
    }
    if (std::strcmp(depth, kOfxBitDepthNone) == 0) {
        return 0;
    }
    if (std::strcmp(depth, kOfxBitDepthByte) == 0) {
        return 8;
    }
    if (std::strcmp(depth, kOfxBitDepthShort) == 0) {
        return 16;
    }
    if (std::strcmp(depth, kOfxBitDepthFloat) == 0) {
        return 32;
    }

    return -1;
}

OfxStatus
defineClip(OfxImageEffectHandle effect,
           const char* name,
           bool optional)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, name, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    // "an input clip names *Brush*, the only component type it supports is 'alpha'" (ofxImageEffectContexts.rst); a
    // clip named Mask is a mask (kOfxImageClipPropIsMask), Alpha only, as the masks of the openfx-misc plug-ins
    const bool mask = (std::strcmp(name, "Mask") == 0);
    if ( mask || (std::strcmp(name, "Brush") == 0) ) {
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentAlpha);
        if (mask) {
            gPropSuite->propSetInt(props, kOfxImageClipPropIsMask, 0, 1);
        }
    } else {
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 1, kOfxImageComponentRGB);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 2, kOfxImageComponentAlpha);
    }
    if (optional) {
        gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
    }

    return kOfxStatOK;
}

// what the plug-in reads on its input clips in the clip preferences action
void
recordInputs(const ComponentsPlugin& plugin,
             OfxImageEffectHandle effect)
{
    for (const char* name : plugin.inputs) {
        OfxImageClipHandle clip = 0;
        OfxPropertySetHandle props = 0;
        if ( (gEffectSuite->clipGetHandle(effect, name, &clip, &props) != kOfxStatOK) || !props ) {
            continue;
        }
        const std::string prefix = std::string(plugin.name) + "." + name + ".";
        const char* components = 0;
        if (gPropSuite->propGetString(props, kOfxImageEffectPropComponents, 0, &components) != kOfxStatOK) {
            components = 0;
        }
        natronTestSetCounter( prefix + "components", componentsCode(components) );
        const char* unmapped = 0;
        if (gPropSuite->propGetString(props, kOfxImageClipPropUnmappedComponents, 0, &unmapped) != kOfxStatOK) {
            unmapped = 0;
        }
        natronTestSetCounter( prefix + "unmapped", componentsCode(unmapped) );
        int connected = -1;
        if (gPropSuite->propGetInt(props, kOfxImageClipPropConnected, 0, &connected) != kOfxStatOK) {
            connected = -1;
        }
        natronTestSetCounter(prefix + "connected", connected);
        const char* depth = 0;
        if (gPropSuite->propGetString(props, kOfxImageEffectPropPixelDepth, 0, &depth) != kOfxStatOK) {
            depth = 0;
        }
        natronTestSetCounter( prefix + "depth", depthCode(depth) );
        const char* unmappedDepth = 0;
        if (gPropSuite->propGetString(props, kOfxImageClipPropUnmappedPixelDepth, 0, &unmappedDepth) != kOfxStatOK) {
            unmappedDepth = 0;
        }
        natronTestSetCounter( prefix + "unmappedDepth", depthCode(unmappedDepth) );
    }
}

OfxStatus
componentsPluginMain(const ComponentsPlugin& plugin,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, plugin.name);
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, plugin.context);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        if (plugin.multiple) {
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 1, kOfxBitDepthByte);
            gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultipleClipDepths, 0, 1);
            gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultipleClipPARs, 0, 1);
        }
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        for (const char* name : plugin.inputs) {
            OfxStatus stat = defineClip( effect, name, plugin.optionalInput && (std::strcmp(name, plugin.optionalInput) == 0) );
            if (stat != kOfxStatOK) {
                return stat;
            }
        }

        return defineClip(effect, kOfxImageEffectOutputClipName, false);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        recordInputs(plugin, effect);
        const int request = plugin.multiple ? natronTestGetCounter(std::string(plugin.name) + ".request") : 0;
        if (request) {
            const double pars[] = {
                2., 0., -1., std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()
            };
            const double par = (request >= 1 && request <= 5) ? pars[request - 1] : 2.;
            std::vector<const char*> clips = plugin.inputs;
            clips.push_back(kOfxImageEffectOutputClipName);
            for (const char* name : clips) {
                const std::string clip(name);
                if (clip != "Brush") {
                    gPropSuite->propSetString(outArgs, ("OfxImageClipPropComponents_" + clip).c_str(), 0, kOfxImageComponentAlpha);
                }
                gPropSuite->propSetString(outArgs, ("OfxImageClipPropDepth_" + clip).c_str(), 0, kOfxBitDepthByte);
                gPropSuite->propSetDouble(outArgs, ("OfxImageClipPropPAR_" + clip).c_str(), 0, par);
            }

            return kOfxStatOK;
        }
        const char* outputComponents = plugin.outputComponents;
        if (plugin.outputFromInput) {
            OfxImageClipHandle clip = 0;
            OfxPropertySetHandle props = 0;
            const char* unmapped = 0;
            if ( (gEffectSuite->clipGetHandle(effect, plugin.outputFromInput, &clip, &props) == kOfxStatOK) && props &&
                 (gPropSuite->propGetString(props, kOfxImageClipPropUnmappedComponents, 0, &unmapped) == kOfxStatOK) ) {
                outputComponents = unmapped;
            }
        }
        const int output = natronTestGetCounter(std::string(plugin.name) + ".output");
        if ( output && (std::strcmp(plugin.context, kOfxImageEffectContextGeneral) == 0) ) {
            outputComponents = (output == 1) ? kOfxImageComponentAlpha :
                               (output == 3) ? kOfxImageComponentRGB : kOfxImageComponentRGBA;
        }
        if (!outputComponents) {
            return kOfxStatReplyDefault;
        }
        gPropSuite->propSetString(outArgs, "OfxImageClipPropComponents_" kOfxImageEffectOutputClipName, 0, outputComponents);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        natronTestIncrementCounter(std::string(plugin.name) + ".render");

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

#define COMPONENTS_PLUGIN_MAIN(function, plugin) \
    OfxStatus \
    function(const char* action, \
             const void* handle, \
             OfxPropertySetHandle inArgs, \
             OfxPropertySetHandle outArgs) \
    { \
        return componentsPluginMain(plugin, action, handle, inArgs, outArgs); \
    }

COMPONENTS_PLUGIN_MAIN(rgbaMain, gRGBA)
COMPONENTS_PLUGIN_MAIN(rgbMain, gRGB)
COMPONENTS_PLUGIN_MAIN(alphaMain, gAlpha)
COMPONENTS_PLUGIN_MAIN(filterMain, gFilter)
COMPONENTS_PLUGIN_MAIN(generalMain, gGeneral)
COMPONENTS_PLUGIN_MAIN(transitionMain, gTransition)
COMPONENTS_PLUGIN_MAIN(paintMain, gPaint)
COMPONENTS_PLUGIN_MAIN(fromExtraMain, gFromExtra)
COMPONENTS_PLUGIN_MAIN(generalMaskMain, gGeneralMask)
COMPONENTS_PLUGIN_MAIN(generalMaskFirstMain, gGeneralMaskFirst)
COMPONENTS_PLUGIN_MAIN(generatorMain, gGenerator)

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsRGBA", 1, 0, setHost, rgbaMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsRGB", 1, 0, setHost, rgbMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsAlpha", 1, 0, setHost, alphaMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsFilter", 1, 0, setHost, filterMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsGeneral", 1, 0, setHost, generalMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsTransition", 1, 0, setHost, transitionMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsFromExtra", 1, 0, setHost, fromExtraMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsPaint", 1, 0, setHost, paintMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsGeneralMask", 1, 0, setHost, generalMaskMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsGeneralMaskFirst", 1, 0, setHost, generalMaskFirstMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsGenerator", 1, 0, setHost, generatorMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
    NatronTestPluginRegistrar(&gPlugins[3]), NatronTestPluginRegistrar(&gPlugins[4]), NatronTestPluginRegistrar(&gPlugins[5]),
    NatronTestPluginRegistrar(&gPlugins[6]), NatronTestPluginRegistrar(&gPlugins[7]), NatronTestPluginRegistrar(&gPlugins[8]),
    NatronTestPluginRegistrar(&gPlugins[9]), NatronTestPluginRegistrar(&gPlugins[10]),
};
} // anonymous namespace
