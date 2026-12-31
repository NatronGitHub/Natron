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

// kOfxImageClipPropConnected of the output clip: "Any clip that is not optional will always be connected during a
// render action" (OFX 1.5.1 ofxImageEffect.h), and the output clip is never optional. Natron reported whether a node
// reads the output, so a node with no output (its preview, a render from Python) rendered with an unconnected output.
// The same holds for a mask clip that is not optional: Natron treated every mask as optional, rendered with it
// unconnected, and let its checkbox switch it off (which reads as unconnected); it now blocks the render as any
// required input, and has no checkbox. Its channel None still switches it off: it reads unconnected and blocks the
// render (it read connected, without an image).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

TEST(OfxClipConnected, OutputWithoutDownstreamNode)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    ASSERT_TRUE(node);
    OfxEffectInstancePtr effect = std::dynamic_pointer_cast<OfxEffectInstance>( node->getEffectInstance() );
    ASSERT_TRUE(effect);
    OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>( effect->effectInstance()->getClip(kOfxImageEffectOutputClipName) );
    ASSERT_TRUE(clip);
    ASSERT_FALSE( node->hasOutputConnected() );

    // as the plug-in reads it
    int connected = -1;
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propGetInt( clip->getPropHandle(), kOfxImageClipPropConnected, 0, &connected ) );
    EXPECT_EQ(1, connected);

    node->destroyNode(true, false);
}

namespace {
int
inputNamed(const NodePtr& node,
           const std::string& label)
{
    for (int i = 0; i < node->getNInputs(); ++i) {
        if (node->getInputLabel(i) == label) {
            return i;
        }
    }

    return -1;
}

// kOfxImageClipPropConnected of the clip, as the plug-in reads it
int
clipConnected(const NodePtr& node,
              const char* clipName)
{
    OfxEffectInstancePtr effect = std::dynamic_pointer_cast<OfxEffectInstance>( node->getEffectInstance() );
    OfxClipInstance* clip = effect ? dynamic_cast<OfxClipInstance*>( effect->effectInstance()->getClip(clipName) ) : nullptr;
    int connected = -1;

    if (clip) {
        NatronTestPlugin::propertySuite()->propGetInt(clip->getPropHandle(), kOfxImageClipPropConnected, 0, &connected);
    }

    return connected;
}
} // anonymous namespace

TEST(OfxClipConnected, RequiredMask)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.AlphaGenerator", "net.natron.test.MaskedRequired", "net.natron.test.Masked" }) ) {
        return;
    }
    NodePtr generator = NatronTestPlugin::createNode("net.natron.test.AlphaGenerator");
    NodePtr masked = NatronTestPlugin::createNode("net.natron.test.MaskedRequired");
    ASSERT_TRUE(generator && masked);
    const int source = inputNamed(masked, kOfxImageEffectSimpleSourceClipName);
    const int mask = inputNamed(masked, "Mask");
    ASSERT_GE(source, 0);
    ASSERT_GE(mask, 0);
    ASSERT_TRUE( masked->getEffectInstance()->isInputMask(mask) );
    ASSERT_FALSE( masked->getEffectInstance()->isInputOptional(mask) );
    ASSERT_TRUE( masked->connectInput(generator, source) );

    // no checkbox, and the mask is always enabled
    const KnobBoolPtr checkbox = masked->getMaskEnabledKnob(mask);
    ASSERT_TRUE(checkbox);
    EXPECT_TRUE( checkbox->getIsSecret() );
    EXPECT_TRUE( masked->isMaskEnabled(mask) );

    // unconnected: no render, the plug-in isn't called
    int renders = NatronTestPlugin::counter("MaskedRequiredTest.render");
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(masked, 1) ) );
    EXPECT_EQ( renders, NatronTestPlugin::counter("MaskedRequiredTest.render") ) << "rendered with a required mask unconnected";
    EXPECT_EQ( 0, clipConnected(masked, "Mask") );

    // connected, with its checkbox off (e.g. from a project or a script): connected, and the plug-in gets the mask
    ASSERT_TRUE( masked->connectInput(generator, mask) );
    checkbox->setValue(false);
    EXPECT_TRUE( masked->isMaskEnabled(mask) );
    EXPECT_EQ( 1, clipConnected(masked, "Mask") );
    masked->clearPersistentMessage(false);
    renders = NatronTestPlugin::counter("MaskedRequiredTest.render");
    const int images = NatronTestPlugin::counter("MaskedRequiredTest.MaskImage");
    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(masked, 2) ) );
    EXPECT_EQ( renders + 1, NatronTestPlugin::counter("MaskedRequiredTest.render") );
    EXPECT_EQ( images + 1, NatronTestPlugin::counter("MaskedRequiredTest.MaskImage") );

    // its channel None ("the same as disconnecting the input") switches it off: unconnected, no render, and not a
    // connected mask without an image
    const KnobChoicePtr channel = std::dynamic_pointer_cast<KnobChoice>( masked->getKnobByName("maskChannel_Mask") );
    ASSERT_TRUE(channel);
    channel->setValueFromID("None", 0);
    ASSERT_EQ( std::string("None"), channel->getActiveEntry().id );
    EXPECT_FALSE( masked->isMaskEnabled(mask) );
    EXPECT_EQ( 0, clipConnected(masked, "Mask") );
    masked->clearPersistentMessage(false);
    renders = NatronTestPlugin::counter("MaskedRequiredTest.render");
    const int noImage = NatronTestPlugin::counter("MaskedRequiredTest.MaskNoImage");
    {
        // (in background mode, a persistent message is only printed)
        NatronTestPlugin::PrintedMessages printed;
        EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(masked, 3) ) );
        EXPECT_NE( std::string::npos, printed.output().find("Cannot render: the required mask Mask is connected, but its channel is None.") )
                << printed.output();
    }
    EXPECT_EQ( renders, NatronTestPlugin::counter("MaskedRequiredTest.render") ) << "rendered with a required mask on None";
    EXPECT_EQ( noImage, NatronTestPlugin::counter("MaskedRequiredTest.MaskNoImage") );

    // the control: an optional mask keeps its checkbox, which switches it off
    NodePtr optional = NatronTestPlugin::createNode("net.natron.test.Masked");
    ASSERT_TRUE(optional);
    const int optionalMask = inputNamed(optional, "Mask");
    ASSERT_GE(optionalMask, 0);
    ASSERT_TRUE( optional->connectInput(generator, optionalMask) );
    const KnobBoolPtr optionalCheckbox = optional->getMaskEnabledKnob(optionalMask);
    ASSERT_TRUE(optionalCheckbox);
    EXPECT_FALSE( optionalCheckbox->getIsSecret() );
    optionalCheckbox->setValue(false);
    EXPECT_FALSE( optional->isMaskEnabled(optionalMask) );
    EXPECT_EQ( 0, clipConnected(optional, "Mask") );

    optional->destroyNode(true, false);
    masked->destroyNode(true, false);
    generator->destroyNode(true, false);
}
