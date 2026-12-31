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

// net.natron.test.ManyKeys (the GUI tests in Tests/gui): a filter with many 2D double parameters, "p0" to "p599", as a
// warp grid has one per point, and an overlay interact; net.natron.test.ManyKeysSmall is the same with 150 parameters,
// "p0" to "p149". The key K sets a key of the first "count" of them, both dimensions, at the time of the overlay, to 1,
// and the key L deletes their keys there, each in one edit block, as the Set Key and Delete Key buttons of a warp grid
// do. When "check" is set, its kOfxActionInstanceChanged counts the changes of those parameters ("ManyKeys.changed")
// and reads them all at the time of the change, outside its own edit blocks: a parameter whose dimensions differ
// ("ManyKeys.mixed"), or parameters that differ from each other ("ManyKeys.partial"), means that the host reported the
// change before it had made all of it, e.g. in the middle of an undo. It is an identity. A user edit of the integer
// parameter "slide" (0 to 20, with a slider), e.g. each value of a drag of its slider, deletes all the keys of the
// first "count" parameters and sets a key of each, both dimensions, at the time of the change and 10 frames later, to
// the value of "slide", outside an edit block, as a warp grid whose number of divisions changes rewrites its keyed
// points from its kOfxActionInstanceChanged; it counts these changes ("ManyKeys.slides"). Its push button "setKey"
// does what K does, at the time of the press, from kOfxActionInstanceChanged, as the Set Key button of a warp grid does.
// net.natron.test.ManyKeysViewer is the same with 20 parameters, "p0" to "p19", and "p0" also in the viewer's toolbar
// (kNatronOfxImageEffectPropInViewerContextParamsOrder), so that it has a second KnobGui there; its overlay also sets
// "p0" to (2, 3) when J is pressed, outside an edit block (an overlay's setValue, an undo step of its own).

#include <cstdio>
#include <cstring>
#include <vector>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxKeySyms.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <ofxNatron.h> // kNatronOfxImageEffectPropInViewerContextParamsOrder

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

const int kManyParams = 600; // the parameters of net.natron.test.ManyKeys
const int kSmallParams = 150; // those of net.natron.test.ManyKeysSmall
const int kViewerParams = 20; // those of net.natron.test.ManyKeysViewer
bool gInBlock = false; // in an edit block of the overlay (the main thread runs the overlays and instanceChanged)

void
paramName(int i,
          char* name,
          std::size_t size)
{
    std::snprintf(name, size, "p%d", i);
}

int
getInt(OfxParamSetHandle paramSet,
       const char* name)
{
    OfxParamHandle param = 0;
    int value = 0;

    if ( (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
        return 0;
    }

    return value;
}

// sets a key of the first "count" parameters at time to (1, 1), or deletes their keys there, in one edit block
OfxStatus
editKeys(OfxParamSetHandle paramSet,
         double time,
         bool deleteKeys)
{
    const int count = getInt(paramSet, "count");
    gInBlock = true;
    gParamSuite->paramEditBegin(paramSet, deleteKeys ? "deleteKeys" : "setKeys");
    for (int i = 0; i < count; ++i) {
        char name[16];
        paramName( i, name, sizeof(name) );
        OfxParamHandle param = 0;
        if (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) {
            break; // past the last parameter
        }
        if (deleteKeys) {
            gParamSuite->paramDeleteKey(param, time);
        } else {
            gParamSuite->paramSetValueAtTime(param, time, 1., 1.);
        }
    }
    gParamSuite->paramEditEnd(paramSet);
    gInBlock = false;

    return kOfxStatOK;
}

// the same, at the time of the overlay action
OfxStatus
keyParams(OfxPropertySetHandle inArgs,
          bool deleteKeys)
{
    void* instance = 0;
    OfxParamSetHandle paramSet = 0;
    double time = 0.;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &instance) != kOfxStatOK) || !instance ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet( (OfxImageEffectHandle)instance, &paramSet ) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return editKeys(paramSet, time, deleteKeys);
}

