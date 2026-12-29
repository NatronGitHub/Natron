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
// When the receiver repeats the edges of the folded source (a folded Extend Edges, or a folded value of 0 and the
// receiver's own edge handling isn't Black Outside), its region of interest, mapped by the inverse of the folded matrix,
// is clamped into the source's region of definition in the request pass instead of being intersected with it: a region
// that misses the source still gets its edge pixels, the corner when it misses on both axes, rendered from the
// source's own inputs (#2564).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxNatron.h>
#include <ofxhImageEffect.h>

#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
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

// Renders copy, an EdgeCopy node whose source is the Generator (0.5 everywhere in bounds), from the cache, and counts
// the pixels on the border of bounds that aren't 0.5 (all of them if the render fails): an edge strip that was rendered
// and cached without its source
int
edgePixelsThatArentTheSource(const NodePtr& copy,
                             const RectI& bounds)
{
    ImagePtr image = NatronTestPlugin::renderFrame(copy, 1.);
    const int border = 2 * (bounds.width() + bounds.height()) - 4;
    if ( !image || !image->getBounds().contains(bounds) ) {
        return border;
    }
    Image::ReadAccess acc( image.get() );
    int n = 0;
    for (int y = bounds.y1; y < bounds.y2; ++y) {
        for (int x = bounds.x1; x < bounds.x2; ++x) {
            if ( (x != bounds.x1) && (x != bounds.x2 - 1) && (y != bounds.y1) && (y != bounds.y2 - 1) ) {
                continue; // the edges are where a strip could have been rendered
            }
            const float* p = (const float*)acc.pixelAt(x, y);
            if ( !p || (p[0] != 0.5f) ) {
                ++n;
            }
        }
    }

    return n;
}
}

// The host sets kNatronOfxImageEffectHostPropSupportsTransformEdges (ofxNatron.h), for
// https://github.com/NatronGitHub/Natron/issues/2518.
TEST(OfxTransformEdges, HostDescriptor)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    EXPECT_EQ( 1, OFX::Host::ImageEffect::gImageEffectHost->getProperties().getIntProperty(kNatronOfxImageEffectHostPropSupportsTransformEdges) );
}

