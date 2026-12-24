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

// The render args of a frame (ParallelRenderArgs), which the effects of a render keep on the thread-local storage
// while it lasts (#1846): renderRoI() called without them sets up its own, and must remove them when it returns, and a
// DiskCache node asks its input for its frame range with the hash of the input in the render. A setter whose tree is set
// up when it is used (ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed, #1845) gives the same render args as one that sets
// them up at once.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/Bezier.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
bool
canRunTest()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator });
}

// The render args of a setter of a render at time on the tree of root, set up at once or when used
std::unique_ptr<ParallelRenderArgsSetter>
makeRenderArgs(const NodePtr& root,
               double time,
               ParallelRenderArgsSetter::TreeSetupEnum treeSetup)
{
    return std::make_unique<ParallelRenderArgsSetter>( time, ViewIdx(0),
                                                       true, // isRenderUserInteraction
                                                       false, // isSequential
                                                       AbortableRenderInfo::create(false, 0),
                                                       root, // tree root
                                                       0, // texture index
                                                       root->getApp()->getTimeLine().get(),
                                                       NodePtr(), // rotoPaint node
                                                       false, // isAnalysis
                                                       false, // isDraft
                                                       RenderStatsPtr(),
                                                       FrameOrderRenderPtr(),
                                                       false, // isFrameRender
                                                       treeSetup );
}

ParallelRenderArgsPtr
renderArgs(const NodePtr& node)
{
    return node->getEffectInstance()->getParallelRenderArgsTLS();
}

// renderRoI() on the effect of node, without any render args on this thread (no ParallelRenderArgsSetter, no request
// pass), as a plug-in or a script asking for an image outside a render would. Returns true if it rendered.
bool
renderWithoutRenderArgs(const NodePtr& node)
{
    const EffectInstancePtr effect = node->getEffectInstance();
    const double time = 1.;
    const ViewIdx view(0);
    const unsigned int mipmapLevel = 0;
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    RectD rod;
    if ( (effect->getRegionOfDefinition_public(effect->getHash(), time, scale, view, &rod, nullptr) == eStatusFailed) || rod.isNull() ) {
        return false;
    }
    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    const EffectInstance::RenderRoIArgs args( time, scale, mipmapLevel, view,
                                              false, // byPassCache
                                              rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) ), rod, planes,
                                              effect->getBitDepth(-1),
                                              false, // calledFromGetImage
                                              effect.get(),
                                              eStorageModeRAM, // returnStorage
                                              time ); // callerRenderTime
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;

    return (effect->renderRoI(args, &outputPlanes) == EffectInstance::eRenderRoIRetCodeOk) && !outputPlanes.empty();
}
} // anon namespace

// renderRoI() without render args sets up its own (it says "[BUG]"): they stayed on the thread after it returned, so
// that the later renders and actions of the effect on that thread took them for the args of their render, with the
// hash the node had then.
TEST(RenderSetup, RenderRoIWithoutRenderArgsRemovesItsOwn)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    NatronTest::NodeScope scope;
    const NodePtr generator = scope.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    const EffectInstancePtr effect = generator->getEffectInstance();
    ASSERT_FALSE( bool( effect->getParallelRenderArgsTLS() ) );

    EXPECT_TRUE( renderWithoutRenderArgs(generator) );
    EXPECT_FALSE( bool( effect->getParallelRenderArgsTLS() ) ) << "the render args of renderRoI() stayed on the thread";

    // a change of the node outside a render: its render hash is its new hash
    generator->incrementKnobsAge();
    EXPECT_EQ( effect->getHash(), effect->getRenderHash() );
}

// In "Input frame range" mode, DiskCacheNode::getFrameRange() asks its input for its frame range with the hash of the
// input in the render, under which the input caches it: it used the live hash, which changes as soon as a parameter
// changes, so that the frame range was computed again during the render, and cached under a hash that the input
// doesn't use in it.
TEST(RenderSetup, DiskCacheInputFrameRangeUsesTheRenderHash)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    NatronTest::NodeScope scope;
    const NodePtr generator = scope.create(kNatronTestPluginGenerator);
    const NodePtr diskCache = scope.create(PLUGINID_NATRON_DISKCACHE);
    ASSERT_TRUE(generator && diskCache);
    ASSERT_TRUE( Project::connectNodes(0, generator, diskCache) );
    KnobChoicePtr frameRange = std::dynamic_pointer_cast<KnobChoice>( diskCache->getKnobByName("frameRange") );
    ASSERT_TRUE( bool(frameRange) );
    ASSERT_EQ( 0, frameRange->getValue() ) << "not \"Input frame range\"";

    // the render args of a render of the DiskCache node, as renderFrame() sets them up
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter renderArgs( 1., ViewIdx(0),
                                         true, // isRenderUserInteraction
                                         false, // isSequential
                                         abortInfo,
                                         diskCache, // tree root
                                         0, // texture index
                                         diskCache->getApp()->getTimeLine().get(),
                                         NodePtr(), // rotoPaint node
                                         false, // isAnalysis
                                         false, // isDraft
                                         RenderStatsPtr() );
    const EffectInstancePtr input = generator->getEffectInstance();
    double first = 0., last = 0.;
    // cached under the render hash of the input
    input->getFrameRange_public(input->getRenderHash(), &first, &last);

    // a parameter of the input changes during the render
    generator->incrementKnobsAge();
    ASSERT_NE( input->getHash(), input->getRenderHash() );

    const int timeDomainsBefore = NatronTestPlugin::counter("Generator.getTimeDomain");
    const EffectInstancePtr diskCacheEffect = diskCache->getEffectInstance();
    diskCacheEffect->getFrameRange_public(diskCacheEffect->getRenderHash(), &first, &last, true /*bypasscache*/);
    EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.getTimeDomain") - timeDomainsBefore )
        << "the frame range of the input was computed again, for its hash outside the render";
}

