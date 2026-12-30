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

// What the host shows of the parameters of an OpenFX plug-in (net.natron.test.ParamUI,
// Tests/OfxTestPlugin/NatronTestPluginParamUI.cpp): the colours of the curves of a parametric parameter, and the
// custom parameters with and without an interact; the parameters of its viewer interface, and the viewer shortcuts
// that plug-ins declare for their parameters (Tests/OfxTestPlugin/NatronTestPluginViewerShortcuts.cpp).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cfloat>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxhParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/PluginActionShortcut.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

#define kNatronTestPluginParamUI "net.natron.test.ParamUI"
// Tests/OfxTestPlugin/NatronTestPluginViewerShortcuts.cpp
#define kNatronTestPluginViewerShortcutsOld "net.natron.test.ViewerShortcutsOld"
#define kNatronTestPluginViewerShortcutsNew "net.natron.test.ViewerShortcutsNew"

NATRON_NAMESPACE_USING

namespace {
struct Colour
{
    double r, g, b;
};

// the colour of the curve dimension of the parametric parameter name of node, as Natron draws it
Colour
curveColour(const NodePtr& node,
            const std::string& name,
            int dimension)
{
    Colour c = { -1., -1., -1. };
    KnobParametricPtr knob = std::dynamic_pointer_cast<KnobParametric>( node->getKnobByName(name) );

    if (knob) {
        knob->getCurveColor(dimension, &c.r, &c.g, &c.b);
    }

    return c;
}

// the values of the double property of the parameter name of node, all its dimensions
std::vector<double>
doubleProperty(const NodePtr& node,
               const std::string& name,
               const char* property)
{
    std::vector<double> values;
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, name);

    if (param) {
        const OFX::Host::Property::Set& props = param->getProperties();
        values.resize( props.getDimension(property) );
        if ( !values.empty() ) {
            props.getDoublePropertyN(property, &values[0], (int)values.size());
        }
    }

    return values;
}
} // anonymous namespace

// "kOfxParamPropParametricUIColour ... If not set, the host should generally draw these in white" (OFX 1.5.1,
// ofxParametricParam.h). The curves whose colour the plug-in doesn't set are white (they were black), and the
// property holds three values per curve. The default colours went into kOfxParamPropDisplayMax instead, which gave
// a display maximum of 0 to some curves (#1385).
TEST(OfxParamUI, ParametricCurveColours)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamUI }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParamUI);
    ASSERT_TRUE( bool(node) );
    struct Case
    {
        const char* name;
        int curve;
        Colour colour;
    };
    const Case cases[] = {
        { "curvesUnset", 0, { 1., 1., 1. } },
        { "curvesUnset", 1, { 1., 1., 1. } },
        { "curvesUnset", 2, { 1., 1., 1. } },
        { "curvesPartial", 0, { 1., 0., 0. } }, // set by the plug-in
        { "curvesPartial", 1, { 1., 1., 1. } },
        { "curvesSet", 0, { 0., 0.5, 1. } },
    };
    for (const Case& c : cases) {
        const Colour colour = curveColour(node, c.name, c.curve);
        EXPECT_EQ(c.colour.r, colour.r) << c.name << " curve " << c.curve;
        EXPECT_EQ(c.colour.g, colour.g) << c.name << " curve " << c.curve;
        EXPECT_EQ(c.colour.b, colour.b) << c.name << " curve " << c.curve;
    }
    const std::vector<double> unsetColours = doubleProperty(node, "curvesUnset", kOfxParamPropParametricUIColour);
    EXPECT_EQ( std::vector<double>(9, 1.), unsetColours );
    const std::vector<double> partialColours = { 1., 0., 0., 1., 1., 1. };
    EXPECT_EQ( partialColours, doubleProperty(node, "curvesPartial", kOfxParamPropParametricUIColour) );
    // the display range keeps its default, one value per curve
    EXPECT_EQ( std::vector<double>(3, DBL_MAX), doubleProperty(node, "curvesUnset", kOfxParamPropDisplayMax) );
    EXPECT_EQ( std::vector<double>(2, DBL_MAX), doubleProperty(node, "curvesPartial", kOfxParamPropDisplayMax) );
}