// The edge clamp's rule is that of openfx-supportext's ofxsTransformRoIToNearestEdge (openfx-supportext#363), which it
// replaces on Natron: on each side of each axis, where the RoI's near end is before the edge plus the strip (clipped to
// the RoD), the RoI gets the strip added. Along x with a strip 2 thick, then the same along y, the other axis left
// alone. The cases marked "side", and "overlapping by less than the strip" (which only the clip to the RoD separates),
// failed with the earlier rule, which worked per axis and on one side only, from the RoI's far end
// (https://github.com/NatronGitHub/Natron/issues/2564).
TEST(OfxTransformEdges, ClampRule)
{
    struct Case
    {
        const char* name;
        double e1, e2; // the RoD along the axis
        double lo, hi; // the RoI
        double lo2, hi2; // the clamped RoI
    };
    const Case cases[] = {
        { "side: near end inside the low strip", 0., 100., 1., 50., 0., 50. },
        { "side: near end inside the high strip", 0., 100., 50., 99., 50., 100. },
        { "side: both strips of a small RoD", 0., 3., 1., 2., 0., 3. },
        { "side: both strips of a large RoD", 0., 100., 1., 99., 0., 100. },
        { "missing the RoD below", 0., 100., -300., -200., 0., 2. },
        { "missing the RoD above", 0., 100., 200., 300., 98., 100. },
        { "touching the low edge", 0., 100., -10., 0., 0., 2. },
        { "overlapping by less than the strip", 0., 100., -10., 1., -10., 2. }, // the host clips the part beyond the edge
        { "reaching beyond both edges", 0., 100., -10., 110., -10., 110. },
        { "inside, away from the strips", 0., 100., 2., 98., 2., 98. },
        { "a RoD thinner than the strip", 0., 1., 5., 6., 0., 1. },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        RectD roi(c.lo, 10., c.hi, 20.);
        EffectInstance::clampRoIToRoDEdges(RectD(c.e1, 0., c.e2, 30.), 2., 2., &roi);
        EXPECT_EQ( c.lo2, roi.x1 );
        EXPECT_EQ( c.hi2, roi.x2 );
        EXPECT_EQ( 10., roi.y1 );
        EXPECT_EQ( 20., roi.y2 );
        roi = RectD(10., c.lo, 20., c.hi);
        EffectInstance::clampRoIToRoDEdges(RectD(0., c.e1, 30., c.e2), 2., 2., &roi);
        EXPECT_EQ( 10., roi.x1 );
        EXPECT_EQ( 20., roi.x2 );
        EXPECT_EQ( c.lo2, roi.y1 );
        EXPECT_EQ( c.hi2, roi.y2 );
    }
    // a larger RoI never gives fewer pixels once clipped to the RoD
    const RectD rod(0., 0., 10., 10.);
    for (double lo = -3.; lo <= 12.; lo += 0.5) {
        for (double hi = lo + 0.5; hi <= 13.; hi += 0.5) {
            for (double hi2 = hi; hi2 <= 13.; hi2 += 0.5) {
                RectD small(lo, 0., hi, 10.), large(lo, 0., hi2, 10.);
                EffectInstance::clampRoIToRoDEdges(rod, 2., 2., &small);
                EffectInstance::clampRoIToRoDEdges(rod, 2., 2., &large);
                small = small.intersect(rod);
                large = large.intersect(rod);
                if ( small.isNull() ) {
                    continue;
                }
                EXPECT_TRUE( (large.x1 <= small.x1) && (large.x2 >= small.x2) ) << "[" << lo << ", " << hi << "] in [" << lo << ", " << hi2 << "]";
            }
        }
    }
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

// A Generator, optionally an EdgeCopy filter (it supports tiles and copies its source), then a TransformEdges node A
// that translates by (tx, ty) with edges, then the receiver, a TransformEdges node that doesn't move with its own edges
// (receiverEdges). A is folded into the image of the receiver, whose region of interest is its region of definition,
// that of the Generator. With a large translation, that region maps entirely outside the source (left of it, or right
// of it with a negative translation, and below or above it with ty): it is clamped into the source if the receiver
// repeats edges, and gets nothing otherwise. With a translation by 1 it overlaps the source, and ends inside the strip
// at its other edge: it gets that strip too if the receiver repeats edges, and is intersected otherwise. The receiver's
// source pixel is the Generator's 0.5: with EdgeCopy, the request pass asked for the strip upstream too. EdgeCopy,
// rendered on its own afterwards from the cache, has no black strip. Regression test of
// https://github.com/NatronGitHub/Natron/issues/2564.
TEST(OfxTransformEdges, RepeatedEdgesGetTheEdgePixels)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges, kNatronTestPluginEdgeCopy }) ) {
        return;
    }
    const double kFar = 100000.;
    // a translation by the source's width (or height) less 1, with this sign: the region overlaps the source by one
    // pixel, less than the strip, which it is extended to (its union with it)
    const double kUnder = 1e6;
    // the receiver's source bounds on an axis: all of the source's, its first or its last 2 pixels (clamped: the strip is
    // 2 pixels thick, as openfx-supportext's), or all but the last (the overlap of a translation by 1)
    enum Axis { kAll, kFirst, kLast, kCut };
    struct Case
    {
        const char* name;
        int edges; // A's
        double tx, ty; // A's translation
        int receiverEdges;
        bool copy; // an EdgeCopy node between the Generator and A
        bool source; // whether the receiver gets source pixels
        Axis x, y; // if so, its bounds
    };
    const Case cases[] = {
        // the receiver repeats edges: clamped
        { "folded extend", kExtend, kFar, 0., kBlackOutside, false, true, kFirst, kAll },
        { "folded extend, corner", kExtend, kFar, kFar, kBlackOutside, false, true, kFirst, kFirst },
        { "folded extend, other corner", kExtend, -kFar, -kFar, kBlackOutside, false, true, kLast, kLast },
        { "folded none, receiver none", kNone, kFar, kFar, kNone, false, true, kFirst, kFirst },
        { "folded none, receiver extend", kNone, kFar, 0., kExtend, false, true, kFirst, kAll },
        // the same, with a source that has an input
        { "folded extend, through a filter", kExtend, kFar, 0., kBlackOutside, true, true, kFirst, kAll },
        { "folded none, receiver none, corner, through a filter", kNone, -kFar, kFar, kNone, true, true, kLast, kFirst },
        // black edges: nothing, as before
        { "folded black outside", kBlackOutside, kFar, kFar, kNone, false, false, kAll, kAll },
        { "folded none, receiver black outside", kNone, kFar, kFar, kBlackOutside, false, false, kAll, kAll },
        // an overlap by less than the strip: extended to it
        { "folded extend, overlap under the strip", kExtend, kUnder, 0., kBlackOutside, false, true, kFirst, kAll },
        { "folded none, receiver none, overlap under the strip, other corner", kNone, -kUnder, -kUnder, kNone, false, true, kLast, kLast },
        // an overlap whose end is inside the strip at the other edge (a translation by 1): it gets that strip too, the
        // whole source (a larger region never gets fewer pixels); with black edges it is intersected, as before
        { "folded extend, overlap", kExtend, 1., 0., kBlackOutside, false, true, kAll, kAll },
        { "folded black outside, overlap", kBlackOutside, 1., 0., kNone, false, true, kCut, kAll },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr copy = c.copy ? nodes.create(kNatronTestPluginEdgeCopy) : NodePtr();
        NodePtr a = nodes.create(kNatronTestPluginTransformEdges);
        NodePtr receiver = nodes.create(kNatronTestPluginTransformEdges);
        ASSERT_TRUE( generator && a && receiver && (copy || !c.copy) );
        KnobIntPtr edges = std::dynamic_pointer_cast<KnobInt>( a->getKnobByName("edges") );
        KnobDoublePtr tx = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("tx") );
        KnobDoublePtr ty = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("ty") );
        KnobIntPtr receiverEdges = std::dynamic_pointer_cast<KnobInt>( receiver->getKnobByName("edges") );
        KnobDoublePtr receiverTx = std::dynamic_pointer_cast<KnobDouble>( receiver->getKnobByName("tx") );
        ASSERT_TRUE(edges && tx && ty && receiverEdges && receiverTx) << "no edges, tx or ty parameter";
        edges->setValue(c.edges);
        receiverEdges->setValue(c.receiverEdges);
        receiverTx->setValue(0.);
        const ProjectPtr project = generator->getApp()->getProject();
        if (copy) {
            ASSERT_TRUE( project->connectNodes(0, generator, copy) );
        }
        ASSERT_TRUE( project->connectNodes(0, copy ? copy : generator, a) );
        ASSERT_TRUE( project->connectNodes(0, a, receiver) );

        RectD rod;
        EffectInstancePtr source = generator->getEffectInstance();
        ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, 0) );
        const RectI bounds = rod.toPixelEnclosing(0, 1.);
        ASSERT_FALSE( bounds.isNull() );
        ASSERT_LT(bounds.width(), kFar);
        ASSERT_LT(bounds.height(), kFar);
        const auto translation = [&](double t, int size) { return (std::abs(t) == kUnder) ? std::copysign(size - 1., t) : t; };
        const double txValue = translation(c.tx, bounds.width());
        tx->setValue(txValue);
        ty->setValue( translation(c.ty, bounds.height()) );

        appPTR->clearAllCaches();
        NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
        NatronTestPlugin::setCounter("TransformEdges.render.tx", -2);
        NatronTestPlugin::setCounter("TransformEdges.render.pixel", -1);
        for (const char* side : { "x1", "y1", "x2", "y2" }) {
            NatronTestPlugin::setCounter(std::string("TransformEdges.render.") + side, -1000000);
        }
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1.) ) ) << "the render failed";
        EXPECT_EQ( c.source ? 0 : 1, NatronTestPlugin::counter("TransformEdges.render.noSource") );
        if (c.source) {
            EXPECT_EQ( (int)std::lround(txValue), NatronTestPlugin::counter("TransformEdges.render.tx") ) << "A isn't folded";
            const auto first = [](Axis axis, int lo, int hi) { return (axis == kLast) ? hi - 2 : lo; };
            const auto last = [](Axis axis, int lo, int hi) { return (axis == kFirst) ? lo + 2 : (axis == kCut) ? hi - 1 : hi; };
            EXPECT_EQ( first(c.x, bounds.x1, bounds.x2), NatronTestPlugin::counter("TransformEdges.render.x1") );
            EXPECT_EQ( last(c.x, bounds.x1, bounds.x2), NatronTestPlugin::counter("TransformEdges.render.x2") );
            EXPECT_EQ( first(c.y, bounds.y1, bounds.y2), NatronTestPlugin::counter("TransformEdges.render.y1") );
            EXPECT_EQ( last(c.y, bounds.y1, bounds.y2), NatronTestPlugin::counter("TransformEdges.render.y2") );
            EXPECT_EQ( 500, NatronTestPlugin::counter("TransformEdges.render.pixel") ) << "the source pixel isn't the Generator's 0.5";
        }
        if (copy) {
            // EdgeCopy on its own, without clearing the cache: what the receiver's render left there must be its source
            EXPECT_EQ( 0, edgePixelsThatArentTheSource(copy, bounds) ) << "edge pixels of the filter that aren't its source";
        }
    }
}

