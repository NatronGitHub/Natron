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

// The thread-local storage of a render thread must not keep the effects of the render alive after the render
// (#1861). The render args of an effect (EffectInstance::RenderArgs) hold its input effects: the regions of interest
// of its inputs, its identity input and the transform concatenations. They stayed in the thread-local storage of the
// thread after the render, until that thread cleaned it up: the effect of an input node deleted meanwhile lived on
// (with its OFX instance), and was then destroyed by that thread, maybe a render thread (kOfxActionDestroyInstance off
// the main thread). The effect of a deleted node must be destroyed when the node is.
// The render computes the regions of interest of the inputs (and keeps them in the render args) for a frame and view
// that the request pass of the render did not cover, e.g. an image fetched at a time that the plug-in did not declare
// in getFramesNeeded: the tests render without a request pass (renderWithoutRequestPass()).
// A node may still be deleted while a tile of a downstream render holds its effect: that tile then drops the last
// reference to the effect on the render thread, when it ends. The effect must still be destroyed on the main thread
// (#2240): "The only actions that can be called on a render thread are..." the render, sequence render, identity,
// frames needed, RoD and RoI actions (ofxThreadSafety.rst, OFX 1.5.1 and openfx main), not kOfxActionDestroyInstance,
// and an effect is a QObject of the main thread.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <future>
#include <list>
#include <map>
#include <memory>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QThread>

#include "Engine/AppManager.h"
#include "Engine/TLSHolder.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
// Render the output of node at time, view 0 and scale 1, as NatronTestPlugin::renderFrame() does, but without the request
// pass: the render computes the regions of interest of the inputs itself, and keeps them in the render args. True if the
// render succeeded.
bool
renderWithoutRequestPass(const NodePtr& node,
                         double time)
{
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(0);
    const unsigned int mipmapLevel = 0;
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    RectD rod;
    bool isProjectFormat;
    StatusEnum stat = effect->getRegionOfDefinition_public(node->getHashValue(), time, scale, view, &rod, &isProjectFormat);

    if ( (stat == eStatusFailed) || rod.isNull() ) {
        return false;
    }
    RenderingFlagSetter flagIsRendering(node);
    ParallelRenderArgsSetter frameRenderArgs( time, view,
                                              true, // isRenderUserInteraction
                                              false, // isSequential
                                              AbortableRenderInfo::create(false, 0),
                                              node, // tree root
                                              0, // texture index
                                              node->getApp()->getTimeLine().get(),
                                              NodePtr(), // rotoPaint node
                                              false, // isAnalysis
                                              false, // isDraft
                                              RenderStatsPtr() );
    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs( time, scale, mipmapLevel, view,
                                                                                                  true, // byPassCache: always rendered, never from the cache
                                                                                                  rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) ),
                                                                                                  rod, planes,
                                                                                                  effect->getBitDepth(-1),
                                                                                                  false, // calledFromGetImage
                                                                                                  effect.get(),
                                                                                                  eStorageModeRAM, // returnStorage
                                                                                                  time ) ); // callerRenderTime
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;

    return (effect->renderRoI(*renderArgs, &outputPlanes) == EffectInstance::eRenderRoIRetCodeOk) && !outputPlanes.empty();
}

// Generator -> ClipGetImage (which fetches its input image in its render action); source and node are null if the
// test plug-ins are not available (the test then fails or is skipped)
void
createSourceAndFilter(NodePtr* source,
                      NodePtr* node)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginClipGetImage, kNatronTestPluginGenerator }) ) {
        return;
    }
    *source = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    *node = NatronTestPlugin::createNode(kNatronTestPluginClipGetImage);
    ASSERT_TRUE( *source && *node );
    ASSERT_TRUE( (*node)->getApp()->getProject()->connectNodes(0, *source, *node) );
}

// The latches of holdTileEnd(): the render of the ClipGetImage tile tells that its render action has returned, and
// waits until the test lets the tile end. The render action itself must have returned: while it runs, it holds the
// clip preferences of the node for reading, which the deletion of its input refreshes.
struct RenderLatches
{
    std::promise<void> held;
    std::promise<void> resume;
    std::shared_future<void> resumed = resume.get_future().share();
};
RenderLatches* gRenderLatches = nullptr;

void
holdTileEnd()
{
    gRenderLatches->held.set_value();
    gRenderLatches->resumed.wait();
}

// the hook of the ClipGetImage render, at the end of its render action, on the render thread
// (NatronTestPlugin::setClipGetImageRenderHook()): the end of its tile calls holdTileEnd()
void
armTileEndHook()
{
    EffectInstance::setTileEndHookOfThisThreadForTesting(holdTileEnd);
}
} // anonymous namespace

// Rendered on this (the main) thread, which does not clean up its thread-local storage after the render: deleting the
// input node destroys its effect.
TEST(RenderTLSLifetime, DeletedInputEffectIsDestroyed)
{
    NodePtr source, node;
    ASSERT_NO_FATAL_FAILURE( createSourceAndFilter(&source, &node) );
    if (!source || !node) {
        return;
    }
    ASSERT_TRUE( renderWithoutRequestPass(node, 1.) );

    std::weak_ptr<EffectInstance> sourceEffect = source->getEffectInstance();
    source->destroyNode(true, false);
    EXPECT_TRUE( sourceEffect.expired() ) << "the thread-local storage of the render keeps the effect of the deleted input node alive";

    node->destroyNode(true, false);
}

