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

// The UI order of the options of Choice params (kOfxParamPropChoiceOrder, OFX 1.5), #1137: "If the host
// supports this property, it should sort the options and the order list together, and display the options
// in increasing order" (ofxParameter.rst, "Setting Choice Param Order"). It "does not affect project storage
// or operation": the value is still the index of the option, and projects restore it by option string. The
// menus show the entries of a KnobChoice in KnobChoice::getDisplayOrder_mt_safe() (Gui/KnobGuiChoice.cpp).
// The test plug-in is Tests/OfxTestPlugin/NatronTestPluginChoice.cpp.
//
// HostSupport follows OFX 1.5.1 (ofxParam.h: "Default - Zero-based ordinal list of same length as
// OfxParamPropChoiceOption"): the property always has one value per option (an appended option gets its
// index, the order is cut when the options shrink), and a value the plug-in set is kept. Natron treats an
// order that sorts the options to 0..n-1 as the natural order (no explicit display order, #1898).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <string>
#include <thread>
#include <vector>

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

#include <ofxParam.h>
#include <ofxhParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/Transform.h"

#include "OfxTestPlugin.h"

// Tests/OfxTestPlugin/NatronTestPluginChoice.cpp
#define kNatronTestPluginChoiceOrder "net.natron.test.ChoiceOrder"

NATRON_NAMESPACE_USING

namespace {
typedef std::vector<int> Order;

NodePtr
createChoiceOrderNode(const NodeSerializationPtr& serialization = NodeSerializationPtr())
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginChoiceOrder, app->getProject() );

    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    if (serialization) {
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    }

    return app->createNode(args);
}

std::vector<std::string>
entryIDs(const KnobChoicePtr& knob)
{
    std::vector<std::string> ids;
    std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();

    for (std::size_t i = 0; i < entries.size(); ++i) {
        ids.push_back(entries[i].id);
    }

    return ids;
}

// the labels of the entries, in the order of the menu
std::vector<std::string>
displayedLabels(const KnobChoicePtr& knob)
{
    std::vector<std::string> labels;
    std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();
    Order order = knob->getDisplayOrder_mt_safe();

    for (std::size_t i = 0; i < order.size(); ++i) {
        labels.push_back( (order[i] >= 0 && order[i] < (int)entries.size()) ? entries[order[i]].label : std::string("?") );
    }

    return labels;
}

std::vector<std::string>
strings(const char* const* s,
        int n)
{
    return std::vector<std::string>(s, s + n);
}

// the values of kOfxParamPropChoiceOrder, as the plug-in gets them
Order
orderProperty(OfxPropertySetHandle props)
{
    const OfxPropertySuiteV1* suite = NatronTestPlugin::propertySuite();
    int n = 0;

    if (suite->propGetDimension(props, kOfxParamPropChoiceOrder, &n) != kOfxStatOK) {
        return Order(1, -1);
    }
    Order order(n);
    if ( (n > 0) && (suite->propGetIntN(props, kOfxParamPropChoiceOrder, n, order.data()) != kOfxStatOK) ) {
        return Order(1, -1);
    }

    return order;
}

// the property set of the param name of node
OfxPropertySetHandle
paramProperties(const NodePtr& node,
                const char* name)
{
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, name);
    OfxPropertySetHandle props = 0;

    if ( !param || (NatronTestPlugin::parameterSuite()->paramGetPropertySet(param->getHandle(), &props) != kOfxStatOK) ) {
        return 0;
    }

    return props;
}

class OfxChoiceOrderTest
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginChoiceOrder) ) {
            return;
        }
        _node = createChoiceOrderNode();
        ASSERT_TRUE( bool(_node) );
        _ordered = choiceKnob(_node, "ordered");
        ASSERT_TRUE( bool(_ordered) );
        OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(_node, "ordered");
        ASSERT_TRUE(param != 0);
        _orderedHandle = param->getHandle();
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(_orderedHandle, &_orderedProps) );
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        _ordered.reset();
        destroy(_node);
    }

    static void destroy(NodePtr& node)
    {
        if (node) {
            node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        node.reset();
    }

    static KnobChoicePtr choiceKnob(const NodePtr& node,
                                    const char* name)
    {
        return std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );
    }

    NodePtr _node;
    KnobChoicePtr _ordered;
    OfxParamHandle _orderedHandle = 0;
    OfxPropertySetHandle _orderedProps = 0;
};
} // anonymous namespace

#define SKIP_IF_NO_PLUGIN() \
    if (!_node) { \
        NatronTestPlugin::reportMissing(kNatronTestPluginChoiceOrder); \
        return; \
    }

// "To query whether a host supports this, a plugin should attempt to set the property and check the return
// status": HostSupport declares it on Choice params, so setting it succeeds (and Natron must then use it).
TEST_F(OfxChoiceOrderTest, PropertyIsAccepted)
{
    SKIP_IF_NO_PLUGIN();
    EXPECT_GE( NatronTestPlugin::counter("ChoiceOrder.orderSet"), 1 );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ChoiceOrder.orderFailed") );
}

// Options OptA, OptB, OptC, NewOpt with the order 0, 10, 30, 20 are displayed as OptA, OptB, NewOpt, OptC; the
// entries (and their indices, the values) keep the plug-in's order.
TEST_F(OfxChoiceOrderTest, DisplayOrder)
{
    SKIP_IF_NO_PLUGIN();
    const char* const ids[] = { "OptA", "OptB", "OptC", "NewOpt" };
    EXPECT_EQ( strings(ids, 4), entryIDs(_ordered) );
    const int expected[] = { 0, 1, 3, 2 };
    EXPECT_EQ( Order(expected, expected + 4), _ordered->getDisplayOrder_mt_safe() );
    const char* const labels[] = { "OptA", "OptB", "NewOpt", "OptC" };
    EXPECT_EQ( strings(labels, 4), displayedLabels(_ordered) );
    // the instance has the values of its descriptor
    const int values[] = { 0, 10, 30, 20 };
    EXPECT_EQ( Order(values, values + 4), orderProperty(_orderedProps) );
}

