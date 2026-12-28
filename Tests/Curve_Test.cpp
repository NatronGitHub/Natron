/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <QString>
#include <QDir>

#include "Engine/Curve.h"
#include "Engine/Interpolation.h"

NATRON_NAMESPACE_USING

TEST(KeyFrame,
     Basic)
{
    KeyFrame k;

    k.setValue(10.);
    EXPECT_EQ( 10., k.getValue() );
    k.setTime(50.);
    EXPECT_EQ( 50., k.getTime() );
    k.setLeftDerivative(-1.);
    EXPECT_EQ( -1., k.getLeftDerivative() );
    k.setRightDerivative(-2.);
    EXPECT_EQ( -2., k.getRightDerivative() );
    k.setInterpolation(eKeyframeTypeCatmullRom);
    EXPECT_EQ( eKeyframeTypeCatmullRom, k.getInterpolation() );

    KeyFrame k1(10., 20.);
    EXPECT_NE(k, k1);
    EXPECT_TRUE( KeyFrame_compare_time() (k1, k) );
    EXPECT_TRUE( k1.getTime() < k.getTime() );
    k1.setValue(10.);
    k1.setTime(50.);
    k1.setLeftDerivative(-1.);
    k1.setRightDerivative(-2.);
    k1.setInterpolation(eKeyframeTypeCatmullRom);
    EXPECT_EQ(k, k1);
}

TEST(Curve, Basic)
{
    Curve c;

    // empty curve
    EXPECT_FALSE( c.isAnimated() );

    // one keyframe
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(0., 5.) ) );
    EXPECT_EQ( 5., c.getValueAt(0.) );
    EXPECT_EQ( 5., c.getValueAt(10.) );
    EXPECT_EQ( 5., c.getValueAt(-10.) );
    EXPECT_TRUE( c.isAnimated() );

    // two keyframes
    EXPECT_FALSE( c.addKeyFrame( KeyFrame(0., 10.) ) ); // keyframe already exists, replacing it
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(1., 20.) ) );
    EXPECT_EQ( 10., c.getValueAt(0.) );
    EXPECT_EQ( 20., c.getValueAt(1.) );
    EXPECT_EQ( 10., c.getValueAt(-10.) ); // before first keyframe
    EXPECT_EQ( 20., c.getValueAt(10.) ); // after last keyframe
    EXPECT_EQ( 15., c.getValueAt(0.5) ); // middle
    // derivative
    EXPECT_EQ( 10., c.getDerivativeAt(0.) );
    EXPECT_EQ( 10., c.getDerivativeAt(0.5) ); // middle
    EXPECT_EQ( 10., c.getDerivativeAt(0.99) );
    EXPECT_EQ( 0., c.getDerivativeAt(1.) ); // from last keyframe, it's constant

    // integrate
    EXPECT_EQ( 100., c.getIntegrateFromTo(-10., 0.) );
    EXPECT_EQ( 15., c.getIntegrateFromTo(0., 1.) );
    EXPECT_EQ( 200., c.getIntegrateFromTo(1., 11.) );
    EXPECT_EQ( 315., c.getIntegrateFromTo(-10., 11.) );

    KeyFrameSet ks = c.getKeyFrames_mt_safe();

    c.clearKeyFrames();
    // empty curve
    EXPECT_FALSE( c.isAnimated() );

    // two keyframes, constant interpolation
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(0., 10., 0., 0., eKeyframeTypeConstant) ) ); // keyframe already exists, replacing it
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(1., 20., 0., 0., eKeyframeTypeConstant) ) );
    EXPECT_EQ( 10., c.getValueAt(0.) );
    EXPECT_EQ( 20., c.getValueAt(1.) );
    EXPECT_EQ( 10., c.getValueAt(-10.) ); // before first keyframe
    EXPECT_EQ( 20., c.getValueAt(10.) ); // after last keyframe
    EXPECT_EQ( 10., c.getValueAt(0.5) ); // middle
    // derivative
    EXPECT_EQ( 0., c.getDerivativeAt(0.) );
    EXPECT_EQ( 0., c.getDerivativeAt(0.5) ); // middle
    EXPECT_EQ( 0., c.getDerivativeAt(0.99) );
    EXPECT_EQ( 0., c.getDerivativeAt(1.) ); // from last keyframe, it's constant
    // integrate
    EXPECT_EQ( 100., c.getIntegrateFromTo(-10., 0.) );
    EXPECT_EQ( 10., c.getIntegrateFromTo(0., 1.) );
    EXPECT_EQ( 200., c.getIntegrateFromTo(1., 11.) );
    EXPECT_EQ( 310., c.getIntegrateFromTo(-10., 11.) );

    KeyFrame k2(1., 20.);
}

