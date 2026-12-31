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

// The key functions of the parameter suite and the indices of the parametric parameter suite (OFX 1.5.1,
// #1385), on the parameters of the test plug-in net.natron.test.Params (Tests/OfxTestPlugin):
// - paramGetKeyIndex: "< 0 indicates search for the previous key before the indicated time", and the
//   index is "set to -1 if no key was found" (ofxParam.h);
// - paramDeleteKey: "kOfxStatErrBadIndex - no key at the given time";
// - the parametric suite: "kOfxStatErrBadIndex - the curve index was invalid", and "the curve index or
//   the control point index was invalid" (ofxParametricParam.h);
// - and its handles: "kOfxStatErrBadHandle - if the parameter handle was invalid" (ofxParametricParam.h),
//   for a NULL handle, a pointer that is not a param, or a param that is not parametric.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxCore.h>
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxhImageEffect.h>

#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
class OfxParamKeysTest
    : public ::testing::Test
{
protected:
    NodePtr _node;

    virtual void SetUp() OVERRIDE
    {
        if ( NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            _node = NatronTestPlugin::createNode(kNatronTestPluginParams);
        }
    }

    virtual void TearDown() OVERRIDE
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
    }

    // the handle of a parameter, or NULL
    OfxParamHandle param(const char* name)
    {
        OFX::Host::Param::Instance* p = NatronTestPlugin::ofxParam(_node, name);

        return p ? (OfxParamHandle)p->getHandle() : 0;
    }

    // the handle of a parameter descriptor of the plug-in, or NULL
    OfxParamHandle paramDescriptor(const char* name)
    {
        OfxEffectInstance* effect = _node ? dynamic_cast<OfxEffectInstance*>( _node->getEffectInstance().get() ) : 0;
        if ( !effect || !effect->effectInstance() ) {
            return 0;
        }
        const std::map<std::string, OFX::Host::Param::Descriptor*>& params = effect->effectInstance()->getDescriptor().getParams();
        std::map<std::string, OFX::Host::Param::Descriptor*>::const_iterator found = params.find(name);

        return ( found != params.end() ) ? (OfxParamHandle)found->second->getHandle() : 0;
    }

    KnobDoublePtr knob(const char* name)
    {
        return std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(name) );
    }

    // the key times of a parameter, through paramGetNumKeys and paramGetKeyTime
    std::vector<double> keyTimes(OfxParamHandle p)
    {
        const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
        std::vector<double> times;
        unsigned int nKeys = 0;

        if ( !suite || (suite->paramGetNumKeys(p, &nKeys) != kOfxStatOK) ) {
            return times;
        }
        for (unsigned int i = 0; i < nKeys; ++i) {
            OfxTime time = -1.;
            EXPECT_EQ( kOfxStatOK, suite->paramGetKeyTime(p, i, &time) ) << i;
            times.push_back(time);
        }

        return times;
    }

    bool skipped()
    {
        if (!_node) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }
};
} // anonymous namespace

TEST_F(OfxParamKeysTest, GetKeyIndex)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    OfxParamHandle p = param("doubleFrom");
    ASSERT_TRUE(suite && p);
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.25) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 0.75) );
    unsigned int nKeys = 0;
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(p, &nKeys) );
    ASSERT_EQ(2u, nKeys);

    int index = 1234;
    // at a time
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 5., 0, &index) );
    EXPECT_EQ(1, index);
    index = 1234;
    EXPECT_EQ( kOfxStatFailed, suite->paramGetKeyIndex(p, 3., 0, &index) );
    EXPECT_EQ(-1, index);
    // before: the previous key of a key is found too (it used to fail)
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 5., -1, &index) );
    EXPECT_EQ(0, index);
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 3., -1, &index) );
    EXPECT_EQ(0, index);
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 10., -1, &index) );
    EXPECT_EQ(1, index);
    index = 1234;
    EXPECT_EQ( kOfxStatFailed, suite->paramGetKeyIndex(p, 1., -1, &index) );
    EXPECT_EQ(-1, index);
    // after
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 1., 1, &index) );
    EXPECT_EQ(1, index);
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 0., 1, &index) );
    EXPECT_EQ(0, index);
    index = 1234;
    EXPECT_EQ( kOfxStatFailed, suite->paramGetKeyIndex(p, 5., 1, &index) );
    EXPECT_EQ(-1, index);
}

