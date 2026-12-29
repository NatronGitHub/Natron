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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

// Degenerate inputs that used to produce NaN or infinity.
// Finiteness is checked with MathUtils::isFinite(), which tests the bits, so that
// these tests also work when the code is compiled with -ffast-math, where
// std::isnan() and std::isfinite() are folded to constants.

#include "Global/Macros.h"

#include <clocale>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "Global/MathUtils.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/Curve.h"
#include "Engine/CurveSerialization.h"
#include "Engine/Format.h"
#include "Engine/Interpolation.h"
// for the std::map, std::list, std::vector and std::string members of KnobSerialization
#include <boost/serialization/list.hpp>
#include <boost/serialization/map.hpp>
#include <boost/serialization/string.hpp>
#include <boost/serialization/vector.hpp>
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Lut.h"
#include "Engine/RectD.h"
#include "Engine/RectI.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"
#include "Gui/ZoomContext.h"
#include "NaNGuards_FastMath.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

static void
expectFiniteDerivatives(const Curve& c)
{
    KeyFrameSet keys = c.getKeyFrames_mt_safe();
    for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        EXPECT_TRUE( MathUtils::isFinite( it->getLeftDerivative() ) ) << "at x=" << it->getTime();
        EXPECT_TRUE( MathUtils::isFinite( it->getRightDerivative() ) ) << "at x=" << it->getTime();
    }
}

// #1267: a periodic curve (e.g. HueCorrect's) with keyframes at both ends of the period
TEST(NaNGuards, PeriodicCurveKeysAtBothEnds)
{
    const KeyframeTypeEnum types[] = { eKeyframeTypeSmooth, eKeyframeTypeCubic, eKeyframeTypeCatmullRom, eKeyframeTypeLinear, eKeyframeTypeHorizontal };

    for (KeyframeTypeEnum type : types) {
        Curve c;
        c.setXRange(0., 6.);
        c.setPeriodic(true);
        KeyFrame k0(0., 0.5);
        k0.setInterpolation(type);
        KeyFrame k6(6., 0.5);
        k6.setInterpolation(type);
        c.addKeyFrame(k0);
        c.addKeyFrame(k6);
        expectFiniteDerivatives(c);

        const double xs[] = { 0., 1e-9, 3., 5.999, 6., 6. + 1e-9, 12., -6., -1e-9, 1000. };
        for (double x : xs) {
            double v = c.getValueAt(x);
            EXPECT_TRUE( MathUtils::isFinite(v) ) << "type " << (int)type << " x=" << x;
            EXPECT_DOUBLE_EQ(0.5, v) << "type " << (int)type << " x=" << x;
        }
    }
}

TEST(NaNGuards, PeriodicCurveThreeKeys)
{
    const KeyframeTypeEnum types[] = { eKeyframeTypeSmooth, eKeyframeTypeCubic, eKeyframeTypeCatmullRom, eKeyframeTypeLinear };

    for (KeyframeTypeEnum type : types) {
        // with a key at the period
        Curve c;
        c.setXRange(0., 6.);
        c.setPeriodic(true);
        KeyFrame k[3] = { KeyFrame(0., 0.), KeyFrame(3., 1.), KeyFrame(6., 0.) };
        for (int i = 0; i < 3; ++i) {
            k[i].setInterpolation(type);
            c.addKeyFrame(k[i]);
        }
        expectFiniteDerivatives(c);

        // without a key at the period: must give the same curve
        Curve c2;
        c2.setXRange(0., 6.);
        c2.setPeriodic(true);
        for (int i = 0; i < 2; ++i) {
            c2.addKeyFrame(k[i]);
        }
        expectFiniteDerivatives(c2);

        for (double x = -6.; x <= 12.; x += 0.25) {
            double v = c.getValueAt(x);
            double v2 = c2.getValueAt(x);
            EXPECT_TRUE( MathUtils::isFinite(v) ) << "type " << (int)type << " x=" << x;
            EXPECT_TRUE( MathUtils::isFinite(v2) ) << "type " << (int)type << " x=" << x;
            // periodicity
            EXPECT_NEAR(v, c.getValueAt(x + 6.), 1e-9) << "type " << (int)type << " x=" << x;
            EXPECT_NEAR(v2, c2.getValueAt(x + 6.), 1e-9) << "type " << (int)type << " x=" << x;
            // the Cubic derivatives are solved together: the extra key changes nothing (#1940)
            EXPECT_NEAR(v, v2, 1e-9) << "type " << (int)type << " x=" << x;
        }
        EXPECT_DOUBLE_EQ( 0., c.getValueAt(6.) );
        EXPECT_DOUBLE_EQ( 1., c.getValueAt(3.) );
        EXPECT_DOUBLE_EQ( 1., c.getValueAt(9.) );
    }
}

// A curve without an owner and without a Y range is not clamped, and its range is +/-DBL_MAX
TEST(NaNGuards, CurveUnboundedRange)
{
    Curve c;

    c.addKeyFrame( KeyFrame(0., -1e300) );
    c.addKeyFrame( KeyFrame(1., 1e300) );
    Curve::YRange r = c.getCurveYRange();
    EXPECT_EQ(std::numeric_limits<double>::lowest(), r.min);
    EXPECT_EQ(std::numeric_limits<double>::max(), r.max);
    EXPECT_DOUBLE_EQ( -1e300, c.getValueAt(0.) );
    EXPECT_DOUBLE_EQ( 1e300, c.getValueAt(1.) );
    EXPECT_TRUE( MathUtils::isFinite( c.getIntegrateFromTo(0., 1.) ) );
}

