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

// Brackets of changes of curves (Curve::beginChanges(), KnobI::beginCurvesChanges(), Param.beginCurvesChanges(),
// #2465, https://github.com/NatronGitHub/Natron/issues/2465): the keyframes set in a bracket are those set one by one,
// with the same derivatives, and the changes of a knob in a bracket are one change. The automatic derivatives of a
// run of Cubic keyframes depend on all its keyframes, so that setting them one by one solved the run again at each
// one (O(n^2) for n keyframes), and each control point that an OpenFX plug-in set in a parametric parameter (e.g. a
// curve sampled from an image, one control point per pixel) called the instance changed action of the parameter and
// refreshed its listeners. The counts below don't depend on the speed of the machine: they are O(1) with the
// brackets, O(n) without.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxParametricParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginParametricSamples "net.natron.test.ParametricSamples"

NATRON_NAMESPACE_USING

namespace {
// An edit of a curve, applied to a curve one by one and in a bracket
typedef std::function<void (Curve&)> CurveEdit;

const KeyframeTypeEnum kTypes[] = {
    eKeyframeTypeCubic, eKeyframeTypeCubic, eKeyframeTypeSmooth, eKeyframeTypeCubic, eKeyframeTypeLinear,
    eKeyframeTypeCubic, eKeyframeTypeCatmullRom, eKeyframeTypeCubic, eKeyframeTypeHorizontal, eKeyframeTypeCubic,
    eKeyframeTypeConstant, eKeyframeTypeCubic, eKeyframeTypeFree, eKeyframeTypeCubic, eKeyframeTypeBroken,
};

// Keyframes of every interpolation, mostly Cubic in long runs, then removals, moves, interpolation and derivative
// changes among them
std::vector<CurveEdit>
curveEdits()
{
    std::vector<CurveEdit> edits;
    const int n = 300;
    for (int i = 0; i < n; ++i) {
        // the keyframes are not set in the order of their times
        const int t = (i * 37) % n;
        const KeyframeTypeEnum type = (i % 7 == 0) ? kTypes[(i / 7) % 15] : eKeyframeTypeCubic;
        edits.push_back([t, type](Curve & c) {
            KeyFrame k( t, std::sin(t * 0.3) * 10., 0.5, -0.25 );
            k.setInterpolation(type);
            ignore_result( c.addKeyFrame(k) );
        });
    }
    for (int i = 0; i < 20; ++i) {
        edits.push_back([i](Curve & c) { c.removeKeyFrameWithIndex( (i * 13) % c.getKeyFramesCount() ); });
        edits.push_back([i](Curve & c) { ignore_result( c.setKeyFrameValueAndTime(1000. + i, i * 0.5, (i * 7) % c.getKeyFramesCount() ) ); });
        edits.push_back([i](Curve & c) { ignore_result( c.setKeyFrameInterpolation(kTypes[i % 15], (i * 11) % c.getKeyFramesCount() ) ); });
        edits.push_back([i](Curve & c) { ignore_result( c.setKeyFrameDerivatives(0.1 * i, -0.2 * i, (i * 5) % c.getKeyFramesCount() ) ); });
    }

    return edits;
}

// the curve after the edits, made one by one, or in a bracket; in the bracket, the curve is read (which refreshes
// its derivatives) every readEvery edits (0: never), and the reads are compared with those of the curve edited one
// by one
void
expectBracketGivesTheSameKeys(bool periodic,
                              int readEvery)
{
    Curve oneByOne;
    Curve bracketed;
    for (Curve * c : { &oneByOne, &bracketed }) {
        if (periodic) {
            c->setXRange(-1., 1200.);
            c->setPeriodic(true);
        }
    }
    const std::vector<CurveEdit> edits = curveEdits();
    bracketed.beginChanges();
    for (std::size_t i = 0; i < edits.size(); ++i) {
        edits[i](oneByOne);
        edits[i](bracketed);
        if ( (readEvery > 0) && (i % readEvery == 0) ) {
            const double t = (i % 290) + 0.25;
            EXPECT_EQ( oneByOne.getValueAt(t), bracketed.getValueAt(t) ) << "edit " << i << " t " << t;
            EXPECT_TRUE( oneByOne.getKeyFrames_mt_safe() == bracketed.getKeyFrames_mt_safe() ) << "edit " << i;
        }
    }
    bracketed.endChanges();
    // the same keyframes, times, values, interpolations and derivatives, exactly
    const KeyFrameSet expected = oneByOne.getKeyFrames_mt_safe();
    const KeyFrameSet keys = bracketed.getKeyFrames_mt_safe();
    ASSERT_EQ( expected.size(), keys.size() );
    KeyFrameSet::const_iterator e = expected.begin();
    for (KeyFrameSet::const_iterator k = keys.begin(); k != keys.end(); ++k, ++e) {
        EXPECT_TRUE(*k == *e) << "t " << k->getTime() << ": " << k->getLeftDerivative() << ' ' << k->getRightDerivative()
                              << " expected " << e->getLeftDerivative() << ' ' << e->getRightDerivative();
    }
}

// A knob holder that counts the calls of its knobChanged handler for each knob, and the values that it reads then
class CurveChangesTestHolder
    : public KnobHolder
{
public:
    CurveChangesTestHolder()
        : KnobHolder( appPTR->getTopLevelInstance() )
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}