// The receiver's own transform, with nothing folded into it: a TransformEdges node with its own region of interest
// ("roi" on: its transform's inverse, not clamped to the edge, as openfx-supportext's Transform on a host that sets
// kNatronOfxImageEffectHostPropSupportsTransformEdges) on the Generator, optionally through an EdgeCopy filter. Where
// that region misses the source and the receiver's own edge value isn't Black Outside, the request pass clamps it to
// the source's edge there, as for a folded transform; so does a render without a request pass (an analysis render,
// like the tracker's). A rotated chain whose receiver has its own region of interest is checked too, with the rotation
// folded: its folded source's edge is clamped, with or without a request pass. A receiver that only applies transforms
// (TransformEdgesApplies, as a masked Transform: Natron folds into it but not it) is clamped the same way, folded or
// not; with its own Black Outside and a folded value of 0, it gets nothing. Regression test of
// https://github.com/NatronGitHub/Natron/issues/2564 and https://github.com/NatronGitHub/Natron/issues/2584.
TEST(OfxTransformEdges, OwnRoIGetsTheEdgePixels)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges, kNatronTestPluginTransformEdgesApplies,
                                                kNatronTestPluginEdgeCopy }) ) {
        return;
    }
    const double kFar = 100000.;
    const double kUnder = 1e6; // as in RepeatedEdgesGetTheEdgePixels: a translation by the width less 1, with this sign
    // the receiver's source bounds on an axis, as in RepeatedEdgesGetTheEdgePixels (the strip is 2 pixels thick)
    enum Axis { kAll, kFirst, kLast, kCut };
    struct Case
    {
        const char* name;
        int edges; // the receiver's
        double rotate, tx; // the receiver's transform
        double foldedRotate; // if not 0, a folded TransformEdges node rotates by this before the receiver
        int foldedEdges; // that node's edge value
        bool copy; // an EdgeCopy node right after the Generator
        bool applies; // the receiver is a TransformEdgesApplies (it can't transform, but applies transforms)
        bool noAction; // the receiver's transform action fails ("fold" off), as a blurred masked Transform's
        bool source; // whether the receiver gets source pixels
        Axis x, y; // if so, its bounds
    };
    const Case cases[] = {
        // the receiver repeats edges: clamped
        { "none, translated", kNone, 0., kFar, 0., kNone, false, false, false, true, kFirst, kAll },
        { "none, rotated", kNone, 45., kFar, 0., kNone, false, false, false, true, kFirst, kLast },
        { "extend, rotated, through a filter", kExtend, 45., kFar, 0., kNone, true, false, false, true, kFirst, kLast },
        { "none, rotated the other way, through a filter", kNone, -45., -kFar, 0., kNone, true, false, false, true, kLast, kLast },
        // black edges: nothing, as before
        { "black outside", kBlackOutside, 45., kFar, 0., kNone, false, false, false, false, kAll, kAll },
        // an overlap by less than the strip: extended to it
        { "none, overlap under the strip", kNone, 0., kUnder, 0., kNone, false, false, false, true, kFirst, kAll },
        { "applies only, none, overlap under the strip", kNone, 0., -kUnder, 0., kNone, false, true, false, true, kLast, kAll },
        // an overlap whose end is inside the strip at the other edge: it gets that strip too (as in
        // RepeatedEdgesGetTheEdgePixels)
        { "none, overlap", kNone, 0., 1., 0., kNone, false, false, false, true, kAll, kAll },
        // a folded rotation, the receiver's own region of interest translated far: clamped by the folded path
        { "folded rotation, none", kNone, 0., kFar, 45., kNone, true, false, false, true, kFirst, kLast },
        // a receiver that only applies transforms (a masked Transform)
        { "applies only, none, rotated", kNone, 45., kFar, 0., kNone, false, true, false, true, kFirst, kLast },
        { "applies only, black outside", kBlackOutside, 45., kFar, 0., kNone, false, true, false, false, kAll, kAll },
        { "applies only, folded rotation, black outside", kBlackOutside, 0., kFar, 45., kNone, false, true, false, false, kAll, kAll },
        { "applies only, folded rotation, none", kNone, 0., kFar, 45., kNone, true, true, false, true, kFirst, kLast },
        { "applies only, folded rotation, folded extend, black outside", kBlackOutside, 0., kFar, 45., kExtend, false, true, false,
          true, kFirst, kLast },
        // its transform action fails: its edge handling isn't known, and counts as repeating
        { "applies only, no transform action, rotated", kNone, 45., kFar, 0., kNone, false, true, true, true, kFirst, kLast },
        { "applies only, no transform action, folded rotation", kNone, 0., kFar, 45., kNone, false, true, true, true, kFirst, kLast },
    };
    for (const bool requestPass : { true, false }) {
        for (const Case& c : cases) {
            SCOPED_TRACE( std::string(c.name) + (requestPass ? "" : ", without a request pass") );
            NatronTest::NodeScope nodes;
            NodePtr generator = nodes.create(kNatronTestPluginGenerator);
            NodePtr copy = c.copy ? nodes.create(kNatronTestPluginEdgeCopy) : NodePtr();
            NodePtr folded = (c.foldedRotate != 0.) ? nodes.create(kNatronTestPluginTransformEdges) : NodePtr();
            NodePtr receiver = nodes.create(c.applies ? kNatronTestPluginTransformEdgesApplies : kNatronTestPluginTransformEdges);
            ASSERT_TRUE( generator && receiver && (copy || !c.copy) && ( folded || (c.foldedRotate == 0.) ) );
            const auto setValue = [](const NodePtr& node, const char* name, double value) {
                KnobIPtr knob = node->getKnobByName(name);
                KnobDoublePtr d = std::dynamic_pointer_cast<KnobDouble>(knob);
                KnobIntPtr i = std::dynamic_pointer_cast<KnobInt>(knob);
                KnobBoolPtr b = std::dynamic_pointer_cast<KnobBool>(knob);
                ASSERT_TRUE(d || i || b) << "no parameter " << name;
                if (d) {
                    d->setValue(value);
                } else if (i) {
                    i->setValue( (int)value );
                } else {
                    b->setValue(value != 0.);
                }
            };
            setValue(receiver, "edges", c.edges);
            setValue(receiver, "rotate", c.rotate);
            setValue(receiver, "roi", 1.);
            if (c.noAction) {
                setValue(receiver, "fold", 0.);
            }
            if (folded) {
                setValue(folded, "edges", c.foldedEdges);
                setValue(folded, "rotate", c.foldedRotate);
                setValue(folded, "tx", 0.);
            }
            const ProjectPtr project = generator->getApp()->getProject();
            NodePtr previous = generator;
            for (const NodePtr& node : { copy, folded, receiver }) {
                if (node) {
                    ASSERT_TRUE( project->connectNodes(0, previous, node) );
                    previous = node;
                }
            }

            RectD rod;
            EffectInstancePtr source = generator->getEffectInstance();
            ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, 0) );
            const RectI bounds = rod.toPixelEnclosing(0, 1.);
            ASSERT_FALSE( bounds.isNull() );
            ASSERT_LT(bounds.width() + bounds.height(), kFar / 2);
            setValue(receiver, "tx", (std::abs(c.tx) == kUnder) ? std::copysign(bounds.width() - 1., c.tx) : c.tx);

            appPTR->clearAllCaches();
            NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
            NatronTestPlugin::setCounter("TransformEdges.render.tx", -2);
            NatronTestPlugin::setCounter("TransformEdges.render.pixel", -1);
            for (const char* side : { "x1", "y1", "x2", "y2" }) {
                NatronTestPlugin::setCounter(std::string("TransformEdges.render.") + side, -1000000);
            }
            ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1., true, AbortableRenderInfoPtr(), nullptr, 0, requestPass) ) )
                << "the render failed";
            EXPECT_EQ( c.source ? 0 : 1, NatronTestPlugin::counter("TransformEdges.render.noSource") );
            if (c.source) {
                // no matrix on the image when nothing is folded (-1), the folded node's translation (0) otherwise
                EXPECT_EQ( folded ? 0 : -1, NatronTestPlugin::counter("TransformEdges.render.tx") ) << "what is folded";
                const auto first = [](Axis axis, int lo, int hi) { return (axis == kLast) ? hi - 2 : lo; };
                const auto last = [](Axis axis, int lo, int hi) { return (axis == kFirst) ? lo + 2 : (axis == kCut) ? hi - 1 : hi; };
                EXPECT_EQ( first(c.x, bounds.x1, bounds.x2), NatronTestPlugin::counter("TransformEdges.render.x1") );
                EXPECT_EQ( last(c.x, bounds.x1, bounds.x2), NatronTestPlugin::counter("TransformEdges.render.x2") );
                EXPECT_EQ( first(c.y, bounds.y1, bounds.y2), NatronTestPlugin::counter("TransformEdges.render.y1") );
                EXPECT_EQ( last(c.y, bounds.y1, bounds.y2), NatronTestPlugin::counter("TransformEdges.render.y2") );
                EXPECT_EQ( 500, NatronTestPlugin::counter("TransformEdges.render.pixel") ) << "the source pixel isn't the Generator's 0.5";
            }
            if (copy) {
                EXPECT_EQ( 0, edgePixelsThatArentTheSource(copy, bounds) ) << "edge pixels of the filter that aren't its source";
            }
        }
    }
}