// A setter whose tree is set up when used gives render args to its root only, and to the rest of the tree, the same
// as a setter that sets them up at once, when the thread first uses the thread-local storage of another effect.
TEST(RenderSetup, TreeSetUpWhenUsedGivesTheSameRenderArgs)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    NatronTest::NodeScope scope;
    const NodePtr generator = scope.create(kNatronTestPluginGenerator);
    const NodePtr dot1 = scope.create(PLUGINID_NATRON_DOT);
    const NodePtr dot2 = scope.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(generator && dot1 && dot2);
    ASSERT_TRUE( Project::connectNodes(0, generator, dot1) );
    ASSERT_TRUE( Project::connectNodes(0, dot1, dot2) );
    const std::vector<NodePtr> tree = { dot2, dot1, generator };

    std::vector<ParallelRenderArgsPtr> atOnce;
    {
        const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
        std::unique_ptr<ParallelRenderArgsSetter> setter = makeRenderArgs(dot2, 3., ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupNow);
        EXPECT_EQ( 3ULL, ParallelRenderArgsSetter::getNodesSetUpCount() - before );
        for (const NodePtr& node : tree) {
            atOnce.push_back( renderArgs(node) );
            ASSERT_TRUE( bool( atOnce.back() ) );
        }
    }
    {
        const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
        std::unique_ptr<ParallelRenderArgsSetter> setter = makeRenderArgs(dot2, 3., ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed);
        EXPECT_EQ( 1ULL, ParallelRenderArgsSetter::getNodesSetUpCount() - before ) << "only the root";
        const ParallelRenderArgsPtr rootArgs = renderArgs(dot2);
        ASSERT_TRUE( bool(rootArgs) );
        EXPECT_EQ( 1ULL, ParallelRenderArgsSetter::getNodesSetUpCount() - before ) << "the root's own render args";
        // the OpenGL lease of the frame, known with the tree: the root gets it when the tree is set up, before
        // anything reads it (getThreadLocalOpenGLFrameLease(), a render)
        EXPECT_FALSE(rootArgs->openGLLease);
        // the first use of another effect sets up the tree
        ASSERT_TRUE( bool( renderArgs(dot1) ) );
        EXPECT_EQ( 3ULL, ParallelRenderArgsSetter::getNodesSetUpCount() - before );
        EXPECT_EQ( rootArgs, renderArgs(dot2) ) << "the root's render args were completed, not replaced";
        for (std::size_t i = 0; i < tree.size(); ++i) {
            const ParallelRenderArgsPtr args = renderArgs(tree[i]);
            ASSERT_TRUE( bool(args) ) << tree[i]->getScriptName_mt_safe();
            EXPECT_EQ(atOnce[i]->time, args->time);
            EXPECT_EQ(atOnce[i]->view, args->view);
            EXPECT_EQ(atOnce[i]->nodeHash, args->nodeHash);
            EXPECT_EQ(atOnce[i]->visitsCount, args->visitsCount);
            EXPECT_EQ(atOnce[i]->treeRoot, args->treeRoot);
            EXPECT_EQ( bool(atOnce[i]->isRenderResponseToUserInteraction), bool(args->isRenderResponseToUserInteraction) );
            EXPECT_EQ( bool(atOnce[i]->isSequentialRender), bool(args->isSequentialRender) );
            EXPECT_EQ(atOnce[i]->currentThreadSafety, args->currentThreadSafety);
            EXPECT_EQ( bool(atOnce[i]->tilesSupported), bool(args->tilesSupported) );
            // the frame's OpenGL slot (each setter has its own), and the OpenGL state upstream
            EXPECT_EQ( bool(atOnce[i]->openGLLease), bool(args->openGLLease) );
            EXPECT_EQ(atOnce[i]->upstreamNeedsGPU, args->upstreamNeedsGPU);
        }
    }
    for (const NodePtr& node : tree) {
        EXPECT_FALSE( bool( renderArgs(node) ) ) << "the render args of " << node->getScriptName_mt_safe() << " stayed";
    }
}