// Without the property, the order is OFX 1.5.1's default, 0..n-1: the options are displayed in their natural
// order, and the knob has no explicit display order.
TEST_F(OfxChoiceOrderTest, NaturalOrder)
{
    SKIP_IF_NO_PLUGIN();
    const int expected[] = { 0, 1, 2 };
    KnobChoicePtr natural = choiceKnob(_node, "natural");
    ASSERT_TRUE( bool(natural) );
    EXPECT_EQ( Order(expected, expected + 3), natural->getDisplayOrder_mt_safe() );
    EXPECT_TRUE( natural->getExplicitDisplayOrder_mt_safe().empty() );
    EXPECT_EQ( Order(expected, expected + 3), orderProperty( paramProperties(_node, "natural") ) );
}

// The plug-in sets the order of only some options (5 and 1 on P and Q of P, Q, R): the others keep their index
// (5, 1, 2), displayed as Q, R, P. An instance order with fewer values than options (5, 1) is completed the same
// way.
TEST_F(OfxChoiceOrderTest, PartialOrder)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr partial = choiceKnob(_node, "partialOrder");
    ASSERT_TRUE( bool(partial) );
    const int values[] = { 5, 1, 2 };
    EXPECT_EQ( Order(values, values + 3), orderProperty( paramProperties(_node, "partialOrder") ) );
    const int expected[] = { 1, 2, 0 };
    EXPECT_EQ( Order(expected, expected + 3), partial->getExplicitDisplayOrder_mt_safe() );
    const char* const labels[] = { "Q", "R", "P" };
    EXPECT_EQ( strings(labels, 3), displayedLabels(partial) );

    // the natural param's instance, with a short order
    KnobChoicePtr natural = choiceKnob(_node, "natural");
    ASSERT_TRUE( bool(natural) );
    OfxPropertySetHandle props = paramProperties(_node, "natural");
    ASSERT_TRUE(props != 0);
    const int shortOrder[] = { 5, 1 };
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetIntN(props, kOfxParamPropChoiceOrder, 2, shortOrder) );
    EXPECT_EQ( Order(values, values + 3), orderProperty(props) );
    EXPECT_EQ( Order(expected, expected + 3), natural->getExplicitDisplayOrder_mt_safe() );
    const char* const naturalLabels[] = { "Y", "Z", "X" };
    EXPECT_EQ( strings(naturalLabels, 3), displayedLabels(natural) );
}

// The same value twice (0, 1, 0: the plug-in set 0 as the order of C) is undefined behaviour: Natron keeps the
// natural order of the options that have the same value (A, C, B), and the values stay the option indices.
TEST_F(OfxChoiceOrderTest, DuplicateOrderValues)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr duplicate = choiceKnob(_node, "duplicate");
    ASSERT_TRUE( bool(duplicate) );
    OfxPropertySetHandle props = paramProperties(_node, "duplicate");
    ASSERT_TRUE(props != 0);
    const int values[] = { 0, 1, 0 };
    EXPECT_EQ( Order(values, values + 3), orderProperty(props) );
    const char* const labels[] = { "A", "C", "B" };
    EXPECT_EQ( strings(labels, 3), displayedLabels(duplicate) );
    duplicate->setValue(2);
    EXPECT_EQ( std::string("C"), duplicate->getActiveEntry().id );
    // more duplicates on the instance
    const int same[] = { 7, 7, 7 };
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetIntN(props, kOfxParamPropChoiceOrder, 3, same) );
    EXPECT_TRUE( duplicate->getExplicitDisplayOrder_mt_safe().empty() );
    const char* const natural[] = { "A", "B", "C" };
    EXPECT_EQ( strings(natural, 3), displayedLabels(duplicate) );
    EXPECT_EQ( 2, duplicate->getValue() );
}

// "the plugin will get the param value 2, as it did in its previous version": the value is the index of the
// option in the plug-in's list, whatever the display order.
TEST_F(OfxChoiceOrderTest, ValuesAreOptionIndices)
{
    SKIP_IF_NO_PLUGIN();
    _ordered->setValue(2);
    int value = -1;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(_orderedHandle, &value) );
    EXPECT_EQ(2, value);
    EXPECT_EQ( std::string("OptC"), _ordered->getActiveEntry().id );

    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_orderedHandle, 3) );
    EXPECT_EQ( 3, _ordered->getValue() );
    EXPECT_EQ( std::string("NewOpt"), _ordered->getActiveEntry().id );
}

// The plug-in changes the order of an instance: the menu follows.
TEST_F(OfxChoiceOrderTest, InstanceOrderChange)
{
    SKIP_IF_NO_PLUGIN();
    int populated = 0;
    QObject context; // disconnects the lambda at the end of the test
    QObject::connect( _ordered.get(), &KnobChoice::populated, &context, [&populated]() { ++populated; } );
    const int reversed[] = { 3, 2, 1, 0 };
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetIntN(_orderedProps, kOfxParamPropChoiceOrder, 4, reversed) );
    const int expected[] = { 3, 2, 1, 0 };
    EXPECT_EQ( Order(expected, expected + 4), _ordered->getDisplayOrder_mt_safe() );
    EXPECT_GE(populated, 1);
    // the values are unchanged
    const char* const ids[] = { "OptA", "OptB", "OptC", "NewOpt" };
    EXPECT_EQ( strings(ids, 4), entryIDs(_ordered) );
}

// The plug-in appends an option to an instance (kOfxParamPropChoiceOption): until the plug-in sets its order, the
// new option's order is its index (0, 10, 30, 20, 4: displayed second); the value the plug-in then sets is kept.
TEST_F(OfxChoiceOrderTest, AppendedOption)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetString(_orderedProps, kOfxParamPropChoiceOption, 4, "Late") );
    const int values[] = { 0, 10, 30, 20, 4 };
    EXPECT_EQ( Order(values, values + 5), orderProperty(_orderedProps) );
    const char* const appended[] = { "OptA", "Late", "OptB", "NewOpt", "OptC" };
    EXPECT_EQ( strings(appended, 5), displayedLabels(_ordered) );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetInt(_orderedProps, kOfxParamPropChoiceOrder, 4, 15) );
    const int set[] = { 0, 10, 30, 20, 15 };
    EXPECT_EQ( Order(set, set + 5), orderProperty(_orderedProps) );
    const char* const labels[] = { "OptA", "OptB", "Late", "NewOpt", "OptC" };
    EXPECT_EQ( strings(labels, 5), displayedLabels(_ordered) );
    // the value is the index of the option
    _ordered->setValue(4);
    int value = -1;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(_orderedHandle, &value) );
    EXPECT_EQ(4, value);
    EXPECT_EQ( std::string("Late"), _ordered->getActiveEntry().id );
}

