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

// A reader and a writer, each in two major versions, 90.0 and 91.0 (Tests/ReadWriteVersion_Test.cpp, #1681):
// a project loads the version of the decoder or encoder of its Read and Write nodes that it was saved with,
// not the newest one. They read and write nothing (their output image is 0).
// The Read and Write nodes only wrap the bundled readers and writers (ReadNode::isBundledReader(),
// WriteNode::isBundledWriter()), so they use the IDs of ReadCDR (openfx-arena) and WritePFM (openfx-io),
// with majors above those of the real plug-ins, and only the "natrontestversion" file extension.
// Warning: in the processes that load this bundle (the Tests binary and the GUI tests, see
// Tests/CMakeLists.txt), these are the newest ReadCDR and WritePFM, which read and write nothing: a
// test that reads .cdr or writes .pfm files through a Read or Write node must use another format.
// Both also update a parameter in their create instance action, as a plug-in does to update a value that its
// older versions saved (Tests/ReadWriteVersion_Test.cpp, #2407): kParamUpdated 1 becomes 2. They hide kParamHidden
// there and when their file changes, as a plug-in hides a parameter that its file doesn't use (#2408). When they are told
// of a user edit of kParamSource, they set kParamDependent to its value, as a reader sets its Starting Time when the
// user sets its First Frame (#2338). They record the
// changes that the host tells them of as user edits (kOfxChangeUserEdited) in kParamUserEdits, a parameter that is not
// saved: "[" and "]" for kOfxActionBeginInstanceChanged and kOfxActionEndInstanceChanged, and "name=value;" ("name;" for
// a parameter that is not an integer) for each kOfxActionInstanceChanged, as a plug-in sees the values loaded from a
// preset, or set by the script of a PyPlug or a toolset (#2423). They record the clips that the host tells them of as
// changed by the host (kOfxChangePluginEdited, as after a project load, in
// OfxEffectInstance::onInputsRestoredAfterProjectLoad()) in kParamPluginEdits ("name;"), which is not saved either.
// They set kParamSetByPlugin to 1 in their create instance
// action, and to 0 when their file changes, as a reader resets its frame range for a new file. kParamFixedMenu is a menu
// with fixed options and no option IDs, which a project restores by its index (#3038); kParamIDMenu a menu with option
// IDs, which a load restores by its saved option, at the index that the option has. kParamAddedMenu is a menu whose
// options, first and second, have no option IDs, to which the instance appends the option kParamAddedOption (a string,
// if it is not empty and the menu doesn't have it) in its create instance action, when its file changes and when
// kParamAddedOption changes, as ReadPSD (openfx-arena) appends the option of a missing ICC profile to its profile menus
// (#2728). kParamEmptyMenu is a menu without options, to which the instance appends kParamAddedOption in the same way,
// as WriteOIIO (openfx-io) sets the options of its outputChannels plane menu in its create instance action. The writer
// has ParamExistingInstance, which it sets in its create instance action, as openfx-io's GenericWriter says that it set
// its parameters from its file: a Python project saved by Natron sets it, so a Write that the user adds by hand to the
// file is told apart from the saved ones (AppInstance::runPythonProjectScript()). The reader has none, so its Read
// nodes follow the header of the file. The writer also has a sublabel (kNatronOfxParamStringSublabelName), secret and
// not saved, as GenericWriter: the host sets it to the name of its file (Node::onFileNameParameterChanged()) and shows
// it in the label of the Write node; its change is not recorded in kParamUserEdits, and a begin/end pair that has only
// that change is not recorded either.
// For Tests/OfxInstanceChangedLock_Test.cpp (EncoderInsideAWrite, #2479): while "VersionWriter.setOnClipChange" is set,
// the writer sets kParamSetByPlugin to 2, a clip preferences parameter (kOfxImageEffectPropClipPreferencesSlaveParam),
// in the kOfxActionInstanceChanged of a clip changed by the user, while it holds a "lock" that its clip preferences
// action would take, and it counts the clip preferences actions run on the same thread while it holds it
// ("VersionWriter.clipPreferencesUnderLock"; "VersionWriter.clipPreferences" counts them all), as
// net.natron.test.InstanceChangedLock does.
// For Tests/gui/test_write_file_change_render.py, the writer counts its instances destroyed in "VersionWriter.destroyed"
// and the renders of each frame N in "VersionWriter.frameN", and while "VersionWriter.wait" is set, its render sets
// "VersionWriter.started", waits up to 5 s for "VersionWriter.go", then 500 ms more, and only then reads kParamDependent,
// as a writer reads its parameters in its render: it adds 1 to "VersionWriter.read", or to "VersionWriter.readFailed"
// if it can't.
// For Tests/gui/test_unlicensed_write_warning.py, while "VersionWriter.fail" is set, the writer's render fails
// (kOfxStatFailed, with no message of its own).