    KnobIPtr knob;
    int changes = 0;
    std::vector<int> keysSeen; // the number of keyframes (or control points) of dimension 0 at each change

protected:
    virtual bool onKnobValueChanged(KnobI* k,
                                    ValueChangedReasonEnum /*reason*/,
                                    double /*time*/,
                                    ViewSpec /*view*/,
                                    bool /*originatedFromMainThread*/) OVERRIDE FINAL
    {
        if ( knob && (k == knob.get()) ) {
            ++changes;
            KnobParametric* parametric = dynamic_cast<KnobParametric*>(k);
            int n = 0;
            if (parametric) {
                ignore_result( parametric->getNControlPoints(0, &n) );
            } else {
                n = k->getKeyFramesCount(ViewIdx(0), 0);
            }
            keysSeen.push_back(n);
        }

        return true;
    }
};
} // anonymous namespace

TEST(CurveChanges, BracketGivesTheKeysSetOneByOne)
{
    expectBracketGivesTheSameKeys(false, 0);
}

// a read in the bracket refreshes the derivatives of the changes made before it
TEST(CurveChanges, ReadsInABracketSeeTheChanges)
{
    expectBracketGivesTheSameKeys(false, 17);
}

TEST(CurveChanges, PeriodicCurve)
{
    expectBracketGivesTheSameKeys(true, 0);
    expectBracketGivesTheSameKeys(true, 29);
}

// Curve::setCurveInterpolation() gives the keyframes that setting the interpolation of each keyframe gives
TEST(CurveChanges, CurveInterpolationIsTheInterpolationOfEachKey)
{
    Curve all;
    Curve each;
    for (int t = 0; t < 200; ++t) {
        for (Curve * c : { &all, &each }) {
            ignore_result( c->addKeyFrame( KeyFrame( t, std::cos(t * 0.2) ) ) );
        }
    }
    all.setCurveInterpolation(eKeyframeTypeCubic);
    for (int i = 0; i < each.getKeyFramesCount(); ++i) {
        ignore_result( each.setKeyFrameInterpolation(eKeyframeTypeCubic, i) );
    }
    EXPECT_TRUE( all.getKeyFrames_mt_safe() == each.getKeyFrames_mt_safe() );
}

