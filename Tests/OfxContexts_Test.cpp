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

// Plug-in contexts (#1383): "kOfxImageEffectActionDescribeInContext will be called once for each
// context that the host and plug-in mutually support. If a plug-in does not report to support any
// context supported by host, host should not enable the plug-in." (ofxCore.h), and a context whose
// DescribeInContext returns kOfxStatErrMissingHostFeature "will be ignored by the host"
// (ofxImageEffect.h).
// The 'Transition' parameter of the transition context "cannot be labelled, positioned or controlled by the plug-in in
// anyway, it can only have it's value read, which will have a number returned between the value of 0 and 1"
// (ofxImageEffectContexts.rst): the host gives it its label, hint, 0-1 range and place (#87).
// The default region of definition of the general context, with an unconnected required input.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>
#include <ofxNatron.h>
#include <ofxParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxHost.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

// Tests/OfxTestPlugin/NatronTestPluginContexts.cpp
#define kNatronTestPluginRetimerOnly "net.natron.test.RetimerOnly"
#define kNatronTestPluginRetimerOrFilter "net.natron.test.RetimerOrFilter"
#define kNatronTestPluginContextFallback "net.natron.test.ContextFallback"
#define kNatronTestPluginTransition "net.natron.test.Transition"
#define kNatronTestPluginGeneralDefaultRoD "net.natron.test.GeneralDefaultRoD"

NATRON_NAMESPACE_USING

namespace {
// the context the node was created in
std::string
createAndGetContext(const char* pluginID)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );

    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    if (!node) {
        return std::string();
    }
    OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( node->getEffectInstance().get() );
    std::string context = (effect && effect->effectInstance()) ? effect->effectInstance()->getContext() : std::string();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    return context;
}

// A region of definition, for the failure messages
std::string
toString(const RectD& rod)
{
    return "(" + std::to_string(rod.x1) + ", " + std::to_string(rod.y1) + ", " + std::to_string(rod.x2) + ", " +
           std::to_string(rod.y2) + ")";
}

StatusEnum
regionOfDefinition(const NodePtr& node,
                   RectD* rod)
{
    return node->getEffectInstance()->getRegionOfDefinition_public(node->getHashValue(), 1., RenderScale::identity, ViewIdx(0), rod, nullptr);
}
} // anonymous namespace

TEST(OfxContexts, SupportedContexts)
{
    std::set<std::string> contexts;

    // Retimer is not supported, unknown contexts neither
    contexts.insert(kOfxImageEffectContextRetimer);
    contexts.insert("OfxImageEffectContextUnknown");
    EXPECT_TRUE( NATRON_NAMESPACE::OfxHost::getSupportedContexts(contexts).empty() );

    // by order of preference
    contexts.insert(kOfxImageEffectContextGenerator);
    contexts.insert(kOfxImageEffectContextFilter);
    contexts.insert(kOfxImageEffectContextGeneral);
    std::vector<std::string> supported = NATRON_NAMESPACE::OfxHost::getSupportedContexts(contexts);
    ASSERT_EQ( 3u, supported.size() );
    EXPECT_EQ(kOfxImageEffectContextGeneral, supported[0]);
    EXPECT_EQ(kOfxImageEffectContextFilter, supported[1]);
    EXPECT_EQ(kOfxImageEffectContextGenerator, supported[2]);

    contexts.clear();
    contexts.insert(kOfxImageEffectContextTransition);
    contexts.insert(kOfxImageEffectContextPaint);
    contexts.insert(kOfxImageEffectContextReader);
    contexts.insert(kNatronOfxImageEffectContextTracker);
    contexts.insert(kOfxImageEffectContextWriter);
    supported = NATRON_NAMESPACE::OfxHost::getSupportedContexts(contexts);
    ASSERT_EQ( 5u, supported.size() );
    EXPECT_EQ(kOfxImageEffectContextReader, supported[0]);
    EXPECT_EQ(kOfxImageEffectContextWriter, supported[1]);
    EXPECT_EQ(kNatronOfxImageEffectContextTracker, supported[2]);
    EXPECT_EQ(kOfxImageEffectContextPaint, supported[3]);
    EXPECT_EQ(kOfxImageEffectContextTransition, supported[4]);
}