// #1308: a periodic curve is integrated across the ends of its period
TEST(Curve, IntegratePeriodicTriangle)
{
    // a triangle wave of period 6: 0 at 0 (and 6, 12...), 1 at 3
    Curve c;

    c.setXRange(0., 6.);
    c.setPeriodic(true);
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(0., 0., 0., 0., eKeyframeTypeLinear) ) );
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(3., 1., 0., 0., eKeyframeTypeLinear) ) );

    const double eps = 1e-12;
    // within a period
    EXPECT_NEAR( 1.5, c.getIntegrateFromTo(0., 3.), eps );
    EXPECT_NEAR( 1.5, c.getIntegrateFromTo(3., 6.), eps ); // from the last keyframe to the end of the period
    EXPECT_NEAR( 3., c.getIntegrateFromTo(0., 6.), eps );
    EXPECT_NEAR( 0.5, c.getIntegrateFromTo(1., 2.), eps );
    EXPECT_NEAR( 0., c.getIntegrateFromTo(6., 6.), eps );
    // in other periods
    EXPECT_NEAR( 0.5, c.getIntegrateFromTo(7., 8.), eps );
    EXPECT_NEAR( 0.5, c.getIntegrateFromTo(-5., -4.), eps );
    EXPECT_NEAR( 1. / 6., c.getIntegrateFromTo(6., 7.), eps );
    // across the end of a period
    EXPECT_NEAR( 1. / 3., c.getIntegrateFromTo(5., 7.), eps );
    EXPECT_NEAR( 1. / 12., c.getIntegrateFromTo(-0.5, 0.5), eps );
    EXPECT_NEAR( 3., c.getIntegrateFromTo(2., 8.), eps );
    // several periods
    EXPECT_NEAR( 6., c.getIntegrateFromTo(-6., 6.), eps );
    EXPECT_NEAR( 6. + 1. / 3., c.getIntegrateFromTo(5., 19.), eps );
    EXPECT_NEAR( -6. - 1. / 3., c.getIntegrateFromTo(19., 5.), eps );
}

// #1308: the integral of a periodic curve matches the numerical integral of its values,
// whatever the interpolation, with the first keyframe after the start of the range, and with
// or without a keyframe at the end of the period
TEST(Curve, IntegratePeriodicMatchesValues)
{
    const KeyframeTypeEnum types[] = { eKeyframeTypeSmooth, eKeyframeTypeCubic, eKeyframeTypeCatmullRom, eKeyframeTypeLinear };
    const double windows[][2] = { { -7.3, 15.1 }, { 0.5, 1.5 }, { 5.5, 7.5 }, { 6.9, 7.1 }, { -2., -1. }, { 3., 9. } };

    for (KeyframeTypeEnum type : types) {
        for (int keyAtPeriod = 0; keyAtPeriod < 2; ++keyAtPeriod) {
            Curve c;
            c.setXRange(0., 6.);
            c.setPeriodic(true);
            EXPECT_TRUE( c.addKeyFrame( KeyFrame(1., 0.2, 0., 0., type) ) );
            EXPECT_TRUE( c.addKeyFrame( KeyFrame(2.5, 1., 0., 0., type) ) );
            EXPECT_TRUE( c.addKeyFrame( KeyFrame(4., 0.3, 0., 0., type) ) );
            if (keyAtPeriod) {
                EXPECT_TRUE( c.addKeyFrame( KeyFrame(7., 0.2, 0., 0., type) ) );
            }
            for (const double* w : windows) {
                // midpoint rule
                const int n = 20000;
                const double h = (w[1] - w[0]) / n;
                double expected = 0.;
                for (int i = 0; i < n; ++i) {
                    expected += c.getValueAt(w[0] + (i + 0.5) * h);
                }
                expected *= h;
                const double integral = c.getIntegrateFromTo(w[0], w[1]);
                EXPECT_NEAR(expected, integral, 1e-4) << "type " << (int)type << " keyAtPeriod " << keyAtPeriod << " [" << w[0] << ", " << w[1] << "]";
                EXPECT_NEAR(-expected, c.getIntegrateFromTo(w[1], w[0]), 1e-4);
            }
        }
    }
}

