/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// "An interact instance must always be associated with an effect instance, so it gets created after
// the effect and destroyed before the effect" (ofxInteracts.rst). Natron destroyed the parameter
// interacts after their effect instance, so their kOfxActionDestroyInstance saw a dangling
// kOfxPropEffectInstance (#1362).
// The size properties of a parameter interact are on the parameter (ofxParam.h, #2187): the current size
// (kOfxParamPropInteractSize, a double x 2 on the instance: "This is set by a host to indicate the current size of a
// custom interface if the plug-in has one. If not this is set to (0,0)"), where the Support library reads it
// (OFX::Param::getInteractSize()), and the aspect, minimum and preferred sizes (kOfxParamPropInteractSizeAspect,
// double x 1, kOfxParamPropInteractMinimumSize, double x 2, kOfxParamPropInteractPreferedSize, int x 2), which the
// plug-in sets on the parameter descriptor; the host reads them on the interact descriptor if the plug-in left the
// parameter's defaults, for plug-ins written for hosts that looked there.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <ofxParam.h>
#include <ofxhParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Knob.h"
#include "Engine/Node.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

TEST(OfxParamInteract, DestroyedBeforeEffect)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParamInteract) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParamInteract);

        return;
    }
    const int createdBefore = NatronTestPlugin::counter("ParamInteract.interactCreatedBeforeEffect");
    const int createdAfter = NatronTestPlugin::counter("ParamInteract.interactCreatedAfterEffect");
    const int destroyedBefore = NatronTestPlugin::counter("ParamInteract.interactDestroyedBeforeEffect");
    const int destroyedAfter = NatronTestPlugin::counter("ParamInteract.interactDestroyedAfterEffect");

    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginParamInteract, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    // two parameters with an interact
    EXPECT_EQ( createdBefore, NatronTestPlugin::counter("ParamInteract.interactCreatedBeforeEffect") );
    EXPECT_EQ( createdAfter + 2, NatronTestPlugin::counter("ParamInteract.interactCreatedAfterEffect") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    node.reset();
    EXPECT_EQ( destroyedBefore + 2, NatronTestPlugin::counter("ParamInteract.interactDestroyedBeforeEffect") );
    EXPECT_EQ( destroyedAfter, NatronTestPlugin::counter("ParamInteract.interactDestroyedAfterEffect") );
}

// The interact's size, set by the host (the GUI, OfxParamOverlayInteract::setSize()), is on the parameter instance.
TEST(OfxParamInteract, SizeOnParameterInstance)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParamInteract) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParamInteract);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginParamInteract, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, "value");
    KnobIPtr knob = node->getKnobByName("value");
    ASSERT_TRUE( param && knob );
    std::shared_ptr<OfxParamOverlayInteract> interact = knob->getCustomInteract();
    ASSERT_TRUE( bool(interact) );
    const OfxPropertySuiteV1* suite = NatronTestPlugin::propertySuite();
    double size[2] = { -1., -1. };
    EXPECT_EQ( kOfxStatOK, suite->propGetDoubleN(param->getPropHandle(), kOfxParamPropInteractSize, 2, size) );
    EXPECT_EQ(0., size[0]);
    EXPECT_EQ(0., size[1]);

    interact->setSize(120, 30);
    EXPECT_EQ( kOfxStatOK, suite->propGetDoubleN(param->getPropHandle(), kOfxParamPropInteractSize, 2, size) );
    EXPECT_EQ(120., size[0]);
    EXPECT_EQ(30., size[1]);

    interact.reset();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The aspect, minimum and preferred sizes that the host uses (OfxParamOverlayInteract, read by the GUI's
// CustomParamInteract): those of the parameter, else those of the interact descriptor. The aspect and the minimum
// sizes are not whole numbers, so that reading them as integers fails.
TEST(OfxParamInteract, SizesFromParameterOrInteractDescriptor)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParamInteract) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParamInteract);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginParamInteract, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    struct Expected
    {
        const char* param;
        double aspect, minW, minH;
        int prefW, prefH;
    };
    const Expected expected[] = { { "value", 2.5, 20.5, 15.25, 200, 50 }, { "legacy", 3., 30.5, 25.75, 300, 60 } };
    for (const Expected& e : expected) {
        KnobIPtr knob = node->getKnobByName(e.param);
        ASSERT_TRUE( bool(knob) ) << e.param;
        std::shared_ptr<OfxParamOverlayInteract> interact = knob->getCustomInteract();
        ASSERT_TRUE( bool(interact) ) << e.param;
        double par = 0., minW = 0., minH = 0.;
        int prefW = 0, prefH = 0;
        interact->getPixelAspectRatio(par);
        interact->getMinimumSize(minW, minH);
        interact->getPreferredSize(prefW, prefH);
        EXPECT_EQ(e.aspect, par) << e.param;
        EXPECT_EQ(e.minW, minW) << e.param;
        EXPECT_EQ(e.minH, minH) << e.param;
        EXPECT_EQ(e.prefW, prefW) << e.param;
        EXPECT_EQ(e.prefH, prefH) << e.param;
    }
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
