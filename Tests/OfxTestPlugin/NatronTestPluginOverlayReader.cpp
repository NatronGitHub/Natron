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

// A reader with an overlay interact (Tests/ReadNodeOverlay_Test.cpp), as openfx-arena's ReadSVG has one, its
// TransformInteract: the Read node forwards the overlay actions to its decoder. Its parameters are those of the
// interact of ReadSVG that the test reads: "transformTranslate" and "transformCenter" (2D doubles, canonical
// coordinates). Its region of definition is (0, 0, 100, 100), and the kOfxActionInstanceChanged of its file centers
// the transform on it, (50, 50), as ReadSVG centers it on its canvas; the default center is (0, 0). A pen down within
// 10 units of the center plus the translation captures the drag, whose pen motions add their move to the translation.
// The Read node only wraps the bundled readers (ReadNode::isBundledReader()), so this one uses the ID of ReadSVG
// (openfx-arena), with a major above that of the real plug-in, and only the "natrontestoverlay" file extension.
// Warning: in the processes that load this bundle (the Tests binary and the GUI tests), this is the newest ReadSVG,
// which reads nothing.

#include <cmath>
#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <tuttle/ofxReadWrite.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

const char* const kTranslate = "transformTranslate";
const char* const kCenter = "transformCenter";
const double kSize = 100.;

// the current drag (one at a time: the main thread runs the overlays), and its last pen position
bool gDragging = false;
double gLastPen[2] = { 0., 0. };

OfxParamHandle
getParam(OfxImageEffectHandle effect,
         const char* name)
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ) {
        return 0;
    }

    return param;
}

OfxImageEffectHandle
interactEffect(OfxPropertySetHandle inArgs)
{
    OfxImageEffectHandle effect = 0;

    if (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void * *)&effect) != kOfxStatOK) {
        return 0;
    }

    return effect;
}

OfxStatus
overlayMain(const char* action,
            const void* /*handle*/,
            OfxPropertySetHandle inArgs,
            OfxPropertySetHandle /*outArgs*/)
{
    if ( (std::strcmp(action, kOfxActionDescribe) == 0) || (std::strcmp(action, kOfxActionCreateInstance) == 0) ||
         (std::strcmp(action, kOfxActionDestroyInstance) == 0) ) {
        return kOfxStatOK;
    }
    const bool down = std::strcmp(action, kOfxInteractActionPenDown) == 0;
    const bool motion = std::strcmp(action, kOfxInteractActionPenMotion) == 0;
    if (std::strcmp(action, kOfxInteractActionPenUp) == 0) {
        const bool wasDragging = gDragging;
        gDragging = false;

        return wasDragging ? kOfxStatOK : kOfxStatReplyDefault;
    }
    if ( !down && !(motion && gDragging) ) {
        return kOfxStatReplyDefault;
    }
    OfxImageEffectHandle effect = interactEffect(inArgs);
    OfxParamHandle translate = effect ? getParam(effect, kTranslate) : 0;
    OfxParamHandle center = effect ? getParam(effect, kCenter) : 0;
    double pen[2] = { 0., 0. };
    double t[2] = { 0., 0. };
    double c[2] = { 0., 0. };
    if ( !translate || !center ||
         (gPropSuite->propGetDoubleN(inArgs, kOfxInteractPropPenPosition, 2, pen) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(translate, &t[0], &t[1]) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(center, &c[0], &c[1]) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (down) {
        if (std::hypot(pen[0] - c[0] - t[0], pen[1] - c[1] - t[1]) > 10.) {
            return kOfxStatReplyDefault; // not on the handle
        }
        gDragging = true;
    } else {
        gParamSuite->paramSetValue(translate, t[0] + pen[0] - gLastPen[0], t[1] + pen[1] - gLastPen[1]);
    }
    gLastPen[0] = pen[0];
    gLastPen[1] = pen[1];

    return kOfxStatOK;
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

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ReadOverlayTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextReader);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetString(props, kTuttleOfxImageEffectPropSupportedExtensions, 0, "natrontestoverlay");
        gPropSuite->propSetDouble(props, kTuttleOfxImageEffectPropEvaluation, 0, 50.);
        gPropSuite->propSetPointer(props, kOfxImageEffectPluginPropOverlayInteractV1, 0, (void*)&overlayMain);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

        OfxParamSetHandle paramSet;
        if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kOfxImageEffectFileParamName, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropStringMode, 0, kOfxParamStringIsFilePath);
        gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, 1);
        const char* names[] = { kTranslate, kCenter };
        for (int i = 0; i < 2; ++i) {
            if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble2D, names[i], &props) != kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetString(props, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypeXYAbsolute);
            gPropSuite->propSetString(props, kOfxParamPropDefaultCoordinateSystem, 0, kOfxParamCoordinatesCanonical);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        if ( (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) == kOfxStatOK) && name &&
             (std::strcmp(name, kOfxImageEffectFileParamName) == 0) ) {
            OfxParamHandle center = getParam(effect, kCenter);
            if (center) {
                gParamSuite->paramSetValue(center, kSize / 2, kSize / 2);
            }
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        const double rod[4] = { 0., 0., kSize, kSize };
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, rod);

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

// the ID of PLUGINID_OFX_READSVG (Engine/EffectInstance.h)
OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.fxarena.openfx.ReadSVG", 90, 0, setHost, pluginMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
