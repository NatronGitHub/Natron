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

// RenderTimeHold, the internal node that holds the background of a RotoPaint node at the time of its render while
// the shapes are rendered at the times of its Global motion blur (#2400): it is the identity of its input at the time
// of its render args (ParallelRenderArgs::time), whatever time it is asked for, and so are its region of definition and
// the frames it needs, never taken from the actions cache (keyed by hash and time asked, not by the time held). A
// ParallelRenderArgsPusher pushes render args at another time, with another hash, and pops them.
// net.natron.test.ParamRoD, whose size is animated, plays the background.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/Hash64.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
int
sizeAt(double frame)
{
    return 10 + 2 * ( (int)frame + 5 );
}

// the width of the image that effect renders at time, or -1 if the render failed
int
renderedWidth(const EffectInstancePtr& effect,
              double time)
{
    RectD rod;
    bool isProjectFormat = false;
    const U64 hash = effect->getRenderHash();
    if ( (effect->getRegionOfDefinition_public(hash, time, RenderScale::identity, ViewIdx(0), &rod, &isProjectFormat) == eStatusFailed) ||
         rod.isNull() ) {
        return -1;
    }
    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    EffectInstance::RenderRoIArgs args( time, RenderScale::identity, 0, ViewIdx(0), false, rod.toPixelEnclosing( 0, effect->getAspectRatio(-1) ),
                                        rod, planes, effect->getBitDepth(-1), false, effect.get(), eStorageModeRAM, time );
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;
    if ( (effect->renderRoI(args, &outputPlanes) != EffectInstance::eRenderRoIRetCodeOk) || outputPlanes.empty() ) {
        return -1;
    }

    return outputPlanes.begin()->second->getBounds().width();
}
} // anonymous namespace

TEST(RenderTimeHold, HoldsItsInputAtTheTimeOfItsRenderArgs)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamRoD }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginParamRoD);
    NodePtr hold;
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( PLUGINID_NATRON_RENDERTIMEHOLD, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        hold = nodes.add( app->createNode(args) );
    }
    ASSERT_TRUE(generator && hold);
    ASSERT_TRUE( hold->connectInput(generator, 0) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("size") );
    ASSERT_TRUE( bool(size) );
    for (int frame = -6; frame <= 12; ++frame) {
        size->setValueAtTime(frame, sizeAt(frame), ViewSpec::all(), 0);
    }
    appPTR->clearAllCaches();
    EffectInstancePtr effect = hold->getEffectInstance();
    ASSERT_TRUE( bool(effect) );

    // outside a render: the time asked (asked at 7 first, the time that the renders below ask too: its answer is not
    // the one of a render)
    EXPECT_EQ( sizeAt(7), NatronTestPlugin::regionOfDefinition(hold, 7.).width() );
    EXPECT_EQ( sizeAt(4), NatronTestPlugin::regionOfDefinition(hold, 4.).width() );
    {
        ParallelRenderArgsPusher pusher(effect, 5., 1);
        EXPECT_FALSE( pusher.pushed() ) << "no render args to copy";
    }
    // two frames that both ask the hold at 7: each gets its own frame, not the answer of the other one or of the query
    // outside a render
    for (double frame : { 2., 3. }) {
        SCOPED_TRACE("render args at frame " + std::to_string(frame) + ", asked at 7");
        RenderingFlagSetter flagIsRendering(hold);
        const AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
        ParallelRenderArgsSetter frameRenderArgs( frame, ViewIdx(0), true, false, abortInfo, hold, 0,
                                                  hold->getApp()->getTimeLine().get(), NodePtr(), true /*isAnalysis*/, false,
                                                  RenderStatsPtr(), FrameOrderRenderPtr(), false );
        const U64 hash = effect->getRenderHash();
        EXPECT_EQ( sizeAt(frame), NatronTestPlugin::regionOfDefinition(hold, 7.).width() ) << "the RoD of the input at the frame";
        double inputTime = 0.;
        ViewIdx inputView;
        int inputNb = -1;
        EXPECT_TRUE( effect->isIdentity_public(true, hash, 7., RenderScale::identity, RectI(0, 0, 10, 10), ViewIdx(0),
                                               &inputTime, &inputView, &inputNb) );
        EXPECT_EQ(0, inputNb);
        EXPECT_EQ(frame, inputTime);
        const FramesNeededMap framesNeeded = effect->getFramesNeeded_public(hash, 7., ViewIdx(0), 0);
        ASSERT_EQ( 1u, framesNeeded.count(0) );
        const FrameRangesMap& ranges = framesNeeded.at(0);
        ASSERT_EQ( 1u, ranges.count( ViewIdx(0) ) );
        ASSERT_EQ( 1u, ranges.at( ViewIdx(0) ).size() );
        EXPECT_EQ( frame, ranges.at( ViewIdx(0) ).front().min );
        EXPECT_EQ( frame, ranges.at( ViewIdx(0) ).front().max );
        EXPECT_EQ( sizeAt(frame), renderedWidth(effect, 7.) ) << "the image of the input at the frame";

        // render args pushed at 5, then at 6 over them, each with a hash of the node, the frame and the time pushed
        const auto pushedHash = [hash, frame](double t) {
            Hash64 h;
            h.append(hash);
            h.append(frame);
            h.append(t);
            h.computeHash();

            return h.value();
        };
        const U64 hashAt5 = pushedHash(5.);
        const U64 hashAt6 = pushedHash(6.);
        {
            ParallelRenderArgsPusher pushedAt5(effect, 5., hashAt5);
            ASSERT_TRUE( pushedAt5.pushed() );
            SCOPED_TRACE("render args pushed at 5, asked at 7");
            EXPECT_EQ( hashAt5, effect->getRenderHash() );
            EXPECT_EQ( abortInfo, effect->getParallelRenderArgsTLS()->abortInfo.lock() ) << "an abort of the frame aborts it";
            EXPECT_EQ( sizeAt(5), renderedWidth(effect, 7.) ) << "the image of the input at 5";
            {
                ParallelRenderArgsPusher pushedAt6(effect, 6., hashAt6);
                ASSERT_TRUE( pushedAt6.pushed() );
                EXPECT_EQ( hashAt6, effect->getRenderHash() );
                EXPECT_EQ( sizeAt(6), renderedWidth(effect, 7.) ) << "the image of the input at 6";
            }
            EXPECT_EQ( hashAt5, effect->getRenderHash() ) << "the args pushed at 5 again";
            EXPECT_EQ( sizeAt(5), renderedWidth(effect, 7.) );
        }
        EXPECT_EQ( hash, effect->getRenderHash() ) << "the frame's args again";
        EXPECT_EQ( sizeAt(frame), renderedWidth(effect, 7.) );
    }
    // outside a render again: the time asked, not the frame of the last render
    EXPECT_EQ( sizeAt(7), NatronTestPlugin::regionOfDefinition(hold, 7.).width() );
    appPTR->clearAllCaches();
}