// Curve::setCurveInterpolation() to an interpolation whose keyframes keep their derivatives (Free, Broken) refreshes
// the derivatives once, before: each keyframe keeps those of the curve before the change, which setting the keyframes
// one by one gives up to rounding (each one keeps the derivatives of the run solved again with those of the keyframes
// before it fixed, which are its solution). None refreshes them before each keyframe: the same keyframes exactly.
TEST(CurveChanges, CurveInterpolationToFreeIsTheInterpolationOfEachKey)
{
    for (KeyframeTypeEnum type : { eKeyframeTypeFree, eKeyframeTypeBroken, eKeyframeTypeNone }) {
        Curve all;
        Curve each;
        for (int t = 0; t < 300; ++t) {
            // runs of Cubic keyframes, between keyframes of the other interpolations
            KeyFrame k( t, std::cos(t * 0.2) * 10. );
            k.setInterpolation( (t % 50 == 0) ? kTypes[(t / 50) % 15] : eKeyframeTypeCubic );
            for (Curve * c : { &all, &each }) {
                ignore_result( c->addKeyFrame(k) );
            }
        }
        all.setCurveInterpolation(type);
        for (int i = 0; i < each.getKeyFramesCount(); ++i) {
            ignore_result( each.setKeyFrameInterpolation(type, i) );
        }
        const KeyFrameSet keys = all.getKeyFrames_mt_safe();
        const KeyFrameSet expected = each.getKeyFrames_mt_safe();
        ASSERT_EQ( expected.size(), keys.size() );
        // the largest difference, in units of the double epsilon relative to the derivative (G50: a few ulp)
        double maxUlp = 0.;
        KeyFrameSet::const_iterator e = expected.begin();
        for (KeyFrameSet::const_iterator k = keys.begin(); k != keys.end(); ++k, ++e) {
            EXPECT_EQ( e->getTime(), k->getTime() );
            EXPECT_EQ( e->getValue(), k->getValue() );
            EXPECT_EQ( e->getInterpolation(), k->getInterpolation() );
            for (std::pair<double, double> d : {
                     std::make_pair( k->getLeftDerivative(), e->getLeftDerivative() ),
                     std::make_pair( k->getRightDerivative(), e->getRightDerivative() )
                 }) {
                const double scale = std::max( 1., std::max( std::abs(d.first), std::abs(d.second) ) );
                maxUlp = std::max( maxUlp, std::abs(d.first - d.second) / (scale * std::numeric_limits<double>::epsilon()) );
            }
        }
        RecordProperty( "maxUlp" + std::to_string( (int)type ), std::to_string(maxUlp) );
        std::cout << "setCurveInterpolation(" << (int)type << "): largest difference " << maxUlp << " ulp" << std::endl;
        if (type == eKeyframeTypeNone) {
            // refreshed before each keyframe, as one by one
            EXPECT_EQ(0., maxUlp);
        } else {
            // G50, a few ulp: 2.2 measured with GCC 14 (x86-64-v2) and clang 19 (x86-64-v3, fused multiply-adds)
            EXPECT_LE(maxUlp, 4.);
        }
    }
}

// Nested brackets: the outermost one refreshes; an end without a bracket doesn't change the curve
TEST(CurveChanges, NestedBrackets)
{
    Curve oneByOne;
    Curve bracketed;
    bracketed.beginChanges();
    bracketed.beginChanges();
    for (int t = 0; t < 50; ++t) {
        for (Curve * c : { &oneByOne, &bracketed }) {
            KeyFrame k( t, (t * 7) % 5 );
            k.setInterpolation(eKeyframeTypeCubic);
            ignore_result( c->addKeyFrame(k) );
        }
    }
    bracketed.endChanges();
    bracketed.endChanges();
    EXPECT_TRUE( oneByOne.getKeyFrames_mt_safe() == bracketed.getKeyFrames_mt_safe() );
    // a copy of a curve in a bracket has its refreshed keyframes
    bracketed.beginChanges();
    KeyFrame k(25., 100.);
    k.setInterpolation(eKeyframeTypeCubic);
    ignore_result( bracketed.addKeyFrame(k) );
    ignore_result( oneByOne.addKeyFrame(k) );
    Curve copy(bracketed);
    EXPECT_TRUE( oneByOne.getKeyFrames_mt_safe() == copy.getKeyFrames_mt_safe() );
    bracketed.endChanges();
    EXPECT_TRUE( oneByOne.getKeyFrames_mt_safe() == bracketed.getKeyFrames_mt_safe() );
}