// "Custom parameters have no interface by default. However, ... if the custom param sets its kOfxParamPropInteractV1
// property, this should be used by the host in any normal (ie: paged or hierarchical) interface for the parameter"
// (OFX 1.5.1, ofxParameter.rst). A custom parameter with an interact is shown (its interact is its interface), and
// follows the secret and enabled states that the plug-in sets; one without an interact stays hidden (#1385: both were
// hidden and disabled).
TEST(OfxParamUI, CustomParamWithInteractIsShown)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamUI }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParamUI);
    ASSERT_TRUE( bool(node) );
    KnobIPtr plain = node->getKnobByName("customPlain");
    KnobIPtr withInteract = node->getKnobByName("customInteract");
    ASSERT_TRUE( plain && withInteract );
    EXPECT_TRUE( plain->getIsSecret() );
    EXPECT_FALSE( bool( plain->getCustomInteract() ) );
    EXPECT_FALSE( withInteract->getIsSecret() );
    EXPECT_TRUE( withInteract->isEnabled(0) );
    EXPECT_TRUE( bool( withInteract->getCustomInteract() ) );

    // the plug-in hides and disables it, then shows it again
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, "customInteract");
    OFX::Host::Param::Instance* plainParam = NatronTestPlugin::ofxParam(node, "customPlain");
    ASSERT_TRUE(param && plainParam);
    const OfxPropertySuiteV1* suite = NatronTestPlugin::propertySuite();
    EXPECT_EQ( kOfxStatOK, suite->propSetInt(param->getPropHandle(), kOfxParamPropSecret, 0, 1) );
    EXPECT_EQ( kOfxStatOK, suite->propSetInt(param->getPropHandle(), kOfxParamPropEnabled, 0, 0) );
    EXPECT_TRUE( withInteract->getIsSecret() );
    EXPECT_FALSE( withInteract->isEnabled(0) );
    EXPECT_EQ( kOfxStatOK, suite->propSetInt(param->getPropHandle(), kOfxParamPropSecret, 0, 0) );
    EXPECT_EQ( kOfxStatOK, suite->propSetInt(param->getPropHandle(), kOfxParamPropEnabled, 0, 1) );
    EXPECT_FALSE( withInteract->getIsSecret() );
    EXPECT_TRUE( withInteract->isEnabled(0) );
    // without an interact, it stays hidden
    EXPECT_EQ( kOfxStatOK, suite->propSetInt(plainParam->getPropHandle(), kOfxParamPropSecret, 0, 0) );
    EXPECT_TRUE( plain->getIsSecret() );
}

// The secret and enabled states of a custom parameter are the plug-in's, also in a project saved by a Natron that
// made every custom parameter secret and disabled: loading the node doesn't restore them (#1385).
TEST(OfxParamUI, CustomParamStateNotRestored)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamUI }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr saved = nodes.create(kNatronTestPluginParamUI);
    ASSERT_TRUE( bool(saved) );
    KnobStringPtr savedKnob = std::dynamic_pointer_cast<KnobString>( saved->getKnobByName("customInteract") );
    ASSERT_TRUE( bool(savedKnob) );
    // as the earlier versions saved it (a knob is saved when it has a value other than its default)
    savedKnob->setValue("saved");
    savedKnob->setSecret(true);
    savedKnob->setEnabled(0, false);
    NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(saved);

    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginParamUI, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    NodePtr loaded = nodes.add( app->createNode(args) );
    ASSERT_TRUE( bool(loaded) );
    KnobIPtr withInteract = loaded->getKnobByName("customInteract");
    KnobIPtr plain = loaded->getKnobByName("customPlain");
    ASSERT_TRUE( withInteract && plain );
    KnobStringPtr loadedString = std::dynamic_pointer_cast<KnobString>(withInteract);
    ASSERT_TRUE( loadedString && (loadedString->getValue() == "saved") ) << "the node was not loaded from the serialization";
    EXPECT_FALSE( withInteract->getIsSecret() );
    EXPECT_TRUE( withInteract->isEnabled(0) );
    EXPECT_TRUE( plain->getIsSecret() );
}

