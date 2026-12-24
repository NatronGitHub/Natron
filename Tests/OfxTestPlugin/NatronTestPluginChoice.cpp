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

// net.natron.test.ChoiceOrder (Tests/OfxChoiceOrder_Test.cpp): the UI order of the options of Choice params
// (kOfxParamPropChoiceOrder, OFX 1.5). Params:
// - ordered: options OptA, OptB, OptC, NewOpt with the order 0, 10, 30, 20 (the example of ofxParameter.rst,
//   with values that are not consecutive): displayed as OptA, OptB, NewOpt, OptC;
// - natural: options X, Y, Z, without an order (OFX 1.5.1's default: 0, 1, 2);
// - partialOrder: options P, Q, R, then the order values 5 and 1 set on the first two options (the third
//   keeps its index: 5, 1, 2);
// - duplicate: options A, B, C, and 0 set as the order of C (0, 1, 0: the same value twice, undefined
//   behaviour; the host must not crash).
// Counters ("ChoiceOrder.*"): orderSet / orderFailed (the status of propSetInt for the order of "ordered":
// "To query whether a host supports this, a plugin should attempt to set the property and check the return
// status").
//
// net.natron.test.ChoiceRestore (Tests/OfxChoiceRestore_Test.cpp): how a project restores a Choice param (#1876).
// Clips: Source, Output, and an optional Extra clip (input 1), which the tests leave unconnected (as the A input of a
// Merge often is, #3152). Multi-planar (kFnOfxImageEffectPropMultiPlanar), so the host adds no layer menus. Params:
// - noIDs: options B, C, D, without option IDs (no kOfxParamPropChoiceEnum), as a plug-in that doesn't use Natron's
//   extension: restored by the saved index; it animates (kOfxParamPropAnimates = 1);
// - withIDs: options A, B, C with the IDs a, b, c (kOfxParamPropChoiceEnum): restored by the saved ID; it animates;
// - dynamic: options A, B when described, which the instance replaces by X, Y, Z when it is created, as a menu built
//   from the inputs: its options are not fixed;
// - fromInput: options A, B when described, which the instance replaces by X, Y, Z when its Source clip changes and has
//   an image (a non-empty region of definition), as a menu built from the inputs, which a project only connects after
//   it has loaded the values;
// - fromInputReordered: as fromInput, with the options Y, X when described, and it animates: the options that it had
//   when the project was saved are not those of the describe, which has some of them at other indices;
// - layers: a layer menu with option IDs (as the Support library's appendOption() gives them), default 1 (Y): the
//   options X, Y, W (IDs x, y, w) when described and when its Source clip has no image, X, Y, Z (x, y, z) when it has
//   one, set one at a time as the Support library's resetOptions() and appendOption() do; it animates. The layer z,
//   the third option, is missing without an image, where another option (w) has its index.
// - keptLayers: the options of layers, which the plug-in sets in its getClipPreferences action, for its Source clip
//   (with z if the clip is connected, w otherwise), and default 1 (Y); it doesn't animate. As the Support library's
//   keepMissingOption (ofxsMultiPlane.cpp), the plug-in reads the selected option before it sets the options, and
//   keeps it, appended after them, if they lack it; it says so to the host (kNatronOfxParamPropChoiceKeepsMissingOption);
// - unkeptLayers: as keptLayers, without kNatronOfxParamPropChoiceKeepsMissingOption;
// - keptOnDemand: as keptLayers, but the plug-in sets the options only if they differ from those of the menu, or if it
//   keeps a missing option (as the Support library's updateInputChannelMenu(), ofxsMaskFromInput.cpp, which sets them
//   again, even to the same options, while it keeps one): without its Source clip, the options of the describe stay;
// - keptFixed: options A, B, C with the IDs a, b, c and the order 0, 20, 10 (kOfxParamPropChoiceOrder), which the
//   plug-in never changes, with kNatronOfxParamPropChoiceKeepsMissingOption (a plug-in that says it keeps a missing
//   option, but keeps the options it described); it doesn't animate;
// - keptEmpty: as keptLayers, with no options in the describe (as the Support library's menus of layers, e.g. CopyOFX's
//   Layer Copy Layer, describeInContextAddPlaneChoice()), and default 0; it reads the selected option by its enum
//   only, as the other menus, so that the host must append the enum of the option that it appends (no fallback to
//   the option's text, which the Support library's getChoiceOption() has).
// - firstLayer: as keptLayers, but its first option is the one that changes, and its default is 0: None, Y, W (IDs
//   none, y, w) when described and when its Source clip is not connected, X, Y, Z (x, y, z) when it is, as the Support
//   library's layer menus whose first option is that of the input, e.g. "none" for a disconnected input: the option at
//   the default index of a menu that nobody set is not the same before and after the input is connected; it animates,
//   as Shuffle's does (its keyframes follow their options when the options change, KnobChoice::remapKeyframeOptions()).
// Counters ("ChoiceRestore.*"): keepsMissingOptionFailed (propSetInt of kNatronOfxParamPropChoiceKeepsMissingOption
// failed); instanceChanged.withIDs.<index> (the value of "withIDs" at the time of the change, which instanceChanged
// read); instanceChanged.keptFixed.<index>.<n> (the same for "keptFixed", with its number of options, n);
// layers.read.<index> (the value of "layers" that the plug-in reads at the time of the change, once it has set its
// options); keptLayers.read.<enum> and unkeptLayers.read.<enum> (the enum of the option of the menu that the plug-in
// reads in getClipPreferences before it sets its options, "none" if its value is not one of the options), the same for
// keptOnDemand, and keptOnDemand.set (the plug-in set the options of keptOnDemand);
// read.withIDs.<index> and read.keptFixed.<index>.<n> (the value that getClipPreferences reads, and the number of
// options of keptFixed); keptFixed.order.<order> (the order of the fourth option of keptFixed, which the host
// appended, read in getClipPreferences).
//
// net.natron.test.StrChoice (Tests/OfxStrChoiceParam_Test.cpp): OFX 1.5 StrChoice params
// (kOfxParamTypeStrChoice). Params:
// - str: enums red, green, blue, alpha, options Red, Green, Blue, Alpha, default blue, order 0, 20, 10, 30
//   (displayed as Red, Blue, Green, Alpha);
// - strNoDefault: enums first, second, options First, Second, no default (the first option);
// - strAnimates: enums a, b, c, options Option A, Option B, Option C, default b, with kOfxParamPropAnimates = 1;
// - strCascading: enums red.dark, red.light, blue, options Red/Dark, Red/Light, Blue, cascading
//   (kNatronOfxParamPropChoiceCascading), with the tooltips (kOfxParamPropChoiceLabelOption) A dark red, A light red
//   and none;
// - strLong: enums an.enum.longer.than.the.short.string.buffer.one and ...two, options Long one, Long two (longer than
//   the short-string buffer of std::string, so a replaced string gets another buffer);
// - strSameLabels: enums one, two, other, options Same, Same, Other, default other (two options with one label);
// - strCase: enums ab, AB, cd, ef, options Lower, Upper, EF, Default, default ef (two enums that differ by letter
//   case only, and an option whose label differs from the enum of another by letter case only, #2953);
// - StrCase: the same as strCase (two params whose names differ by letter case only, #2935).
// Counters ("StrChoice.*"): defined / defineFailed (paramDefine of the StrChoice params), instanceChanged
// (of "str") and value.<enum> (the value of "str" that instanceChanged read), getFailed, instanceChanged.strAnimates,
// restoresChoiceAsStrChoice.<value> / .missing (kNatronOfxParamHostPropRestoresChoiceAsStrChoice, read at the describe),
// cascadingSet / cascadingFailed (the status of propSet for the cascading and tooltip properties of strCascading).

