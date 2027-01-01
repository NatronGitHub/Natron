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

// net.natron.test.OverlayDrag (Tests/gui/test_overlay_drag_undo.py): a filter whose overlay interact captures every
// drag and, at each pen motion, sets its double parameters "y" then "x" in one edit block, as the Transform overlay
// sets all its parameters: y is the number of pen motions of the drag divided by 2, so that it changes only at every
// other motion, and x is the pen x. The keys E and T add 1 to x and to y, each in its own edit block, outside any drag
// (Tests/gui/test_overlay_key_undo.py); the key R sets a key of x, at the time of the overlay, to its value plus 1, and
// the key D deletes the key of x at that time, each in an edit block, the key Q sets x to its value plus 1, then a key
// of x to its value plus 2, in one edit block, the key I sets a key of x to its value plus 1, deletes it and sets it
// to its value plus 2, in one edit block, and the key V deletes all the keys of x and of y, then sets a key of x to its
// value plus 1, in one edit block (Tests/gui/test_undo_first_key_edit.py,
// Tests/gui/test_undo_plugin_delete_key.py). The pen up that ends a drag is counted ("OverlayDrag.penUp",
// Tests/gui/test_overlay_time.py). It is an identity, unless its parameter "delay" is set: then its render takes that
// many milliseconds (and leaves the output as the host gives it), so that the viewer renders while the overlay sets the
// parameters, which queues them (#1955). When its parameter "rodDelay" is set, its region of definition is the
// project's extent, which it reads from the host after that many milliseconds off the main thread, so that a viewer
// render still asks the host for it while the application quits (Tests/gui/test_exit_viewer_render_running.py), or so
// that a Write render lasts (Tests/gui/test_exit_write_render_running.py). Its push button "increment" adds 1 to y then
// to x in one edit block, from kOfxActionInstanceChanged, and its parameter "pad" has a parameter interact that does
// what the overlay does (Tests/gui/test_undo_plugin_edit_block_steps.py).

#include <chrono>
#include <cstring>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxKeySyms.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

// the current drag (one at a time: the main thread runs the overlays)
bool gDragging = false;
int gMotions = 0; // its pen motions

OfxStatus
setParams(OfxPropertySetHandle inArgs)
{
    OfxImageEffectHandle effect = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle x = 0, y = 0;
    double pen[2] = { 0., 0. };

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void**)&effect) != kOfxStatOK) || !effect ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "x", &x, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "y", &y, 0) != kOfxStatOK) ||
         (gPropSuite->propGetDoubleN(inArgs, kOfxInteractPropPenPosition, 2, pen) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "drag");
    // y first: when it changes, it is the first change of the block, which starts a new undo command unless
    // it is merged into the previous one
    gParamSuite->paramSetValue(y, (double)(gMotions / 2));
    gParamSuite->paramSetValue(x, pen[0]);
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

// adds 1 to the parameter in its own edit block
OfxStatus
incrementParam(OfxPropertySetHandle inArgs,
               const char* name)
{
    OfxImageEffectHandle effect = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double value = 0.;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void**)&effect) != kOfxStatOK) || !effect ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, name);
    gParamSuite->paramSetValue(param, value + 1.);
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

// sets a key of x at the time of the overlay action, to its value there plus 1, or deletes the key there, in an edit
// block
OfxStatus
keyParam(OfxPropertySetHandle inArgs,
         bool deleteKey)
{
    OfxImageEffectHandle effect = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double time = 0.;
    double value = 0.;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void**)&effect) != kOfxStatOK) || !effect ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "x", &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "key");
    if (deleteKey) {
        gParamSuite->paramDeleteKey(param, time);
    } else {
        gParamSuite->paramSetValueAtTime(param, time, value + 1.);
    }
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

// sets x to its value at the time of the overlay action plus 1, then a key of x there to that value plus 2, in one edit
// block: a static value set before the first key
OfxStatus
staticThenKeyParam(OfxPropertySetHandle inArgs)
{
    OfxImageEffectHandle effect = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double time = 0.;
    double value = 0.;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void**)&effect) != kOfxStatOK) || !effect ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "x", &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "staticThenKey");
    gParamSuite->paramSetValue(param, value + 1.);
    gParamSuite->paramSetValueAtTime(param, time, value + 2.);
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

// sets a key of x at the time of the overlay action to its value there plus 1, deletes it, then sets it to the value
// plus 2, in one edit block: a deletion between two changes at its time
OfxStatus
setDeleteSetKeyParam(OfxPropertySetHandle inArgs)
{
    OfxImageEffectHandle effect = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    double time = 0.;
    double value = 0.;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void**)&effect) != kOfxStatOK) || !effect ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "x", &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "setDeleteSetKey");
    gParamSuite->paramSetValueAtTime(param, time, value + 1.);
    gParamSuite->paramDeleteKey(param, time);
    gParamSuite->paramSetValueAtTime(param, time, value + 2.);
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

