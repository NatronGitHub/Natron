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

// The range of an OFX parameter that sets no limits (kOfxParamPropMin/Max, kOfxParamPropDisplayMin/Max),
// as the test plug-in net.natron.test.Params (Tests/OfxTestPlugin) defines them. The OFX defaults are
// -DBL_MAX and DBL_MAX for doubles (ofxParam.h), INT_MIN and INT_MAX for integers, and 0 to 1 for the
// display range of colours. Since openfx b193f839 (#218), HostSupport gives exactly -DBL_MAX and DBL_MAX:
// before, it gave -1.79769e+308 and 1.79769e+308 (6 significant digits), which Natron's knobs and curves
// did not see as unbounded (they compare with std::numeric_limits<double>::lowest() and max()).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <climits>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
class OfxParamRangeTest
    : public NatronTestPlugin::ParamsNodeTest
{
protected:
    template <typename KNOB>
    std::shared_ptr<KNOB> knob(const std::string& name) const
    {
        return std::dynamic_pointer_cast<KNOB>( _node->getKnobByName(name) );
    }

    // the property set of a parameter instance, as a plug-in gets it
    OfxPropertySetHandle properties(const std::string& param) const
    {
        OFX::Host::Param::Instance* p = NatronTestPlugin::ofxParam(_node, param);
        OfxPropertySetHandle props = 0;

        if ( !p || (NatronTestPlugin::parameterSuite()->paramGetPropertySet(p->getHandle(), &props) != kOfxStatOK) ) {
            return 0;
        }

        return props;
    }

    // a double property of a parameter instance, read through the property suite, as a plug-in does
    bool doubleProperty(const std::string& param,
                        const char* name,
                        int index,
                        double* value) const
    {
        OfxPropertySetHandle props = properties(param);

        return props && (NatronTestPlugin::propertySuite()->propGetDouble(props, name, index, value) == kOfxStatOK);
    }

    // Sets all the values of a double (or integer, if isInt) property of a parameter instance in one call
    // (propSetDoubleN or propSetIntN), as a plug-in does.
    bool setProperty(const std::string& param,
                     const char* name,
                     const std::vector<double>& values,
                     bool isInt) const
    {
        OfxPropertySetHandle props = properties(param);

        if (!props) {
            return false;
        }
        if (isInt) {
            std::vector<int> ints( values.begin(), values.end() );

            return NatronTestPlugin::propertySuite()->propSetIntN(props, name, (int)ints.size(), &ints[0]) == kOfxStatOK;
        }

        return NatronTestPlugin::propertySuite()->propSetDoubleN(props, name, (int)values.size(), &values[0]) == kOfxStatOK;
    }

    // a double (or integer, if isInt) property of a parameter instance, as a double; NaN if it can't be read
    double property(const std::string& param,
                    const char* name,
                    int index,
                    bool isInt) const
    {
        OfxPropertySetHandle props = properties(param);
        double d = std::numeric_limits<double>::quiet_NaN();
        int i = 0;

        if (!props) {
            return d;
        }
        if (isInt) {
            return NatronTestPlugin::propertySuite()->propGetInt(props, name, index, &i) == kOfxStatOK ? i : d;
        }
        NatronTestPlugin::propertySuite()->propGetDouble(props, name, index, &d);

        return d;
    }

    // A range, and a display range within it, for each of the parameters that share a knob (params, each one
    // on nDims dimensions): parameter p, dimension i has the range [-2(10p+i+1), 2(100p+i+1)] and half of it
    // as its display range, so that every value differs. The plug-in sets them in this order,
    // then sets the range of the first parameter again: each parameter keeps its own range, both in the
    // knob, whose dimensions keep their number, and in its OFX properties. Then the knob's range changes
    // on a dimension of the second parameter (dimension 2 of a rectangle, its size's index 0; dimension 4 of
    // a matrix, its second row's index 1).
    void checkSharedKnobRanges(const std::string& knobName,
                               const std::vector<std::string>& params,
                               int nDims)
    {
        KnobIPtr k = _node->getKnobByName(knobName);
        Knob<int>* isInt = dynamic_cast<Knob<int>*>( k.get() );
        Knob<double>* isDouble = dynamic_cast<Knob<double>*>( k.get() );
        const int nParams = (int)params.size();

        ASSERT_TRUE(isInt || isDouble) << knobName;
        ASSERT_EQ( nParams * nDims, k->getDimension() ) << knobName;
        std::vector<std::vector<double> > mins(nParams), maxs(nParams), dmins(nParams), dmaxs(nParams);
        for (int p = 0; p < nParams; ++p) {
            for (int i = 0; i < nDims; ++i) {
                mins[p].push_back( -2 * (10 * p + i + 1) );
                maxs[p].push_back( 2 * (100 * p + i + 1) );
                dmins[p].push_back(mins[p].back() / 2);
                dmaxs[p].push_back(maxs[p].back() / 2);
            }
        }
        for (int pass = 0; pass < 2; ++pass) {
            for (int p = 0; p < (pass == 0 ? nParams : 1); ++p) {
                // kOfxParamPropMin/Max first: setting them resets the display range (ofxParam.h)
                ASSERT_TRUE( setProperty(params[p], kOfxParamPropMin, mins[p], isInt) ) << params[p];
                ASSERT_TRUE( setProperty(params[p], kOfxParamPropMax, maxs[p], isInt) ) << params[p];
                ASSERT_TRUE( setProperty(params[p], kOfxParamPropDisplayMin, dmins[p], isInt) ) << params[p];
                ASSERT_TRUE( setProperty(params[p], kOfxParamPropDisplayMax, dmaxs[p], isInt) ) << params[p];
            }
        }

        const std::size_t knobDims = k->getDimension();
        if (isInt) {
            ASSERT_EQ( knobDims, isInt->getMinimums().size() ) << knobName;
            ASSERT_EQ( knobDims, isInt->getMaximums().size() ) << knobName;
            ASSERT_EQ( knobDims, isInt->getDisplayMinimums().size() ) << knobName;
            ASSERT_EQ( knobDims, isInt->getDisplayMaximums().size() ) << knobName;
        } else {
            ASSERT_EQ( knobDims, isDouble->getMinimums().size() ) << knobName;
            ASSERT_EQ( knobDims, isDouble->getMaximums().size() ) << knobName;
            ASSERT_EQ( knobDims, isDouble->getDisplayMinimums().size() ) << knobName;
            ASSERT_EQ( knobDims, isDouble->getDisplayMaximums().size() ) << knobName;
        }
        for (int p = 0; p < nParams; ++p) {
            for (int i = 0; i < nDims; ++i) {
                const int dim = p * nDims + i;
                const std::string where = params[p] + "[" + std::to_string(i) + "]";
                if (isInt) {
                    EXPECT_EQ( mins[p][i], isInt->getMinimum(dim) ) << where;
                    EXPECT_EQ( maxs[p][i], isInt->getMaximum(dim) ) << where;
                    EXPECT_EQ( dmins[p][i], isInt->getDisplayMinimum(dim) ) << where;
                    EXPECT_EQ( dmaxs[p][i], isInt->getDisplayMaximum(dim) ) << where;
                    // the value is clamped to the dimension's own range
                    isInt->setValue(100000, ViewSpec::all(), dim);
                    EXPECT_EQ( maxs[p][i], isInt->getValueAtTime(1., dim) ) << where;
                    isInt->setValue(-100000, ViewSpec::all(), dim);
                    EXPECT_EQ( mins[p][i], isInt->getValueAtTime(1., dim) ) << where;
                } else {
                    EXPECT_EQ( mins[p][i], isDouble->getMinimum(dim) ) << where;
                    EXPECT_EQ( maxs[p][i], isDouble->getMaximum(dim) ) << where;
                    EXPECT_EQ( dmins[p][i], isDouble->getDisplayMinimum(dim) ) << where;
                    EXPECT_EQ( dmaxs[p][i], isDouble->getDisplayMaximum(dim) ) << where;
                    isDouble->setValue(1e6, ViewSpec::all(), dim);
                    EXPECT_EQ( maxs[p][i], isDouble->getValueAtTime(1., dim) ) << where;
                    isDouble->setValue(-1e6, ViewSpec::all(), dim);
                    EXPECT_EQ( mins[p][i], isDouble->getValueAtTime(1., dim) ) << where;
                }
                // the OFX properties of the parameter (the knob's changes go back to them) are its own
                EXPECT_EQ( mins[p][i], property(params[p], kOfxParamPropMin, i, isInt) ) << where;
                EXPECT_EQ( maxs[p][i], property(params[p], kOfxParamPropMax, i, isInt) ) << where;
                EXPECT_EQ( dmins[p][i], property(params[p], kOfxParamPropDisplayMin, i, isInt) ) << where;
                EXPECT_EQ( dmaxs[p][i], property(params[p], kOfxParamPropDisplayMax, i, isInt) ) << where;
            }
        }

        // A change of the knob's range (from Python or the GUI) goes to the OFX properties of the parameter
        // that owns the dimension, at its own index, and to no other parameter's.
        const int p = 1, i = nDims - 2, dim = p * nDims + i;
        const double newMin = -1000, newMax = 1000, newDMin = -500, newDMax = 500;
        if (isInt) {
            isInt->setMinimum(static_cast<int>(newMin), dim);
            isInt->setMaximum(static_cast<int>(newMax), dim);
            isInt->setDisplayMinimum(static_cast<int>(newDMin), dim);
            isInt->setDisplayMaximum(static_cast<int>(newDMax), dim);
        } else {
            isDouble->setMinimum(newMin, dim);
            isDouble->setMaximum(newMax, dim);
            isDouble->setDisplayMinimum(newDMin, dim);
            isDouble->setDisplayMaximum(newDMax, dim);
        }
        for (int q = 0; q < nParams; ++q) {
            for (int j = 0; j < nDims; ++j) {
                const bool changed = (q == p) && (j == i);
                const std::string where = "knob change: " + params[q] + "[" + std::to_string(j) + "]";
                EXPECT_EQ( changed ? newMin : mins[q][j], property(params[q], kOfxParamPropMin, j, isInt) ) << where;
                EXPECT_EQ( changed ? newMax : maxs[q][j], property(params[q], kOfxParamPropMax, j, isInt) ) << where;
                EXPECT_EQ( changed ? newDMin : dmins[q][j], property(params[q], kOfxParamPropDisplayMin, j, isInt) ) << where;
                EXPECT_EQ( changed ? newDMax : dmaxs[q][j], property(params[q], kOfxParamPropDisplayMax, j, isInt) ) << where;
            }
        }
    }
};
} // anonymous namespace

