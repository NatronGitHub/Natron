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

// A plug-in keeps the images it fetched across clipGetImage, which may wait for other threads. Natron locked a cached
// image for as long as an OfxImage held it, for reading (and for writing for an output image), so that no other thread
// grew it in place meanwhile. The other threads that rendered other pixels of the same image needed the lock for
// writing (to mark the pixels for rendering, to write them, to mark them as rendered), and waited for it: when the
// plug-in then waited for them, the renders deadlocked, as NatronRenderer did with many Write nodes rendered at once
// (#2556), the threads waiting in markImageAsBeingRendered(). An OfxImage now holds a pin of the image buffer
// (Image::BufferPin), which no render waits for. The test plug-ins are Tests/OfxTestPlugin/NatronTestPluginHeldFetch.cpp
// and NatronTestPluginGatedRender.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/RectI.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginHeldFetch "net.natron.test.HeldFetch"
#define kNatronTestPluginGatedRender "net.natron.test.GatedRender"

NATRON_NAMESPACE_USING

namespace {
// Wait (timeout at most) until the condition is true
template <typename Condition>
bool
waitUntil(Condition condition,
          std::chrono::milliseconds timeout)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;

    while ( !condition() && (std::chrono::steady_clock::now() < deadline) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }

    return condition();
}

// A pixel of image (RGBA float), from the cache or a render
float
redAt(const ImagePtr& image,
      int x,
      int y)
{
    Image::ReadAccess access = image->getReadRights();
    const float* pix = reinterpret_cast<const float*>( access.pixelAt(x, y) );

    return pix ? pix[0] : -1.f;
}
} // anonymous namespace

// the tests check that no OfxImage of their renders is left (NoImageLeftTest): one left would pin its image forever
class OfxHeldImage
    : public NatronTestPlugin::NoImageLeftTest
{
};

// Generator -> HeldFetch: the render action of HeldFetch at frame 1 holds the regions (0, 0, 16, 16) and (48, 48, 64,
// 64) of the Generator's image, whose bounds then contain the region (16, 16, 48, 48) between them, not rendered. A
// render of that region of the Generator, on another thread, renders it in the same cached image while the action
// holds it; the action then fetches that region. The render of the region waited for the lock of the image, which
// the action held, holding the image's mark lock, which the action's fetch then waited for.
TEST_F(OfxHeldImage, OtherPixelsRenderWhileAPlugInHoldsTheImage)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginHeldFetch }) ) {
        return;
    }
    NatronTest::Watchdog watchdog("OfxHeldImage.OtherPixelsRenderWhileAPlugInHoldsTheImage");
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr held = nodes.create(kNatronTestPluginHeldFetch);
    ASSERT_TRUE( generator && held );
    ASSERT_TRUE( held->getApp()->getProject()->connectNodes(0, generator, held) );
    // the cache keeps the images (no eviction under memory pressure): the render of the region renders into the image
    // that the action holds
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    for (const char * counter : { "HeldFetch.holding", "HeldFetch.go", "HeldFetch.fetched", "HeldFetch.waitTimeout", "HeldFetch.heldChanged" }) {
        NatronTestPlugin::setCounter(counter, 0);
    }
    const int generatorRenders = NatronTestPlugin::counter("Generator.render");

    std::atomic<bool> heldRendered(false);
    std::atomic<bool> regionDone(false);
    std::atomic<bool> regionRendered(false);
    {
        NatronTest::JoiningThread heldRender([&held, &heldRendered]() {
            heldRendered = bool( NatronTestPlugin::renderFrame(held, 1., false) );
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("HeldFetch.holding") != 0; }, std::chrono::seconds(5) ) );

        // the region between the two, on another thread, while the action holds the image
        NatronTest::JoiningThread regionRender([&generator, &regionDone, &regionRendered]() {
            const RectI between(16, 16, 48, 48);
            regionRendered = bool( NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &between) );
            regionDone = true;
        });
        // it doesn't wait for the action
        EXPECT_TRUE( waitUntil([&regionDone]() { return bool(regionDone); }, std::chrono::seconds(5) ) )
                << "the render of the region waits for the action that holds the image";
        NatronTestPlugin::setCounter("HeldFetch.go", 1);
    } // joins the renders (the watchdog aborts on a deadlock)
    EXPECT_TRUE(heldRendered);
    EXPECT_TRUE(regionRendered);
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.waitTimeout") );
    EXPECT_EQ( 3, NatronTestPlugin::counter("HeldFetch.fetched") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.heldChanged") );
    EXPECT_LE( 3, NatronTestPlugin::counter("Generator.render") - generatorRenders );
}