TEST_F(OfxParamKeysTest, DeleteKey)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    OfxParamHandle p = param("doubleFrom");
    ASSERT_TRUE(suite && p);
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.25) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 0.75) );

    EXPECT_EQ( kOfxStatErrBadIndex, suite->paramDeleteKey(p, 3.) );
    unsigned int nKeys = 0;
    EXPECT_EQ( kOfxStatOK, suite->paramGetNumKeys(p, &nKeys) );
    EXPECT_EQ(2u, nKeys);
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 5.) );
    EXPECT_EQ( kOfxStatOK, suite->paramGetNumKeys(p, &nKeys) );
    EXPECT_EQ(1u, nKeys);
    EXPECT_EQ( kOfxStatErrBadIndex, suite->paramDeleteKey(p, 5.) );
}

// The keys of a multi-dimensional parameter are those of all its dimensions ("Returns the number of keyframes in the
// parameter", paramGetNumKeys, ofxParam.h), whichever of them has an expression. A parameter with an expression and no
// key reports two fake keys, at 0 and 1, for the plug-ins that test getNumKeys() == 0 to know whether it animates;
// never among real keys, which a plug-in that edits the keys would make real. Natron used the expression of
// dimension 0 for every dimension: it hid the keys of the others and missed an expression on another dimension.
TEST_F(OfxParamKeysTest, ExpressionOnOneDimension)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    KnobDoublePtr from = knob("double2DFrom");
    KnobDoublePtr to = knob("double2DTo");
    OfxParamHandle pFrom = param("double2DFrom");
    OfxParamHandle pTo = param("double2DTo");
    ASSERT_TRUE(suite && from && to && pFrom && pTo);
    const std::vector<double> fake = { 0., 1. };
    const std::vector<double> keys = { 10., 20. };

    // an expression on dimension 0, the keys on dimension 1: the keys, and no fake key
    from->setValueAtTime(10., 1., ViewSpec::all(), 1);
    from->setValueAtTime(20., 2., ViewSpec::all(), 1);
    from->setExpression(0, "frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( from->getExpression(0).empty() );
    EXPECT_EQ( keys, keyTimes(pFrom) );
    int index = 1234;
    EXPECT_EQ( kOfxStatFailed, suite->paramGetKeyIndex(pFrom, 0., 0, &index) );
    EXPECT_EQ(-1, index);
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(pFrom, 20., 0, &index) );
    EXPECT_EQ(1, index);
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(pFrom, 0., 1, &index) );
    EXPECT_EQ(0, index);
    EXPECT_EQ( kOfxStatErrBadIndex, suite->paramDeleteKey(pFrom, 1.) );
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(pFrom, 10.) );
    EXPECT_EQ( std::vector<double>(1, 20.), keyTimes(pFrom) );
    // the last key deleted, the expression gives the fake keys
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(pFrom, 20.) );
    EXPECT_EQ( fake, keyTimes(pFrom) );

    // an expression on dimension 1 and no key: the fake keys
    to->setExpression(1, "frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(1).empty() );
    EXPECT_EQ( fake, keyTimes(pTo) );
    // a fake key found by paramGetKeyIndex can be deleted (a plug-in deletes the key it found), which changes nothing
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(pTo, 0.) );
    EXPECT_EQ( fake, keyTimes(pTo) );
    // and with keys on dimension 0, the keys only
    to->setValueAtTime(10., 1., ViewSpec::all(), 0);
    to->setValueAtTime(20., 2., ViewSpec::all(), 0);
    EXPECT_EQ( keys, keyTimes(pTo) );

    // the keys of a dimension with an expression are keys of the parameter too
    KnobDoublePtr d = knob("doubleFrom");
    OfxParamHandle pD = param("doubleFrom");
    ASSERT_TRUE(d && pD);
    d->setValueAtTime(10., 1., ViewSpec::all(), 0);
    d->setValueAtTime(20., 2., ViewSpec::all(), 0);
    d->setExpression(0, "frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( d->getExpression(0).empty() );
    EXPECT_EQ( keys, keyTimes(pD) );
}

