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

// The plug-in of Tests/OfxInstanceChangedLock_Test.cpp (#2099, #2102): net.natron.test.InstanceChangedLock, a filter
// that sets its "layer" parameter, a clip preferences slave parameter (kOfxImageEffectPropClipPreferencesSlaveParam),
// while it holds a lock that its kOfxImageEffectActionGetClipPreferences also takes, as ReadOIIO sets its layer under
// the lock of its layer menu, which its getClipComponents takes. Instead of a lock, which would deadlock the test, it
// counts the clip preferences actions run on the same thread while it is "held" (counter
// "InstanceChangedLock.clipPreferencesUnderLock"; "InstanceChangedLock.clipPreferences" counts them all). It sets
// "layer":
// - in kOfxActionInstanceChanged, for its "trigger" parameter and for its Source clip;
// - in kOfxActionEndInstanceChanged, after a kOfxActionInstanceChanged for its "triggerEnd" parameter;
// - in kOfxActionSyncPrivateData;
// - in the actions of its overlay interact (pen down, motion and up, key down, up and repeat, focus gained and lost;
//   "Setting Parameters", ofxParameter.rst), which counts them ("InstanceChangedLock.interactActions", #2479), and in
//   the same actions of the parameter interact of "trigger" (Tests/gui/test_param_interact_changes.py).
// A reader variant, which the Read node wraps as its decoder (the path of ReadOIIO), sets "layer" in
// kOfxActionInstanceChanged for its file parameter. The Read node only wraps the bundled readers
// (ReadNode::isBundledReader()), so it has the ID of the Blackmagic RAW reader, which is not open source (no bundle
// that the tests load has it), and only the "natrontestlock" file extension.

#include <cstring>
#include <mutex>
#include <set>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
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
const OfxInteractSuiteV1* gInteractSuite = 0;

// the instances that set "layer" in their next kOfxActionEndInstanceChanged
std::mutex gMutex;
std::set<OfxImageEffectHandle> gSetInEnd;
// the "lock" held by this thread while it sets "layer"
thread_local int tLockHeld = 0;

OfxStatus
defineClip(OfxImageEffectHandle effect,
           const char* name,
           bool optional)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, name, &props);

    if (stat == kOfxStatOK) {
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        if (optional) {
            gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
        }
    }

    return stat;
}

OfxParamSetHandle
getParamSet(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = 0;

    return (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) ? paramSet : 0;
}

// adds 1 to "layer" with the lock held
OfxStatus
setLayerUnderLock(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = getParamSet(effect);
    OfxParamHandle param = 0;
    int value = 0;

    if (!paramSet || (gParamSuite->paramGetHandle(paramSet, "layer", &param, 0) != kOfxStatOK) ||
        (gParamSuite->paramGetValue(param, &value) != kOfxStatOK)) {
        return kOfxStatFailed;
    }

    ++tLockHeld;
    const OfxStatus stat = gParamSuite->paramSetValue(param, value + 1);
    --tLockHeld;

    return stat;
}

// the overlay interact of the filter, and the parameter interact of its "trigger": each of its actions in which a
// plug-in may set parameters sets "layer" under the lock
OfxStatus
overlayMain(const char* action,
            const void* handle,
            OfxPropertySetHandle /*inArgs*/,
            OfxPropertySetHandle /*outArgs*/)
{
    const char* const setting[] = {
        kOfxInteractActionPenDown, kOfxInteractActionPenMotion, kOfxInteractActionPenUp, kOfxInteractActionKeyDown,
        kOfxInteractActionKeyUp, kOfxInteractActionKeyRepeat, kOfxInteractActionGainFocus, kOfxInteractActionLoseFocus
    };

    for (const char * name : setting) {
        if (std::strcmp(action, name) == 0) {
            OfxPropertySetHandle props = 0;
            void* effect = 0;
            if ( (gInteractSuite->interactGetPropertySet( (OfxInteractHandle)handle, &props ) != kOfxStatOK) ||
                 (gPropSuite->propGetPointer(props, kOfxPropEffectInstance, 0, &effect) != kOfxStatOK) || !effect ) {
                return kOfxStatFailed;
            }
            natronTestIncrementCounter("InstanceChangedLock.interactActions");

            // kOfxStatOK: the action is trapped (the host stops there)
            return (setLayerUnderLock( (OfxImageEffectHandle)effect ) == kOfxStatOK) ? kOfxStatOK : kOfxStatFailed;
        }
    }

    return kOfxStatReplyDefault;
}