// The same graph: while the action of HeldFetch holds the two regions of the Generator's image, whose bounds are then
// (0, 0, 64, 64), renders on another thread need the regions (64, 64, 96, 96) and then (96, 0, 128, 32), outside those
// bounds. The image can't grow in place (an OfxImage holds it, Image::BufferPin): each time, a grown copy replaces it in
// the cache, with the pixels rendered so far, and the image that the action holds keeps its buffer, its bounds and its
// pixels. The second region grows the first copy, which no OfxImage holds, in place: one cache entry for the image.
TEST_F(OfxHeldImage, ImageGrownWhileAPlugInHoldsIt)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginHeldFetch }) ) {
        return;
    }
    NatronTest::Watchdog watchdog("OfxHeldImage.ImageGrownWhileAPlugInHoldsIt");
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr held = nodes.create(kNatronTestPluginHeldFetch);
    ASSERT_TRUE( generator && held );
    ASSERT_TRUE( held->getApp()->getProject()->connectNodes(0, generator, held) );
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    for (const char * counter : { "HeldFetch.holding", "HeldFetch.go", "HeldFetch.fetched", "HeldFetch.waitTimeout", "HeldFetch.heldChanged" }) {
        NatronTestPlugin::setCounter(counter, 0);
    }

    std::atomic<bool> heldRendered(false);
    {
        NatronTest::JoiningThread heldRender([&held, &heldRendered]() {
            heldRendered = bool( NatronTestPlugin::renderFrame(held, 1., false) );
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("HeldFetch.holding") != 0; }, std::chrono::seconds(5) ) );

        // the image that the action holds, from the cache (its two regions are rendered)
        const RectI first(0, 0, 16, 16);
        const ImagePtr heldImage = NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &first);
        ASSERT_TRUE(heldImage);
        const RectI heldBounds = heldImage->getBounds();
        EXPECT_EQ( RectI(0, 0, 64, 64), heldBounds );

        ImagePtr grown;
        ImagePtr grownAgain;
        std::atomic<bool> outsideDone(false);
        NatronTest::JoiningThread outsideRender([&generator, &grown, &grownAgain, &outsideDone]() {
            const RectI outside(64, 64, 96, 96);
            grown = NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &outside);
            const RectI outsideAgain(96, 0, 128, 32);
            grownAgain = NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &outsideAgain);
            outsideDone = true;
        });
        // it doesn't wait for the action
        ASSERT_TRUE( waitUntil([&outsideDone]() { return bool(outsideDone); }, std::chrono::seconds(5) ) )
                << "the renders outside the bounds wait for the action that holds the image";
        ASSERT_TRUE( grown && grownAgain );
        EXPECT_NE(heldImage, grown) << "the image that the action holds was grown in place";
        EXPECT_EQ(grown, grownAgain) << "the first copy, which no OfxImage holds, grows in place";
        EXPECT_EQ(heldBounds, heldImage->getBounds()) << "the image that the action holds changed its bounds";
        EXPECT_TRUE( grownAgain->getBounds().contains( RectI(0, 0, 128, 96) ) );
        // the copy has the pixels rendered before it, and those rendered into it, marked as rendered
        for (const auto& xy : { std::make_pair(8, 8), std::make_pair(56, 56), std::make_pair(80, 80), std::make_pair(112, 16) }) {
            EXPECT_EQ( 0.5f, redAt(grownAgain, xy.first, xy.second) ) << xy.first << ", " << xy.second;
            Image::ReadAccess access = grownAgain->getReadRights();
            const char* rendered = access.bitmapAt(xy.first, xy.second);
            EXPECT_TRUE( rendered && (*rendered == 1) ) << xy.first << ", " << xy.second << " is not marked as rendered";
        }
        // it replaced the held image in the cache: a render of the whole region gets it
        const RectI all(0, 0, 128, 96);
        const ImagePtr cached = NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &all);
        EXPECT_EQ(grownAgain, cached) << "the cache has another image for the Generator's frame";
        EXPECT_EQ( 0.5f, redAt(cached, 120, 90) );
        NatronTestPlugin::setCounter("HeldFetch.go", 1);
    } // joins the renders (the watchdog aborts on a deadlock)
    EXPECT_TRUE(heldRendered);
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.waitTimeout") );
    EXPECT_EQ( 3, NatronTestPlugin::counter("HeldFetch.fetched") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.heldChanged") ) << "the pixels of the image that the action holds changed";
}