#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <nuke/fnOfxExtensions.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

OfxStatus
loadSuites()
{
    if (!gHost) {
        return kOfxStatErrMissingHostFeature;
    }
    gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
    gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
    gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);

    return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
}

OfxStatus
describe(OfxImageEffectHandle effect,
         const char* label)
{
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

    return kOfxStatOK;
}

OfxStatus
defineClips(OfxImageEffectHandle effect)
{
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

// a Choice param with the given options and, if nOrder > 0, the first nOrder values of order; its properties
// (0 if paramDefine failed)
OfxPropertySetHandle
defineChoice(OfxParamSetHandle paramSet,
             const char* name,
             const char* const* options,
             int nOptions,
             const int* order,
             int nOrder)
{
    OfxPropertySetHandle props = 0;

    if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypeChoice, name, &props) != kOfxStatOK) || !props ) {
        return 0;
    }
    for (int i = 0; i < nOptions; ++i) {
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, i, options[i]);
    }
    bool orderSet = true;
    for (int i = 0; i < nOrder; ++i) {
        orderSet = (gPropSuite->propSetInt(props, kOfxParamPropChoiceOrder, i, order[i]) == kOfxStatOK) && orderSet;
    }
    if ( std::strcmp(name, "ordered") == 0 ) {
        natronTestIncrementCounter(orderSet ? "ChoiceOrder.orderSet" : "ChoiceOrder.orderFailed");
    }

    return props;
}