// A double parameter without limits: the OFX properties are exactly -DBL_MAX and DBL_MAX, and so are the
// knob's range and display range, so its curve is unbounded.
TEST_F(OfxParamRangeTest, DoubleUnbounded)
{
    if ( skipped() ) {
        return;
    }
    const double lowest = std::numeric_limits<double>::lowest();
    const double highest = std::numeric_limits<double>::max();
    const char* props[] = { kOfxParamPropMin, kOfxParamPropDisplayMin, kOfxParamPropMax, kOfxParamPropDisplayMax };
    for (int i = 0; i < 4; ++i) {
        double v = 0.;
        ASSERT_TRUE( doubleProperty("doubleFrom", props[i], 0, &v) ) << props[i];
        EXPECT_EQ(i < 2 ? lowest : highest, v) << props[i];
    }

    KnobDoublePtr k = knob<KnobDouble>("doubleFrom");
    ASSERT_TRUE(k != NULL);
    EXPECT_EQ( lowest, k->getMinimum(0) );
    EXPECT_EQ( highest, k->getMaximum(0) );
    EXPECT_EQ( lowest, k->getDisplayMinimum(0) );
    EXPECT_EQ( highest, k->getDisplayMaximum(0) );

    CurvePtr curve = k->getCurve(ViewIdx(0), 0);
    ASSERT_TRUE(curve != NULL);
    Curve::YRange r = curve->getCurveYRange();
    EXPECT_EQ(lowest, r.min);
    EXPECT_EQ(highest, r.max);
    r = curve->getCurveDisplayYRange();
    EXPECT_EQ(lowest, r.min);
    EXPECT_EQ(highest, r.max);

    // regression guard (it passed with the old 1.79769e+308 bounds too): a value beyond any slider range
    // is kept, not clamped, and the integral over an unbounded range stays finite. With exact +/-DBL_MAX,
    // Interpolation::integrate_clamp() returns integrate() without solving for the bounds.
    EXPECT_TRUE( curve->addKeyFrame( KeyFrame(0., -1e300) ) );
    EXPECT_TRUE( curve->addKeyFrame( KeyFrame(10., 1e300) ) );
    EXPECT_EQ( -1e300, curve->getValueAt(0.) );
    EXPECT_EQ( 1e300, curve->getValueAt(10.) );
    const double integral = curve->getIntegrateFromTo(0., 10.);
    EXPECT_TRUE( integral == integral ); // not NaN
    EXPECT_NEAR( 0., integral / 1e300, 1e-9 );
}

