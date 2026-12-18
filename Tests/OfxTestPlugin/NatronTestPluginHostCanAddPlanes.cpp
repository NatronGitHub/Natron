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

// net.natron.test.HostCanAddPlanes (Tests/OfxHostCanAddPlanes_Test.cpp): layer menus to which the host can add options
// (kNatronOfxParamPropChoiceHostCanAddOptions), on an effect that has no output plane menu: no
// kNatronOfxParamOutputChannels param, and no channel selector of the host, which a multi-planar effect
// (kFnOfxImageEffectPropMultiPlanar) doesn't get, as openfx-misc's Copy with its "To" menus. Params:
// - toLayer: a menu of planes, with the "New" entry (host can add options): rgba, then the planes created on the effect,
//   by their plane IDs;
// - toChannel: a menu of channels, with the "New" entry: rgba.r, rgba.g, rgba.b, rgba.a, an option "other" whose label
//   is "mv", then the channels of the planes created on the effect (<planeID>.<channel>);
// - fixed: a menu of planes without the "New" entry, with the same options as toLayer.
// The option IDs (kOfxParamPropChoiceEnum) are those of the Support library's plane and channel menus
// (ImagePlaneDesc::getPlaneOption() and getChannelOption()); their labels differ from them ("Layer <ID>",
// "Channel <ID>"). The plug-in sets them again in getClipPreferences, from kNatronOfxExtraCreatedPlanes, as the Support
// library's FetchChoiceParamOptions::addCreatedPlanes.
// Counters ("HostCanAddPlanes.*"): created.<planeID> (1 once the plane was in kNatronOfxExtraCreatedPlanes).

#include <cstring>
#include <string>
#include <vector>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

OfxStatus
loadSuites()
{
    if (!gHost) {
        return kOfxStatErrMissingHostFeature;
    }
    gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
    gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
    gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);

    return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
}

OfxStatus
describe(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxPropLabel, 0, "HostCanAddPlanesTest");
    gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
    gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
    // multi-planar: no output layer selector of the host, the effect's own menus are its only layer menus
    gPropSuite->propSetInt(props, kFnOfxImageEffectPropMultiPlanar, 0, 1);
    gPropSuite->propSetString(props, kNatronOfxImageEffectPropChannelSelector, 0, kOfxImageComponentNone);

    return kOfxStatOK;
}

struct Option
{
    std::string id;
    std::string label;
};

Option
layerOption(const std::string& id)
{
    return Option{ id, "Layer " + id };
}

Option
channelOption(const std::string& id)
{
    return Option{ id, "Channel " + id };
}

// the options of a menu of planes before any plane is created
std::vector<Option>
colorLayerOptions()
{
    return std::vector<Option>( 1, layerOption("rgba") );
}

// the options of a menu of channels before any plane is created
std::vector<Option>
colorChannelOptions()
{
    std::vector<Option> options;
    const char* const channels[] = { "rgba.r", "rgba.g", "rgba.b", "rgba.a" };

    for (std::size_t i = 0; i < 4; ++i) {
        options.push_back( channelOption(channels[i]) );
    }
    // an option whose label is the ID of a plane that the test creates: the host doesn't select it for that plane
    options.push_back( Option{ "other", "mv" } );

    return options;
}

// set option i of a Choice param: its ID first, then its label, which appends the option on an instance
OfxStatus
setOption(OfxPropertySetHandle props,
          int i,
          const Option& option)
{
    return ( (gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, i, option.id.c_str()) == kOfxStatOK) &&
             (gPropSuite->propSetString(props, kOfxParamPropChoiceOption, i, option.label.c_str()) == kOfxStatOK) ) ? kOfxStatOK : kOfxStatFailed;
}

