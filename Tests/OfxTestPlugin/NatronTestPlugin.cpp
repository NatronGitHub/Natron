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

// A minimal OFX plug-in bundle for the unit tests (Tests/OfxTestPlugin.h), written against the OFX C
// API only, so that the tests can check how Natron, as an OFX host, calls the plug-in's actions. It is
// built in the build tree and never installed. Each plug-in records what happened in named counters,
// which the tests read with NatronTestPluginGetCounter().
//
// - net.natron.test.ParamInteract: two Double parameters with a parameter interact. Counts whether the
//   interacts are destroyed before or after their effect instance ("An interact instance must always be
//   associated with an effect instance, so it gets created after the effect and destroyed before the
//   effect", ofxInteracts.rst). The interact sizes (kOfxParamPropInteractSizeAspect, MinimumSize and
//   PreferedSize) are 2.5, 20.5x15.25 and 200x50 on the parameter descriptor of "value", and 3, 30.5x25.75 and
//   300x60 on the interact descriptor, where "legacy" gets them (Tests/OfxParamInteract_Test.cpp). The interact wants
//   the picked colour (kNatronOfxInteractColourPicking): the red that its last draw action got, times 10000, is in
//   ParamInteract.pickedRed (-10000: no colour; Tests/gui/test_viewer_pick_curve_color.py).
// - net.natron.test.SingleInstance: sets kOfxImageEffectPluginPropSingleInstance, and counts its live
//   instances. Its kOfxImageEffectActionGetRegionOfDefinition blocks while the counter
//   SingleInstance.blockRoD is set.
// - net.natron.test.SyncPrivateData: keeps the number of changes of its "value" parameter in private
//   data, and only writes it to its "changeCount" parameter in kOfxActionSyncPrivateData.
// - net.natron.test.Params: parameters of every type, to test the parameter suite and the parameter
//   actions (its render fills its output with 0):
//   - pairs of parameters "<type>From" and "<type>To" of each type, for paramCopy;
//   - the custom parameters have an interpolation callback (kOfxParamPropCustomInterpCallbackV1), which
//     checks that its first argument is the parameter set of an instance;
//   - it checks that each kOfxActionInstanceChanged is bracketed by kOfxActionBeginInstanceChanged and
//     kOfxActionEndInstanceChanged with the same reason, and counts the errors ("Params.error.*"), among which
//     these actions on another thread than the one that ran kOfxActionCreateInstance, which are main-thread
//     actions ("Params.error.offMainThread");
//   - it counts its kOfxActionInstanceChanged actions per parameter ("Params.instanceChanged.<name>") and per
//     parameter and reason ("Params.instanceChanged.<name>.<kOfxPropChangeReason>");
//   - writing "chainSource" makes the plug-in write "chainTarget" in kOfxActionInstanceChanged;
//   - a user edit of "blockSource" (kOfxChangeUserEdited, which includes its undos and redos) makes the plug-in
//     write twice its value at the time of the change to "blockTarget", in an edit block
//     (Tests/gui/test_undo_plugin_edit_block.py);
//   - "preset" (kOfxParamPropCanUndo=0) is the "preset" example of the parameter suite documentation:
//     choosing a preset sets "presetA", "presetB" and "presetC" in a paramEditBegin/paramEditEnd block,
//     and sets "preset" back to 0;
//   - "uiOnly" has kOfxParamPropEvaluateOnChange=0, "noUndo" has kOfxParamPropCanUndo=0;
//   - "doubleStatic", "double2DStatic" and "stringStatic" have kOfxParamPropAnimates=0 (Tests/KnobNonAnimatingKeys_Test.cpp);
//   - "double2DRanged" sets a range (kOfxParamPropMin/Max 0 to 1) but no display range, which the range resets
//     (Tests/OfxParamRange_Test.cpp);
//   - "double2DNoDigits" and "double3DNoDigits" have kOfxParamPropIncrement and kOfxParamPropDigits 0, which are not
//     valid (Tests/OfxParamRange_Test.cpp);
//   - "intRect", "intRect2", "doubleRect" and "doubleRect2" are Natron rectangles (kNatronOfxParamPropTypeRectangle):
//     each one's "_position" and "_size" parameters are one 4-dimensional knob;
//   - "matrix_row1", "matrix_row2" and "matrix_row3" are the rows of a Natron 3x3 matrix
//     (kNatronOfxParamPropDoubleTypeMatrix3x3), one 9-dimensional knob "matrix" (Tests/OfxParamRange_Test.cpp).
// - net.natron.test.Generator: a generator that fills its output with 0.5, with the pixel aspect ratio of
//   its "par" parameter (it supports multiple clip PARs, so that it may set its output PAR, and "par" is a
//   clip preferences slave parameter). If its "fps" parameter (also a slave parameter) is not 0, it sets
//   the output frame rate to it in getClipPreferences (kOfxImageEffectPropSetableFrameRate); while the counter
//   "Generator.invalidFps" is 1, 2 or 3, it sets 0, +infinity or NaN instead (Tests/OfxClipPreferences_Test.cpp
//   InvalidFrameRateIgnored, #1913), which the parameter can't give. If its "fail"
//   parameter is true, kOfxImageEffectActionGetRegionOfDefinition and kOfxImageEffectActionRender return
//   kOfxStatFailed, as a Read node whose file is missing does with "On missing frame: Error" (#1602).
//   If its "failRender" parameter is true, only kOfxImageEffectActionRender does.
//   If its "warn" parameter is true, its render sets a persistent warning. Its "message" parameter, which
//   doesn't evaluate (kOfxParamPropEvaluateOnChange 0), sets a persistent error in kOfxActionInstanceChanged when it
//   becomes true, and clears the message when it becomes false (Tests/gui/test_render_error_kept.py).
//   It counts its renders ("Generator.render") and the pixels of their render windows ("Generator.renderedPixels"),
//   and the renders whose kOfxImageEffectPropInteractiveRenderStatus is 1 ("Generator.interactiveRender") or absent
//   ("Generator.interactiveRenderMissing").
//   It counts its kOfxImageEffectActionGetRegionOfDefinition actions ("Generator.regionOfDefinition"), and that
//   action also fails while the counter "Generator.failRoD" is set: a file that goes missing and comes back,
//   without a parameter change (so the hashes stay the same). If its "fielded" parameter (a slave parameter)
//   is true, it sets the output fielding to kOfxImageFieldUpper (kOfxImageEffectPropSetableFielding); if its
//   "fieldBoth" parameter (another slave parameter) is true, it sets kOfxImageFieldBoth, which is not a valid
//   kOfxImageClipPropFieldOrder (openfx-misc's NoOp offers it). In
//   getClipPreferences, it records the default kOfxImageEffectFrameVarying of the outArgs, before it sets
//   anything, in the counter "Generator.frameVaryingDefault" (1 for true, 0 for false).
// - net.natron.test.MultiPAR: two inputs, Source and B, and kOfxImageEffectPropSupportsMultipleClipPARs.
//   It records the pixel aspect ratio of each input clip and image, times 1000, in render.
// - net.natron.test.ClipGetImage: asks for a small region of Source in getRegionsOfInterest; in render,
//   fetches that small region, then a larger one, and counts the images that don't cover the requested
//   region (clipped to the RoD) and the calls that returned the same handle twice. It then fetches the output
//   image twice, and counts the calls that returned the same handle ("ClipGetImage.outputSameHandle") or
//   handles to other pixels ("ClipGetImage.outputOtherPixels"). It counts the source images whose kOfxImagePropField
//   is not the kOfxImageEffectPropFieldToRender of the render ("ClipGetImage.wrongField").
//   A render calls the function
//   of NatronTestPluginSetClipGetImageRenderHook(), once, after it has fetched its images
//   (Tests/RenderTLSLifetime_Test.cpp).
// - net.natron.test.Sequential and net.natron.test.SequentialStatus: kOfxImageEffectInstancePropSequentialRender
//   is 1 and 0 on their descriptors. They count the renders with kOfxImageEffectPropSequentialRenderStatus 1
//   or 0, the renders with status 1 that are not in frame order (neither the frame of the previous render
//   with status 1 of the instance nor the next one), and the renders running at the same time. Writing the
//   "instanceSequential" parameter sets kOfxImageEffectInstancePropSequentialRender on the instance.
// - net.natron.test.TimeBlur: a temporal filter that fetches the frames t-1, t and t+1 of Source in render (and
//   asks for them in getFramesNeeded), and counts its renders.
// - net.natron.test.GPURenderFailed: supports OpenGL render, returns kOfxStatGPURenderFailed from the
//   OpenGL render, and renders on the CPU otherwise. net.natron.test.GPUOnlyRenderFailed does the same,
//   but sets kOfxImageEffectPropCPURenderSupported to "false". While the counter "<id>.statFailed" is set, the OpenGL
//   render of these plug-ins and of the next ones returns kOfxStatFailed; if it is 2, only once the host aborts the render
//   (10 s at most), counted in "<id>.abortSeen".
// - net.natron.test.GLErrMemory and net.natron.test.GLOnlyErrMemory (#1945): the same, but return
//   kOfxStatErrMemory from the OpenGL render.
// - net.natron.test.GLTextureFailed and net.natron.test.GLOnlyTextureFailed (#1945): the same, with a region
//   of definition of (0, 0, 8, 8), but they ask for the region (0, 0, kWideWidth, 1) of Source, more than
//   any GL_MAX_TEXTURE_SIZE, so that an input that large can't be loaded into a texture; their OpenGL render
//   loads the Source texture, ignores a failure, writes nothing and returns kOfxStatOK (a black frame).
//   net.natron.test.GLTextureFailedInRender asks for an empty region of Source and loads that large region in
//   the OpenGL render (with the bounds argument of clipLoadTexture), which Natron renders then. They count the
//   clipLoadTexture calls that returned kOfxStatOK, kOfxStatErrMemory and kOfxStatFailed ("<id>.textureOK",
//   "<id>.textureErrMemory", "<id>.textureFailed").
//   The CPU renders of these plug-ins fill the output with 1.
// - net.natron.test.Generator: its "wide" parameter sets its region of definition to (0, 0, kWideWidth, 1).
//   Its "opaque" parameter (a clip preferences slave parameter) makes its output opaque: alpha 1, and
//   kOfxImageOpaque in getClipPreferences.
// - net.natron.test.Question: the "ask", "askFromThread" and "askHost" push buttons post a kOfxMessageQuestion
//   from kOfxActionInstanceChanged, on the calling thread, on a thread of the plug-in, or on the host (a NULL
//   handle), and count the replies.
//
// The binary counts the calls of OfxGetNumberOfPlugins and OfxGetPlugin ("Binary.getNumberOfPlugins",
// "Binary.getPlugin"). It exports OfxSetHost (OFX 1.5), and counts its calls ("Binary.setHost"), whether it came
// before OfxGetNumberOfPlugins ("Binary.setHostBeforeGetNumberOfPlugins") and the kOfxPropAPIVersion
// of the host it gets ("Binary.setHostAPIVersion0", "Binary.setHostAPIVersion1"); with the environment variable
// NATRON_TEST_PLUGIN_DECLINE_HOST set, it declines the host (Tests/OfxCacheDecline.cmake). ParamInteract
// calls clipGetHandle() in kOfxImageEffectActionDescribeInContext, where it is not valid, and records
// the status and whether the clip was set to NULL ("ParamInteract.describeClipGetHandle*").
//
// The plug-ins above count kOfxActionDialog ("<id>.dialog"), and those sent to a destroyed instance
// ("<id>.dialogDead").
//
// The plug-ins above count kOfxActionLoad and kOfxActionUnload ("<id>.load", "<id>.unload"). If the
// environment variable NATRON_TEST_PLUGIN_ACTION_LOG is set, they also append the lines "load <id>" and
// "unload <id> live=<live instances>" to the file it names, for the tests that check what a Natron
// process did before it exited (Tests/gui/run_renderer_exit_unload_test.py, #1557).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxDialog.h> // after ofxImageEffect.h, which declares OfxImageEffectHandle
#include <ofxGPURender.h>
#include <ofxInteract.h>
#include <ofxMessage.h>
#include <ofxNatron.h> // kNatronOfxParamPropTypeRectangle
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

