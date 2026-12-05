/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// The default components of the clips (Tests/OfxClipComponents_Test.cpp). They render nothing.
// - net.natron.test.ComponentsRGBA, net.natron.test.ComponentsRGB, net.natron.test.ComponentsAlpha: generators (the
//   General context, without inputs, where the plug-in may set the output components) whose output has these
//   components;
// - net.natron.test.ComponentsFilter: the Filter context, with an optional input "Extra";
// - net.natron.test.ComponentsGeneral: the same clips in the General context;
// - net.natron.test.ComponentsTransition: the Transition context;
// - net.natron.test.ComponentsPaint: the Paint context (Source, Brush, which only supports Alpha, as the spec says),
//   with an optional input "Extra";
// Every clip but Brush supports RGBA, RGB and Alpha.

#include <cstring>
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
};

const ComponentsPlugin gRGBA = { "ComponentsRGBA", kOfxImageEffectContextGeneral, kOfxImageComponentRGBA, {}, 0 };
const ComponentsPlugin gRGB = { "ComponentsRGB", kOfxImageEffectContextGeneral, kOfxImageComponentRGB, {}, 0 };
const ComponentsPlugin gAlpha = { "ComponentsAlpha", kOfxImageEffectContextGeneral, kOfxImageComponentAlpha, {}, 0 };
const ComponentsPlugin gFilter = { "ComponentsFilter", kOfxImageEffectContextFilter, 0,
                                   { kOfxImageEffectSimpleSourceClipName, "Extra" }, "Extra" };
const ComponentsPlugin gGeneral = { "ComponentsGeneral", kOfxImageEffectContextGeneral, 0,
                                    { kOfxImageEffectSimpleSourceClipName, "Extra" }, "Extra" };
const ComponentsPlugin gPaint = { "ComponentsPaint", kOfxImageEffectContextPaint, 0,
                                  { kOfxImageEffectSimpleSourceClipName, "Brush", "Extra" }, "Extra" };
const ComponentsPlugin gTransition = { "ComponentsTransition", kOfxImageEffectContextTransition, 0,
                                       { kOfxImageEffectTransitionSourceFromClipName, kOfxImageEffectTransitionSourceToClipName }, 0 };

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
    // "an input clip names *Brush*, the only component type it supports is 'alpha'" (ofxImageEffectContexts.rst)
    if (std::strcmp(name, "Brush") == 0) {
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentAlpha);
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

OfxStatus
componentsPluginMain(const ComponentsPlugin& plugin,
                     const char* action,
                     const void* handle,
                     OfxPropertySetHandle /*inArgs*/,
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
        if (!plugin.outputComponents) {
            return kOfxStatReplyDefault;
        }
        gPropSuite->propSetString(outArgs, "OfxImageClipPropComponents_" kOfxImageEffectOutputClipName, 0, plugin.outputComponents);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return kOfxStatOK;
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
    { kOfxImageEffectPluginApi, 1, "net.natron.test.ComponentsPaint", 1, 0, setHost, paintMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
    NatronTestPluginRegistrar(&gPlugins[3]), NatronTestPluginRegistrar(&gPlugins[4]), NatronTestPluginRegistrar(&gPlugins[5]),
    NatronTestPluginRegistrar(&gPlugins[6]),
};
} // anonymous namespace