// A plug-in whose only context is not supported is not loaded.
TEST(OfxContexts, UnsupportedPluginNotLoaded)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginRetimerOrFilter) ) {
        // the bundle was not loaded at all
        NatronTestPlugin::reportMissing(kNatronTestPluginRetimerOrFilter);

        return;
    }
    EXPECT_FALSE( NatronTestPlugin::isAvailable(kNatronTestPluginRetimerOnly) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RetimerOnly.describe." kOfxImageEffectContextRetimer) );
}

// A plug-in is described and created in a supported context only.
TEST(OfxContexts, UnsupportedContextNotDescribed)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginRetimerOrFilter) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginRetimerOrFilter);

        return;
    }
    EXPECT_EQ( std::string(kOfxImageEffectContextFilter), createAndGetContext(kNatronTestPluginRetimerOrFilter) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("RetimerOrFilter.describe." kOfxImageEffectContextRetimer) );
    EXPECT_EQ( 1, NatronTestPlugin::counter("RetimerOrFilter.describe." kOfxImageEffectContextFilter) );
}

// A context whose description returns kOfxStatErrMissingHostFeature is skipped: the next one is used.
TEST(OfxContexts, MissingHostFeatureFallback)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginContextFallback) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginContextFallback);

        return;
    }
    EXPECT_EQ( std::string(kOfxImageEffectContextFilter), createAndGetContext(kNatronTestPluginContextFallback) );
    // The description is done when the first node of the plug-in is created, and kept for the process
    // (Plugin::setOfxDesc()): each context was described once, whichever test created the first node.
    const int describedGeneral = NatronTestPlugin::counter("ContextFallback.describe." kOfxImageEffectContextGeneral);
    const int describedFilter = NatronTestPlugin::counter("ContextFallback.describe." kOfxImageEffectContextFilter);
    EXPECT_EQ(1, describedGeneral);
    EXPECT_EQ(1, describedFilter);
    // a second node uses it: neither the failed context nor the good one is described again
    EXPECT_EQ( std::string(kOfxImageEffectContextFilter), createAndGetContext(kNatronTestPluginContextFallback) );
    EXPECT_EQ( describedGeneral, NatronTestPlugin::counter("ContextFallback.describe." kOfxImageEffectContextGeneral) );
    EXPECT_EQ( describedFilter, NatronTestPlugin::counter("ContextFallback.describe." kOfxImageEffectContextFilter) );
}