// #1308: the curve editor draws a curve segment by segment with Curve::segmentAt(): for a periodic
// curve, the segment must contain the time brought into the period, and its keyframes (shifted by a
// period at the ends) must be the ones getValueAt() interpolates between.
TEST(Curve, SegmentAtPeriodic)
{
    const double period = 6.;
    const KeyframeTypeEnum types[] = { eKeyframeTypeSmooth, eKeyframeTypeLinear };

    for (KeyframeTypeEnum type : types) {
        for (int keyAtPeriod = 0; keyAtPeriod < 2; ++keyAtPeriod) {
            // the first keyframe is after the start of the X range [0, 6]
            Curve c;
            c.setXRange(0., period);
            c.setPeriodic(true);
            EXPECT_TRUE( c.addKeyFrame( KeyFrame(1., 0.2, 0., 0., type) ) );
            EXPECT_TRUE( c.addKeyFrame( KeyFrame(2.5, 1., 0., 0., type) ) );
            EXPECT_TRUE( c.addKeyFrame( KeyFrame(4., 0.3, 0., 0., type) ) );
            if (keyAtPeriod) {
                EXPECT_TRUE( c.addKeyFrame( KeyFrame(1. + period, 0.2, 0., 0., type) ) );
            }
            const KeyFrameSet keys = c.getKeyFrames_mt_safe();
            for (double x = -13.; x <= 13.; x += 0.125) {
                const Curve::Segment s = Curve::segmentAt(keys, true, 0., period, x);
                // x brought into the period that starts at the first keyframe
                EXPECT_GE(s.t, 1.) << "x=" << x;
                EXPECT_LT(s.t, 1. + period) << "x=" << x;
                EXPECT_NEAR( 0., std::remainder(s.t - x, period), 1e-9 ) << "x=" << x;
                // the segment contains it
                EXPECT_LE(s.tcur, s.t) << "x=" << x;
                EXPECT_LT(s.t, s.tnext) << "x=" << x;
                // and gives the curve's value
                EXPECT_NEAR( c.getValueAt(x),
                             Interpolation::interpolate(s.tcur, s.vcur, s.vcurDerivRight, s.vnextDerivLeft, s.tnext, s.vnext, s.t, s.interp, s.interpNext),
                             1e-9 ) << "x=" << x;
                // the next keyframe, as the curve editor places it (x + (tnext - t)), is a keyframe of the curve
                const double xNext = x + (s.tnext - s.t);
                EXPECT_NEAR( s.vnext, c.getValueAt(xNext), 1e-9 ) << "x=" << x;
                // the keyframe before, too
                const double xPrev = x + (s.tcur - s.t);
                EXPECT_NEAR( s.vcur, c.getValueAt(xPrev), 1e-9 ) << "x=" << x;
            }
        }
    }
}

// The segments of a non-periodic curve are the keyframes around the time, unchanged.
TEST(Curve, SegmentAtNonPeriodic)
{
    Curve c;

    EXPECT_TRUE( c.addKeyFrame( KeyFrame(1., 0.2, 0., 0., eKeyframeTypeLinear) ) );
    EXPECT_TRUE( c.addKeyFrame( KeyFrame(3., 1., 0., 0., eKeyframeTypeLinear) ) );
    const KeyFrameSet keys = c.getKeyFrames_mt_safe();
    const Curve::Segment s = Curve::segmentAt(keys, false, 0., 6., 2.);
    EXPECT_EQ(2., s.t);
    EXPECT_EQ(1., s.tcur);
    EXPECT_EQ(0.2, s.vcur);
    EXPECT_EQ(3., s.tnext);
    EXPECT_EQ(1., s.vnext);
    // a periodic curve with an unbounded X range is not wrapped
    const Curve::Segment u = Curve::segmentAt(keys, true, std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max(), 13.);
    EXPECT_EQ(13., u.t);
    EXPECT_EQ(3., u.tcur);
    // a (void) cast doesn't silence GCC's -Wunused-result (warn_unused_result): keep the result
    EXPECT_THROW( {
        const Curve::Segment empty = Curve::segmentAt(KeyFrameSet(), false, 0., 6., 2.);
        (void)empty;
    }, std::invalid_argument );
}

