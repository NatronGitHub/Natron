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

// net.natron.test.OverlayFocus (Tests/gui/test_overlay_focus.py): an identity filter whose overlay interact checks
// the order of its focus actions: "An interact instance should be issued a gain focus action before any key or pen
// actions are issued, and a lose focus action when it goes" (ofxInteracts.rst). Each overlay instance counts its
// GainFocus ("OverlayFocus.gain") and LoseFocus ("OverlayFocus.lose") actions, and the ones out of order:
// - "OverlayFocus.error.actionWithoutFocus": a pen motion, a pen down, a pen up or a key action while it does not
//   have the focus;
// - "OverlayFocus.error.gainWithFocus", "OverlayFocus.error.loseWithoutFocus": a second GainFocus, a LoseFocus
//   without a GainFocus before it;
// - "OverlayFocus.error.loseDuringDrag": a LoseFocus between a pen down and its pen up.
// "OverlayFocus.focused" is the number of its instances that have the focus, "OverlayFocus.key" the number of key
// actions they got, "OverlayFocus.motion" the number of pen motions. A pen down that comes right after a GainFocus
// counts in "OverlayFocus.downAfterGain" if a pen motion came between them (the click that gives the viewer the
// focus: GainFocus, a pen motion at the click, the pen down), in "OverlayFocus.error.downRightAfterGain" if not.
// Each pen down starts a drag, which it captures (kOfxStatOK), until the pen up. A pen up that ends a drag counts in
// "OverlayFocus.dragUp", and sets "OverlayFocus.upX" and "OverlayFocus.upY" to its pen position (canonical
// coordinates, rounded to the nearest integer).

#include <cmath>
#include <cstring>
#include <map>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

enum LastAction
{
    eLastOther,
    eLastGain, // GainFocus
    eLastGainMotion, // GainFocus, then a pen motion
};

struct FocusState
{
    bool focused = false;
    bool dragging = false;
    LastAction last = eLastOther;
};

// by overlay instance (the main thread runs the overlays)
std::map<const void*, FocusState> gStates;

OfxStatus
overlayMain(const char* action,
            const void* handle,
            OfxPropertySetHandle inArgs,
            OfxPropertySetHandle /*outArgs*/)
{
    if ( (std::strcmp(action, kOfxActionDescribe) == 0) || (std::strcmp(action, kOfxActionCreateInstance) == 0) ) {
        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        std::map<const void*, FocusState>::iterator found = gStates.find(handle);
        if (found != gStates.end()) {
            if (found->second.focused) {
                natronTestIncrementCounter("OverlayFocus.focused", -1);
            }
            gStates.erase(found);
        }

        return kOfxStatOK;
    }
    FocusState& state = gStates[handle];
    if (std::strcmp(action, kOfxInteractActionGainFocus) == 0) {
        natronTestIncrementCounter("OverlayFocus.gain");
        if (state.focused) {
            natronTestIncrementCounter("OverlayFocus.error.gainWithFocus");
        } else {
            natronTestIncrementCounter("OverlayFocus.focused");
        }
        state.focused = true;
        state.last = eLastGain;

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxInteractActionLoseFocus) == 0) {
        natronTestIncrementCounter("OverlayFocus.lose");
        if (!state.focused) {
            natronTestIncrementCounter("OverlayFocus.error.loseWithoutFocus");
        } else {
            natronTestIncrementCounter("OverlayFocus.focused", -1);
        }
        if (state.dragging) {
            natronTestIncrementCounter("OverlayFocus.error.loseDuringDrag");
        }
        state.focused = false;
        state.last = eLastOther;

        return kOfxStatReplyDefault;
    }
    const bool penDown = (std::strcmp(action, kOfxInteractActionPenDown) == 0);
    const bool penUp = (std::strcmp(action, kOfxInteractActionPenUp) == 0);
    const bool penMotion = (std::strcmp(action, kOfxInteractActionPenMotion) == 0);
    const bool key = (std::strcmp(action, kOfxInteractActionKeyDown) == 0) ||
                     (std::strcmp(action, kOfxInteractActionKeyUp) == 0) ||
                     (std::strcmp(action, kOfxInteractActionKeyRepeat) == 0);
    if ( (penDown || penUp || key || penMotion) && !state.focused ) {
        natronTestIncrementCounter("OverlayFocus.error.actionWithoutFocus");
    }
    if (key) {
        natronTestIncrementCounter("OverlayFocus.key");
    }
    if (penMotion) {
        natronTestIncrementCounter("OverlayFocus.motion");
    }
    if (penDown) {
        if (state.last == eLastGainMotion) {
            natronTestIncrementCounter("OverlayFocus.downAfterGain");
        } else if (state.last == eLastGain) {
            natronTestIncrementCounter("OverlayFocus.error.downRightAfterGain");
        }
    }
    if (penDown || penUp || key || penMotion) {
        // (not a draw action)
        state.last = (penMotion && (state.last == eLastGain)) ? eLastGainMotion : eLastOther;
    }
    if (penDown) {
        state.dragging = true;

        return kOfxStatOK; // captures the drag
    }
    if (penUp) {
        const bool wasDragging = state.dragging;
        state.dragging = false;
        if (wasDragging) {
            natronTestIncrementCounter("OverlayFocus.dragUp");
            double penPos[2] = { 0., 0. };
            gPropSuite->propGetDoubleN(inArgs, kOfxInteractPropPenPosition, 2, penPos);
            natronTestSetCounter( "OverlayFocus.upX", static_cast<int>( std::lround(penPos[0]) ) );
            natronTestSetCounter( "OverlayFocus.upY", static_cast<int>( std::lround(penPos[1]) ) );
        }

        return wasDragging ? kOfxStatOK : kOfxStatReplyDefault;
    }
    if (penMotion && state.dragging) {
        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
overlayFocusPluginMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "OverlayFocusTest");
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
    kOfxImageEffectPluginApi, 1, "net.natron.test.OverlayFocus", 1, 0, setHost, overlayFocusPluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