TEST(NaNGuards, InterpolationDegenerateSegment)
{
    // zero-width segment
    double v = Interpolation::interpolate(1., 2., 0.5, 0.5, 1., 3., 1., eKeyframeTypeCubic, eKeyframeTypeCubic);
    EXPECT_TRUE( MathUtils::isFinite(v) );
    EXPECT_EQ(2., v);
    // (Interpolation::derive() asserts that currentTime < tnext, so it can't be tested here)
    double i = Interpolation::integrate(1., 2., 0.5, 0.5, 1., 3., 1., 1., eKeyframeTypeCubic, eKeyframeTypeCubic);
    EXPECT_EQ(0., i);

    // coincident previous key
    const KeyframeTypeEnum types[] = { eKeyframeTypeSmooth, eKeyframeTypeCubic, eKeyframeTypeCatmullRom, eKeyframeTypeLinear };
    for (KeyframeTypeEnum type : types) {
        double l, r;
        Interpolation::autoComputeDerivatives(type, type, type,
                                              0., 1.,
                                              0., 1.,
                                              3., 2.,
                                              0., 0.,
                                              &l, &r);
        EXPECT_TRUE( MathUtils::isFinite(l) ) << "type " << (int)type;
        EXPECT_TRUE( MathUtils::isFinite(r) ) << "type " << (int)type;
        // coincident next key
        Interpolation::autoComputeDerivatives(type, type, type,
                                              -3., 2.,
                                              0., 1.,
                                              0., 1.,
                                              0., 0.,
                                              &l, &r);
        EXPECT_TRUE( MathUtils::isFinite(l) ) << "type " << (int)type;
        EXPECT_TRUE( MathUtils::isFinite(r) ) << "type " << (int)type;
    }
}

TEST(NaNGuards, SolveCubicNearTripleRoot)
{
    // (x-1)^2 (x-1-e): the discriminant is slightly negative, and the argument of acos() is close to +/-1
    for (double e = 1e-3; e > 1e-12; e /= 10.) {
        double a = 1., b = 1. + e;
        // (x-a)^2 (x-b) = x^3 - (2a+b) x^2 + (a^2+2ab) x - a^2 b
        double s[3];
        int o[3];
        int n = Interpolation::solveCubic(-a * a * b, a * a + 2 * a * b, -(2 * a + b), 1., s, o);
        EXPECT_GE(n, 1);
        for (int i = 0; i < n; ++i) {
            EXPECT_TRUE( MathUtils::isFinite(s[i]) ) << "e=" << e;
            EXPECT_NEAR(1., s[i], 1e-3) << "e=" << e;
        }
    }
}

static bool
isIdentity(const Transform::Matrix3x3& m)
{
    return m.a == 1. && m.b == 0. && m.c == 0. &&
           m.d == 0. && m.e == 1. && m.f == 0. &&
           m.g == 0. && m.h == 0. && m.i == 1.;
}

TEST(NaNGuards, SingularMatrixInverse)
{
    Transform::Matrix3x3 zero(0., 0., 0., 0., 0., 0., 0., 0., 0.);
    Transform::Matrix3x3 inv = Transform::matInverse(zero);

    EXPECT_TRUE( isIdentity(inv) );

    // a zero scale is not invertible
    inv = Transform::matInverseTransformCanonical(1., 2., 0., 1., 0.1, 0.2, false, 0.3, 4., 5.);
    EXPECT_TRUE( isIdentity(inv) );

    // non-degenerate inputs are unchanged
    Transform::Matrix3x3 m = Transform::matTransformCanonical(1., 2., 2., 3., 0.1, 0.2, false, 0.3, 4., 5.);
    inv = Transform::matInverseTransformCanonical(1., 2., 2., 3., 0.1, 0.2, false, 0.3, 4., 5.);
    Transform::Matrix3x3 p = Transform::matMul(m, inv);
    EXPECT_NEAR(1., p.a, 1e-12);
    EXPECT_NEAR(0., p.b, 1e-12);
    EXPECT_NEAR(0., p.c, 1e-12);
    EXPECT_NEAR(0., p.d, 1e-12);
    EXPECT_NEAR(1., p.e, 1e-12);
    EXPECT_NEAR(0., p.f, 1e-12);
    inv = Transform::matInverse(m);
    p = Transform::matMul(m, inv);
    EXPECT_NEAR(1., p.a, 1e-12);
    EXPECT_NEAR(0., p.b, 1e-12);
    EXPECT_NEAR(1., p.e, 1e-12);
    EXPECT_NEAR(1., p.i, 1e-12);
}

TEST(NaNGuards, LutOutOfDomain)
{
    const Color::Lut* bt1886 = Color::LutManager::BT1886Lut();

    EXPECT_EQ( 0.f, bt1886->toColorSpaceFloatFromLinearFloat(-0.5f) );
    EXPECT_EQ( 0.f, bt1886->fromColorSpaceFloatToLinearFloat(-0.5f) );
    EXPECT_FLOAT_EQ( std::pow(0.5f, 1.f / 2.4f), bt1886->toColorSpaceFloatFromLinearFloat(0.5f) );

    const Color::Lut* luts[] = { Color::LutManager::CineonLut(), Color::LutManager::PanalogLut(), Color::LutManager::REDLogLut(), Color::LutManager::ViperLogLut(), Color::LutManager::BT1886Lut() };
    for (const Color::Lut* lut : luts) {
        const float vs[] = { -1e10f, -1.f, -0.5f, -0.05f, -0.01f, 0.f };
        for (float v : vs) {
            EXPECT_TRUE( MathUtils::isFinite( lut->toColorSpaceFloatFromLinearFloat(v) ) ) << lut->getName() << " v=" << v;
        }
        // the 8-bit tables are filled from the whole float range, including negative values
        lut->validate();
        EXPECT_EQ( 0, lut->toColorSpaceUint8FromLinearFloatFast(-1.f) ) << lut->getName();
    }
}

TEST(NaNGuards, FormatPixelAspectRatio)
{
    Format f(0, 0, 10, 10, "f", 0.);

    EXPECT_EQ( 1., f.getPixelAspectRatio() );
    f.setPixelAspectRatio(-2.);
    EXPECT_EQ( 1., f.getPixelAspectRatio() );
    f.setPixelAspectRatio( std::numeric_limits<double>::quiet_NaN() );
    EXPECT_EQ( 1., f.getPixelAspectRatio() );
    f.setPixelAspectRatio(2.);
    EXPECT_EQ( 2., f.getPixelAspectRatio() );
    Format g(RectI(0, 0, 10, 10), 0.);
    EXPECT_EQ( 1., g.getPixelAspectRatio() );
}