// The plug-in gives the 'Transition' parameter a label, a hint, a 5-10 range, a group, the second place on its page,
// and hides it: Natron shows it, on the main page before the plug-in's other parameters, with its own label and hint and a 0-1 range, as a host
// "completely responsible for any user interface for that parameter" (ofxImageEffectContexts.rst).
TEST(OfxContexts, TransitionParamControlledByHost)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginTransition) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginTransition);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginTransition, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( node->getEffectInstance().get() );
    ASSERT_TRUE(effect && effect->effectInstance());
    EXPECT_EQ( std::string(kOfxImageEffectContextTransition), effect->effectInstance()->getContext() );

    KnobDoublePtr transition = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(kOfxImageEffectTransitionParamName) );
    ASSERT_TRUE( bool(transition) );
    EXPECT_EQ( std::string(kOfxImageEffectTransitionParamName), transition->getLabel() );
    EXPECT_NE( std::string::npos, transition->getHintToolTip().find("SourceFrom") ) << transition->getHintToolTip();
    EXPECT_EQ( 0., transition->getMinimum() );
    EXPECT_EQ( 1., transition->getMaximum() );
    EXPECT_EQ( 0., transition->getDisplayMinimum() );
    EXPECT_EQ( 1., transition->getDisplayMaximum() );
    EXPECT_FALSE( transition->getIsSecret() );

    // on the main page, in no group, before the plug-in's other parameters (Natron's own parameters, e.g. the
    // channel checkboxes, may come first)
    KnobPagePtr page = std::dynamic_pointer_cast<KnobPage>( transition->getParentKnob() );
    ASSERT_TRUE( bool(page) ) << "the parameter is not on a page";
    EXPECT_EQ( std::string("Controls"), page->getName() );
    std::vector<KnobIPtr> children = page->getChildren();
    std::vector<std::string> pluginParams; // in the order of the page
    for (const KnobIPtr& child : children) {
        const std::string name = child->getName();
        if ( (name == kOfxImageEffectTransitionParamName) || (name == "other") || (name == "group") ) {
            pluginParams.push_back(name);
        }
    }
    const std::vector<std::string> expectedOrder = { kOfxImageEffectTransitionParamName, "other", "group" };
    EXPECT_EQ(expectedOrder, pluginParams);

    // the plug-in reads the host's range on the parameter instance
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, kOfxImageEffectTransitionParamName);
    ASSERT_TRUE(param);
    EXPECT_EQ( 1., param->getProperties().getDoubleProperty(kOfxParamPropMax) );
    EXPECT_EQ( std::string(), param->getParentName() );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The default region of definition of the general context (kOfxImageEffectActionGetRegionOfDefinition,
// ofxImageEffect.h): "general context - defaults to the union of the RoDs of all the connected non optional input clips
// and the 'Source' input clip (if it exists and it is connected) at the given time; if none is connected, then it is
// the project window". net.natron.test.GeneralDefaultRoD has two required inputs, and its connected input has a
// region that doesn't contain the origin. Before the openfx 005dec73 bump, an unconnected input counted with its empty
// region, (0, 0, 0, 0), which pulled the union out to the origin, and with no input connected the region was empty.
// (The generator's default, "the project window", is now the project size at the project offset: a Natron project
// format has no offset, so that the generator's default doesn't change in Natron.)
TEST(OfxContexts, DefaultRegionOfDefinition)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamRoD, kNatronTestPluginGeneralDefaultRoD }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("OfxContexts"); // 16x16
    const RectD projectWindow(0., 0., 16., 16.);
    NatronTest::NodeScope scope;
    const NodePtr generator = scope.create(kNatronTestPluginParamRoD);
    const NodePtr general = scope.create(kNatronTestPluginGeneralDefaultRoD);
    ASSERT_TRUE(generator && general);
    ASSERT_EQ( 2, general->getNInputs() );
    KnobDoublePtr left = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("left") );
    ASSERT_TRUE(left);
    left->setValue(4.);
    const RectD generatorRoD(4., 0., 16., 16.);

    RectD rod;
    ASSERT_EQ( eStatusOK, regionOfDefinition(generator, &rod) );
    ASSERT_EQ(generatorRoD, rod) << "generator: " << toString(rod);

    ASSERT_EQ( eStatusOK, regionOfDefinition(general, &rod) );
    EXPECT_EQ(projectWindow, rod) << "no input connected: " << toString(rod);

    // B, unconnected, doesn't count
    ASSERT_TRUE( smallProject.project->connectNodes(0, generator, general) );
    ASSERT_EQ( eStatusOK, regionOfDefinition(general, &rod) );
    EXPECT_EQ(generatorRoD, rod) << "only A connected: " << toString(rod);

    // "Any clip that is not optional will always be connected during a render action" (ofxImageEffect.h,
    // kOfxImageClipPropConnected): with B unconnected, the render fails without calling the plug-in, and says why (in
    // background mode, a persistent message is only printed)
    int rendersBefore = NatronTestPlugin::counter("GeneralDefaultRoD.render");
    {
        NatronTestPlugin::PrintedMessages printed;
        EXPECT_FALSE( NatronTestPlugin::renderFrame(general, 1.) ) << "rendered with B unconnected";
        EXPECT_NE( std::string::npos, printed.output().find("the required input B is not connected") ) << printed.output();
    }
    EXPECT_EQ( 0, NatronTestPlugin::counter("GeneralDefaultRoD.render") - rendersBefore ) << "render action called with B unconnected";

    ASSERT_TRUE( smallProject.project->connectNodes(1, generator, general) );
    rendersBefore = NatronTestPlugin::counter("GeneralDefaultRoD.render");
    {
        NatronTestPlugin::PrintedMessages printed;
        EXPECT_TRUE( NatronTestPlugin::renderFrame(general, 1.) ) << "not rendered with A and B connected";
        EXPECT_FALSE( printed.hasPersistentMessage(general) ) << printed.output();
    }
    EXPECT_EQ( 1, NatronTestPlugin::counter("GeneralDefaultRoD.render") - rendersBefore );
}
