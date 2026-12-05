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

// The components that the host gives the clips of an OpenFX plug-in by default, before its clip preferences action
// (ofxClipPreferences.rst, ofxImageEffectContexts.rst), with the test plug-ins of
// Tests/OfxTestPlugin/NatronTestPluginComponents.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"

#include "OfxTestPlugin.h"

#define kComponentsRGBA "net.natron.test.ComponentsRGBA"
#define kComponentsRGB "net.natron.test.ComponentsRGB"
#define kComponentsAlpha "net.natron.test.ComponentsAlpha"
#define kComponentsFilter "net.natron.test.ComponentsFilter"
#define kComponentsGeneral "net.natron.test.ComponentsGeneral"
#define kComponentsTransition "net.natron.test.ComponentsTransition"
#define kComponentsPaint "net.natron.test.ComponentsPaint"

NATRON_NAMESPACE_USING

namespace {
// the input of node whose clip is clipName, -1 if none
int
inputOfClip(const NodePtr& node,
            const std::string& clipName)
{
    OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( node->getEffectInstance().get() );
    OfxClipInstance* clip = ( effect && effect->effectInstance() ) ?
                            dynamic_cast<OfxClipInstance*>( effect->effectInstance()->getClip(clipName) ) : NULL;

    return ( clip && !clip->isOutput() ) ? clip->getInputNb() : -1;
}

// the number of components that the clip preferences give the input of node whose clip is clipName (-1: the output)
int
clipComponents(const NodePtr& node,
               const std::string& clipName)
{
    const int inputNb = (clipName == kOfxImageEffectOutputClipName) ? -1 : inputOfClip(node, clipName);

    return node->getEffectInstance()->getMetadataNComps(inputNb);
}

// connect input to the input of node whose clip is clipName
::testing::AssertionResult
connectClip(const NodePtr& input,
            const NodePtr& node,
            const std::string& clipName)
{
    const int inputNb = inputOfClip(node, clipName);

    if (inputNb < 0) {
        return ::testing::AssertionFailure() << "no clip " << clipName;
    }
    if ( !NodeCollection::connectNodes(inputNb, input, node) ) {
        return ::testing::AssertionFailure() << "cannot connect " << clipName;
    }

    return ::testing::AssertionSuccess();
}

// what the plug-in read on its clip clipName in its last clip preferences action (NatronTestPluginComponents.cpp)
int
seen(const char* plugin,
     const std::string& clipName,
     const char* what)
{
    return NatronTestPlugin::counter(std::string(plugin) + "." + clipName + "." + what);
}

// forget what the plug-in read on its clip clipName (an impossible value), so that a test sees what the next action reads
void
forgetSeen(const char* plugin,
           const std::string& clipName)
{
    for (const char* what : { "connected", "components", "unmapped" }) {
        NatronTestPlugin::setCounter(std::string(plugin) + "." + clipName + "." + what, -2);
    }
}
} // anonymous namespace

// In the Filter context, "a plugin cannot change the component type of the *Output* clip, it will always be the same
// as the *Source* clip" (ofxImageEffectContexts.rst): the default Output components are the Source's, whatever the
// optional inputs (#2344). They were the most components of all the inputs. The General context keeps that rule
// ("RGBA if any of the inputs is RGBA", ofxClipPreferences.rst).
TEST(OfxClipComponents, FilterOutputHasTheSourceComponents)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsFilter, kComponentsGeneral, kComponentsRGB, kComponentsRGBA }) ) {
        return;
    }
    struct Case
    {
        const char* plugin;
        int output; // the default Output components
    };
    const Case cases[] = {
        { kComponentsFilter, 3 }, // the Source's
        { kComponentsGeneral, 4 }, // the most of all the inputs
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.plugin);
        NatronTest::NodeScope nodes;
        NodePtr rgb = nodes.create(kComponentsRGB);
        NodePtr rgba = nodes.create(kComponentsRGBA);
        NodePtr node = nodes.create(c.plugin);
        ASSERT_TRUE(rgb && rgba && node);
        ASSERT_EQ( 3, clipComponents(rgb, kOfxImageEffectOutputClipName) );
        ASSERT_EQ( 4, clipComponents(rgba, kOfxImageEffectOutputClipName) );
        ASSERT_TRUE( connectClip(rgb, node, kOfxImageEffectSimpleSourceClipName) );
        ASSERT_TRUE( connectClip(rgba, node, "Extra") );

        EXPECT_EQ( c.output, clipComponents(node, kOfxImageEffectOutputClipName) );
        EXPECT_EQ( 3, clipComponents(node, kOfxImageEffectSimpleSourceClipName) );
    }
}

