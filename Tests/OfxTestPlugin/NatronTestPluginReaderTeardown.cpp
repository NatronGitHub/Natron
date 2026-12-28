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

// The reader of Tests/gui/test_read_decoder_change_render.py: a decoder whose render reads its own "value" parameter
// late, as ReadOIIO reads its parameters in its render. Each render adds 1 to "ReaderTeardown.renders". While the
// counter "ReaderTeardown.wait" is set, its render sets "ReaderTeardown.started", waits up to 5 s for
// "ReaderTeardown.go", then 500 ms more, and only then reads "value": meanwhile the test changes the file of the Read
// node, which destroys this decoder and deletes its parameters, or deletes the Read node. Each render that reads "value"
// adds 1 to "ReaderTeardown.read", or to "ReaderTeardown.readFailed" if it can't, then waits up to 5 s for
// "ReaderTeardown.post", which the test sets once the change is done, and sets the persistent error LATE_MESSAGE, which
// concerns no Read node any more, and adds 1 to "ReaderTeardown.posted". Each instance destroyed adds 1 to
// "ReaderTeardown.destroyed".
// The Read node only wraps the bundled readers (ReadNode::isBundledReader()), so this one uses the ID of the OpenRaster
// reader (openfx-arena), with a major above that of the real plug-in, and only the "natrontestteardown" file extension.
// Warning: in the processes that load this bundle (the Tests binary and the GUI tests), this is the newest OpenRaster
// reader, which reads nothing.

#include <chrono>
#include <cstring>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxMessage.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <tuttle/ofxReadWrite.h>

#include "NatronTestPluginRegistry.h"

namespace
{
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxMessageSuiteV2* gMessageSuite = 0;
const char LATE_MESSAGE[] = "set by a render of a destroyed decoder";

// reads "value" late, see above
void
readValueLate(OfxImageEffectHandle effect)
{
    natronTestIncrementCounter("ReaderTeardown.renders");
    if ( !natronTestGetCounter("ReaderTeardown.wait") ) {
        return;
    }
    natronTestSetCounter("ReaderTeardown.started", 1);
    for (int i = 0; i < 500 && !natronTestGetCounter("ReaderTeardown.go"); ++i) {
        std::this_thread::sleep_for( std::chrono::milliseconds(10) );
    }
    std::this_thread::sleep_for( std::chrono::milliseconds(500) );
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double value = 0.;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) &&
         (gParamSuite->paramGetHandle(paramSet, "value", &param, 0) == kOfxStatOK) &&
         (gParamSuite->paramGetValue(param, &value) == kOfxStatOK) ) {
        natronTestIncrementCounter("ReaderTeardown.read");
    } else {
        natronTestIncrementCounter("ReaderTeardown.readFailed");
    }
    // after the messages that the change itself sets on the Read node (no decoder for the new file)
    for (int i = 0; i < 500 && !natronTestGetCounter("ReaderTeardown.post"); ++i) {
        std::this_thread::sleep_for( std::chrono::milliseconds(10) );
    }
    gMessageSuite->setPersistentMessage(effect, kOfxMessageError, "", "%s", LATE_MESSAGE);
    natronTestIncrementCounter("ReaderTeardown.posted");
}

OfxStatus
pluginMain(const char* action,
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
        gMessageSuite = (const OfxMessageSuiteV2*)gHost->fetchSuite(gHost->host, kOfxMessageSuite, 2);

        return (gPropSuite && gEffectSuite && gParamSuite && gMessageSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        natronTestIncrementCounter("ReaderTeardown.destroyed");

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ReadTeardownTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextReader);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetString(props, kTuttleOfxImageEffectPropSupportedExtensions, 0, "natrontestteardown");
        gPropSuite->propSetDouble(props, kTuttleOfxImageEffectPropEvaluation, 0, 50.);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxParamSetHandle paramSet = 0;
        if (gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kOfxImageEffectFileParamName, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropStringMode, 0, kOfxParamStringIsFilePath);
        gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, 1);

        return (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "value", &props) == kOfxStatOK) ? kOfxStatOK : kOfxStatFailed;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        const double rod[4] = { 0., 0., 100., 100. };
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, rod);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        readValueLate(effect);

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.5f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

// the ID of PLUGINID_OFX_READORA (Engine/EffectInstance.h)
OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "fr.inria.openfx.OpenRaster", 90, 0, setHost, pluginMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