OfxStatus
describeInContextChoiceOrder(OfxImageEffectHandle effect)
{
    OfxStatus stat = defineClips(effect);

    if (stat != kOfxStatOK) {
        return stat;
    }
    OfxParamSetHandle paramSet;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    const char* const ordered[] = { "OptA", "OptB", "OptC", "NewOpt" };
    const int orderedOrder[] = { 0, 10, 30, 20 };
    defineChoice(paramSet, "ordered", ordered, 4, orderedOrder, 4);
    const char* const natural[] = { "X", "Y", "Z" };
    defineChoice(paramSet, "natural", natural, 3, 0, 0);
    const char* const partial[] = { "P", "Q", "R" };
    const int partialOrder[] = { 5, 1 };
    defineChoice(paramSet, "partialOrder", partial, 3, partialOrder, 2);
    const char* const duplicate[] = { "A", "B", "C" };
    OfxPropertySetHandle duplicateProps = defineChoice(paramSet, "duplicate", duplicate, 3, 0, 0);
    if (duplicateProps) {
        gPropSuite->propSetInt(duplicateProps, kOfxParamPropChoiceOrder, 2, 0);
    }

    return kOfxStatOK;
}

OfxStatus
choiceOrderPluginMain(const char* action,
                      const void* handle,
                      OfxPropertySetHandle /*inArgs*/,
                      OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, "ChoiceOrderTest");
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContextChoiceOrder(effect);
    }

    return kOfxStatReplyDefault;
}

// a StrChoice param with the given enums and options, counting the result of paramDefine
OfxPropertySetHandle
defineStrChoice(OfxParamSetHandle paramSet,
                const char* name,
                const char* const* enums,
                const char* const* options,
                int nOptions)
{
    OfxPropertySetHandle props = 0;
    OfxStatus stat = gParamSuite->paramDefine(paramSet, kOfxParamTypeStrChoice, name, &props);

    natronTestIncrementCounter( (stat == kOfxStatOK && props) ? "StrChoice.defined" : "StrChoice.defineFailed" );
    if ( (stat != kOfxStatOK) || !props ) {
        return 0;
    }
    for (int i = 0; i < nOptions; ++i) {
        gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, i, enums[i]);
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, i, options[i]);
    }

    return props;
}

OfxStatus
describeInContextStrChoice(OfxImageEffectHandle effect)
{
    OfxStatus stat = defineClips(effect);

    if (stat != kOfxStatOK) {
        return stat;
    }
    OfxParamSetHandle paramSet;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    const char* const enums[] = { "red", "green", "blue", "alpha" };
    const char* const options[] = { "Red", "Green", "Blue", "Alpha" };
    OfxPropertySetHandle props = defineStrChoice(paramSet, "str", enums, options, 4);
    if (props) {
        gPropSuite->propSetString(props, kOfxParamPropDefault, 0, "blue");
        const int order[] = { 0, 20, 10, 30 };
        gPropSuite->propSetIntN(props, kOfxParamPropChoiceOrder, 4, order);
    }
    const char* const noDefaultEnums[] = { "first", "second" };
    const char* const noDefaultOptions[] = { "First", "Second" };
    defineStrChoice(paramSet, "strNoDefault", noDefaultEnums, noDefaultOptions, 2);
    const char* const longEnums[] = { "an.enum.longer.than.the.short.string.buffer.one",
                                      "an.enum.longer.than.the.short.string.buffer.two" };
    const char* const longOptions[] = { "Long one", "Long two" };
    defineStrChoice(paramSet, "strLong", longEnums, longOptions, 2);
    // (HostSupport declares these properties on StrChoice params)
    const char* const cascadingEnums[] = { "red.dark", "red.light", "blue" };
    const char* const cascadingOptions[] = { "Red/Dark", "Red/Light", "Blue" };
    props = defineStrChoice(paramSet, "strCascading", cascadingEnums, cascadingOptions, 3);
    const char* const tooltips[] = { "A dark red", "A light red", "" };
    const bool cascadingSet = props && (gPropSuite->propSetInt(props, kNatronOfxParamPropChoiceCascading, 0, 1) == kOfxStatOK) &&
                              (gPropSuite->propSetStringN(props, kOfxParamPropChoiceLabelOption, 3, tooltips) == kOfxStatOK);
    natronTestIncrementCounter(cascadingSet ? "StrChoice.cascadingSet" : "StrChoice.cascadingFailed");
    const char* const sameLabelsEnums[] = { "one", "two", "other" };
    const char* const sameLabelsOptions[] = { "Same", "Same", "Other" };
    props = defineStrChoice(paramSet, "strSameLabels", sameLabelsEnums, sameLabelsOptions, 3);
    if (props) {
        gPropSuite->propSetString(props, kOfxParamPropDefault, 0, "other");
    }
    const char* const caseEnums[] = { "ab", "AB", "cd", "ef" };
    const char* const caseOptions[] = { "Lower", "Upper", "EF", "Default" };
    for (const char* name : { "strCase", "StrCase" }) {
        props = defineStrChoice(paramSet, name, caseEnums, caseOptions, 4);
        if (props) {
            gPropSuite->propSetString(props, kOfxParamPropDefault, 0, "ef");
        }
    }
    const char* const animatesEnums[] = { "a", "b", "c" };
    const char* const animatesOptions[] = { "Option A", "Option B", "Option C" };
    props = defineStrChoice(paramSet, "strAnimates", animatesEnums, animatesOptions, 3);
    if (props) {
        gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1);
        gPropSuite->propSetString(props, kOfxParamPropDefault, 0, "b");
    }

    return kOfxStatOK;
}