// In the Transition context, "the component types of the "SourceFrom", "SourceTo" and *Output* clips will always be
// the same" (ofxImageEffectContexts.rst): the three get the union of the sources' components (#2344), as HostSupport's
// default clip preferences join them: an Alpha and a colour source make RGBA, so that neither loses its channels.
// SourceFrom kept its own components.
TEST(OfxClipComponents, TransitionClipsHaveTheSameComponents)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsTransition, kComponentsRGB, kComponentsRGBA, kComponentsAlpha }) ) {
        return;
    }
    struct Case
    {
        const char* name;
        const char* from; // the generators connected to SourceFrom and SourceTo
        const char* to;
        int components; // of the three clips
    };
    const Case cases[] = {
        { "RGB and RGBA", kComponentsRGB, kComponentsRGBA, 4 },
        { "RGB and Alpha", kComponentsRGB, kComponentsAlpha, 4 },
        { "Alpha and Alpha", kComponentsAlpha, kComponentsAlpha, 1 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NatronTest::NodeScope nodes;
        NodePtr from = nodes.create(c.from);
        NodePtr to = nodes.create(c.to);
        NodePtr node = nodes.create(kComponentsTransition);
        ASSERT_TRUE(from && to && node);
        ASSERT_TRUE( connectClip(from, node, kOfxImageEffectTransitionSourceFromClipName) );
        ASSERT_TRUE( connectClip(to, node, kOfxImageEffectTransitionSourceToClipName) );

        EXPECT_EQ( c.components, clipComponents(node, kOfxImageEffectOutputClipName) );
        EXPECT_EQ( c.components, clipComponents(node, kOfxImageEffectTransitionSourceFromClipName) );
        EXPECT_EQ( c.components, clipComponents(node, kOfxImageEffectTransitionSourceToClipName) );
    }
}

// In the Paint context, "the component type of *Source* and *Output* will always be the same"
// (ofxImageEffectContexts.rst): an RGB Source gives an RGB Output, whatever the Brush (Alpha) and an RGBA optional
// input (#2344). The Output was RGBA, the most of all the inputs.
TEST(OfxClipComponents, PaintOutputHasTheSourceComponents)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsPaint, kComponentsRGB, kComponentsRGBA, kComponentsAlpha }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr rgb = nodes.create(kComponentsRGB);
    NodePtr alpha = nodes.create(kComponentsAlpha);
    NodePtr rgba = nodes.create(kComponentsRGBA);
    NodePtr node = nodes.create(kComponentsPaint);
    ASSERT_TRUE(rgb && alpha && rgba && node);
    ASSERT_TRUE( connectClip(rgb, node, kOfxImageEffectSimpleSourceClipName) );
    ASSERT_TRUE( connectClip(alpha, node, "Brush") );
    ASSERT_TRUE( connectClip(rgba, node, "Extra") );

    EXPECT_EQ( 3, clipComponents(node, kOfxImageEffectOutputClipName) );
    EXPECT_EQ( 3, clipComponents(node, kOfxImageEffectSimpleSourceClipName) );
    EXPECT_EQ( 1, clipComponents(node, "Brush") );
}

