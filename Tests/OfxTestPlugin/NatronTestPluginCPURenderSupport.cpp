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

// Plug-ins that can't render on the CPU, set on their instance only (Tests/OfxCPURenderSupport_Test.cpp):
// generators that set kOfxImageEffectPropCPURenderSupported to "false" in kOfxActionCreateInstance, while their
// descriptor keeps the default "true" ("A host SHOULD render a plug-in that sets this property to "false" only with a
// GPU API that the plug-in sets to "true" or "needed"", libs/OpenFX's ofxGPURender.h):
// - net.natron.test.CPUFalseOnInstance: with kOfxImageEffectPropOpenGLRenderSupported "false";
// - net.natron.test.CPUFalseOnInstanceGL: the same, with kOfxImageEffectPropOpenGLRenderSupported "true";
// - net.natron.test.CPUFalseOnInstanceGLAttachFails: the same, whose kOfxActionOpenGLContextAttached fails.
// Counters ("<name>.renders", "<name>.attach"): the render actions, which fill the output with 1, and the
// kOfxActionOpenGLContextAttached actions.

#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxGPURender.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

OfxStatus
cpuFalsePluginMain(const char* name,
                   const char* openGLRenderSupported,
                   bool attachFails,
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

        return (gPropSuite && gEffectSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, name);
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, openGLRenderSupported);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxActionCreateInstance) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }

        return gPropSuite->propSetString(props, kOfxImageEffectPropCPURenderSupported, 0, "false");
    }
    if (std::strcmp(action, kOfxActionOpenGLContextAttached) == 0) {
        natronTestIncrementCounter(std::string(name) + ".attach");

        return attachFails ? kOfxStatFailed : kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        natronTestIncrementCounter(std::string(name) + ".renders");

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, 1.f);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
cpuFalseOnInstanceMain(const char* action,
                       const void* handle,
                       OfxPropertySetHandle inArgs,
                       OfxPropertySetHandle /*outArgs*/)
{
    return cpuFalsePluginMain("CPUFalseOnInstance", "false", false, action, (OfxImageEffectHandle)handle, inArgs);
}

OfxStatus
cpuFalseOnInstanceGLMain(const char* action,
                         const void* handle,
                         OfxPropertySetHandle inArgs,
                         OfxPropertySetHandle /*outArgs*/)
{
    return cpuFalsePluginMain("CPUFalseOnInstanceGL", "true", false, action, (OfxImageEffectHandle)handle, inArgs);
}

OfxStatus
cpuFalseOnInstanceGLAttachFailsMain(const char* action,
                                    const void* handle,
                                    OfxPropertySetHandle inArgs,
                                    OfxPropertySetHandle /*outArgs*/)
{
    return cpuFalsePluginMain("CPUFalseOnInstanceGLAttachFails", "true", true, action, (OfxImageEffectHandle)handle, inArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.CPUFalseOnInstance", 1, 0, setHost, cpuFalseOnInstanceMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.CPUFalseOnInstanceGL", 1, 0, setHost, cpuFalseOnInstanceGLMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.CPUFalseOnInstanceGLAttachFails", 1, 0, setHost, cpuFalseOnInstanceGLAttachFailsMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
};
} // anonymous namespace
