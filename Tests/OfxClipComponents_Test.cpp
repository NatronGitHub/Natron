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

// The components and depths that the host gives the clips of an OpenFX plug-in by default, before its clip preferences
// action, and what it keeps of the plug-in's requests (ofxClipPreferences.rst, ofxImageEffectContexts.rst), with the
// test plug-ins of Tests/OfxTestPlugin/NatronTestPluginComponents.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/LogEntry.h"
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
#define kComponentsGeneralMask "net.natron.test.ComponentsGeneralMask"
#define kComponentsGeneralMaskFirst "net.natron.test.ComponentsGeneralMaskFirst"
#define kDepthByte "net.natron.test.DepthByte" // a filter with an 8-bit RGBA output (NatronTestPluginDepth.cpp)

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

// the depth that the clip preferences give the input of node whose clip is clipName (-1: the output)
ImageBitDepthEnum
clipDepth(const NodePtr& node,
          const std::string& clipName)
{
    const int inputNb = (clipName == kOfxImageEffectOutputClipName) ? -1 : inputOfClip(node, clipName);

    return node->getEffectInstance()->getBitDepth(inputNb);
}

// the pixel aspect ratio that the clip preferences give the input of node whose clip is clipName (-1: the output)
double
clipPAR(const NodePtr& node,
        const std::string& clipName)
{
    const int inputNb = (clipName == kOfxImageEffectOutputClipName) ? -1 : inputOfClip(node, clipName);

    return node->getEffectInstance()->getAspectRatio(inputNb);
}

// an 8-bit RGBA node, created in nodes
NodePtr
createByteNode(NatronTest::NodeScope& nodes)
{
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr byte = nodes.create(kDepthByte);

    if ( !generator || !byte || !NodeCollection::connectNodes(0, generator, byte) ) {
        return NodePtr();
    }

    return byte;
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

// With multiple clip depths, a mandated input keeps the depth of its input if the plug-in supports it, whatever the
// order of the plug-in's supported depths: ComponentsFilter lists float before 8 bits, and its 8-bit Source got float
// (Node::getClosestSupportedBitDepth() returned float as soon as it met it).
TEST(OfxClipComponents, InputKeepsItsSupportedDepth)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsFilter, kDepthByte, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr byte = createByteNode(nodes);
    NodePtr node = nodes.create(kComponentsFilter);
    ASSERT_TRUE(byte && node);
    ASSERT_EQ( eImageBitDepthByte, clipDepth(byte, kOfxImageEffectOutputClipName) );
    ASSERT_TRUE( connectClip(byte, node, kOfxImageEffectSimpleSourceClipName) );

    EXPECT_EQ( eImageBitDepthByte, clipDepth(node, kOfxImageEffectSimpleSourceClipName) );
}

// In the General context, the default Output components are the union of the inputs': an Alpha and a colour input
// make RGBA, so that the Output loses neither the colour nor the alpha (#2471). Natron gave the most components, so RGB
// and Alpha made RGB. The spec's default covers RGBA and Alpha only ("RGBA if any of the inputs is RGBA", "otherwise A
// if the effect has any inputs", ofxClipPreferences.rst); RGB and Alpha giving RGBA is the convention of HostSupport's
// default clip preferences and the Support library's getDefaultOutputClipComponents().
TEST(OfxClipComponents, GeneralAlphaAndColourMakeRGBA)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsGeneral, kComponentsRGB, kComponentsAlpha }) ) {
        return;
    }
    struct Case
    {
        const char* name;
        const char* source; // the generators connected to Source and Extra
        const char* extra;
        int output; // the default Output components
    };
    const Case cases[] = {
        { "RGB and Alpha", kComponentsRGB, kComponentsAlpha, 4 },
        { "Alpha and RGB", kComponentsAlpha, kComponentsRGB, 4 },
        { "Alpha and Alpha", kComponentsAlpha, kComponentsAlpha, 1 },
        { "RGB and RGB", kComponentsRGB, kComponentsRGB, 3 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NatronTest::NodeScope nodes;
        NodePtr source = nodes.create(c.source);
        NodePtr extra = nodes.create(c.extra);
        NodePtr node = nodes.create(kComponentsGeneral);
        ASSERT_TRUE(source && extra && node);
        ASSERT_TRUE( connectClip(source, node, kOfxImageEffectSimpleSourceClipName) );
        ASSERT_TRUE( connectClip(extra, node, "Extra") );

        EXPECT_EQ( c.output, clipComponents(node, kOfxImageEffectOutputClipName) );
    }
}

