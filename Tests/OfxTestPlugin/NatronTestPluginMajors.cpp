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

// Two majors of one plug-in (Tests/NewerMajorNodes_Test.cpp, #2951; Tests/NodeUpgrade_Test.cpp, #3219):
// net.natron.test.Majors versions 1 and 2, filters in the general context that fill their output with 0 (version 1)
// or 1 (version 2). A node keeps the major it was created with when its project loads, as Transform 1 or CornerPin 1
// of openfx-misc do, the GUI lists the nodes of an older major than the latest one, and a node can be upgraded to the
// latest one. The two majors differ as two majors of a plug-in may: each has a parameter that the other lacks,
// parameters change their types (an integer becomes a double, a double an integer, a checkbox a menu, a string a
// double), another its dimensions, another its default, another its default past its sixth digit, a menu its default
// option, another menu loses its default option, a third has no options in major 2 (as a menu that the plug-in fills
// from its inputs), and the inputs after Source differ (Extra and Spare in major 1, Other in major 2). Major 2 sets
// centre when the user connects its Source input, as Transform sets its centre from its input, and premult unless
// premultChanged is set, as the colour plug-ins of SupportExt set (Un)premult from their input's premultiplication.
// The image of major 2 is 32x32 where shared is 32 (an upgrade that changes the size); else it is that of Source.
// net.natron.test.MajorsNotOffered: the same majors, but its major 2 renders only with the GPU API that Natron doesn't
// build on this OS (CUDA on macOS, Metal on the others), so that Natron never offers it (Plugin::isOffered()).

#include <cstring>

#include <ofxCore.h>
#include <ofxGPURender.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;

template <int Major, bool NotOffered>
OfxStatus
majorsMain(const char* action,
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
        gPropSuite->propSetString(props, kOfxPropLabel, 0, NotOffered ? "MajorsNotOffered" : "Majors");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGeneral);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        if ( NotOffered && (Major == 2) ) {
            gPropSuite->propSetString(props, kOfxImageEffectPropCPURenderSupported, 0, "false");
            gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, "false");
            gPropSuite->propSetString(props, kOfxImageEffectPropOpenCLRenderSupported, 0, "false");
#ifdef __APPLE__
            gPropSuite->propSetString(props, kOfxImageEffectPropCudaRenderSupported, 0, "true");
#else
            gPropSuite->propSetString(props, kOfxImageEffectPropMetalRenderSupported, 0, "true");