// The edge strip at a render scale and a pixel aspect ratio other than 1. The clamp strip is 2 source pixels thick
// (clampRoIToSourceEdges()): 2·PAR/rs.x by 2/rs.y in canonical coordinates. A Generator with pixel aspect ratio par,
// then A, a folded TransformEdges node with Extend Edges translated far along x and y, then the receiver, with Black
// Outside, rendered at the scale 1/2^mipmapLevel (a proxy render at scale 1/2 for level 1, an anamorphic source for
// par 2), with and without a request pass: the receiver's Source image is the source's corner, 2 pixels by 2 at that
// scale. Without the factor PAR or 1/rs, the strip is 1 pixel thick along that axis.
// https://github.com/NatronGitHub/Natron/issues/2584.
TEST(OfxTransformEdges, EdgeStripAtRenderScaleAndPixelAspectRatio)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges }) ) {
        return;
    }
    const double kFar = 100000.;
    struct Case
    {
        const char* name;
        unsigned int mipmapLevel;
        double par;
        double t; // A's translation, along x and y
    };
    const Case cases[] = {
        { "render scale 1/2", 1, 1., kFar },
        { "pixel aspect ratio 2", 0, 2., kFar },
        { "render scale 1/2, pixel aspect ratio 2", 1, 2., kFar },
        { "render scale 1/2, pixel aspect ratio 2, other corner", 1, 2., -kFar },
    };
    for (const bool requestPass : { true, false }) {
        SCOPED_TRACE(requestPass ? "with a request pass" : "without a request pass");
        for (const Case& c : cases) {
            SCOPED_TRACE(c.name);
            NatronTest::NodeScope nodes;
            NodePtr generator = nodes.create(kNatronTestPluginGenerator);
            NodePtr a = nodes.create(kNatronTestPluginTransformEdges);
            NodePtr receiver = nodes.create(kNatronTestPluginTransformEdges);
            ASSERT_TRUE(generator && a && receiver);
            KnobDoublePtr par = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("par") );
            KnobIntPtr edges = std::dynamic_pointer_cast<KnobInt>( a->getKnobByName("edges") );
            KnobDoublePtr tx = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("tx") );
            KnobDoublePtr ty = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("ty") );
            KnobIntPtr receiverEdges = std::dynamic_pointer_cast<KnobInt>( receiver->getKnobByName("edges") );
            KnobDoublePtr receiverTx = std::dynamic_pointer_cast<KnobDouble>( receiver->getKnobByName("tx") );
            ASSERT_TRUE(par && edges && tx && ty && receiverEdges && receiverTx) << "no par, edges, tx or ty parameter";
            par->setValue(c.par);
            edges->setValue(kExtend);
            tx->setValue(c.t);
            ty->setValue(c.t);
            receiverEdges->setValue(kBlackOutside);
            receiverTx->setValue(0.);
            const ProjectPtr project = generator->getApp()->getProject();
            ASSERT_TRUE( project->connectNodes(0, generator, a) );
            ASSERT_TRUE( project->connectNodes(0, a, receiver) );

            EffectInstancePtr source = generator->getEffectInstance();
            ASSERT_EQ( c.par, source->getAspectRatio(-1) ) << "the Generator's pixel aspect ratio";
            const RenderScale scale = RenderScale::fromMipmapLevel(c.mipmapLevel);
            RectD rod;
            ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., scale, ViewIdx(0), &rod, 0) );
            const RectI bounds = rod.toPixelEnclosing(c.mipmapLevel, c.par);
            ASSERT_GT(bounds.width(), 4);
            ASSERT_GT(bounds.height(), 4);

            appPTR->clearAllCaches();
            NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
            NatronTestPlugin::setCounter("TransformEdges.render.pixel", -1);
            for (const char* side : { "x1", "y1", "x2", "y2" }) {
                NatronTestPlugin::setCounter(std::string("TransformEdges.render.") + side, -1000000);
            }
            ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1., true, AbortableRenderInfoPtr(), nullptr, 0,
                                                             requestPass, false, c.mipmapLevel) ) )
                    << "the render failed";
            EXPECT_EQ( 0, NatronTestPlugin::counter("TransformEdges.render.noSource") );
            // the corner of the source that A's translation moves the receiver's region away from: the first 2 pixels
            // (a translation by +kFar) or the last 2 (-kFar) on each axis
            const bool low = c.t > 0.;
            EXPECT_EQ( low ? bounds.x1 : bounds.x2 - 2, NatronTestPlugin::counter("TransformEdges.render.x1") );
            EXPECT_EQ( low ? bounds.x1 + 2 : bounds.x2, NatronTestPlugin::counter("TransformEdges.render.x2") );
            EXPECT_EQ( low ? bounds.y1 : bounds.y2 - 2, NatronTestPlugin::counter("TransformEdges.render.y1") );
            EXPECT_EQ( low ? bounds.y1 + 2 : bounds.y2, NatronTestPlugin::counter("TransformEdges.render.y2") );
            EXPECT_EQ( 500, NatronTestPlugin::counter("TransformEdges.render.pixel") ) << "the source pixel isn't the Generator's 0.5";
        }
    }
}