// The 2D and 3D double parameters, and the colours: each dimension is unbounded, and a colour's display
// range is 0 to 1 (ofxParam.h: "kOfxParamPropDisplayMin ... 0 for colour parameters").
TEST_F(OfxParamRangeTest, MultiDimensional)
{
    if ( skipped() ) {
        return;
    }
    const double lowest = std::numeric_limits<double>::lowest();
    const double highest = std::numeric_limits<double>::max();
    struct Case
    {
        const char* name;
        int dim;
        bool colour;
    };
    const Case cases[] = {
        { "double2DFrom", 2, false },
        { "double3DFrom", 3, false },
        { "rgbFrom", 3, true },
        { "rgbaFrom", 4, true },
    };
    for (std::size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c) {
        std::shared_ptr<KnobDoubleBase> k = std::dynamic_pointer_cast<KnobDoubleBase>( _node->getKnobByName(cases[c].name) );
        ASSERT_TRUE(k != NULL) << cases[c].name;
        ASSERT_EQ( cases[c].dim, k->getDimension() ) << cases[c].name;
        for (int i = 0; i < cases[c].dim; ++i) {
            EXPECT_EQ( lowest, k->getMinimum(i) ) << cases[c].name << "[" << i << "]";
            EXPECT_EQ( highest, k->getMaximum(i) ) << cases[c].name << "[" << i << "]";
            EXPECT_EQ( cases[c].colour ? 0. : lowest, k->getDisplayMinimum(i) ) << cases[c].name << "[" << i << "]";
            EXPECT_EQ( cases[c].colour ? 1. : highest, k->getDisplayMaximum(i) ) << cases[c].name << "[" << i << "]";
        }
    }
}