// The keyframes of the curves of the key order tests: times, values and interpolations, and the derivatives of the
// Free and Broken ones
struct KeyOrderCase
{
    const char* name;
    bool periodic; // on [0, 6]
    std::vector<KeyFrame> keys;
};

static std::vector<KeyOrderCase>
keyOrderCases()
{
    const double times[] = { 0., 1., 2.5, 4., 5.5 };
    const double values[] = { 0., 3., 1., 4., 2. };
    struct Types
    {
        const char* name;
        KeyframeTypeEnum types[5];
    };
    const Types typeSets[] = {
        { "Smooth", { eKeyframeTypeSmooth, eKeyframeTypeSmooth, eKeyframeTypeSmooth, eKeyframeTypeSmooth, eKeyframeTypeSmooth } },
        { "CatmullRom", { eKeyframeTypeCatmullRom, eKeyframeTypeCatmullRom, eKeyframeTypeCatmullRom, eKeyframeTypeCatmullRom, eKeyframeTypeCatmullRom } },
        { "Cubic", { eKeyframeTypeCubic, eKeyframeTypeCubic, eKeyframeTypeCubic, eKeyframeTypeCubic, eKeyframeTypeCubic } },
        { "Linear", { eKeyframeTypeLinear, eKeyframeTypeLinear, eKeyframeTypeLinear, eKeyframeTypeLinear, eKeyframeTypeLinear } },
        { "Mixed", { eKeyframeTypeHorizontal, eKeyframeTypeCubic, eKeyframeTypeLinear, eKeyframeTypeCubic, eKeyframeTypeSmooth } },
        { "CubicFree", { eKeyframeTypeCubic, eKeyframeTypeCubic, eKeyframeTypeFree, eKeyframeTypeCubic, eKeyframeTypeBroken } },
        { "LinearSmooth", { eKeyframeTypeLinear, eKeyframeTypeSmooth, eKeyframeTypeLinear, eKeyframeTypeCatmullRom, eKeyframeTypeConstant } },
    };
    std::vector<KeyOrderCase> cases;

    for (int periodic = 0; periodic < 2; ++periodic) {
        for (const Types& ts : typeSets) {
            KeyOrderCase c;
            c.name = ts.name;
            c.periodic = periodic;
            for (int i = 0; i < 5; ++i) {
                // the derivatives of the Free and Broken keyframes are kept
                c.keys.push_back( KeyFrame(times[i], values[i], 0.5 * i - 1., 0.25 * i, ts.types[i]) );
            }
            cases.push_back(c);
        }
    }
    // a periodic curve with a keyframe at each end of the period, which are the same point (#1267)
    {
        KeyOrderCase c;
        c.name = "CubicKeyAtPeriod";
        c.periodic = true;
        for (double t : { 0., 1.5, 2., 4.5, 6. }) {
            c.keys.push_back( KeyFrame(t, t == 6. ? 0. : std::sin(t), 0., 0., eKeyframeTypeCubic) );
        }
        cases.push_back(c);
    }

    return cases;
}

static void
setUpKeyOrderCurve(const KeyOrderCase& kc,
                   Curve* c)
{
    if (kc.periodic) {
        c->setXRange(0., 6.);
        c->setPeriodic(true);
    }
}

static void
expectSameKeyFrames(const Curve& expected,
                    const Curve& c,
                    const std::string& what)
{
    const KeyFrameSet e = expected.getKeyFrames_mt_safe();
    const KeyFrameSet k = c.getKeyFrames_mt_safe();

    ASSERT_EQ( e.size(), k.size() ) << what;
    for (KeyFrameSet::const_iterator ie = e.begin(), ik = k.begin(); ie != e.end(); ++ie, ++ik) {
        EXPECT_EQ( ie->getTime(), ik->getTime() ) << what;
        EXPECT_EQ( ie->getValue(), ik->getValue() ) << what;
        EXPECT_EQ( ie->getInterpolation(), ik->getInterpolation() ) << what << " at t=" << ie->getTime();
        // the same numbers, not only close ones: the .py export compares them (Engine/NodeGroup.cpp)
        EXPECT_EQ( ie->getLeftDerivative(), ik->getLeftDerivative() ) << what << " at t=" << ie->getTime();
        EXPECT_EQ( ie->getRightDerivative(), ik->getRightDerivative() ) << what << " at t=" << ie->getTime();
    }
}

