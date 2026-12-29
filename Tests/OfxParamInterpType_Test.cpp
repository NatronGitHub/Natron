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

// kOfxParamInterpType "Sets the default interpolation type of a Integer or Double parameter" (ofxParam.h of upstream
// OpenFX main, https://github.com/AcademySoftwareFoundation/openfx/blob/main/include/ofxParam.h; not in OFX 1.5.1), and
// Natron's fork generalises it to every dimension. The keyframes that the plug-in, the user or Python add to such a
// parameter get that interpolation, on each of its dimensions; each keyframe keeps its own, which the user can change.
// The property is optional: unset, or set to a value that isn't one of the three, the keyframes get Natron's default
// (Smooth, Constant for an integer parameter), with no warning. The test plug-in is net.natron.test.ParamInterpType
// (Tests/OfxTestPlugin/NatronTestPluginInterpType.cpp).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>

#include <gtest/gtest.h>

GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/map.hpp>
#include <boost/serialization/string.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_ON(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on

#include <ofxCore.h>
#include <ofxParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginParamInterpType "net.natron.test.ParamInterpType"

NATRON_NAMESPACE_USING

namespace {
class OfxParamInterpTypeTest
    : public ::testing::Test
{
protected:
    NatronTest::NodeScope _nodes;
    NodePtr _node;

    virtual void SetUp() OVERRIDE
    {
        if ( NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamInterpType }) ) {
            _node = _nodes.create(kNatronTestPluginParamInterpType);
            ASSERT_TRUE( bool(_node) );
        }
    }

    // a node of the plug-in made from serialization (a node saved in a project), destroyed with the test
    NodePtr createFrom(const NodeSerializationPtr& serialization)
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( kNatronTestPluginParamInterpType, app->getProject() );

        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<bool>(kCreateNodeArgsPropSilent, true);

        return _nodes.add( app->createNode(args) );
    }

    // the value of the param's instance property kOfxParamInterpType, as the plug-in reads it
    std::string instanceInterp(const char* name)
    {
        OfxPropertySetHandle props = 0;
        const char* value = 0;

        if ( (NatronTestPlugin::parameterSuite()->paramGetPropertySet(param(name), &props) != kOfxStatOK) ||
             (NatronTestPlugin::propertySuite()->propGetString(props, kOfxParamInterpType, 0, &value) != kOfxStatOK) ||
             !value ) {
            return std::string();
        }

        return value;
    }

    // the handle of a parameter, or NULL
    OfxParamHandle param(const char* name)
    {
        OFX::Host::Param::Instance* p = NatronTestPlugin::ofxParam(_node, name);

        return p ? (OfxParamHandle)p->getHandle() : 0;
    }

    KnobIPtr knob(const std::string& name)
    {
        KnobIPtr k = _node->getKnobByName(name);

        EXPECT_TRUE( bool(k) ) << name;

        return k;
    }

    // the interpolation of the keyframe of the param at time in dimension, or eKeyframeTypeNone if it has none there
    KeyframeTypeEnum interpAt(const std::string& name,
                              double time,
                              int dimension = 0)
    {
        return interpAt(_node, name, time, dimension);
    }

    KeyframeTypeEnum interpAt(const NodePtr& node,
                              const std::string& name,
                              double time,
                              int dimension = 0)
    {
        KnobIPtr k = node->getKnobByName(name);
        EXPECT_TRUE( bool(k) ) << name;
        CurvePtr curve = k ? k->getCurve(ViewIdx(0), dimension) : CurvePtr();
        KeyFrame key;

        if ( !curve || !curve->getKeyFrameWithTime(time, &key) ) {
            return eKeyframeTypeNone;
        }

        return key.getInterpolation();
    }

    // the status of the plug-in's write of kOfxParamInterpType on the param: 1 if it succeeded
    static int setStatus(const std::string& name)
    {
        return NatronTestPlugin::counter("ParamInterpType.set." + name);
    }
};
} // anonymous namespace