// The edge strip of a folded source that the receiver also reads directly: the Generator is the receiver's Direct
// input (as the second input of a Merge), whose region of interest is the right half of the receiver's region, and
// through A, a folded TransformEdges node translated far along x, its Source input. Natron folds A, and the region of
// interest of the Source input, clamped to the source's left edge strip, becomes a second region of interest on the
// Generator, which transformInputRois() merges with Direct's: the Generator renders both, and the receiver's Source
// image holds the edge pixels. Without the merge, the Generator gets Direct's region only, and the receiver's Source
// image misses the strip. With and without a request pass (an analysis render, where each effect computes its inputs'
// regions of interest as it renders). https://github.com/NatronGitHub/Natron/issues/2584.
TEST(OfxTransformEdges, MergedRoIKeepsTheEdgePixels)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges }) ) {
        return;
    }
    const double kFar = 100000.;
    for (const bool requestPass : { true, false }) {
        SCOPED_TRACE(requestPass ? "with a request pass" : "without a request pass");
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr a = nodes.create(kNatronTestPluginTransformEdges);
        NodePtr receiver = nodes.create(kNatronTestPluginTransformEdges);
        ASSERT_TRUE(generator && a && receiver);
        KnobIntPtr edges = std::dynamic_pointer_cast<KnobInt>( a->getKnobByName("edges") );
        KnobDoublePtr tx = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("tx") );
        KnobIntPtr receiverEdges = std::dynamic_pointer_cast<KnobInt>( receiver->getKnobByName("edges") );
        KnobDoublePtr receiverTx = std::dynamic_pointer_cast<KnobDouble>( receiver->getKnobByName("tx") );
        KnobBoolPtr directRight = std::dynamic_pointer_cast<KnobBool>( receiver->getKnobByName("directRight") );
        ASSERT_TRUE(edges && tx && receiverEdges && receiverTx && directRight) << "no edges, tx or directRight parameter";
        edges->setValue(kExtend);
        tx->setValue(kFar);
        receiverEdges->setValue(kBlackOutside);
        receiverTx->setValue(0.);
        directRight->setValue(true);
        const ProjectPtr project = generator->getApp()->getProject();
        ASSERT_TRUE( project->connectNodes(0, generator, a) );
        ASSERT_TRUE( project->connectNodes(0, a, receiver) );
        ASSERT_TRUE( project->connectNodes(1, generator, receiver) ) << "no Direct input";

        RectD rod;
        EffectInstancePtr source = generator->getEffectInstance();
        ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, 0) );
        const RectI bounds = rod.toPixelEnclosing(0, 1.);
        ASSERT_GT(bounds.width(), 8);

        appPTR->clearAllCaches();
        NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
        NatronTestPlugin::setCounter("TransformEdges.render.tx", -2);
        NatronTestPlugin::setCounter("TransformEdges.render.pixel", -1);
        for (const char* side : { "x1", "y1", "x2", "y2", "directX1", "directX2" }) {
            NatronTestPlugin::setCounter(std::string("TransformEdges.render.") + side, -1000000);
        }
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1., true, AbortableRenderInfoPtr(), nullptr, 0, requestPass) ) )
                << "the render failed";
        EXPECT_EQ( 0, NatronTestPlugin::counter("TransformEdges.render.noSource") );
        EXPECT_EQ( (int)std::lround(kFar), NatronTestPlugin::counter("TransformEdges.render.tx") ) << "A isn't folded";
        // the receiver's Source image starts at the source's left edge (the strip), and Direct's image holds the right
        // half: one image of the Generator, rendered over the union of the two regions
        EXPECT_EQ( bounds.x1, NatronTestPlugin::counter("TransformEdges.render.x1") ) << "the Source image misses the edge strip";
        EXPECT_LE( bounds.x1 + 2, NatronTestPlugin::counter("TransformEdges.render.x2") );
        EXPECT_GE( (bounds.x1 + bounds.x2) / 2, NatronTestPlugin::counter("TransformEdges.render.directX1") );
        EXPECT_EQ( bounds.x2, NatronTestPlugin::counter("TransformEdges.render.directX2") );
        EXPECT_EQ( 500, NatronTestPlugin::counter("TransformEdges.render.pixel") ) << "the source pixel isn't the Generator's 0.5";
    }
}