// Rendered on another thread, which deletes its thread-local storage only after the node is deleted, as a render
// thread does at the end of its frame: the effect is destroyed when the node is deleted, on the main thread, not by
// the render thread.
TEST(RenderTLSLifetime, DeletedInputEffectIsNotDestroyedByTheRenderThread)
{
    NodePtr source, node;
    ASSERT_NO_FATAL_FAILURE( createSourceAndFilter(&source, &node) );
    if (!source || !node) {
        return;
    }

    std::promise<bool> rendered;
    std::future<bool> isRendered = rendered.get_future();
    std::promise<void> deleted; // the node was deleted: the render thread may clean up its storage and return
    std::shared_future<void> isDeleted = deleted.get_future().share();
    std::unique_ptr<QThread> renderThread( QThread::create([&rendered, isDeleted, node]() {
        rendered.set_value( renderWithoutRequestPass(node, 1.) );
        isDeleted.wait();
        appPTR->getAppTLS()->cleanupTLSForThread();
    }) );
    renderThread->start();

    const bool ok = isRendered.get();
    std::weak_ptr<EffectInstance> sourceEffect = source->getEffectInstance();
    source->destroyNode(true, false);
    const bool expired = sourceEffect.expired();
    deleted.set_value();
    renderThread->wait();

    EXPECT_TRUE(ok) << "the render failed";
    EXPECT_TRUE(expired) << "the thread-local storage of the render thread keeps the effect of the deleted input node alive";

    node->destroyNode(true, false);
}


// The input node is deleted while a tile of its output, whose render action has returned, still holds its effect (in
// the regions of interest of the tile): the effect is destroyed on the main thread, not by the render thread when the
// tile ends (#2240). For an
// OFX input (kOfxActionDestroyInstance) and for a built-in one (a Dot, whose effect is a QObject too).
TEST(RenderTLSLifetime, InputDeletedDuringTheRenderIsDestroyedOnTheMainThread)
{
    struct Case
    {
        const char* name;
        bool dot; // a Dot between the generator and ClipGetImage, which is the input deleted
    };
    const Case cases[] = {
        { "OFX input", false },
        { "built-in input", true },
    };

    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NodePtr generator, node;
        ASSERT_NO_FATAL_FAILURE( createSourceAndFilter(&generator, &node) );
        if (!generator || !node) {
            return;
        }
        NodePtr deleted = generator;
        if (c.dot) {
            deleted = NatronTestPlugin::createNode(PLUGINID_NATRON_DOT);
            ASSERT_TRUE( bool(deleted) );
            ASSERT_TRUE( Project::disconnectNodes(generator, node) );
            ASSERT_TRUE( Project::connectNodes(0, generator, deleted) );
            ASSERT_TRUE( Project::connectNodes(0, deleted, node) );
        }

        // the thread on which the effect of the deleted node is destroyed, nullptr until it is
        std::atomic<QThread*> destroyedOn{nullptr};
        std::unique_ptr<NatronTest::ConnectionGuard> destroyedConnection;
        {
            EffectInstancePtr effect = deleted->getEffectInstance();
            ASSERT_TRUE( bool(effect) );
            destroyedConnection.reset( new NatronTest::ConnectionGuard( QObject::connect( effect.get(), &QObject::destroyed, [&destroyedOn]() {
                destroyedOn = QThread::currentThread();
            } ) ) );
        }

        RenderLatches latches;
        std::future<void> held = latches.held.get_future();
        gRenderLatches = &latches;
        ASSERT_TRUE( NatronTestPlugin::setClipGetImageRenderHook(armTileEndHook) );
        std::unique_ptr<QThread> renderThread( QThread::create([node]() {
            // (its input is deleted during the render, which may fail)
            renderWithoutRequestPass(node, 1.);
            appPTR->getAppTLS()->cleanupTLSForThread();
        }) );
        renderThread->start();
        // the render goes on and its thread is joined, also if an ASSERT returns early
        struct Resume
        {
            RenderLatches& latches;
            QThread& thread;
            bool resumed;

            void operator()()
            {
                if (!resumed) {
                    resumed = true;
                    latches.resume.set_value();
                }
                thread.wait();
            }

            ~Resume()
            {
                (*this)();
                NatronTestPlugin::setClipGetImageRenderHook(nullptr);
                EffectInstance::setTileEndHookOfThisThreadForTesting(nullptr);
                gRenderLatches = nullptr;
            }
        } resume{latches, *renderThread, false};

        // (bounded, so that a render that never gets there fails the test instead of hanging it)
        ASSERT_EQ( std::future_status::ready, held.wait_for( std::chrono::seconds(60) ) ) << "the tile render did not end";
        deleted->destroyNode(true, false);
        EXPECT_EQ( nullptr, destroyedOn.load() ) << "the tile does not hold the effect: the test checks nothing";
        resume();
        EXPECT_EQ( nullptr, destroyedOn.load() ) << "the render thread destroyed the effect";

        // the main thread destroys it when its event loop runs
        QCoreApplication::sendPostedEvents();
        EXPECT_EQ( qApp->thread(), destroyedOn.load() ) << "the effect was not destroyed on the main thread";

        if (c.dot) {
            generator->destroyNode(true, false);
        }
        node->destroyNode(true, false);
    }
}