// The parameters that a plug-in lists in kNatronOfxImageEffectPropInViewerContextParamsOrder are shown in the viewer
// interface in that order ("the host will create the parameters in the viewer interface in this order", ofxNatron.h).
// The host read the first name of the list for each of its items, so that the viewer showed the first parameter as
// many times as the list has names.
TEST(OfxParamUI, InViewerParamsOrder)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamUI }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParamUI);
    ASSERT_TRUE( bool(node) );
    std::vector<std::string> names;
    for (const KnobIPtr& knob : node->getEffectInstance()->getViewerUIKnobs()) {
        names.push_back( knob ? knob->getName() : std::string("(null)") );
    }
    const std::vector<std::string> expected = { "viewerC", "viewerA", "viewerB" };
    EXPECT_EQ(expected, names);
}

// The viewer shortcuts that a plug-in declares for its parameters (kNatronOfxImageEffectPropInViewerContextDefaultShortcuts,
// ofxNatron.h), in the two forms of openfx's Support library: before NatronGitHub/openfx#647, without the keypad
// property and with the modifiers as bit masks; since, with the keypad property and the modifiers as 0 or 1. Natron
// dropped all the shortcuts of the old form ("Invalid dimension setup"), and of both forms when the parameters are
// defined in kOfxImageEffectActionDescribeInContext, as they usually are (the base descriptor has none): a shortcut
// is now labelled with its parameter's name then. The key symbol is kept as declared (kp5: kOfxKey_KP_5).
TEST(OfxParamUI, ViewerShortcutsBothForms)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginViewerShortcutsOld, kNatronTestPluginViewerShortcutsNew }) ) {
        return;
    }
    struct Expected
    {
        const char* id;
        Key key;
        KeyboardModifiers modifiers;
    };
    struct Case
    {
        const char* plugin;
        Expected shortcuts[3];
    };
    const Case cases[] = {
        {   kNatronTestPluginViewerShortcutsOld,
            {   { "nudge", Key_4, KeyboardModifiers(eKeyboardModifierShift) },
                { "tool", Key_J, KeyboardModifiers(eKeyboardModifierControl) },
                { "kp5", Key_KP_5, KeyboardModifiers(eKeyboardModifierNone) }
            }
        },
        {   kNatronTestPluginViewerShortcutsNew,
            {   { "nudge", Key_4, KeyboardModifiers(eKeyboardModifierKeypad) },
                { "tool", Key_J, KeyboardModifiers(eKeyboardModifierControl) },
                { "kp5", Key_KP_5, KeyboardModifiers(eKeyboardModifierNone) }
            }
        },
    };
    for (const Case& c : cases) {
        Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(c.plugin), -1, -1, false);
        ASSERT_TRUE(plugin != nullptr) << c.plugin;
        const std::list<PluginActionShortcut>& shortcuts = plugin->getShortcuts();
        ASSERT_EQ( 3u, shortcuts.size() ) << c.plugin;
        std::list<PluginActionShortcut>::const_iterator it = shortcuts.begin();
        for (const Expected& e : c.shortcuts) {
            EXPECT_EQ(e.id, it->actionID) << c.plugin;
            EXPECT_EQ(e.id, it->actionLabel) << c.plugin << " " << e.id;
            EXPECT_EQ(e.key, it->key) << c.plugin << " " << e.id;
            EXPECT_EQ( (int)e.modifiers, (int)it->modifiers ) << c.plugin << " " << e.id;
            ++it;
        }
    }
}

// "PushButton parameters, Boolean Parameters with property kNatronOfxBooleanParamPropIsToggableButton, and Group
// parameters with the property kNatronOfxParamPropInViewerContextIsInToolbar can have shortcuts" (ofxNatron.h): the
// parameters with kNatronOfxParamPropInViewerContextCanHaveShortcut get their viewer shortcut. Natron read the property
// for the toggable boolean buttons only, so that a plain push button never fired its shortcut.
TEST(OfxParamUI, ViewerShortcutParams)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginViewerShortcutsNew }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginViewerShortcutsNew);
    ASSERT_TRUE( bool(node) );
    for (const char * name : { "nudge", "tool", "kp5" }) {
        KnobIPtr knob = node->getKnobByName(name);
        ASSERT_TRUE( bool(knob) ) << name;
        EXPECT_TRUE( knob->getInViewerContextHasShortcut() ) << name;
    }
}