// The keyframes set on a knob in a bracket are one change, reported at the end of the bracket, which sees all of them
// (without the bracket: one change per keyframe)
TEST(CurveChanges, KnobChangesInABracketAreOneChange)
{
    CurveChangesTestHolder holder;
    holder.initializeKnobsPublic();
    KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 1);
    knob->setName("value");
    holder.knob = knob;
    const int n = 200;
    knob->beginCurvesChanges();
    for (int t = 0; t < n; ++t) {
        knob->setValueAtTime(t, std::sin(t * 0.1), ViewSpec::all(), 0);
        KeyFrame key;
        ignore_result( knob->setInterpolationAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 0, t, eKeyframeTypeCubic, &key) );
    }
    EXPECT_EQ(0, holder.changes);
    EXPECT_TRUE( knob->endCurvesChanges() );
    EXPECT_EQ(1, holder.changes);
    EXPECT_EQ( std::vector<int>(1, n), holder.keysSeen );
    EXPECT_FALSE( knob->endCurvesChanges() ); // no bracket
    // the same keyframes as one by one
    CurveChangesTestHolder other;
    other.initializeKnobsPublic();
    KnobDoublePtr oneByOne = AppManager::createKnob<KnobDouble>(&other, std::string("value"), 1);
    other.knob = oneByOne;
    for (int t = 0; t < n; ++t) {
        oneByOne->setValueAtTime(t, std::sin(t * 0.1), ViewSpec::all(), 0);
        KeyFrame key;
        ignore_result( oneByOne->setInterpolationAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 0, t, eKeyframeTypeCubic, &key) );
    }
    EXPECT_EQ(2 * n, other.changes);
    EXPECT_TRUE( knob->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe() == oneByOne->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe() );
    holder.knob.reset();
    other.knob.reset();
}

// The control points set on a parametric knob in a bracket: one change, and one curveChanged() per curve
TEST(CurveChanges, ParametricChangesInABracketAreOneChange)
{
    CurveChangesTestHolder holder;
    holder.initializeKnobsPublic();
    KnobParametricPtr knob = AppManager::createKnob<KnobParametric>(&holder, std::string("curves"), 2);
    knob->setName("curves");
    holder.knob = knob;
    std::vector<int> curveChanges;
    QObject::connect( knob.get(), &KnobParametric::curveChanged, [&curveChanges](int dimension) { curveChanges.push_back(dimension); } );
    const int n = 300;
    knob->beginCurvesChanges();
    for (int c = 0; c < 2; ++c) {
        ignore_result( knob->deleteAllControlPoints(eValueChangedReasonPluginEdited, c) );
        for (int i = 0; i < n; ++i) {
            ignore_result( knob->addControlPoint(eValueChangedReasonPluginEdited, c, i / (n - 1.), std::sin(i * 0.05 + c), eKeyframeTypeCubic) );
        }
    }
    // the control points are read in the bracket
    int count = 0;
    EXPECT_EQ( eStatusOK, knob->getNControlPoints(1, &count) );
    EXPECT_EQ(n, count);
    EXPECT_EQ(0, holder.changes);
    EXPECT_TRUE( curveChanges.empty() );
    EXPECT_TRUE( knob->endCurvesChanges() );
    EXPECT_EQ(1, holder.changes);
    EXPECT_EQ( std::vector<int>(1, n), holder.keysSeen );
    EXPECT_EQ( std::vector<int>({ 0, 1 }), curveChanges );
    holder.knob.reset();
}

