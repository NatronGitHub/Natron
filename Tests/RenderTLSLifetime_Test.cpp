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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <future>
#include <list>
#include <map>
#include <memory>

#include <gtest/gtest.h>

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