#define kPluginGrouping "Other/Test"
#define kParamInteractPluginIdentifier "net.natron.test.ParamInteract"
#define kSingleInstancePluginIdentifier "net.natron.test.SingleInstance"
#define kSyncPrivateDataPluginIdentifier "net.natron.test.SyncPrivateData"
#define kParamsPluginIdentifier "net.natron.test.Params"
#define kGeneratorPluginIdentifier "net.natron.test.Generator"
#define kMultiPARPluginIdentifier "net.natron.test.MultiPAR"
#define kClipGetImagePluginIdentifier "net.natron.test.ClipGetImage"
#define kSequentialPluginIdentifier "net.natron.test.Sequential"
#define kSequentialStatusPluginIdentifier "net.natron.test.SequentialStatus"
#define kTimeBlurPluginIdentifier "net.natron.test.TimeBlur"
#define kGPURenderFailedPluginIdentifier "net.natron.test.GPURenderFailed"
#define kGPUOnlyRenderFailedPluginIdentifier "net.natron.test.GPUOnlyRenderFailed"
#define kGLErrMemoryPluginIdentifier "net.natron.test.GLErrMemory"
#define kGLOnlyErrMemoryPluginIdentifier "net.natron.test.GLOnlyErrMemory"
#define kGLTextureFailedPluginIdentifier "net.natron.test.GLTextureFailed"
#define kGLOnlyTextureFailedPluginIdentifier "net.natron.test.GLOnlyTextureFailed"
#define kGLTextureFailedInRenderPluginIdentifier "net.natron.test.GLTextureFailedInRender"
#define kQuestionPluginIdentifier "net.natron.test.Question"

namespace {
// wider than the GL_MAX_TEXTURE_SIZE of any OpenGL implementation (at most 32768 today)
const int kWideWidth = 1 << 17;

OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxInteractSuiteV1* gInteractSuite = 0;
const OfxMessageSuiteV2* gMessageSuite = 0;

// everything below is protected by gMutex: the host may call the actions from several threads
std::mutex gMutex;
std::map<std::string, int> gCounters;
// the function of NatronTestPluginSetClipGetImageRenderHook()
std::atomic<void (*)()> gClipGetImageRenderHook{nullptr};
std::set<OfxImageEffectHandle> gLiveEffects;
std::map<OfxInteractHandle, OfxImageEffectHandle> gInteractEffects;
// net.natron.test.Params: the parameter sets of the live instances, and the reasons of the
// kOfxActionBeginInstanceChanged actions that have not been ended yet, by instance
std::set<OfxParamSetHandle> gParamsParamSets;
std::map<OfxImageEffectHandle, std::vector<std::string> > gParamsBrackets;
// net.natron.test.Params: the main thread of each live instance, the one that ran its kOfxActionCreateInstance (not
// one of the actions that "can be called on a render thread", ofxThreadSafety.rst)
std::map<OfxImageEffectHandle, std::thread::id> gParamsMainThreads;

// count an instance-changed action (or its bracket) of effect that runs on another thread than its main one;
// gMutex is locked
void
checkParamsMainThread(OfxImageEffectHandle effect)
{
    std::map<OfxImageEffectHandle, std::thread::id>::const_iterator found = gParamsMainThreads.find(effect);
    if ( ( found != gParamsMainThreads.end() ) && ( found->second != std::this_thread::get_id() ) ) {
        ++gCounters["Params.error.offMainThread"];
    }
}

void
incrementCounter(const std::string& name,
                 int delta = 1)
{
    std::lock_guard<std::mutex> l(gMutex);
    // saturated, never overflowed: "Generator.renderedPixels" grows by the pixels of each render
    int& counter = gCounters[name];
    const long long sum = static_cast<long long>(counter) + delta;
    counter = static_cast<int>( std::min<long long>( std::max<long long>(sum, INT_MIN), INT_MAX ) );
}

OfxStatus
onLoad()
{
    if (!gHost) {
        return kOfxStatErrMissingHostFeature;
    }
    gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
    gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
    gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
    gInteractSuite = (const OfxInteractSuiteV1*)gHost->fetchSuite(gHost->host, kOfxInteractSuite, 1);
    gMessageSuite = (const OfxMessageSuiteV2*)gHost->fetchSuite(gHost->host, kOfxMessageSuite, 2);
    if (!gPropSuite || !gEffectSuite || !gParamSuite || !gInteractSuite || !gMessageSuite) {
        return kOfxStatErrMissingHostFeature;
    }

    return kOfxStatOK;
}

OfxStatus
describe(OfxImageEffectHandle effect,
         const char* label,
         const char* threadSafety,
         bool singleInstance,
         const char* context = kOfxImageEffectContextFilter)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxPropLabel, 0, label);
    gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, kPluginGrouping);
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, context);
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
    gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, threadSafety);
    gPropSuite->propSetInt(props, kOfxImageEffectPluginPropSingleInstance, 0, singleInstance ? 1 : 0);

    return kOfxStatOK;
}

OfxStatus
defineClips(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
    stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    return kOfxStatOK;
}

OfxParamSetHandle
getParamSet(OfxImageEffectHandle effect)
{
    OfxParamSetHandle paramSet = 0;

    if (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) {
        return 0;
    }

    return paramSet;
}

void
onCreateInstance(OfxImageEffectHandle effect,
                 const std::string& id)
{
    std::lock_guard<std::mutex> l(gMutex);
    gLiveEffects.insert(effect);
    int& live = gCounters[id + ".live"];
    ++live;
    int& maxLive = gCounters[id + ".maxLive"];
    if (live > maxLive) {
        maxLive = live;
    }
    ++gCounters[id + ".created"];
}

void
onDestroyInstance(OfxImageEffectHandle effect,
                  const std::string& id)
{
    std::lock_guard<std::mutex> l(gMutex);
    gLiveEffects.erase(effect);
    --gCounters[id + ".live"];
    ++gCounters[id + ".destroyed"];
}

// kOfxActionLoad and kOfxActionUnload of the plug-in id: see the comment at the top
void
logLoadAction(const char* action,
              const std::string& id)
{
    std::lock_guard<std::mutex> l(gMutex);
    const bool load = std::strcmp(action, kOfxActionLoad) == 0;
    ++gCounters[id + (load ? ".load" : ".unload")];
    const char* logPath = std::getenv("NATRON_TEST_PLUGIN_ACTION_LOG");
    if ( !logPath || !*logPath ) {
        return;
    }
    if ( std::FILE* f = std::fopen(logPath, "a") ) {
        if (load) {
            std::fprintf(f, "load %s\n", id.c_str());
        } else {
            std::fprintf(f, "unload %s live=%d\n", id.c_str(), gCounters[id + ".live"]);
        }
        std::fclose(f);
    }
}

