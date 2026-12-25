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

// A page that the plug-in makes secret (kOfxParamPropSecret 1) is secret, as any other parameter, and its enabled state
// doesn't change; a page that it disables (kOfxParamPropEnabled 0) is disabled. OfxPageInstance::setSecret() used to
// set the page's enabled state to the secret flag: the page stayed visible, and a page that the plug-in made secret
// and then visible again was disabled. net.natron.test.PageSecret (Tests/OfxTestPlugin/NatronTestPluginPageSecret.cpp)
// makes its "extraPage" secret while "hideExtra" is checked, and disables it while "disableExtra" is checked.

// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kPageSecret = "net.natron.test.PageSecret";

class OfxPageSecretTest
    : public ::testing::Test
{
protected:
    NodePtr _node;
    KnobPagePtr _page;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kPageSecret) ) {
            return;
        }
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( kPageSecret, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);
        if (_node) {
            _page = std::dynamic_pointer_cast<KnobPage>( _node->getKnobByName("extraPage") );
        }
    }

    virtual void TearDown() OVERRIDE
    {
        _page.reset();
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
    }

    bool skipped()
    {
        if (!_node) {
            NatronTestPlugin::reportMissing(kPageSecret);

            return true;
        }

        return false;
    }

    // a user edit, which the plug-in gets in kOfxActionInstanceChanged
    void set(const std::string& name,
             bool value)
    {
        KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( _node->getKnobByName(name) );
        ASSERT_TRUE(knob) << name;
        knob->setValue(value, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    }
};
} // anonymous namespace

// the plug-in hides the page and shows it again: its enabled state doesn't change
TEST_F(OfxPageSecretTest, SecretHidesPage)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE(_page);
    EXPECT_FALSE( _page->getIsSecret() );
    EXPECT_TRUE( _page->isEnabled(0) );
    set("hideExtra", true);
    EXPECT_TRUE( _page->getIsSecret() ) << "the page that the plug-in made secret is visible";
    EXPECT_TRUE( _page->isEnabled(0) ) << "making the page secret changed its enabled state";
    set("hideExtra", false);
    EXPECT_FALSE( _page->getIsSecret() );
    EXPECT_TRUE( _page->isEnabled(0) ) << "the page that the plug-in made visible again is disabled";
}

// the plug-in disables the page (Natron 2.5.0 did the same), whether it is secret or not
TEST_F(OfxPageSecretTest, EnabledDisablesPage)
{
    if ( skipped() ) {
        return;
    }
    ASSERT_TRUE(_page);
    set("disableExtra", true);
    EXPECT_FALSE( _page->isEnabled(0) );
    EXPECT_FALSE( _page->getIsSecret() );
    set("hideExtra", true);
    EXPECT_TRUE( _page->getIsSecret() );
    EXPECT_FALSE( _page->isEnabled(0) ) << "making the page secret enabled it";
    set("hideExtra", false);
    set("disableExtra", false);
    EXPECT_TRUE( _page->isEnabled(0) );
    EXPECT_FALSE( _page->getIsSecret() );
}