TEST(NaNGuards, ZoomContextEmptyArea)
{
    ZoomContext z(0.01, 1024.);

    z.setScreenSize(100., 100.);
    z.fill(0., 10., 0., 10.);
    const double left = z.left();
    const double bottom = z.bottom();
    const double factor = z.factor();
    const double aspect = z.aspectRatio();

    // empty areas are ignored
    z.fill(1., 1., 0., 10.);
    z.fill(0., 10., 2., 2.);
    z.fit(1., 1., 0., 10.);
    z.fit(0., 10., 2., 2.);
    EXPECT_EQ( left, z.left() );
    EXPECT_EQ( bottom, z.bottom() );
    EXPECT_EQ( factor, z.factor() );
    EXPECT_EQ( aspect, z.aspectRatio() );
}

TEST(NaNGuards, MathUtilsIsFinite)
{
    EXPECT_TRUE( MathUtils::isFinite(0.) );
    EXPECT_TRUE( MathUtils::isFinite( std::numeric_limits<double>::max() ) );
    EXPECT_TRUE( MathUtils::isFinite( std::numeric_limits<double>::denorm_min() ) );
    EXPECT_FALSE( MathUtils::isFinite( std::numeric_limits<double>::infinity() ) );
    EXPECT_FALSE( MathUtils::isFinite( -std::numeric_limits<double>::infinity() ) );
    EXPECT_FALSE( MathUtils::isFinite( std::numeric_limits<double>::quiet_NaN() ) );
    EXPECT_TRUE( MathUtils::isFinite( std::numeric_limits<float>::max() ) );
    EXPECT_FALSE( MathUtils::isFinite( std::numeric_limits<float>::infinity() ) );
    EXPECT_FALSE( MathUtils::isFinite( std::numeric_limits<float>::quiet_NaN() ) );
    EXPECT_FALSE( MathUtils::isNaN(0.f) );
    EXPECT_FALSE( MathUtils::isNaN( std::numeric_limits<float>::infinity() ) );
    EXPECT_TRUE( MathUtils::isNaN( std::numeric_limits<float>::quiet_NaN() ) );
    EXPECT_TRUE( MathUtils::isNaN( -std::numeric_limits<float>::quiet_NaN() ) );
}

// Values computed at run time, so that the compiler can't know they are NaN or infinite.
static volatile double gZero = 0.;
static volatile double gBig = std::numeric_limits<double>::max();

// MathUtils::isFinite()/isNaN() called from a TU compiled with -ffast-math (see
// NaNGuards_FastMath.cpp): without the optimization barrier, clang folds them to constants.
TEST(NaNGuards, MathUtilsWithFastMath)
{
    const double zero = gZero;
    const double nanD = zero / zero;
    const double infD = 1. / zero;
    const float nanF = (float)nanD;
    const float infF = (float)infD;

    if ( !NaNGuardsFastMath::compiledWithFastMath() ) {
        std::cout << "note: NaNGuards_FastMath.cpp was not compiled with -ffast-math" << std::endl;
    }
    EXPECT_TRUE( NaNGuardsFastMath::isFiniteD(1.) );
    EXPECT_TRUE( NaNGuardsFastMath::isFiniteD( std::numeric_limits<double>::max() ) );
    EXPECT_FALSE( NaNGuardsFastMath::isFiniteD(nanD) );
    EXPECT_FALSE( NaNGuardsFastMath::isFiniteD(infD) );
    EXPECT_FALSE( NaNGuardsFastMath::isFiniteD(-infD) );
    EXPECT_TRUE( NaNGuardsFastMath::isFiniteF(1.f) );
    EXPECT_FALSE( NaNGuardsFastMath::isFiniteF(nanF) );
    EXPECT_FALSE( NaNGuardsFastMath::isFiniteF(infF) );
    EXPECT_FALSE( NaNGuardsFastMath::isNaNF(1.f) );
    EXPECT_FALSE( NaNGuardsFastMath::isNaNF(infF) );
    EXPECT_TRUE( NaNGuardsFastMath::isNaNF(nanF) );
    const float pix[5] = { 0.f, nanF, 1.f, infF, nanF };
    EXPECT_EQ( 2, NaNGuardsFastMath::countNaN(pix, 5) );
    EXPECT_TRUE( NaNGuardsFastMath::isSumFinite(1., 2.) );
    EXPECT_FALSE( NaNGuardsFastMath::isSumFinite(gBig, gBig) ); // overflows to infinity
}

// With large times, tcur - period rounds to tcur: the search for the previous/next
// keyframe across the period must not run past the end of the keyframes (it crashed).
TEST(NaNGuards, PeriodicCurveHugeTimes)
{
    Curve c;

    c.setXRange(0., 6.);
    c.setPeriodic(true);
    c.addKeyFrame( KeyFrame(1e17, 0.25) );
    c.addKeyFrame( KeyFrame(1e17 + 64, 0.75) );
    c.addKeyFrame( KeyFrame(1e17 + 128, 0.5) );
    expectFiniteDerivatives(c);
    const double xs[] = { 0., 3., 1e17, 1e17 + 32, 1e17 + 64, 1e17 + 1e3 };
    for (double x : xs) {
        EXPECT_TRUE( MathUtils::isFinite( c.getValueAt(x) ) ) << "x=" << x;
    }
}

static std::string
saveCurve(const Curve& c)
{
    std::stringstream ss;
    {
        boost::archive::xml_oarchive oa(ss);
        oa << boost::serialization::make_nvp( "Curve", const_cast<Curve&>(c) );
    }

    return ss.str();
}

static void
loadCurve(const std::string& s,
          Curve* c)
{
    std::stringstream ss(s);
    boost::archive::xml_iarchive ia(ss);

    ia >> boost::serialization::make_nvp("Curve", *c);
}