// The keyframes that the plug-in sets (paramSetValueAtTime) on a 1D and a 2D double param and on an integer param get
// their kOfxParamInterpType, Linear or ConstantStep, in every dimension; between two Linear keyframes of an integer
// param, the value is interpolated (and rounded).
TEST_F(OfxParamInterpTypeTest, PluginKeys)
{
    if (!_node) {
        return;
    }
    const char* const set[] = {
        "linearDouble", "constantDouble", "smoothDouble", "linearDouble2D", "constantDouble2D", "linearDouble3D",
        "linearInt", "constantInt", "smoothInt", "linearInt2D", "constantInt3D", "linearRGBA", "constantRGB"
    };
    for (auto name : set) {
        EXPECT_EQ( 1, setStatus(name) ) << name;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_TRUE(suite);
    const char* const doubles[] = { "linearDouble", "constantDouble", "smoothDouble" };
    for (auto name : doubles) {
        OfxParamHandle p = param(name);
        ASSERT_TRUE(p) << name;
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.) );
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 4.) );
    }
    const char* const doubles2D[] = { "linearDouble2D", "constantDouble2D" };
    for (auto name : doubles2D) {
        OfxParamHandle p = param(name);
        ASSERT_TRUE(p) << name;
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0., 10.) );
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 4., 20.) );
    }
    const char* const ints[] = { "linearInt", "constantInt", "smoothInt" };
    for (auto name : ints) {
        OfxParamHandle p = param(name);
        ASSERT_TRUE(p) << name;
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0) );
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 4) );
    }
    // the other numeric types
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("linearDouble3D"), 1., 0., 0., 0.) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("linearDouble3D"), 5., 4., 8., 12.) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("linearInt2D"), 1., 0, 0) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("linearInt2D"), 5., 4, 8) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("constantInt3D"), 1., 0, 0, 0) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("constantInt3D"), 5., 4, 8, 12) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("linearRGBA"), 1., 0., 0., 0., 0.) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("linearRGBA"), 5., 1., 1., 1., 1.) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("constantRGB"), 1., 0., 0., 0.) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("constantRGB"), 5., 1., 1., 1.) );
    for (double time : { 1., 5. }) {
        EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearDouble", time) ) << time;
        EXPECT_EQ( eKeyframeTypeConstant, interpAt("constantDouble", time) ) << time;
        EXPECT_EQ( eKeyframeTypeSmooth, interpAt("smoothDouble", time) ) << time;
        for (int dim = 0; dim < 2; ++dim) {
            EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearDouble2D", time, dim) ) << time << ' ' << dim;
            EXPECT_EQ( eKeyframeTypeConstant, interpAt("constantDouble2D", time, dim) ) << time << ' ' << dim;
        }
        EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearInt", time) ) << time;
        EXPECT_EQ( eKeyframeTypeConstant, interpAt("constantInt", time) ) << time;
        EXPECT_EQ( eKeyframeTypeSmooth, interpAt("smoothInt", time) ) << time;
        for (int dim = 0; dim < 3; ++dim) {
            EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearDouble3D", time, dim) ) << time << ' ' << dim;
            EXPECT_EQ( eKeyframeTypeConstant, interpAt("constantInt3D", time, dim) ) << time << ' ' << dim;
            EXPECT_EQ( eKeyframeTypeConstant, interpAt("constantRGB", time, dim) ) << time << ' ' << dim;
        }
        for (int dim = 0; dim < 2; ++dim) {
            EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearInt2D", time, dim) ) << time << ' ' << dim;
        }
        for (int dim = 0; dim < 4; ++dim) {
            EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearRGBA", time, dim) ) << time << ' ' << dim;
        }
    }
    // the instances report the plug-in's values
    EXPECT_EQ( std::string(kOfxParamInterpTypeLinear), instanceInterp("linearDouble2D") );
    EXPECT_EQ( std::string(kOfxParamInterpTypeConstantStep), instanceInterp("constantInt") );

    // the values between the keyframes
    double d = -1.;
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("linearDouble"), 2., &d) );
    EXPECT_DOUBLE_EQ(1., d);
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("constantDouble"), 4.5, &d) );
    EXPECT_DOUBLE_EQ(0., d);
    double x = -1., y = -1.;
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("linearDouble2D"), 2., &x, &y) );
    EXPECT_DOUBLE_EQ(1., x);
    EXPECT_DOUBLE_EQ(12.5, y);
    int i = -1;
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("linearInt"), 3., &i) );
    EXPECT_EQ(2, i);
    int ix = -1, iy = -1;
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("linearInt2D"), 2., &ix, &iy) );
    EXPECT_EQ(1, ix);
    EXPECT_EQ(2, iy);
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("constantInt"), 4.5, &i) );
    EXPECT_EQ(0, i);
}

