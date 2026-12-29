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

// KnobHolder::create*Knob() (the Python createXParam() functions) with the name of an existing parameter: they
// return it if it has the requested type and at least the requested dimensions; otherwise they return NULL and say
// why in the error log, instead of returning NULL silently (another type) or a parameter with too few dimensions
// (#1621).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
class KnobHolderCreateKnobTest
    : public ::testing::Test
{
protected:
    NodePtr _node;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( kNatronTestPluginParams, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);
        appPTR->clearErrorLog_mt_safe();
    }

    virtual void TearDown() OVERRIDE
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
        appPTR->clearErrorLog_mt_safe();
    }

    bool skipped()
    {
        if (!_node) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }

    EffectInstance* holder() const
    {
        return _node->getEffectInstance().get();
    }
};
} // anonymous namespace

// the same type and dimension: the existing parameter
TEST_F(KnobHolderCreateKnobTest, SameTypeReturnsExisting)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr first = holder()->createDoubleKnob("userDouble", "userDouble", 2);
    ASSERT_TRUE( bool(first) );
    KnobDoublePtr second = holder()->createDoubleKnob("userDouble", "userDouble", 2);
    EXPECT_EQ(first, second);
    // more dimensions than requested: the existing parameter too (e.g. createColorParam() without alpha on an RGBA one)
    KnobColorPtr rgba = holder()->createColorKnob("userColor", "userColor", 4);
    ASSERT_TRUE( bool(rgba) );
    EXPECT_EQ( rgba, holder()->createColorKnob("userColor", "userColor", 3) );
    EXPECT_EQ( 0, NatronTest::errorLogCount("userDouble") );
    EXPECT_EQ( 0, NatronTest::errorLogCount("userColor") );
}

// another type: NULL, and an error
TEST_F(KnobHolderCreateKnobTest, OtherTypeIsAnError)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( bool( holder()->createDoubleKnob("userParam", "userParam", 1) ) );
    EXPECT_FALSE( bool( holder()->createIntKnob("userParam", "userParam", 1) ) );
    EXPECT_FALSE( bool( holder()->createStringKnob("userParam", "userParam") ) );
    EXPECT_EQ( 2, NatronTest::errorLogCount("userParam") );
}

// fewer dimensions than requested (e.g. createInt2DParam() with the name of an IntParam): NULL, and an error
TEST_F(KnobHolderCreateKnobTest, FewerDimensionsIsAnError)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE( bool( holder()->createIntKnob("userInt", "userInt", 1) ) );
    EXPECT_FALSE( bool( holder()->createIntKnob("userInt", "userInt", 2) ) );
    EXPECT_EQ( 1, NatronTest::errorLogCount("userInt") );
}

// KnobHolder::getKnobByName() and getOtherKnobByName() look the name up in an index of the knobs, which follows their
// renames (KnobHelper::setName()), their removal and their deletion; of several knobs of the same name (e.g. a knob
// added back after another got its name), the first in the order of the holder is found, as before the index.
TEST_F(KnobHolderCreateKnobTest, NameLookupFollowsRenamesAndRemovals)
{
    if ( skipped() ) {
        return;
    }
    EffectInstance* h = holder();
    KnobDoublePtr a = h->createDoubleKnob("userA", "userA", 1);
    ASSERT_TRUE( bool(a) );
    EXPECT_EQ( KnobIPtr(a), h->getKnobByName("userA") );
    EXPECT_FALSE( bool( h->getOtherKnobByName( "userA", a.get() ) ) );

    a->setName("userB");
    EXPECT_FALSE( bool( h->getKnobByName("userA") ) );
    EXPECT_EQ( KnobIPtr(a), h->getKnobByName("userB") );
    // a name taken by another knob gets a number
    KnobDoublePtr c = h->createDoubleKnob("userC", "userC", 1);
    ASSERT_TRUE( bool(c) );
    c->setName("userB");
    EXPECT_EQ( std::string("userB2"), c->getName() );
    EXPECT_EQ( KnobIPtr(c), h->getKnobByName("userB2") );
    EXPECT_EQ( KnobIPtr(a), h->getKnobByName("userB") );
    EXPECT_EQ( KnobIPtr(a), h->getOtherKnobByName( "userB", c.get() ) );

    // removed, and added back after another knob got its name: two knobs of that name, the first one is found
    h->removeKnobFromList( c.get() );
    EXPECT_FALSE( bool( h->getKnobByName("userB2") ) );
    KnobDoublePtr d = h->createDoubleKnob("userB2", "userB2", 1);
    ASSERT_TRUE( bool(d) );
    ASSERT_NE(d, c);
    h->addKnob(c);
    EXPECT_EQ( KnobIPtr(d), h->getKnobByName("userB2") );
    EXPECT_EQ( KnobIPtr(c), h->getOtherKnobByName( "userB2", d.get() ) );
    h->addKnob(c); // already there: not added twice
    h->removeKnobFromList( d.get() );
    EXPECT_EQ( KnobIPtr(c), h->getKnobByName("userB2") );
    h->removeKnobFromList( c.get() );
    EXPECT_FALSE( bool( h->getKnobByName("userB2") ) );

    // a rename refused because of a Python attribute (a method of Effect) keeps the old name, also in the index
    EXPECT_THROW(a->setName("getParam", true /*throwExceptions*/), std::runtime_error);
    EXPECT_EQ( std::string("userB"), a->getName() );
    EXPECT_EQ( KnobIPtr(a), h->getKnobByName("userB") );
    EXPECT_FALSE( bool( h->getKnobByName("getParam") ) );

    h->deleteKnob(a.get(), false);
    EXPECT_FALSE( bool( h->getKnobByName("userB") ) );
}

namespace {
// EffectInstance::createRenderClone(), which is protected, for the test below
struct RenderCloneAccess
    : public EffectInstance
{
    static EffectInstancePtr createRenderCloneOf(EffectInstance* effect)
    {
        EffectInstancePtr (EffectInstance::* const create)() = &RenderCloneAccess::createRenderClone;

        return (effect->*create)();
    }
};
} // anonymous namespace

// a render clone (createRenderClone(), a copy of the main instance) shares its knobs, and finds them by name
TEST_F(KnobHolderCreateKnobTest, RenderCloneFindsKnobsByName)
{
    if ( skipped() ) {
        return;
    }
    EffectInstance* h = holder();
    EffectInstancePtr clone = RenderCloneAccess::createRenderCloneOf(h);
    ASSERT_TRUE( bool(clone) );
    const KnobsVec& knobs = h->getKnobs();
    ASSERT_FALSE( knobs.empty() );
    int missing = 0;
    for (const KnobIPtr& knob : knobs) {
        missing += clone->getKnobByName( knob->getName() ) != h->getKnobByName( knob->getName() );
    }
    EXPECT_EQ(0, missing) << knobs.size() << " knobs";
    clone.reset();
}
