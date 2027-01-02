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

// clipGetImage, called again in the same render for a larger region, must return an image that covers
// that region (clipped to the RoD), and two calls must return two handles (#1377), also on the output clip
// (#1385). The kOfxActionInstanceChanged action of a clip connected for the first time gets the image of that
// clip (#2286).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

TEST(OfxClipGetImage, LargerRegionAndSeparateHandles)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginClipGetImage, kNatronTestPluginGenerator }) ) {
        return;
    }
    NodePtr source = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginClipGetImage);
    ASSERT_TRUE( source && node );
    ASSERT_TRUE( node->getApp()->getProject()->connectNodes(0, source, node) );

    const int checks = NatronTestPlugin::counter("ClipGetImage.checks");
    const int fetchFailed = NatronTestPlugin::counter("ClipGetImage.fetchFailed");
    const int regionErrors = NatronTestPlugin::counter("ClipGetImage.regionErrors");
    const int sameHandle = NatronTestPlugin::counter("ClipGetImage.sameHandle");
    const int outputSameHandle = NatronTestPlugin::counter("ClipGetImage.outputSameHandle");
    const int outputOtherPixels = NatronTestPlugin::counter("ClipGetImage.outputOtherPixels");
    ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    ASSERT_EQ( checks + 1, NatronTestPlugin::counter("ClipGetImage.checks") );
    EXPECT_EQ( fetchFailed, NatronTestPlugin::counter("ClipGetImage.fetchFailed") );
    EXPECT_EQ( regionErrors, NatronTestPlugin::counter("ClipGetImage.regionErrors") ) << "an image does not cover the requested region";
    EXPECT_EQ( sameHandle, NatronTestPlugin::counter("ClipGetImage.sameHandle") ) << "two calls returned the same image handle";
    // the output clip too (it returned the handle of the first call again, #1385), and both handles show the
    // pixels that the render writes
    EXPECT_EQ( outputSameHandle, NatronTestPlugin::counter("ClipGetImage.outputSameHandle") ) << "two calls on the output clip returned the same image handle";
    EXPECT_EQ( outputOtherPixels, NatronTestPlugin::counter("ClipGetImage.outputOtherPixels") ) << "the two output images have different pixels";

    node->destroyNode(true, false);
    source->destroyNode(true, false);
}

namespace {
// The images the action of InputFetcher got, and the fetches that failed, since the object was created
struct FetchCounts
{
    const int fetched = NatronTestPlugin::counter("InputFetcher.fetched");
    const int failed = NatronTestPlugin::counter("InputFetcher.fetchFailed");

    int newFetched() const { return NatronTestPlugin::counter("InputFetcher.fetched") - fetched; }

    int newFailed() const { return NatronTestPlugin::counter("InputFetcher.fetchFailed") - failed; }
};
} // anonymous namespace

// "Images may be fetched from an attached clip in the following situations... in the kOfxActionInstanceChanged and
// kOfxActionEndInstanceChanged actions with a kOfxPropChangeReason of kOfxChangeUserEdited" (ofxImageClip.rst, OFX
// 1.5.1 and openfx main). The action of InputFetcher fetches the image of Source when Source changed and is connected:
// when it is connected for the first time (its clip preferences are those of the new input during the action), replaced,
// disconnected (no fetch) and connected again. The OpenGL counterpart is
// OpenGLRender.InputChangedActionRendersUpstreamWithOpenGL.
TEST(OfxClipGetImage, InstanceChangedOfANewlyConnectedClip)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginInputFetcher, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr first = nodes.create(kNatronTestPluginGenerator);
    NodePtr second = nodes.create(kNatronTestPluginGenerator);
    NodePtr fetcher = nodes.create(kNatronTestPluginInputFetcher);
    ASSERT_TRUE( first && second && fetcher );
    {
        SCOPED_TRACE("connected for the first time");
        FetchCounts counts;
        ASSERT_TRUE( fetcher->getApp()->getProject()->connectNodes(0, first, fetcher) );
        EXPECT_EQ( 1, counts.newFetched() ) << "the action got no image of its input";
        EXPECT_EQ( 0, counts.newFailed() );
    }
    {
        SCOPED_TRACE("replaced");
        FetchCounts counts;
        ASSERT_TRUE( fetcher->replaceInput(second, 0) );
        EXPECT_EQ( 1, counts.newFetched() ) << "the action got no image of its input";
        EXPECT_EQ( 0, counts.newFailed() );
    }
    {
        SCOPED_TRACE("disconnected");
        FetchCounts counts;
        ASSERT_EQ( 0, fetcher->disconnectInput(0) );
        EXPECT_EQ( 0, counts.newFetched() );
        EXPECT_EQ( 0, counts.newFailed() );
    }
    {
        SCOPED_TRACE("connected again");
        FetchCounts counts;
        ASSERT_TRUE( fetcher->connectInput(first, 0) );
        EXPECT_EQ( 1, counts.newFetched() ) << "the action got no image of its input";
        EXPECT_EQ( 0, counts.newFailed() );
    }
}

