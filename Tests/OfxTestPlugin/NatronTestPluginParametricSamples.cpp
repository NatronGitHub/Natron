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

// net.natron.test.ParametricSamples (Tests/CurveChanges_Test.cpp): a generator that writes a curve sampled from an
// image into a parametric parameter, as openfx-misc's Sampler does, one control point per sample.
// - "count" (integer): in kOfxActionInstanceChanged for "count", the plug-in removes the control points of the two
//   curves of "samples", then adds "count" control points to each one, at x = i / (count - 1), in a
//   paramEditBegin/paramEditEnd block. After each control point, it reads the number of control points and the
//   control point that it added ("ParametricSamples.error.readBack" counts the differences).
// - "samples" (parametric, 2 curves, kOfxParamPropEvaluateOnChange = 0: the output doesn't depend on it).
// - "described" (parametric, 2 curves, Tests/CurveChanges_Test.cpp OfxParametricDescriptorControlPoints, #1913): its
//   default control points are edited on the descriptor, in kOfxImageEffectActionDescribeInContext ("it can use the suite to set key/value pairs on
//   the descriptor of the param", ofxParametricParam.h): curve 0 gets a point that
//   it deletes, two points that it deletes with DeleteAllControlPoints, then the point (0.5, 0.25); curve 1 gets
//   (0, 0), (0.5, 0.5) and (1, 1), then its last point moves to (0.25, 0.9) with SetNthControlPoint, and (0.25, 0.8)
//   is added, which replaces it ("If a key exists sufficiently close to 'key', then it will be set to the indicated
//   control point", ofxParametricParam.h) if the points stayed sorted. "ParametricSamples.error.descriptor" counts the suite calls that fail.
//   Then it adds and sets points with a NaN or an infinite key or value, which must fail with kOfxStatErrValue and
//   leave the curves as they are ("ParametricSamples.error.nonFinite" counts the calls that return another status).
// It counts its kOfxActionInstanceChanged actions per parameter ("ParametricSamples.instanceChanged.<name>").

#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = nullptr;
const OfxPropertySuiteV1* gPropSuite = nullptr;
const OfxImageEffectSuiteV1* gEffectSuite = nullptr;
const OfxParameterSuiteV1* gParamSuite = nullptr;
const OfxParametricParameterSuiteV1* gParametricSuite = nullptr;

const int kCurves = 2;

// the value of the sample i of a curve
double
sampleValue(int curve,
            int i)
{
    return 0.5 + 0.5 * std::sin(0.05 * i + curve);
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
    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeInteger, "count", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    if (gParamSuite->paramDefine(paramSet, kOfxParamTypeParametric, "samples", &props) != kOfxStatOK) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropParametricDimension, 0, kCurves);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 0, 0.);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 1, 1.);
    gPropSuite->propSetInt(props, kOfxParamPropEvaluateOnChange, 0, 0);

    OfxParamHandle described = nullptr;
    if ( (gParamSuite->paramDefine(paramSet, kOfxParamTypeParametric, "described", &props) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "described", &described, nullptr) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gPropSuite->propSetInt(props, kOfxParamPropParametricDimension, 0, kCurves);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 0, 0.);
    gPropSuite->propSetDouble(props, kOfxParamPropParametricRange, 1, 1.);
    const OfxStatus calls[] = {
        gParametricSuite->parametricParamAddControlPoint(described, 0, 0., 0., 0., false),
        gParametricSuite->parametricParamDeleteControlPoint(described, 0, 0), // the last point: no point left
        gParametricSuite->parametricParamAddControlPoint(described, 0, 0., 0.2, 0.3, false),
        gParametricSuite->parametricParamAddControlPoint(described, 0, 0., 1., 1., false),
        gParametricSuite->parametricParamDeleteAllControlPoints(described, 0),
        gParametricSuite->parametricParamAddControlPoint(described, 0, 0., 0.5, 0.25, false),
        gParametricSuite->parametricParamAddControlPoint(described, 1, 0., 0., 0., false),
        gParametricSuite->parametricParamAddControlPoint(described, 1, 0., 0.5, 0.5, false),
        gParametricSuite->parametricParamAddControlPoint(described, 1, 0., 1., 1., false),
        gParametricSuite->parametricParamSetNthControlPoint(described, 1, 0., 2, 0.25, 0.9, false),
        gParametricSuite->parametricParamAddControlPoint(described, 1, 0., 0.25, 0.8, false),
    };
    for (OfxStatus st : calls) {
        if (st != kOfxStatOK) {
            natronTestIncrementCounter("ParametricSamples.error.descriptor");
        }
    }
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const OfxStatus nonFiniteCalls[] = {
        gParametricSuite->parametricParamAddControlPoint(described, 0, 0., nan, 0.5, false),
        gParametricSuite->parametricParamAddControlPoint(described, 0, 0., 0.75, nan, false),
        gParametricSuite->parametricParamAddControlPoint(described, 1, 0., -inf, 0.5, false),
        gParametricSuite->parametricParamSetNthControlPoint(described, 1, 0., 2, 0.5, inf, false),
        gParametricSuite->parametricParamSetNthControlPoint(described, 1, 0., 0, nan, 0., false),
    };
    for (OfxStatus st : nonFiniteCalls) {
        if (st != kOfxStatErrValue) {
            natronTestIncrementCounter("ParametricSamples.error.nonFinite");
        }
    }

    return kOfxStatOK;
}