// count the value of "str" that the plug-in reads when it changes
OfxStatus
instanceChangedStrChoice(OfxImageEffectHandle effect,
                         OfxPropertySetHandle inArgs)
{
    const char* name = 0;

    if ( !inArgs || (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ) {
        return kOfxStatReplyDefault;
    }
    if (std::strcmp(name, "strAnimates") == 0) {
        natronTestIncrementCounter("StrChoice.instanceChanged.strAnimates");

        return kOfxStatOK;
    }
    if (std::strcmp(name, "str") != 0) {
        return kOfxStatReplyDefault;
    }
    natronTestIncrementCounter("StrChoice.instanceChanged");
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    const char* value = 0;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "str", &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) || !value ) {
        natronTestIncrementCounter("StrChoice.getFailed");

        return kOfxStatFailed;
    }
    natronTestIncrementCounter( std::string("StrChoice.value.") + value );

    return kOfxStatOK;
}

OfxStatus
strChoicePluginMain(const char* action,
                    const void* handle,
                    OfxPropertySetHandle inArgs,
                    OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        // whether the host loads a Choice param of a project into this plug-in's StrChoice params
        int restores = -1;
        if (gPropSuite->propGetInt(gHost->host, kNatronOfxParamHostPropRestoresChoiceAsStrChoice, 0, &restores) != kOfxStatOK) {
            natronTestIncrementCounter("StrChoice.restoresChoiceAsStrChoice.missing");
        } else {
            natronTestIncrementCounter( std::string("StrChoice.restoresChoiceAsStrChoice.") + std::to_string(restores) );
        }

        return describe(effect, "StrChoiceTest");
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContextStrChoice(effect);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        return instanceChangedStrChoice(effect, inArgs);
    }

    return kOfxStatReplyDefault;
}