// The plug-in shrinks the options of an instance to OptA, OptB: the order is cut (0, 10, the natural order);
// an option appended then gets its index (0, 10, 2: displayed second).
TEST_F(OfxChoiceOrderTest, ShrunkOptions)
{
    SKIP_IF_NO_PLUGIN();
    const char* const kept[] = { "OptA", "OptB" };
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetStringN(_orderedProps, kOfxParamPropChoiceOption, 2, kept) );
    EXPECT_EQ( strings(kept, 2), entryIDs(_ordered) );
    const int cut[] = { 0, 10 };
    EXPECT_EQ( Order(cut, cut + 2), orderProperty(_orderedProps) );
    EXPECT_TRUE( _ordered->getExplicitDisplayOrder_mt_safe().empty() );
    EXPECT_EQ( strings(kept, 2), displayedLabels(_ordered) );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetString(_orderedProps, kOfxParamPropChoiceOption, 2, "Again") );
    const int values[] = { 0, 10, 2 };
    EXPECT_EQ( Order(values, values + 3), orderProperty(_orderedProps) );
    const char* const labels[] = { "OptA", "Again", "OptB" };
    EXPECT_EQ( strings(labels, 3), displayedLabels(_ordered) );
}

// A reset of the order gives 0..n-1 (the natural order); a reset of the options gives no options and no order.
TEST_F(OfxChoiceOrderTest, Reset)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propReset(_orderedProps, kOfxParamPropChoiceOrder) );
    const int natural[] = { 0, 1, 2, 3 };
    EXPECT_EQ( Order(natural, natural + 4), orderProperty(_orderedProps) );
    EXPECT_TRUE( _ordered->getExplicitDisplayOrder_mt_safe().empty() );
    const char* const labels[] = { "OptA", "OptB", "OptC", "NewOpt" };
    EXPECT_EQ( strings(labels, 4), displayedLabels(_ordered) );

    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propReset(_orderedProps, kOfxParamPropChoiceOption) );
    EXPECT_TRUE( orderProperty(_orderedProps).empty() );
    EXPECT_TRUE( _ordered->getEntries_mt_safe().empty() );
    EXPECT_TRUE( _ordered->getDisplayOrder_mt_safe().empty() );
}

// A copy of a param (KnobI::createDuplicateOnHolder(), e.g. a param exported to a group) takes its explicit display
// order: none for a param without an order (0..n-1), the plug-in's order otherwise.
TEST_F(OfxChoiceOrderTest, CopyTakesExplicitOrder)
{
    SKIP_IF_NO_PLUGIN();
    NodePtr other = createChoiceOrderNode();
    ASSERT_TRUE( bool(other) );
    KnobChoicePtr natural = choiceKnob(_node, "natural");
    ASSERT_TRUE( bool(natural) );
    KnobChoicePtr naturalCopy = std::dynamic_pointer_cast<KnobChoice>(
        natural->createDuplicateOnHolder(other->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                         false /*makeAlias*/, "naturalCopy", "naturalCopy", std::string(),
                                         true /*refreshParams*/, true /*isUserKnob*/) );
    ASSERT_TRUE( bool(naturalCopy) );
    EXPECT_TRUE( naturalCopy->getExplicitDisplayOrder_mt_safe().empty() );
    EXPECT_EQ( displayedLabels(natural), displayedLabels(naturalCopy) );
    KnobChoicePtr orderedCopy = std::dynamic_pointer_cast<KnobChoice>(
        _ordered->createDuplicateOnHolder(other->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                          false /*makeAlias*/, "orderedCopy", "orderedCopy", std::string(),
                                          true /*refreshParams*/, true /*isUserKnob*/) );
    ASSERT_TRUE( bool(orderedCopy) );
    const int expected[] = { 0, 1, 3, 2 };
    EXPECT_EQ( Order(expected, expected + 4), orderedCopy->getExplicitDisplayOrder_mt_safe() );
    EXPECT_EQ( displayedLabels(_ordered), displayedLabels(orderedCopy) );
    naturalCopy.reset();
    orderedCopy.reset();
    destroy(other);
}

// The display order doesn't change what the project stores (the index and the option string): "Note that
// kOfxParamPropChoiceOrder does not affect project storage or operation" (ofxParameter.rst). The plug-in gives no
// option IDs, so a project restores the saved index, "since the host should only store the index", whatever the
// option at that index is now called (#1876; it was found by its text). See also Tests/OfxChoiceRestore_Test.cpp.
TEST_F(OfxChoiceOrderTest, ProjectRestoresTheSavedIndex)
{
    SKIP_IF_NO_PLUGIN();
    _ordered->setValue(2); // OptC
    NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::saveNode(_node) );
    bool found = false;
    for (NodeSerialization::KnobValues::const_iterator it = loaded->getKnobsValues().begin(); it != loaded->getKnobsValues().end(); ++it) {
        if ( (*it)->getName() == "ordered" ) {
            const ChoiceExtraData* data = dynamic_cast<const ChoiceExtraData*>( (*it)->getExtraData() );
            ASSERT_TRUE(data != 0);
            EXPECT_EQ( std::string("OptC"), data->_choiceString );
            // the index saved by a version of the plug-in whose first option was called OptC
            KnobChoicePtr serializedKnob = std::dynamic_pointer_cast<KnobChoice>( (*it)->getKnob() );
            ASSERT_TRUE( bool(serializedKnob) );
            serializedKnob->setValue(0);
            found = true;
        }
    }
    ASSERT_TRUE(found);
    NodePtr restored = createChoiceOrderNode(loaded);
    ASSERT_TRUE( bool(restored) );
    KnobChoicePtr knob = choiceKnob(restored, "ordered");
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 0, knob->getValue() );
    EXPECT_EQ( std::string("OptA"), knob->getActiveEntry().id );
    const int expected[] = { 0, 1, 3, 2 };
    EXPECT_EQ( Order(expected, expected + 4), knob->getDisplayOrder_mt_safe() );
    destroy(restored);
}