// A mask doesn't bring its channels into the output: in the General context, an RGB Source with a connected mask keeps
// an RGB default output, as before #2471. With the mask in the union, the output became RGBA, and the masked
// openfx-misc filters that require the Source's components on Output (Grade, Invert, Clamp...) failed to render on RGB
// footage. This holds whatever the input order (a mask before Source gave RGBA too).
TEST(OfxClipComponents, GeneralMaskDoesNotAddAlpha)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsGeneralMask, kComponentsGeneralMaskFirst, kComponentsRGB,
                                                 kComponentsAlpha }) ) {
        return;
    }
    struct Case
    {
        const char* name;
        const char* plugin;
        bool maskFirst; // the plug-in defines Mask before Source
        bool source; // an RGB input on Source
        int output; // the default Output components
    };
    const Case cases[] = {
        { "Source, then Mask", kComponentsGeneralMask, false, true, 3 },
        { "Mask, then Source", kComponentsGeneralMaskFirst, true, true, 3 }, // the input order doesn't matter
        { "a lone Mask", kComponentsGeneralMask, false, false, 1 }, // as before: the mask's components
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NatronTest::NodeScope nodes;
        NodePtr rgb = nodes.create(kComponentsRGB);
        NodePtr alpha = nodes.create(kComponentsAlpha);
        NodePtr node = nodes.create(c.plugin);
        ASSERT_TRUE(rgb && alpha && node);
        const int mask = inputOfClip(node, "Mask");
        ASSERT_TRUE( node->getEffectInstance()->isInputMask(mask) );
        ASSERT_EQ( c.maskFirst, mask < inputOfClip(node, kOfxImageEffectSimpleSourceClipName) );
        if (c.source) {
            ASSERT_TRUE( connectClip(rgb, node, kOfxImageEffectSimpleSourceClipName) );
        }
        ASSERT_TRUE( connectClip(alpha, node, "Mask") );

        EXPECT_EQ( c.output, clipComponents(node, kOfxImageEffectOutputClipName) );
    }
}

// In the Paint, Transition and Retimer contexts, "the pixel depths of the *Source*, *Brush* and *Output* clips", "of
// the "SourceFrom", "SourceTo" and *Output* clips", "of the *Source* and *Output* clips will always be the same"
// (ofxImageEffectContexts.rst): by default they all get the deepest input depth, even if the plug-in supports multiple
// clip depths (#2471). Each mandated input kept its own depth. (Natron doesn't instantiate the Retimer context.)
TEST(OfxClipComponents, MandatedClipsHaveTheSameDepth)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsPaint, kComponentsTransition, kComponentsRGB, kComponentsAlpha, kDepthByte,
                                                 kNatronTestPluginGenerator }) ) {
        return;
    }
    struct Case
    {
        const char* plugin;
        const char* byteClip; // connected to an 8-bit input
        const char* floatClip; // connected to a float input
        const char* floatInput; // the plug-in of that input
    };
    const Case cases[] = {
        { kComponentsPaint, kOfxImageEffectSimpleSourceClipName, "Brush", kComponentsAlpha },
        { kComponentsTransition, kOfxImageEffectTransitionSourceFromClipName, kOfxImageEffectTransitionSourceToClipName, kComponentsRGB },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.plugin);
        NatronTest::NodeScope nodes;
        NodePtr byte = createByteNode(nodes);
        NodePtr floatInput = nodes.create(c.floatInput);
        NodePtr node = nodes.create(c.plugin);
        ASSERT_TRUE(byte && floatInput && node);
        ASSERT_EQ( eImageBitDepthByte, clipDepth(byte, kOfxImageEffectOutputClipName) );
        ASSERT_TRUE( connectClip(byte, node, c.byteClip) );
        ASSERT_TRUE( connectClip(floatInput, node, c.floatClip) );

        EXPECT_EQ( eImageBitDepthFloat, clipDepth(node, c.byteClip) );
        EXPECT_EQ( eImageBitDepthFloat, clipDepth(node, c.floatClip) );
        EXPECT_EQ( eImageBitDepthFloat, clipDepth(node, kOfxImageEffectOutputClipName) );
    }
}

namespace {
// the plug-in's clip preferences request Alpha, 8 bits and a PAR of 2 on its clips while this exists
// (NatronTestPluginComponents.cpp)
class RequestScope
{
public:
    // plugin: its ID, net.natron.test.<name>
    explicit RequestScope(const std::string& plugin)
        : _counter(plugin.substr(plugin.rfind('.') + 1) + ".request")
    {
        NatronTestPlugin::setCounter(_counter, 1);
    }

    RequestScope(const RequestScope&) = delete;
    RequestScope& operator=(const RequestScope&) = delete;

    ~RequestScope()
    {
        NatronTestPlugin::setCounter(_counter, 0);
    }

private:
    std::string _counter;
};

// the last warning of the log about the pixel preferences that the plug-in may not change, empty if none
std::string
lastPixelPreferencesWarning()
{
    std::list<LogEntry> entries;
    appPTR->getErrorLog_mt_safe(&entries);
    for (std::list<LogEntry>::const_reverse_iterator it = entries.rbegin(); it != entries.rend(); ++it) {
        if ( it->message.contains( QString::fromUtf8("cannot change any of the pixel preferences") ) ) {
            return it->message.toStdString();
        }
    }

    return std::string();
}
} // anonymous namespace