// deletes all the keys of x and of y, then sets a key of x at the time of the overlay action to its value there before
// the deletion plus 1, in one edit block: as a plug-in that loads a file of keys for several parameters
// (paramDeleteAllKeys() of each, then the new keys, e.g. the chan import of Card3D in openfx-misc)
OfxStatus
deleteAllThenKeyParam(OfxPropertySetHandle inArgs)
{
    OfxImageEffectHandle effect = 0;
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle param = 0;
    OfxParamHandle paramY = 0;
    double time = 0.;
    double value = 0.;

    if ( (gPropSuite->propGetPointer(inArgs, kOfxPropEffectInstance, 0, (void**)&effect) != kOfxStatOK) || !effect ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "x", &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "y", &paramY, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "deleteAllThenKey");
    gParamSuite->paramDeleteAllKeys(param);
    gParamSuite->paramDeleteAllKeys(paramY); // merged into the command that the first deletion created
    gParamSuite->paramSetValueAtTime(param, time, value + 1.);
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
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
    if (std::strcmp(action, kOfxInteractActionPenDown) == 0) {
        gDragging = true;
        gMotions = 0;

        return kOfxStatOK; // captures the drag
    }
    if (std::strcmp(action, kOfxInteractActionPenMotion) == 0) {
        if (!gDragging) {
            return kOfxStatReplyDefault; // hovering
        }
        ++gMotions;

        return setParams(inArgs);
    }
    if (std::strcmp(action, kOfxInteractActionPenUp) == 0) {
        if (gDragging) {
            natronTestIncrementCounter("OverlayDrag.penUp"); // the pen up of a drag (Tests/gui/test_overlay_time.py)
        }
        gDragging = false;

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxInteractActionKeyDown) == 0) {
        int key = 0;
        if (gPropSuite->propGetInt(inArgs, kOfxPropKeySym, 0, &key) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if ( (key == kOfxKey_e) || (key == kOfxKey_E) ) {
            return incrementParam(inArgs, "x");
        }
        if ( (key == kOfxKey_t) || (key == kOfxKey_T) ) {
            return incrementParam(inArgs, "y");
        }
        if ( (key == kOfxKey_r) || (key == kOfxKey_R) ) {
            return keyParam(inArgs, false);
        }
        if ( (key == kOfxKey_d) || (key == kOfxKey_D) ) {
            return keyParam(inArgs, true);
        }
        if ( (key == kOfxKey_q) || (key == kOfxKey_Q) ) {
            return staticThenKeyParam(inArgs);
        }
        if ( (key == kOfxKey_i) || (key == kOfxKey_I) ) {
            return setDeleteSetKeyParam(inArgs);
        }
        if ( (key == kOfxKey_v) || (key == kOfxKey_V) ) {
            return deleteAllThenKeyParam(inArgs);
        }

        return kOfxStatReplyDefault;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
defineParams(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = 0;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    const char* names[] = { "x", "y" };
    for (int i = 0; i < 2; ++i) {
        OfxPropertySetHandle props;
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, names[i], &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropDoubleType, 0, kOfxParamDoubleTypePlain);
        // they animate once a test sets a key (test_overlay_drag_undo.py)
    }
    const char* delays[] = { "delay", "rodDelay" };
    for (int i = 0; i < 2; ++i) {
        OfxPropertySetHandle props;
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, delays[i], &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0);
    }
    OfxPropertySetHandle props;
    if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "increment", &props) != kOfxStatOK) ||
         (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "pad", &props) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&overlayMain);

    return kOfxStatOK;
}

// the push button "increment": adds 1 to y then to x in one edit block
OfxStatus
instanceChanged(OfxImageEffectHandle effect,
                OfxPropertySetHandle inArgs)
{
    const char* name = 0;
    OfxParamSetHandle paramSet = 0;

    if ( (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ||
         (std::strcmp(name, "increment") != 0) ) {
        return kOfxStatReplyDefault;
    }
    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "increment");
    for (const char* param : { "y", "x" }) {
        OfxParamHandle handle = 0;
        double value = 0.;
        if ( (gParamSuite->paramGetHandle(paramSet, param, &handle, 0) == kOfxStatOK) &&
             (gParamSuite->paramGetValue(handle, &value) == kOfxStatOK) ) {
            gParamSuite->paramSetValue(handle, value + 1.);
        }
    }
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

// the integer parameter name ("delay" or "rodDelay", milliseconds), 0 if it can't be read
int
getDelay(OfxImageEffectHandle effect,
         const char* name = "delay")
{
    OfxParamSetHandle paramSet = 0;
    OfxParamHandle delay = 0;
    int ms = 0;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &delay, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(delay, &ms) != kOfxStatOK) ) {
        return 0;
    }

    return ms;
}

// the thread of kOfxActionLoad, which the host calls on its main thread
std::thread::id gMainThread;

OfxStatus
overlayDragPluginMain(const char* action,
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
        gMainThread = std::this_thread::get_id();

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "OverlayDragTest");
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
        return instanceChanged(effect, inArgs);
    }
    if (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) {
        if (getDelay(effect) > 0) {
            return kOfxStatReplyDefault; // renders
        }
        // the output is the input
        gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        const int rodDelay = getDelay(effect, "rodDelay");
        if (rodDelay <= 0) {
            return kOfxStatReplyDefault; // the input's
        }
        // (not on the main thread, which would only freeze the GUI) then, as a plug-in that asks the host for
        // something after a long computation, the project's extent
        if (std::this_thread::get_id() != gMainThread) {
            std::this_thread::sleep_for( std::chrono::milliseconds(rodDelay) );
        }
        OfxPropertySetHandle props;
        double offset[2] = { 0., 0. };
        double size[2] = { 0., 0. };
        if ( (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) ||
             (gPropSuite->propGetDoubleN(props, kOfxImageEffectPropProjectOffset, 2, offset) != kOfxStatOK) ||
             (gPropSuite->propGetDoubleN(props, kOfxImageEffectPropProjectSize, 2, size) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        double rod[4] = { offset[0], offset[1], offset[0] + size[0], offset[1] + size[1] };
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, rod);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        natronTestIncrementCounter("OverlayDrag.render"); // (Tests/gui/test_overlay_drag_hold_renders.py)
        std::this_thread::sleep_for( std::chrono::milliseconds( getDelay(effect) ) );

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.OverlayDrag", 1, 0, setHost, overlayDragPluginMain
};
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