// KnobChoice: an order that is not a permutation of the entry indices, or the identity, gives the natural order;
// appended entries are displayed last; resetChoices() and populateChoices() without an order give the natural order;
// setDisplayOrder() emits populated() only if the order changed.
TEST_F(OfxChoiceOrderTest, KnobChoiceDisplayOrder)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("displayOrderTest"), 1);
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    const int natural[] = { 0, 1, 2 };
    const int valid[] = { 2, 0, 1 };
    const int duplicate[] = { 0, 0, 1 };
    const int outOfRange[] = { 0, 1, 3 };
    knob->populateChoices( entries, Order(valid, valid + 3) );
    EXPECT_EQ( Order(valid, valid + 3), knob->getDisplayOrder_mt_safe() );
    knob->populateChoices( entries, Order(duplicate, duplicate + 3) );
    EXPECT_EQ( Order(natural, natural + 3), knob->getDisplayOrder_mt_safe() );
    knob->populateChoices( entries, Order(outOfRange, outOfRange + 3) );
    EXPECT_EQ( Order(natural, natural + 3), knob->getDisplayOrder_mt_safe() );
    knob->populateChoices( entries, Order(valid, valid + 2) );
    EXPECT_EQ( Order(natural, natural + 3), knob->getDisplayOrder_mt_safe() );
    // the identity is the natural order: no explicit display order (#1898)
    knob->populateChoices( entries, Order(natural, natural + 3) );
    EXPECT_EQ( Order(natural, natural + 3), knob->getDisplayOrder_mt_safe() );
    EXPECT_TRUE( knob->getExplicitDisplayOrder_mt_safe().empty() );

    knob->populateChoices( entries, Order(valid, valid + 3) );
    knob->appendChoice( ChoiceOption("d") );
    const int appended[] = { 2, 0, 1, 3 };
    EXPECT_EQ( Order(appended, appended + 4), knob->getDisplayOrder_mt_safe() );

    int populated = 0;
    QObject context; // disconnects the lambda at the end of the test
    QObject::connect( knob.get(), &KnobChoice::populated, &context, [&populated]() { ++populated; } );
    knob->setDisplayOrder( Order(appended, appended + 4) );
    EXPECT_EQ(0, populated);
    const int reversed[] = { 3, 2, 1, 0 };
    knob->setDisplayOrder( Order(reversed, reversed + 4) );
    EXPECT_EQ(1, populated);
    EXPECT_EQ( Order(reversed, reversed + 4), knob->getDisplayOrder_mt_safe() );
    const int identity[] = { 0, 1, 2, 3 };
    knob->setDisplayOrder( Order(identity, identity + 4) );
    EXPECT_EQ(2, populated);
    EXPECT_TRUE( knob->getExplicitDisplayOrder_mt_safe().empty() );
    knob->setDisplayOrder( Order() ); // the same (natural) order
    EXPECT_EQ(2, populated);

    knob->populateChoices(entries);
    EXPECT_EQ( Order(natural, natural + 3), knob->getDisplayOrder_mt_safe() );
    knob->resetChoices();
    EXPECT_TRUE( knob->getDisplayOrder_mt_safe().empty() );
}

// The tooltip lists the options in the order of the menu ("display the options in increasing order"), and
// getExplicitDisplayOrder_mt_safe() (the order that copies take) is empty without an order.
TEST_F(OfxChoiceOrderTest, TooltipAndExplicitOrder)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("tooltipOrderTest"), 1);
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a", "", "help a") );
    entries.push_back( ChoiceOption("b", "", "help b") );
    entries.push_back( ChoiceOption("c", "", "help c") );
    knob->populateChoices(entries);
    EXPECT_TRUE( knob->getExplicitDisplayOrder_mt_safe().empty() );
    EXPECT_EQ( std::string("a: help a\nb: help b\nc: help c"), knob->getHintToolTipFull() );
    const int order[] = { 2, 0, 1 };
    knob->populateChoices( entries, Order(order, order + 3) );
    EXPECT_EQ( Order(order, order + 3), knob->getExplicitDisplayOrder_mt_safe() );
    EXPECT_EQ( std::string("c: help c\na: help a\nb: help b"), knob->getHintToolTipFull() );
    // the order of "ordered" was set by the plug-in
    const int expected[] = { 0, 1, 3, 2 };
    EXPECT_EQ( Order(expected, expected + 4), _ordered->getExplicitDisplayOrder_mt_safe() );
    EXPECT_TRUE( choiceKnob(_node, "natural")->getExplicitDisplayOrder_mt_safe().empty() );
}

// Regression test: the options of an animated Choice param change (a plug-in rebuilds its menu, Natron refreshes a
// layer menu). None of its keyframes is added or removed, each keeps its option, and the menu shows the option at the
// current frame, which the render gets. Before the fix, the value was set again (KnobChoice::findAndSetOldChoice()),
// which, on an animated knob, sets a keyframe at the current frame.
TEST_F(OfxChoiceOrderTest, AnimatedOptionsChangeAddsNoKeyframe)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("animatedOptionsTest"), 1);
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    knob->populateChoices(entries);
    ASSERT_TRUE( knob->isAnimationEnabled() );
    const double now = knob->getCurrentTime();
    knob->setValueAtTime(now + 10., 2, ViewSpec::all(), 0);
    knob->setValueAtTime(now + 20., 1, ViewSpec::all(), 0);
    ASSERT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
    // b, c, d
    entries.erase( entries.begin() );
    entries.push_back( ChoiceOption("d") );
    knob->populateChoices(entries);
    EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( 1, knob->getValueAtTime(now + 10.) ); // c
    EXPECT_EQ( 0, knob->getValueAtTime(now + 20.) ); // b
    EXPECT_EQ( 1, knob->getValueAtTime(now) );
    EXPECT_EQ( std::string("c"), knob->getActiveEntry().id );
}

// A Choice param whose options have IDs (as an OFX Choice with kOfxParamPropChoiceEnum, or a menu of layers): its
// keyframes follow their options when the options change. A keyframe whose option is not there gets the default (as
// the value, #2624), and keeps its option (a project saves it), which it gets when the option comes back.
TEST_F(OfxChoiceOrderTest, KeyframesFollowOptionIDs)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("keyframeIDsTest"), 1);
    ASSERT_EQ(KnobChoice::eOptionRestorationMatch, knob->getOptionRestoration());
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    knob->populateChoices(entries);
    knob->setValueAtTime(10., 2, ViewSpec::all(), 0); // c
    knob->setValueAtTime(20., 0, ViewSpec::all(), 0); // a
    // a, b: c is missing
    knob->populateChoices( std::vector<ChoiceOption>( entries.begin(), entries.begin() + 2 ) );
    EXPECT_EQ( 0, knob->getValueAtTime(10.) ); // the default, a
    EXPECT_EQ( 0, knob->getValueAtTime(20.) );
    const std::map<double, std::string> saved = { { 10., "c" }, { 20., "a" } };
    ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
    EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    // c, a, b
    std::vector<ChoiceOption> reordered;
    reordered.push_back( ChoiceOption("c") );
    reordered.push_back( ChoiceOption("a") );
    reordered.push_back( ChoiceOption("b") );
    knob->populateChoices(reordered);
    EXPECT_EQ( 0, knob->getValueAtTime(10.) );
    EXPECT_EQ( 1, knob->getValueAtTime(20.) );
    EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
}