// Generator -> GatedRender -> HeldFetch: the action of HeldFetch at frame 1 holds the regions (0, 0, 16, 16) and (48,
// 48, 64, 64) of GatedRender's cached image (bounds (0, 0, 64, 64)). Meanwhile a render of the region (0, 0, 64, 64) of
// GatedRender marks the rest of the image as being rendered and waits in its render action until the test lets it go
// on, and a render of (0, 0, 64, 96), on another thread, needs a taller image: as HeldFetch holds the image
// (Image::BufferPin), a grown copy replaces it in the cache. The pixels that the first render is rendering were marked
// "not rendered" in the copy, and the second render rendered them again (a sequential plug-in could then see a frame
// rendered again after a later one). They now stay "being rendered" in the copy: the second render renders only the
// rows above them and waits for them, and the first render gives them to the copy when it ends. HeldFetch then fetches
// the region (16, 16, 48, 48) from the copy, as rendered. (The rows are whole so that the rest to render of the second
// render, a few rectangles around what is not rendered, leaves the pixels being rendered out.)
TEST_F(OfxHeldImage, PixelsBeingRenderedWhenAHeldImageGrowsAreRenderedOnce)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginGatedRender, kNatronTestPluginHeldFetch }) ) {
        return;
    }
    NatronTest::Watchdog watchdog("OfxHeldImage.PixelsBeingRenderedWhenAHeldImageGrowsAreRenderedOnce");
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gated = nodes.create(kNatronTestPluginGatedRender);
    NodePtr held = nodes.create(kNatronTestPluginHeldFetch);
    ASSERT_TRUE( generator && gated && held );
    ASSERT_TRUE( held->getApp()->getProject()->connectNodes(0, generator, gated) );
    ASSERT_TRUE( held->getApp()->getProject()->connectNodes(0, gated, held) );
    // the renders of GatedRender render into its cached image, which HeldFetch holds
    KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( gated->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    const char* counters[] = {
        "HeldFetch.holding", "HeldFetch.go", "HeldFetch.fetched", "HeldFetch.waitTimeout", "HeldFetch.heldChanged",
        "GatedRender.inRender", "GatedRender.go", "GatedRender.waitTimeout", "GatedRender.gateRenders", "GatedRender.otherRenders"
    };
    for (const char * counter : counters) {
        NatronTestPlugin::setCounter(counter, 0);
    }

    std::atomic<bool> heldRendered(false);
    std::atomic<int> gatedRendersDone(0);
    ImagePtr first;
    ImagePtr grown;
    {
        NatronTest::JoiningThread heldRender([&held, &heldRendered]() {
            heldRendered = bool( NatronTestPlugin::renderFrame(held, 1., false) );
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("HeldFetch.holding") != 0; }, std::chrono::seconds(5) ) );
        NatronTest::JoiningThread firstRender([&gated, &first, &gatedRendersDone]() {
            const RectI region(0, 0, 64, 64);
            first = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &region);
            ++gatedRendersDone;
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("GatedRender.inRender") != 0; }, std::chrono::seconds(5) ) );
        const int otherRenders = NatronTestPlugin::counter("GatedRender.otherRenders");
        NatronTest::JoiningThread grownRender([&gated, &grown, &gatedRendersDone]() {
            const RectI region(0, 0, 64, 96);
            grown = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &region);
            ++gatedRendersDone;
        });
        // the second render has grown the image and marked the pixels it renders: it renders the rest first
        const auto renderedTheRest = [otherRenders]() { return NatronTestPlugin::counter("GatedRender.otherRenders") > otherRenders; };
        EXPECT_TRUE( waitUntil(renderedTheRest, std::chrono::seconds(5) ) )
                << "the second render renders the pixels that the first one is rendering first";
        NatronTestPlugin::setCounter("GatedRender.go", 1);
        // the renders of GatedRender end: HeldFetch fetches the region between its two
        EXPECT_TRUE( waitUntil([&gatedRendersDone]() { return gatedRendersDone == 2; }, std::chrono::seconds(5) ) );
        NatronTestPlugin::setCounter("HeldFetch.go", 1);
    } // joins the renders (the watchdog aborts on a deadlock)
    EXPECT_TRUE(heldRendered);
    EXPECT_EQ( 0, NatronTestPlugin::counter("GatedRender.waitTimeout") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("GatedRender.gateRenders") )
            << "the pixels that the first render was rendering when the image grew were rendered again";
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.waitTimeout") );
    EXPECT_EQ( 3, NatronTestPlugin::counter("HeldFetch.fetched") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.heldChanged") ) << "the pixels of the image that HeldFetch holds changed";
    ASSERT_TRUE( first && grown );
    EXPECT_NE(first, grown) << "the image that HeldFetch holds was grown in place";
    EXPECT_EQ( RectI(0, 0, 64, 64), first->getBounds() );
    EXPECT_TRUE( grown->getBounds().contains( RectI(0, 0, 64, 96) ) );
    // the copy has the pixels of the first render, marked as rendered, and those of the second
    for (const auto& xy : { std::make_pair(8, 8), std::make_pair(32, 32), std::make_pair(47, 16), std::make_pair(32, 80), std::make_pair(8, 90) }) {
        EXPECT_EQ( 0.5f, redAt(grown, xy.first, xy.second) ) << xy.first << ", " << xy.second;
        Image::ReadAccess access = grown->getReadRights();
        const char* rendered = access.bitmapAt(xy.first, xy.second);
        EXPECT_TRUE( rendered && (*rendered == 1) ) << xy.first << ", " << xy.second << " is not marked as rendered";
    }
}