// A 2D parameter whose descriptor sets a range (0 to 1) but no display range: setting the range resets the
// display range to it, per dimension ("Setting this will also reset kOfxParamPropDisplayMin", ofxParam.h,
// kOfxParamPropMin; HostSupport since openfx#384), so the slider covers the range. Before, the display range
// stayed -DBL_MAX to DBL_MAX, which the GUI (KnobGuiValue::createWidget()) also recognizes as unset.
TEST_F(OfxParamRangeTest, RangeResetsDisplayRange)
{
    if ( skipped() ) {
        return;
    }
    std::shared_ptr<KnobDoubleBase> k = std::dynamic_pointer_cast<KnobDoubleBase>( _node->getKnobByName("double2DRanged") );
    ASSERT_TRUE(k != NULL);
    ASSERT_EQ( 2, k->getDimension() );
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ( 0., k->getMinimum(i) ) << i;
        EXPECT_EQ( 1., k->getMaximum(i) ) << i;
        EXPECT_EQ( 0., k->getDisplayMinimum(i) ) << i;
        EXPECT_EQ( 1., k->getDisplayMaximum(i) ) << i;
        double v = -1.;
        ASSERT_TRUE( doubleProperty("double2DRanged", kOfxParamPropDisplayMin, i, &v) ) << i;
        EXPECT_EQ(0., v) << i;
        ASSERT_TRUE( doubleProperty("double2DRanged", kOfxParamPropDisplayMax, i, &v) ) << i;
        EXPECT_EQ(1., v) << i;
    }
}