// Projects saved before the fix for #1267 contain NaN derivatives, which Boost's
// xml_iarchive can't read: they are read as 0, and the derivatives are recomputed.
TEST(NaNGuards, CurveLoadNaNDerivatives)
{
    Curve c;

    c.addKeyFrame( KeyFrame(0., 0.) );
    c.addKeyFrame( KeyFrame(3., 1.) );
    c.addKeyFrame( KeyFrame(6., 0.) );
    const std::string good = saveCurve(c);

    // a normal curve loads unchanged
    {
        Curve c2;
        loadCurve(good, &c2);
        KeyFrameSet k1 = c.getKeyFrames_mt_safe();
        KeyFrameSet k2 = c2.getKeyFrames_mt_safe();
        ASSERT_EQ( k1.size(), k2.size() );
        for (KeyFrameSet::const_iterator i1 = k1.begin(), i2 = k2.begin(); i1 != k1.end(); ++i1, ++i2) {
            EXPECT_EQ( i1->getTime(), i2->getTime() );
            EXPECT_EQ( i1->getValue(), i2->getValue() );
            EXPECT_EQ( i1->getLeftDerivative(), i2->getLeftDerivative() );
            EXPECT_EQ( i1->getRightDerivative(), i2->getRightDerivative() );
        }
    }

    // NaN and infinite derivatives, as written by older versions
    std::string bad = std::regex_replace( good, std::regex("<LeftDerivative>[^<]*</LeftDerivative>"), "<LeftDerivative>nan</LeftDerivative>" );
    bad = std::regex_replace( bad, std::regex("<RightDerivative>[^<]*</RightDerivative>"), "<RightDerivative>-inf</RightDerivative>" );
    ASSERT_NE(good, bad);
    {
        Curve c2;
        ASSERT_NO_THROW( loadCurve(bad, &c2) );
        expectFiniteDerivatives(c2);
        // the automatic derivatives are recomputed
        Curve ref(c);
        ref.refreshAutomaticDerivatives();
        KeyFrameSet k1 = ref.getKeyFrames_mt_safe();
        KeyFrameSet k2 = c2.getKeyFrames_mt_safe();
        ASSERT_EQ( k1.size(), k2.size() );
        for (KeyFrameSet::const_iterator i1 = k1.begin(), i2 = k2.begin(); i1 != k1.end(); ++i1, ++i2) {
            EXPECT_NEAR( i1->getLeftDerivative(), i2->getLeftDerivative(), 1e-12 );
            EXPECT_NEAR( i1->getRightDerivative(), i2->getRightDerivative(), 1e-12 );
        }

        // the curve is usually loaded in a temporary knob of KnobSerialization, which marks it,
        // then cloned into the knob's curve, which recomputes them with its own periodicity
        c2.setMustRefreshDerivatives(); // as KnobSerialization::load() does
        Curve p;
        p.setXRange(0., 6.);
        p.setPeriodic(true);
        p.clone(c2);
        expectFiniteDerivatives(p);
        EXPECT_DOUBLE_EQ( 0., p.getValueAt(6.) );
        EXPECT_DOUBLE_EQ( 1., p.getValueAt(3.) );
    }

#ifdef NDEBUG // KeyFrame asserts that its values are finite
    // NaN values are not written
    {
        KeyFrameSet keys = c.getKeyFrames_mt_safe();
        KeyFrame k = *keys.begin();
        k.setLeftDerivative( gZero / gZero );
        Curve c3;
        c3.setKeyframes(KeyFrameSet{ k }, false);
        const std::string s = saveCurve(c3);
        EXPECT_EQ( std::string::npos, s.find("nan") ) << s;
        Curve c4;
        ASSERT_NO_THROW( loadCurve(s, &c4) );
        expectFiniteDerivatives(c4);
    }
#endif
}

static std::string
setAllKeyValues(const std::string& xml,
                const std::string& tag,
                const std::string& text)
{
    return std::regex_replace( xml, std::regex("<" + tag + ">[^<]*</" + tag + ">"), "<" + tag + ">" + text + "</" + tag + ">" );
}

// Values that aren't finite numbers, as written by older versions or other C runtimes,
// are read as 0 and the automatic derivatives are recomputed.
TEST(NaNGuards, CurveLoadNonNumbers)
{
    Curve c;

    c.addKeyFrame( KeyFrame(0., 0.) );
    c.addKeyFrame( KeyFrame(3., 1.) );
    c.addKeyFrame( KeyFrame(6., 0.) );
    const std::string good = saveCurve(c);
    Curve ref(c);
    ref.refreshAutomaticDerivatives();
    KeyFrameSet kref = ref.getKeyFrames_mt_safe();
    const char* texts[] = { "nan", "-nan", "NaN", "inf", "-inf", "1.#QNAN", "-1.#IND", "1.#INF", "1e999", "", "abc", "1.5x" };
    for (const char* t : texts) {
        std::string bad = setAllKeyValues(good, "LeftDerivative", t);
        bad = setAllKeyValues(bad, "RightDerivative", t);
        Curve c2;
        ASSERT_NO_THROW( loadCurve(bad, &c2) ) << t;
        expectFiniteDerivatives(c2);
        KeyFrameSet k2 = c2.getKeyFrames_mt_safe();
        ASSERT_EQ( kref.size(), k2.size() ) << t;
        for (KeyFrameSet::const_iterator i1 = kref.begin(), i2 = k2.begin(); i1 != kref.end(); ++i1, ++i2) {
            EXPECT_EQ( i1->getValue(), i2->getValue() ) << t;
            EXPECT_NEAR( i1->getLeftDerivative(), i2->getLeftDerivative(), 1e-12 ) << t;
            EXPECT_NEAR( i1->getRightDerivative(), i2->getRightDerivative(), 1e-12 ) << t;
        }
    }
    // a non-number value is read as 0
    {
        Curve c2;
        ASSERT_NO_THROW( loadCurve(setAllKeyValues(good, "Value", "1.#QNAN"), &c2) );
        KeyFrameSet k2 = c2.getKeyFrames_mt_safe();
        for (KeyFrameSet::const_iterator it = k2.begin(); it != k2.end(); ++it) {
            EXPECT_EQ( 0., it->getValue() );
        }
        expectFiniteDerivatives(c2);
    }
}