// #2009, #1940: the derivatives of the keyframes are a function of the keyframes (times, values, interpolations, and
// the derivatives of the Free and Broken ones), not of the order in which they were set: adding a keyframe changed the
// derivatives of its neighbours, but not those of the keyframes that depend on these (the first and last ones, the
// Linear and Cubic ones). Each case sets the same keyframes in every order, changes their interpolations or values in
// every order, or adds and removes another keyframe, and compares with the keyframes set in time order.
TEST(Curve, DerivativesDontDependOnKeyOrder)
{
    for (const KeyOrderCase& kc : keyOrderCases()) {
        const std::string name = std::string(kc.name) + (kc.periodic ? " periodic" : "");
        const std::size_t n = kc.keys.size();
        Curve expected;
        setUpKeyOrderCurve(kc, &expected);
        for (const KeyFrame& k : kc.keys) {
            expected.addKeyFrame(k);
        }
        // recomputing them changes nothing
        {
            Curve c(expected);
            c.refreshAutomaticDerivatives();
            expectSameKeyFrames(expected, c, name + ", refreshed");
        }

        std::vector<std::size_t> order(n);
        for (std::size_t i = 0; i < n; ++i) {
            order[i] = i;
        }
        do {
            std::string orderName;
            for (std::size_t i : order) {
                orderName += std::to_string(i);
            }
            // the keyframes set in this order
            {
                Curve c;
                setUpKeyOrderCurve(kc, &c);
                for (std::size_t i : order) {
                    c.addKeyFrame(kc.keys[i]);
                }
                expectSameKeyFrames(expected, c, name + ", keys set in the order " + orderName);
            }
            // smooth keyframes whose interpolations are set in this order (as a .py project does)
            {
                Curve c;
                setUpKeyOrderCurve(kc, &c);
                for (const KeyFrame& k : kc.keys) {
                    c.addKeyFrame( KeyFrame( k.getTime(), k.getValue() ) );
                }
                for (std::size_t i : order) {
                    const KeyFrame& k = kc.keys[i];
                    c.setKeyFrameInterpolation(k.getInterpolation(), (int)i);
                    if ( (k.getInterpolation() == eKeyframeTypeFree) || (k.getInterpolation() == eKeyframeTypeBroken) ) {
                        c.setKeyFrameDerivatives(k.getLeftDerivative(), k.getRightDerivative(), (int)i);
                    }
                }
                expectSameKeyFrames(expected, c, name + ", interpolations set in the order " + orderName);
            }
            // the values set in this order
            {
                Curve c;
                setUpKeyOrderCurve(kc, &c);
                for (const KeyFrame& k : kc.keys) {
                    KeyFrame zero(k);
                    zero.setValue(0.);
                    c.addKeyFrame(zero);
                }
                for (std::size_t i : order) {
                    c.setKeyFrameValueAndTime(kc.keys[i].getTime(), kc.keys[i].getValue(), (int)i);
                }
                expectSameKeyFrames(expected, c, name + ", values set in the order " + orderName);
            }
        } while ( std::next_permutation( order.begin(), order.end() ) );

        // another keyframe, added then removed, at each position
        for (double t : { -1., 0.5, 3., 5., 7. }) {
            if ( kc.periodic && ( (t < 0.) || (t > 6.) ) ) {
                continue;
            }
            Curve c(expected);
            c.addKeyFrame( KeyFrame(t, 10., 0., 0., eKeyframeTypeSmooth) );
            c.removeKeyFrameWithTime(t);
            expectSameKeyFrames(expected, c, name + ", a keyframe added and removed at t=" + std::to_string(t));
        }
    }
}

