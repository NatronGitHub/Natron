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

// The plug-in of Tests/gui/test_pyplug_preview_script_values.py: net.natron.test.ScriptValuesPreview, a generator with
// the "ocioConfigFile" and "ocioInputSpace" string parameters of an OpenColorIO node, of which Natron tells it once a
// PyPlug's script that set them has ended, the configuration file first (AppInstance::notifyKnobsSetByPythonGroupScript(),
// notifyOcioKnobsSetByScript()). It counts its
// renders ("ScriptValuesPreview.renders") and the instance changed actions of its parameters
// ("ScriptValuesPreview.told"). While the counter "ScriptValuesPreview.wait" is set, each of these actions waits up to
// 2 s for a render to start, and a render waits up to 2 s for one of them, so that a render that runs while Natron
// tells the plug-in of the values is seen whichever starts first: it adds 1 to
// "ScriptValuesPreview.renderDuringInstanceChanged".

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace
{
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

// the instance changed actions of the parameters that run (while "ScriptValuesPreview.wait" is set)
std::atomic<int> gInInstanceChanged{0};

// waits up to 2 s for done() to be true; returns it
template <typename Done>
bool
waitFor(Done done)
{
    for (int i = 0; i < 200; ++i) {
        if ( done() ) {
            return true;
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(10) );
    }

    return done();
}

OfxStatus
pluginMain(const char* action,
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

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ScriptValuesPreviewTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        // (renders may run during the other actions)
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxParamSetHandle paramSet = 0;
        if ( (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, "ocioConfigFile", &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, "ocioInputSpace", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);
        if ( name && ( (std::strcmp(name, "ocioConfigFile") == 0) || (std::strcmp(name, "ocioInputSpace") == 0) ) ) {
            natronTestIncrementCounter("ScriptValuesPreview.told");
            if ( natronTestGetCounter("ScriptValuesPreview.wait") ) {
                const int renders = natronTestGetCounter("ScriptValuesPreview.renders");
                ++gInInstanceChanged;
                (void)waitFor([renders]() {
                    return natronTestGetCounter("ScriptValuesPreview.renders") != renders;
                });
                --gInInstanceChanged;
            }
        }

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        natronTestIncrementCounter("ScriptValuesPreview.renders");
        if ( natronTestGetCounter("ScriptValuesPreview.wait") &&
             waitFor([]() { return gInInstanceChanged > 0; }) ) {
            natronTestIncrementCounter("ScriptValuesPreview.renderDuringInstanceChanged");
        }

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.5f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ScriptValuesPreview", 1, 0, setHost, pluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