#endif
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        const char* const clips[] = {
            kOfxImageEffectSimpleSourceClipName, (Major == 1) ? "Extra" : "Other", (Major == 1) ? "Spare" : nullptr
        };
        for (const char * clip : clips) {
            if (!clip) {
                continue;
            }
            stat = gEffectSuite->clipDefine(effect, clip, &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
            gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
        }
        OfxParamSetHandle params;
        stat = gEffectSuite->getParamSet(effect, &params);
        if (stat != kOfxStatOK) {
            return stat;
        }
        // in both majors: "shared" (a double) and "changedDefault" (a double whose default is the major)
        const struct
        {
            const char* name;
            const char* type;
            bool inMajor1, inMajor2;
        } defs[] = {
            { "shared", kOfxParamTypeDouble, true, true },
            { "changedDefault", kOfxParamTypeDouble, true, true },
            // a double whose default changes past its sixth digit: 0.5 in major 1, 0.5000000001 in major 2
            { "slightlyChangedDefault", kOfxParamTypeDouble, true, true },
            { "onlyInMajor1", kOfxParamTypeDouble, true, false },
            { "newInMajor2", kOfxParamTypeBoolean, false, true },
            // an integer in major 1, a double in major 2
            { "typeChanged", (Major == 1) ? kOfxParamTypeInteger : kOfxParamTypeDouble, true, true },
            // one dimension in major 1, two in major 2
            { "dimensionsChanged", (Major == 1) ? kOfxParamTypeDouble : kOfxParamTypeDouble2D, true, true },
            // a menu whose default option changes: "a" in major 1, "b" in major 2
            { "menuChangedDefault", kOfxParamTypeChoice, true, true },
            // a menu whose default option isn't in major 2: "c" of "a", "b", "c" in major 1; "a" of "a", "b" in major 2
            { "menuLostDefault", kOfxParamTypeChoice, true, true },
            // a menu that major 2 fills from its inputs, as Shuffle fills its layer menus: "b" of "a", "b" in major 1,
            // no options in major 2
            { "menuFilledLater", kOfxParamTypeChoice, true, true },
            // types whose values convert: a double in major 1, an integer in major 2; a checkbox in major 1, a menu of
            // two options ("off", "on") in major 2. And a string in major 1, a double in major 2, which don't.
            { "doubleToInt", (Major == 1) ? kOfxParamTypeDouble : kOfxParamTypeInteger, true, true },
            { "checkboxToMenu", (Major == 1) ? kOfxParamTypeBoolean : kOfxParamTypeChoice, true, true },
            { "stringToDouble", (Major == 1) ? kOfxParamTypeString : kOfxParamTypeDouble, true, true },
            // set to 100 by major 2 when the user connects its Source clip (kOfxChangeUserEdited), as Transform sets
            // its centre from its input
            { "centre", kOfxParamTypeDouble, true, true },
            // set to true by major 2 when the user connects its Source clip, unless premultChanged is set
            // (ofxsPremultUpdateFromSourceClip() of SupportExt), both off by default
            { "premult", kOfxParamTypeBoolean, true, true },
            { "premultChanged", kOfxParamTypeBoolean, true, true },
        };
        for (const auto& def : defs) {
            if ( !( (Major == 1) ? def.inMajor1 : def.inMajor2 ) ) {
                continue;
            }
            stat = gParamSuite->paramDefine(params, def.type, def.name, &props);
            if (stat != kOfxStatOK) {
                return stat;
            }
            if (std::strcmp(def.name, "changedDefault") == 0) {
                gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, Major);
            } else if (std::strcmp(def.name, "slightlyChangedDefault") == 0) {
                gPropSuite->propSetDouble(props, kOfxParamPropDefault, 0, (Major == 1) ? 0.5 : 0.5000000001);
            } else if ( (std::strcmp(def.name, "checkboxToMenu") == 0) && (Major == 2) ) {
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 0, "off");
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 1, "on");
            } else if (std::strcmp(def.name, "menuChangedDefault") == 0) {
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 0, "a");
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 1, "b");
                gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, Major - 1);
            } else if (std::strcmp(def.name, "menuLostDefault") == 0) {
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 0, "a");
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 1, "b");
                if (Major == 1) {
                    gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 2, "c");
                }
                gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, (Major == 1) ? 2 : 0);
            } else if ( (std::strcmp(def.name, "menuFilledLater") == 0) && (Major == 1) ) {
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 0, "a");
                gPropSuite->propSetString(props, kOfxParamPropChoiceOption, 1, "b");
                gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, 1);
            }
        }

        return kOfxStatOK;
    }
    if ( (Major == 2) && (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) ) {
        OfxParamSetHandle params;
        OfxParamHandle shared;
        double size = 0.;
        if ( (gEffectSuite->getParamSet(effect, &params) == kOfxStatOK) &&
             (gParamSuite->paramGetHandle(params, "shared", &shared, nullptr) == kOfxStatOK) &&
             (gParamSuite->paramGetValue(shared, &size) == kOfxStatOK) && (size == 32.) ) {
            const double rod[4] = { 0., 0., size, size };
            gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, rod);

            return kOfxStatOK;
        }

        return kOfxStatReplyDefault;
    }
    if ( (Major == 2) && (std::strcmp(action, kOfxActionInstanceChanged) == 0) ) {
        const char* type = nullptr;
        const char* name = nullptr;
        const char* reason = nullptr;
        if ( inArgs && (gPropSuite->propGetString(inArgs, kOfxPropType, 0, &type) == kOfxStatOK) &&
             (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) == kOfxStatOK) &&
             (gPropSuite->propGetString(inArgs, kOfxPropChangeReason, 0, &reason) == kOfxStatOK) && type && name && reason &&
             (std::strcmp(type, kOfxTypeClip) == 0) && (std::strcmp(name, kOfxImageEffectSimpleSourceClipName) == 0) &&
             (std::strcmp(reason, kOfxChangeUserEdited) == 0) ) {
            OfxParamSetHandle params;
            if (gEffectSuite->getParamSet(effect, &params) != kOfxStatOK) {
                return kOfxStatOK;
            }
            OfxParamHandle centre;
            if (gParamSuite->paramGetHandle(params, "centre", &centre, nullptr) == kOfxStatOK) {
                gParamSuite->paramSetValue(centre, 100.);
            }
            OfxParamHandle premult;
            OfxParamHandle premultChanged;
            int changed = 0;
            if ( (gParamSuite->paramGetHandle(params, "premult", &premult, nullptr) == kOfxStatOK) &&
                 (gParamSuite->paramGetHandle(params, "premultChanged", &premultChanged, nullptr) == kOfxStatOK) &&
                 (gParamSuite->paramGetValue(premultChanged, &changed) == kOfxStatOK) && !changed ) {
                gParamSuite->paramSetValue(premult, 1);
            }
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, (Major == 1) ? 0.f : 1.f);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.Majors", 1, 0, setHost, majorsMain<1, false> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.Majors", 2, 0, setHost, majorsMain<2, false> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.MajorsNotOffered", 1, 0, setHost, majorsMain<1, true> },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.MajorsNotOffered", 2, 0, setHost, majorsMain<2, true> },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]),
    NatronTestPluginRegistrar(&gPlugins[2]), NatronTestPluginRegistrar(&gPlugins[3]),
};
} // anonymous namespace