// sets "p0" to (2, 3), outside an edit block
OfxStatus
setFirstParam(OfxPropertySetHandle inArgs)
{
    void* instance = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, &instance) != kOfxStatOK) || !instance ||
         (gEffectSuite->getParamSet( (OfxImageEffectHandle)instance, &paramSet ) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "p0", &param, 0) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return gParamSuite->paramSetValue(param, 2., 3.);
}

OfxStatus
overlayMain(const char* action,
            const void* /*handle*/,
            OfxPropertySetHandle inArgs,
            OfxPropertySetHandle /*outArgs*/)
{
    if (std::strcmp(action, kOfxInteractActionKeyDown) == 0) {
        int key = 0;
        if (gPropSuite->propGetInt(inArgs, kOfxPropKeySym, 0, &key) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if ( (key == kOfxKey_k) || (key == kOfxKey_K) ) {
            return keyParams(inArgs, false);
        }
        if ( (key == kOfxKey_l) || (key == kOfxKey_L) ) {
            return keyParams(inArgs, true);
        }
        if ( (key == kOfxKey_j) || (key == kOfxKey_J) ) {
            return setFirstParam(inArgs);
        }
    }

    return kOfxStatReplyDefault;
}

// a user edit of "slide" (see the comment at the top)
OfxStatus
slideChanged(OfxParamSetHandle paramSet,
             double time)
{
    natronTestIncrementCounter("ManyKeys.slides");
    const int count = getInt(paramSet, "count");
    const double value = getInt(paramSet, "slide");
    std::vector<OfxParamHandle> params;
    for (int i = 0; i < count; ++i) {
        char name[16];
        paramName( i, name, sizeof(name) );
        OfxParamHandle param = 0;
        if (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) {
            break; // past the last parameter
        }
        params.push_back(param);
    }
    // all the deletions first, then all the keys, as a warp grid lays out its new points after it has cleared them
    for (OfxParamHandle param : params) {
        unsigned int keys = 0;
        if ( (gParamSuite->paramGetNumKeys(param, &keys) == kOfxStatOK) && (keys > 0) ) {
            gParamSuite->paramDeleteAllKeys(param);
        }
    }
    for (OfxParamHandle param : params) {
        gParamSuite->paramSetValueAtTime(param, time, value, value);
        gParamSuite->paramSetValueAtTime(param, time + 10., value, value);
    }

    return kOfxStatOK;
}

// the checks of a change of a parameter "p<i>" (see the comment at the top)
OfxStatus
instanceChanged(OfxImageEffectHandle effect,
                OfxPropertySetHandle inArgs)
{
    const char* name = 0;
    const char* reason = 0;
    double time = 0.;
    OfxParamSetHandle paramSet = 0;

    if ( (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ||
         (gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason) != kOfxStatOK) || !reason ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ) {
        return kOfxStatReplyDefault;
    }
    if ( (std::strcmp(name, "slide") == 0) && (std::strcmp(reason, kOfxChangeUserEdited) == 0) ) {
        return slideChanged(paramSet, time);
    }
    if (std::strcmp(name, "setKey") == 0) {
        return editKeys(paramSet, time, false);
    }
    if (name[0] != 'p') {
        return kOfxStatReplyDefault;
    }
    if ( gInBlock || !getInt(paramSet, "check") ) {
        return kOfxStatOK;
    }
    natronTestIncrementCounter("ManyKeys.changed");
    const int count = getInt(paramSet, "count");
    bool mixed = false;
    bool partial = false;
    double first = 0.;
    for (int i = 0; i < count; ++i) {
        char pname[16];
        paramName( i, pname, sizeof(pname) );
        OfxParamHandle param = 0;
        double x = 0., y = 0.;
        if (gParamSuite->paramGetHandle(paramSet, pname, &param, 0) != kOfxStatOK) {
            break; // past the last parameter
        }
        if (gParamSuite->paramGetValueAtTime(param, time, &x, &y) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (x != y) {
            mixed = true;
        }
        if (i == 0) {
            first = x;
        } else if ( (x != first) || (y != first) ) {
            partial = true;
        }
    }
    if (mixed) {
        natronTestIncrementCounter("ManyKeys.mixed");
    }
    if (partial) {
        natronTestIncrementCounter("ManyKeys.partial");
    }

    return kOfxStatOK;
}

OfxStatus
defineParams(OfxImageEffectHandle effect,
             int params)
{
    OfxParamSetHandle paramSet = 0;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    OfxPropertySetHandle slide;
    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "slide", &slide) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(slide, kOfxParamPropAnimates, 0, 0);
    gPropSuite->propSetInt(slide, kOfxParamPropMin, 0, 0);
    gPropSuite->propSetInt(slide, kOfxParamPropMax, 0, 20);
    gPropSuite->propSetInt(slide, kOfxParamPropDisplayMin, 0, 0);
    gPropSuite->propSetInt(slide, kOfxParamPropDisplayMax, 0, 20);
    OfxPropertySetHandle setKey;
    if (gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "setKey", &setKey) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    for (int i = 0; i < params; ++i) {
        char name[16];
        paramName( i, name, sizeof(name) );
        OfxPropertySetHandle props;
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble2D, name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypePlain);
    }
    const char* ints[] = { "count", "check" };
    const int defaults[] = { params, 0 };
    for (int i = 0; i < 2; ++i) {
        OfxPropertySetHandle props;
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, ints[i], &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0);
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, defaults[i]);
    }

    return kOfxStatOK;
}