// The same graph, with a copy of a copy: while the first render of GatedRender renders (0, 0, 64, 64) in the image that
// HeldFetch holds, A, a render of (0, 64, 64, 96) grows A into a copy C1, which the test then holds as an OfxImage
// would (Image::BufferPin), and a render of (0, 96, 64, 128) grows C1 into C2; the test then lets C1 go, and nothing
// keeps it alive. The pixels being rendered in A were left "being rendered" in C2 for good when the first render ended:
// it gave them to C1, which was gone, and every render of them then failed ("some pixels of the RoI could not be
// rendered"). A copy is now a replacement of all the images that it replaced, and C2 gets the pixels from A.
TEST_F(OfxHeldImage, PixelsBeingRenderedReachACopyOfACopy)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginGatedRender, kNatronTestPluginHeldFetch }) ) {
        return;
    }
    NatronTest::Watchdog watchdog("OfxHeldImage.PixelsBeingRenderedReachACopyOfACopy");
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gated = nodes.create(kNatronTestPluginGatedRender);
    NodePtr held = nodes.create(kNatronTestPluginHeldFetch);
    ASSERT_TRUE( generator && gated && held );
    ASSERT_TRUE( held->getApp()->getProject()->connectNodes(0, generator, gated) );
    ASSERT_TRUE( held->getApp()->getProject()->connectNodes(0, gated, held) );
    KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( gated->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    const char* counters[] = {
        "HeldFetch.holding", "HeldFetch.go", "HeldFetch.fetched", "HeldFetch.waitTimeout", "HeldFetch.heldChanged",
        "GatedRender.inRender", "GatedRender.go", "GatedRender.waitTimeout", "GatedRender.gateRenders", "GatedRender.otherRenders"
    };
    for (const char * counter : counters) {
        NatronTestPlugin::setCounter(counter, 0);
    }

    std::atomic<bool> heldRendered(false);
    std::atomic<bool> firstDone(false);
    ImagePtr first;
    ImagePtr last;
    {
        NatronTest::JoiningThread heldRender([&held, &heldRendered]() {
            heldRendered = bool( NatronTestPlugin::renderFrame(held, 1., false) );
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("HeldFetch.holding") != 0; }, std::chrono::seconds(5) ) );
        NatronTest::JoiningThread firstRender([&gated, &first, &firstDone]() {
            const RectI region(0, 0, 64, 64);
            first = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &region);
            firstDone = true;
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("GatedRender.inRender") != 0; }, std::chrono::seconds(5) ) );
        // the two grows, on this thread: their regions don't contain the pixels being rendered
        std::weak_ptr<Image> middle;
        {
            const RectI above(0, 64, 64, 96);
            const ImagePtr c1 = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &above);
            ASSERT_TRUE(c1);
            EXPECT_TRUE( c1->getBounds().contains( RectI(0, 0, 64, 96) ) );
            const Image::BufferPin pin(c1);
            const RectI top(0, 96, 64, 128);
            const ImagePtr c2 = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &top);
            ASSERT_TRUE(c2);
            EXPECT_NE(c1, c2) << "the copy that the test holds was grown in place";
            EXPECT_TRUE( c2->getBounds().contains( RectI(0, 0, 64, 128) ) );
            middle = c1;
        }
        EXPECT_TRUE( middle.expired() ) << "something else keeps the middle copy alive: the test doesn't test a lost copy";
        EXPECT_FALSE(firstDone);
        NatronTestPlugin::setCounter("GatedRender.go", 1);
        EXPECT_TRUE( waitUntil([&firstDone]() { return bool(firstDone); }, std::chrono::seconds(5) ) );
        // the whole image, from the cache: the pixels of the first render reached C2
        const RectI all(0, 0, 64, 128);
        last = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &all);
        NatronTestPlugin::setCounter("HeldFetch.go", 1);
    } // joins the renders (the watchdog aborts on a deadlock)
    EXPECT_TRUE(heldRendered);
    EXPECT_EQ( 0, NatronTestPlugin::counter("GatedRender.waitTimeout") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("GatedRender.gateRenders") )
            << "the pixels that the first render was rendering when the image grew were rendered again";
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.waitTimeout") );
    EXPECT_EQ( 3, NatronTestPlugin::counter("HeldFetch.fetched") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HeldFetch.heldChanged") ) << "the pixels of the image that HeldFetch holds changed";
    ASSERT_TRUE(first);
    EXPECT_EQ( RectI(0, 0, 64, 64), first->getBounds() );
    ASSERT_TRUE(last) << "the render of the whole image failed";
    for (const auto& xy : { std::make_pair(8, 8), std::make_pair(32, 32), std::make_pair(47, 16), std::make_pair(32, 80), std::make_pair(8, 120) }) {
        EXPECT_EQ( 0.5f, redAt(last, xy.first, xy.second) ) << xy.first << ", " << xy.second;
        Image::ReadAccess access = last->getReadRights();
        const char* rendered = access.bitmapAt(xy.first, xy.second);
        EXPECT_TRUE( rendered && (*rendered == 1) ) << xy.first << ", " << xy.second << " is not marked as rendered";
    }
}