// The undo commands of the curve editor, the dope sheet and Paste Animation put the keyframes back: by setting them
// again (the undo of a deletion), or by cloning the old curve (the undo of a transform or of a keyframe edit). The
// keyframes then get back the options that they kept while they were missing (ChoiceKeyframeOptionStates,
// KnobChoice::setKeyframeOptionIDs()), and a clone keeps those of the keyframes that it doesn't change. A transform moves
// the option with its keyframe; removeAnimation() drops them all.
TEST_F(OfxChoiceOrderTest, UndoKeepsMissingKeyframeOptions)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("undoOptionsTest"), 1);
    ASSERT_EQ(KnobChoice::eOptionRestorationMatch, knob->getOptionRestoration());
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    knob->populateChoices(entries);
    knob->setValueAtTime(10., 2, ViewSpec::all(), 0); // c
    knob->setValueAtTime(20., 0, ViewSpec::all(), 0); // a
    knob->setValueAtTime(30., 1, ViewSpec::all(), 0); // b
    // a, b: c is missing, the keyframe at the frame 10 keeps it
    knob->populateChoices( std::vector<ChoiceOption>( entries.begin(), entries.begin() + 2 ) );
    const std::map<double, std::string> saved = { { 10., "c" }, { 20., "a" }, { 30., "b" } };
    ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
    ASSERT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    const CurvePtr curve = knob->getCurve(ViewIdx(0), 0, true);
    ASSERT_TRUE( bool(curve) );

    // a deletion and its undo, which sets the keyframe again (KnobGui::setKeyframes())
    {
        ChoiceKeyframeOptionStates states;
        states.record(knob);
        KeyFrame deleted;
        ASSERT_TRUE( curve->getKeyFrameWithTime(10., &deleted) );
        static_cast<KnobI*>( knob.get() )->deleteValueAtTime(eCurveChangeReasonInternal, 10., ViewSpec::all(), 0, true);
        ASSERT_TRUE( knob->setKeyFrame(deleted, ViewSpec::all(), 0, eValueChangedReasonUserEdited) );
        EXPECT_EQ( std::string("a"), knob->getKeyframeOptionIDs()[0][10.] ); // set: the keyframe has the default, a
        states.restore();
        EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    }
    // a transform of the keyframe at the frame 10 to the frame 15, and its undo, which clones the old curve
    {
        ChoiceKeyframeOptionStates states;
        states.record(knob);
        const Curve old(*curve);
        KeyFrame moved;
        const Transform::Matrix3x3 matrix = Transform::matTransformCanonical(5., 0., 1., 1., 0., 0., true, 0., 0., 0.);
        ASSERT_TRUE( knob->transformValueAtTime(eCurveChangeReasonInternal, 10., ViewSpec::all(), 0, matrix, &moved) );
        ASSERT_EQ( 15., moved.getTime() );
        const std::map<double, std::string> transformed = { { 15., "c" }, { 20., "a" }, { 30., "b" } };
        EXPECT_EQ( transformed, knob->getKeyframeOptionIDs()[0] );
        knob->cloneCurve(ViewSpec::all(), 0, old);
        EXPECT_EQ( std::string("a"), knob->getKeyframeOptionIDs()[0][10.] ); // the cloned keyframe, at the default a
        states.restore();
        EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    }
    // a clone that doesn't change the keyframe keeps its option
    {
        const Curve same(*curve);
        knob->cloneCurve(ViewSpec::all(), 0, same);
        EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    }
    // the option comes back: the keyframe gets it
    knob->populateChoices(entries);
    EXPECT_EQ( 2, knob->getValueAtTime(10.) );
    EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );

    // removeAnimation() drops the options with the keyframes: a new keyframe on the index that c had gets the option there
    knob->populateChoices( std::vector<ChoiceOption>( entries.begin(), entries.begin() + 2 ) );
    knob->removeAnimation(ViewSpec::all(), 0);
    EXPECT_TRUE( knob->getKeyframeOptionIDs().empty() );
    knob->setValueAtTime(10., 2, ViewSpec::all(), 0);
    EXPECT_EQ( std::string(), knob->getKeyframeOptionIDs()[0][10.] );
}

// A menu that was never set has no active entry, and is not saved however its options change (#2744). The undo of a
// value set in the panel and of Paste Value set the old value again, then put back the active entry recorded before
// (ChoiceActiveEntryState): the menu stays never set. Reset to Default makes a menu never set again.
TEST_F(OfxChoiceOrderTest, UndoAndResetKeepAMenuNeverSet)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("neverSetTest"), 1);
    ASSERT_EQ(KnobChoice::eOptionRestorationMatch, knob->getOptionRestoration());
    std::vector<ChoiceOption> before;
    before.push_back( ChoiceOption("none") );
    before.push_back( ChoiceOption("b") );
    std::vector<ChoiceOption> after;
    after.push_back( ChoiceOption("color") );
    after.push_back( ChoiceOption("b") );
    knob->populateChoices(before);
    ASSERT_EQ( std::string(), knob->getActiveEntryIfSet().id );

    // a value set, then its undo: the menu is never set, and the new options leave nothing to save
    {
        ChoiceActiveEntryState state;
        state.record(knob);
        knob->setValue(1);
        knob->setValue(0);
        EXPECT_EQ( std::string("none"), knob->getActiveEntryIfSet().id );
        state.restore();
        EXPECT_EQ( std::string(), knob->getActiveEntryIfSet().id );
        knob->populateChoices(after);
        EXPECT_EQ( std::string(), knob->getPendingOptionID() );
    }
    // a menu that was set keeps its missing option through a value set and its undo
    {
        knob->populateChoices(before);
        knob->setValue(1);
        knob->setValue(0); // none (a value set to the value it has already doesn't set the menu)
        knob->populateChoices(after);
        ASSERT_EQ( std::string("none"), knob->getPendingOptionID() );
        ChoiceActiveEntryState state;
        state.record(knob);
        knob->setValue(1);
        knob->setValue(0);
        state.restore();
        EXPECT_EQ( std::string("none"), knob->getPendingOptionID() );
    }
    // Reset to Default: never set again
    knob->populateChoices(before);
    knob->setValue(1);
    knob->resetToDefaultValue(0);
    EXPECT_EQ( 0, knob->getValue() );
    EXPECT_EQ( std::string(), knob->getActiveEntryIfSet().id );
    knob->populateChoices(after);
    EXPECT_EQ( std::string(), knob->getPendingOptionID() );
}