// The control point functions on the descriptor of a parametric parameter, which set its default curves ("it can use the
// suite to set key/value pairs on the descriptor of the param", ofxParametricParam.h): deleting the last point, or all of them, leaves
// a curve without points, to which points can be added again, SetNthControlPoint keeps the points sorted by key, and a
// point with a NaN or an infinite key or value is refused with kOfxStatErrValue. Natron asserted (and read element 0 of
// an empty vector) when a point was added to, or an instance created from, a curve whose points were deleted, kept the
// moved point out of order, let a NaN escape as a C++ exception, and accepted an infinite point that every instance
// then failed to add (#1913).
TEST(CurveChanges, OfxParametricDescriptorControlPoints)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParametricSamples }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParametricSamples);
    ASSERT_TRUE( bool(node) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ParametricSamples.error.descriptor") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ParametricSamples.error.nonFinite") );
    KnobParametricPtr described = std::dynamic_pointer_cast<KnobParametric>( node->getKnobByName("described") );
    ASSERT_TRUE( bool(described) );
    const std::vector<std::vector<std::pair<double, double> > > expected = {
        { { 0.5, 0.25 } },
        { { 0., 0. }, { 0.25, 0.8 }, { 0.5, 0.5 } },
    };
    for (int c = 0; c < 2; ++c) {
        SCOPED_TRACE(c);
        int nControlPoints = 0;
        EXPECT_EQ( eStatusOK, described->getNControlPoints(c, &nControlPoints) );
        std::vector<std::pair<double, double> > points;
        for (int i = 0; i < nControlPoints; ++i) {
            double key, value;
            ASSERT_EQ( eStatusOK, described->getNthControlPoint(c, i, &key, &value) );
            points.push_back( std::make_pair(key, value) );
        }
        EXPECT_EQ(expected[c], points);
    }
}

// The value of curve c of a parametric param at x, through the parametric suite and through the knob, which must agree.
static double
valueAt(const OfxParametricParameterSuiteV1* suite,
        const KnobParametricPtr& knob,
        OFX::Host::Param::Instance* param,
        int c,
        double x)
{
    double ofxValue = -1., knobValue = -2.;

    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetValue(param->getHandle(), c, 0., x, &ofxValue) );
    EXPECT_EQ( eStatusOK, knob->getValue(c, x, &knobValue) );
    EXPECT_EQ(ofxValue, knobValue) << "curve " << c << " at " << x;

    return ofxValue;
}

// A parametric curve without control points is the identity: "The default default value of a parametric curve is to
// be an identity lookup" (ofxParametricParam.h). This holds for an instance whose descriptor set no control point, for
// a curve whose points the plug-in deleted, through the parametric suite (parametricParamGetValue) and through
// KnobParametric::getValue() (the Python API), within the minimum and maximum of the curve (a NaN position stays NaN),
// and a curve with points keeps its values. Natron gave 0 for a curve without points (#1913).
TEST(CurveChanges, OfxParametricEmptyCurveIsIdentity)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParametricSamples }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParametricSamples);
    ASSERT_TRUE( bool(node) );
    ::OfxHost* host = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    const OfxParametricParameterSuiteV1* suite = (const OfxParametricParameterSuiteV1*)host->fetchSuite(host->host, kOfxParametricParameterSuite, 1);
    KnobParametricPtr samples = std::dynamic_pointer_cast<KnobParametric>( node->getKnobByName("samples") );
    KnobParametricPtr described = std::dynamic_pointer_cast<KnobParametric>( node->getKnobByName("described") );
    OFX::Host::Param::Instance* samplesParam = NatronTestPlugin::ofxParam(node, "samples");
    OFX::Host::Param::Instance* describedParam = NatronTestPlugin::ofxParam(node, "described");
    ASSERT_TRUE(suite && samples && described && samplesParam && describedParam);
    const double xs[] = { -0.5, 0., 0.3, 1., 2. };

    // the descriptor of "samples" sets no control point
    for (int c = 0; c < 2; ++c) {
        int n = -1;
        ASSERT_EQ( kOfxStatOK, suite->parametricParamGetNControlPoints(samplesParam->getHandle(), c, 0., &n) );
        ASSERT_EQ(0, n);
        for (double x : xs) {
            EXPECT_EQ( x, valueAt(suite, samples, samplesParam, c, x) ) << "curve " << c;
        }
    }
    // a curve with points: (0, 0), (0.25, 0.8), (0.5, 0.5)
    EXPECT_DOUBLE_EQ( 0.8, valueAt(suite, described, describedParam, 1, 0.25) );
    EXPECT_DOUBLE_EQ( 0.5, valueAt(suite, described, describedParam, 1, 0.5) );
    // the plug-in deletes all its points
    ASSERT_EQ( kOfxStatOK, suite->parametricParamDeleteAllControlPoints(describedParam->getHandle(), 1) );
    for (double x : xs) {
        EXPECT_EQ( x, valueAt(suite, described, describedParam, 1, x) );
    }
    // the default curve has its points back
    described->resetToDefaultValue(1);
    EXPECT_DOUBLE_EQ( 0.8, valueAt(suite, described, describedParam, 1, 0.25) );
    // a NaN position gives NaN, as for a curve with points (not the maximum of the curve), on an unbounded curve and on a
    // bounded one (valueAt() compares the two values, which NaN fails)
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (int bounded = 0; bounded < 2; ++bounded) {
        if (bounded) {
            samples->setMinimumsAndMaximums( { 0., 0. }, { 1., 1. } );
        }
        for (int c = 0; c < 2; ++c) {
            double ofxValue = 0., knobValue = 0.;
            EXPECT_EQ( kOfxStatOK, suite->parametricParamGetValue(samplesParam->getHandle(), c, 0., nan, &ofxValue) );
            EXPECT_EQ( eStatusOK, samples->getValue(c, nan, &knobValue) );
            EXPECT_TRUE( std::isnan(ofxValue) ) << "curve " << c << ", bounded " << bounded << ": " << ofxValue;
            EXPECT_TRUE( std::isnan(knobValue) ) << "curve " << c << ", bounded " << bounded << ": " << knobValue;
        }
    }
    // within the minimum and maximum of each curve (kOfxParamPropMin and kOfxParamPropMax, which
    // OfxParametricInstance::setRange gives to the knob), as for a curve with points: a Y range narrower than the X
    // range, as openfx-misc's HueCorrect sets for sat_thrsh (X in [0, 6], Y in [0, 1])
    samples->setMinimumsAndMaximums( { 0.25, 0. }, { 0.5, 1. } );
    const double clamped[2][5] = {
        { 0.25, 0.25, 0.3, 0.5, 0.5 },
        { 0., 0., 0.3, 1., 1. },
    };
    for (int c = 0; c < 2; ++c) {
        for (int i = 0; i < 5; ++i) {
            EXPECT_EQ( clamped[c][i], valueAt(suite, samples, samplesParam, c, xs[i]) ) << "curve " << c << " at " << xs[i];
        }
    }
}