// An integer parameter without limits: INT_MIN and INT_MAX.
TEST_F(OfxParamRangeTest, IntUnbounded)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr k = knob<KnobInt>("intFrom");
    ASSERT_TRUE(k != NULL);
    EXPECT_EQ( INT_MIN, k->getMinimum(0) );
    EXPECT_EQ( INT_MAX, k->getMaximum(0) );
    EXPECT_EQ( INT_MIN, k->getDisplayMinimum(0) );
    EXPECT_EQ( INT_MAX, k->getDisplayMaximum(0) );
}

// The position and the size of a Natron rectangle (kNatronOfxParamPropTypeRectangle) are the dimensions 0-1
// and 2-3 of one knob, and the rows of a 3x3 matrix (kNatronOfxParamPropDoubleTypeMatrix3x3) the dimensions
// 0-2, 3-5 and 6-8: the range and display range of each parameter go to its own dimensions (#2077). They
// replaced the knob's whole range with the parameter's 2 (3) values: the last parameter's range went to the
// first dimensions, and clamping a value of the others read past the end of the range.
TEST_F(OfxParamRangeTest, SharedKnobs)
{
    if ( skipped() ) {
        return;
    }
    for (const char* rect : { "intRect", "doubleRect" }) {
        SCOPED_TRACE(rect);
        checkSharedKnobRanges( rect, { std::string(rect) + "_position", std::string(rect) + "_size" }, 2 );
    }
    SCOPED_TRACE("matrix");
    checkSharedKnobRanges( "matrix", { "matrix_row1", "matrix_row2", "matrix_row3" }, 3 );
}

// The default that a plug-in sets on an instance (kOfxParamPropDefault) of a parameter that shares its knob (the
// position or the size of a rectangle, a row of a 3x3 matrix) goes to the parameter's own dimensions: it went to
// the first ones, so a change of the default of a rectangle's size or a matrix's second row overwrote the default of
// the position or the first row (#2111). The first parameters (a position, the first row) are checked too: their 2
// or 3 values went to the right dimensions, but through a setter that asserts that the knob has 2 or 3 dimensions.
TEST_F(OfxParamRangeTest, SharedKnobDefaults)
{
    if ( skipped() ) {
        return;
    }
    struct Shared
    {
        const char* knob;
        const char* param;
        int first, nDims;
        bool isInt;
    };
    const Shared shared[] = {
        { "intRect", "intRect_position", 0, 2, true }, { "intRect", "intRect_size", 2, 2, true },
        { "doubleRect", "doubleRect_position", 0, 2, false }, { "doubleRect", "doubleRect_size", 2, 2, false },
        { "matrix", "matrix_row1", 0, 3, false }, { "matrix", "matrix_row2", 3, 3, false },
        { "matrix", "matrix_row3", 6, 3, false },
    };
    for (const Shared& s : shared) {
        KnobIPtr k = _node->getKnobByName(s.knob);
        Knob<int>* isInt = dynamic_cast<Knob<int>*>( k.get() );
        Knob<double>* isDouble = dynamic_cast<Knob<double>*>( k.get() );
        ASSERT_TRUE( s.isInt ? (isInt != 0) : (isDouble != 0) ) << s.param;
        std::vector<double> before;
        for (int dim = 0; dim < k->getDimension(); ++dim) {
            before.push_back( s.isInt ? isInt->getDefaultValue(dim) : isDouble->getDefaultValue(dim) );
        }
        std::vector<double> def;
        for (int i = 0; i < s.nDims; ++i) {
            def.push_back(10 * (s.first + i) + 7);
        }
        ASSERT_TRUE( setProperty(s.param, kOfxParamPropDefault, def, s.isInt) ) << s.param;
        for (int dim = 0; dim < k->getDimension(); ++dim) {
            const bool own = (dim >= s.first) && (dim < s.first + s.nDims);
            const double expected = own ? def[dim - s.first] : before[dim];
            EXPECT_EQ( expected, s.isInt ? isInt->getDefaultValue(dim) : isDouble->getDefaultValue(dim) ) << s.param << " dimension " << dim;
        }
    }
}