// The active entry of a menu is its dimension 0's (KnobChoice::onInternalValueChanged()): a copy into another dimension
// (a link or an unlink of that dimension only) leaves it, a copy of dimension 0 or of all dimensions copies it, and a
// copy of another dimension into dimension 0 makes the menu never set.
TEST_F(OfxChoiceOrderTest, CloneOfAnotherDimensionKeepsTheActiveEntry)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("dimTest"), 2);
    KnobChoicePtr other = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("dimOther"), 2);
    ASSERT_EQ(KnobChoice::eOptionRestorationMatch, knob->getOptionRestoration());
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("x") );
    entries.push_back( ChoiceOption("y") );
    entries.push_back( ChoiceOption("z") );
    knob->populateChoices(entries);
    other->populateChoices(entries);
    knob->setValue(1, ViewSpec::all(), 0); // y
    other->setValue(2, ViewSpec::all(), 0); // z
    other->setValue(1, ViewSpec::all(), 1);
    ASSERT_EQ( std::string("y"), knob->getActiveEntryIfSet().id );
    ASSERT_EQ( std::string("z"), other->getActiveEntryIfSet().id );

    knob->clone(other.get(), 1, 1);
    EXPECT_EQ( 1, knob->getValue(1) );
    EXPECT_EQ( std::string("y"), knob->getActiveEntryIfSet().id );
    EXPECT_FALSE( knob->cloneAndCheckIfChanged(other.get(), 1, 1) );
    EXPECT_EQ( std::string("y"), knob->getActiveEntryIfSet().id );
    knob->clone(other.get(), 0., nullptr, 1, 1);
    EXPECT_EQ( std::string("y"), knob->getActiveEntryIfSet().id );

    knob->clone(other.get(), 0, 0);
    EXPECT_EQ( 2, knob->getValue(0) );
    EXPECT_EQ( std::string("z"), knob->getActiveEntryIfSet().id );

    // a copy of dimension 1 into dimension 0: its value has no active entry, the menu is never set and shows its option
    knob->clone(other.get(), 0, 1);
    EXPECT_EQ( 1, knob->getValue(0) );
    EXPECT_EQ( std::string(), knob->getActiveEntryIfSet().id );
    EXPECT_EQ( std::string("y"), knob->getActiveEntry().id );
}

namespace {
// A holder that can be set to render, as an effect whose node renders in the GUI: the values set then are queued
// (KnobHolder::isSetValueCurrentlyPossible())
class RenderingHolder
    : public KnobHolder
{
public:
    RenderingHolder()
        : KnobHolder( appPTR->getTopLevelInstance() )
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}

    void setRendering(bool rendering) { _rendering = rendering; }

protected:
    virtual bool canSetValue() const OVERRIDE FINAL { return !_rendering; }

private:
    bool _rendering = false;
};
} // anonymous namespace

// Regression test: a plug-in rebuilds the options of a StrChoice param one at a time while its node renders, when the
// values set are queued: each change of the options reads the keyframes as the previous one left them. Before the fix,
// the remap queued its sets, and the next change of the options read the old indices. This covers the internal curve
// only (the holder has no GUI, so it has no GUI curve); a knob without a KnobGui keeps the residual limitation that the
// values queued with the old indices are set again when the render ends (dequeueValuesSet()), as static values are.
TEST_F(OfxChoiceOrderTest, KeyframesFollowOptionsDuringRender)
{
    SKIP_IF_NO_PLUGIN();
    RenderingHolder holder;
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(&holder, std::string("renderingTest"), 1);
    knob->setOptionRestoration(KnobChoice::eOptionRestorationExactIDOrDefault);
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    knob->populateChoices(entries);
    knob->setValueAtTime(5., 2, ViewSpec::all(), 0); // c
    holder.setRendering(true);
    ASSERT_FALSE( holder.isSetValueCurrentlyPossible() );
    const CurvePtr curve = knob->getCurve(ViewIdx(0), 0, true);
    ASSERT_TRUE( bool(curve) );
    KeyFrame key;
    // reset, then b, then b and c
    knob->resetChoices();
    knob->populateChoices( std::vector<ChoiceOption>( entries.begin() + 1, entries.begin() + 2 ) );
    ASSERT_TRUE( curve->getKeyFrameWithTime(5., &key) );
    EXPECT_EQ( 0., key.getValue() ); // the default, while c is missing
    knob->populateChoices( std::vector<ChoiceOption>( entries.begin() + 1, entries.end() ) );
    ASSERT_TRUE( curve->getKeyFrameWithTime(5., &key) );
    EXPECT_EQ( 1., key.getValue() ); // c
    holder.setRendering(false);
    knob->dequeueValuesSet(true);
    EXPECT_EQ( 1, knob->getValueAtTime(5.) );
    const std::map<double, std::string> saved = { { 5., "c" } };
    EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    knob.reset();
}