OfxStatus
writeSamples(OfxImageEffectHandle effect,
             OfxTime time)
{
    OfxParamSetHandle paramSet = nullptr;
    OfxParamHandle count = nullptr;
    OfxParamHandle samples = nullptr;
    int n = 0;

    if ( (gEffectSuite->getParamSet(effect, &paramSet) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "count", &count, nullptr) != kOfxStatOK) ||
         (gParamSuite->paramGetHandle(paramSet, "samples", &samples, nullptr) != kOfxStatOK) ||
         (gParamSuite->paramGetValue(count, &n) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    gParamSuite->paramEditBegin(paramSet, "sample");
    for (int c = 0; c < kCurves; ++c) {
        gParametricSuite->parametricParamDeleteAllControlPoints(samples, c);
        for (int i = 0; i < n; ++i) {
            const double x = (n > 1) ? i / (n - 1.) : 0.;
            gParametricSuite->parametricParamAddControlPoint(samples, c, time, x, sampleValue(c, i), false);
            int nControlPoints = 0;
            double key = -1.;
            double value = -1.;
            if ( (gParametricSuite->parametricParamGetNControlPoints(samples, c, time, &nControlPoints) != kOfxStatOK) ||
                 (nControlPoints != i + 1) ||
                 (gParametricSuite->parametricParamGetNthControlPoint(samples, c, time, i, &key, &value) != kOfxStatOK) ||
                 (key != x) || ( value != sampleValue(c, i) ) ) {
                natronTestIncrementCounter("ParametricSamples.error.readBack");
            }
        }
    }
    gParamSuite->paramEditEnd(paramSet);

    return kOfxStatOK;
}

OfxStatus
instanceChanged(OfxImageEffectHandle effect,
                OfxPropertySetHandle inArgs)
{
    const char* name = nullptr;
    double time = 0.;

    if ( !inArgs || (gPropSuite->propGetString(inArgs, kOfxPropName, 0, &name) != kOfxStatOK) || !name ||
         (gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    natronTestIncrementCounter(std::string("ParametricSamples.instanceChanged.") + name);
    if (std::strcmp(name, "count") == 0) {
        return writeSamples(effect, time);
    }

    return kOfxStatReplyDefault;
}

OfxStatus
parametricSamplesMain(const char* action,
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
        gParametricSuite = static_cast<const OfxParametricParameterSuiteV1*>( gHost->fetchSuite(gHost->host, kOfxParametricParameterSuite, 1) );

        return (gPropSuite && gEffectSuite && gParamSuite && gParametricSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "ParametricSamplesTest");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGenerator);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        return describeInContext(effect);
    }
    if (std::strcmp(action, kOfxActionInstanceChanged) == 0) {
        return instanceChanged(effect, inArgs);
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

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.ParametricSamples", 1, 0, setHost, parametricSamplesMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