// The same, with InputFetcher inside a Group, after its Input node: the Group passes the change of its input to the
// nodes after the Input node, which get the image of the node connected to the Group (from outside). Then InputFetcher
// is connected again to the Input node, with the Group connected (from inside).
TEST(OfxClipGetImage, InstanceChangedOfAClipConnectedThroughAGroup)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginInputFetcher, kNatronTestPluginGenerator }) ) {
        return;
    }
    const NatronTest::GroupInitialNodes noInitialNodes = NatronTest::GroupInitialNodes::eNone;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr groupNode = nodes.add( NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), noInitialNodes) );
    ASSERT_TRUE( generator && groupNode );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE(group);
    NodePtr input = NatronTest::createNode(PLUGINID_NATRON_INPUT, group, noInitialNodes);
    NodePtr fetcher = NatronTest::createNode(kNatronTestPluginInputFetcher, group, noInitialNodes);
    NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group, noInitialNodes);
    ASSERT_TRUE( input && fetcher && output );
    ASSERT_TRUE( fetcher->connectInput(input, 0) ); // nothing connected to the Group yet
    ASSERT_TRUE( output->connectInput(fetcher, 0) );
    {
        SCOPED_TRACE("the Group connected, from outside");
        FetchCounts counts;
        ASSERT_TRUE( groupNode->connectInput(generator, 0) );
        EXPECT_EQ( 1, counts.newFetched() ) << "the action got no image of the input of the Group";
        EXPECT_EQ( 0, counts.newFailed() );
    }
    ASSERT_EQ( 0, fetcher->disconnectInput(0) );
    {
        SCOPED_TRACE("the Input node connected, from inside");
        FetchCounts counts;
        ASSERT_TRUE( fetcher->connectInput(input, 0) );
        EXPECT_EQ( 1, counts.newFetched() ) << "the action got no image of the input of the Group";
        EXPECT_EQ( 0, counts.newFailed() );
    }
}

// "All Planes" checked (the default of the effects that render all the planes, e.g. LensDistortion), or a layer selected
// that the input doesn't have: no layer of the input is selected then, and clipGetImage gave no image in
// kOfxActionInstanceChanged, when the user changes a parameter or presses a button. It gives the image of the clip's
// components, as when the input has the selected layer, and as in a render.
TEST(OfxClipGetImage, InstanceChangedWithoutASelectedLayer)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginInputFetcher, kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr fetcher = nodes.create(kNatronTestPluginInputFetcher);
    ASSERT_TRUE( generator && fetcher );
    ASSERT_TRUE( fetcher->getApp()->getProject()->connectNodes(0, generator, fetcher) );
    KnobBoolPtr allPlanes = std::dynamic_pointer_cast<KnobBool>( fetcher->getKnobByName(kNodeParamProcessAllLayers) );
    KnobIntPtr fetch = std::dynamic_pointer_cast<KnobInt>( fetcher->getKnobByName("fetch") );
    KnobChoicePtr layer = std::dynamic_pointer_cast<KnobChoice>( fetcher->getKnobByName("Source_" kOutputChannelsKnobName) );
    ASSERT_TRUE( allPlanes && fetch && layer );
    const ChoiceOption inputLayer = layer->getActiveEntry();
    const ChoiceOption missingLayer(kNatronDisparityLeftPlaneID);
    ASSERT_FALSE( layer->hasOption_mt_safe(missingLayer.id) );
    struct Case
    {
        const char* name;
        bool allPlanes;
        ChoiceOption layer;
    };
    const Case cases[] = {
        { "a layer of the input", false, inputLayer },
        { "All Planes checked", true, inputLayer },
        { "a layer that the input lacks", false, missingLayer },
    };
    int value = fetch->getValue();
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        allPlanes->setValue(c.allPlanes);
        layer->setActiveEntry(c.layer);
        FetchCounts counts;
        ignore_result( fetch->setValue(++value, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL) );
        EXPECT_EQ( 1, counts.newFetched() ) << "the action got no image of its input";
        EXPECT_EQ( 0, counts.newFailed() );
    }
}