// Two clips of the receiver read the Generator directly, with nothing folded: Source asks for the left half of the
// render window ("sourceLeft") and Direct for the right half ("directRight"). The Generator is rendered once, over the
// union of the two regions, and each clip's image holds its own half. Without the merge in getRegionsOfInterest(), the
// region of one of the two clips is dropped, and that clip's image misses its half. With and without a request pass.
// Regression test of https://github.com/NatronGitHub/Natron/issues/2584.
TEST(OfxTransformEdges, TwoClipsOnOneInputGetBothRegions)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges }) ) {
        return;
    }
    for (const bool requestPass : { true, false }) {
        SCOPED_TRACE(requestPass ? "with a request pass" : "without a request pass");
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr receiver = nodes.create(kNatronTestPluginTransformEdges);
        ASSERT_TRUE(generator && receiver);
        KnobBoolPtr fold = std::dynamic_pointer_cast<KnobBool>( receiver->getKnobByName("fold") );
        KnobBoolPtr directRight = std::dynamic_pointer_cast<KnobBool>( receiver->getKnobByName("directRight") );
        KnobBoolPtr sourceLeft = std::dynamic_pointer_cast<KnobBool>( receiver->getKnobByName("sourceLeft") );
        ASSERT_TRUE(fold && directRight && sourceLeft) << "no fold, directRight or sourceLeft parameter";
        fold->setValue(false);
        directRight->setValue(true);
        sourceLeft->setValue(true);
        const ProjectPtr project = generator->getApp()->getProject();
        ASSERT_TRUE( project->connectNodes(0, generator, receiver) );
        ASSERT_TRUE( project->connectNodes(1, generator, receiver) ) << "no Direct input";

        RectD rod;
        EffectInstancePtr source = generator->getEffectInstance();
        ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, 0) );
        const RectI bounds = rod.toPixelEnclosing(0, 1.);
        ASSERT_GT(bounds.width(), 8);
        const int mid = (bounds.x1 + bounds.x2) / 2;

        appPTR->clearAllCaches();
        NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
        for (const char* side : { "x1", "x2", "directX1", "directX2" }) {
            NatronTestPlugin::setCounter(std::string("TransformEdges.render.") + side, -1000000);
        }
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1., true, AbortableRenderInfoPtr(), nullptr, 0, requestPass) ) )
                << "the render failed";
        EXPECT_EQ( 0, NatronTestPlugin::counter("TransformEdges.render.noSource") );
        // each image covers at least its clip's half (the Generator's image may cover the union)
        EXPECT_GE( bounds.x1, NatronTestPlugin::counter("TransformEdges.render.x1") ) << "the Source image misses the left half";
        EXPECT_LE( mid, NatronTestPlugin::counter("TransformEdges.render.x2") ) << "the Source image misses the left half";
        EXPECT_GE( mid, NatronTestPlugin::counter("TransformEdges.render.directX1") ) << "the Direct image misses the right half";
        EXPECT_EQ( bounds.x2, NatronTestPlugin::counter("TransformEdges.render.directX2") ) << "the Direct image misses the right half";
    }
}