// An OpenFX plug-in that sets one control point per sample of an image row in its instance changed action, with
// kOfxParamPropEvaluateOnChange = 0 (openfx-misc's Sampler): the parametric parameter has one change, after the
// action (one kOfxActionInstanceChanged for it, instead of one per control point), and the plug-in reads the control
// points that it set during the action.
TEST(CurveChanges, OfxParametricSamplesAreOneChange)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParametricSamples }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParametricSamples);
    ASSERT_TRUE( bool(node) );
    KnobIntPtr count = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName("count") );
    KnobParametricPtr samples = std::dynamic_pointer_cast<KnobParametric>( node->getKnobByName("samples") );
    ASSERT_TRUE(count && samples);
    EXPECT_FALSE( samples->getEvaluateOnChange() );
    const int samplesChanged = NatronTestPlugin::counter("ParametricSamples.instanceChanged.samples");
    const int readBackErrors = NatronTestPlugin::counter("ParametricSamples.error.readBack");
    const int n = 500;
    for (int pass = 0; pass < 2; ++pass) {
        ignore_result( count->setValue(n + pass, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL) );
        EXPECT_EQ( samplesChanged + pass + 1, NatronTestPlugin::counter("ParametricSamples.instanceChanged.samples") ) << "pass " << pass;
    }
    EXPECT_EQ( readBackErrors, NatronTestPlugin::counter("ParametricSamples.error.readBack") );
    // the control points, as set one by one
    CurveChangesTestHolder holder;
    holder.initializeKnobsPublic();
    KnobParametricPtr oneByOne = AppManager::createKnob<KnobParametric>(&holder, std::string("curves"), 2);
    for (int c = 0; c < 2; ++c) {
        int nControlPoints = 0;
        EXPECT_EQ( eStatusOK, samples->getNControlPoints(c, &nControlPoints) );
        EXPECT_EQ(n + 1, nControlPoints);
        for (int i = 0; i < nControlPoints; ++i) {
            double key, value;
            ASSERT_EQ( eStatusOK, samples->getNthControlPoint(c, i, &key, &value) );
            ignore_result( oneByOne->addControlPoint(eValueChangedReasonPluginEdited, c, key, value) );
        }
        EXPECT_TRUE( oneByOne->getParametricCurve(c)->getKeyFrames_mt_safe() == samples->getParametricCurve(c)->getKeyFrames_mt_safe() ) << "curve " << c;
    }
}