#if NATRON_ENABLE_TRIMAP
// Pixels of a cached image left "being rendered" by no render (as a render that gave its pixels to a copy that was
// gone left them, before the copies were replacements of all the images they replaced): a render of them waited for
// no one, found them still being rendered, and failed after its three attempts, as every later render of them did. The
// render that finds no render owning them now marks them "not rendered", and renders them.
TEST_F(OfxHeldImage, PixelsBeingRenderedThatNoRenderOwnsAreRenderedAgain)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::Watchdog watchdog("OfxHeldImage.PixelsBeingRenderedThatNoRenderOwnsAreRenderedAgain");
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE(generator);
    KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );

    const RectI region(0, 0, 64, 64);
    const ImagePtr image = NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &region);
    ASSERT_TRUE(image);
    ASSERT_TRUE( image->usesBitMap() );
    // no render owns them
    image->markForRendering( RectI(16, 16, 48, 48) );
    const int generatorRenders = NatronTestPlugin::counter("Generator.render");
    const ImagePtr again = NatronTestPlugin::renderFrame(generator, 1., false, AbortableRenderInfoPtr(), &region);
    ASSERT_TRUE(again) << "the render of pixels that no render owns failed";
    EXPECT_LT( generatorRenders, NatronTestPlugin::counter("Generator.render") ) << "the pixels were not rendered again";
    for (const auto& xy : { std::make_pair(8, 8), std::make_pair(32, 32) }) {
        EXPECT_EQ( 0.5f, redAt(again, xy.first, xy.second) ) << xy.first << ", " << xy.second;
        Image::ReadAccess access = again->getReadRights();
        const char* rendered = access.bitmapAt(xy.first, xy.second);
        EXPECT_TRUE( rendered && (*rendered == 1) ) << xy.first << ", " << xy.second << " is not marked as rendered";
    }
}
#endif