static Curve
makeFreeCurve()
{
    // Free keys keep their derivatives, so every value is read back as written
    Curve c;
    const double values[][4] = {
        { 0., 556.568, 1. / 3., -2. / 3. },
        { 1., 0.1, 1e-300, -1e300 },
        { 2.5, -1234567.890123, std::numeric_limits<double>::min(), std::numeric_limits<double>::max() },
        { 7., std::numeric_limits<double>::lowest(), -0.1, 3.14159265358979 },
    };
    for (const auto& v : values) {
        KeyFrame k(v[0], v[1], v[2], v[3]);
        k.setInterpolation(eKeyframeTypeFree);
        c.addKeyFrame(k);
    }

    return c;
}

static void
expectSameKeys(const Curve& a,
               const Curve& b)
{
    KeyFrameSet ka = a.getKeyFrames_mt_safe();
    KeyFrameSet kb = b.getKeyFrames_mt_safe();
    ASSERT_EQ( ka.size(), kb.size() );
    for (KeyFrameSet::const_iterator i1 = ka.begin(), i2 = kb.begin(); i1 != ka.end(); ++i1, ++i2) {
        EXPECT_EQ( i1->getTime(), i2->getTime() );
        EXPECT_EQ( i1->getValue(), i2->getValue() );
        EXPECT_EQ( i1->getLeftDerivative(), i2->getLeftDerivative() );
        EXPECT_EQ( i1->getRightDerivative(), i2->getRightDerivative() );
        EXPECT_EQ( i1->getInterpolation(), i2->getInterpolation() );
    }
}

TEST(NaNGuards, CurveLoadExactRoundTrip)
{
    Curve c = makeFreeCurve();
    Curve c2;

    loadCurve(saveCurve(c), &c2);
    expectSameKeys(c, c2);
}

// The values must not depend on the C locale (LC_NUMERIC), which a Python script can
// change with locale.setlocale(): with a comma decimal separator, strtod() stops at
// the '.' of "5.5656800000000001e+02" (556.568, as written by Boost) and returns 5.
TEST(NaNGuards, CurveLoadCommaLocale)
{
    const char* oldLocale = std::setlocale(LC_NUMERIC, NULL);
    const std::string saved = oldLocale ? oldLocale : "C";
    const char* locales[] = { "fr_FR.UTF-8", "de_DE.UTF-8", "fr_FR", "de_DE", "French_France.1252", "German_Germany.1252", "fr_FR.ISO8859-1", "de_DE.ISO8859-1" };
    const char* found = NULL;

    for (const char* l : locales) {
        if ( std::setlocale(LC_NUMERIC, l) && (std::strtod("556.568", NULL) != 556.568) ) {
            found = l;
            break;
        }
    }
    if (!found) {
        std::setlocale( LC_NUMERIC, saved.c_str() );
        NatronTest::skip("no locale with a comma decimal separator");

        return;
    }
    Curve c = makeFreeCurve();
    const std::string xml = saveCurve(c); // written in the "C" locale by the archive
    Curve c2;
    loadCurve(xml, &c2);
    // also parse a value written with nan derivatives, so that parseDouble's failure path is used
    Curve c3;
    loadCurve(setAllKeyValues(xml, "LeftDerivative", "nan"), &c3);
    std::setlocale( LC_NUMERIC, saved.c_str() );
    expectSameKeys(c, c2);
    KeyFrameSet k3 = c3.getKeyFrames_mt_safe();
    ASSERT_EQ( 4u, k3.size() );
    EXPECT_EQ( 556.568, k3.begin()->getValue() ) << found;
}

// The derivatives of a curve loaded with NaN values are recomputed by clone() and
// cloneAndCheckIfChanged() with the target's periodicity, only when the source was marked
// (KnobSerialization::load() marks the curves of its temporary knobs), and the flag is
// never propagated: later clones copy the keys unchanged.
TEST(NaNGuards, CurveCloneRefresh)
{
    Curve c;
    for (int i = 0; i < 3; ++i) {
        KeyFrame k(3. * i, i == 1 ? 1. : 0.);
        k.setInterpolation(eKeyframeTypeLinear);
        c.addKeyFrame(k);
    }
    Curve loaded;
    loadCurve(setAllKeyValues(saveCurve(c), "LeftDerivative", "nan"), &loaded);
    expectFiniteDerivatives(loaded);
    EXPECT_FALSE( loaded.getMustRefreshDerivatives() ); // loading alone doesn't mark the curve

    // an unmarked curve is copied as is (e.g. BezierCP, Roto strokes, which load into a
    // temporary Curve and clone it)
    Curve q;
    q.setXRange(0., 6.);
    q.setPeriodic(true);
    q.clone(loaded);
    expectSameKeys(loaded, q);
    EXPECT_FALSE( q.getMustRefreshDerivatives() );

    // the temporary knob of KnobSerialization: non-periodic, marked
    Curve tmp;
    tmp.clone(loaded);
    tmp.setMustRefreshDerivatives();
    EXPECT_EQ( 0., tmp.getKeyFrames_mt_safe().begin()->getLeftDerivative() );

    // Knob::clone() -> Curve::clone() (Roto, Tracker, Project, Read/Write...): recomputed with
    // the target's periodicity; in a periodic curve, the left derivative of the first key
    // comes from the key at 3 - 6
    Curve real;
    real.setXRange(0., 6.);
    real.setPeriodic(true);
    real.clone(tmp);
    expectFiniteDerivatives(real);
    EXPECT_NEAR( -1. / 3., real.getKeyFrames_mt_safe().begin()->getLeftDerivative(), 1e-12 );
    EXPECT_FALSE( real.getMustRefreshDerivatives() );
    Curve pref(real);
    pref.refreshAutomaticDerivatives();
    expectSameKeys(pref, real);
    // a second clone from that curve leaves the keys bit-identical, and doesn't mark the target
    Curve again;
    again.clone(real); // non-periodic: it would recompute different derivatives
    expectSameKeys(real, again);
    EXPECT_FALSE( again.getMustRefreshDerivatives() );

    // Node::loadKnob() -> cloneAndUpdateGui() -> Curve::cloneAndCheckIfChanged(): the real knob
    // may already have the same keys (e.g. its default curve), it must still be refreshed
    Curve real2;
    real2.setXRange(0., 6.);
    real2.setPeriodic(true);
    real2.setKeyframes(tmp.getKeyFrames_mt_safe(), false);
    EXPECT_TRUE( real2.cloneAndCheckIfChanged(tmp) );
    expectSameKeys(real, real2);
    EXPECT_FALSE( real2.getMustRefreshDerivatives() );
    Curve again2;
    again2.setKeyframes(real2.getKeyFrames_mt_safe(), false);
    EXPECT_FALSE( again2.cloneAndCheckIfChanged(real2) );
    expectSameKeys(real2, again2);
}