// A, a TransformEdgesTiles node translated by a quarter of the width, folded into the receiver's Source, is also read
// directly by the receiver's Direct input, which can't transform (as a mask). The receiver, a TransformEdgesTiles node
// too (both support tiles, so that a render covers only its window), renders a window of a quarter of the width, which
// Source asks for, and Direct the right half of it ("directRight"); only the receiver sets the TransformEdges counters
// (A's "counters" is off). A keeps its own region of interest for Direct, so it is rendered over the window only.
// Without it, A has no region of interest: it isn't requested or pre-rendered, and the Direct fetch renders it on
// demand over its whole region of definition. With a request pass, A's own input was then requested only for the folded
// region, so Direct's pixels outside it are black; without one, they are right. The fold of A into Source is kept
// either way. With and without a request pass. Regression test of https://github.com/NatronGitHub/Natron/issues/2584.
TEST(OfxTransformEdges, FoldedNodeReadDirectlyKeepsItsRoI)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdgesTiles }) ) {
        return;
    }
    for (const bool requestPass : { true, false }) {
        SCOPED_TRACE(requestPass ? "with a request pass" : "without a request pass");
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr a = nodes.create(kNatronTestPluginTransformEdgesTiles);
        NodePtr receiver = nodes.create(kNatronTestPluginTransformEdgesTiles);
        ASSERT_TRUE(generator && a && receiver);
        KnobIntPtr edges = std::dynamic_pointer_cast<KnobInt>( a->getKnobByName("edges") );
        KnobDoublePtr tx = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("tx") );
        KnobIntPtr receiverEdges = std::dynamic_pointer_cast<KnobInt>( receiver->getKnobByName("edges") );
        KnobDoublePtr receiverTx = std::dynamic_pointer_cast<KnobDouble>( receiver->getKnobByName("tx") );
        KnobBoolPtr directRight = std::dynamic_pointer_cast<KnobBool>( receiver->getKnobByName("directRight") );
        ASSERT_TRUE(edges && tx && receiverEdges && receiverTx && directRight) << "no edges, tx or directRight parameter";

        RectD rod;
        EffectInstancePtr source = generator->getEffectInstance();
        ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, 0) );
        const RectI bounds = rod.toPixelEnclosing(0, 1.);
        ASSERT_GT(bounds.width(), 16);
        const int quarter = bounds.width() / 4;
        edges->setValue(0);
        tx->setValue(quarter);
        receiverEdges->setValue(kBlackOutside);
        receiverTx->setValue(0.);
        directRight->setValue(true);
        KnobBoolPtr counters = std::dynamic_pointer_cast<KnobBool>( a->getKnobByName("counters") );
        ASSERT_TRUE(counters) << "no counters parameter";
        counters->setValue(false);
        const ProjectPtr project = generator->getApp()->getProject();
        ASSERT_TRUE( project->connectNodes(0, generator, a) );
        ASSERT_TRUE( project->connectNodes(0, a, receiver) );
        ASSERT_TRUE( project->connectNodes(1, a, receiver) ) << "no Direct input";

        // a window of a quarter of the width, inside the regions of definition of the Generator and of A
        RectI window = bounds;
        window.x1 = bounds.x1 + quarter;
        window.x2 = bounds.x1 + 2 * quarter;
        appPTR->clearAllCaches();
        NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
        NatronTestPlugin::setCounter("TransformEdges.render.tx", -2);
        NatronTestPlugin::setCounter("TransformEdges.render.directX2", -1000000);
        NatronTestPlugin::setCounter("TransformEdges.render.pixel", -2);
        NatronTestPlugin::setCounter("TransformEdges.render.directPixel", -2);
        NatronTestPlugin::setCounter("TransformEdgesTiles.render.pixels", 0);
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1., true, AbortableRenderInfoPtr(), &window, 0,
                                                         requestPass) ) ) << "the render failed";
        EXPECT_EQ( 0, NatronTestPlugin::counter("TransformEdges.render.noSource") );
        EXPECT_EQ( quarter, NatronTestPlugin::counter("TransformEdges.render.tx") ) << "A isn't folded";
        // the pixels that the receiver gets: the Generator's 0.5, from Source (folded) and from Direct (through A)
        EXPECT_EQ( 500, NatronTestPlugin::counter("TransformEdges.render.pixel") )
                << "the Source pixel isn't the Generator's";
        EXPECT_EQ( 500, NatronTestPlugin::counter("TransformEdges.render.directPixel") )
                << "the Direct pixel isn't A's";
        EXPECT_LE( window.x2, NatronTestPlugin::counter("TransformEdges.render.directX2") ) << "no Direct image";
        // the receiver and A (for Direct: its right half, in the union with Source's region) are each rendered over
        // the window, not A over its whole region of definition
        const int pixels = NatronTestPlugin::counter("TransformEdgesTiles.render.pixels");
        EXPECT_LT(window.width() * window.height(), pixels) << "A isn't rendered for Direct";
        EXPECT_GE(2 * window.width() * window.height(), pixels)
                << "A is rendered over more than its region of interest";
    }
}