#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>
#include <ofxNatron.h> // kNatronOfxParamStringSublabelName
#include <tuttle/ofxReadWrite.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

// the parameter that the create instance action updates (see the comment at the top)
const char* const kParamUpdated = "natronTestUpdatedOnCreate";
const char* const kParamHidden = "natronTestHiddenOnCreate";
const char* const kParamUserEdits = "natronTestUserEdits";
const char* const kParamPluginEdits = "natronTestPluginEdits";
const char* const kParamSetByPlugin = "natronTestSetByPlugin";
// kParamDependent is set to the value of kParamSource when the plug-in is told of a user edit of kParamSource
const char* const kParamSource = "natronTestSource";
const char* const kParamDependent = "natronTestDependent";
// a menu with fixed options and no option IDs (kOfxParamPropChoiceEnum), which a project restores by its index
const char* const kParamFixedMenu = "natronTestFixedMenu";
// a menu with option IDs a, b, c (kOfxParamPropChoiceEnum), which a load restores by its saved option
const char* const kParamIDMenu = "natronTestIDMenu";
// a menu with the options first and second and no option IDs, to which the instance appends kParamAddedOption
const char* const kParamAddedMenu = "natronTestAddedMenu";
const char* const kParamAddedOption = "natronTestAddedOption";
// a menu without options, to which the instance appends kParamAddedOption
const char* const kParamEmptyMenu = "natronTestEmptyMenu";
// the writer's boolean that says whether it set its parameters from its file (kOfxIOParamExistingInstance,
// Engine/EffectInstance.h; GenericWriter in openfx-io)
const char* const kParamExistingInstance = "ParamExistingInstance";
// the "lock" held by this thread while the writer sets kParamSetByPlugin in a clip change (see the comment at the top)
thread_local int tLockHeld = 0;

// sets the integer parameter name to value
OfxStatus
setIntParam(OfxImageEffectHandle effect,
            const char* name,
            int value)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return gParamSuite->paramSetValue(param, value);
}

// marks the sublabel's change in kParamUserEdits until the end of its begin/end pair (recordUserEdit())
const char* const kSublabelMark = "<sublabel>";

// appends text to the string parameter record (kParamUserEdits by default)
OfxStatus
recordUserEdit(OfxImageEffectHandle effect,
               const std::string& text,
               const char* record = kParamUserEdits)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    const char* recorded = 0;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, record, &param, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(param, &recorded) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    std::string all(recorded ? recorded : "");
    const std::size_t begin = all.rfind('[');
    const std::size_t end = all.rfind(']');
    const bool inPair = (begin != std::string::npos) && ( (end == std::string::npos) || (end < begin) );
    // the sublabel's change is marked only in a begin/end pair
    if ( (text == kSublabelMark) && !inPair ) {
        return kOfxStatOK;
    }
    // at the end of a begin/end pair, the sublabel's mark is removed, and the pair too if the mark was all it had
    const std::size_t mark = ( (text == "]") && inPair ) ? all.find(kSublabelMark, begin) : std::string::npos;
    if (mark != std::string::npos) {
        all.erase( mark, std::strlen(kSublabelMark) );
        if ( all.size() == begin + 1 ) {
            all.erase(begin);

            return gParamSuite->paramSetValue( param, all.c_str() );
        }
    }
    all += text;

    return gParamSuite->paramSetValue( param, all.c_str() );
}