static KnobParametricPtr
makeHueCurveKnob()
{
    // like HueCorrect's hue curves: periodic, with the range [0,6]
    KnobParametricPtr k = std::make_shared<KnobParametric>( (KnobHolder*)NULL, std::string("hue"), 1, false );
    k->populate();
    k->setPeriodic(true);
    k->setParametricRange(0., 6.);

    return k;
}

// The whole load path of a parametric knob, as for a project saved with NaN derivatives (#1267):
// the XML is loaded into a temporary knob (KnobSerialization::createKnob()), and restored
// into the real, periodic knob with cloneAndUpdateGui(), as Node::loadKnob() does.
TEST(NaNGuards, ParametricKnobLoadNaNDerivatives)
{
    KnobParametricPtr saved = makeHueCurveKnob();
    CurvePtr savedCurve = saved->getParametricCurve(0);
    for (int i = 0; i < 3; ++i) {
        KeyFrame k(3. * i, i == 1 ? 1. : 0.);
        k.setInterpolation(eKeyframeTypeLinear);
        savedCurve->addKeyFrame(k);
    }
    expectFiniteDerivatives(*savedCurve);
    const double expectedLeft = savedCurve->getKeyFrames_mt_safe().begin()->getLeftDerivative();
    EXPECT_NEAR(-1. / 3., expectedLeft, 1e-12);

    std::stringstream ss;
    {
        KnobSerialization ser(saved);
        boost::archive::xml_oarchive oa(ss);
        oa << boost::serialization::make_nvp("Knob", ser);
    }
    const std::string bad = setAllKeyValues(ss.str(), "LeftDerivative", "nan");
    ASSERT_NE( ss.str(), bad );

    KnobSerialization loaded;
    {
        std::stringstream is(bad);
        boost::archive::xml_iarchive ia(is);
        ASSERT_NO_THROW( ia >> boost::serialization::make_nvp("Knob", loaded) );
    }
    ASSERT_TRUE( loaded.getKnob() != nullptr );

    KnobParametricPtr real = makeHueCurveKnob();
    real->cloneAndUpdateGui( loaded.getKnob().get() );
    EXPECT_TRUE( std::dynamic_pointer_cast<KnobParametric>( loaded.getKnob() )->getParametricCurve(0)->getMustRefreshDerivatives() );
    CurvePtr realCurve = real->getParametricCurve(0);
    EXPECT_FALSE( realCurve->getMustRefreshDerivatives() );
    expectFiniteDerivatives(*realCurve);
    EXPECT_NEAR( expectedLeft, realCurve->getKeyFrames_mt_safe().begin()->getLeftDerivative(), 1e-12 );
    expectSameKeys(*savedCurve, *realCurve);
    EXPECT_DOUBLE_EQ( 0., realCurve->getValueAt(6.) );

    // a second clone from the knob's curve leaves the keys bit-identical
    KnobParametricPtr other = makeHueCurveKnob();
    other->cloneAndUpdateGui( real.get() );
    expectSameKeys( *realCurve, *other->getParametricCurve(0) );
    Curve copy;
    copy.clone(*realCurve);
    expectSameKeys(*realCurve, copy);
}

// A periodic curve without setXRange() has an infinite period: it is not wrapped.
TEST(NaNGuards, PeriodicCurveWithoutRange)
{
    Curve c;

    c.setPeriodic(true);
    c.addKeyFrame( KeyFrame(0., 0.) );
    c.addKeyFrame( KeyFrame(3., 1.) );
    expectFiniteDerivatives(c);
    const double xs[] = { -1e300, -6., 0., 1.5, 3., 6., 1e300 };
    for (double x : xs) {
        EXPECT_TRUE( MathUtils::isFinite( c.getValueAt(x) ) ) << "x=" << x;
    }
}

