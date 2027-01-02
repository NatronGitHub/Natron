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

// net.natron.test.ViewerShortcutsOld and net.natron.test.ViewerShortcutsNew (Tests/OfxParamUI_Test.cpp,
// Tests/gui/test_viewer_plugin_shortcuts.py): generators with three parameters in their viewer interface
// (kNatronOfxImageEffectPropInViewerContextParamsOrder), each with kNatronOfxParamPropInViewerContextCanHaveShortcut,
// defined in kOfxImageEffectActionDescribeInContext: the push buttons "nudge" (label "Nudge") and "kp5" (label
// "Keypad 5"), and the toggable boolean button "tool" (label "Tool", kNatronOfxBooleanParamPropIsToggableButton).
// They declare a viewer shortcut for each (kNatronOfxImageEffectPropInViewerContextDefaultShortcuts, ofxNatron.h):
// - Old, as openfx's Support library wrote them before NatronGitHub/openfx#647: no
//   kNatronOfxImageEffectPropInViewerContextShortcutHasKeypadModifier, and the modifiers as the bits of
//   OFX::ShortcutModifierEnum (Shift 1, Control 2): nudge is Shift+4, tool is Control+J, kp5 is kOfxKey_KP_5;
// - New, as it writes them since: the keypad property too, and the modifiers as 0 or 1: nudge is 4 with the keypad
//   modifier, tool is Control+J, kp5 is kOfxKey_KP_5 (a keypad symbol, without the keypad modifier).
// "nudge" also adds 1 to the double parameter "value", in an edit block. "kp5" adds 1 to "value", reports its progress,
// which makes the host process the events that wait, then adds 1 to "value2", in one edit block.
// net.natron.test.ViewerShortcutsNoOverlay is New without an overlay interact. kOfxActionInstanceChanged counts the
// changes of each parameter: counter "<plug-in>.<name>.changed", where <plug-in> is ViewerShortcutsOld,
// ViewerShortcutsNew or ViewerShortcutsNoOverlay.

#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxInteract.h>
#include <ofxKeySyms.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxProgress.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = nullptr;
const OfxPropertySuiteV1* gPropSuite = nullptr;
const OfxImageEffectSuiteV1* gEffectSuite = nullptr;
const OfxParameterSuiteV1* gParamSuite = nullptr;
const OfxProgressSuiteV1* gProgressSuite = nullptr;

// Old and New have an overlay that does nothing, so that their shortcuts go through the overlay key path
// (ViewerTab::notifyOverlaysKeyDown_internal()); NoOverlay's go through the lookup for the nodes without an overlay.
OfxStatus
overlayMain(const char* /*action*/,
            const void* /*handle*/,
            OfxPropertySetHandle /*inArgs*/,
            OfxPropertySetHandle /*outArgs*/)
{
    return kOfxStatReplyDefault;
}

// the plug-in's label without "Test", and the prefix of its counters
const char*
variantName(bool newForm,
            bool withOverlay)
{
    return !withOverlay ? "ViewerShortcutsNoOverlay" : newForm ? "ViewerShortcutsNew" : "ViewerShortcutsOld";
}

OfxStatus
describe(OfxImageEffectHandle effect,
         bool newForm,
         bool withOverlay)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxPropLabel, 0, ( std::string( variantName(newForm, withOverlay) ) + "Test" ).c_str() );
    gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
    gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
    if (withOverlay) {
        gPropSuite->propSetPointer(props, kOfxImageEffectPluginPropOverlayInteractV1, 0, (void*)&overlayMain);
    }
    const char* const names[] = { "nudge", "tool", "kp5" };
    // the old form's nudge, Shift+4, is also a key of Natron's viewer (Connect Viewer B Side to Input 4), which the
    // plug-in's shortcut overrides while the node's settings panel is open; tool's J without Control is the player's
    // Play Backward
    const int symbols[] = { kOfxKey_4, kOfxKey_J, kOfxKey_KP_5 };
    // the old form: the bits of OFX::ShortcutModifierEnum (eShortcutModifierShift 1, eShortcutModifierCtrl 2)
    const int ctrl[] = { 0, newForm ? 1 : 2, 0 };
    const int shift[] = { newForm ? 0 : 1, 0, 0 };
    const int keypad[] = { 1, 0, 0 };
    for (int i = 0; i < 3; ++i) {
        gPropSuite->propSetString(props, kNatronOfxImageEffectPropInViewerContextDefaultShortcuts, i, names[i]);
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropInViewerContextShortcutSymbol, i, symbols[i]);
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropInViewerContextShortcutHasControlModifier, i, ctrl[i]);
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropInViewerContextShortcutHasShiftModifier, i, shift[i]);
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropInViewerContextShortcutHasAltModifier, i, 0);
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropInViewerContextShortcutHasMetaModifier, i, 0);
        if (newForm) {
            gPropSuite->propSetInt(props, kNatronOfxImageEffectPropInViewerContextShortcutHasKeypadModifier, i, keypad[i]);
        }
    }

    return kOfxStatOK;
}