// the options of "layers" (props), with an image or not, one at a time, each enum before its option, as the Support
// library's ChoiceParam::resetOptions() and appendOption() set them; with noneFirst (firstLayer), None (none) instead
// of X (x) without an image
OfxStatus
setLayers(OfxPropertySetHandle props,
          bool hasImage,
          bool noneFirst = false)
{
    if ( (gPropSuite->propReset(props, kOfxParamPropChoiceOption) != kOfxStatOK) ||
         (gPropSuite->propReset(props, kOfxParamPropChoiceEnum) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    const bool none = noneFirst && !hasImage;
    const char* const options[] = { none ? "None" : "X", "Y", hasImage ? "Z" : "W" };
    const char* const enums[] = { none ? "none" : "x", "y", hasImage ? "z" : "w" };
    for (int i = 0; i < 3; ++i) {
        if ( (gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, i, enums[i]) != kOfxStatOK) ||
             (gPropSuite->propSetString(props, kOfxParamPropChoiceOption, i, options[i]) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
    }

    return kOfxStatOK;
}

OfxStatus
describeInContextChoiceRestore(OfxImageEffectHandle effect)
{
    OfxStatus stat = defineClips(effect);
    if (stat != kOfxStatOK) {
        return stat;
    }
    OfxPropertySetHandle extra;
    stat = gEffectSuite->clipDefine(effect, "Extra", &extra);
    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(extra, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    gPropSuite->propSetInt(extra, kOfxImageClipPropOptional, 0, 1);
    OfxParamSetHandle paramSet;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    const char* const noIDs[] = { "B", "C", "D" };
    OfxPropertySetHandle props = defineChoice(paramSet, "noIDs", noIDs, 3, 0, 0);
    if ( !props || (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    const char* const withIDs[] = { "A", "B", "C" };
    const char* const ids[] = { "a", "b", "c" };
    props = defineChoice(paramSet, "withIDs", withIDs, 3, 0, 0);
    if ( !props || (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    for (int i = 0; i < 3; ++i) {
        if (gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, i, ids[i]) != kOfxStatOK) {
            return kOfxStatFailed;
        }
    }
    const char* const dynamic[] = { "A", "B" };
    if ( !defineChoice(paramSet, "dynamic", dynamic, 2, 0, 0) || !defineChoice(paramSet, "fromInput", dynamic, 2, 0, 0) ) {
        return kOfxStatFailed;
    }
    const char* const reordered[] = { "Y", "X" };
    props = defineChoice(paramSet, "fromInputReordered", reordered, 2, 0, 0);
    if ( !props || (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if ( !( props = defineChoice(paramSet, "layers", 0, 0, 0, 0) ) || (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1) != kOfxStatOK) ||
         (gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 1) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    if (setLayers(props, false) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    for (const char * name : { "keptLayers", "unkeptLayers", "keptOnDemand" }) {
        if ( !( props = defineChoice(paramSet, name, 0, 0, 0, 0) ) ||
             (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0) != kOfxStatOK) ||
             (gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 1) != kOfxStatOK) ||
             (setLayers(props, false) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        if ( (std::strcmp(name, "unkeptLayers") != 0) &&
             (gPropSuite->propSetInt(props, kNatronOfxParamPropChoiceKeepsMissingOption, 0, 1) != kOfxStatOK) ) {
            natronTestIncrementCounter("ChoiceRestore.keepsMissingOptionFailed");
        }
    }
    if ( !( props = defineChoice(paramSet, "keptEmpty", 0, 0, 0, 0) ) ||
         (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (gPropSuite->propSetInt(props, kNatronOfxParamPropChoiceKeepsMissingOption, 0, 1) != kOfxStatOK) {
        natronTestIncrementCounter("ChoiceRestore.keepsMissingOptionFailed");
    }
    if ( !( props = defineChoice(paramSet, "firstLayer", 0, 0, 0, 0) ) ||
         (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 1) != kOfxStatOK) ||
         (setLayers(props, false, true) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (gPropSuite->propSetInt(props, kNatronOfxParamPropChoiceKeepsMissingOption, 0, 1) != kOfxStatOK) {
        natronTestIncrementCounter("ChoiceRestore.keepsMissingOptionFailed");
    }
    const int keptFixedOrder[] = { 0, 20, 10 };
    if ( !( props = defineChoice(paramSet, "keptFixed", withIDs, 3, keptFixedOrder, 3) ) ||
         (gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    for (int i = 0; i < 3; ++i) {
        if (gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, i, ids[i]) != kOfxStatOK) {
            return kOfxStatFailed;
        }
    }
    if (gPropSuite->propSetInt(props, kNatronOfxParamPropChoiceKeepsMissingOption, 0, 1) != kOfxStatOK) {
        natronTestIncrementCounter("ChoiceRestore.keepsMissingOptionFailed");
    }

    return kOfxStatOK;
}

// the getClipPreferences action: the options of the menu name ("keptLayers", "unkeptLayers", "keptOnDemand",
// "keptEmpty", "firstLayer") for the
// Source clip, connected or not, with the selected option appended if they lack it (as the Support library's
// appendMissingSelectedOption(), ofxsMultiPlane.cpp); keptOnDemand only if that changes its options or keeps an option
OfxStatus
setKeptLayers(OfxImageEffectHandle effect,
              const char* name)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    OfxPropertySetHandle props;
    int value = -1;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, &props) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    int nEnums = 0;
    gPropSuite->propGetDimension(props, kOfxParamPropChoiceEnum, &nEnums);
    std::string selectedEnum, selectedOption;
    const char* str = 0;
    if ( (value >= 0) && (value < nEnums) && (gPropSuite->propGetString(props, kOfxParamPropChoiceEnum, value, &str) == kOfxStatOK) && str ) {
        selectedEnum = str;
        if ( (gPropSuite->propGetString(props, kOfxParamPropChoiceOption, value, &str) == kOfxStatOK) && str ) {
            selectedOption = str;
        }
    }
    natronTestIncrementCounter( std::string("ChoiceRestore.") + name + ".read." + (selectedEnum.empty() ? std::string("none") : selectedEnum) );
    OfxImageClipHandle clip = 0;
    OfxPropertySetHandle clipProps = 0;
    int connected = 0;
    if ( (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &clip, &clipProps) != kOfxStatOK) ||
         (gPropSuite->propGetInt(clipProps, kOfxImageClipPropConnected, 0, &connected) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    const bool noneFirst = (std::strcmp(name, "firstLayer") == 0);
    const bool keeps = !( selectedEnum.empty() || ( selectedEnum == ( (noneFirst && !connected) ? "none" : "x" ) ) ||
                          (selectedEnum == "y") || ( selectedEnum == (connected ? "z" : "w") ) );
    if ( (std::strcmp(name, "keptOnDemand") == 0) && !keeps ) {
        // the options only if they change
        const char* const enums[] = { "x", "y", connected ? "z" : "w" };
        bool same = (nEnums == 3);
        for (int i = 0; same && i < 3; ++i) {
            same = (gPropSuite->propGetString(props, kOfxParamPropChoiceEnum, i, &str) == kOfxStatOK) && str &&
                   (std::strcmp(str, enums[i]) == 0);
        }
        if (same) {
            return kOfxStatOK;
        }
    }
    if (std::strcmp(name, "keptOnDemand") == 0) {
        natronTestIncrementCounter("ChoiceRestore.keptOnDemand.set");
    }
    if (setLayers(props, connected != 0, noneFirst) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    if (!keeps) {
        return kOfxStatOK;
    }
    if ( (gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, 3, selectedEnum.c_str()) != kOfxStatOK) ||
         (gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 3, selectedOption.c_str()) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return kOfxStatOK;
}

// the instance sets the options of "layers" for its Source clip, which has an image or not, then counts the value that
// it reads at time
OfxStatus
setInstanceLayers(OfxImageEffectHandle effect,
                  bool hasImage,
                  double time)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    OfxPropertySetHandle props;
    int value = -1;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "layers", &param, &props) != kOfxStatOK) ||
         (setLayers(props, hasImage) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    natronTestIncrementCounter( "ChoiceRestore.layers.read." + std::to_string(value) );

    return kOfxStatOK;
}

// the instance sets the options X, Y, Z of the param name
OfxStatus
setInstanceOptions(OfxImageEffectHandle effect,
                   const char* name)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    OfxPropertySetHandle props;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, &props) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    // as the Support library's ChoiceParam::resetOptions() and appendOption()
    if (gPropSuite->propReset(props, kOfxParamPropChoiceOption) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    const char* const options[] = { "X", "Y", "Z" };
    for (int i = 0; i < 3; ++i) {
        if (gPropSuite->propSetString(props, kOfxParamPropChoiceOption, i, options[i]) != kOfxStatOK) {
            return kOfxStatFailed;
        }
    }

    return kOfxStatOK;
}

// counts the value of the menu name at time: "ChoiceRestore.<prefix><name>.<value>", followed by ".<n>", the number of
// its options, for keptFixed
OfxStatus
countChoiceValue(OfxImageEffectHandle effect,
                 const char* name,
                 const std::string& prefix,
                 double time)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    OfxPropertySetHandle props = 0;
    int value = -1;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, &props) != kOfxStatOK) ||
         (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    std::string counter = "ChoiceRestore." + prefix + name + "." + std::to_string(value);
    if (std::strcmp(name, "keptFixed") == 0) {
        int n = -1;
        gPropSuite->propGetDimension(props, kOfxParamPropChoiceOption, &n);
        counter += "." + std::to_string(n);
        int order = 0;
        if ( (prefix == "read.") && (n == 4) && (gPropSuite->propGetInt(props, kOfxParamPropChoiceOrder, 3, &order) == kOfxStatOK) ) {
            natronTestIncrementCounter( "ChoiceRestore.keptFixed.order." + std::to_string(order) );
        }
    }
    natronTestIncrementCounter(counter);

    return kOfxStatOK;
}

// a change of the Source clip: the options of "layers" follow it, and, if it has an image, those of "fromInput" and
// "fromInputReordered"; a change of "withIDs" or "keptFixed" is counted
OfxStatus
instanceChangedChoiceRestore(OfxImageEffectHandle effect,
                             OfxPropertySetHandle inArgs)
{
    const char* type = 0;
    const char* name = 0;
    double time = 0.;
    if ( inArgs &&
         (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) == kOfxStatOK) && type &&
         (std::strcmp(type, kOfxTypeParameter) == 0) &&
         (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) == kOfxStatOK) && name &&
         ( (std::strcmp(name, "withIDs") == 0) || (std::strcmp(name, "keptFixed") == 0) ) ) {
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);

        return countChoiceValue(effect, name, "instanceChanged.", time);
    }
    if ( !inArgs ||
         (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) != kOfxStatOK) || !type ||
         (std::strcmp(type, kOfxTypeClip) != 0) ||
         (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ||
         (std::strcmp(name, kOfxImageEffectSimpleSourceClipName) != 0) ) {
        return kOfxStatReplyDefault;
    }
    gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    OfxImageClipHandle clip = 0;
    OfxRectD rod = { 0., 0., 0., 0. };
    const bool hasImage = (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &clip, 0) == kOfxStatOK) &&
                          (gEffectSuite->clipGetRegionOfDefinition(clip, time, &rod) == kOfxStatOK) && (rod.x2 > rod.x1) && (rod.y2 > rod.y1);
    if ( (setInstanceLayers(effect, hasImage, time) != kOfxStatOK) || !hasImage ) {
        return kOfxStatOK;
    }

    const OfxStatus stat = setInstanceOptions(effect, "fromInput");

    return (stat == kOfxStatOK) ? setInstanceOptions(effect, "fromInputReordered") : stat;
}

OfxStatus
choiceRestorePluginMain(const char* action,
                        const void* handle,
                        OfxPropertySetHandle inArgs,
                        OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        return loadSuites();
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        const OfxStatus stat = describe(effect, "ChoiceRestoreTest");
        OfxPropertySetHandle props;
        if ( (stat != kOfxStatOK) || (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        // multi-planar, as the Support library's plug-ins that have layer menus: no layer menus of the host (Natron's
        // channel selectors), whose restoration by a load would make the host compute the clip preferences
        gPropSuite->propSetInt(props, kFnOfxImageEffectPropMultiPlanar, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContextChoiceRestore(effect);
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        return setInstanceOptions(effect, "dynamic");
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        return instanceChangedChoiceRestore(effect, inArgs);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        // (the default preferences)
        const bool ok = (countChoiceValue(effect, "withIDs", "read.", 0.) == kOfxStatOK) &&
                        (countChoiceValue(effect, "keptFixed", "read.", 0.) == kOfxStatOK) &&
                        (setKeptLayers(effect, "keptLayers") == kOfxStatOK) && (setKeptLayers(effect, "unkeptLayers") == kOfxStatOK) &&
                        (setKeptLayers(effect, "keptOnDemand") == kOfxStatOK) &&
                        (setKeptLayers(effect, "keptEmpty") == kOfxStatOK) &&
                        (setKeptLayers(effect, "firstLayer") == kOfxStatOK);

        return ok ? kOfxStatReplyDefault : kOfxStatFailed;
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gChoiceOrderPlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ChoiceOrder", 1, 0, setHost, choiceOrderPluginMain
};
NatronTestPluginRegistrar gChoiceOrderRegistrar(&gChoiceOrderPlugin);

OfxPlugin gStrChoicePlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.StrChoice", 1, 0, setHost, strChoicePluginMain
};
NatronTestPluginRegistrar gStrChoiceRegistrar(&gStrChoicePlugin);

OfxPlugin gChoiceRestorePlugin = {
    kOfxImageEffectPluginApi, 1, "net.natron.test.ChoiceRestore", 1, 0, setHost, choiceRestorePluginMain
};
NatronTestPluginRegistrar gChoiceRestoreRegistrar(&gChoiceRestorePlugin);
} // anonymous namespace