// A receiver that doesn't support render scale (TransformEdgesFullSize: its actions fail at a scale other than 1),
// rendered at mipmap level 1: Natron renders it at scale 1 and downscales. A (tx = half the width, its edge value 0)
// is folded into it, and the folded matrix is the one of the scale the receiver renders at, as in the request pass:
// a translation by half the width in pixels at scale 1. Without the fold at the receiver's render scale, a render
// without a request pass asks for the transforms at the requested scale, which the receiver's transform action
// refuses, so nothing is folded. With and without a request pass. Regression test of
// https://github.com/NatronGitHub/Natron/issues/2584.
TEST(OfxTransformEdges, FoldedMatrixAtTheReceiversScale)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginTransformEdges,
                                                kNatronTestPluginTransformEdgesFullSize }) ) {
        return;
    }
    for (const bool requestPass : { true, false }) {
        SCOPED_TRACE(requestPass ? "with a request pass" : "without a request pass");
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr a = nodes.create(kNatronTestPluginTransformEdges);
        NodePtr receiver = nodes.create(kNatronTestPluginTransformEdgesFullSize);
        ASSERT_TRUE(generator && a && receiver);
        KnobIntPtr edges = std::dynamic_pointer_cast<KnobInt>( a->getKnobByName("edges") );
        KnobDoublePtr tx = std::dynamic_pointer_cast<KnobDouble>( a->getKnobByName("tx") );
        KnobIntPtr receiverEdges = std::dynamic_pointer_cast<KnobInt>( receiver->getKnobByName("edges") );
        KnobDoublePtr receiverTx = std::dynamic_pointer_cast<KnobDouble>( receiver->getKnobByName("tx") );
        ASSERT_TRUE(edges && tx && receiverEdges && receiverTx) << "no edges or tx parameter";
        const ProjectPtr project = generator->getApp()->getProject();
        ASSERT_TRUE( project->connectNodes(0, generator, a) );
        ASSERT_TRUE( project->connectNodes(0, a, receiver) );

        RectD rod;
        EffectInstancePtr source = generator->getEffectInstance();
        ASSERT_NE( eStatusFailed, source->getRegionOfDefinition_public(generator->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, 0) );
        const RectI bounds = rod.toPixelEnclosing(0, 1.);
        ASSERT_GT(bounds.width(), 8);
        const int half = bounds.width() / 2;
        edges->setValue(0);
        tx->setValue(half);
        receiverEdges->setValue(kBlackOutside);
        receiverTx->setValue(0.);

        appPTR->clearAllCaches();
        NatronTestPlugin::setCounter("TransformEdges.render.noSource", 0);
        NatronTestPlugin::setCounter("TransformEdges.render.tx", -2);
        NatronTestPlugin::setCounter("TransformEdges.render.x2", -1000000);
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(receiver, 1., true, AbortableRenderInfoPtr(), nullptr, 0, requestPass, false, 1) ) )
                << "the render failed";
        EXPECT_EQ( 0, NatronTestPlugin::counter("TransformEdges.render.noSource") );
        EXPECT_EQ( half, NatronTestPlugin::counter("TransformEdges.render.tx") ) << "A isn't folded, or its matrix isn't at scale 1";
        // the inverse of the translation maps the render window to the source's left half, at scale 1
        EXPECT_GE( bounds.x1 + half + 2, NatronTestPlugin::counter("TransformEdges.render.x2") );
    }
}