// An undo or a reset during a render, when the values set are queued until the render is over (dequeueValuesSet(),
// which makes the option of the value the active entry): a menu that was never set stays so, unless a value was set
// after the undo or the reset.
TEST_F(OfxChoiceOrderTest, UndoAndResetDuringRenderKeepAMenuNeverSet)
{
    SKIP_IF_NO_PLUGIN();
    RenderingHolder holder;
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(&holder, std::string("renderingNeverSet"), 1);
    ASSERT_EQ(KnobChoice::eOptionRestorationMatch, knob->getOptionRestoration());
    std::vector<ChoiceOption> before;
    before.push_back( ChoiceOption("none") );
    before.push_back( ChoiceOption("b") );
    std::vector<ChoiceOption> after;
    after.push_back( ChoiceOption("color") );
    after.push_back( ChoiceOption("b") );

    // a value set, then its undo during a render
    knob->populateChoices(before);
    {
        ChoiceActiveEntryState state;
        state.record(knob);
        knob->setValue(1);
        holder.setRendering(true);
        knob->setValue(0); // queued
        state.restore();
        holder.setRendering(false);
        knob->dequeueValuesSet(false);
        EXPECT_EQ( 0, knob->getValue() );
        EXPECT_EQ( std::string(), knob->getActiveEntryIfSet().id );
        knob->populateChoices(after);
        EXPECT_EQ( std::string(), knob->getPendingOptionID() );
    }
    // a value set after the undo, during the same render: the menu is set to it
    knob->populateChoices(before);
    {
        ChoiceActiveEntryState state;
        state.record(knob);
        knob->setValue(1);
        holder.setRendering(true);
        knob->setValue(0); // queued
        state.restore();
        knob->setValue(1); // queued after the undo
        holder.setRendering(false);
        knob->dequeueValuesSet(false);
        EXPECT_EQ( 1, knob->getValue() );
        EXPECT_EQ( std::string("b"), knob->getActiveEntryIfSet().id );
    }
    // Reset to default during a render
    knob->populateChoices(before);
    knob->setValue(1);
    holder.setRendering(true);
    knob->resetToDefaultValue(0); // queued
    holder.setRendering(false);
    knob->dequeueValuesSet(false);
    EXPECT_EQ( 0, knob->getValue() );
    EXPECT_EQ( std::string(), knob->getActiveEntryIfSet().id );
    knob->populateChoices(after);
    EXPECT_EQ( std::string(), knob->getPendingOptionID() );
    knob.reset();
}

namespace {
// A holder whose value-change handler selects the 2nd option of a menu when it is reset, as the refresh of a mask channel
// menu selects Color.A by its ID on an alpha-only input: by a set of the value, or, with byActiveEntry, as
// Node::refreshChannelSelectors() does, by setting the active entry and the options once the reset has set the default
// (no set of its own, which a reset queued during a render would queue or dequeue)
class ResetHandlerHolder
    : public RenderingHolder
{
public:
    KnobChoice* menu = nullptr;
    bool byActiveEntry = false;
    int defaultValue = 0;
    std::vector<ChoiceOption> options;

protected:
    virtual bool onKnobValueChanged(KnobI* k,
                                    ValueChangedReasonEnum reason,
                                    double /*time*/,
                                    ViewSpec /*view*/,
                                    bool /*originatedFromMainThread*/) OVERRIDE FINAL
    {
        if ( (k == menu) && (reason == eValueChangedReasonRestoreDefault) ) {
            if (!byActiveEntry) {
                menu->setValue(1);
            } else if (menu->getValue() == defaultValue) {
                menu->setActiveEntry(options[1]);
                menu->populateChoices(options);
            }

            return true;
        }

        return false;
    }
};
} // anonymous namespace

// A reset whose value-change handler chooses another option than the default keeps that option as its active entry
// (#3098): the menu kept an empty active entry, whose index was then another option (Color.R) once the menu had more
// options. A reset queued during a render: the handler runs when the value is queued, and not again when it is set
// once the render is over, so its choice is the value that the reset reads (that part covers the queued path), also
// for a handler that sets the active entry and the options, as refreshChannelSelectors() does.
TEST_F(OfxChoiceOrderTest, ResetKeepsTheOptionItsHandlerChose)
{
    SKIP_IF_NO_PLUGIN();
    ResetHandlerHolder holder;
    holder.initializeKnobsPublic(); // (the value-change handlers run only after it)
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(&holder, std::string("resetHandler"), 1);
    holder.menu = knob.get();
    std::vector<ChoiceOption> alpha;
    alpha.push_back( ChoiceOption("None") );
    alpha.push_back( ChoiceOption("Color.A") );
    std::vector<ChoiceOption> rgba;
    rgba.push_back( ChoiceOption("None") );
    rgba.push_back( ChoiceOption("Color.R") );
    rgba.push_back( ChoiceOption("Color.G") );
    rgba.push_back( ChoiceOption("Color.B") );
    rgba.push_back( ChoiceOption("Color.A") );
    knob->populateChoices(rgba);
    knob->setDefaultValue(4); // Color.A of an RGBA input
    holder.defaultValue = 4;
    holder.options = alpha;
    for (bool byActiveEntry : { false, true }) {
        holder.byActiveEntry = byActiveEntry;
        for (bool rendering : { false, true }) {
            knob->populateChoices(alpha);
            knob->setValue(0);
            holder.setRendering(rendering);
            knob->resetToDefaultValue(0); // queued during a render
            holder.setRendering(false);
            knob->dequeueValuesSet(false);
            EXPECT_EQ( 1, knob->getValue() ) << "byActiveEntry: " << byActiveEntry << ", rendering: " << rendering;
            EXPECT_EQ( std::string("Color.A"), knob->getActiveEntryIfSet().id ) << "byActiveEntry: " << byActiveEntry
                                                                                << ", rendering: " << rendering;
            knob->populateChoices(rgba);
            EXPECT_EQ( 4, knob->getValue() ) << "byActiveEntry: " << byActiveEntry << ", rendering: " << rendering;
        }
    }
    // A reset on another thread while the node renders (ChoiceParam.restoreDefaultValue() in a Python callback of the
    // render), of a menu whose value is the default: the active entry is restored on the main thread, where it stays the
    // option of the value when the render is over (before, the reset restored it on that thread, which asserts).
    knob->setValue(4);
    holder.setRendering(true);
    std::thread render([&knob]() {
        knob->resetToDefaultValue(0); // queued
    });
    render.join();
    holder.setRendering(false);
    knob->dequeueValuesSet(false);
    KnobHolder::handleChangesPostedToMainThread(); // the restore posted to the main thread
    EXPECT_EQ( 4, knob->getValue() );
    EXPECT_EQ( std::string("Color.A"), knob->getActiveEntryIfSet().id );
    knob.reset();
}