// whether inArgs, the arguments of an instance changed action, have the reason changeReason
bool
hasChangeReason(OfxPropertySetHandle inArgs,
                const char* changeReason)
{
    const char* reason = 0;

    return inArgs && (gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason) == kOfxStatOK) && reason &&
           (std::strcmp(reason, changeReason) == 0);
}

// whether inArgs, the arguments of an instance changed action, have the reason kOfxChangeUserEdited
bool
isUserEdit(OfxPropertySetHandle inArgs)
{
    return hasChangeReason(inArgs, kOfxChangeUserEdited);
}

// whether inArgs, the arguments of an instance changed action, are about a clip
bool
isClipChange(OfxPropertySetHandle inArgs)
{
    const char* type = 0;

    return (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) == kOfxStatOK) && type &&
           (std::strcmp(type, kOfxTypeClip) == 0);
}

// appends kParamAddedOption to the options of kParamAddedMenu and kParamEmptyMenu, if it is not empty and the menu
// doesn't have it
OfxStatus
appendAddedOption(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle option;
    const char* added = 0;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamAddedOption, &option, 0) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(option, &added) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (!added || !*added) {
        return kOfxStatOK;
    }
    for (const char* menuName : { kParamAddedMenu, kParamEmptyMenu }) {
        OfxParamHandle menu;
        OfxPropertySetHandle menuProps;
        int count = 0;
        if ( (gParamSuite->paramGetHandle(paramSet, menuName, &menu, &menuProps) != kOfxStatOK) ||
             (gPropSuite->propGetDimension(menuProps, kOfxParamPropChoiceOption, &count) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        bool found = false;
        for (int i = 0; i < count && !found; ++i) {
            const char* existing = 0;
            found = (gPropSuite->propGetString(menuProps, kOfxParamPropChoiceOption, i, &existing) == kOfxStatOK) && existing &&
                    (std::strcmp(existing, added) == 0);
        }
        if ( !found && (gPropSuite->propSetString(menuProps, kOfxParamPropChoiceOption, count, added) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
    }

    return kOfxStatOK;
}

// hides kParamHidden
OfxStatus
hideParam(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet;
    OfxParamHandle param;
    OfxPropertySetHandle props;
    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, kParamHidden, &param, &props) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }

    return gPropSuite->propSetInt(props, kOfxParamPropSecret, 0, 1);
}

OfxStatus
versionPluginMain(bool isReader,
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

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, isReader ? "ReadVersionTest" : "WriteVersionTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0,
                                  isReader ? kOfxImageEffectContextReader : kOfxImageEffectContextWriter);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetString(props, kTuttleOfxImageEffectPropSupportedExtensions, 0, "natrontestversion");
        gPropSuite->propSetDouble(props, kTuttleOfxImageEffectPropEvaluation, 0, 50.);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        // A Source clip in both, as the bundled readers and writers (openfx-io's GenericReader and
        // GenericWriter) define it: the Read node's only input ("Sync") is the Source clip of its decoder
        // (ReadNode::addAcceptedComponents() asks the decoder for input 0), optional for a reader.
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        if (isReader) {
            gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
        }
        stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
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
        gPropSuite->propSetInt(props, kOfxParamPropStringFilePathExists, 0, isReader ? 1 : 0);
        if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, kParamUpdated, &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, kParamHidden, &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, kParamSetByPlugin, &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, kParamSource, &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, kParamDependent, &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeChoice, kParamFixedMenu, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 0, "first");
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 1, "second");
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 2, "third");
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeChoice, kParamIDMenu, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        const char* const idOptions[] = { "A", "B", "C" };
        const char* const ids[] = { "a", "b", "c" };
        for (int i = 0; i < 3; ++i) {
            gPropSuite->propSetString(props, kOfxParamPropChoiceOption, i, idOptions[i]);
            gPropSuite->propSetString(props, kOfxParamPropChoiceEnum, i, ids[i]);
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeChoice, kParamAddedMenu, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 0, "first");
        gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 1, "second");
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeChoice, kParamEmptyMenu, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kParamAddedOption, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kParamUserEdits, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropPersistant, 0, 0);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kParamPluginEdits, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropPersistant, 0, 0);
        // (GenericWriterDescribeInContextBegin() in openfx-io)
        if (!isReader) {
            if (gParamSuite->paramDefine(paramSet, kOfxParamTypeString, kNatronOfxParamStringSublabelName, &props) !=
                kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetInt(props, kOfxParamPropSecret, 0, 1);
            gPropSuite->propSetInt(props, kOfxParamPropEnabled, 0, 0);
            gPropSuite->propSetInt(props, kOfxParamPropPersistant, 0, 0);
            gPropSuite->propSetInt(props, kOfxParamPropEvaluateOnChange, 0, 0);
        }
        if ( !isReader && (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, kParamExistingInstance, &props) !=
                           kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        if (!isReader) {
            if (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 0, kParamSetByPlugin);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        // OpenFX allows setting parameters in this action ("Setting Parameters" in the Parameters chapter)
        OfxParamSetHandle paramSet;
        OfxParamHandle param;
        int value = 0;
        if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
             (gParamSuite->paramGetHandle(paramSet, kParamUpdated, &param, 0) != kOfxStatOK) ||
             (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        if ( (value == 1) && (gParamSuite->paramSetValue(param, 2) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        if ( (setIntParam(effect, kParamSetByPlugin, 1) != kOfxStatOK) || (appendAddedOption(effect) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        // (GenericWriterPlugin::restoreStateFromParams())
        if ( !isReader && (setIntParam(effect, kParamExistingInstance, 1) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return hideParam(effect);
    }
    if ( (std::strcmp(action, kOfxActionBeginInstanceChanged) == 0) || (std::strcmp(action, kOfxActionEndInstanceChanged) == 0) ) {
        if ( isUserEdit(inArgs) ) {
            return recordUserEdit(effect, std::strcmp(action, kOfxActionBeginInstanceChanged) == 0 ? "[" : "]");
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        if ( !inArgs || (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ) {
            return kOfxStatReplyDefault;
        }
        if ( hasChangeReason(inArgs, kOfxChangePluginEdited) && isClipChange(inArgs) ) {
            return recordUserEdit(effect, std::string(name) + ";", kParamPluginEdits);
        }
        if ( !isReader && isUserEdit(inArgs) && isClipChange(inArgs) && natronTestGetCounter("VersionWriter.setOnClipChange") ) {
            // a clip preferences parameter set under the lock (see the comment at the top)
            ++tLockHeld;
            const OfxStatus stat = setIntParam(effect, kParamSetByPlugin, 2);
            --tLockHeld;
            if (stat != kOfxStatOK) {
                return kOfxStatFailed;
            }
        }
        // the sublabel, which the host sets when the file changes, only gets a mark (recordUserEdit())
        if ( isUserEdit(inArgs) && (std::strcmp(name, kNatronOfxParamStringSublabelName) == 0) ) {
            return recordUserEdit(effect, kSublabelMark);
        }
        if ( isUserEdit(inArgs) && (std::strcmp(name, kParamUserEdits) != 0) ) {
            std::string text(name);
            OfxParamSetHandle paramSet;
            OfxParamHandle param;
            OfxPropertySetHandle props;
            const char* type = 0;
            int value = 0;
            if ( (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) &&
                 (gParamSuite->paramGetHandle(paramSet, name, &param, &props) == kOfxStatOK) &&
                 (gPropSuite->propGetString(props, kOfxParamPropType, 0, &type) == kOfxStatOK) && type &&
                 (std::strcmp(type, kOfxParamTypeInteger) == 0) && (gParamSuite->paramGetValue(param, &value) == kOfxStatOK) ) {
                text += "=" + std::to_string(value);
            }
            if (recordUserEdit(effect, text + ";") != kOfxStatOK) {
                return kOfxStatFailed;
            }
            if ( (std::strcmp(name, kParamSource) == 0) && (setIntParam(effect, kParamDependent, value) != kOfxStatOK) ) {
                return kOfxStatFailed;
            }
        }
        if (std::strcmp(name, kOfxImageEffectFileParamName) == 0) {
            if ( (setIntParam(effect, kParamSetByPlugin, 0) != kOfxStatOK) || (appendAddedOption(effect) != kOfxStatOK) ) {
                return kOfxStatFailed;
            }

            return hideParam(effect);
        }
        if (std::strcmp(name, kParamAddedOption) == 0) {
            return appendAddedOption(effect);
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        if ( !isReader && natronTestGetCounter("VersionWriter.wait") ) {
            // reads a parameter late, see the comment at the top
            natronTestSetCounter("VersionWriter.started", 1);
            for (int i = 0; i < 500 && !natronTestGetCounter("VersionWriter.go"); ++i) {
                std::this_thread::sleep_for( std::chrono::milliseconds(10) );
            }
            std::this_thread::sleep_for( std::chrono::milliseconds(500) );
            OfxParamSetHandle paramSet = 0;
            OfxParamHandle param = 0;
            int value = 0;
            if ( (gEffectSuite->getParamSet(effect, &paramSet) == kOfxStatOK) &&
                 (gParamSuite->paramGetHandle(paramSet, kParamDependent, &param, 0) == kOfxStatOK) &&
                 (gParamSuite->paramGetValue(param, &value) == kOfxStatOK) ) {
                natronTestIncrementCounter("VersionWriter.read");
            } else {
                natronTestIncrementCounter("VersionWriter.readFailed");
            }
        }
        double time = 0.;
        if ( !isReader && (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) == kOfxStatOK) ) {
            natronTestIncrementCounter( "VersionWriter.frame" + std::to_string( static_cast<int>(time) ) );
        }

        if ( !isReader && natronTestGetCounter("VersionWriter.fail") ) {
            return kOfxStatFailed;
        }

        // nothing is read or written, but the host reads the output image (#2571)
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }
    if ( !isReader && (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) ) {
        natronTestIncrementCounter("VersionWriter.clipPreferences");
        if (tLockHeld) {
            natronTestIncrementCounter("VersionWriter.clipPreferencesUnderLock");
        }

        return kOfxStatReplyDefault;
    }
    if ( !isReader && (std::strcmp(action, kOfxActionDestroyInstance) == 0) ) {
        natronTestIncrementCounter("VersionWriter.destroyed");

        return kOfxStatReplyDefault;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
readerMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle /*outArgs*/)
{
    return versionPluginMain(true, action, (OfxImageEffectHandle)handle, inArgs);
}

OfxStatus
writerMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle /*outArgs*/)
{
    return versionPluginMain(false, action, (OfxImageEffectHandle)handle, inArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

// the IDs of PLUGINID_OFX_READCDR and PLUGINID_OFX_WRITEPFM (Engine/EffectInstance.h)
OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "fr.inria.openfx.ReadCDR", 90, 0, setHost, readerMain },
    { kOfxImageEffectPluginApi, 1, "fr.inria.openfx.ReadCDR", 91, 0, setHost, readerMain },
    { kOfxImageEffectPluginApi, 1, "fr.inria.openfx.WritePFM", 90, 0, setHost, writerMain },
    { kOfxImageEffectPluginApi, 1, "fr.inria.openfx.WritePFM", 91, 0, setHost, writerMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]),
    NatronTestPluginRegistrar(&gPlugins[2]), NatronTestPluginRegistrar(&gPlugins[3]),
};
} // anonymous namespace