// the main entry of the plug-ins, which differ only in their number of parameters, their label, and whether "p0" is
// also in the viewer's toolbar
OfxStatus
pluginMain(int params,
           const char* label,
           bool firstInViewer,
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

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, label);
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetPointer(props, kOfxImageEffectPluginPropOverlayInteractV1, 0, (void*)&overlayMain);
        if (firstInViewer) {
            gPropSuite->propSetString(props, kNatronOfxImageEffectPropInViewerContextParamsOrder, 0, "p0");
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        const char* clips[] = { kOfxImageEffectSimpleSourceClipName, kOfxImageEffectOutputClipName };
        for (int i = 0; i < 2; ++i) {
            OfxPropertySetHandle props;
            OfxStatus stat = gEffectSuite->clipDefine(effect, clips[i], &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        }

        return defineParams(effect, params);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        return instanceChanged(effect, inArgs);
    }
    if (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) {
        gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxStatus
manyKeysPluginMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    return pluginMain(kManyParams, "ManyKeysTest", false, action, handle, inArgs, outArgs);
}

OfxStatus
manyKeysSmallPluginMain(const char* action,
                        const void* handle,
                        OfxPropertySetHandle inArgs,
                        OfxPropertySetHandle outArgs)
{
    return pluginMain(kSmallParams, "ManyKeysSmallTest", false, action, handle, inArgs, outArgs);
}

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ManyKeys", 1, 0, setHost, manyKeysPluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
OfxPlugin gSmallPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ManyKeysSmall", 1, 0, setHost, manyKeysSmallPluginMain
};
NatronTestPluginRegistrar gSmallRegistrar(&gSmallPlugin);

OfxStatus
manyKeysViewerPluginMain(const char* action,
                         const void* handle,
                         OfxPropertySetHandle inArgs,
                         OfxPropertySetHandle outArgs)
{
    return pluginMain(kViewerParams, "ManyKeysViewerTest", true, action, handle, inArgs, outArgs);
}

OfxPlugin gViewerPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ManyKeysViewer", 1, 0, setHost, manyKeysViewerPluginMain
};
NatronTestPluginRegistrar gViewerRegistrar(&gViewerPlugin);
} // anonymous namespace
