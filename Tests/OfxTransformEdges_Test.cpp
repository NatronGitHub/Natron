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

// The edge handling of folded transforms (ofxNatron.h, kNatronOfxImageEffectPropTransformEdges). When Natron folds a
// chain of transforms into the matrix of the image that the next effect receives (kFnOfxPropMatrix2D,
// EffectInstance::tryConcatenateTransforms()), it sets the edge handling of the chain next to it: the value of the
// folded node closest to the source that isn't 0 (none), or 0. A value other than 1 (black outside) and 2 (extend
// edges) reads as 0. A disabled node isn't folded, and the effect that receives the image applies its own edge
// handling: neither counts. A node that doesn't fold breaks the chain: the nodes beyond it don't count. A Dot folds
// as the identity, with no edge handling. With nothing folded, the image has neither the matrix nor the edge
// handling. The host descriptor says that Natron does this
// (kNatronOfxImageEffectHostPropSupportsTransformEdges).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxNatron.h>
#include <ofxhImageEffect.h>

#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
const int kNone = kNatronOfxImageEffectPropTransformEdgesNone;
const int kBlackOutside = kNatronOfxImageEffectPropTransformEdgesBlackOutside;
const int kExtend = kNatronOfxImageEffectPropTransformEdgesExtend;
const int kDisabled = -100; // in a chain: a disabled node, whose edges parameter is Black Outside
const int kNoFold = -101; // in a chain: a node that doesn't fold (its transform action returns the default), with Black Outside
const int kDot = -102; // in a chain: a Dot

// A Generator followed by a TransformEdges node for each value of chain (from the source), then the receiver, a
// TransformEdges node with Black Outside. Renders the receiver; edges and tx get its counters: the edge handling of
// its Source image (-1 if none) and the x translation of its matrix, the number of folded nodes (-1 if none). kDisabled,
// kNoFold and kDot stand for the nodes they name.
void
renderChain(const std::vector<int>& chain,
            int* edges,
            int* tx)
{
    NatronTest::NodeScope nodes;
    NodePtr previous = nodes.create(kNatronTestPluginGenerator);

    ASSERT_TRUE( bool(previous) );
    std::vector<int> values = chain;
    values.push_back(kBlackOutside); // the receiver
    for (int value : values) {
        NodePtr node = nodes.create( (value == kDot) ? PLUGINID_NATRON_DOT : kNatronTestPluginTransformEdges );
        ASSERT_TRUE( bool(node) );
        if (value != kDot) {
            KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName("edges") );
            ASSERT_TRUE( bool(knob) ) << "no edges parameter";
            const bool special = (value == kDisabled) || (value == kNoFold);
            knob->setValue(special ? kBlackOutside : value);
            if (value == kDisabled) {
                node->setNodeDisabled(true);
            } else if (value == kNoFold) {
                KnobBoolPtr fold = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("fold") );
                ASSERT_TRUE( bool(fold) ) << "no fold parameter";
                fold->setValue(false);
            }
        }
        ASSERT_TRUE( node->getApp()->getProject()->connectNodes(0, previous, node) );
        previous = node;
    }
    appPTR->clearAllCaches(); // the receiver renders, even if an earlier case rendered the same graph
    NatronTestPlugin::setCounter("TransformEdges.render.edges", -2);
    NatronTestPlugin::setCounter("TransformEdges.render.tx", -2);
    ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(previous, 1.) ) ) << "the render failed";
    *edges = NatronTestPlugin::counter("TransformEdges.render.edges");
    *tx = NatronTestPlugin::counter("TransformEdges.render.tx");
}
}

// The host sets kNatronOfxImageEffectHostPropSupportsTransformEdges (ofxNatron.h), for
// https://github.com/NatronGitHub/Natron/issues/2518.
TEST(OfxTransformEdges, HostDescriptor)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    EXPECT_EQ( 1, OFX::Host::ImageEffect::gImageEffectHost->getProperties().getIntProperty(kNatronOfxImageEffectHostPropSupportsTransformEdges) );
}

// Chains of one to three folded nodes, with Black Outside or Extend Edges on the first node, on a later one, and on
// both: the folded value is that of the node closest to the source that isn't 0. The matrix is unchanged (one
// translation by 1 per folded node). This is kNatronOfxImageEffectPropTransformEdges (ofxNatron.h), for
// https://github.com/NatronGitHub/Natron/issues/2518.
TEST(OfxTransformEdges, ClosestToTheSourceWins)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges }) ) {
        return;
    }
    struct Case
    {
        const char* name;
        std::vector<int> chain; // the folded nodes, from the source
        int edges; // on the receiver's image
        int tx; // the folded translation
    };
    const Case cases[] = {
        { "none", { kNone }, kNone, 1 },
        { "one black outside", { kBlackOutside }, kBlackOutside, 1 },
        { "one extend", { kExtend }, kExtend, 1 },
        { "two, black outside first", { kBlackOutside, kNone }, kBlackOutside, 2 },
        { "two, extend later", { kNone, kExtend }, kExtend, 2 },
        { "two, both", { kExtend, kBlackOutside }, kExtend, 2 },
        { "three, none", { kNone, kNone, kNone }, kNone, 3 },
        { "three, black outside first, extend last", { kBlackOutside, kNone, kExtend }, kBlackOutside, 3 },
        { "three, extend in the middle, black outside last", { kNone, kExtend, kBlackOutside }, kExtend, 3 },
        { "three, black outside last", { kNone, kNone, kBlackOutside }, kBlackOutside, 3 },
        // a value that isn't valid reads as 0
        { "not valid, then extend", { 3, kExtend }, kExtend, 2 },
        { "not valid", { -1, 7 }, kNone, 2 },
        // a disabled node isn't folded (its edges parameter is Black Outside)
        { "disabled", { kDisabled, kExtend }, kExtend, 1 },
        { "only disabled", { kNone, kDisabled }, kNone, 1 },
        // the chain breaks at a node that doesn't fold: what is beyond it doesn't count
        { "broken chain", { kBlackOutside, kNoFold, kNone }, kNone, 1 },
        { "broken chain, extend after the break", { kBlackOutside, kNoFold, kExtend }, kExtend, 1 },
        // a Dot folds as the identity, with no edge handling
        { "dot", { kExtend, kDot, kNone }, kExtend, 2 },
        // nothing folded: no matrix and no edge handling on the image
        { "nothing folded", {}, -1, -1 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        int edges = -3;
        int tx = -3;
        renderChain(c.chain, &edges, &tx);
        EXPECT_EQ(c.edges, edges);
        EXPECT_EQ(c.tx, tx) << "the folded matrix";
    }
}
