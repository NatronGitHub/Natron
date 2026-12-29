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
// net.natron.test.ParamInterpType (Tests/OfxParamInterpType_Test.cpp): integer and double params that set
// kOfxParamInterpType, the default interpolation of their keyframes, or leave it unset. A generator that does nothing,
// written against the C API. It counts the status of each write of the property: "ParamInterpType.set.<param>" is 1
// if it succeeded, 100 + the OfxStatus otherwise.
// Spec: https://github.com/AcademySoftwareFoundation/openfx/blob/main/include/ofxParam.h (kOfxParamInterpType; not in
// OFX 1.5.1).

#include <cstring>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = nullptr;
const OfxPropertySuiteV1* gPropSuite = nullptr;
const OfxImageEffectSuiteV1* gEffectSuite = nullptr;
const OfxParameterSuiteV1* gParamSuite = nullptr;

struct InterpParam
{
    const char* name;
    const char* type;
    const char* interp; // nullptr: the property is left unset
};

const InterpParam kParams[] = {
    { "linearDouble", kOfxParamTypeDouble, kOfxParamInterpTypeLinear },
    { "constantDouble", kOfxParamTypeDouble, kOfxParamInterpTypeConstantStep },
    { "smoothDouble", kOfxParamTypeDouble, kOfxParamInterpTypeSmooth },
    { "plainDouble", kOfxParamTypeDouble, nullptr },
    // a value that isn't one of the three
    { "unknownDouble", kOfxParamTypeDouble, "OfxParamInterpTypeBounce" },
    { "linearDouble2D", kOfxParamTypeDouble2D, kOfxParamInterpTypeLinear },
    { "constantDouble2D", kOfxParamTypeDouble2D, kOfxParamInterpTypeConstantStep },
    { "linearDouble3D", kOfxParamTypeDouble3D, kOfxParamInterpTypeLinear },
    { "linearInt", kOfxParamTypeInteger, kOfxParamInterpTypeLinear },
    { "constantInt", kOfxParamTypeInteger, kOfxParamInterpTypeConstantStep },
    { "smoothInt", kOfxParamTypeInteger, kOfxParamInterpTypeSmooth },
    { "plainInt", kOfxParamTypeInteger, nullptr },
    { "linearInt2D", kOfxParamTypeInteger2D, kOfxParamInterpTypeLinear },
    { "constantInt3D", kOfxParamTypeInteger3D, kOfxParamInterpTypeConstantStep },
    // colour params: an extension of Natron's fork
    { "linearRGBA", kOfxParamTypeRGBA, kOfxParamInterpTypeLinear },
    { "constantRGB", kOfxParamTypeRGB, kOfxParamInterpTypeConstantStep },
};

OfxStatus
describeInContext(OfxImageEffectHandle effect)
{
    OfxPropertySetHandle props;
    OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

    OfxParamSetHandle paramSet;
    stat = gEffectSuite->getParamSet(effect, &paramSet);
    if (stat != kOfxStatOK) {
        return stat;
    }
    for (const InterpParam& param : kParams) {
        stat = gParamSuite->paramDefine(paramSet, param.type, param.name, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        if (param.interp) {
            const OfxStatus set = gPropSuite->propSetString(props, kOfxParamInterpType, 0, param.interp);
            natronTestSetCounter(std::string("ParamInterpType.set.") + param.name, (set == kOfxStatOK) ? 1 : 100 + set);
        }
    }

    return kOfxStatOK;
}

OfxStatus
pluginMain(const char* action,
           const void* handle,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle /*outArgs*/)
{
    OfxImageEffectHandle effect = static_cast<OfxImageEffectHandle>( const_cast<void*>(handle) );

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = static_cast<const OfxPropertySuiteV1*>( gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1) );
        gEffectSuite = static_cast<const OfxImageEffectSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1) );
        gParamSuite = static_cast<const OfxParameterSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1) );

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ParamInterpType");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ParamInterpType", 1, 0, setHost, pluginMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
