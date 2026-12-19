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

// net.natron.test.OverlayViewport (Tests/gui/test_overlay_deleted_viewer.py): an identity filter with an overlay
// interact, which reads the viewport properties of its interact outside the interact actions, as a plug-in may do
// from a parameter change: the push button "probe" (its kOfxActionInstanceChanged) reads kOfxInteractPropPixelScale
// on the interact's property set and sets "OverlayViewport.pixelScaleX" and "OverlayViewport.pixelScaleY" to it,
// times 1000 and rounded, and counts in "OverlayViewport.probes". The draw actions count in "OverlayViewport.draw".

#include <cmath>
#include <cstring>
#include <map>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxInteractSuiteV1* gInteractSuite = 0;

// the overlay interact of each effect instance (the main thread runs the overlays and InstanceChanged)
std::map<void*, OfxInteractHandle> gInteracts;

OfxStatus
overlayMain(const char* action,
            const void* handle,
            OfxPropertySetHandle /*inArgs*/,
            OfxPropertySetHandle /*outArgs*/)
{
    OfxInteractHandle interact = (OfxInteractHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return kOfxStatOK;
    }
    if ( (std::strcmp(action, kOfxActionCreateInstance) == 0) || (std::strcmp(action, kOfxActionDestroyInstance) == 0) ) {
        OfxPropertySetHandle props;
        if (gInteractSuite->interactGetPropertySet(interact, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        void* effect = 0;
        gPropSuite->propGetPointer(props, kOfxPropEffectInstance, 0, &effect);
        if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
            gInteracts[effect] = interact;
        } else {
            gInteracts.erase(effect);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxInteractActionDraw) == 0) {
        natronTestIncrementCounter("OverlayViewport.draw");

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

// the "probe" button: the pixel scale of the overlay's viewport, outside the interact actions
void
probe(OfxImageEffectHandle effect)
{
    std::map<void*, OfxInteractHandle>::const_iterator found = gInteracts.find( (void*)effect );
    if ( found == gInteracts.end() ) {
        return;
    }
    OfxPropertySetHandle props;
    if (gInteractSuite->interactGetPropertySet(found->second, &props) != kOfxStatOK) {
        return;
    }
    double pixelScale[2] = { 0., 0. };
    gPropSuite->propGetDoubleN(props, kOfxInteractPropPixelScale, 2, pixelScale);
    natronTestSetCounter( "OverlayViewport.pixelScaleX", static_cast<int>( std::lround(pixelScale[0] * 1000.) ) );
    natronTestSetCounter( "OverlayViewport.pixelScaleY", static_cast<int>( std::lround(pixelScale[1] * 1000.) ) );
    natronTestIncrementCounter("OverlayViewport.probes");
}

OfxStatus
overlayViewportPluginMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "OverlayViewportTest");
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
        OfxParamSetHandle paramSet;
        OfxStatus stat = gEffectSuite->getParamSet(effect, &paramSet);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;

        return gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "probe", &props);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name);
        if ( name && (std::strcmp(name, "probe") == 0) ) {
            probe(effect);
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
    kOfxImageEffectPluginApi, 1, "net.natron.test.OverlayViewport", 1, 0, setHost, overlayViewportPluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