OfxStatus
lockPluginMain(bool isReader,
               const char* action,
               OfxImageEffectHandle effect,
               OfxPropertySetHandle inArgs)
{
    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }

        gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
        gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
        gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
        gInteractSuite = (const OfxInteractSuiteV1*)gHost->fetchSuite(gHost->host, kOfxInteractSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite && gInteractSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);

        if (stat != kOfxStatOK) {
            return stat;
        }

        gPropSuite->propSetString(props, kOfxPropLabel, 0, isReader ? "ReadInstanceChangedLockTest" : "InstanceChangedLockTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0,
                                  isReader ? kOfxImageEffectContextReader : kOfxImageEffectContextFilter);
        if (isReader) {
            gPropSuite->propSetString(props, kTuttleOfxImageEffectPropSupportedExtensions, 0, "natrontestlock");
            gPropSuite->propSetDouble(props, kTuttleOfxImageEffectPropEvaluation, 0, 50.);
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        if (!isReader) {
            gPropSuite->propSetPointer(props, kOfxImageEffectPluginPropOverlayInteractV1, 0, (void*)&overlayMain);
        }

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        if ( (defineClip(effect, kOfxImageEffectSimpleSourceClipName, isReader) != kOfxStatOK) ||
             (defineClip(effect, kOfxImageEffectOutputClipName, false) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        OfxParamSetHandle paramSet = getParamSet(effect);
        OfxPropertySetHandle props;
        if (isReader) {
            if ( !paramSet || (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kOfxImageEffectFileParamName, &props) != kOfxStatOK) ) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetString(props, kOfxParamPropStringMode, 0, kOfxParamStringIsFilePath);
            gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, 1);
        }
        const char* const params[] = { "trigger", "triggerEnd", "layer" };

        for (const char*  name : params) {
            if (!paramSet || (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, name, &props) != kOfxStatOK)) {
                return kOfxStatFailed;
            }
            if ( !isReader && (std::strcmp(name, "trigger") == 0) ) {
                gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&overlayMain);
            }
        }

        if (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }

        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 0, "layer");

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* type = 0;
        const char* name = 0;
        gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type);
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);

        if (!type || !name) {
            return kOfxStatFailed;
        }

        if ( (std::strcmp(type, kOfxTypeClip) == 0) || (std::strcmp(name, "trigger") == 0) ||
             ( isReader && (std::strcmp(name, kOfxImageEffectFileParamName) == 0) ) ) {
            return setLayerUnderLock(effect);
        }

        if (std::strcmp(name, "triggerEnd") == 0) {
            std::lock_guard<std::mutex> l(gMutex);
            gSetInEnd.insert(effect);
        }

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxActionEndInstanceChanged) == 0) {
        bool setInEnd = false;
        {
            std::lock_guard<std::mutex> l(gMutex);
            setInEnd = (gSetInEnd.erase(effect) != 0);
        }

        return setInEnd ? setLayerUnderLock(effect) : kOfxStatOK;
    }

    if (std::strcmp(action, kOfxActionSyncPrivateData) == 0) {
        return setLayerUnderLock(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        natronTestIncrementCounter("InstanceChangedLock.clipPreferences");

        if (tLockHeld) {
            // where ReadOIIO deadlocks
            natronTestIncrementCounter("InstanceChangedLock.clipPreferencesUnderLock");
        }

        return kOfxStatReplyDefault;
    }

    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        std::lock_guard<std::mutex> l(gMutex);
        gSetInEnd.erase(effect);

        return kOfxStatOK;
    }

    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        // the tests don't render, but write the output if the host does
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
filterMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle /*outArgs*/)
{
    return lockPluginMain(false, action, (OfxImageEffectHandle)handle, inArgs);
}

OfxStatus
readerMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle /*outArgs*/)
{
    return lockPluginMain(true, action, (OfxImageEffectHandle)handle, inArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.InstanceChangedLock", 1, 0, setHost, filterMain
};
// the ID of PLUGINID_OFX_READBRAW (Engine/EffectInstance.h): a real Blackmagic RAW reader on OFX_PLUGIN_PATH would
// clash with it (the Read node takes the newest major; this one is 90). No bundle that the tests load has one.
OfxPlugin gReaderPlugin = {
    kOfxImageEffectPluginApi, 1, "net.sf.openfx.BlackmagicRAW", 90, 0, setHost, readerMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
NatronTestPluginRegistrar gReaderRegistrar(&gReaderPlugin);
} // anonymous namespace