OfxStatus
defineChoice(OfxParamSetHandle paramSet,
             const char* name,
             bool hostCanAddOptions,
             const std::vector<Option>& options)
{
    OfxPropertySetHandle props = 0;

    if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypeChoice, name, &props) != kOfxStatOK) || !props ) {
        return kOfxStatFailed;
    }
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (setOption(props, (int)i, options[i]) != kOfxStatOK) {
            return kOfxStatFailed;
        }
    }
    if ( hostCanAddOptions && (gPropSuite->propSetInt(props, kNatronOfxParamPropChoiceHostCanAddOptions, 0, 1) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return kOfxStatOK;
}

OfxStatus
describeInContext(OfxImageEffectHandle effect)
{
    const char* clips[] = { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName };

    for (int i = 0; i < 2; ++i) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, clips[i], &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    }
    OfxParamSetHandle paramSet;
    OfxStatus stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    if ( (defineChoice(paramSet, "toLayer", true, colorLayerOptions()) != kOfxStatOK) ||
         (defineChoice(paramSet, "toChannel", true, colorChannelOptions()) != kOfxStatOK) ||
         (defineChoice(paramSet, "fixed", false, colorLayerOptions()) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return kOfxStatOK;
}

struct Plane
{
    std::string id;
    std::vector<std::string> channels;
};

// a plane of kNatronOfxExtraCreatedPlanes, as ofxNatron.h encodes it (kNatronOfxImageComponentsPlaneName...); false for
// the other strings (kFnOfxImagePlaneColour...)
bool
parsePlane(const std::string& str,
           Plane* plane)
{
    const std::string prefix(kNatronOfxImageComponentsPlaneName);

    if (str.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    const std::string channelTag(kNatronOfxImageComponentsPlaneChannel);
    std::size_t end = str.size();
    const char* const tags[] = {
        kNatronOfxImageComponentsPlaneLabel, kNatronOfxImageComponentsPlaneChannelsLabel, kNatronOfxImageComponentsPlaneChannel
    };
    for (std::size_t t = 0; t < sizeof(tags) / sizeof(tags[0]); ++t) {
        const std::size_t pos = str.find(tags[t], prefix.size());
        if ( (pos != std::string::npos) && (pos < end) ) {
            end = pos;
        }
    }
    plane->id = str.substr(prefix.size(), end - prefix.size());
    plane->channels.clear();
    for (std::size_t pos = str.find(channelTag, end); pos != std::string::npos; ) {
        const std::size_t begin = pos + channelTag.size();
        pos = str.find(channelTag, begin);
        plane->channels.push_back( str.substr(begin, (pos == std::string::npos) ? std::string::npos : pos - begin) );
    }

    return !plane->id.empty();
}

// set the options of the param name (as the Support library's ChoiceParam::resetOptions() and appendOption())
OfxStatus
setOptions(OfxParamSetHandle paramSet,
           const char* name,
           const std::vector<Option>& options)
{
    OfxParamHandle param;
    OfxPropertySetHandle props;

    if ( (gParamSuite->paramGetHandle(paramSet, name, &param, &props) != kOfxStatOK) ||
         (gPropSuite->propReset(props, kOfxParamPropChoiceEnum) != kOfxStatOK) ||
         (gPropSuite->propReset(props, kOfxParamPropChoiceOption) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (setOption(props, (int)i, options[i]) != kOfxStatOK) {
            return kOfxStatFailed;
        }
    }

    return kOfxStatOK;
}

// the menus list the planes created on the effect
OfxStatus
getClipPreferences(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    OfxParamSetHandle paramSet;

    if ( (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    std::vector<Option> layers = colorLayerOptions();
    std::vector<Option> channels = colorChannelOptions();
    int n = 0;
    if (gPropSuite->propGetDimension(props, kNatronOfxExtraCreatedPlanes, &n) != kOfxStatOK) {
        n = 0;
    }
    for (int i = 0; i < n; ++i) {
        const char* str = 0;
        Plane plane;
        if ( (gPropSuite->propGetString(props, kNatronOfxExtraCreatedPlanes, i, &str) != kOfxStatOK) || !str ||
             !parsePlane(str, &plane) ) {
            continue;
        }
        natronTestSetCounter("HostCanAddPlanes.created." + plane.id, 1);
        layers.push_back( layerOption(plane.id) );
        for (std::size_t c = 0; c < plane.channels.size(); ++c) {
            channels.push_back( channelOption(plane.id + '.' + plane.channels[c]) );
        }
    }
    if ( (setOptions(paramSet, "toLayer", layers) != kOfxStatOK) || (setOptions(paramSet, "toChannel", channels) != kOfxStatOK) ||
         (setOptions(paramSet, "fixed", layers) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
pluginMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        return getClipPreferences(effect);
    }
    if (std::strcmp(action, kFnOfxImageEffectActionGetClipComponents) == 0) {
        // the colour planes, passing the other planes through from Source
        int view = 0;
        if (gPropSuite->propGetInt(inArgs, kFnOfxImageEffectPropView, 0, &view) != kOfxStatOK) {
            view = 0;
        }
        gPropSuite->propSetString(outArgs, kFnOfxImageEffectActionGetClipComponentsPropString kOfxImageEffectOutputClipName, 0, kFnOfxImagePlaneColour);
        gPropSuite->propSetString(outArgs, kFnOfxImageEffectActionGetClipComponentsPropString kOfxImageEffectSimpleSourceClipName, 0, kFnOfxImagePlaneColour);
        gPropSuite->propSetString(outArgs, kFnOfxImageEffectPropPassThroughClip, 0, kOfxImageEffectSimpleSourceClipName);
        gPropSuite->propSetInt(outArgs, kFnOfxImageEffectPropPassThroughView, 0, view);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gHostCanAddPlanesPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.HostCanAddPlanes", 1, 0, setHost, pluginMain
};
NatronTestPluginRegistrar gHostCanAddPlanesRegistrar(&gHostCanAddPlanesPlugin);
} // anonymous namespace