// paramDeleteKey deletes the key of the parameter at a time: the key of each dimension that has one there, found
// within the small delta of paramGetKeyIndex ("a key at the indicated time (some small delta)", ofxParam.h). Natron
// also went through the deletion of the dimensions that have no key there, which reported a change for each of them
// (and failed part-way with a GUI), and missed a key a small delta away from the time.
TEST_F(OfxParamKeysTest, DeleteKeyOfSomeDimensions)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    KnobDoublePtr k = knob("double2DFrom");
    OfxParamHandle p = param("double2DFrom");
    ASSERT_TRUE(suite && k && p);
    k->setValueAtTime(10., 1., ViewSpec::all(), 0);
    k->setValueAtTime(30., 3., ViewSpec::all(), 0);
    k->setValueAtTime(20., 2., ViewSpec::all(), 1);
    EXPECT_EQ( std::vector<double>({ 10., 20., 30. }), keyTimes(p) );

    const std::string changed = "Params.instanceChanged.double2DFrom." kOfxChangePluginEdited;
    int count = NatronTestPlugin::counter(changed);
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 10.) );
    EXPECT_EQ( std::vector<double>({ 20., 30. }), keyTimes(p) );
    EXPECT_EQ( 1, k->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( 1, k->getKeyFramesCount(ViewIdx(0), 1) );
    EXPECT_EQ( count + 1, NatronTestPlugin::counter(changed) ) << "one change, of x only";

    // a small delta away from the key
    count = NatronTestPlugin::counter(changed);
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 30. + NATRON_CURVE_X_SPACING_EPSILON / 2.) );
    EXPECT_EQ( std::vector<double>(1, 20.), keyTimes(p) );
    EXPECT_EQ( 0, k->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( count + 1, NatronTestPlugin::counter(changed) );
}

// A linked dimension has the keys of its master, which the plug-in can't delete through the linked parameter: the
// master keeps them, and the linked parameter reports no change.
TEST_F(OfxParamKeysTest, DeleteKeyOfLinkedDimension)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    KnobDoublePtr master = knob("doubleFrom");
    KnobDoublePtr linked = knob("double2DTo");
    OfxParamHandle p = param("double2DTo");
    ASSERT_TRUE(suite && master && linked && p);
    master->setValueAtTime(10., 1., ViewSpec::all(), 0);
    master->setValueAtTime(20., 2., ViewSpec::all(), 0);
    ASSERT_TRUE( linked->slaveTo(1, master, 0) );
    EXPECT_EQ( std::vector<double>({ 10., 20. }), keyTimes(p) );

    const std::string changed = "Params.instanceChanged.double2DTo." kOfxChangePluginEdited;
    const int count = NatronTestPlugin::counter(changed);
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 10.) );
    EXPECT_EQ( 2, master->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( std::vector<double>({ 10., 20. }), keyTimes(p) );
    EXPECT_EQ( count, NatronTestPlugin::counter(changed) );
}