// #2009: the example of the issue (setValueAtTime(value, time) in two orders). The derivatives of a Smooth keyframe at
// an end of the curve are those of a curve without curvature there, with the derivative of its neighbour, as in the
// reference host: the first keyframe's right derivative is 3/2 the slope to its neighbour (whose derivative is 0, it is
// a minimum), and so is the last keyframe's left derivative.
TEST(Curve, SmoothEndsOfIssue2009)
{
    const double times[] = { 1., 2., 30. };
    const double values[] = { 0.1, -1., 3.14 };
    const int orders[][3] = { { 0, 1, 2 }, { 1, 2, 0 }, { 2, 0, 1 } };

    for (const int* order : orders) {
        Curve c;
        for (int i = 0; i < 3; ++i) {
            c.addKeyFrame( KeyFrame(times[order[i]], values[order[i]]) );
        }
        KeyFrame first, middle, last;
        ASSERT_TRUE( c.getKeyFrameWithIndex(0, &first) );
        ASSERT_TRUE( c.getKeyFrameWithIndex(1, &middle) );
        ASSERT_TRUE( c.getKeyFrameWithIndex(2, &last) );
        EXPECT_NEAR(1.5 * (-1. - 0.1) / (2. - 1.), first.getRightDerivative(), 1e-12) << order[0] << order[1] << order[2];
        EXPECT_EQ( 0., middle.getLeftDerivative() );
        EXPECT_EQ( 0., middle.getRightDerivative() );
        EXPECT_NEAR(1.5 * ( 3.14 - (-1.) ) / (30. - 2.), last.getLeftDerivative(), 1e-12) << order[0] << order[1] << order[2];
    }
}

// The second derivative of the Hermite segment between keyframes k0 and k1 at k0 (atEnd false) or at k1 (atEnd true)
static double
segmentCurvature(double t0,
                 double v0,
                 double d0,
                 double t1,
                 double v1,
                 double d1,
                 bool atEnd)
{
    const double h = t1 - t0;
    const double slope = (v1 - v0) / h;

    return atEnd ? (2. * d0 + 4. * d1 - 6. * slope) / h : (6. * slope - 4. * d0 - 2. * d1) / h;
}

// Cubic interpolation (functional): the curve is a cubic spline, with a continuous second derivative at every Cubic
// keyframe and none at the ends (a natural spline), as in the reference host, which gives these derivatives for these
// keyframes (#1940: each Cubic keyframe ignored the derivative of the next one).
TEST(Curve, CubicIsNaturalSpline)
{
    const double times[] = { 0., 3., 10., 12., 20., 27. };
    const double values[] = { 0., 5., 4., 8., 1., 2. };
    const double derivatives[] = { 2.15242365, 0.69515271, 1.581422, 1.61242224, -1.07491038, 0.75174091 };
    const int n = 6;
    Curve c;

    for (int i = n - 1; i >= 0; --i) {
        c.addKeyFrame( KeyFrame(times[i], values[i], 0., 0., eKeyframeTypeCubic) );
    }
    std::vector<KeyFrame> k(n);
    for (int i = 0; i < n; ++i) {
        ASSERT_TRUE( c.getKeyFrameWithIndex(i, &k[i]) );
        EXPECT_NEAR(derivatives[i], k[i].getLeftDerivative(), 1e-7) << "t=" << times[i];
        EXPECT_NEAR(derivatives[i], k[i].getRightDerivative(), 1e-7) << "t=" << times[i];
    }
    for (int i = 0; i + 1 < n; ++i) {
        const double atStart = segmentCurvature(times[i], values[i], k[i].getRightDerivative(), times[i + 1], values[i + 1], k[i + 1].getLeftDerivative(), false);
        const double atEnd = segmentCurvature(times[i], values[i], k[i].getRightDerivative(), times[i + 1], values[i + 1], k[i + 1].getLeftDerivative(), true);
        if (i == 0) {
            EXPECT_NEAR(0., atStart, 1e-12);
        } else {
            const double before = segmentCurvature(times[i - 1], values[i - 1], k[i - 1].getRightDerivative(), times[i], values[i], k[i].getLeftDerivative(), true);
            EXPECT_NEAR(before, atStart, 1e-12) << "t=" << times[i];
        }
        if (i + 2 == n) {
            EXPECT_NEAR(0., atEnd, 1e-12);
        }
    }
    // the derivative d of a middle keyframe solves the equation of a continuous second derivative there, given its
    // neighbours' derivatives dprev and dnext (#1940: it ignored the derivative of the next keyframe):
    //   dprev / hprev + 2 d (1 / hprev + 1 / hnext) + dnext / hnext = 3 ((v - vprev) / hprev^2 + (vnext - v) / hnext^2)
    for (int i = 2; i + 2 < n; ++i) {
        const double hprev = times[i] - times[i - 1];
        const double hnext = times[i + 1] - times[i];
        const double d = ( 3. * ( (values[i] - values[i - 1]) / (hprev * hprev) + (values[i + 1] - values[i]) / (hnext * hnext) ) -
                           k[i - 1].getRightDerivative() / hprev - k[i + 1].getLeftDerivative() / hnext ) / ( 2. * (1. / hprev + 1. / hnext) );
        EXPECT_NEAR(k[i].getLeftDerivative(), d, 1e-12) << "t=" << times[i];
        EXPECT_NEAR(k[i].getRightDerivative(), d, 1e-12) << "t=" << times[i];
    }
    // Interpolation::autoComputeDerivatives() leaves such a keyframe to Curve, which solves the run of them at once
    double left, right;
    EXPECT_THROW( Interpolation::autoComputeDerivatives(eKeyframeTypeCubic, eKeyframeTypeCubic, eKeyframeTypeCubic,
                                                        0., 0., 1., 1., 2., 0., 0., 0., &left, &right), std::runtime_error );
}