// A setter created while the tree of another one is not set up yet sets up that tree first, so that the render args
// of every node are removed in the order they were set: those of the newer setter first.
TEST(RenderSetup, SetterAfterAPendingOneStacksAboveIt)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    NatronTest::NodeScope scope;
    const NodePtr generator = scope.create(kNatronTestPluginGenerator);
    const NodePtr dot = scope.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(generator && dot);
    ASSERT_TRUE( Project::connectNodes(0, generator, dot) );
    {
        std::unique_ptr<ParallelRenderArgsSetter> pending = makeRenderArgs(dot, 3., ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed);
        {
            // the render of the generator during an action of the dot
            std::unique_ptr<ParallelRenderArgsSetter> inner = makeRenderArgs(generator, 7., ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupNow);
            ASSERT_TRUE( bool( renderArgs(generator) ) );
            EXPECT_EQ( 7., renderArgs(generator)->time );
            EXPECT_EQ( 3., renderArgs(dot)->time );
        }
        ASSERT_TRUE( bool( renderArgs(generator) ) ) << "the tree of the pending setter was not set up";
        EXPECT_EQ( 3., renderArgs(generator)->time );
        EXPECT_EQ( 3., renderArgs(dot)->time );
    }
    EXPECT_FALSE( bool( renderArgs(generator) ) );
    EXPECT_FALSE( bool( renderArgs(dot) ) );
}

// A RotoPaint root gives render args to its internal nodes with its own: a setter whose tree is set up when used
// sets up its tree at once, so that the internal nodes also get the OpenGL context of the frame (#1845, #1984).
TEST(RenderSetup, RotoPaintRootSetsUpItsTreeAtOnce)
{
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO }, "openfx-misc") ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    NatronTest::NodeScope scope;
    const NodePtr generator = scope.create(kNatronTestPluginGenerator);
    const NodePtr rotoPaint = scope.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE(generator && rotoPaint);
    ASSERT_TRUE( Project::connectNodes(0, generator, rotoPaint) );
    RotoContextPtr roto = rotoPaint->getRotoContext();
    ASSERT_TRUE( bool(roto) );
    // a shape, which gets its internal nodes (its effect and merge nodes)
    BezierPtr shape = roto->makeBezier(2., 2., "Bezier", 1., false);
    ASSERT_TRUE( bool(shape) );
    shape->addControlPoint(10., 2., 1.);
    shape->addControlPoint(10., 10., 1.);
    shape->setCurveFinished(true);
    NodesList internalNodes;
    roto->getRotoPaintTreeNodes(&internalNodes);
    ASSERT_FALSE( internalNodes.empty() ) << "no internal node to check";

    const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
    std::unique_ptr<ParallelRenderArgsSetter> setter = makeRenderArgs(rotoPaint, 3., ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed);
    EXPECT_EQ( 2ULL, ParallelRenderArgsSetter::getNodesSetUpCount() - before ) << "the RotoPaint node and the generator";
    for (const NodePtr& node : internalNodes) {
        const ParallelRenderArgsPtr args = renderArgs(node);
        ASSERT_TRUE( bool(args) ) << node->getScriptName_mt_safe();
        EXPECT_TRUE( bool(args->openGLLease) ) << node->getScriptName_mt_safe() << " has no OpenGL lease";
    }
}

// The frame/view requests of a node are a std::map ordered by time, then view (#2811): two views of one frame are
// two keys, each found by find(). The comparator used to say that each of them was less than the other.
TEST(RenderSetup, FrameViewRequestsOfTwoViewsOfOneFrame)
{
    const FrameView_compare_less less;
    const FrameViewPair left = { 10., ViewIdx(0) };
    const FrameViewPair right = { 10., ViewIdx(1) };
    const FrameViewPair later = { 11., ViewIdx(0) };

    EXPECT_TRUE( less(left, right) );
    EXPECT_FALSE( less(right, left) );
    EXPECT_FALSE( less(left, left) );
    EXPECT_TRUE( less(right, later) );
    EXPECT_FALSE( less(later, right) );

    NodeFrameViewRequestData frames;
    frames[right].finalData.finalRoi = RectD(0, 0, 2, 2);
    frames[left].finalData.finalRoi = RectD(0, 0, 1, 1);
    frames[later].finalData.finalRoi = RectD(0, 0, 3, 3);
    frames[left].finalData.finalRoi = RectD(0, 0, 4, 4); // the same key: no duplicate
    ASSERT_EQ( 3u, frames.size() );
    ASSERT_NE( frames.end(), frames.find(left) );
    ASSERT_NE( frames.end(), frames.find(right) );
    EXPECT_EQ( 4., frames.find(left)->second.finalData.finalRoi.x2 );
    EXPECT_EQ( 2., frames.find(right)->second.finalData.finalRoi.x2 );
    EXPECT_EQ( ViewIdx(1), frames.find(right)->first.view );
}