// Main entry of the actions common to all the plug-ins, kOfxStatReplyDefault for the others.
OfxStatus
commonAction(const char* action,
             OfxImageEffectHandle effect,
             OfxPropertySetHandle inArgs,
             const std::string& id)
{
    if (std::strcmp(action, kOfxActionLoad) == 0) {
        const OfxStatus stat = onLoad();
        if (stat == kOfxStatOK) {
            logLoadAction(action, id);
        }

        return stat;
    }
    if (std::strcmp(action, kOfxActionUnload) == 0) {
        logLoadAction(action, id);

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        onCreateInstance(effect, id);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        onDestroyInstance(effect, id);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        // the tests don't look at the images, but the host does (natronTestFillOutput())
        incrementCounter(id + ".render");

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetTimeDomain) == 0) {
        // the default time domain: counted, to check that the host caches it
        incrementCounter(id + ".getTimeDomain");

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxActionDialog) == 0) {
        std::lock_guard<std::mutex> l(gMutex);
        ++gCounters[id + ".dialog"];
        if ( !gLiveEffects.count(effect) ) {
            ++gCounters[id + ".dialogDead"];
        }

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.ParamInteract

OfxStatus
paramInteractMain(const char* action,
                  const void* handle,
                  OfxPropertySetHandle inArgs,
                  OfxPropertySetHandle /*outArgs*/)
{
    OfxInteractHandle interact = (OfxInteractHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        // the size properties where plug-ins written for older hosts set them: on the interact descriptor
        OfxPropertySetHandle props;
        if (gInteractSuite->interactGetPropertySet(interact, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        const double minimumSize[2] = { 30.5, 25.75 };
        const int preferredSize[2] = { 300, 60 };
        gPropSuite->propSetDouble(props, kOfxParamPropInteractSizeAspect, 0, 3.);
        gPropSuite->propSetDoubleN(props, kOfxParamPropInteractMinimumSize, 2, minimumSize);
        gPropSuite->propSetIntN(props, kOfxParamPropInteractPreferedSize, 2, preferredSize);
        gPropSuite->propSetInt(props, kNatronOfxInteractColourPicking, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxInteractActionDraw) == 0) {
        double red = 0.;
        if (gPropSuite->propGetDouble(inArgs, kNatronOfxPropPickerColour, 0, &red) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        std::lock_guard<std::mutex> l(gMutex);
        gCounters["ParamInteract.pickedRed"] = (int)std::lround(red * 10000.);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        OfxPropertySetHandle props;
        if (gInteractSuite->interactGetPropertySet(interact, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        void* effect = 0;
        gPropSuite->propGetPointer(props, kOfxPropEffectInstance, 0, &effect);
        gPropSuite->propSetInt(props, kNatronOfxInteractColourPicking, 0, 1); // on the instance too (ofxNatron.h)
        std::lock_guard<std::mutex> l(gMutex);
        gInteractEffects[interact] = (OfxImageEffectHandle)effect;
        ++gCounters[gLiveEffects.count( (OfxImageEffectHandle)effect ) ? "ParamInteract.interactCreatedAfterEffect" :
                    "ParamInteract.interactCreatedBeforeEffect"];

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        // Don't touch kOfxPropEffectInstance here: if the effect is gone, it points to freed memory.
        std::lock_guard<std::mutex> l(gMutex);
        std::map<OfxInteractHandle, OfxImageEffectHandle>::iterator found = gInteractEffects.find(interact);
        if ( found == gInteractEffects.end() ) {
            return kOfxStatFailed;
        }
        ++gCounters[gLiveEffects.count(found->second) ? "ParamInteract.interactDestroyedBeforeEffect" :
                    "ParamInteract.interactDestroyedAfterEffect"];
        gInteractEffects.erase(found);

        return kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
paramInteractPluginMain(const char* action,
                        const void* handle,
                        OfxPropertySetHandle inArgs,
                        OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, "ParamInteractTest", kOfxImageEffectRenderFullySafe, false);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClips(effect);
        if (stat != kOfxStatOK) {
            return stat;
        }
        {
            // "Not a valid call in any of the describe actions": the host must return
            // kOfxStatErrBadHandle and set the clip to NULL (#1366)
            OfxImageClipHandle clip = (OfxImageClipHandle)&stat; // not NULL
            OfxStatus clipStat = gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &clip, 0);
            incrementCounter(clipStat == kOfxStatErrBadHandle ? "ParamInteract.describeClipGetHandleBadHandle" :
                             "ParamInteract.describeClipGetHandleOtherStatus");
            incrementCounter(clip == 0 ? "ParamInteract.describeClipGetHandleNull" :
                             "ParamInteract.describeClipGetHandleNotNull");
        }
        OfxParamSetHandle paramSet = getParamSet(effect);
        OfxPropertySetHandle props;
        if ( !paramSet || (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "value", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&paramInteractMain);
        // the size properties where ofxParam.h puts them: on the parameter descriptor
        const double minimumSize[2] = { 20.5, 15.25 };
        const int preferredSize[2] = { 200, 50 };
        gPropSuite->propSetDouble(props, kOfxParamPropInteractSizeAspect, 0, 2.5);
        gPropSuite->propSetDoubleN(props, kOfxParamPropInteractMinimumSize, 2, minimumSize);
        gPropSuite->propSetIntN(props, kOfxParamPropInteractPreferedSize, 2, preferredSize);
        // "legacy": the same interact, with the size properties on the interact descriptor only
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "legacy", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetPointer(props, kOfxParamPropInteractV1, 0, (void*)&paramInteractMain);

        return kOfxStatOK;
    }

    return commonAction(action, effect, inArgs, "ParamInteract");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.SingleInstance

OfxStatus
singleInstancePluginMain(const char* action,
                         const void* handle,
                         OfxPropertySetHandle inArgs,
                         OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        // InstanceSafe: the host would otherwise make extra instances to render in parallel
        return describe(effect, "SingleInstanceTest", kOfxImageEffectRenderInstanceSafe, true);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return defineClips(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        // While the counter SingleInstance.blockRoD is set, the action blocks (SingleInstance.inRoD
        // counts the threads in it): a test holds another thread inside the plug-in.
        bool block;
        {
            std::lock_guard<std::mutex> l(gMutex);
            block = gCounters["SingleInstance.blockRoD"] != 0;
            if (block) {
                ++gCounters["SingleInstance.inRoD"];
            }
        }
        while (block) {
            std::this_thread::sleep_for( std::chrono::milliseconds(1) );
            std::lock_guard<std::mutex> l(gMutex);
            block = gCounters["SingleInstance.blockRoD"] != 0;
            if (!block) {
                --gCounters["SingleInstance.inRoD"];
            }
        }

        return kOfxStatReplyDefault;
    }

    return commonAction(action, effect, inArgs, "SingleInstance");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.SyncPrivateData

int*
getChangeCount(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    void* data = 0;

    if ( (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) ||
         (gPropSuite->propGetPointer(props, kOfxPropInstanceData, 0, &data) != kOfxStatOK) ) {
        return 0;
    }

    return (int*)data;
}

OfxStatus
syncPrivateDataPluginMain(const char* action,
                          const void* handle,
                          OfxPropertySetHandle inArgs,
                          OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, "SyncPrivateDataTest", kOfxImageEffectRenderFullySafe, false);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClips(effect);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxParamSetHandle paramSet = getParamSet(effect);
        OfxPropertySetHandle props;
        if ( !paramSet ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "value", &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "changeCount", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        // the private data starts from the saved value
        int saved = 0;
        OfxParamHandle param;
        OfxParamSetHandle paramSet = getParamSet(effect);
        if ( paramSet && (gParamSuite->paramGetHandle(paramSet, "changeCount", &param, 0) == kOfxStatOK) ) {
            gParamSuite->paramGetValue(param, &saved);
        }
        gPropSuite->propSetPointer(props, kOfxPropInstanceData, 0, new int(saved));
    } else if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        delete getChangeCount(effect);
    } else if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const char* name = 0;
        int* changeCount = getChangeCount(effect);
        if ( changeCount && inArgs && (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) == kOfxStatOK) &&
             name && (std::strcmp(name, "value") == 0) ) {
            ++*changeCount;
        }

        return kOfxStatOK;
    } else if (std::strcmp(action, kOfxActionSyncPrivateData) == 0) {
        incrementCounter("SyncPrivateData.sync");
        int* changeCount = getChangeCount(effect);
        OfxParamHandle param;
        OfxParamSetHandle paramSet = getParamSet(effect);
        if ( !changeCount || !paramSet || (gParamSuite->paramGetHandle(paramSet, "changeCount", &param, 0) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gParamSuite->paramSetValue(param, *changeCount);

        return kOfxStatOK;
    }

    return commonAction(action, effect, inArgs, "SyncPrivateData");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.Params

// the parameter types of the "<type>From"/"<type>To" pairs
struct ParamsType
{
    const char* prefix;
    const char* type;
};

const ParamsType gParamsTypes[] = {
    { "int", kOfxParamTypeInteger },
    { "double", kOfxParamTypeDouble },
    { "bool", kOfxParamTypeBoolean },
    { "choice", kOfxParamTypeChoice },
    { "rgb", kOfxParamTypeRGB },
    { "rgba", kOfxParamTypeRGBA },
    { "double2D", kOfxParamTypeDouble2D },
    { "int2D", kOfxParamTypeInteger2D },
    { "double3D", kOfxParamTypeDouble3D },
    { "int3D", kOfxParamTypeInteger3D },
    { "string", kOfxParamTypeString },
    { "custom", kOfxParamTypeCustom },
    { "parametric", kOfxParamTypeParametric },
};

// kOfxParamPropCustomInterpCallbackV1 of the custom parameters: "<lower>><upper>@<amount>", or an error
// if the first argument is not the parameter set of an instance ("the plugin instance that this
// parameter occurs in"), or kOfxStatFailed if the lower keyframe is "fail".
OfxStatus
paramsCustomInterp(OfxParamSetHandle instance,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    {
        std::lock_guard<std::mutex> l(gMutex);
        if ( !gParamsParamSets.count(instance) ) {
            ++gCounters["Params.interp.badHandle"];

            return kOfxStatErrBadHandle;
        }
    }
    const char* lower = 0;
    const char* upper = 0;
    double amount = 0.;
    if ( (gPropSuite->propGetString(inArgs, kOfxParamPropCustomValue, 0, &lower) != kOfxStatOK) ||
         (gPropSuite->propGetString(inArgs, kOfxParamPropCustomValue, 1, &upper) != kOfxStatOK) ||
         (gPropSuite->propGetDouble(inArgs, kOfxParamPropInterpolationAmount, 0, &amount) != kOfxStatOK) ) {
        incrementCounter("Params.interp.badArgs");

        return kOfxStatFailed;
    }
    if (std::strcmp(lower, "fail") == 0) {
        incrementCounter("Params.interp.failed");

        return kOfxStatFailed;
    }
    std::string result = std::string(lower) + '>' + upper + '@';
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", amount);
    result += buf;
    gPropSuite->propSetString(outArgs, kOfxParamPropCustomValue, 0, result.c_str());
    incrementCounter("Params.interp.ok");

    return kOfxStatOK;
}

OfxStatus
paramsDefine(OfxParamSetHandle paramSet,
             const char* type,
             const std::string& name,
             OfxPropertySetHandle* props)
{
    OfxStatus stat = gParamSuite->paramDefine(paramSet, type, name.c_str(), props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    if (std::strcmp(type, kOfxParamTypeChoice) == 0) {
        gPropSuite->propSetString(*props, kOfxParamPropChoiceOption, 0, "zero");
        gPropSuite->propSetString(*props, kOfxParamPropChoiceOption, 1, "one");
        gPropSuite->propSetString(*props, kOfxParamPropChoiceOption, 2, "two");
    } else if ( (std::strcmp(type, kOfxParamTypeString) == 0) || (std::strcmp(type, kOfxParamTypeCustom) == 0) ) {
        gPropSuite->propSetInt(*props, kOfxParamPropAnimates, 0, 1);
        if (std::strcmp(type, kOfxParamTypeCustom) == 0) {
            gPropSuite->propSetPointer(*props, kOfxParamPropCustomInterpCallbackV1, 0, (void*)&paramsCustomInterp);
        }
    } else if (std::strcmp(type, kOfxParamTypeParametric) == 0) {
        gPropSuite->propSetInt(*props, kOfxParamPropParametricDimension, 0, 1);
        gPropSuite->propSetDouble(*props, kOfxParamPropParametricRange, 0, 0.);
        gPropSuite->propSetDouble(*props, kOfxParamPropParametricRange, 1, 1.);
    }

    return kOfxStatOK;
}

OfxStatus
paramsDescribeInContext(OfxImageEffectHandle effect)
{
    OfxStatus stat = defineClips(effect);

    if (stat != kOfxStatOK) {
        return stat;
    }
    OfxParamSetHandle paramSet = getParamSet(effect);
    if (!paramSet) {
        return kOfxStatFailed;
    }
    OfxPropertySetHandle props;
    for (std::size_t i = 0; i < sizeof(gParamsTypes) / sizeof(gParamsTypes[0]); ++i) {
        if ( (paramsDefine(paramSet, gParamsTypes[i].type, std::string(gParamsTypes[i].prefix) + "From", &props) != kOfxStatOK) ||
             (paramsDefine(paramSet, gParamsTypes[i].type, std::string(gParamsTypes[i].prefix) + "To", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
    }
    if ( (paramsDefine(paramSet, kOfxParamTypeInteger, "chainSource", &props) != kOfxStatOK) ||
         (paramsDefine(paramSet, kOfxParamTypeInteger, "chainTarget", &props) != kOfxStatOK) ||
         (paramsDefine(paramSet, kOfxParamTypeDouble, "blockSource", &props) != kOfxStatOK) ||
         (paramsDefine(paramSet, kOfxParamTypeDouble, "blockTarget", &props) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    if (paramsDefine(paramSet, kOfxParamTypeChoice, "preset", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropCanUndo, 0, 0);
    if ( (paramsDefine(paramSet, kOfxParamTypeDouble, "presetA", &props) != kOfxStatOK) ||
         (paramsDefine(paramSet, kOfxParamTypeDouble, "presetB", &props) != kOfxStatOK) ||
         (paramsDefine(paramSet, kOfxParamTypeDouble, "presetC", &props) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    // a group (Tests/OfxSuiteStatus_Test.cpp: kOfxParamPropGroupOpen written on the instance)
    if (paramsDefine(paramSet, kOfxParamTypeGroup, "group", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    if (paramsDefine(paramSet, kOfxParamTypeBoolean, "uiOnly", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropEvaluateOnChange, 0, 0);
    if (paramsDefine(paramSet, kOfxParamTypeDouble, "noUndo", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropCanUndo, 0, 0);
    if (paramsDefine(paramSet, kOfxParamTypeDouble, "doubleStatic", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0);
    if (paramsDefine(paramSet, kOfxParamTypeDouble2D, "double2DStatic", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0);
    if (paramsDefine(paramSet, kOfxParamTypeString, "stringStatic", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0);
    // a range without a display range: setting the range resets the display range to it (ofxParam.h)
    if (paramsDefine(paramSet, kOfxParamTypeDouble2D, "double2DRanged", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    for (int i = 0; i < 2; ++i) {
        gPropSuite->propSetDouble(props, kOfxParamPropMin, i, 0.);
        gPropSuite->propSetDouble(props, kOfxParamPropMax, i, 1.);
    }
    // an increment and digits that aren't valid ("any greater than 0", ofxParam.h), which the knob ignores
    const char* const noDigits[][2] = { { kOfxParamTypeDouble2D, "double2DNoDigits" }, { kOfxParamTypeDouble3D, "double3DNoDigits" } };
    for (const auto& param : noDigits) {
        if (paramsDefine(paramSet, param[0], param[1], &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDouble(props, kOfxParamPropIncrement, 0, 0.);
        gPropSuite->propSetInt(props, kOfxParamPropDigits, 0, 0);
    }
    const char* const rectTypes[][2] = {
        { kOfxParamTypeInteger2D, "intRect" }, { kOfxParamTypeInteger2D, "intRect2" },
        { kOfxParamTypeDouble2D, "doubleRect" }, { kOfxParamTypeDouble2D, "doubleRect2" }
    };
    for (const auto& rect : rectTypes) {
        const char* const parts[] = { "_position", "_size" };
        for (int i = 0; i < 2; ++i) {
            if (paramsDefine(paramSet, rect[0], std::string(rect[1]) + parts[i], &props) != kOfxStatOK) {
                return kOfxStatFailed;
            }
            gPropSuite->propSetInt(props, kNatronOfxParamPropTypeRectangle, 0, i + 1);
        }
    }
    for (int i = 1; i <= 3; ++i) {
        if (paramsDefine(paramSet, kOfxParamTypeDouble3D, "matrix_row" + std::to_string(i), &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kNatronOfxParamPropDoubleTypeMatrix3x3, 0, i);
    }
    // spatial parameters with a default in normalised coordinates (Tests/OfxParamNormalisedDefault_Test.cpp)
    const struct
    {
        const char* name;
        const char* paramType;
        const char* doubleType;
        double def[2];
    }
    normalisedDefaults[] = {
        { "sizeXNormalisedDefault", kOfxParamTypeDouble, kOfxParamDoubleTypeX, { 0.25, 0. } },
        { "sizeYNormalisedDefault", kOfxParamTypeDouble, kOfxParamDoubleTypeY, { 0.4, 0. } },
        { "positionXNormalisedDefault", kOfxParamTypeDouble, kOfxParamDoubleTypeXAbsolute, { 0.5, 0. } },
        { "positionYNormalisedDefault", kOfxParamTypeDouble, kOfxParamDoubleTypeYAbsolute, { 0.5, 0. } },
        { "sizeXYNormalisedDefault", kOfxParamTypeDouble2D, kOfxParamDoubleTypeXY, { 0.25, 0.4 } },
    };
    for (const auto& param : normalisedDefaults) {
        if (paramsDefine(paramSet, param.paramType, param.name, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetString(props, kOfxParamPropDoubleType, 0, param.doubleType);
        gPropSuite->propSetString(props, kOfxParamPropDefaultCoordinateSystem, 0, kOfxParamCoordinatesNormalised);
        const int dims = (std::strcmp(param.paramType, kOfxParamTypeDouble2D) == 0) ? 2 : 1;
        for (int i = 0; i < dims; ++i) {
            gPropSuite->propSetDouble(props, kOfxParamPropDefault, i, param.def[i]);
        }
    }

    return kOfxStatOK;
}

// kOfxActionBeginInstanceChanged and kOfxActionEndInstanceChanged
void
paramsBracket(OfxImageEffectHandle effect,
              OfxPropertySetHandle inArgs,
              bool begin)
{
    const char* reason = 0;

    if ( !inArgs || (gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason) != kOfxStatOK) || !reason ) {
        incrementCounter("Params.error.noReason");

        return;
    }
    std::lock_guard<std::mutex> l(gMutex);
    checkParamsMainThread(effect);
    std::vector<std::string>& brackets = gParamsBrackets[effect];
    if (begin) {
        brackets.push_back(reason);
        ++gCounters["Params.begin"];
        ++gCounters[std::string("Params.begin.") + reason];
        ++gCounters["Params.openBrackets"];
        int& maxDepth = gCounters["Params.maxDepth"];
        if ( (int)brackets.size() > maxDepth ) {
            maxDepth = (int)brackets.size();
        }

        return;
    }
    ++gCounters["Params.end"];
    ++gCounters[std::string("Params.end.") + reason];
    if ( brackets.empty() ) {
        ++gCounters["Params.error.unmatchedEnd"];

        return;
    }
    if (brackets.back() != reason) {
        ++gCounters["Params.error.endReasonMismatch"];
    }
    brackets.pop_back();
    --gCounters["Params.openBrackets"];
}

OfxStatus
paramsSetInt(OfxParamSetHandle paramSet,
             const char* name,
             int value)
{
    OfxParamHandle param;
    OfxStatus stat = gParamSuite->paramGetHandle(paramSet, name, &param, 0);

    return stat == kOfxStatOK ? gParamSuite->paramSetValue(param, value) : stat;
}

OfxStatus
paramsSetDouble(OfxParamSetHandle paramSet,
                const char* name,
                double value)
{
    OfxParamHandle param;
    OfxStatus stat = gParamSuite->paramGetHandle(paramSet, name, &param, 0);

    return stat == kOfxStatOK ? gParamSuite->paramSetValue(param, value) : stat;
}

OfxStatus
paramsInstanceChanged(OfxImageEffectHandle effect,
                      OfxPropertySetHandle inArgs)
{
    const char* type = 0;
    const char* name = 0;
    const char* reason = 0;

    if ( !inArgs ||
         (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) != kOfxStatOK) ||
         (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) ||
         (gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason) != kOfxStatOK) ) {
        incrementCounter("Params.error.badInstanceChangedArgs");

        return kOfxStatFailed;
    }
    {
        std::lock_guard<std::mutex> l(gMutex);
        checkParamsMainThread(effect);
        ++gCounters["Params.instanceChanged"];
        ++gCounters[std::string("Params.instanceChanged.") + name];
        ++gCounters[std::string("Params.instanceChanged.") + name + "." + reason];
        const std::vector<std::string>& brackets = gParamsBrackets[effect];
        if ( brackets.empty() ) {
            ++gCounters["Params.error.instanceChangedOutsideBracket"];
        } else if (brackets.back() != reason) {
            ++gCounters["Params.error.instanceChangedReasonMismatch"];
        }
    }
    if (std::strcmp(type, kOfxTypeParameter) != 0) {
        return kOfxStatOK;
    }
    OfxParamSetHandle paramSet = getParamSet(effect);
    if (!paramSet) {
        return kOfxStatFailed;
    }
    if (std::strcmp(name, "chainSource") == 0) {
        OfxParamHandle param;
        int value = 0;
        if ( (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
             (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return paramsSetInt(paramSet, "chainTarget", value + 1);
    }
    if ( (std::strcmp(name, "blockSource") == 0) && (std::strcmp(reason, kOfxChangeUserEdited) == 0) ) {
        OfxParamHandle param;
        double time = 0.;
        double value = 0.;
        if ( (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
             (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
             (gParamSuite->paramGetValueAtTime(param, time, &value) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gParamSuite->paramEditBegin(paramSet, "blockTarget");
        const OfxStatus stat = paramsSetDouble(paramSet, "blockTarget", 2. * value);
        gParamSuite->paramEditEnd(paramSet);

        return stat;
    }
    if (std::strcmp(name, "preset") == 0) {
        OfxParamHandle param;
        int value = 0;
        if ( (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ||
             (gParamSuite->paramGetValue(param, &value) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        if (value == 0) {
            return kOfxStatOK;
        }
        // the "preset" example of the documentation of paramEditBegin: the first write of the block goes
        // to a parameter that is not undoable
        incrementCounter("Params.presetApplied");
        gParamSuite->paramEditBegin(paramSet, "Apply preset");
        paramsSetInt(paramSet, "preset", 0);
        paramsSetDouble(paramSet, "presetA", value * 1.);
        paramsSetDouble(paramSet, "presetB", value * 2.);
        paramsSetDouble(paramSet, "presetC", value * 3.);
        gParamSuite->paramEditEnd(paramSet);
    }

    return kOfxStatOK;
}

OfxStatus
paramsPluginMain(const char* action,
                 const void* handle,
                 OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, "ParamsTest", kOfxImageEffectRenderFullySafe, false);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return paramsDescribeInContext(effect);
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        OfxParamSetHandle paramSet = getParamSet(effect);
        std::lock_guard<std::mutex> l(gMutex);
        gParamsParamSets.insert(paramSet);
        gParamsMainThreads[effect] = std::this_thread::get_id();
    } else if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        OfxParamSetHandle paramSet = getParamSet(effect);
        std::lock_guard<std::mutex> l(gMutex);
        gParamsParamSets.erase(paramSet);
        if ( !gParamsBrackets[effect].empty() ) {
            gCounters["Params.error.destroyedInBracket"] += (int)gParamsBrackets[effect].size();
            gCounters["Params.openBrackets"] -= (int)gParamsBrackets[effect].size();
        }
        gParamsBrackets.erase(effect);
        gParamsMainThreads.erase(effect);
    } else if (std::strcmp(action, kOfxActionBeginInstanceChanged) == 0) {
        paramsBracket(effect, inArgs, true);

        return kOfxStatOK;
    } else if (std::strcmp(action, kOfxActionEndInstanceChanged) == 0) {
        paramsBracket(effect, inArgs, false);

        return kOfxStatOK;
    } else if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        return paramsInstanceChanged(effect, inArgs);
    } else if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        // the Viewer downscale tests downscale its output: write it
        incrementCounter("Params.render");

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 0.f);
    }

    return commonAction(action, effect, inArgs, "Params");
}

////////////////////////////////////////////////////////////////////////////////
// Helpers for the plug-ins that render

void
setCounter(const std::string& name,
           int value)
{
    std::lock_guard<std::mutex> l(gMutex);
    gCounters[name] = value;
}

OfxImageClipHandle
getClip(OfxImageEffectHandle effect,
        const char* name)
{
    OfxImageClipHandle clip = 0;

    if (gEffectSuite->clipGetHandle(effect, name, &clip, 0) != kOfxStatOK) {
        return 0;
    }

    return clip;
}

OfxParamHandle
getParam(OfxImageEffectHandle effect,
         const char* name)
{
    OfxParamHandle param = 0;
    OfxParamSetHandle paramSet = getParamSet(effect);

    if ( !paramSet || (gParamSuite->paramGetHandle(paramSet, name, &param, 0) != kOfxStatOK) ) {
        return 0;
    }

    return param;
}

// The name of the parameter that changed, in kOfxActionInstanceChanged, or an empty string.
std::string
changedParamName(OfxPropertySetHandle inArgs)
{
    const char* type = 0;
    const char* name = 0;

    if ( !inArgs || (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) != kOfxStatOK) ||
         !type || (std::strcmp(type, kOfxTypeParameter) != 0) ||
         (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ) {
        return std::string();
    }

    return name;
}

bool
contains(const OfxRectI& outer,
         const OfxRectI& inner)
{
    return outer.x1 <= inner.x1 && outer.y1 <= inner.y1 && inner.x2 <= outer.x2 && inner.y2 <= outer.y2;
}

// Fill the render window of the output image with value (red, green and blue) and alpha, in a CPU render.
OfxStatus
fillOutput(OfxImageEffectHandle effect,
           OfxPropertySetHandle inArgs,
           float value,
           float alpha)
{
    return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, value, alpha);
}

// The same, with alpha = value
OfxStatus
fillOutput(OfxImageEffectHandle effect,
           OfxPropertySetHandle inArgs,
           float value)
{
    return fillOutput(effect, inArgs, value, value);
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.Generator

OfxStatus
generatorPluginMain(const char* action,
                    const void* handle,
                    OfxPropertySetHandle inArgs,
                    OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxStatus stat = describe(effect, "GeneratorTest", kOfxImageEffectRenderFullySafe, false, kOfxImageEffectContextGenerator);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;
        gEffectSuite->getPropertySet(effect, &props);
        // so that it may set its output PAR in getClipPreferences
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultipleClipPARs, 0, 1);
        // and getClipPreferences is called again when "par" or "fps" changes
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 0, "par");
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 1, "fps");
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 2, "opaque");
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 3, "fielded");
        gPropSuite->propSetString(props, kOfxImageEffectPropClipPreferencesSlaveParam, 4, "fieldBoth");

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        OfxParamSetHandle paramSet = getParamSet(effect);
        if ( !paramSet || (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "par", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 1.);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeDouble, "fps", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, 0.);
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "fail", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "wide", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "opaque", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "fielded", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "fieldBoth", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "failRender", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "warn", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        if (gParamSuite->paramDefine(paramSet, kOfxParamTypeBoolean, "message", &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropEvaluateOnChange, 0, 0);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        bool failRoD;
        {
            std::lock_guard<std::mutex> l(gMutex);
            ++gCounters["Generator.regionOfDefinition"];
            failRoD = gCounters["Generator.failRoD"] != 0;
        }
        if (failRoD) {
            return kOfxStatFailed;
        }
    }
    if ( (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) ||
         (std::strcmp(action, kOfxImageEffectActionRender) == 0) ) {
        int fail = 0;
        OfxParamHandle param = getParam(effect, "fail");
        if (param) {
            gParamSuite->paramGetValue(param, &fail);
        }
        if (fail) {
            return kOfxStatFailed;
        }
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        int wide = 0;
        OfxParamHandle param = getParam(effect, "wide");
        if (param) {
            gParamSuite->paramGetValue(param, &wide);
        }
        if (wide) {
            const OfxRectD rod = { 0., 0., (double)kWideWidth, 1. };
            gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, &rod.x1);

            return kOfxStatOK;
        }
    }
    if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        int frameVarying = -1;
        gPropSuite->propGetInt(outArgs, kOfxImageEffectFrameVarying, 0, &frameVarying);
        setCounter("Generator.frameVaryingDefault", frameVarying);
        double par = 1.;
        OfxParamHandle param = getParam(effect, "par");
        if (param) {
            gParamSuite->paramGetValue(param, &par);
        }
        gPropSuite->propSetDouble(outArgs, "OfxImageClipPropPAR_" kOfxImageEffectOutputClipName, 0, par);
        int opaque = 0;
        param = getParam(effect, "opaque");
        if (param) {
            gParamSuite->paramGetValue(param, &opaque);
        }
        if (opaque) {
            gPropSuite->propSetString(outArgs, kOfxImageEffectPropPreMultiplication, 0, kOfxImageOpaque);
        }
        double fps = 0.;
        param = getParam(effect, "fps");
        if (param) {
            gParamSuite->paramGetValue(param, &fps);
        }
        switch ( natronTestGetCounter("Generator.invalidFps") ) {
        case 1:
            gPropSuite->propSetDouble(outArgs, kOfxImageEffectPropFrameRate, 0, 0.);
            break;
        case 2:
            gPropSuite->propSetDouble(outArgs, kOfxImageEffectPropFrameRate, 0, std::numeric_limits<double>::infinity() );
            break;
        case 3:
            gPropSuite->propSetDouble(outArgs, kOfxImageEffectPropFrameRate, 0, std::numeric_limits<double>::quiet_NaN() );
            break;
        default:
            if (fps != 0.) {
                gPropSuite->propSetDouble(outArgs, kOfxImageEffectPropFrameRate, 0, fps);
            }
            break;
        }
        int fielded = 0;
        param = getParam(effect, "fielded");
        if (param) {
            gParamSuite->paramGetValue(param, &fielded);
        }
        if (fielded) {
            gPropSuite->propSetString(outArgs, kOfxImageClipPropFieldOrder, 0, kOfxImageFieldUpper);
        }
        int fieldBoth = 0;
        param = getParam(effect, "fieldBoth");
        if (param) {
            gParamSuite->paramGetValue(param, &fieldBoth);
        }
        if (fieldBoth) {
            gPropSuite->propSetString(outArgs, kOfxImageClipPropFieldOrder, 0, kOfxImageFieldBoth);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        incrementCounter("Generator.render");
        // the area of the render windows, which a viewer makes smaller than the region of definition when it shows
        // a part of the image (unless its Full Frame mode is on)
        OfxRectI window = { 0, 0, 0, 0 };
        gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &window.x1);
        incrementCounter( "Generator.renderedPixels", (window.x2 - window.x1) * (window.y2 - window.y1) );
        // 1 if "the instance is being rendered because a user is modifying parameters in an interactive session"
        int interactiveRender = 0;
        if (gPropSuite->propGetInt(inArgs, kOfxImageEffectPropInteractiveRenderStatus, 0, &interactiveRender) != kOfxStatOK) {
            incrementCounter("Generator.interactiveRenderMissing");
        } else if (interactiveRender) {
            incrementCounter("Generator.interactiveRender");
        }
        int opaque = 0;
        OfxParamHandle param = getParam(effect, "opaque");
        if (param) {
            gParamSuite->paramGetValue(param, &opaque);
        }
        int failRender = 0;
        param = getParam(effect, "failRender");
        if (param) {
            gParamSuite->paramGetValue(param, &failRender);
        }
        if (failRender) {
            return kOfxStatFailed;
        }
        int warn = 0;
        param = getParam(effect, "warn");
        if (param) {
            gParamSuite->paramGetValue(param, &warn);
        }
        if (warn) {
            gMessageSuite->setPersistentMessage(effect, kOfxMessageWarning, "", "%s", "the warning of a render");
        }

        return fillOutput(effect, inArgs, 0.5f, opaque ? 1.f : 0.5f);
    }
    if ( (std::strcmp(action, kOfxActionInstanceChanged) == 0) && (changedParamName(inArgs) == "message") ) {
        int message = 0;
        OfxParamHandle param = getParam(effect, "message");
        if (param) {
            gParamSuite->paramGetValue(param, &message);
        }
        if (message) {
            gMessageSuite->setPersistentMessage(effect, kOfxMessageError, "", "%s", "the message of an action");
        } else {
            gMessageSuite->clearPersistentMessage(effect);
        }

        return kOfxStatOK;
    }

    return commonAction(action, effect, inArgs, "Generator");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.MultiPAR

// Record the PAR of the clip and of its image at time.
void
recordPAR(OfxImageEffectHandle effect,
          const char* clipName,
          OfxTime time)
{
    OfxImageClipHandle clip = getClip(effect, clipName);
    OfxPropertySetHandle props;

    if ( !clip || (gEffectSuite->clipGetPropertySet(clip, &props) != kOfxStatOK) ) {
        return;
    }
    double par = 0.;
    if (gPropSuite->propGetDouble(props, kOfxImagePropPixelAspectRatio, 0, &par) == kOfxStatOK) {
        setCounter(std::string("MultiPAR.") + clipName + "ClipPAR", (int)(par * 1000. + 0.5) );
    }
    OfxPropertySetHandle image = 0;
    if (gEffectSuite->clipGetImage(clip, time, 0, &image) == kOfxStatOK) {
        par = 0.;
        if (gPropSuite->propGetDouble(image, kOfxImagePropPixelAspectRatio, 0, &par) == kOfxStatOK) {
            setCounter(std::string("MultiPAR.") + clipName + "ImagePAR", (int)(par * 1000. + 0.5) );
        }
        gEffectSuite->clipReleaseImage(image);
    }
}

OfxStatus
multiPARPluginMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxStatus stat = describe(effect, "MultiPARTest", kOfxImageEffectRenderFullySafe, false, kOfxImageEffectContextGeneral);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;
        gEffectSuite->getPropertySet(effect, &props);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsMultipleClipPARs, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClips(effect);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;
        stat = gEffectSuite->clipDefine(effect, "B", &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        incrementCounter("MultiPAR.render");
        OfxTime time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        recordPAR(effect, kOfxImageEffectSimpleSourceClipName, time);
        recordPAR(effect, "B", time);

        return fillOutput(effect, inArgs, 0.f);
    }

    return commonAction(action, effect, inArgs, "MultiPAR");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.ClipGetImage

// the regions fetched in render, in canonical coordinates (the tests render at scale 1 with PAR 1, so
// these are also pixel coordinates)
const OfxRectI kClipGetImageSmall = { 0, 0, 8, 8 };
const OfxRectI kClipGetImageLarge = { 0, 0, 48, 48 };

OfxRectI
intersection(const OfxRectI& a,
             const OfxRectD& b)
{
    OfxRectI r;

    r.x1 = a.x1 > (int)b.x1 ? a.x1 : (int)b.x1;
    r.y1 = a.y1 > (int)b.y1 ? a.y1 : (int)b.y1;
    r.x2 = a.x2 < (int)b.x2 ? a.x2 : (int)b.x2;
    r.y2 = a.y2 < (int)b.y2 ? a.y2 : (int)b.y2;

    return r;
}

// Fetch region of Source at time, and check that the image covers it (clipped to the RoD).
OfxPropertySetHandle
fetchAndCheck(OfxImageClipHandle source,
              OfxTime time,
              const OfxRectI& region)
{
    OfxRectD regionD = { (double)region.x1, (double)region.y1, (double)region.x2, (double)region.y2 };
    OfxPropertySetHandle image = 0;

    if (gEffectSuite->clipGetImage(source, time, &regionD, &image) != kOfxStatOK) {
        incrementCounter("ClipGetImage.fetchFailed");

        return 0;
    }
    OfxRectD rod;
    OfxRectI bounds;
    if ( (gEffectSuite->clipGetRegionOfDefinition(source, time, &rod) != kOfxStatOK) ||
         (gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, &bounds.x1) != kOfxStatOK) ||
         !contains( bounds, intersection(region, rod) ) ) {
        incrementCounter("ClipGetImage.regionErrors");
    }

    return image;
}

OfxStatus
clipGetImagePluginMain(const char* action,
                       const void* handle,
                       OfxPropertySetHandle inArgs,
                       OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, "ClipGetImageTest", kOfxImageEffectRenderFullySafe, false);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return defineClips(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        // only the small region is needed, so that the host prepares only that part of the input
        double roi[4] = { (double)kClipGetImageSmall.x1, (double)kClipGetImageSmall.y1,
                          (double)kClipGetImageSmall.x2, (double)kClipGetImageSmall.y2 };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, roi);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        incrementCounter("ClipGetImage.render");
        OfxTime time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        OfxImageClipHandle source = getClip(effect, kOfxImageEffectSimpleSourceClipName);
        if (!source) {
            return kOfxStatFailed;
        }
        const char* fieldToRender = 0;
        gPropSuite->propGetString(inArgs, kOfxImageEffectPropFieldToRender, 0, &fieldToRender);
        // "the image is fielded and contains a single field" (kOfxImagePropField) only when the host renders
        // one field: the Support library's checkBadRenderScaleOrField() fails the render otherwise
        auto checkField = [fieldToRender](OfxPropertySetHandle image) {
            const char* field = 0;
            if ( image && ( (gPropSuite->propGetString(image, kOfxImagePropField, 0, &field) != kOfxStatOK) ||
                            !field || !fieldToRender || (std::strcmp(field, fieldToRender) != 0) ) ) {
                incrementCounter("ClipGetImage.wrongField");
            }
        };
        OfxPropertySetHandle small = fetchAndCheck(source, time, kClipGetImageSmall);
        checkField(small);
        OfxPropertySetHandle large = fetchAndCheck(source, time, kClipGetImageLarge);
        // "If clipGetImage is called twice with the same parameters, then two separate image handles will
        // be returned, each of which must be release."
        OfxPropertySetHandle large2 = fetchAndCheck(source, time, kClipGetImageLarge);
        if ( large && (large == large2) ) {
            incrementCounter("ClipGetImage.sameHandle");
        }
        incrementCounter("ClipGetImage.checks");
        if (small) {
            gEffectSuite->clipReleaseImage(small);
        }
        if (large) {
            gEffectSuite->clipReleaseImage(large);
        }
        if (large2) {
            gEffectSuite->clipReleaseImage(large2);
        }
        // the same rule on the output clip: two handles, to the same pixels
        OfxImageClipHandle output = getClip(effect, kOfxImageEffectOutputClipName);
        OfxPropertySetHandle output1 = 0;
        OfxPropertySetHandle output2 = 0;
        if ( !output || (gEffectSuite->clipGetImage(output, time, NULL, &output1) != kOfxStatOK) ||
             (gEffectSuite->clipGetImage(output, time, NULL, &output2) != kOfxStatOK) ) {
            incrementCounter("ClipGetImage.fetchFailed");
        } else {
            void* data1 = 0;
            void* data2 = 0;
            gPropSuite->propGetPointer(output1, kOfxImagePropData, 0, &data1);
            gPropSuite->propGetPointer(output2, kOfxImagePropData, 0, &data2);
            if (output1 == output2) {
                incrementCounter("ClipGetImage.outputSameHandle");
            }
            if ( !data1 || (data1 != data2) ) {
                incrementCounter("ClipGetImage.outputOtherPixels");
            }
        }
        if (output1) {
            gEffectSuite->clipReleaseImage(output1);
        }
        if (output2) {
            gEffectSuite->clipReleaseImage(output2);
        }
        if ( void (*hook)() = gClipGetImageRenderHook.exchange(nullptr) ) {
            hook();
        }

        return fillOutput(effect, inArgs, 0.f);
    }

    return commonAction(action, effect, inArgs, "ClipGetImage");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.Sequential and net.natron.test.SequentialStatus

struct SequentialData
{
    int lastSequentialFrame; // the frame of the last render with kOfxImageEffectPropSequentialRenderStatus 1
};

SequentialData*
getSequentialData(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    void* data = 0;

    if ( (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) ||
         (gPropSuite->propGetPointer(props, kOfxPropInstanceData, 0, &data) != kOfxStatOK) ) {
        return 0;
    }

    return (SequentialData*)data;
}

OfxStatus
sequentialMain(const char* action,
               OfxImageEffectHandle effect,
               OfxPropertySetHandle inArgs,
               OfxPropertySetHandle outArgs,
               const std::string& id,
               int sequentialRender)
{
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxStatus stat = describe(effect, (id + "Test").c_str(), kOfxImageEffectRenderFullySafe, false);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;
        gEffectSuite->getPropertySet(effect, &props);
        gPropSuite->propSetInt(props, kOfxImageEffectInstancePropSequentialRender, 0, sequentialRender);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClips(effect);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxParamSetHandle paramSet = getParamSet(effect);
        OfxPropertySetHandle props;
        if ( !paramSet || (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "instanceSequential", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, -1); // -1: keep the descriptor's value

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        OfxPropertySetHandle props;
        if (gEffectSuite->getPropertySet(effect, &props) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        SequentialData* data = new SequentialData;
        data->lastSequentialFrame = INT_MIN;
        gPropSuite->propSetPointer(props, kOfxPropInstanceData, 0, data);
    } else if (std::strcmp(action, kOfxActionDestroyInstance) == 0) {
        delete getSequentialData(effect);
    } else if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        if (changedParamName(inArgs) == "instanceSequential") {
            int value = -1;
            OfxParamHandle param = getParam(effect, "instanceSequential");
            OfxPropertySetHandle props;
            if ( param && (gParamSuite->paramGetValue(param, &value) == kOfxStatOK) && (value >= 0) &&
                 (gEffectSuite->getPropertySet(effect, &props) == kOfxStatOK) ) {
                // kOfxImageEffectInstancePropSequentialRender is read/write on the instance
                gPropSuite->propSetInt(props, kOfxImageEffectInstancePropSequentialRender, 0, value);
            }
        }

        return kOfxStatOK;
    } else if (std::strcmp(action, kOfxImageEffectActionGetClipPreferences) == 0) {
        // every frame is different, so that the host renders each of them
        gPropSuite->propSetInt(outArgs, kOfxImageEffectFrameVarying, 0, 1);

        return kOfxStatOK;
    } else if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        OfxTime time = 0.;
        int status = 0;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        gPropSuite->propGetInt(inArgs, kOfxImageEffectPropSequentialRenderStatus, 0, &status);
        SequentialData* data = getSequentialData(effect);
        if (!data) {
            return kOfxStatFailed;
        }
        const int frame = (int)time;
        {
            std::lock_guard<std::mutex> l(gMutex);
            int& active = gCounters[id + ".activeRenders"];
            ++active;
            int& maxActive = gCounters[id + ".maxActiveRenders"];
            if (active > maxActive) {
                maxActive = active;
            }
        }
        // Every third frame takes longer to start: frames rendered in parallel reach the check below out of
        // frame order, which a render in frame order on a single instance never does.
        std::this_thread::sleep_for( std::chrono::milliseconds(frame % 3 == 0 ? 40 : 5) );
        {
            std::lock_guard<std::mutex> l(gMutex);
            if (status) {
                ++gCounters[id + ".sequentialRenders"];
                // the same frame again is not out of order; any other frame than the next one is
                if ( (data->lastSequentialFrame != INT_MIN) && (frame != data->lastSequentialFrame) &&
                     (frame != data->lastSequentialFrame + 1) ) {
                    ++gCounters[id + ".outOfOrder"];
                }
                data->lastSequentialFrame = frame;
            } else {
                ++gCounters[id + ".nonSequentialRenders"];
            }
        }
        OfxStatus stat = fillOutput(effect, inArgs, (float)time);
        {
            std::lock_guard<std::mutex> l(gMutex);
            --gCounters[id + ".activeRenders"];
        }

        return stat;
    }

    return commonAction(action, effect, inArgs, id);
}

OfxStatus
sequentialPluginMain(const char* action,
                     const void* handle,
                     OfxPropertySetHandle inArgs,
                     OfxPropertySetHandle outArgs)
{
    return sequentialMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, "Sequential", 1);
}

OfxStatus
sequentialStatusPluginMain(const char* action,
                           const void* handle,
                           OfxPropertySetHandle inArgs,
                           OfxPropertySetHandle outArgs)
{
    return sequentialMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, "SequentialStatus", 0);
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.TimeBlur

OfxStatus
timeBlurPluginMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxStatus stat = describe(effect, "TimeBlurTest", kOfxImageEffectRenderFullySafe, false);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;
        gEffectSuite->getPropertySet(effect, &props);
        gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return defineClips(effect);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetFramesNeeded) == 0) {
        OfxTime time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        double range[2] = { time - 1., time + 1. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropFrameRange_" kOfxImageEffectSimpleSourceClipName, 2, range);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        incrementCounter("TimeBlur.render");
        OfxTime time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        OfxImageClipHandle source = getClip(effect, kOfxImageEffectSimpleSourceClipName);
        if (!source) {
            return kOfxStatFailed;
        }
        for (int dt = -1; dt <= 1; ++dt) {
            OfxPropertySetHandle image = 0;
            if (gEffectSuite->clipGetImage(source, time + dt, 0, &image) == kOfxStatOK) {
                gEffectSuite->clipReleaseImage(image);
            } else {
                incrementCounter("TimeBlur.fetchFailed");
            }
        }

        return fillOutput(effect, inArgs, 0.f);
    }

    return commonAction(action, effect, inArgs, "TimeBlur");
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.GPURenderFailed and the other OpenGL render failures

enum GLFailureEnum
{
    eGLFailureGPURenderFailed, // the OpenGL render returns kOfxStatGPURenderFailed
    eGLFailureErrMemory, // the OpenGL render returns kOfxStatErrMemory
    eGLFailureTexture, // the Source texture (asked for in getRegionsOfInterest) is too large
    eGLFailureTextureInRender, // the Source texture (asked for in the OpenGL render) is too large
};

OfxStatus
gpuRenderFailedMain(const char* action,
                    OfxImageEffectHandle effect,
                    OfxPropertySetHandle inArgs,
                    OfxPropertySetHandle outArgs,
                    const std::string& id,
                    bool cpuRenderSupported,
                    GLFailureEnum failure)
{
    const bool textureFailure = (failure == eGLFailureTexture) || (failure == eGLFailureTextureInRender);
    const OfxRectD wideRegion = { 0., 0., (double)kWideWidth, 1. };

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxStatus stat = describe(effect, (id + "Test").c_str(), kOfxImageEffectRenderFullySafe, false);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxPropertySetHandle props;
        gEffectSuite->getPropertySet(effect, &props);
        gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, "true");
        gPropSuite->propSetString(props, kOfxImageEffectPropCPURenderSupported, 0, cpuRenderSupported ? "true" : "false");

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return defineClips(effect);
    }
    if ( textureFailure && (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) ) {
        // small enough for an output texture
        const OfxRectD rod = { 0., 0., 8., 8. };
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, &rod.x1);

        return kOfxStatOK;
    }
    if ( textureFailure && (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) ) {
        // GLTextureFailedInRender: nothing, so that Natron renders the input in the render action (it would give
        // the input image it rendered before, whatever the bounds)
        const OfxRectD empty = { 0., 0., 0., 0. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4,
                                   failure == eGLFailureTexture ? &wideRegion.x1 : &empty.x1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        int openGLEnabled = 0;
        if ( (gPropSuite->propGetInt(inArgs, kOfxImageEffectPropOpenGLEnabled, 0, &openGLEnabled) == kOfxStatOK) &&
             openGLEnabled ) {
            incrementCounter(id + ".glRenders");
            const int statFailed = natronTestGetCounter(id + ".statFailed");
            if (statFailed != 0) {
                const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
                while ( (statFailed == 2) && (std::chrono::steady_clock::now() < deadline) ) {
                    if (gEffectSuite->abort(effect) == 1) {
                        incrementCounter(id + ".abortSeen");
                        break;
                    }
                    std::this_thread::sleep_for( std::chrono::milliseconds(1) );
                }

                return kOfxStatFailed; // an error that doesn't ask for another render
            }
            switch (failure) {
            case eGLFailureGPURenderFailed:
                // "the host should retry the render with OpenGL rendering disabled" (ofxGPURender.h)
                return kOfxStatGPURenderFailed;
            case eGLFailureErrMemory:
                // "The plug-in should abort the GL render and return kOfxStatErrMemory, after which the host can
                // decide to retry the operation with CPU based processing" (ofxGPURender.h, clipLoadTexture)
                return kOfxStatErrMemory;
            case eGLFailureTexture:
            case eGLFailureTextureInRender: {
                const OfxImageEffectOpenGLRenderSuiteV1* glSuite =
                    (const OfxImageEffectOpenGLRenderSuiteV1*)gHost->fetchSuite(gHost->host, kOfxOpenGLRenderSuite, 1);
                OfxImageClipHandle source = getClip(effect, kOfxImageEffectSimpleSourceClipName);
                OfxTime time = 0.;
                gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
                OfxPropertySetHandle texture = 0;
                const OfxStatus stat = (glSuite && source) ?
                                       glSuite->clipLoadTexture(source, time, 0,
                                                                failure == eGLFailureTextureInRender ? &wideRegion : 0,
                                                                &texture) :
                                       kOfxStatFailed;
                if (stat == kOfxStatOK) {
                    incrementCounter(id + ".textureOK");
                    glSuite->clipFreeTexture(texture);
                } else if (stat == kOfxStatErrMemory) {
                    incrementCounter(id + ".textureErrMemory");
                } else if (stat == kOfxStatFailed) {
                    incrementCounter(id + ".textureFailed");
                }

                // a plug-in that goes on without its input: a black frame
                return kOfxStatOK;
            }
            }
        }
        incrementCounter(id + ".cpuRenders");

        return fillOutput(effect, inArgs, 1.f);
    }

    return commonAction(action, effect, inArgs, id);
}

struct GPUFailurePlugin
{
    const char* identifier;
    const char* id; // the prefix of its counters
    bool cpuRenderSupported;
    GLFailureEnum failure;
};

const GPUFailurePlugin kGPUFailurePlugins[] = {
    { kGPURenderFailedPluginIdentifier, "GPURenderFailed", true, eGLFailureGPURenderFailed },
    { kGPUOnlyRenderFailedPluginIdentifier, "GPUOnlyRenderFailed", false, eGLFailureGPURenderFailed },
    { kGLErrMemoryPluginIdentifier, "GLErrMemory", true, eGLFailureErrMemory },
    { kGLOnlyErrMemoryPluginIdentifier, "GLOnlyErrMemory", false, eGLFailureErrMemory },
    { kGLTextureFailedPluginIdentifier, "GLTextureFailed", true, eGLFailureTexture },
    { kGLOnlyTextureFailedPluginIdentifier, "GLOnlyTextureFailed", false, eGLFailureTexture },
    { kGLTextureFailedInRenderPluginIdentifier, "GLTextureFailedInRender", true, eGLFailureTextureInRender },
};

// the main entry of kGPUFailurePlugins[index] (gPlugins lists them with the identifier of the same index)
template <int index>
OfxStatus
gpuFailurePluginMain(const char* action,
                     const void* handle,
                     OfxPropertySetHandle inArgs,
                     OfxPropertySetHandle outArgs)
{
    const GPUFailurePlugin& plugin = kGPUFailurePlugins[index];

    return gpuRenderFailedMain(action, (OfxImageEffectHandle)handle, inArgs, outArgs, plugin.id, plugin.cpuRenderSupported, plugin.failure);
}

////////////////////////////////////////////////////////////////////////////////
// net.natron.test.Question

void
recordReply(const std::string& where,
            OfxStatus stat)
{
    incrementCounter( "Question." + where + (stat == kOfxStatReplyYes ? ".yes" : stat == kOfxStatReplyNo ? ".no" : ".error") );
}

OfxStatus
questionPluginMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return describe(effect, "QuestionTest", kOfxImageEffectRenderFullySafe, false);
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxStatus stat = defineClips(effect);
        if (stat != kOfxStatOK) {
            return stat;
        }
        OfxParamSetHandle paramSet = getParamSet(effect);
        OfxPropertySetHandle props;
        if ( !paramSet ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "ask", &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "askFromThread", &props) != kOfxStatOK) ||
             (gParamSuite->paramDefine(paramSet, kOfxParamTypePushButton, "askHost", &props) != kOfxStatOK) ) {
            return kOfxStatFailed;
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        const std::string name = changedParamName(inArgs);
        if (name == "ask") {
            recordReply( "ask", gMessageSuite->message(effect, kOfxMessageQuestion, "", "Do you really want to?") );
        } else if (name == "askFromThread") {
            OfxStatus stat = kOfxStatFailed;
            std::thread thread([effect, &stat]() {
                stat = gMessageSuite->message(effect, kOfxMessageQuestion, "", "Do you really want to (from a thread)?");
            });
            thread.join();
            recordReply("askFromThread", stat);
        } else if (name == "askHost") {
            // a NULL handle: the message is posted on the host (OfxHost::vmessage())
            recordReply( "askHost", gMessageSuite->message(NULL, kOfxMessageQuestion, "", "Do you really want to (host)?") );
        }

        return kOfxStatOK;
    }

    return commonAction(action, effect, inArgs, "Question");
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, kParamInteractPluginIdentifier, 1, 0, setHost, paramInteractPluginMain },
    { kOfxImageEffectPluginApi, 1, kSingleInstancePluginIdentifier, 1, 0, setHost, singleInstancePluginMain },
    { kOfxImageEffectPluginApi, 1, kSyncPrivateDataPluginIdentifier, 1, 0, setHost, syncPrivateDataPluginMain },
    { kOfxImageEffectPluginApi, 1, kParamsPluginIdentifier, 1, 0, setHost, paramsPluginMain },
    { kOfxImageEffectPluginApi, 1, kGeneratorPluginIdentifier, 1, 0, setHost, generatorPluginMain },
    { kOfxImageEffectPluginApi, 1, kMultiPARPluginIdentifier, 1, 0, setHost, multiPARPluginMain },
    { kOfxImageEffectPluginApi, 1, kClipGetImagePluginIdentifier, 1, 0, setHost, clipGetImagePluginMain },
    { kOfxImageEffectPluginApi, 1, kSequentialPluginIdentifier, 1, 0, setHost, sequentialPluginMain },
    { kOfxImageEffectPluginApi, 1, kSequentialStatusPluginIdentifier, 1, 0, setHost, sequentialStatusPluginMain },
    { kOfxImageEffectPluginApi, 1, kTimeBlurPluginIdentifier, 1, 0, setHost, timeBlurPluginMain },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[0].identifier, 1, 0, setHost, gpuFailurePluginMain<0> },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[1].identifier, 1, 0, setHost, gpuFailurePluginMain<1> },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[2].identifier, 1, 0, setHost, gpuFailurePluginMain<2> },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[3].identifier, 1, 0, setHost, gpuFailurePluginMain<3> },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[4].identifier, 1, 0, setHost, gpuFailurePluginMain<4> },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[5].identifier, 1, 0, setHost, gpuFailurePluginMain<5> },
    { kOfxImageEffectPluginApi, 1, kGPUFailurePlugins[6].identifier, 1, 0, setHost, gpuFailurePluginMain<6> },
    { kOfxImageEffectPluginApi, 1, kQuestionPluginIdentifier, 1, 0, setHost, questionPluginMain },
};
} // anonymous namespace

std::vector<OfxPlugin*>&
natronTestExtraPlugins()
{
    static std::vector<OfxPlugin*> plugins;

    return plugins;
}

void
natronTestIncrementCounter(const std::string& name,
                           int delta)
{
    incrementCounter(name, delta);
}

int
natronTestGetCounter(const std::string& name)
{
    std::lock_guard<std::mutex> l(gMutex);
    std::map<std::string, int>::const_iterator found = gCounters.find(name);

    return found == gCounters.end() ? 0 : found->second;
}

void
natronTestSetCounter(const std::string& name,
                     int value)
{
    setCounter(name, value);
}

OfxStatus
natronTestFillOutput(const OfxPropertySuiteV1* propSuite,
                     const OfxImageEffectSuiteV1* effectSuite,
                     OfxImageEffectHandle effect,
                     OfxPropertySetHandle inArgs,
                     float value)
{
    return natronTestFillOutput(propSuite, effectSuite, effect, inArgs, value, value);
}

OfxStatus
natronTestFillOutput(const OfxPropertySuiteV1* propSuite,
                     const OfxImageEffectSuiteV1* effectSuite,
                     OfxImageEffectHandle effect,
                     OfxPropertySetHandle inArgs,
                     float value,
                     float alpha)
{
    OfxTime time = 0.;
    OfxRectI renderWindow;
    OfxImageClipHandle output = 0;
    OfxPropertySetHandle image = 0;

    if ( (effectSuite->clipGetHandle(effect, kOfxImageEffectOutputClipName, &output, 0) != kOfxStatOK) || !output ||
         (propSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ||
         (propSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &renderWindow.x1) != kOfxStatOK) ||
         (effectSuite->clipGetImage(output, time, 0, &image) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    void* data = 0;
    OfxRectI bounds;
    int rowBytes = 0;
    const char* components = 0;
    const char* depth = 0;
    OfxStatus stat = kOfxStatOK;
    if ( (propSuite->propGetPointer(image, kOfxImagePropData, 0, &data) != kOfxStatOK) ||
         (propSuite->propGetIntN(image, kOfxImagePropBounds, 4, &bounds.x1) != kOfxStatOK) ||
         (propSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &rowBytes) != kOfxStatOK) ||
         (propSuite->propGetString(image, kOfxImageEffectPropComponents, 0, &components) != kOfxStatOK) ||
         (propSuite->propGetString(image, kOfxImageEffectPropPixelDepth, 0, &depth) != kOfxStatOK) || !data ) {
        stat = kOfxStatFailed;
    } else {
        // the components and depth of the image (the plug-ins that support several give the host the choice)
        const int nComps = (std::strcmp(components, kOfxImageComponentRGBA) == 0) ? 4 :
                           (std::strcmp(components, kOfxImageComponentRGB) == 0) ? 3 :
                           (std::strcmp(components, kOfxImageComponentAlpha) == 0) ? 1 : 0;
        const int bytes = (std::strcmp(depth, kOfxBitDepthFloat) == 0) ? 4 :
                          (std::strcmp(depth, kOfxBitDepthShort) == 0) ? 2 :
                          (std::strcmp(depth, kOfxBitDepthByte) == 0) ? 1 : 0;
        if ( (nComps == 0) || (bytes == 0) ) {
            stat = kOfxStatErrUnsupported;
        } else {
            const int x1 = renderWindow.x1 > bounds.x1 ? renderWindow.x1 : bounds.x1;
            const int x2 = renderWindow.x2 < bounds.x2 ? renderWindow.x2 : bounds.x2;
            const int y1 = renderWindow.y1 > bounds.y1 ? renderWindow.y1 : bounds.y1;
            const int y2 = renderWindow.y2 < bounds.y2 ? renderWindow.y2 : bounds.y2;
            for (int y = y1; y < y2; ++y) {
                char* row = (char*)data + (std::ptrdiff_t)(y - bounds.y1) * rowBytes;
                for (int x = x1; x < x2; ++x) {
                    for (int c = 0; c < nComps; ++c) {
                        // alpha is the last component of RGBA and the only one of Alpha
                        const float v = (c == nComps - 1 && nComps != 3) ? alpha : value;
                        void* pix = row + (std::ptrdiff_t)( (x - bounds.x1) * nComps + c ) * bytes;
                        if (bytes == 4) {
                            *(float*)pix = v;
                        } else if (bytes == 2) {
                            *(unsigned short*)pix = (unsigned short)(v <= 0.f ? 0 : v >= 1.f ? 65535 : (int)(v * 65535.f + 0.5f));
                        } else {
                            *(unsigned char*)pix = (unsigned char)(v <= 0.f ? 0 : v >= 1.f ? 255 : (int)(v * 255.f + 0.5f));
                        }
                    }
                }
            }
        }
    }
    effectSuite->clipReleaseImage(image);

    return stat;
}

int
natronTestExchangeCounter(const std::string& name,
                          int value)
{
    std::lock_guard<std::mutex> l(gMutex);
    int& counter = gCounters[name];
    const int previous = counter;

    counter = value;

    return previous;
}

extern "C" {
// For the tests (Tests/OfxTestPlugin.h): the value of a counter, 0 if it was never set.
OfxExport int NatronTestPluginGetCounter(const char* name);

// OFX 1.5: "The order of calls is then: 1) OfxSetHost, 2) OfxGetNumberOfPlugins, 3) OfxGetPlugin"
OfxExport OfxStatus
OfxSetHost(const OfxHost* host)
{
    int apiVersion[2] = { 0, 0 };

    if (host) {
        const OfxPropertySuiteV1* propSuite = (const OfxPropertySuiteV1*)host->fetchSuite(host->host, kOfxPropertySuite, 1);
        if (propSuite) {
            propSuite->propGetIntN(host->host, kOfxPropAPIVersion, 2, apiVersion);
        }
    }
    std::lock_guard<std::mutex> l(gMutex);
    ++gCounters["Binary.setHost"];
    if (gCounters["Binary.getNumberOfPlugins"] == 0) {
        ++gCounters["Binary.setHostBeforeGetNumberOfPlugins"];
    }
    gCounters["Binary.setHostAPIVersion0"] = apiVersion[0];
    gCounters["Binary.setHostAPIVersion1"] = apiVersion[1];

    // Tests/OfxCacheDecline.cmake: "Plug-in can return kOfxStatFailed to indicate it has nothing to do here, it's not
    // for this Host and it should be skipped silently" (ofxCore.h)
    if ( std::getenv("NATRON_TEST_PLUGIN_DECLINE_HOST") ) {
        return kOfxStatFailed;
    }

    return kOfxStatOK;
}

OfxExport int
OfxGetNumberOfPlugins(void)
{
    incrementCounter("Binary.getNumberOfPlugins");

    // the plug-ins of this file, then the ones of the other source files (NatronTestPluginRegistry.h)
    return (int)( sizeof(gPlugins) / sizeof(gPlugins[0]) + natronTestExtraPlugins().size() );
}

OfxExport OfxPlugin*
OfxGetPlugin(int nth)
{
    incrementCounter("Binary.getPlugin");

    const int nOwn = (int)( sizeof(gPlugins) / sizeof(gPlugins[0]) );

    // (not OfxGetNumberOfPlugins(), which counts its calls)
    if ( (nth < 0) || ( nth >= nOwn + (int)natronTestExtraPlugins().size() ) ) {
        return 0;
    }

    return nth < nOwn ? &gPlugins[nth] : natronTestExtraPlugins()[nth - nOwn];
}

OfxExport int
NatronTestPluginGetCounter(const char* name)
{
    return natronTestGetCounter(name);
}
// For the tests (Tests/OfxTestPlugin.h): hook is called by the next render of a ClipGetImage plug-in, once (nullptr:
// none).
OfxExport void NatronTestPluginSetClipGetImageRenderHook( void (*hook)() );

OfxExport void
NatronTestPluginSetClipGetImageRenderHook( void (*hook)() )
{
    gClipGetImageRenderHook = hook;
}

// For the tests (Tests/OfxTestPlugin.h): set a counter, e.g. to reset a maximum.
OfxExport void NatronTestPluginSetCounter(const char* name, int value);

OfxExport void
NatronTestPluginSetCounter(const char* name,
                           int value)
{
    std::lock_guard<std::mutex> l(gMutex);
    gCounters[name] = value;
}
} // extern "C"