// A Horizontal keyframe at an end of a curve has a zero derivative (#1050), and its neighbours use it: next to Cubic
// keyframes, the curve is the cubic spline with that derivative (a continuous second derivative at the second
// keyframe), as in the reference host, which gives these derivatives. It was seen as a keyframe without curvature,
// as the other end keyframes are (review of #2462).
TEST(Curve, HorizontalEndIsClamped)
{
    const double times[] = { 0., 4., 10., 15. };
    const double values[] = { 0., 5., 3., 8. };
    const double derivatives[] = { 0., 0.93194444, -0.03472222, 1.51736111 };
    const int n = 4;
    Curve c;

    for (int i = 0; i < n; ++i) {
        c.addKeyFrame( KeyFrame(times[i], values[i], 0., 0., i == 0 ? eKeyframeTypeHorizontal : eKeyframeTypeCubic) );
    }
    std::vector<KeyFrame> k(n);
    for (int i = 0; i < n; ++i) {
        ASSERT_TRUE( c.getKeyFrameWithIndex(i, &k[i]) );
        EXPECT_NEAR(derivatives[i], k[i].getLeftDerivative(), 1e-7) << "t=" << times[i];
        EXPECT_NEAR(derivatives[i], k[i].getRightDerivative(), 1e-7) << "t=" << times[i];
    }
    const double before = segmentCurvature(times[0], values[0], k[0].getRightDerivative(), times[1], values[1], k[1].getLeftDerivative(), true);
    const double after = segmentCurvature(times[1], values[1], k[1].getRightDerivative(), times[2], values[2], k[2].getLeftDerivative(), false);
    EXPECT_NEAR(before, after, 1e-12);
}

// #2009: an edit recomputes only the derivatives that it can change (Curve::refreshAutomaticDerivatives_internal(tmin,
// tmax): the keyframes around it, and the whole Cubic runs among them), which must give exactly the derivatives that
// recomputing all of them gives. Random edits (add, remove, move, change the value, the interpolation or the
// derivatives of a Free keyframe) of random curves, periodic or not, compared after each edit.
TEST(Curve, LocalRefreshEqualsFullRefresh)
{
    const KeyframeTypeEnum types[] = {
        eKeyframeTypeSmooth, eKeyframeTypeCatmullRom, eKeyframeTypeCubic, eKeyframeTypeLinear, eKeyframeTypeHorizontal,
        eKeyframeTypeConstant, eKeyframeTypeFree, eKeyframeTypeBroken, eKeyframeTypeCubic, eKeyframeTypeCubic
    };
    const int nTypes = sizeof(types) / sizeof(types[0]);
    std::mt19937 rng(2009);
    std::uniform_real_distribution<double> value(-5., 5.);
    std::uniform_int_distribution<int> type(0, nTypes - 1);

    for (int periodic = 0; periodic < 2; ++periodic) {
        for (int run = 0; run < 20; ++run) {
            Curve c;
            if (periodic) {
                c.setXRange(0., 60.);
                c.setPeriodic(true);
            }
            std::uniform_int_distribution<int> time(0, 60);
            for (int i = 0; i < 25; ++i) {
                c.addKeyFrame( KeyFrame( time(rng), value(rng), value(rng), value(rng), types[type(rng)] ) );
            }
            for (int edit = 0; edit < 100; ++edit) {
                const int n = c.getKeyFramesCount();
                std::uniform_int_distribution<int> index(0, n - 1);
                const int what = std::uniform_int_distribution<int>(0, 5)(rng);
                const int i = index(rng);
                KeyFrame k;
                ASSERT_TRUE( c.getKeyFrameWithIndex(i, &k) );
                switch (what) {
                case 0:
                    c.addKeyFrame( KeyFrame( time(rng) + 0.5, value(rng), value(rng), value(rng), types[type(rng)] ) );
                    break;
                case 1:
                    if (n > 2) {
                        c.removeKeyFrameWithIndex(i);
                    }
                    break;
                case 2:
                    // a move, possibly over other keyframes (onto one: it replaces it)
                    c.setKeyFrameValueAndTime(time(rng) + 0.25, k.getValue(), i);
                    break;
                case 3:
                    c.setKeyFrameValueAndTime(k.getTime(), value(rng), i);
                    break;
                case 4:
                    c.setKeyFrameInterpolation(types[type(rng)], i);
                    break;
                default:
                    c.setKeyFrameInterpolation(eKeyframeTypeFree, i);
                    c.setKeyFrameDerivatives(value(rng), value(rng), i);
                    break;
                }
                Curve full(c);
                full.refreshAutomaticDerivatives();
                expectSameKeyFrames(full, c, std::string(periodic ? "periodic" : "not periodic") + " run " + std::to_string(run) +
                                    " edit " + std::to_string(edit) + " (" + std::to_string(what) + ")");
                if ( ::testing::Test::HasFailure() ) {
                    return;
                }
            }
        }
    }
}