#if NATRON_ENABLE_TRIMAP
// An aborted render of pixels that another render is rendering: it doesn't wait for them, as an abort must not wait, so
// its image misses them. It returned that image as rendered all the same, and the viewer showed it and kept it in its
// texture cache: after a parameter change during a playback stopped at once, the viewer showed black or an older image
// (whatever the missing pixels' memory held), and the frame kept it from the cache. The aborted render now returns no
// image. gui.viewer_frame_stepping failed now and then on it (macOS arm64 Debug): "a colour change to 0.7 then K: the
// displayed grey: 0, expected 218".
TEST_F(OfxHeldImage, AnAbortedRenderOfPixelsBeingRenderedElsewhereReturnsNoImage)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginGatedRender }) ) {
        return;
    }
    NatronTest::Watchdog watchdog("OfxHeldImage.AnAbortedRenderOfPixelsBeingRenderedElsewhereReturnsNoImage");
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gated = nodes.create(kNatronTestPluginGatedRender);
    ASSERT_TRUE(generator && gated);
    ASSERT_TRUE( gated->getApp()->getProject()->connectNodes(0, generator, gated) );
    KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( gated->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    for (const char * counter : {
             "GatedRender.inRender", "GatedRender.go", "GatedRender.waitTimeout", "GatedRender.gateRenders",
             "GatedRender.otherRenders"
         }) {
        NatronTestPlugin::setCounter(counter, 0);
    }

    const RectI region(0, 0, 64, 64);
    ImagePtr first;
    ImagePtr aborted;
    {
        NatronTest::JoiningThread firstRender([&gated, &first, &region]() {
            first = NatronTestPlugin::renderFrame(gated, 1., false, AbortableRenderInfoPtr(), &region);
        });
        ASSERT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("GatedRender.inRender") != 0; }, std::chrono::seconds(5) ) );
        // the same pixels, by a render aborted before it starts (as the renders of a playback that a stop aborts)
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
        abortInfo->setAborted();
        aborted = NatronTestPlugin::renderFrame(gated, 1., false, abortInfo, &region);
        NatronTestPlugin::setCounter("GatedRender.go", 1);
    } // joins the render (the watchdog aborts on a deadlock)
    EXPECT_FALSE(aborted) << "the aborted render returned an image without the pixels that the other render was rendering";
    EXPECT_EQ( 0, NatronTestPlugin::counter("GatedRender.waitTimeout") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("GatedRender.gateRenders") );
    ASSERT_TRUE(first);
    EXPECT_EQ( 0.5f, redAt(first, 32, 32) );
}
#endif