// In the Paint, Transition and Retimer contexts, "a plugin cannot change any of the pixel preferences of any of the
// clips" (ofxImageEffectContexts.rst), which are "the depth of a clip's pixels", "the components of a clip's pixels" and
// "the pixel aspect ratio of a clip" (ofxClipPreferences.rst): the host ignores the plug-in's requests on Output and the
// mandated inputs, with a warning that names them, as HostSupport does (https://github.com/NatronGitHub/openfx/issues/488).
// "Optional input clips do not have any context specific restrictions on plugin set preferences": Extra gets the
// requests. Natron applied them all. In the Filter context, the plug-in's depth and PAR requests are applied, with no
// warning. The plug-ins support multiple clip depths and PARs, so that the requests are otherwise allowed. (Natron
// doesn't instantiate the Retimer context.)
TEST(OfxClipComponents, PluginCannotChangeThePixelPreferences)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kComponentsPaint, kComponentsTransition, kComponentsFilter, kComponentsRGB,
                                                 kComponentsAlpha }) ) {
        return;
    }
    struct Clip
    {
        const char* name;
        const char* input; // the plug-in connected to it
        int components; // its clip preferences (0: not checked)
        ImageBitDepthEnum depth;
        double par;
    };
    struct Case
    {
        const char* plugin;
        std::vector<Clip> clips; // the inputs, then Output
        bool warning; // a warning names the requests on Output and the first input, and not those on Extra
    };
    const ImageBitDepthEnum f = eImageBitDepthFloat;
    const ImageBitDepthEnum b = eImageBitDepthByte;
    const Case cases[] = {
        { kComponentsPaint, {
              { kOfxImageEffectSimpleSourceClipName, kComponentsRGB, 3, f, 1. },
              { "Brush", kComponentsAlpha, 1, f, 1. },
              { "Extra", kComponentsRGB, 1, b, 2. },
              { kOfxImageEffectOutputClipName, 0, 3, f, 1. },
          }, true },
        { kComponentsTransition, {
              { kOfxImageEffectTransitionSourceFromClipName, kComponentsRGB, 4, f, 1. },
              { kOfxImageEffectTransitionSourceToClipName, kComponentsAlpha, 4, f, 1. },
              { "Extra", kComponentsRGB, 1, b, 2. },
              { kOfxImageEffectOutputClipName, 0, 4, f, 1. },
          }, true },
        // Filter: the components of Source and Output are not checked. "In all contexts, except for the general
        // context, mandated input clips cannot have their component types remapped, nor can the output"
        // (ofxClipPreferences.rst), but Natron, like HostSupport, applies the plug-in's requests there.
        { kComponentsFilter, {
              { kOfxImageEffectSimpleSourceClipName, kComponentsRGB, 0, b, 2. },
              { "Extra", kComponentsRGB, 1, b, 2. },
              { kOfxImageEffectOutputClipName, 0, 0, b, 2. },
          }, false },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.plugin);
        RequestScope request(c.plugin);
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(c.plugin);
        ASSERT_TRUE(node);
        appPTR->clearErrorLog_mt_safe();
        for (const Clip& clip : c.clips) {
            if (clip.input) {
                NodePtr input = nodes.create(clip.input);
                ASSERT_TRUE(input);
                ASSERT_TRUE( connectClip(input, node, clip.name) );
            }
        }
        for (const Clip& clip : c.clips) {
            SCOPED_TRACE(clip.name);
            if (clip.components) {
                EXPECT_EQ( clip.components, clipComponents(node, clip.name) );
            }
            EXPECT_EQ( clip.depth, clipDepth(node, clip.name) );
            EXPECT_EQ( clip.par, clipPAR(node, clip.name) );
        }

        const std::string warning = lastPixelPreferencesWarning();
        if (c.warning) {
            const std::string first = c.clips.front().name;
            const std::vector<std::string> requests = {
                "OfxImageClipPropComponents_Output OfxImageComponentAlpha;", "OfxImageClipPropDepth_Output OfxBitDepthByte;",
                "OfxImageClipPropPAR_Output 2;", "OfxImageClipPropComponents_" + first + " OfxImageComponentAlpha;",
                "OfxImageClipPropDepth_" + first + " OfxBitDepthByte;", "OfxImageClipPropPAR_" + first + " 2;",
            };
            for (const std::string& ignored : requests) {
                EXPECT_NE( std::string::npos, warning.find(ignored) ) << ignored << " in: " << warning;
            }
            EXPECT_EQ( std::string::npos, warning.find("_Extra") ) << warning;
        } else {
            EXPECT_EQ( std::string(), warning );
        }
    }
}