// During a render, the values that the plug-in sets on the main thread are queued until the render ends, and the
// plug-in reads them back at once (getValue() reads the GUI value there): its keys too. A plug-in that adds keys, then
// reads the keys to set a value at each of them (an instanceChanged that changes the number of control points), saw the
// keys of the render, without those it had just set (#1913). The render to disk of the node holds its values as the
// render of a Viewer does in the Natron application, where the tests can't run (KnobHelper::holdForDiskRender()).
TEST_F(OfxParamKeysTest, KeysSetDuringRender)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    KnobDoublePtr k = knob("doubleFrom");
    OfxParamHandle p = param("doubleFrom");
    const EffectInstancePtr effect = _node->getEffectInstance();
    ASSERT_TRUE(suite && k && p && effect);
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.25) );

    effect->setDiskRenderInProgress(true);
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 0.75) );
    // (queued: the render's curve doesn't have it)
    EXPECT_EQ( 1, k->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( std::vector<double>({ 1., 5. }), keyTimes(p) );
    int index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 5., 0, &index) );
    EXPECT_EQ(1, index);
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 3., 1, &index) );
    EXPECT_EQ(1, index);
    index = 1234;
    EXPECT_EQ( kOfxStatOK, suite->paramGetKeyIndex(p, 10., -1, &index) );
    EXPECT_EQ(1, index);
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();

    EXPECT_EQ( 2, k->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( std::vector<double>({ 1., 5. }), keyTimes(p) );
}

// The keys deleted during a render: a key of the render's curve, and a key queued during the render, which doesn't
// come back when the render ends.
TEST_F(OfxParamKeysTest, KeysDeletedDuringRender)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    KnobDoublePtr k = knob("doubleFrom");
    OfxParamHandle p = param("doubleFrom");
    const EffectInstancePtr effect = _node->getEffectInstance();
    ASSERT_TRUE(suite && k && p && effect);
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.25) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 0.75) );

    effect->setDiskRenderInProgress(true);
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 5.) );
    EXPECT_EQ( std::vector<double>(1, 1.), keyTimes(p) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 8., 0.5) );
    EXPECT_EQ( std::vector<double>({ 1., 8. }), keyTimes(p) );
    EXPECT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 8.) );
    EXPECT_EQ( std::vector<double>(1, 1.), keyTimes(p) );
    EXPECT_EQ( kOfxStatErrBadIndex, suite->paramDeleteKey(p, 8.) );
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();

    EXPECT_EQ( 1, k->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( std::vector<double>(1, 1.), keyTimes(p) );
}

// A linked dimension has the keys of its master during a render too, those queued on the master included.
TEST_F(OfxParamKeysTest, KeysOfLinkedDimensionDuringRender)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr master = knob("doubleFrom");
    KnobDoublePtr linked = knob("double2DTo");
    OfxParamHandle p = param("double2DTo");
    const EffectInstancePtr effect = _node->getEffectInstance();
    ASSERT_TRUE(master && linked && p && effect);
    master->setValueAtTime(10., 1., ViewSpec::all(), 0);
    ASSERT_TRUE( linked->slaveTo(1, master, 0) );

    effect->setDiskRenderInProgress(true);
    EXPECT_EQ( std::vector<double>(1, 10.), keyTimes(p) );
    master->setValueAtTime(20., 2., ViewSpec::all(), 0);
    EXPECT_EQ( 1, master->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( std::vector<double>({ 10., 20. }), keyTimes(p) );
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();

    EXPECT_EQ( std::vector<double>({ 10., 20. }), keyTimes(p) );
}