// The Python script of a project puts the keyframes, or the control points, of each parameter in one
// "with param.curvesChanges():" block, and loads them as they were saved
TEST(CurveChanges, PythonProjectBracketsTheKeysOfEachParam)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParametricSamples }) ||
         !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    NodePtr samplesNode = NatronTest::createNode(kNatronTestPluginParametricSamples);
    NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE(samplesNode && transform);
    KnobIntPtr count = std::dynamic_pointer_cast<KnobInt>( samplesNode->getKnobByName("count") );
    KnobParametricPtr samples = std::dynamic_pointer_cast<KnobParametric>( samplesNode->getKnobByName("samples") );
    KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName("rotate") );
    ASSERT_TRUE(count && samples && rotate);
    ignore_result( count->setValue(300, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL) );
    rotate->beginCurvesChanges();
    KeyFrame newKey;
    for (int t = 0; t < 200; ++t) {
        rotate->setValueAtTime(t, std::sin(t * 0.3) * 10., ViewSpec::all(), 0);
        ignore_result( rotate->setInterpolationAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 0, t, eKeyframeTypeCubic, &newKey) );
    }
    ignore_result( rotate->endCurvesChanges() );
    std::vector<KeyFrameSet> savedKeys = { samples->getParametricCurve(0)->getKeyFrames_mt_safe(),
                                           samples->getParametricCurve(1)->getKeyFrames_mt_safe(),
                                           rotate->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe()
                                         };
    const std::string samplesName = samplesNode->getScriptName();
    const std::string transformName = transform->getScriptName();
    count.reset();
    samples.reset();
    rotate.reset();
    samplesNode.reset();
    transform.reset();

    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Brackets.py"), &savedPath, eProjectFileFormatPython ) );
    const QString script = QString::fromUtf8( NatronTest::readFile( dir + QString::fromUtf8("Brackets.py") ) );
    // the lines of a parameter, up to its "del param": one bracket, around all its keyframes or control points
    for (const char * paramName : { "samples", "rotate" }) {
        SCOPED_TRACE(paramName);
        const QString start = QString::fromUtf8("lastNode.getParam(\"%1\")").arg( QString::fromUtf8(paramName) );
        const int first = script.indexOf(start);
        const int last = (first < 0) ? -1 : script.indexOf(QString::fromUtf8("del param"), first);
        ASSERT_GE(last, 0) << script.toStdString();
        const QString lines = script.mid(first, last - first);
        const QString with = QString::fromUtf8("with param.curvesChanges():");
        const QString key = QString::fromUtf8( (std::string(paramName) == "samples") ? "param.addControlPoint(" : "param.setValueAtTime(" );
        EXPECT_EQ( 1, lines.count(with) ) << lines.toStdString();
        EXPECT_LT( lines.indexOf(with), lines.indexOf(key) );
        // every keyframe or control point is in the block: one level deeper than the "with" line
        int withIndent = -1;
        int keyLines = 0;
        for ( const QString& line : lines.split( QLatin1Char('\n') ) ) {
            const int indent = line.size() - line.trimmed().size();
            if ( line.trimmed() == with ) {
                withIndent = indent;
            } else if ( line.trimmed().startsWith(key) ) {
                ++keyLines;
                EXPECT_EQ(withIndent + 4, indent) << line.toStdString();
            }
        }
        EXPECT_GT(keyLines, 1);
    }

    // loaded as saved, with one change of the parametric parameter for its control points (and one for those that the
    // plug-in sets when the project sets its count), not one per control point
    const int samplesChanged = NatronTestPlugin::counter("ParametricSamples.instanceChanged.samples");
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Brackets.py") ) );
    EXPECT_LE(NatronTestPlugin::counter("ParametricSamples.instanceChanged.samples") - samplesChanged, 2);
    NodePtr loadedSamples = project->getNodeByName(samplesName);
    NodePtr loadedTransform = project->getNodeByName(transformName);
    ASSERT_TRUE(loadedSamples && loadedTransform);
    samples = std::dynamic_pointer_cast<KnobParametric>( loadedSamples->getKnobByName("samples") );
    rotate = std::dynamic_pointer_cast<KnobDouble>( loadedTransform->getKnobByName("rotate") );
    ASSERT_TRUE(samples && rotate);
    EXPECT_TRUE( savedKeys[0] == samples->getParametricCurve(0)->getKeyFrames_mt_safe() );
    EXPECT_TRUE( savedKeys[1] == samples->getParametricCurve(1)->getKeyFrames_mt_safe() );
    EXPECT_TRUE( savedKeys[2] == rotate->getCurve(ViewIdx(0), 0)->getKeyFrames_mt_safe() );
}