OfxStatus
describeInContext(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    OfxParamSetHandle paramSet = nullptr;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    struct Param
    {
        const char* name;
        const char* label;
        const char* type;
    };
    const Param params[] = {
        { "nudge", "Nudge", kOfxParamTypePushButton },
        { "tool", "Tool", kOfxParamTypeBoolean },
        { "kp5", "Keypad 5", kOfxParamTypePushButton },
    };
    OfxPropertySetHandle effectProps;
    stat = gEffectSuite->getPropertySet(effect, &effectProps);
    if (stat != kOfxStatOK) {
        return stat;
    }
    int i = 0;
    for (const Param& p : params) {
        if (gParamSuite->paramDefine(paramSet, p.type, p.name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, p.label);
        gPropSuite->propSetInt(props, kNatronOfxParamPropInViewerContextCanHaveShortcut, 0, 1);
        if (std::strcmp(p.type, kOfxParamTypeBoolean) == 0) {
            gPropSuite->propSetInt(props, kNatronOfxBooleanParamPropIsToggableButton, 0, 1);
        }
        gPropSuite->propSetString(effectProps, kNatronOfxImageEffectPropInViewerContextParamsOrder, i++, p.name);
    }

    stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "value", &props);

    return (stat != kOfxStatOK) ? stat : gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "value2", &props);
}

// adds 1 to the parameter
OfxStatus
increment(OfxParamSetHandle paramSet,
          const char* name)
{
    OfxParamHandle param = nullptr;
    double value = 0.;

    if ( (gParamSuite->paramGetHandle(paramSet, name, &param, nullptr) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return gParamSuite->paramSetValue(param, value + 1.);
}

// adds 1 to "value" in an edit block
OfxStatus
incrementValue(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = nullptr;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "nudge");
    const OfxStatus stat = increment(paramSet, "value");
    gParamSuite->paramEditEnd(paramSet);

    return stat;
}

// adds 1 to "value" then to "value2" in an edit block, with a progress update between them
OfxStatus
incrementBothValues(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = nullptr;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gProgressSuite->progressStart(effect, "kp5") != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "kp5");
    const OfxStatus stat = increment(paramSet, "value");
    gProgressSuite->progressUpdate(effect, 0.5);
    const OfxStatus stat2 = increment(paramSet, "value2");
    gParamSuite->paramEditEnd(paramSet);
    gProgressSuite->progressEnd(effect);

    return (stat != kOfxStatOK) ? stat : stat2;
}

OfxStatus
shortcutsMain(const char* action,
              const void* handle,
              OfxPropertySetHandle inArgs,
              bool newForm,
              bool withOverlay)
{
    OfxImageEffectHandle effect = static_cast<OfxImageEffectHandle>( const_cast<void*>(handle) );

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = static_cast<const OfxPropertySuiteV1*>( gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1) );
        gEffectSuite = static_cast<const OfxImageEffectSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1) );
        gParamSuite = static_cast<const OfxParameterSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1) );
        gProgressSuite = static_cast<const OfxProgressSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxProgressSuite, 1) );

        return (gPropSuite && gEffectSuite && gParamSuite && gProgressSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, newForm, withOverlay);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* type = nullptr;
        const char* name = nullptr;
        if ( (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) == kOfxStatOK) && type &&
             (std::strcmp(type, kOfxTypeParameter) == 0) &&
             (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) == kOfxStatOK) && name ) {
            natronTestIncrementCounter(std::string( variantName(newForm, withOverlay) ) + "." + name + ".changed");
            if (std::strcmp(name, "nudge") == 0) {
                return incrementValue(effect);
            }
            if (std::strcmp(name, "kp5") == 0) {
                return incrementBothValues(effect);
            }
        }

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
oldMain(const char* action,
        const void* handle,
        OfxPropertySetHandle inArgs,
        OfxPropertySetHandle /*outArgs*/)
{
    return shortcutsMain(action, handle, inArgs, false, true);
}

OfxStatus
newMain(const char* action,
        const void* handle,
        OfxPropertySetHandle inArgs,
        OfxPropertySetHandle /*outArgs*/)
{
    return shortcutsMain(action, handle, inArgs, true, true);
}

OfxStatus
noOverlayMain(const char* action,
              const void* handle,
              OfxPropertySetHandle inArgs,
              OfxPropertySetHandle /*outArgs*/)
{
    return shortcutsMain(action, handle, inArgs, true, false);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gOldPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ViewerShortcutsOld", 1, 0, setHost, oldMain };
OfxPlugin gNewPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ViewerShortcutsNew", 1, 0, setHost, newMain };
OfxPlugin gNoOverlayPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ViewerShortcutsNoOverlay", 1, 0, setHost, noOverlayMain };
NatronTestPluginRegistrar gOldRegistrar(&gOldPlugin);
NatronTestPluginRegistrar gNewRegistrar(&gNewPlugin);
NatronTestPluginRegistrar gNoOverlayRegistrar(&gNoOverlayPlugin);
} // anonymous namespace
