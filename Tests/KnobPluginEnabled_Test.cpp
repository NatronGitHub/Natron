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

// The enabled state that a plug-in sets on a parameter (kOfxParamPropEnabled, KnobHelper::setEnabledByPlugin()) is
// kept apart from the state that Natron sets: a link disables a knob, and Unlink (or Declone) and Reset to default
// used to enable it again, or give it the descriptor's state, although the plug-in had greyed it out; and the plug-in
// enabling a linked knob made it editable while it was linked. net.natron.test.PremultCheckboxes
// (Tests/OfxTestPlugin/NatronTestPluginPremultCheckboxes.cpp) greys out its A checkbox while its premult checkbox is
// checked, as openfx-misc's colour nodes do. A knob that the plug-in never disabled (R) behaves as before.

// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include <ofxNatron.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kPremultCheckboxes = "net.natron.test.PremultCheckboxes";

class KnobPluginEnabledTest
    : public ::testing::Test
{
protected:
    NodePtr _node, _other;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kPremultCheckboxes) ) {
            return;
        }
        _node = create();
        _other = create();
    }

    virtual void TearDown() OVERRIDE
    {
        for (NodePtr * n : { &_node, &_other }) {
            if (*n) {
                (*n)->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
                n->reset();
            }
        }
    }

    bool skipped()
    {
        if (!_node || !_other) {
            NatronTestPlugin::reportMissing(kPremultCheckboxes);

            return true;
        }

        return false;
    }

    static NodePtr create()
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( kPremultCheckboxes, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);

        return app->createNode(args);
    }

    static KnobBoolPtr boolKnob(const NodePtr& node,
                                const std::string& name)
    {
        return std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) );
    }

    // a user edit of premult, which the plug-in gets in kOfxActionInstanceChanged
    static void setPremult(const NodePtr& node,
                           bool premult)
    {
        boolKnob(node, "premult")->setValue(premult, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    }
};
} // anonymous namespace

// Unlink keeps the A that the plug-in greyed out disabled; it is enabled again by the plug-in only
TEST_F(KnobPluginEnabledTest, UnlinkKeepsPluginState)
{
    if ( skipped() ) {
        return;
    }
    KnobBoolPtr alpha = boolKnob(_node, kNatronOfxParamProcessA);
    KnobBoolPtr otherAlpha = boolKnob(_other, kNatronOfxParamProcessA);
    ASSERT_TRUE(alpha && otherAlpha);
    setPremult(_node, true);
    EXPECT_FALSE( alpha->isEnabled(0) ) << "A is not greyed out with premult checked";
    ASSERT_TRUE( alpha->slaveTo(0, otherAlpha, 0) );
    EXPECT_FALSE( alpha->isEnabled(0) );
    alpha->unSlave(0, false);
    EXPECT_FALSE( alpha->isEnabled(0) ) << "the unlink enabled A, which the plug-in greyed out";
    setPremult(_node, false);
    EXPECT_TRUE( alpha->isEnabled(0) );
}

// Reset to default keeps the A that the plug-in greyed out disabled
TEST_F(KnobPluginEnabledTest, ResetKeepsPluginState)
{
    if ( skipped() ) {
        return;
    }
    KnobBoolPtr alpha = boolKnob(_node, kNatronOfxParamProcessA);
    ASSERT_TRUE(alpha);
    setPremult(_node, true);
    ASSERT_FALSE( alpha->isEnabled(0) );
    alpha->resetToDefaultValue(0);
    EXPECT_FALSE( alpha->isEnabled(0) ) << "Reset to default enabled A, which the plug-in greyed out";
    setPremult(_node, false);
    alpha->resetToDefaultValue(0);
    EXPECT_TRUE( alpha->isEnabled(0) );
}

// The plug-in enabling a linked knob leaves it disabled while it is linked; the unlink enables it
TEST_F(KnobPluginEnabledTest, LinkedStaysDisabled)
{
    if ( skipped() ) {
        return;
    }
    KnobBoolPtr alpha = boolKnob(_node, kNatronOfxParamProcessA);
    KnobBoolPtr otherAlpha = boolKnob(_other, kNatronOfxParamProcessA);
    ASSERT_TRUE(alpha && otherAlpha);
    ASSERT_TRUE( alpha->slaveTo(0, otherAlpha, 0) );
    ASSERT_FALSE( alpha->isEnabled(0) );
    setPremult(_node, true);
    setPremult(_node, false);
    EXPECT_FALSE( alpha->isEnabled(0) ) << "the plug-in made a linked A editable";
    EXPECT_TRUE( alpha->getEnabledByPlugin(false) );
    alpha->unSlave(0, false);
    EXPECT_TRUE( alpha->isEnabled(0) );
}

// A knob that the plug-in never greyed out: enabled after an unlink and a reset, as before
TEST_F(KnobPluginEnabledTest, NeverDisabledKnob)
{
    if ( skipped() ) {
        return;
    }
    KnobBoolPtr red = boolKnob(_node, kNatronOfxParamProcessR);
    KnobBoolPtr otherRed = boolKnob(_other, kNatronOfxParamProcessR);
    ASSERT_TRUE(red && otherRed);
    ASSERT_TRUE( red->slaveTo(0, otherRed, 0) );
    EXPECT_FALSE( red->isEnabled(0) );
    red->unSlave(0, false);
    EXPECT_TRUE( red->isEnabled(0) );
    red->resetToDefaultValue(0);
    EXPECT_TRUE( red->isEnabled(0) );
}