// The keyframes that the user sets, by a value at a time and with Set Key, get the interpolation too; each keyframe
// keeps its own interpolation, which the user can change (the Curve Editor and the Dope Sheet use
// setInterpolationAtTime()), and the next keyframe again gets the param's.
TEST_F(OfxParamInterpTypeTest, UserKeys)
{
    if (!_node) {
        return;
    }
    KnobDoublePtr linear2D = std::dynamic_pointer_cast<KnobDouble>( knob("linearDouble2D") );
    KnobIntPtr linearInt = std::dynamic_pointer_cast<KnobInt>( knob("linearInt") );
    KnobDoublePtr constant = std::dynamic_pointer_cast<KnobDouble>( knob("constantDouble") );
    ASSERT_TRUE(linear2D && linearInt && constant);

    KeyFrame key;
    ignore_result( linear2D->setValueAtTime(1., 3., ViewSpec::all(), 1, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearDouble2D", 1., 1) );
    ignore_result( linearInt->setValueAtTime(1., 3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearInt", 1.) );
    ignore_result( constant->setValueAtTime(1., 3., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("constantDouble", 1.) );
    // a keyframe at the current value (KnobI::onKeyFrameSet(); the menus' Set Key: KeyFrameForValue)
    EXPECT_TRUE( linear2D->onKeyFrameSet(7., ViewIdx(0), 0) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearDouble2D", 7., 0) );
    EXPECT_TRUE( linearInt->onKeyFrameSet(7., ViewIdx(0), 0) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearInt", 7.) );

    // editable per keyframe
    KeyFrame changed;
    EXPECT_TRUE( linear2D->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 7., eKeyframeTypeSmooth, &changed) );
    EXPECT_EQ( eKeyframeTypeSmooth, interpAt("linearDouble2D", 7., 0) );
    EXPECT_TRUE( linearInt->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 7., eKeyframeTypeConstant, &changed) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("linearInt", 7.) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearInt", 1.) );
    ignore_result( linearInt->setValueAtTime(9., 5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("linearInt", 9.) );
}

// Without the property, or with a value that isn't one of the three, the keyframes get Natron's default: Smooth, and
// Constant on an integer param. The plug-in's write of an unknown value is not an error, and Natron doesn't warn.
TEST_F(OfxParamInterpTypeTest, UnsetOrUnknownUsesTheDefault)
{
    if (!_node) {
        return;
    }
    std::list<LogEntry> log;
    appPTR->getErrorLog_mt_safe(&log);
    for (const LogEntry& entry : log) {
        EXPECT_EQ( std::string::npos, entry.message.toStdString().find("InterpType") ) << entry.message.toStdString();
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_TRUE(suite);
    const char* const doubles[] = { "plainDouble", "unknownDouble" };
    for (auto name : doubles) {
        OfxParamHandle p = param(name);
        ASSERT_TRUE(p) << name;
        EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.) );
        EXPECT_EQ( eKeyframeTypeSmooth, interpAt(name, 1.) ) << name;
    }
    OfxParamHandle p = param("plainInt");
    ASSERT_TRUE(p);
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainInt", 1.) );
    // the instance property, which the plug-in reads, says what Natron does, not HostSupport's default, Linear
    EXPECT_EQ( std::string(kOfxParamInterpTypeSmooth), instanceInterp("plainDouble") );
    EXPECT_EQ( std::string(kOfxParamInterpTypeSmooth), instanceInterp("unknownDouble") );
    EXPECT_EQ( std::string(kOfxParamInterpTypeConstantStep), instanceInterp("plainInt") );
    // a key that the user sets, too
    KnobDoublePtr plain = std::dynamic_pointer_cast<KnobDouble>( knob("plainDouble") );
    ASSERT_TRUE(plain);
    EXPECT_TRUE( plain->onKeyFrameSet(4., ViewIdx(0), 0) );
    EXPECT_EQ( eKeyframeTypeSmooth, interpAt("plainDouble", 4.) );
}

// The keyframes that Python sets (Param.setValueAtTime()) get the interpolation too, as getInterpolationAtTime()
// reports it.
TEST_F(OfxParamInterpTypeTest, PythonKeys)
{
    if (!_node) {
        return;
    }
    const std::string script =
        "n = " + _node->getApp()->getAppIDString() + "." + _node->getScriptName() + "\n"
        "K = NatronEngine.Natron.KeyframeTypeEnum\n"
        "n.linearDouble.setValueAtTime(2., 3.)\n"
        "n.constantDouble.setValueAtTime(2., 3.)\n"
        "n.linearDouble2D.setValueAtTime(2., 3., 1)\n"
        "n.linearInt.setValueAtTime(2, 3.)\n"
        "n.plainDouble.setValueAtTime(2., 3.)\n"
        "n.plainInt.setValueAtTime(2, 3.)\n"
        "got = (n.linearDouble.getInterpolationAtTime(3.), n.constantDouble.getInterpolationAtTime(3.),\n"
        "       n.linearDouble2D.getInterpolationAtTime(3., 1), n.linearInt.getInterpolationAtTime(3.),\n"
        "       n.plainDouble.getInterpolationAtTime(3.), n.plainInt.getInterpolationAtTime(3.))\n"
        "expected = (K.eKeyframeTypeLinear, K.eKeyframeTypeConstant, K.eKeyframeTypeLinear, K.eKeyframeTypeLinear,\n"
        "            K.eKeyframeTypeSmooth, K.eKeyframeTypeConstant)\n"
        "del n, K\n"
        "assert got == expected, (got, expected)\n"
        "del got, expected\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
}

// The keyframes that the script of a PyPlug exported by Natron 2.5 (exporter version 10) sets keep the interpolation
// that they had there, Natron's (Smooth, Constant on an integer param), on a param whose plug-in chose another one
// since: Natron 2.5 wrote no interpolation for them. Those of a PyPlug of Natron 2.6 (version 11) and of one written
// by hand get the plug-in's, as do the keyframes set after the script.
TEST_F(OfxParamInterpTypeTest, PyPlugOfNatron25KeepsItsInterpolation)
{
    if (!_node) {
        return;
    }
    const std::string exported("# -*- coding: utf-8 -*-\n# DO NOT EDIT THIS FILE\n# Natron PyPlug\n"
                               "# This file was automatically generated by Natron PyPlug exporter version ");
    const struct
    {
        const char* module;
        std::string header;
        KeyframeTypeEnum doubleInterp;
        KeyframeTypeEnum intInterp;
    }
    cases[] = {
        { "NatronTestInterp25", exported + "10.\n", eKeyframeTypeSmooth, eKeyframeTypeConstant },
        { "NatronTestInterp26", exported + "11.\n", eKeyframeTypeLinear, eKeyframeTypeLinear },
        { "NatronTestInterpByHand", std::string(), eKeyframeTypeLinear, eKeyframeTypeLinear },
    };
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    env.setLoadFromPyFile(true);
    for (const auto& c : cases) {
        SCOPED_TRACE(c.module);
        const std::string pluginID = std::string("net.natron.test.") + c.module;
        const std::string script = c.header + "from NatronEngine import *\n"
                                              "def getPluginID():\n"
                                              "    return '" + pluginID + "'\n"
                                              "def getLabel():\n"
                                              "    return '" + c.module + "'\n"
                                              "def getVersion():\n"
                                              "    return 1\n"
                                              "def createInstance(app, group):\n"
                                              "    lastNode = app.createNode('" kNatronTestPluginParamInterpType "', 1, group)\n"
                                              "    lastNode.setScriptName('Interp1')\n"
                                              "    param = lastNode.getParam('linearDouble')\n"
                                              "    param.setValueAtTime(1, 1)\n"
                                              "    param.setValueAtTime(2, 2)\n"
                                              "    param = lastNode.getParam('linearInt')\n"
                                              "    param.setValueAtTime(1, 1)\n"
                                              "    param.setValueAtTime(2, 2)\n"
                                              "    del param\n";
        ASSERT_TRUE( NatronTest::writeFile( tmpDir.path() + QLatin1Char('/') + QString::fromUtf8(c.module) + QString::fromUtf8(".py"),
                                            QByteArray( script.c_str() ) ) );
        ASSERT_TRUE( env.registerPyPlug(pluginID, c.module) != nullptr );
        NatronTest::NodeScope nodes;
        const NodePtr pyPlug = nodes.create(pluginID);
        ASSERT_TRUE( bool(pyPlug) );
        NodeGroup* group = pyPlug->isEffectGroup();
        ASSERT_TRUE(group);
        const NodePtr inner = group->getNodeByName("Interp1");
        ASSERT_TRUE( bool(inner) );
        for (double time : { 1., 2. }) {
            EXPECT_EQ( c.doubleInterp, interpAt(inner, "linearDouble", time) ) << time;
            EXPECT_EQ( c.intInterp, interpAt(inner, "linearInt", time) ) << time;
        }
        // after the script: the plug-in's
        KnobDoublePtr linear = std::dynamic_pointer_cast<KnobDouble>( inner->getKnobByName("linearDouble") );
        ASSERT_TRUE(linear);
        KeyFrame key;
        ignore_result( linear->setValueAtTime(5., 3., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
        EXPECT_EQ( eKeyframeTypeLinear, interpAt(inner, "linearDouble", 5.) );
    }
}


// A copy of a param on another node (KnobI::createDuplicateOnHolder(): Expose to group, a link) gives its keyframes the
// param's interpolation too, and keeps it in a project: the copy is a user param, whose serialization saves it. A copy
// of a param without the property keeps Natron's default.
TEST_F(OfxParamInterpTypeTest, CopyKeepsTheInterpolation)
{
    if (!_node) {
        return;
    }
    NodePtr other = _nodes.create(kNatronTestPluginParamInterpType);
    ASSERT_TRUE( bool(other) );
    const char* const copies[][2] = {
        { "linearDouble2D", "linearCopy" }, { "plainDouble", "plainCopy" }, { "linearInt", "linearIntCopy" }
    };
    for (const auto& names : copies) {
        KnobIPtr original = _node->getKnobByName(names[0]);
        ASSERT_TRUE( bool(original) ) << names[0];
        KnobIPtr copy = original->createDuplicateOnHolder(other->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                                          false /*makeAlias*/, names[1], names[1], std::string(),
                                                          true /*refreshParams*/, true /*isUserKnob*/);
        ASSERT_TRUE( bool(copy) ) << names[1];
    }
    for (int pass = 0; pass < 2; ++pass) {
        // pass 1: the node made again from its project serialization
        NodePtr node = other;
        if (pass == 1) {
            node = createFrom( NatronTest::loadNode( NatronTest::saveNode(other) ) );
            ASSERT_TRUE( bool(node) );
        }
        KnobDoublePtr linearCopy = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("linearCopy") );
        KnobDoublePtr plainCopy = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("plainCopy") );
        KnobIntPtr linearIntCopy = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName("linearIntCopy") );
        ASSERT_TRUE(linearCopy && plainCopy && linearIntCopy) << pass;
        const double time = 10. + pass;
        KeyFrame key;
        ignore_result( linearCopy->setValueAtTime(time, 1., ViewSpec::all(), 1, eValueChangedReasonUserEdited, &key) );
        ignore_result( plainCopy->setValueAtTime(time, 1., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
        ignore_result( linearIntCopy->setValueAtTime(time, 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
        EXPECT_EQ( eKeyframeTypeLinear, interpAt(node, "linearCopy", time, 1) ) << pass;
        EXPECT_EQ( eKeyframeTypeSmooth, interpAt(node, "plainCopy", time) ) << pass;
        EXPECT_EQ( eKeyframeTypeLinear, interpAt(node, "linearIntCopy", time) ) << pass;
    }
}

// The keyframe that Set Key and Set key on all parameters (the menus of a param and of a panel) add
// (KnobI::keyFrameForSetKey()), and that a new value makes (KnobI::keyFrameForValue()): a new one gets the param's
// interpolation, the plug-in's or Natron's (Constant on an integer param), with flat tangents; one at the time of a
// keyframe keeps that keyframe's interpolation and tangents.
TEST_F(OfxParamInterpTypeTest, KeyFrameForValue)
{
    if (!_node) {
        return;
    }
    const struct
    {
        const char* name;
        KeyframeTypeEnum interp;
    }
    cases[] = {
        { "plainInt", eKeyframeTypeConstant }, { "plainDouble", eKeyframeTypeSmooth }, { "linearDouble", eKeyframeTypeLinear },
        { "linearInt", eKeyframeTypeLinear }, { "constantDouble", eKeyframeTypeConstant },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.name);
        KnobIPtr k = knob(c.name);
        ASSERT_TRUE( bool(k) );
        CurvePtr curve = k->getCurve(ViewIdx(0), 0);
        ASSERT_TRUE(curve);
        const KeyFrame added = k->keyFrameForValue(*curve, 3., 2.);
        EXPECT_EQ(c.interp, added.getInterpolation());
        EXPECT_DOUBLE_EQ( 3., added.getTime() );
        EXPECT_DOUBLE_EQ( 2., added.getValue() );
        EXPECT_DOUBLE_EQ( 0., added.getLeftDerivative() );
        EXPECT_DOUBLE_EQ( 0., added.getRightDerivative() );
    }
    // a keyframe there, made Catmull-Rom, then given its own tangents (Free)
    KnobDoublePtr linear = std::dynamic_pointer_cast<KnobDouble>( knob("linearDouble") );
    ASSERT_TRUE(linear);
    KeyFrame key, changed;
    ignore_result( linear->setValueAtTime(3., 1., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_TRUE( linear->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 3., eKeyframeTypeCatmullRom, &changed) );
    CurvePtr curve = linear->getCurve(ViewIdx(0), 0);
    ASSERT_TRUE(curve);
    KeyFrame kept = linear->keyFrameForValue(*curve, 3., 5.);
    EXPECT_EQ( eKeyframeTypeCatmullRom, kept.getInterpolation() );
    EXPECT_DOUBLE_EQ( 5., kept.getValue() );
    EXPECT_TRUE( linear->moveDerivativesAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 3., 0.5, 0.25) );
    kept = linear->keyFrameForValue(*curve, 3., 5.);
    EXPECT_EQ( eKeyframeTypeFree, kept.getInterpolation() );
    EXPECT_DOUBLE_EQ( 0.5, kept.getLeftDerivative() );
    EXPECT_DOUBLE_EQ( 0.25, kept.getRightDerivative() );
    // Set Key's keyframe (keyFrameForSetKey()): the value at that time, on the curve that setKeyFrame() edits
    kept = linear->keyFrameForSetKey(3., ViewIdx(0), 0);
    EXPECT_EQ( eKeyframeTypeFree, kept.getInterpolation() );
    EXPECT_DOUBLE_EQ( 1., kept.getValue() );
    EXPECT_DOUBLE_EQ( 0.5, kept.getLeftDerivative() );
    KnobIntPtr plainInt = std::dynamic_pointer_cast<KnobInt>( knob("plainInt") );
    ASSERT_TRUE(plainInt);
    ignore_result( plainInt->setValue(4, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL) );
    const KeyFrame setKey = plainInt->keyFrameForSetKey(7., ViewIdx(0), 0);
    EXPECT_EQ( eKeyframeTypeConstant, setKey.getInterpolation() );
    EXPECT_DOUBLE_EQ( 7., setKey.getTime() );
    EXPECT_DOUBLE_EQ( 4., setKey.getValue() );
}

// A new value at the time of a keyframe, from the user, a plug-in or Python, keeps that keyframe's interpolation and
// tangents: a keyframe that the user made Constant (or Smooth, on a Linear param) in the Curve Editor stays so when its
// value changes. It used to get the default interpolation and flat tangents again.
TEST_F(OfxParamInterpTypeTest, NewValueKeepsTheKeyInterpolation)
{
    if (!_node) {
        return;
    }
    KnobDoublePtr plain = std::dynamic_pointer_cast<KnobDouble>( knob("plainDouble") );
    KnobDoublePtr linear = std::dynamic_pointer_cast<KnobDouble>( knob("linearDouble") );
    ASSERT_TRUE(plain && linear);
    KeyFrame key, changed;
    ignore_result( plain->setValueAtTime(1., 3., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    ignore_result( plain->setValueAtTime(5., 7., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_TRUE( plain->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 1., eKeyframeTypeConstant, &changed) );
    ignore_result( linear->setValueAtTime(1., 3., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_TRUE( linear->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 1., eKeyframeTypeSmooth, &changed) );
    // tangents that the user set
    EXPECT_TRUE( plain->moveDerivativesAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 5., 0.5, 0.25) );

    // the user
    ignore_result( plain->setValueAtTime(1., 4., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainDouble", 1.) );
    ignore_result( linear->setValueAtTime(1., 4., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeSmooth, interpAt("linearDouble", 1.) );
    ignore_result( plain->setValueAtTime(5., 8., ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    KeyFrame free;
    ASSERT_TRUE( plain->getCurve(ViewIdx(0), 0)->getKeyFrameWithTime(5., &free) );
    EXPECT_EQ( eKeyframeTypeFree, free.getInterpolation() );
    EXPECT_DOUBLE_EQ( 8., free.getValue() );
    EXPECT_DOUBLE_EQ( 0.5, free.getLeftDerivative() );
    EXPECT_DOUBLE_EQ( 0.25, free.getRightDerivative() );
    // a keyframe of an integer param without the property, which the user made Linear: a new value and Set Key keep it
    KnobIntPtr plainInt = std::dynamic_pointer_cast<KnobInt>( knob("plainInt") );
    ASSERT_TRUE(plainInt);
    ignore_result( plainInt->setValueAtTime(1., 3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    ignore_result( plainInt->setValueAtTime(5., 7, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainInt", 1.) );
    EXPECT_TRUE( plainInt->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), 0, 1., eKeyframeTypeLinear, &changed) );
    ignore_result( plainInt->setValueAtTime(1., 4, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("plainInt", 1.) );
    ignore_result( plainInt->onKeyFrameSet(1., ViewIdx(0), 0) ); // false: no keyframe added
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("plainInt", 1.) );
    // a new keyframe of that param is still Constant
    ignore_result( plainInt->setValueAtTime(9., 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, &key) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainInt", 9.) );
    // a Smooth keyframe added there (a paste from a double param) takes the interpolation of the keyframe it
    // replaces, and is Constant at a new time
    CurvePtr plainIntCurve = plainInt->getCurve(ViewIdx(0), 0);
    ASSERT_TRUE(plainIntCurve);
    ignore_result( plainIntCurve->addKeyFrame( KeyFrame(1., 5., 0., 0., eKeyframeTypeSmooth) ) );
    EXPECT_EQ( eKeyframeTypeLinear, interpAt("plainInt", 1.) );
    ignore_result( plainIntCurve->addKeyFrame( KeyFrame(9., 2., 0., 0., eKeyframeTypeSmooth) ) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainInt", 9.) );
    ignore_result( plainIntCurve->addKeyFrame( KeyFrame(11., 2., 0., 0., eKeyframeTypeSmooth) ) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainInt", 11.) );
    // the plug-in
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_TRUE(suite);
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("plainDouble"), 1., 5.) );
    EXPECT_EQ( eKeyframeTypeConstant, interpAt("plainDouble", 1.) );
    // Python
    const std::string script =
        "n = " + _node->getApp()->getAppIDString() + "." + _node->getScriptName() + "\n"
        "n.linearDouble.setValueAtTime(6., 1.)\n"
        "got = n.linearDouble.getInterpolationAtTime(1.)\n"
        "del n\n"
        "assert got == NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeSmooth, got\n"
        "del got\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
}