// The position and the size of a Natron rectangle are dimensions 0-1 and 2-3 of one knob: each half has the keys
// and the expressions of its own dimensions (the expression of the position's x was used for the size too).
TEST_F(OfxParamKeysTest, ExpressionOnRectangle)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr rect = knob("doubleRect");
    KnobDoublePtr rect2 = knob("doubleRect2");
    OfxParamHandle position = param("doubleRect_position");
    OfxParamHandle size = param("doubleRect_size");
    OfxParamHandle position2 = param("doubleRect2_position");
    OfxParamHandle size2 = param("doubleRect2_size");
    ASSERT_TRUE(rect && rect2 && position && size && position2 && size2);
    const std::vector<double> fake = { 0., 1. };

    // an expression on the x of the position, keys on the height
    rect->setValueAtTime(10., 1., ViewSpec::all(), 3);
    rect->setValueAtTime(20., 2., ViewSpec::all(), 3);
    rect->setExpression(0, "frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( rect->getExpression(0).empty() );
    EXPECT_EQ( fake, keyTimes(position) );
    EXPECT_EQ( std::vector<double>({ 10., 20. }), keyTimes(size) );

    // an expression on the width only
    rect2->setExpression(2, "frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( rect2->getExpression(2).empty() );
    EXPECT_EQ( std::vector<double>(), keyTimes(position2) );
    EXPECT_EQ( fake, keyTimes(size2) );
}

// A dimension linked to a parameter with an expression has the fake keys too, as it is animating
// (kOfxParamPropIsAnimating, Tests/OfxParamAnimating_Test.cpp)
TEST_F(OfxParamKeysTest, LinkToExpression)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr master = knob("doubleTo");
    KnobDoublePtr linked = knob("double2DFrom");
    OfxParamHandle p = param("double2DFrom");
    ASSERT_TRUE(master && linked && p);
    master->setExpression(0, "frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( master->getExpression(0).empty() );
    ASSERT_TRUE( linked->slaveTo(1, master, 0) );
    EXPECT_EQ( std::vector<double>({ 0., 1. }), keyTimes(p) );
}

// paramDeleteKey and paramDeleteAllKeys are changes that "the plug-in itself has changed" (kOfxChangePluginEdited,
// ofxCore.h): the host issues kOfxActionInstanceChanged "with ... a reason indicating who triggered the change"
// (ofxParameter.rst), and a plug-in relies on the reason not to apply the side effects of a user edit. Natron
// reported them as kOfxChangeUserEdited (#1913).
TEST_F(OfxParamKeysTest, DeleteKeyIsPluginEdited)
{
    if ( skipped() ) {
        return;
    }
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    OfxParamHandle p = param("doubleFrom");
    ASSERT_TRUE(suite && p);
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 1., 0.25) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(p, 5., 0.75) );
    const std::string pluginEdited = "Params.instanceChanged.doubleFrom." kOfxChangePluginEdited;
    const std::string userEdited = "Params.instanceChanged.doubleFrom." kOfxChangeUserEdited;
    const int user = NatronTestPlugin::counter(userEdited);

    int plugin = NatronTestPlugin::counter(pluginEdited);
    ASSERT_EQ( kOfxStatOK, suite->paramDeleteKey(p, 5.) );
    EXPECT_LT( plugin, NatronTestPlugin::counter(pluginEdited) ) << "paramDeleteKey";
    plugin = NatronTestPlugin::counter(pluginEdited);
    ASSERT_EQ( kOfxStatOK, suite->paramDeleteAllKeys(p) );
    EXPECT_LT( plugin, NatronTestPlugin::counter(pluginEdited) ) << "paramDeleteAllKeys";
    EXPECT_EQ( user, NatronTestPlugin::counter(userEdited) );
}