// The log encodings clamp the argument of log10 to FLT_MIN: inside the domain, the
// result is the same as the formula; outside, it is finite and the curve is monotonic.
TEST(NaNGuards, LogLutDomainClamp)
{
    struct Ref {
        const Color::Lut* lut;
        float (*f)(float);
        float vmin; // the argument of log10 is FLT_MIN at vmin
    };
    const Ref refs[] = {
        { Color::LutManager::CineonLut(),
          [](float v) { return (std::log10( (v + 0.01079775161f) / ( 1.f / (1.f - 0.01079775161f) ) ) / (0.002f / 0.6f) + 685.0f) / 1023.f; },
          -0.01079775161f },
        { Color::LutManager::PanalogLut(),
          [](float v) { return (444.f * std::log10(0.0408f + (1.0f - 0.0408f) * v) + 681.f) / 1023.f; },
          -0.0408f / (1.0f - 0.0408f) },
        { Color::LutManager::REDLogLut(),
          [](float v) { return (float)( (511.f * std::log10(0.01f + (1.0f - 0.01f) * v) + 1023.) / 1023.f ); },
          -0.01f / (1.0f - 0.01f) },
        { Color::LutManager::ViperLogLut(),
          [](float v) { return (500.f * std::log10(v) + 1023.f) / 1023.f; },
          0.f },
    };
    for (const Ref& r : refs) {
        // inside the domain: unchanged
        for (float v = r.vmin + 1e-4f; v < 2.f; v += 0.0137f) {
            EXPECT_EQ( r.f(v), r.lut->toColorSpaceFloatFromLinearFloat(v) ) << r.lut->getName() << " v=" << v;
        }
        // finite and monotonic everywhere
        float prev = r.lut->toColorSpaceFloatFromLinearFloat(-10.f);
        EXPECT_TRUE( MathUtils::isFinite(prev) ) << r.lut->getName();
        for (float v = -10.f; v < 1.f; v += 0.001f) {
            float y = r.lut->toColorSpaceFloatFromLinearFloat(v);
            EXPECT_TRUE( MathUtils::isFinite(y) ) << r.lut->getName() << " v=" << v;
            EXPECT_GE(y, prev) << r.lut->getName() << " v=" << v;
            prev = y;
        }
        for (float v : { r.vmin, std::nextafter(r.vmin, 1.f), std::nextafter(r.vmin, -1.f) }) {
            EXPECT_TRUE( MathUtils::isFinite( r.lut->toColorSpaceFloatFromLinearFloat(v) ) ) << r.lut->getName() << " v=" << v;
        }
    }
}

// Knobs restored with Knob::clone() from a KnobSerialization (TrackMarker::load(),
// RotoDrawableItem::load(), Project, Read/Write...): the animation curve loaded with NaN
// derivatives is recomputed, and the real knob's curve keeps no flag.
TEST(NaNGuards, AnimatedKnobLoadNaNDerivatives)
{
    KnobDoublePtr saved = std::make_shared<KnobDouble>( (KnobHolder*)NULL, std::string("x"), 1, false );
    saved->populate();
    CurvePtr savedCurve = saved->getCurve(ViewIdx(0), 0);
    ASSERT_TRUE(savedCurve != nullptr);
    // Linear keys: their derivatives don't depend on the order in which they are refreshed
    const double kv[3][2] = { { 0., 0. }, { 10., 1. }, { 20., 0.5 } };
    for (const auto& v : kv) {
        KeyFrame k(v[0], v[1]);
        k.setInterpolation(eKeyframeTypeLinear);
        savedCurve->addKeyFrame(k);
    }

    std::stringstream ss;
    {
        KnobSerialization ser(saved);
        boost::archive::xml_oarchive oa(ss);
        oa << boost::serialization::make_nvp("Knob", ser);
    }
    std::string bad = setAllKeyValues(ss.str(), "LeftDerivative", "nan");
    bad = setAllKeyValues(bad, "RightDerivative", "inf");
    ASSERT_NE( ss.str(), bad );

    KnobSerialization loaded;
    {
        std::stringstream is(bad);
        boost::archive::xml_iarchive ia(is);
        ASSERT_NO_THROW( ia >> boost::serialization::make_nvp("Knob", loaded) );
    }
    ASSERT_TRUE( loaded.getKnob() != nullptr );
    EXPECT_TRUE( loaded.getKnob()->getCurve(ViewIdx(0), 0)->getMustRefreshDerivatives() );

    KnobDoublePtr real = std::make_shared<KnobDouble>( (KnobHolder*)NULL, std::string("x"), 1, false );
    real->populate();
    real->clone( loaded.getKnob().get() );
    CurvePtr realCurve = real->getCurve(ViewIdx(0), 0);
    expectFiniteDerivatives(*realCurve);
    expectSameKeys(*savedCurve, *realCurve);
    EXPECT_FALSE( realCurve->getMustRefreshDerivatives() );

    // a second clone from the knob leaves the keys bit-identical
    KnobDoublePtr other = std::make_shared<KnobDouble>( (KnobHolder*)NULL, std::string("x"), 1, false );
    other->populate();
    other->clone( real.get() );
    expectSameKeys( *realCurve, *other->getCurve(ViewIdx(0), 0) );
    EXPECT_FALSE( other->getCurve(ViewIdx(0), 0)->getMustRefreshDerivatives() );
}

// #1308: the perspective divide of a point on (or too close to) the line at infinity has no result,
// instead of an infinity or a NaN
TEST(NaNGuards, PerspectiveDivide)
{
    double x = 7., y = 7.;

    EXPECT_TRUE( Transform::toEuclidean(Transform::Point3D(2., 4., 2.), &x, &y) );
    EXPECT_EQ(1., x);
    EXPECT_EQ(2., y);
    // a negative z is the same point as a positive one (homogeneous coordinates are defined up to a factor)
    EXPECT_TRUE( Transform::toEuclidean(Transform::Point3D(-2., -4., -2.), &x, &y) );
    EXPECT_EQ(1., x);
    EXPECT_EQ(2., y);
    // a small z gives a large, finite point
    EXPECT_TRUE( Transform::toEuclidean(Transform::Point3D(1., -1., 1e-300), &x, &y) );
    EXPECT_TRUE( MathUtils::isFinite(x) && MathUtils::isFinite(y) );
    EXPECT_DOUBLE_EQ(1e300, x);
    EXPECT_DOUBLE_EQ(-1e300, y);
    EXPECT_TRUE( Transform::toEuclidean(Transform::Point3D(1e307, 0., 1.), &x, &y) );
    EXPECT_EQ(1e307, x);

    // no image: *x and *y are unchanged
    const Transform::Point3D noImage[] = {
        Transform::Point3D(1., 1., 0.), // on the line at infinity
        Transform::Point3D(0., 0., 0.), // not a point
        Transform::Point3D(0., 1., -0.),
        Transform::Point3D(1e300, 0., 1e-300), // the quotient overflows
        Transform::Point3D(0., -1e10, std::numeric_limits<double>::denorm_min()),
        Transform::Point3D(std::numeric_limits<double>::max(), 0., 1.),
        Transform::Point3D(std::numeric_limits<double>::quiet_NaN(), 0., 1.),
    };
    for (const Transform::Point3D& p : noImage) {
        x = 7.;
        y = 7.;
        EXPECT_FALSE( Transform::toEuclidean(p, &x, &y) ) << p.x << ' ' << p.y << ' ' << p.z;
        EXPECT_EQ(7., x);
        EXPECT_EQ(7., y);
    }
}