// #1940: a periodic Cubic curve is a periodic cubic spline: a continuous derivative and second derivative at every
// keyframe, across the period boundary too, with or without a keyframe one period after the first one (the same point).
// Each Cubic keyframe was computed alone, from the derivative of its previous keyframe at that time.
TEST(Curve, PeriodicCubicIsPeriodicSpline)
{
    const double period = 6.;
    const double times[] = { 0.5, 1.5, 2., 4.5 };
    const int n = 4;

    for (int keyAtPeriod = 0; keyAtPeriod < 2; ++keyAtPeriod) {
        Curve c;
        c.setXRange(0., period);
        c.setPeriodic(true);
        for (int i = n - 1; i >= 0; --i) {
            c.addKeyFrame( KeyFrame(times[i], std::sin(times[i]), 0., 0., eKeyframeTypeCubic) );
        }
        if (keyAtPeriod) {
            c.addKeyFrame( KeyFrame(times[0] + period, std::sin(times[0]), 0., 0., eKeyframeTypeCubic) );
        }
        std::vector<KeyFrame> k(n + keyAtPeriod);
        for (int i = 0; i < n + keyAtPeriod; ++i) {
            ASSERT_TRUE( c.getKeyFrameWithIndex(i, &k[i]) );
            EXPECT_EQ( k[i].getLeftDerivative(), k[i].getRightDerivative() ) << "t=" << k[i].getTime();
        }
        if (keyAtPeriod) {
            // the same point
            EXPECT_NEAR( k[0].getLeftDerivative(), k[n].getLeftDerivative(), 1e-12 );
        }
        // the segments of a period, the last one up to the first keyframe one period later
        for (int i = 0; i < n; ++i) {
            const int j = (i + 1) % n;
            const double tj = (j == 0) ? times[0] + period : times[j];
            const int prev = (i + n - 1) % n;
            const double tprev = (i == 0) ? times[prev] - period : times[prev];
            const double atStart = segmentCurvature(times[i], k[i].getValue(), k[i].getRightDerivative(), tj, k[j].getValue(), k[j].getLeftDerivative(), false);
            const double before = segmentCurvature(tprev, k[prev].getValue(), k[prev].getRightDerivative(), times[i], k[i].getValue(), k[i].getLeftDerivative(), true);
            EXPECT_NEAR(before, atStart, 1e-12) << "keyAtPeriod " << keyAtPeriod << " t=" << times[i];
        }
        // the values repeat, and are those of the curve without the keyframe at the period
        if (keyAtPeriod) {
            Curve c2;
            c2.setXRange(0., period);
            c2.setPeriodic(true);
            for (int i = 0; i < n; ++i) {
                c2.addKeyFrame( KeyFrame(times[i], std::sin(times[i]), 0., 0., eKeyframeTypeCubic) );
            }
            for (double x = -6.; x <= 12.; x += 0.125) {
                EXPECT_NEAR( c2.getValueAt(x), c.getValueAt(x), 1e-12 ) << "x=" << x;
                EXPECT_NEAR( c.getValueAt(x), c.getValueAt(x + period), 1e-12 ) << "x=" << x;
            }
        }
    }
}