// kOfxParamPropIncrement and kOfxParamPropDigits are "instance (read/write)" (ofxParam.h): a plug-in that sets them on a
// double parameter instance changes the slider's increment and the digits shown, on the parameter's own dimensions of
// its knob (one value for all of them), and a value that isn't valid ("any greater than 0") changes nothing. Natron's
// knobs only got the values of the descriptor: HostSupport didn't tell the host about the instance's changes.
TEST_F(OfxParamRangeTest, IncrementAndDigits)
{
    if ( skipped() ) {
        return;
    }
    struct Case
    {
        const char* knob;
        const char* param;
        int first, nDims;
    };
    const Case cases[] = {
        { "doubleFrom", "doubleFrom", 0, 1 },
        { "double2DFrom", "double2DFrom", 0, 2 },
        { "double3DFrom", "double3DFrom", 0, 3 },
        { "doubleRect", "doubleRect_size", 2, 2 },
        { "matrix", "matrix_row2", 3, 3 },
    };
    for (const Case& c : cases) {
        KnobDoublePtr k = knob<KnobDouble>(c.knob);
        ASSERT_TRUE(k != NULL) << c.knob;
        const std::vector<double> increments = k->getIncrements();
        const std::vector<int> decimals = k->getDecimals();
        ASSERT_EQ( (std::size_t)k->getDimension(), increments.size() ) << c.knob;
        ASSERT_EQ( (std::size_t)k->getDimension(), decimals.size() ) << c.knob;

        ASSERT_TRUE( setProperty(c.param, kOfxParamPropIncrement, { 0.125 }, false) ) << c.param;
        ASSERT_TRUE( setProperty(c.param, kOfxParamPropDigits, { 5 }, true) ) << c.param;
        for (int dim = 0; dim < k->getDimension(); ++dim) {
            const bool own = (dim >= c.first) && (dim < c.first + c.nDims);
            EXPECT_EQ( own ? 0.125 : increments[dim], k->getIncrements()[dim] ) << c.param << " dimension " << dim;
            EXPECT_EQ( own ? 5 : decimals[dim], k->getDecimals()[dim] ) << c.param << " dimension " << dim;
        }

        // not valid: the knob keeps 0.125 and 5
        ASSERT_TRUE( setProperty(c.param, kOfxParamPropIncrement, { 0. }, false) ) << c.param;
        ASSERT_TRUE( setProperty(c.param, kOfxParamPropDigits, { 0 }, true) ) << c.param;
        EXPECT_EQ( 0.125, k->getIncrements()[c.first] ) << c.param;
        EXPECT_EQ( 5, k->getDecimals()[c.first] ) << c.param;
    }
}

// The same in the descriptor: an increment and digits that aren't valid leave the knob's defaults (1 and 2). The 2D and
// 3D double parameters gave the knob 0 digits (only the 1D parameter checked them).
TEST_F(OfxParamRangeTest, IncrementAndDigitsNotValidInTheDescriptor)
{
    if ( skipped() ) {
        return;
    }
    for (const char* name : { "double2DNoDigits", "double3DNoDigits" }) {
        KnobDoublePtr k = knob<KnobDouble>(name);
        ASSERT_TRUE(k != NULL) << name;
        for (int dim = 0; dim < k->getDimension(); ++dim) {
            EXPECT_EQ( 1., k->getIncrements()[dim] ) << name << " dimension " << dim;
            EXPECT_EQ( 2, k->getDecimals()[dim] ) << name << " dimension " << dim;
        }
    }
}
