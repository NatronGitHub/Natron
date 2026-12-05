/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#include <functional>
#include <list>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/ViewIdx.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

// getDerivativeAtTime(), getIntegrateFromTimeToTime() and the keyframe edits (deleteValue(s)AtTime(),
// moveDerivative(s)AtTime()) accepted dimension == getDimension() (an off-by-one in their range check)
// and then read the curve of a dimension that doesn't exist (#1743).
// They throw std::invalid_argument for it, as for a negative dimension.
TEST(KnobDimensionRange, DerivativeAndIntegral)
{
    // Dot is a built-in node: no OpenFX plug-in is needed.
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );

    {
        KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("size"), 2);
        knob->setName("size");
        knob->setValueAtTime(0., 0., ViewSpec::all(), 1);
        knob->setValueAtTime(10., 10., ViewSpec::all(), 1);

        // the last dimension is in range
        EXPECT_NO_THROW( ignore_result( knob->getDerivativeAtTime( 5., ViewSpec::current(), 1 ) ) );
        EXPECT_NO_THROW( ignore_result( knob->getIntegrateFromTimeToTime( 0., 10., ViewSpec::current(), 1 ) ) );
        EXPECT_THROW( ignore_result( knob->getDerivativeAtTime( 5., ViewSpec::current(), 2 ) ), std::invalid_argument );
        EXPECT_THROW( ignore_result( knob->getIntegrateFromTimeToTime( 0., 10., ViewSpec::current(), 2 ) ), std::invalid_argument );
        EXPECT_THROW( ignore_result( knob->getDerivativeAtTime( 5., ViewSpec::current(), -1 ) ), std::invalid_argument );
        EXPECT_THROW( ignore_result( knob->getIntegrateFromTimeToTime( 0., 10., ViewSpec::current(), -1 ) ), std::invalid_argument );
        // the same off-by-one in the keyframe edits
        // (KnobHelper's override is private: call it through KnobI, as KnobSlave_Test.cpp does)
        EXPECT_THROW( static_cast<KnobI*>( knob.get() )->deleteValueAtTime( eCurveChangeReasonInternal, 10., ViewSpec::all(), 2, false ), std::invalid_argument );
        EXPECT_EQ( 2, knob->getKeyFramesCount( ViewIdx(0), 1 ) );
    }
}

// From Python, a dimension out of range gives 0, as getValue(dimension) does (a C++ exception
// can't go through the Python bindings).
TEST(KnobDimensionRange, PythonDerivativeAndIntegral)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const std::string a = app->getAppIDString();
    const std::string script =
        "g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "try:\n"
        "    d = g.createDouble2DParam('natronTestRange', 'Range')\n"
        "    values = (d.getDerivativeAtTime(5, 2), d.getDerivativeAtTime(5, -1),\n"
        "              d.getIntegrateFromTimeToTime(0, 10, 2), d.getIntegrateFromTimeToTime(0, 10, -1))\n"
        "    del d\n"
        "finally:\n"
        "    g.destroy()\n"
        "    del g\n"
        "assert values == (0., 0., 0., 0.), values\n"
        "del values\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
}

// The other AnimatedParam functions, from Python, with a dimension out of range: they crashed Natron (an exception that
// the bindings don't translate, or a null curve), and now change nothing and return 0, False or -1 (#1743). The
// derivative and the integral of a string parameter (constant) are 0: they threw for any dimension.
TEST(KnobDimensionRange, PythonAnimatedParamOutOfRange)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const std::string a = app->getAppIDString();
    const std::string script =
        "import NatronEngine\n"
        "g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "try:\n"
        "    d = g.createDouble2DParam('natronTestRangeKeys', 'Keys')\n"
        "    d.setValueAtTime(1., 1, 0)\n"
        "    d.setValueAtTime(2., 10, 0)\n"
        "    smooth = NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeSmooth\n"
        "    values = []\n"
        "    for dim in (2, -1):\n"
        "        d.deleteValueAtTime(1, dim)\n"
        "        d.removeAnimation(dim)\n"
        "        values += [d.getIsAnimated(dim), d.getNumKeys(dim), d.getKeyIndex(1, dim), d.getKeyTime(0, dim),\n"
        "                   d.setInterpolationAtTime(1, smooth, dim)]\n"
        "    keys = (d.getNumKeys(0), d.getIsAnimated(0), d.getKeyIndex(10, 0))\n"
        "    s = g.createStringParam('natronTestRangeString', 'String')\n"
        "    s.setValue('a')\n"
        "    strings = (s.getDerivativeAtTime(1, 0), s.getIntegrateFromTimeToTime(0, 10, 0))\n"
        "    del d, s\n"
        "finally:\n"
        "    g.destroy()\n"
        "    del g\n"
        "assert values == [False, 0, -1, (False, 0.), False] * 2, values\n"
        "assert keys == (2, True, 1), keys\n"
        "assert strings == (0., 0.), strings\n"
        "del values, keys, strings, smooth\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
}