// Param.beginCurvesChanges() and Param.endCurvesChanges() from Python: the Cubic keyframes set in a bracket are those
// set one by one, the control points set on the parametric parameter of a plug-in in a bracket are one change (one
// kOfxActionInstanceChanged), and an end without a bracket raises RuntimeError.
TEST(CurveChanges, PythonBrackets)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParametricSamples }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParametricSamples);
    ASSERT_TRUE( bool(node) );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    const std::string a = app->getAppIDString();
    const int samplesChanged = NatronTestPlugin::counter("ParametricSamples.instanceChanged.samples");
    const std::string script =
        "def natronTestCurveChanges():\n"
        "    import NatronEngine\n"
        "    Cubic = NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeCubic\n"
        "    g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "    try:\n"
        "        one = g.createDoubleParam('natronTestOneByOne', 'One')\n"
        "        bracketed = g.createDoubleParam('natronTestBracketed', 'Bracketed')\n"
        "        for p in (one, bracketed):\n"
        "            if p is bracketed:\n"
        "                p.beginCurvesChanges()\n"
        "            for t in range(150):\n"
        "                p.setValueAtTime((t * 7) % 11, t)\n"
        "                p.setInterpolationAtTime(t, Cubic)\n"
        "            if p is bracketed:\n"
        "                p.endCurvesChanges()\n"
        "        d = [(one.getDerivativeAtTime(t), bracketed.getDerivativeAtTime(t)) for t in range(150)]\n"
        "        assert all(x == y for x, y in d), [t for t in range(150) if d[t][0] != d[t][1]]\n"
        "        try:\n"
        "            bracketed.endCurvesChanges()\n"
        "            raised = False\n"
        "        except RuntimeError:\n"
        "            raised = True\n"
        "        assert raised\n"
        "        samples = " + a + ".getNode('" + node->getScriptName_mt_safe() + "').getParam('samples')\n"
        "        samples.beginCurvesChanges()\n"
        "        for c in range(2):\n"
        "            samples.deleteAllControlPoints(c)\n"
        "            for i in range(100):\n"
        "                samples.addControlPoint(c, i / 99., (i % 3) * 0.5)\n"
        "        assert samples.getNControlPoints(1) == 100\n"
        "        samples.endCurvesChanges()\n"
        // the context manager ends its bracket when its block raises: the change is reported, and no bracket is open
        "        try:\n"
        "            with samples.curvesChanges():\n"
        "                samples.addControlPoint(0, 0.5, 0.25)\n"
        "                raise ValueError('natronTestCurveChanges')\n"
        "        except ValueError:\n"
        "            pass\n"
        "        assert samples.getNControlPoints(0) == 101\n"
        "        try:\n"
        "            samples.endCurvesChanges()\n"
        "            raised = False\n"
        "        except RuntimeError:\n"
        "            raised = True\n"
        "        assert raised\n"
        "    finally:\n"
        "        g.destroy()\n"
        "natronTestCurveChanges()\n"
        "del natronTestCurveChanges\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    // one change for the bracket, one for the context manager
    EXPECT_EQ( samplesChanged + 2, NatronTestPlugin::counter("ParametricSamples.instanceChanged.samples") );
}
