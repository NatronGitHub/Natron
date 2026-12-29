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

// net.natron.test.GuiConformance (Tests/gui/test_parametric_background_time.py, test_interact_swap_buffers.py and
// test_field_increment.py): an identity filter for the OpenFX rules that the GUI applies to interacts and parameters.
// - Its overlay interact counts its Draw actions in "GuiConformance.overlayDraw" and calls interactSwapBuffers at the
//   end of each one. An overlay "should never swap buffers, that is for the host to do" (ofxInteracts.rst), but the
//   host must not repaint because of it: a repaint is a new Draw, and so on forever.
// - "curve" (parametric, 1 curve) has a background interact (kOfxParamPropParametricInteractBackground), whose Draw
//   actions are counted in "GuiConformance.backgroundDraw"; each one sets "GuiConformance.backgroundTime" to its
//   kOfxPropTime, times 1000 and rounded, and calls interactSwapBuffers, as a parameter interact does ("A
//   parameter's interact draw function will have full responsibility for drawing the interact, including clearing
//   the background and swapping buffers", ofxInteracts.rst).
// - "custom" (double) has a parameter interact (kOfxParamPropInteractV1), whose Draw actions are counted in
//   "GuiConformance.paramDraw"; each one sets "GuiConformance.paramTime" to its kOfxPropTime, times 1000 and rounded.
// - The push button "swap" (its kOfxActionInstanceChanged) calls interactSwapBuffers on the overlay and on the
//   background interact, outside their Draw action: a swap there asks for a redraw.
// - "step" (double, default 1) has the increment 0.5 ("The granularity of a slider used to represent a numeric
//   parameter", ofxParam.h), and "count" (integer, default 10) the increment 1 (integer parameters have no
//   kOfxParamPropIncrement).
// - "normX" (double, kOfxParamDoubleTypeNormalisedX, default 0.25) has the increment 2, which is in canonical
//   coordinates: "Normalised parameters specify their increments in canonical coordinates, rather than in normalised
//   coordinates. So an increment of '1' means 1 pixel, not '1 project width'" (ofxParameter.rst).

#include <cmath>
#include <cstring>
#include <map>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxOld.h> // kOfxParamDoubleTypeNormalisedX
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxInteractSuiteV1* gInteractSuite = 0;

// the overlay and background interacts of the instance ("overlay", "background"), for the "swap" button (the tests
// create one instance at a time; the main thread runs the interacts and InstanceChanged)
std::map<std::string, OfxInteractHandle> gInteracts;

// the actions of the interacts: Draw counts itself, records its time and, but for the parameter interact, swaps the
// buffers
OfxStatus
interactMain(const char* counterPrefix,
             const char* action,
             const void* handle,
             OfxPropertySetHandle inArgs)
{
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        gInteracts[counterPrefix] = (OfxInteractHandle)handle;

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        gInteracts.erase(counterPrefix);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxInteractActionDraw) == 0) {
        const std::string prefix = std::string("GuiConformance.") + counterPrefix;
        double time = -1.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        natronTestSetCounter( prefix + "Time", static_cast<int>( std::lround(time * 1000.) ) );
        natronTestIncrementCounter(prefix + "Draw");
        if (std::strcmp(counterPrefix, "param") != 0) {
            gInteractSuite->interactSwapBuffers( (OfxInteractHandle)handle );
        }

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
overlayMain(const char* action,
            const void* handle,
            OfxPropertySetHandle inArgs,
            OfxPropertySetHandle /*outArgs*/)
{
    return interactMain("overlay", action, handle, inArgs);
}

OfxStatus
backgroundMain(const char* action,
               const void* handle,
               OfxPropertySetHandle inArgs,
               OfxPropertySetHandle /*outArgs*/)
{
    return interactMain("background", action, handle, inArgs);
}

OfxStatus
paramInteractMain(const char* action,
                  const void* handle,
                  OfxPropertySetHandle inArgs,
                  OfxPropertySetHandle /*outArgs*/)
{
    return interactMain("param", action, handle, inArgs);
}

// the "swap" button: interactSwapBuffers outside the Draw actions
void
swapOutsideDraw()
{
    for (std::map<std::string, OfxInteractHandle>::const_iterator it = gInteracts.begin(); it != gInteracts.end(); ++it) {
        if (it->first != "param") {
            gInteractSuite->interactSwapBuffers(it->second);
        }
    }
}

OfxStatus
defineParams(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = 0;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    OfxPropertySetHandle props;
    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeParametric, "curve", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropParametricDimension, 0, 1);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 0, 0.);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 1, 1.);
    gPropSuite->propSetPointer(props, kOfxParamPropParametricInteractBackground, 0, (void*)&backgroundMain);
    gPropSuite->propSetInt(props, kOfxParamPropEvaluateOnChange, 0, 0);

    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "custom", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&paramInteractMain);
    const int interactSize[2] = { 100, 20 };
    gPropSuite->propSetIntN(props, kOfxParamPropInteractPreferedSize, 2, interactSize);

    if (gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "swap", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }

    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "step", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 1.);
    gPropSuite->propSetDouble(props, kOfxParamPropIncrement, 0, 0.5);
    gPropSuite->propSetInt(props, kOfxParamPropDigits, 0, 3);

    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "count", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 10);

    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "normX", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetString(props, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypeNormalisedX);
    gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 0.25);
    gPropSuite->propSetDouble(props, kOfxParamPropIncrement, 0, 2.);
    gPropSuite->propSetInt(props, kOfxParamPropDigits, 0, 3);

    return kOfxStatOK;
}

OfxStatus
guiConformancePluginMain(const char* action,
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
        gInteractSuite = (const OfxInteractSuiteV1*)gHost->fetchSuite(gHost->host, kOfxInteractSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite && gInteractSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "GuiConformanceTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextFilter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetPointer(props, kOfxImageEffectPluginPropOverlayInteractV1, 0, (void*)&overlayMain);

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

        return defineParams(effect);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);
        if ( name && (std::strcmp(name, "swap") == 0) ) {
            swapOutsideDraw();
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) {
        // the output is the input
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

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.GuiConformance", 1, 0, setHost, guiConformancePluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