// #1942: a box beyond the range of int (a Roto shape sent close to the line at infinity by a perspective extra matrix)
// is infinite in pixels: the conversion saturates to the infinite flags of OpenFX instead of being undefined.
TEST(NaNGuards, PixelEnclosingSaturates)
{
    const double huge = 1e15;
    const RectI pixels = RectD(-huge, -huge, huge, huge).toPixelEnclosing(0, 1.);
    EXPECT_EQ(kOfxFlagInfiniteMin, pixels.x1);
    EXPECT_EQ(kOfxFlagInfiniteMin, pixels.y1);
    EXPECT_EQ(kOfxFlagInfiniteMax, pixels.x2);
    EXPECT_EQ(kOfxFlagInfiniteMax, pixels.y2);
    // just inside the range, at a mipmap level and with a pixel aspect ratio
    const RectI inRange = RectD(-4e9, 1.5, 4e9, 2.5).toPixelEnclosing(1, 2.);
    EXPECT_EQ(-1000000000, inRange.x1);
    EXPECT_EQ(0, inRange.y1);
    EXPECT_EQ(1000000000, inRange.x2);
    EXPECT_EQ(2, inRange.y2);
    // NaN is infinite
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const RectI nanPixels = RectD(nan, nan, nan, nan).toPixelEnclosing(0, 1.);
    EXPECT_EQ(kOfxFlagInfiniteMin, nanPixels.x1);
    EXPECT_EQ(kOfxFlagInfiniteMax, nanPixels.x2);
}

static BezierCPs
makeSquare()
{
    // a 10x10 square at the origin, with tangents at the control points (straight segments)
    const double xy[4][2] = { { 0., 0. }, { 10., 0. }, { 10., 10. }, { 0., 10. } };
    BezierCPs cps;

    for (int i = 0; i < 4; ++i) {
        BezierCPPtr cp = std::make_shared<BezierCP>();
        cp->setStaticPosition(false, xy[i][0], xy[i][1]);
        cp->setLeftBezierStaticPosition(false, xy[i][0], xy[i][1]);
        cp->setRightBezierStaticPosition(false, xy[i][0], xy[i][1]);
        cps.push_back(cp);
    }

    return cps;
}

// #1308: a perspective transform (e.g. the extra matrix of a Roto shape) that sends a control point to the
// line at infinity, or the control points to both sides of it, gives the shape no finite image: no points and
// no bounding box, instead of infinities, NaNs, or points from the other side of the horizon.
TEST(NaNGuards, BezierPerspectiveDegenerate)
{
    const BezierCPs cps = makeSquare();
    const Transform::Matrix3x3 degenerate[] = {
        Transform::Matrix3x3(1., 0., 0., 0., 1., 0., 0.1, 0., 0.), // z = 0.1 x: (0, 0) and (0, 10) are at infinity
        Transform::Matrix3x3(1., 0., 0., 0., 1., 0., -0.1, 0., 0.5), // z = 0.5 - 0.1 x: x = 10 is on the other side
        Transform::Matrix3x3(1., 0., 0., 0., 1., 0., 0., 0., 0.), // z = 0 everywhere
    };

    for (const Transform::Matrix3x3& m : degenerate) {
        RectD bbox;
        bbox.setupInfinity();
        Bezier::bezierSegmentListBboxUpdate(false, cps, true, false, 0., ViewIdx(0), 0, m, &bbox);
        EXPECT_EQ(std::numeric_limits<double>::max(), bbox.x1); // unchanged
        EXPECT_EQ(std::numeric_limits<double>::lowest(), bbox.x2);

        std::list<std::list<ParametricPoint> > points;
        RectD evalBbox;
        evalBbox.setupInfinity();
        Bezier::deCastelJau(false, false, cps, 0., 0, true, 10, m, &points, NULL, &evalBbox);
        EXPECT_TRUE( points.empty() );
        EXPECT_EQ(std::numeric_limits<double>::max(), evalBbox.x1);
    }
}

// The perspective divide of a shape that is on one side of the line at infinity.
TEST(NaNGuards, BezierPerspective)
{
    const BezierCPs cps = makeSquare();
    // z = 1 + 0.01 x: x = 10 is divided by 1.1; and the same transform with all its coefficients negated
    const Transform::Matrix3x3 matrices[] = {
        Transform::Matrix3x3(1., 0., 0., 0., 1., 0., 0.01, 0., 1.),
        Transform::Matrix3x3(-1., 0., 0., 0., -1., 0., -0.01, 0., -1.),
    };

    for (const Transform::Matrix3x3& m : matrices) {
        RectD bbox;
        bbox.setupInfinity();
        Bezier::bezierSegmentListBboxUpdate(false, cps, true, false, 0., ViewIdx(0), 0, m, &bbox);
        EXPECT_NEAR(0., bbox.x1, 1e-12);
        EXPECT_NEAR(10. / 1.1, bbox.x2, 1e-12);
        EXPECT_NEAR(0., bbox.y1, 1e-12);
        EXPECT_NEAR(10., bbox.y2, 1e-12);

        std::list<ParametricPoint> points;
        Bezier::deCastelJau(false, false, cps, 0., 0, true, 10, m, NULL, &points, NULL);
        EXPECT_FALSE( points.empty() );
        for (const ParametricPoint& p : points) {
            EXPECT_TRUE( MathUtils::isFinite(p.x) && MathUtils::isFinite(p.y) );
            EXPECT_GE(p.x, -1e-12);
            EXPECT_LE(p.x, 10. / 1.1 + 1e-12);
            EXPECT_GE(p.y, -1e-12);
            EXPECT_LE(p.y, 10. + 1e-12);
        }
    }
}