// An unconnected input clip, also an optional one, has the components "kOfxImageComponentNone (implying a clip is
// unconnected)" (kOfxImageEffectPropComponents and kOfxImageClipPropUnmappedComponents, ofxImageEffect.h), also after
// it was disconnected, where it had the components of another input or RGBA (#2302). A connected one has its own.
TEST(OfxClipComponents, UnconnectedInputHasNoComponents)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsGeneral, kComponentsRGB, kComponentsAlpha }) ) {
        return;
    }
    const char* const plugin = "ComponentsGeneral";
    NatronTest::NodeScope nodes;
    NodePtr rgb = nodes.create(kComponentsRGB);
    NodePtr alpha = nodes.create(kComponentsAlpha);
    NodePtr node = nodes.create(kComponentsGeneral);
    ASSERT_TRUE(rgb && alpha && node);
    forgetSeen(plugin, kOfxImageEffectSimpleSourceClipName);
    forgetSeen(plugin, "Extra");
    ASSERT_TRUE( connectClip(rgb, node, kOfxImageEffectSimpleSourceClipName) );

    // what the plug-in reads in its clip preferences action
    EXPECT_EQ( 1, seen(plugin, kOfxImageEffectSimpleSourceClipName, "connected") );
    EXPECT_EQ( 3, seen(plugin, kOfxImageEffectSimpleSourceClipName, "components") );
    EXPECT_EQ( 3, seen(plugin, kOfxImageEffectSimpleSourceClipName, "unmapped") );
    EXPECT_EQ( 0, seen(plugin, "Extra", "connected") );
    EXPECT_EQ( 0, seen(plugin, "Extra", "components") );
    EXPECT_EQ( 0, seen(plugin, "Extra", "unmapped") );

    // connected, then disconnected
    ASSERT_TRUE( connectClip(alpha, node, "Extra") );
    EXPECT_EQ( 1, seen(plugin, "Extra", "connected") );
    EXPECT_EQ( 1, seen(plugin, "Extra", "unmapped") );
    forgetSeen(plugin, "Extra");
    ASSERT_TRUE( NodeCollection::disconnectNodes(alpha, node) );
    EXPECT_EQ( 0, seen(plugin, "Extra", "connected") );
    EXPECT_EQ( 0, seen(plugin, "Extra", "components") );
    EXPECT_EQ( 0, seen(plugin, "Extra", "unmapped") );

    // and outside the actions
    OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( node->getEffectInstance().get() );
    ASSERT_TRUE( effect && effect->effectInstance() );
    OFX::Host::ImageEffect::ClipInstance* extra = effect->effectInstance()->getClip("Extra");
    ASSERT_TRUE(extra);
    EXPECT_EQ( std::string(kOfxImageComponentNone), extra->getProps().getStringProperty(kOfxImageEffectPropComponents) );
    EXPECT_EQ( std::string(kOfxImageComponentNone), extra->getProps().getStringProperty(kOfxImageClipPropUnmappedComponents) );
}

// A plug-in that gives Output the components of an input that is unconnected, i.e. kOfxImageComponentNone, which is
// "not valid for an image" (ofxImageEffect.h), gets the default Output components instead (#2302).
TEST(OfxClipComponents, OutputKeepsItsDefaultIfThePluginGivesItNone)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ComponentsFromExtra", kComponentsRGB }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr rgb = nodes.create(kComponentsRGB);
    NodePtr node = nodes.create("net.natron.test.ComponentsFromExtra");
    ASSERT_TRUE(rgb && node);
    forgetSeen("ComponentsFromExtra", "Extra");
    ASSERT_TRUE( connectClip(rgb, node, kOfxImageEffectSimpleSourceClipName) );
    ASSERT_EQ( 0, seen("ComponentsFromExtra", "Extra", "unmapped") );

    EXPECT_EQ( 3, clipComponents(node, kOfxImageEffectOutputClipName) );
}