#ifdef OFX_SUPPORTS_PARAMETRIC
TEST_F(OfxParamKeysTest, ParametricBadIndex)
{
    if ( skipped() ) {
        return;
    }
    ::OfxHost* host = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    const OfxParametricParameterSuiteV1* suite = (const OfxParametricParameterSuiteV1*)host->fetchSuite(host->host, kOfxParametricParameterSuite, 1);
    OfxParamHandle p = param("parametricFrom"); // one curve
    ASSERT_TRUE(suite && p);

    double value = 0.;
    int n = -1;
    double key = 0., keyValue = 0.;
    ASSERT_EQ( kOfxStatOK, suite->parametricParamDeleteAllControlPoints(p, 0) );
    EXPECT_EQ( kOfxStatOK, suite->parametricParamAddControlPoint(p, 0, 0., 0.5, 0.5, false) );
    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetNControlPoints(p, 0, 0., &n) );
    EXPECT_EQ(1, n);
    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetValue(p, 0, 0., 0.5, &value) );
    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetNthControlPoint(p, 0, 0., 0, &key, &keyValue) );

    // curve index 1 and -1 don't exist
    for (int curve = -1; curve <= 1; curve += 2) {
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamGetValue(p, curve, 0., 0.5, &value) ) << curve;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamGetNControlPoints(p, curve, 0., &n) ) << curve;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamGetNthControlPoint(p, curve, 0., 0, &key, &keyValue) ) << curve;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamSetNthControlPoint(p, curve, 0., 0, 0.5, 0.5, false) ) << curve;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamAddControlPoint(p, curve, 0., 0.25, 0.25, false) ) << curve;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamDeleteControlPoint(p, curve, 0) ) << curve;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamDeleteAllControlPoints(p, curve) ) << curve;
    }
    // control point 1 and -1 don't exist
    for (int nth = -1; nth <= 1; nth += 2) {
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamGetNthControlPoint(p, 0, 0., nth, &key, &keyValue) ) << nth;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamSetNthControlPoint(p, 0, 0., nth, 0.5, 0.5, false) ) << nth;
        EXPECT_EQ( kOfxStatErrBadIndex, suite->parametricParamDeleteControlPoint(p, 0, nth) ) << nth;
    }
    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetNControlPoints(p, 0, 0., &n) );
    EXPECT_EQ(1, n);
}

// Each function of the parametric suite, on a handle that is not a parametric param: kOfxStatErrBadHandle,
// no crash. A non-parametric descriptor gave kOfxStatErrBadIndex (its curve count is 0); a pointer that
// is not a param crashed before HostSupport's param magic number (openfx c4440285).
TEST_F(OfxParamKeysTest, ParametricBadHandle)
{
    if ( skipped() ) {
        return;
    }
    ::OfxHost* host = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    const OfxParametricParameterSuiteV1* suite = (const OfxParametricParameterSuiteV1*)host->fetchSuite(host->host, kOfxParametricParameterSuite, 1);
    OfxParamHandle parametric = param("parametricFrom");
    OfxParamHandle parametricDescriptor = paramDescriptor("parametricFrom");
    OfxParamHandle doubleInstance = param("doubleFrom");
    OfxParamHandle doubleDescriptor = paramDescriptor("doubleFrom");
    ASSERT_TRUE(suite && parametric && parametricDescriptor && doubleInstance && doubleDescriptor);
    // the handles are right: the parametric ones work
    int n = -1;
    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetNControlPoints(parametric, 0, 0., &n) );
    EXPECT_EQ( kOfxStatOK, suite->parametricParamGetNControlPoints(parametricDescriptor, 0, 0., &n) );

    // memory that is not a param: zeros, as large as a param (its magic number is at the start)
    std::vector<unsigned char> zeros(sizeof(OFX::Host::Param::Instance), 0);
    const struct
    {
        const char* what;
        OfxParamHandle handle;
    } bad[] = {
        { "NULL", 0 },
        { "zeroed memory", (OfxParamHandle)&zeros[0] },
        { "the property set of the parametric param", (OfxParamHandle)NatronTestPlugin::ofxParam(_node, "parametricFrom")->getPropHandle() },
        { "a double param instance", doubleInstance },
        { "a double param descriptor", doubleDescriptor },
    };
    for (std::size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        OfxParamHandle h = bad[i].handle;
        double value = 0., key = 0., keyValue = 0.;
        n = -1;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamGetValue(h, 0, 0., 0.5, &value) ) << bad[i].what;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamGetNControlPoints(h, 0, 0., &n) ) << bad[i].what;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamGetNthControlPoint(h, 0, 0., 0, &key, &keyValue) ) << bad[i].what;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamSetNthControlPoint(h, 0, 0., 0, 0.5, 0.5, false) ) << bad[i].what;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamAddControlPoint(h, 0, 0., 0.25, 0.25, false) ) << bad[i].what;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamDeleteControlPoint(h, 0, 0) ) << bad[i].what;
        EXPECT_EQ( kOfxStatErrBadHandle, suite->parametricParamDeleteAllControlPoints(h, 0) ) << bad[i].what;
    }
}

#endif