// A dynamic menu with a default other than its first option, created as OfxChoiceInstance creates it (its options,
// then its default, with the value changes blocked, then its restoration and options mode), is set to its default
// option, as in Natron 2.5: it follows it when an option is inserted before it. A reset gives it that state again; a
// menu whose default is its first option is never set after a reset.
TEST_F(OfxChoiceOrderTest, NewMenuWithADefaultFollowsItsOption)
{
    SKIP_IF_NO_PLUGIN();
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("defaultTest"), 1);
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    knob->populateChoices(entries);
    knob->blockValueChanges();
    knob->setDefaultValue(2, 0); // c
    knob->unblockValueChanges();
    knob->setHostCanAddOptions(true);
    knob->setFixedOptions(false);
    ASSERT_EQ(KnobChoice::eOptionRestorationMatch, knob->getOptionRestoration());
    EXPECT_EQ( 2, knob->getValue() );
    EXPECT_EQ( std::string("c"), knob->getActiveEntryIfSet().id );
    // an option inserted before c
    std::vector<ChoiceOption> inserted;
    inserted.push_back( ChoiceOption("a") );
    inserted.push_back( ChoiceOption("new") );
    inserted.push_back( ChoiceOption("b") );
    inserted.push_back( ChoiceOption("c") );
    knob->populateChoices(inserted);
    EXPECT_EQ( 3, knob->getValue() );
    EXPECT_EQ( std::string("c"), knob->getActiveEntry().id );

    // a reset: the default option, set (at index 2 now)
    knob->resetToDefaultValue(0);
    EXPECT_EQ( 2, knob->getValue() );
    EXPECT_EQ( std::string("b"), knob->getActiveEntryIfSet().id );
    // also when the value is the default already, and its option is missing (a menu of its own, set to c by a value
    // set, whatever its creation left)
    {
        KnobChoicePtr missing = AppManager::createKnob<KnobChoice>(_node->getEffectInstance().get(), std::string("defaultMissingTest"), 1);
        missing->populateChoices(entries);
        missing->blockValueChanges();
        missing->setDefaultValue(2, 0); // c
        missing->unblockValueChanges();
        missing->setHostCanAddOptions(true);
        missing->setFixedOptions(false);
        missing->setValue(1);
        missing->setValue(2); // c
        std::vector<ChoiceOption> withoutC( entries.begin(), entries.begin() + 2 );
        withoutC.push_back( ChoiceOption("d") );
        missing->populateChoices(withoutC); // a, b, d: c is missing, at the index 2
        ASSERT_EQ( std::string("c"), missing->getPendingOptionID() );
        ASSERT_EQ( 2, missing->getValue() );
        missing->resetToDefaultValue(0);
        EXPECT_EQ( std::string(), missing->getPendingOptionID() );
        EXPECT_EQ( std::string("d"), missing->getActiveEntryIfSet().id );
    }

    // a default of 0: never set after a reset
    knob->setDefaultValue(0, 0);
    knob->setValue(1);
    knob->resetToDefaultValue(0);
    EXPECT_EQ( 0, knob->getValue() );
    EXPECT_EQ( std::string(), knob->getActiveEntryIfSet().id );
}

// A reset on another thread (ChoiceParam.restoreDefaultValue() in a Python callback of a render) of a menu whose value
// is already the default and that shows a missing option clears it, as NewMenuWithADefaultFollowsItsOption's reset on
// the main thread does: set at once (NatronRenderer, or a node that doesn't render), or queued while the node renders,
// with the main thread's restore before or after the end of the render. The restore goes with the holder's changes,
// which KnobHolder::handleChangesPostedToMainThread() handles, as a NatronRenderer render does, with no event loop.
// Before, the reset cleared it on that thread, which asserts, and then left it to the event loop, which NatronRenderer
// doesn't run, so that the project saved the missing option again. A menu whose value isn't the default (it shows an
// option that it has) gets the default's option from the value that the reset changes.
TEST_F(OfxChoiceOrderTest, ResetOnAnotherThreadClearsAMissingOption)
{
    SKIP_IF_NO_PLUGIN();
    RenderingHolder holder;
    std::vector<ChoiceOption> entries;
    entries.push_back( ChoiceOption("a") );
    entries.push_back( ChoiceOption("b") );
    entries.push_back( ChoiceOption("c") );
    std::vector<ChoiceOption> withoutC( entries.begin(), entries.begin() + 2 );
    withoutC.push_back( ChoiceOption("d") );
    enum ResetMode { eResetSetAtOnce, eResetQueuedRestoredDuringTheRender, eResetQueuedRestoredAfterTheRender };
    int n = 0;
    for ( ResetMode mode : { eResetSetAtOnce, eResetQueuedRestoredDuringTheRender, eResetQueuedRestoredAfterTheRender } ) {
        for (bool missingOption : { true, false }) {
            KnobChoicePtr menu = AppManager::createKnob<KnobChoice>( &holder, std::string("threadMissing") + std::to_string(n++), 1 );
            menu->populateChoices(entries);
            menu->blockValueChanges();
            menu->setDefaultValue(2, 0); // c
            menu->unblockValueChanges();
            menu->setHostCanAddOptions(true);
            menu->setFixedOptions(false);
            ASSERT_EQ(KnobChoice::eOptionRestorationMatch, menu->getOptionRestoration());
            menu->setValue(1);
            menu->setValue(2); // c
            menu->populateChoices(withoutC); // a, b, d: c is missing, at the index 2
            ASSERT_EQ( std::string("c"), menu->getPendingOptionID() ) << "mode: " << mode;
            ASSERT_EQ( 2, menu->getValue() ) << "mode: " << mode;
            if (!missingOption) {
                menu->setValue(1); // b
                ASSERT_EQ( std::string(), menu->getPendingOptionID() ) << "mode: " << mode;
                ASSERT_EQ( std::string("b"), menu->getActiveEntryIfSet().id ) << "mode: " << mode;
            }
            holder.setRendering(mode != eResetSetAtOnce);
            std::thread render([&menu]() {
                menu->resetToDefaultValue(0);
            });
            render.join();
            if (mode == eResetQueuedRestoredDuringTheRender) {
                KnobHolder::handleChangesPostedToMainThread(); // the restore posted to the main thread
            }
            holder.setRendering(false);
            menu->dequeueValuesSet(false);
            KnobHolder::handleChangesPostedToMainThread();
            const std::string what = "mode: " + std::to_string( (int)mode ) + ", missing option: " + std::to_string(missingOption);
            EXPECT_EQ( 2, menu->getValue() ) << what;
            EXPECT_EQ( std::string(), menu->getPendingOptionID() ) << what;
            EXPECT_EQ( std::string("d"), menu->getActiveEntryIfSet().id ) << what;
        }
    }
}