// The other Param functions, from Python, with a dimension out of range: they read or wrote past the end of a vector
// (an assertion in Debug builds, a crash or garbage otherwise), and now change nothing and return 0, False or
// eStatusFailed (#2238): getIsEnabled(), setEnabled(), curve(), unslave(), copy(), getExpression(), the minimum and
// maximum functions, and the ParametricParam functions, whose dimension is a curve index.
TEST(KnobDimensionRange, PythonParamOutOfRange)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const std::string a = app->getAppIDString();
    const std::string script =
        "import NatronEngine\n"
        "failed = NatronEngine.Natron.StatusEnum.eStatusFailed\n"
        "smooth = NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeSmooth\n"
        "g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "try:\n"
        "    d = g.createDouble2DParam('natronTestRangeD', 'D')\n"
        "    other = g.createDouble2DParam('natronTestRangeOther', 'Other')\n"
        "    i = g.createIntParam('natronTestRangeI', 'I')\n"
        "    c = g.createColorParam('natronTestRangeC', 'C', True)\n"
        "    for p, n in ((d, 2), (i, 1), (c, 4)):\n"
        "        p.setMinimum(-10, 0)\n"
        "        p.setMaximum(10, 0)\n"
        "        p.setDisplayMinimum(-5, 0)\n"
        "        p.setDisplayMaximum(5, 0)\n"
        "        for dim in (n, n + 100, -1):\n"
        "            p.setEnabled(False, dim)\n"
        "            p.setMinimum(-20, dim)\n"
        "            p.setMaximum(20, dim)\n"
        "            p.setDisplayMinimum(-15, dim)\n"
        "            p.setDisplayMaximum(15, dim)\n"
        "            values = (p.getIsEnabled(dim), p.getMinimum(dim), p.getMaximum(dim), p.getDisplayMinimum(dim),\n"
        "                      p.getDisplayMaximum(dim), p.curve(1, dim))\n"
        "            assert values == (False, 0, 0, 0, 0, 0), (p.getScriptName(), dim, values)\n"
        "        dim0 = (p.getIsEnabled(0), p.getMinimum(0), p.getMaximum(0), p.getDisplayMinimum(0), p.getDisplayMaximum(0))\n"
        "        assert dim0 == (True, -10, 10, -5, 5), (p.getScriptName(), dim0)\n"
        "    d.setExpression('3', False, 0)\n"
        "    d.slaveTo(other, 1, 1)\n"
        "    for dim in (2, 102, -1):\n"
        "        d.unslave(dim)\n"
        "        assert d.getExpression(dim) == ('', False), (dim, d.getExpression(dim))\n"
        "    for dim in (2, 102, -2):  # -1 copies all the dimensions\n"
        "        assert not d.copy(other, dim), dim\n"
        "    assert d.getExpression(0) == ('3', False), d.getExpression(0)\n"
        "    pp = g.createParametricParam('natronTestRangeP', 'P', 1)\n"
        "    pp.addControlPoint(0, 0.5, 0.25)\n"
        "    points = pp.getNControlPoints(0)\n"
        "    for dim in (1, 101, -1):\n"
        "        pp.setCurveColor(dim, 1, 0, 0)\n"
        "        color = pp.getCurveColor(dim)\n"
        "        assert (color[0], color[1], color[2]) == (0, 0, 0), (dim, color[0], color[1], color[2])\n"
        "        values = (pp.addControlPoint(dim, 0.25, 0.5), pp.addControlPoint(dim, 0.25, 0.5, 0, 0, smooth),\n"
        "                  pp.getValue(dim, 0.5), pp.getNControlPoints(dim), pp.getNthControlPoint(dim, 0),\n"
        "                  pp.setNthControlPoint(dim, 0, 0.5, 0.5, 0, 0), pp.setNthControlPointInterpolation(dim, 0, smooth),\n"
        "                  pp.deleteControlPoint(dim, 0), pp.deleteAllControlPoints(dim))\n"
        "        assert values == (failed, failed, 0, 0, (failed, 0, 0, 0, 0), failed, failed, failed, failed), (dim, values)\n"
        "    assert pp.getNControlPoints(0) == points, (pp.getNControlPoints(0), points)\n"
        "    del d, other, i, c, pp, p, n, dim, values, dim0, color, points\n"
        "finally:\n"
        "    g.destroy()\n"
        "    del g\n"
        "del failed, smooth\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
}

// The message of an std::invalid_argument thrown by f, empty if it doesn't throw
static std::string
invalidArgumentMessage(const std::function<void()>& f)
{
    try {
        f();
    } catch (const std::invalid_argument& e) {
        return std::string( e.what() );
    }

    return std::string();
}

// All the dimension checks are KnobHelper::checkDimension(): getAnimationLevel() read the master of the
// dimension before checking it, and the messages named other functions.
TEST(KnobDimensionRange, CheckedDimensionAndMessage)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );

    {
        KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("size"), 2);
        knob->setName("size");
        KnobI* knobI = knob.get();

        // the lambdas return the WARN_UNUSED_RETURN results, which std::function<void()> discards
        EXPECT_EQ( std::string(), invalidArgumentMessage([knobI] { return knobI->getAnimationLevel(1); }) );
        EXPECT_EQ( std::string("KnobHelper::getAnimationLevel(): Dimension out of range"),
                   invalidArgumentMessage([knobI] { return knobI->getAnimationLevel(2); }) );
        EXPECT_EQ( std::string("KnobHelper::getAnimationLevel(): Dimension out of range"),
                   invalidArgumentMessage([knobI] { return knobI->getAnimationLevel(-1); }) );
        EXPECT_EQ( std::string("KnobHelper::moveDerivativeAtTime(): Dimension out of range"),
                   invalidArgumentMessage([knobI] { return knobI->moveDerivativeAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 2, 10., 1., true); }) );
        EXPECT_EQ( std::string("KnobHelper::deleteValuesAtTime(): Dimension out of range"),
                   invalidArgumentMessage([knobI] { knobI->deleteValuesAtTime(eCurveChangeReasonInternal, std::list<double>(1, 10.), ViewSpec::all(), 2, false); }) );
    }
}
