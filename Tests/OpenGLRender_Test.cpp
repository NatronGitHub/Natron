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

// Functional tests of OpenGL renders that draw (#1984), with net.natron.test.GLDraw and GLDrawXY
// (Tests/OfxTestPlugin/NatronTestPluginGLDraw.cpp), compared with their CPU renders: HostSupport's RenderSession
// uploads the inputs, sets the output texture (Natron's projection of the render window) and reads it back; an
// OpenGL node renders from an OpenGL node; a CPU image fetched during an OpenGL action renders its input on the same
// context (the framebuffer and viewport are restored after it); an output HostSupport can't give as a texture is
// rendered on the CPU; a node destroyed after its OpenGL renders is detached from its context (#1983); and the tiles of
// a fully safe frame effect, rendered in parallel, render on the CPU what they fetch, unless it needs OpenGL, which only
// the frame's thread renders (#1927), also for the internal nodes of a RotoPaint node and the children of a
// multi-instance node (#2130); an effect whose last reference drops on a thread that holds another context is detached
// and destroyed on the main thread, and destroying the detached clones keeps their main instance until they are
// destroyed, also when the destruction of a clone runs it again (#2133). A render that needs OpenGL and gets no context
// fails quietly with the renders downstream of it only, and a message posted in an OpenGL render on the main thread is
// logged, not shown in a dialog (#2129).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <iostream>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <ofxNatron.h>

#include <QtCore/QCoreApplication>

#include <ofxhOpenGLContext.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/RectI.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

#define kGLDraw "net.natron.test.GLDraw"
#define kGLDrawXY "net.natron.test.GLDrawXY"
#define kGLDrawNeeded "net.natron.test.GLDrawNeeded"
#define kTileFetcher "net.natron.test.TileFetcher"
#define kGLDrawMasked "net.natron.test.GLDrawMasked"
#define kPairFetcher "net.natron.test.PairFetcher"

namespace {
bool
canRunTest()
{
    // OpenGL first: the plug-in scan doesn't offer GLDrawNeeded without a usable OpenGL renderer at startup
    return NatronTest::requireOpenGLRendering() &&
           NatronTestPlugin::requireTestPlugins({ kGLDraw, kGLDrawXY, kGLDrawNeeded, kTileFetcher, kNatronTestPluginGenerator });
}

bool
connect(const NodePtr& input,
        const NodePtr& output)
{
    return input && output && output->getApp()->getProject()->connectNodes(0, input, output);
}

bool
setMode(const NodePtr& node,
        int mode)
{
    KnobIntPtr knob = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName("mode") );
    if (!knob) {
        return false;
    }
    knob->setValue(mode);

    return true;
}

// "Force caching" on node
bool
forceCaching(const NodePtr& node,
             bool on = true)
{
    KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("forceCaching") );
    if (!knob) {
        return false;
    }
    knob->setValue(on);

    return true;
}

int
counter(const std::string& name)
{
    return NatronTestPlugin::counter(name);
}

// the largest difference between two RGBA float images in window (both must cover it), -1 if they can't be compared
double
maxDifference(const ImagePtr& a,
              const ImagePtr& b,
              const RectI& window)
{
    if ( !a || !b || !a->getBounds().contains(window) || !b->getBounds().contains(window) ||
         (a->getComponentsCount() != 4) || (b->getComponentsCount() != 4) ) {
        return -1.;
    }
    Image::ReadAccess ra( a.get() );
    Image::ReadAccess rb( b.get() );
    double d = 0.;
    for (int y = window.y1; y < window.y2; ++y) {
        const float* pa = (const float*)ra.pixelAt(window.x1, y);
        const float* pb = (const float*)rb.pixelAt(window.x1, y);
        for (int i = 0; i < 4 * window.width(); ++i) {
            d = std::max( d, (double)std::fabs(pa[i] - pb[i]) );
        }
    }

    return d;
}

// the value of component c of pixel (x, y), NaN if outside
float
value(const ImagePtr& image,
      int x,
      int y,
      int c)
{
    if ( !image || !image->getBounds().contains(x, y) ) {
        return std::nanf("");
    }
    Image::ReadAccess acc( image.get() );

    return ( (const float*)acc.pixelAt(x, y) )[c];
}

const double kTolerance = 1e-4;
} // anon namespace

// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest)
class OpenGLRender
    : public NatronTestPlugin::NoImageLeftTest
{
};

// Generator -> gradient (GLDraw mode 2) -> 0.5 * input (GLDraw mode 0), both with OpenGL: the OpenGL render of a
// render window off the origin, from an OpenGL node, gives the pixels of the CPU render
TEST_F(OpenGLRender, ChainMatchesTheCPURender)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    NodePtr half = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( connect(gradient, half) );
    ASSERT_TRUE( setMode(gradient, 2) );
    ASSERT_TRUE( setMode(half, 0) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, half->getCurrentOpenGLRenderSupport() );

    const RectI window(37, 21, 237, 121); // off the origin
    const int glRenders = counter("GLDraw.glRenders");
    const int cpuRenders = counter("GLDraw.cpuRenders");
    ImagePtr gl = NatronTestPlugin::renderFrame(half, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(gl);
    EXPECT_EQ( 2, counter("GLDraw.glRenders") - glRenders ) << "both nodes render with OpenGL";
    EXPECT_EQ( 0, counter("GLDraw.cpuRenders") - cpuRenders );
    // the expected pixel at (x, y): half of the gradient
    EXPECT_NEAR( 0.5 * (37.5 / 4096.), value(gl, 37, 21, 0), kTolerance );
    EXPECT_NEAR( 0.5 * (21.5 / 4096.), value(gl, 37, 21, 1), kTolerance );
    EXPECT_NEAR( 0.5 * (236.5 / 4096.), value(gl, 236, 120, 0), kTolerance );
    EXPECT_NEAR( 0.5 * (120.5 / 4096.), value(gl, 236, 120, 1), kTolerance );
    EXPECT_NEAR( 0.125, value(gl, 100, 100, 2), kTolerance );
    EXPECT_NEAR( 0.5, value(gl, 100, 100, 3), kTolerance );

    // the same on the CPU, both nodes (OpenGL rendering disabled in the Preferences)
    ImagePtr cpu;
    {
        NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
        cpu = NatronTestPlugin::renderFrame(half, 2., false, AbortableRenderInfoPtr(), &window);
    }
    ASSERT_TRUE(cpu);
    EXPECT_EQ( 2, counter("GLDraw.cpuRenders") - cpuRenders );
    const double d = maxDifference(gl, cpu, window);
    EXPECT_GE(d, 0.);
    EXPECT_LT(d, kTolerance) << "the OpenGL render differs from the CPU render";
}

// Generator -> gradient (GLDraw mode 2) -> 0.5 * input (GLDraw mode 0), at half scale, when the last plug-in doesn't
// support render scale: an OpenGL render is at the scale asked, and its input must be too. (It was upscaled to full
// scale, as for a CPU render, so the OpenGL render read the bottom-left quarter of its input.) A CPU render, also the one
// after a failed OpenGL render, is at full scale, with an upscaled input, and its output is downscaled.
TEST_F(OpenGLRender, InputAtProxyScaleWithoutRenderScaleSupport)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    NodePtr half = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( connect(gradient, half) );
    ASSERT_TRUE( setMode(gradient, 2) );
    ASSERT_TRUE( setMode(half, 0) );
    half->getEffectInstance()->setSupportsRenderScaleMaybe(EffectInstance::eSupportsNo);
    KnobBoolPtr highDefUpstream = std::dynamic_pointer_cast<KnobBool>( half->getKnobByName("highDefUpstream") );
    ASSERT_TRUE(highDefUpstream);

    const RectI window(38, 22, 138, 82); // at half scale
    double time = 0.;
    for (const bool openGLFails : { false, true }) {
        for (const bool cached : { false, true }) { // the gradient: rendered on the CPU and cached, or with OpenGL
            for (const bool highDef : { false, true }) {
                if (openGLFails && highDef) {
                    continue; // the gradient at full scale: other colours
                }
                SCOPED_TRACE( std::string(openGLFails ? "OpenGL fails" : "OpenGL render") + (cached ? ", cached input" : "") +
                              (highDef ? ", high definition upstream" : "") );
                ASSERT_TRUE( forceCaching(gradient, cached) );
                highDefUpstream->setValue(highDef);
                NatronTestPlugin::CounterScope fails("GLDraw.failGLMode", openGLFails ? 1 : 0);
                time += 1.;
                appPTR->clearAllCaches(); // (the gradient has the same cache entry at all times)
                for (int i = 0; i < (cached ? 2 : 1); ++i) { // the second time, from the cache
                    const int glRenders = counter("GLDraw.glRenders");
                    const int cpuRenders = counter("GLDraw.cpuRenders");
                    ImagePtr image = NatronTestPlugin::renderFrame(half, time, true, AbortableRenderInfoPtr(), &window, 0, true, false, 1);
                    ASSERT_TRUE(image);
                    ASSERT_EQ( 1u, image->getMipmapLevel() );
                    EXPECT_LT( 0, counter("GLDraw.glRenders") - glRenders );
                    EXPECT_EQ( (openGLFails ? 1 : 0) + ( (cached && (i == 0)) ? 1 : 0 ), counter("GLDraw.cpuRenders") - cpuRenders );
                    for (const int x : { 38, 90, 137 }) {
                        for (const int y : { 22, 81 }) {
                            // half of the gradient, whose colours are the pixel coordinates at the scale it renders at
                            EXPECT_NEAR( 0.5 * ( (x + 0.5) / 4096. ), value(image, x, y, 0), kTolerance ) << x << ", " << y;
                            EXPECT_NEAR( 0.5 * ( (y + 0.5) / 4096. ), value(image, x, y, 1), kTolerance ) << x << ", " << y;
                        }
                    }
                }
            }
        }
    }
}

// Generator -> TransformEdges, folded -> GLDraw: the texture that GLDraw loads in its OpenGL render has the folded
// transform and its edge handling, as the image of its CPU render. Without them, an OpenGL render below a folded
// transform was not transformed.
TEST_F(OpenGLRender, TextureHasTheFoldedTransform)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginTransformEdges }) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr transform = nodes.create(kNatronTestPluginTransformEdges);
    NodePtr draw = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, transform) );
    ASSERT_TRUE( connect(transform, draw) );
    ASSERT_TRUE( setMode(draw, 0) );
    KnobDoublePtr tx = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName("tx") );
    KnobIntPtr edges = std::dynamic_pointer_cast<KnobInt>( transform->getKnobByName("edges") );
    ASSERT_TRUE(tx && edges) << "no tx or edges parameter";
    tx->setValue(3.);
    edges->setValue(kNatronOfxImageEffectPropTransformEdgesExtend);

    for (const bool openGL : { false, true }) {
        SCOPED_TRACE(openGL ? "OpenGL render" : "CPU render");
        NatronTest::ScopedOpenGLRendering setting(openGL ? Settings::eEnableOpenGLEnabled : Settings::eEnableOpenGLDisabled);
        const std::string renders = openGL ? "GLDraw.glRenders" : "GLDraw.cpuRenders";
        const int before = counter(renders);
        NatronTestPlugin::setCounter("GLDraw.sourceTx", -2);
        NatronTestPlugin::setCounter("GLDraw.sourceEdges", -2);
        appPTR->clearAllCaches();
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(draw, 1.) ) );
        EXPECT_LT( before, counter(renders) );
        EXPECT_EQ( 3, counter("GLDraw.sourceTx") );
        EXPECT_EQ( kNatronOfxImageEffectPropTransformEdgesExtend, counter("GLDraw.sourceEdges") );
    }
}

// Host masking of an OpenGL render, with the R channel of an RGBA mask selected (#2196): Generator (0.5) -> GLDrawMasked
// (the gradient of mode 2), whose Mask input is another gradient, R = (x + 0.5) / 4096 and A = 1. The masking blends
// Source and the OpenGL render with the R channel, as on the CPU (#2037: the OpenGL mask shader always read A, which
// gave the unmasked gradient; since #2153, the masking runs on the RAM images, through the mask channel extraction)
TEST_F(OpenGLRender, HostMaskingWithTheRChannel)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kGLDrawMasked }) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr masked = nodes.create(kGLDrawMasked);
    NodePtr maskGenerator = nodes.create(kNatronTestPluginGenerator);
    NodePtr mask = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, masked) );
    ASSERT_TRUE( connect(maskGenerator, mask) );
    ASSERT_TRUE( setMode(masked, 2) );
    ASSERT_TRUE( setMode(mask, 2) );
    const int maskInput = NatronTest::inputNamed(masked, "Mask");
    ASSERT_NE(-1, maskInput) << "no Mask input";
    ASSERT_TRUE( masked->connectInput(mask, maskInput) );
    KnobBoolPtr enableMask = std::dynamic_pointer_cast<KnobBool>( masked->getKnobByName("enableMask_Mask") );
    KnobChoicePtr maskChannel = std::dynamic_pointer_cast<KnobChoice>( masked->getKnobByName("maskChannel_Mask") );
    ASSERT_TRUE(enableMask && maskChannel);
    enableMask->setValue(true);
    // None, Color.R, Color.G, Color.B, Color.A
    ASSERT_EQ( 5, maskChannel->getNumEntries() );
    maskChannel->setValue(1);
    ASSERT_EQ( ImagePlaneDesc::getRGBAComponents().getChannelOption(0).id, maskChannel->getActiveEntry().id );

    const RectI window(900, 100, 964, 164);
    const int glRenders = counter("GLDrawMasked.glRenders");
    ImagePtr gl = NatronTestPlugin::renderFrame(masked, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(gl);
    EXPECT_EQ( 1, counter("GLDrawMasked.glRenders") - glRenders ) << "not rendered with OpenGL";
    // the mask m = R of the mask gradient: m * gradient + (1 - m) * Source; with A (m = 1) the gradient
    const double m = 900.5 / 4096.;
    EXPECT_NEAR( m * m + (1. - m) * 0.5, value(gl, 900, 100, 0), kTolerance ) << "not masked with the R channel";
    EXPECT_NEAR( m * (100.5 / 4096.) + (1. - m) * 0.5, value(gl, 900, 100, 1), kTolerance );
    EXPECT_NEAR( m * 0.25 + (1. - m) * 0.5, value(gl, 900, 100, 2), kTolerance );

    // the same on the CPU
    ImagePtr cpu;
    {
        NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
        cpu = NatronTestPlugin::renderFrame(masked, 2., false, AbortableRenderInfoPtr(), &window);
    }
    ASSERT_TRUE(cpu);
    const double d = maxDifference(gl, cpu, window);
    EXPECT_GE(d, 0.);
    EXPECT_LT(d, kTolerance) << "the OpenGL render differs from the CPU render";
}

// The "input changed" action of InputFetcher fetches the image of its input, GLDrawNeeded: connecting the input sets
// up the render args of the tree when the action first uses them (ParallelRenderArgsSetter, eTreeSetupWhenUsed, #1845),
// and the render of GLDrawNeeded gets the OpenGL context of that set-up (#2201), as for the "instance changed" action
// of a parameter, whose render args are set up at once. On the main thread, they take a free context. GLDrawNeeded
// renders again for the parameter change: an OpenGL render is not kept in the RAM cache. Source is connected for the
// first time: its clip preferences are known in the action (#2286).
TEST_F(OpenGLRender, InputChangedActionRendersUpstreamWithOpenGL)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginInputFetcher }) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr needed = nodes.create(kGLDrawNeeded);
    NodePtr fetcher = nodes.create(kNatronTestPluginInputFetcher);
    ASSERT_TRUE( connect(generator, needed) );
    ASSERT_TRUE( setMode(needed, 2) );
    KnobIntPtr fetch = std::dynamic_pointer_cast<KnobInt>( fetcher->getKnobByName("fetch") );
    ASSERT_TRUE(fetch);
    for (int connecting = 1; connecting >= 0; --connecting) {
        SCOPED_TRACE(connecting ? "input changed: set up when used" : "parameter changed: set up at once");
        const int fetched = counter("InputFetcher.fetched");
        const int failed = counter("InputFetcher.fetchFailed");
        const int glRenders = counter("GLDrawNeeded.glRenders");
        const int cpuRenders = counter("GLDrawNeeded.cpuRenders");
        if (connecting) {
            ASSERT_TRUE( connect(needed, fetcher) );
        } else {
            fetch->setValue(fetch->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
        }
        EXPECT_EQ( 1, counter("InputFetcher.fetched") - fetched ) << "the action got no image of its input";
        EXPECT_EQ( 0, counter("InputFetcher.fetchFailed") - failed );
        EXPECT_LE( 1, counter("GLDrawNeeded.glRenders") - glRenders ) << "the input was not rendered with OpenGL";
        EXPECT_EQ( 0, counter("GLDrawNeeded.cpuRenders") - cpuRenders );
        EXPECT_FALSE( printed.hasPersistentMessage(needed) );
    }
}

// Generator -> gradient (GLDraw mode 2) -> GLDraw mode 1, with OpenGL: the OpenGL action fetches a CPU image of its
// input (not rendered before the action), which renders the gradient with OpenGL on the same context; the action then
// clears the framebuffer of its own output, which the host bound again after the fetch
TEST_F(OpenGLRender, CPUFetchInAnOpenGLAction)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    NodePtr fetcher = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( connect(gradient, fetcher) );
    ASSERT_TRUE( setMode(gradient, 2) );
    ASSERT_TRUE( setMode(fetcher, 1) );

    const RectI window(64, 32, 128, 96);
    const int glRenders = counter("GLDraw.glRenders");
    const int failed = counter("GLDraw.textureFailed");
    ImagePtr image = NatronTestPlugin::renderFrame(fetcher, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(image);
    EXPECT_EQ( 0, counter("GLDraw.textureFailed") - failed );
    EXPECT_EQ( 2, counter("GLDraw.glRenders") - glRenders ) << "the fetch rendered the gradient with OpenGL";
    // half of the gradient's pixel (64, 32), everywhere in the window
    EXPECT_NEAR( 0.5 * (64.5 / 4096.), value(image, 64, 32, 0), kTolerance );
    EXPECT_NEAR( 0.5 * (32.5 / 4096.), value(image, 127, 95, 1), kTolerance );
    EXPECT_NEAR( 0.125, value(image, 100, 50, 2), kTolerance );
}

// An output with two components (XY), which HostSupport can't give as an OpenGL texture: the render is done again on
// the CPU, instead of failing
TEST_F(OpenGLRender, OutputWithoutTextureFormatRendersOnTheCPU)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr xy = nodes.create(kGLDrawXY);
    ASSERT_TRUE( connect(generator, xy) );
    const int glRenders = counter("GLDrawXY.glRenders");
    const int cpuRenders = counter("GLDrawXY.cpuRenders");
    ImagePtr image = NatronTestPlugin::renderFrame(xy, 1.);
    EXPECT_TRUE(image) << "the render failed";
    EXPECT_EQ( 0, counter("GLDrawXY.glRenders") - glRenders );
    EXPECT_EQ( 1, counter("GLDrawXY.cpuRenders") - cpuRenders ) << "not rendered again on the CPU";
}

// The trims of the GPU APIs (GPUApiBackend::trimBufferPools(): Clear All Caches, the Preferences, memory pressure)
// delete at once the idle textures of a context that an instance is attached to (an instance that rendered with OpenGL
// stays attached until its node is deleted), when no render is lent it and no thread holds it: HostSupport's
// ContextPool::trimUnclaimedTexturePools() makes it current on the trim's thread, and the instance stays attached, with
// no kOfxActionOpenGLContextDetached, and renders again. A context that another thread holds (current there) is only
// asked to delete them when it is next made current. A context lent to a render, and one with no instance attached:
// OpenGLRenderers.TexturePoolSharedByTheContextsAndTrimmed.
TEST_F(OpenGLRender, TrimFreesTheIdleTexturesOfAttachedContexts)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( setMode(gradient, 2) );
    ASSERT_TRUE( NatronTestPlugin::renderFrame(gradient, 1.) );
    const OFX::Host::OpenGL::Context* context = gradient->getEffectInstance()->getAttachedOpenGLContext();
    ASSERT_TRUE(context) << "the node isn't attached to a context";
    // (read with no render on it) the textures of the render, given back
    ASSERT_GE(context->texturePoolStats().idle, 1);
    const int detach = counter("GLDraw.detach");
    {
        // current on this thread, outside the trim's: not made current by the trim, its textures kept for later
        OFX::Host::OpenGL::CurrentContext current( const_cast<OFX::Host::OpenGL::Context&>(*context) );
        ASSERT_TRUE( current.ok() );
        appPTR->getGPUBackend(GPUApi::OpenGL)->trimBufferPools();
        EXPECT_GE(context->texturePoolStats().idle, 1) << "a context that another thread holds isn't trimmed at once";
    }
    // attached, held by no thread and lent to no render
    appPTR->getGPUBackend(GPUApi::OpenGL)->trimBufferPools();
    EXPECT_EQ(0, context->texturePoolStats().idle) << "the trim deletes the idle textures of an attached context";
    EXPECT_EQ(0, context->texturePoolStats().idleBytes);
    EXPECT_EQ( context, gradient->getEffectInstance()->getAttachedOpenGLContext() ) << "the instance stays attached";
    EXPECT_EQ( 0, counter("GLDraw.detach") - detach ) << "the trim sent kOfxActionOpenGLContextDetached";
    // and the instance renders again with OpenGL
    const int glRenders = counter("GLDraw.glRenders");
    const int failed = counter("GLDraw.textureFailed");
    EXPECT_TRUE( NatronTestPlugin::renderFrame(gradient, 2.) );
    EXPECT_EQ( 1, counter("GLDraw.glRenders") - glRenders );
    EXPECT_EQ( 0, counter("GLDraw.textureFailed") - failed );
    EXPECT_EQ( context, gradient->getEffectInstance()->getAttachedOpenGLContext() ) << "the render moved the instance";
    EXPECT_EQ( 0, counter("GLDraw.detach") - detach ) << "the render after the trim sent kOfxActionOpenGLContextDetached";
}

// A node rendered with OpenGL, then destroyed: kOfxActionOpenGLContextDetached is sent for each
// kOfxActionOpenGLContextAttached (#1983: Detached was skipped while a render held the context data). Each Attached
// gets outArgs with Natron's context data (kNatronOfxImageEffectPropOpenGLContextData, ofxNatron.h), and each Detached
// gets it back in its inArgs: HostSupport passes them only to a host that offers the Natron extension
// (kNatronOfxHostIsNatron on the host descriptor, openfx fa19ba4a), and "set to NULL" otherwise (ofxGPURender.h).
TEST_F(OpenGLRender, DestroyedNodeIsDetached)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    const int attach = counter("GLDraw.attach");
    const int detach = counter("GLDraw.detach");
    const int attachData = counter("GLDraw.attachData");
    const int detachData = counter("GLDraw.detachData");
    {
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr gradient = nodes.create(kGLDraw);
        ASSERT_TRUE( connect(generator, gradient) );
        ASSERT_TRUE( setMode(gradient, 2) );
        for (double t = 1.; t <= 3.; t += 1.) {
            ASSERT_TRUE( NatronTestPlugin::renderFrame(gradient, t) );
        }
        EXPECT_LE( 1, counter("GLDraw.attach") - attach );
    }
    EXPECT_EQ( counter("GLDraw.attach") - attach, counter("GLDraw.detach") - detach ) << "an attachment was never detached";
    EXPECT_EQ( counter("GLDraw.attach") - attach, counter("GLDraw.attachData") - attachData ) << "Attached without the context data";
    EXPECT_EQ( counter("GLDraw.detach") - detach, counter("GLDraw.detachData") - detachData ) << "Detached without the context data";
}

// Generator -> gradient (GLDraw, OpenGL "true") -> TileFetcher, whose tiles, rendered in parallel, fetch the gradient in
// their render actions: the gradient is rendered on the CPU by the tiles, never with the frame's OpenGL context on
// another thread (#1927: the context was made current on two threads at once), whatever thread runs a tile
TEST_F(OpenGLRender, TilesRenderUpstreamOnTheCPU)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    NodePtr tiles = nodes.create(kTileFetcher);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( connect(gradient, tiles) );
    ASSERT_TRUE( setMode(gradient, 2) );
    // Natron renders the rectangles left to render of a cached image as tiles in parallel: the middle first, cached,
    // and kept in the cache (#2225): the cache removes no image for lack of memory, and the removals of the images
    // of the nodes destroyed before, done by the cache's threads, are over before it is cached (they could remove it:
    // an identical node has the same image hash)
    ASSERT_TRUE( forceCaching(tiles) );
    NatronTest::ScopedMemoryPressure noEviction(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noEviction.isValid() );
    appPTR->waitForCacheThreads();
    const RectI middle(400, 200, 600, 300);
    ASSERT_TRUE( NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &middle) );
    NatronTestPlugin::setCounter("TileFetcher.threads", 0);
    const int renders = counter("TileFetcher.renders");
    const int glRenders = counter("GLDraw.glRenders");
    const int cpuRenders = counter("GLDraw.cpuRenders");
    const RectI window(0, 0, 1024, 512);
    ImagePtr image = NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(image);
    EXPECT_LE( 2, counter("TileFetcher.renders") - renders ) << "not several tiles";
    if (counter("TileFetcher.threads") < 2) {
        // (not a skip: TestsOpenGLSoftware fails on any skip) a runner with one free thread rendered every tile
        std::cout << "note: the tiles were rendered on one thread: nothing more to check" << std::endl;

        return;
    }
    EXPECT_EQ( 0, counter("GLDraw.glRenders") - glRenders ) << "a tile rendered its input with OpenGL";
    EXPECT_LE( 1, counter("GLDraw.cpuRenders") - cpuRenders );
    EXPECT_NEAR( (10.5 / 4096.), value(image, 10, 20, 0), kTolerance );
    EXPECT_NEAR( (500.5 / 4096.), value(image, 1000, 500, 1), kTolerance );
}

// The same with a plug-in that needs OpenGL upstream (GLDrawNeeded): only the frame's thread may render it, so the tiles
// of TileFetcher are rendered on that thread, one after the other, and nothing fails
TEST_F(OpenGLRender, TilesWithNeededUpstreamRenderOnTheFrameThread)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDrawNeeded);
    NodePtr tiles = nodes.create(kTileFetcher);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( connect(gradient, tiles) );
    ASSERT_TRUE( setMode(gradient, 2) );
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, gradient->getCurrentOpenGLRenderSupport() );
    // the middle first, cached (and kept, as above, #2225): the rest are several rectangles, which would be tiles
    // rendered in parallel
    ASSERT_TRUE( forceCaching(tiles) );
    NatronTest::ScopedMemoryPressure noEviction(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noEviction.isValid() );
    appPTR->waitForCacheThreads();
    const RectI middle(400, 200, 600, 300);
    ASSERT_TRUE( NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &middle) );
    NatronTestPlugin::setCounter("TileFetcher.threads", 0);
    const int renders = counter("TileFetcher.renders");
    const int glRenders = counter("GLDrawNeeded.glRenders");
    const int cpuRenders = counter("GLDrawNeeded.cpuRenders");
    const RectI window(0, 0, 1024, 512);
    ImagePtr image = NatronTestPlugin::renderFrame(tiles, 1., true, AbortableRenderInfoPtr(), &window);
    ASSERT_TRUE(image) << "the render failed";
    EXPECT_LE( 2, counter("TileFetcher.renders") - renders ) << "not several tiles";
    EXPECT_EQ( 1, counter("TileFetcher.threads") ) << "the tiles were rendered on several threads";
    EXPECT_LE( 1, counter("GLDrawNeeded.glRenders") - glRenders );
    EXPECT_EQ( 0, counter("GLDrawNeeded.cpuRenders") - cpuRenders );
    EXPECT_FALSE( printed.hasPersistentMessage(gradient) );
    EXPECT_NEAR( (10.5 / 4096.), value(image, 10, 20, 0), kTolerance );
    EXPECT_NEAR( (500.5 / 4096.), value(image, 1000, 500, 1), kTolerance );
}

// A frame whose OpenGL-capable node renders on the CPU (here with "Force caching") takes no OpenGL context when it
// starts: a frame render of a render thread, while another frame holds the only context, starts at once instead of
// waiting for it, so that CPU frames are never capped by the number of contexts
TEST_F(OpenGLRender, CPUFrameTakesNoContext)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, gradient) );
    ASSERT_TRUE( forceCaching(gradient) );

    GPUContextPool& pool = *appPTR->getGPUContextPool();
    const std::vector<int> devices = pool.devices();
    const int maxContexts = appPTR->getCurrentSettings()->getMaxOpenGLContexts();
    pool.setDevices(devices, 1);
    struct Restore
    {
        GPUContextPool& pool;
        std::vector<int> devices;
        int max;
        ~Restore() { pool.setDevices(devices, max); }
    } restore{pool, devices, maxContexts};
    // the only context, held by another frame
    int device = -1;
    const char key = 0;
    ASSERT_NE( nullptr, pool.acquire(&key, &device, false) );
    struct Release
    {
        GPUContextPool& pool;
        const void* key;
        int device;
        ~Release() { pool.release(key, device); }
    } release{pool, &key, device};

    std::future<bool> f = std::async(std::launch::async, [gradient]() {
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
        ParallelRenderArgsSetter frameArgs( 1., ViewIdx(0), false, true, abortInfo, gradient, 0,
                                            gradient->getApp()->getTimeLine().get(), NodePtr(), false, false, RenderStatsPtr(),
                                            FrameOrderRenderPtr(), true /*isFrameRender*/ );
        ParallelRenderArgsPtr args = gradient->getEffectInstance()->getParallelRenderArgsTLS();

        return args && !args->openGLLease->wanted() && !OpenGLFrameLease::contextOfThisThread();
    });
    if ( f.wait_for( std::chrono::seconds(30) ) != std::future_status::ready ) {
        ADD_FAILURE() << "a frame without an OpenGL render waits for an OpenGL context";
        std::abort(); // the thread can't be stopped
    }
    EXPECT_TRUE( f.get() ) << "the frame took an OpenGL context";
}

namespace {
// The only OpenGL context, taken by another frame for the lifetime of the object
class AllContextsLeased
{
public:
    AllContextsLeased()
        : _pool( *appPTR->getGPUContextPool() )
        , _devices( _pool.devices() )
        , _max( appPTR->getCurrentSettings()->getMaxOpenGLContexts() )
    {
        _pool.setDevices(_devices, 1);
        _context = _pool.acquire(this, &_device, false);
    }

    ~AllContextsLeased()
    {
        if (_context) {
            _pool.release(this, _device);
        }
        _pool.setDevices(_devices, _max);
    }

    AllContextsLeased(const AllContextsLeased&) = delete;
    AllContextsLeased& operator=(const AllContextsLeased&) = delete;

    bool ok() const { return _context != nullptr; }

private:
    GPUContextPool& _pool;
    std::vector<int> _devices;
    int _max;
    OFX::Host::OpenGL::Context* _context = nullptr;
    int _device = -1;
};
} // anon namespace

// A plug-in that needs OpenGL, in a render that gets no context (all are used by other frames, and a render on the
// main thread, like a preview or an analysis, never waits for one): the render fails, but the node gets no persistent
// error, as when its render is aborted while it waits; the next render may get a context
TEST_F(OpenGLRender, NeededWithoutContextIsNotAPersistentError)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr needed = nodes.create(kGLDrawNeeded);
    ASSERT_TRUE( connect(generator, needed) );
    ASSERT_TRUE( setMode(needed, 2) );
    {
        AllContextsLeased leased;
        ASSERT_TRUE( leased.ok() );
        EXPECT_FALSE( NatronTestPlugin::renderFrame(needed, 1.) ) << "rendered without OpenGL";
        EXPECT_FALSE( printed.hasPersistentMessage(needed) ) << "a busy pool is a persistent error";
        // aborted
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
        abortInfo->setAborted();
        EXPECT_FALSE( NatronTestPlugin::renderFrame(needed, 2., true, abortInfo) );
        EXPECT_FALSE( printed.hasPersistentMessage(needed) ) << "an aborted render is a persistent error";
    }
    // with a free context, it renders
    EXPECT_TRUE( NatronTestPlugin::renderFrame(needed, 3.) );
    EXPECT_FALSE( printed.hasPersistentMessage(needed) );
}

// A plug-in that can render on the CPU, in a render that gets no context: it renders on the CPU, and the log of the GPU
// renders (NATRON_GPU_RENDER_LOG=1) doesn't say that an OpenGL render failed
TEST_F(OpenGLRender, CPURenderWithoutContextIsNotLoggedAsFailed)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr gradient = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, gradient) );
    const int glRenders = counter("GLDraw.glRenders");
    const int cpuRenders = counter("GLDraw.cpuRenders");
    const NatronTest::ScopedGPURenderLog log;
    AllContextsLeased leased;
    ASSERT_TRUE( leased.ok() );
    testing::internal::CaptureStderr();
    const ImagePtr image = NatronTestPlugin::renderFrame(gradient, 1.);
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(image);
    EXPECT_EQ( 0, counter("GLDraw.glRenders") - glRenders );
    EXPECT_EQ( 1, counter("GLDraw.cpuRenders") - cpuRenders );
    EXPECT_EQ( std::string::npos, err.find("render failed: ") ) << err;
}

// The same with a CPU node downstream (TileFetcher, which fails when it can't fetch its input): its render fails too,
// for this render only, without a persistent error either ("Unknown failure reason." was posted on it)
TEST_F(OpenGLRender, NeededWithoutContextFailsQuietlyDownstream)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr needed = nodes.create(kGLDrawNeeded);
    NodePtr fetcher = nodes.create(kTileFetcher);
    ASSERT_TRUE( connect(generator, needed) );
    ASSERT_TRUE( connect(needed, fetcher) );
    ASSERT_TRUE( setMode(needed, 2) );
    const RectI window(0, 0, 64, 64);
    {
        AllContextsLeased leased;
        ASSERT_TRUE( leased.ok() );
        EXPECT_FALSE( NatronTestPlugin::renderFrame(fetcher, 1., true, AbortableRenderInfoPtr(), &window) ) << "rendered without OpenGL";
        EXPECT_FALSE( printed.hasPersistentMessage(needed) );
        EXPECT_FALSE( printed.hasPersistentMessage(fetcher) ) << "a busy pool upstream is a persistent error downstream";
    }
    EXPECT_TRUE( NatronTestPlugin::renderFrame(fetcher, 2., true, AbortableRenderInfoPtr(), &window) );
    EXPECT_FALSE( printed.hasPersistentMessage(needed) );
    EXPECT_FALSE( printed.hasPersistentMessage(fetcher) );
}

namespace {
using NatronTestPlugin::CounterScope;

bool
connectByLabel(const NodePtr& input,
               const NodePtr& output,
               const char* inputLabel)
{
    const int inputNb = output ? output->getInputNumberFromLabel(inputLabel) : -1;

    return input && (inputNb >= 0) && output->getApp()->getProject()->connectNodes(inputNb, input, output);
}

// the number of entries of the error log whose message contains text
int
errorLogEntriesWith(const std::string& text)
{
    std::list<LogEntry> entries;
    appPTR->getErrorLog_mt_safe(&entries);
    int n = 0;
    for (const LogEntry& e : entries) {
        if ( e.message.contains( QString::fromUtf8( text.c_str() ) ) ) {
            ++n;
        }
    }

    return n;
}
} // anon namespace

// Only the renders downstream of the plug-in that got no context fail quietly, not the other renders of the frame
// (#2129): PairFetcher renders its Source input, GLDrawNeeded, which gets no context, then its Other input,
// ActionStatus, whose render fails on its own (kOfxStatFailed), which is not the busy pool's doing: it gets its error
// ("Unknown failure reason."). PairFetcher, downstream of the plug-in that got no context, fails without one.
TEST_F(OpenGLRender, NeededWithoutContextKeepsTheErrorsOfTheOtherInputs)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kPairFetcher, kNatronTestPluginActionStatus }) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr needed = nodes.create(kGLDrawNeeded);
    NodePtr failing = nodes.create(kNatronTestPluginActionStatus);
    NodePtr pair = nodes.create(kPairFetcher);
    ASSERT_TRUE( connect(generator, needed) );
    ASSERT_TRUE( setMode(needed, 2) );
    ASSERT_TRUE( connect(generator, failing) );
    ASSERT_TRUE( connectByLabel(needed, pair, "Source") );
    ASSERT_TRUE( connectByLabel(failing, pair, "Other") );
    const RectI window(0, 0, 64, 64);
    {
        AllContextsLeased leased;
        ASSERT_TRUE( leased.ok() );
        CounterScope status("ActionStatus.status.render", kOfxStatFailed);
        const int neededRenders = counter("GLDrawNeeded.glRenders");
        const int failingRenders = counter("ActionStatus.render");
        EXPECT_FALSE( NatronTestPlugin::renderFrame(pair, 1., true, AbortableRenderInfoPtr(), &window) );
        EXPECT_EQ( neededRenders, counter("GLDrawNeeded.glRenders") ) << "rendered with a context";
        EXPECT_EQ( failingRenders + 1, counter("ActionStatus.render") ) << "the Other input was not rendered";
        EXPECT_FALSE( printed.hasPersistentMessage(needed) ) << "a busy pool is a persistent error";
        EXPECT_TRUE( printed.hasPersistentMessage(failing) ) << "the error of another input is hidden by the busy pool";
        EXPECT_FALSE( printed.hasPersistentMessage(pair) ) << "a busy pool upstream is a persistent error downstream";
    }
}

namespace {
// what GLDraw posts while its counter "GLDraw.messageInGLRender" or "GLDraw.messageInDetach" is set to it
struct PostedMessage
{
    int kind;
    const char* what;
    OfxStatus status; ///< what the message suite returns: a question isn't asked, so it gets no reply
};

const PostedMessage kPostedMessages[] = {
    { 1, "an error on the instance", kOfxStatOK },
    { 2, "a question on the instance", kOfxStatFailed },
    { 3, "a message on the host (NULL handle)", kOfxStatOK },
};
} // anon namespace

// A message or a question that a plug-in posts in its OpenGL render on the main thread (here, the render of the test;
// in Natron, a render in an action), on its instance or on the host, goes to the error log, as from a render thread,
// and not into a dialog, whose event loop would run with the context held (#2129)
TEST_F(OpenGLRender, MessageInAnOpenGLRenderIsLogged)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr draw = nodes.create(kGLDraw);
    ASSERT_TRUE( connect(generator, draw) );
    ASSERT_TRUE( setMode(draw, 2) );
    const RectI window(0, 0, 64, 64);
    const std::string text = "GLDraw: a message in the OpenGL render";
    double time = 1.;
    for (const PostedMessage& m : kPostedMessages) {
        SCOPED_TRACE(m.what);
        const int logged = errorLogEntriesWith(text);
        const int glRenders = counter("GLDraw.glRenders");
        const int messages = counter("GLDraw.messages");
        {
            CounterScope post("GLDraw.messageInGLRender", m.kind);
            // (a new time each: not from the cache)
            EXPECT_TRUE( NatronTestPlugin::renderFrame(draw, time, true, AbortableRenderInfoPtr(), &window) );
            time += 1.;
        }
        ASSERT_EQ( glRenders + 1, counter("GLDraw.glRenders") ) << "not rendered with OpenGL";
        ASSERT_EQ( messages + 1, counter("GLDraw.messages") );
        EXPECT_EQ( m.status, counter("GLDraw.messageStatus") );
        EXPECT_EQ( logged + 1, errorLogEntriesWith(text) ) << "the message is not in the error log";
    }
}

// The same in kOfxActionOpenGLContextDetached, which the main thread sends with the context current (ofxGPURender.h,
// "OpenGL Current Context"), here when the node is deleted (Node::deactivate()); Natron also sends it from
// GPUContextPool::detachDeferredClonesOf(), with the pool's detach lock held, under the same HostSupport
// CurrentContext: a dialog would run the event loop there too (#2129)
TEST_F(OpenGLRender, MessageInDetachedIsLogged)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    const RectI window(0, 0, 64, 64);
    const std::string text = "GLDraw: a message in Detached";
    for (const PostedMessage& m : kPostedMessages) {
        SCOPED_TRACE(m.what);
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr draw = NatronTest::createNode(kGLDraw);
        ASSERT_TRUE(draw);
        ASSERT_TRUE( connect(generator, draw) );
        ASSERT_TRUE( setMode(draw, 2) );
        const int attach = counter("GLDraw.attach");
        const int detach = counter("GLDraw.detach");
        EXPECT_TRUE( NatronTestPlugin::renderFrame(draw, 1., true, AbortableRenderInfoPtr(), &window) );
        ASSERT_LE( 1, counter("GLDraw.attach") - attach ) << "not attached to a context";
        const int logged = errorLogEntriesWith(text);
        const int messages = counter("GLDraw.messages");
        {
            CounterScope post("GLDraw.messageInDetach", m.kind);
            draw->destroyNode(true, false);
            draw.reset();
        }
        const int detached = counter("GLDraw.detach") - detach;
        ASSERT_EQ( counter("GLDraw.attach") - attach, detached ) << "an attachment was never detached";
        ASSERT_EQ( messages + detached, counter("GLDraw.messages") );
        EXPECT_EQ( m.status, counter("GLDraw.messageStatus") );
        EXPECT_EQ( logged + detached, errorLogEntriesWith(text) ) << "a message is not in the error log";
    }
}

namespace {
// a context of the pool, taken (non-waiting) for the lifetime of the object, or given back earlier
class HeldContext
{
public:
    HeldContext()
        : _pool( *appPTR->getGPUContextPool() )
    {
        take();
    }

    ~HeldContext() { give(); }

    HeldContext(const HeldContext&) = delete;
    HeldContext& operator=(const HeldContext&) = delete;

    OFX::Host::OpenGL::Context* take()
    {
        if (!_context) {
            _context = _pool.acquire(this, &_device, false);
        }

        return _context;
    }

    void give()
    {
        if (_context) {
            _pool.release(this, _device);
            _context = nullptr;
        }
    }

    OFX::Host::OpenGL::Context* context() const { return _context; }

private:
    GPUContextPool& _pool;
    OFX::Host::OpenGL::Context* _context = nullptr;
    int _device = -1;
};
} // anon namespace

// A render clone attached to an OpenGL context, then deferred by a parameter change (GPUContextPool::deferDetach()),
// is destroyed with its node, on the main thread, before its main instance: the clone left in the deferred map, and
// the clone that a frame render on that context then detached and posted for destruction on the main thread (the
// detached map). Their destruction locked the pool's detach mutex again (a deadlock, or std::terminate).
TEST_F(OpenGLRender, DeferredCloneDestroyedWithItsNode)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    GPUContextPool& pool = *appPTR->getGPUContextPool();
    const std::vector<int> devices = pool.devices();
    ASSERT_FALSE( devices.empty() );
    const int maxContexts = appPTR->getCurrentSettings()->getMaxOpenGLContexts();
    // two contexts of one device
    pool.setDevices(std::vector<int>( 1, devices.front() ), 2);
    struct Restore
    {
        GPUContextPool& pool;
        std::vector<int> devices;
        int max;
        ~Restore() { pool.setDevices(devices, max); }
    } restore{pool, devices, maxContexts};

    for (int detachedByAFrame = 0; detachedByAFrame < 2; ++detachedByAFrame) {
        SCOPED_TRACE(detachedByAFrame ? "detached by a frame render" : "deferred");
        const int attach = counter("GLDraw.attach");
        const int detach = counter("GLDraw.detach");
        {
            NatronTest::NodeScope nodes;
            NodePtr generator = nodes.create(kNatronTestPluginGenerator);
            NodePtr gradient = nodes.create(kGLDraw);
            ASSERT_TRUE( connect(generator, gradient) );
            ASSERT_TRUE( setMode(gradient, 2) );
            HeldContext first, second;
            ASSERT_TRUE( first.context() && second.context() );
            ASSERT_NE( first.context(), second.context() );
            OFX::Host::OpenGL::Context* const secondContext = second.context();
            // the main instance on the first context
            first.give();
            ASSERT_TRUE( NatronTestPlugin::renderFrame(gradient, 1.) );
            ASSERT_NE( nullptr, first.take() );
            // a render on the second one (another mode: not the cached image): the main instance is attached to
            // the first, so a render clone
            ASSERT_TRUE( setMode(gradient, 0) );
            second.give();
            ASSERT_TRUE( NatronTestPlugin::renderFrame(gradient, 2.) );
            ASSERT_EQ( 2, counter("GLDraw.attach") - attach ) << "no render clone attached to the second context";
            // a parameter change: the clone is deferred
            ASSERT_TRUE( setMode(gradient, 2) );
            EXPECT_EQ( 0, counter("GLDraw.detach") - detach );
            if (detachedByAFrame) {
                // a frame render of a render thread takes the second context in an OpenGL action (the first is held),
                // and detaches the clone when it ends; its destruction is posted to the main thread, which processes no event before the
                // node is destroyed
                std::future<bool> f = std::async(std::launch::async, [gradient, secondContext]() {
                    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
                    ParallelRenderArgsSetter frameArgs( 3., ViewIdx(0), false, true, abortInfo, gradient, 0,
                                                        gradient->getApp()->getTimeLine().get(), NodePtr(), false, false,
                                                        RenderStatsPtr(), FrameOrderRenderPtr(), true /*isFrameRender*/ );
                    ParallelRenderArgsPtr args = gradient->getEffectInstance()->getParallelRenderArgsTLS();

                    if (!args || !args->openGLLease) {
                        return false;
                    }
                    // its OpenGL action takes the context; the frame detaches the clone when it ends
                    OpenGLActionContext action(*args->openGLLease);

                    return action.context() == secondContext;
                });
                if ( f.wait_for( std::chrono::seconds(30) ) != std::future_status::ready ) {
                    ADD_FAILURE() << "the frame render waits for the free context";
                    std::abort(); // the thread can't be stopped
                }
                EXPECT_TRUE( f.get() ) << "the frame render did not take the second context";
                EXPECT_EQ( 1, counter("GLDraw.detach") - detach ) << "the frame render did not detach the clone";
            }
            first.give();
        } // the node is destroyed, and its clone with it
        EXPECT_EQ( counter("GLDraw.attach") - attach, counter("GLDraw.detach") - detach ) << "an attachment was never detached";
        // the destruction posted by the frame render: nothing left to destroy
        QCoreApplication::processEvents();
    }
    // as on quit
    appPTR->getTopLevelInstance()->getProject()->reset(false /*aboutToQuit*/, true /*blocking*/);
}

#define kThreadFetcher "net.natron.test.ThreadFetcher"

// The thread functions of the OFX multi-thread suite of an effect with a plug-in that needs OpenGL upstream run on the
// frame's thread (#1927): one thread function then, told that one thread was launched, and multiThreadNumCPUs() gives
// 1 (#2131: thread functions that wait for each other would never return if they ran one after the other). With an
// upstream plug-in that can use OpenGL (but doesn't need it), the 2 thread functions asked for.
TEST_F(OpenGLRender, ThreadFunctionsWithNeededUpstreamRunOnOneThread)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kThreadFetcher }) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    for (int needed = 0; needed < 2; ++needed) {
        SCOPED_TRACE(needed ? "GLDrawNeeded upstream" : "GLDraw upstream");
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr gradient = nodes.create(needed ? kGLDrawNeeded : kGLDraw);
        NodePtr fetcher = nodes.create(kThreadFetcher);
        ASSERT_TRUE( connect(generator, gradient) );
        ASSERT_TRUE( connect(gradient, fetcher) );
        ASSERT_TRUE( setMode(gradient, 2) );
        NatronTestPlugin::setCounter("ThreadFetcher.calls", 0);
        NatronTestPlugin::setCounter("ThreadFetcher.nThreads", 0);
        NatronTestPlugin::setCounter("ThreadFetcher.numCPUs", 0);
        const RectI window(0, 0, 64, 64);
        ImagePtr image = NatronTestPlugin::renderFrame(fetcher, 1., true, AbortableRenderInfoPtr(), &window);
        ASSERT_TRUE(image) << "the render failed";
        EXPECT_FALSE( printed.hasPersistentMessage(fetcher) );
        if (needed) {
            EXPECT_EQ( 1, counter("ThreadFetcher.numCPUs") );
            EXPECT_EQ( 1, counter("ThreadFetcher.nThreads") ) << "not the number of threads launched";
            EXPECT_EQ( 1, counter("ThreadFetcher.calls") );
        } else {
            EXPECT_LE( 1, counter("ThreadFetcher.numCPUs") );
            EXPECT_EQ( 2, counter("ThreadFetcher.nThreads") );
            EXPECT_EQ( 2, counter("ThreadFetcher.calls") );
        }
        EXPECT_NEAR( (10.5 / 4096.), value(image, 10, 20, 0), kTolerance );
    }
}

// A RotoPaint node renders its strokes with internal nodes (for a solid stroke: a Roto shape and a Merge onto the
// RotoPaint node's input), which are not in the frame's tree: with a plug-in that needs OpenGL on the RotoPaint node's
// input, the Merge, whose input it is, renders its tiles and thread functions on the frame's thread as the nodes of the
// tree do (#2130)
TEST_F(OpenGLRender, RotoPaintInternalNodesWithNeededUpstream)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr needed = nodes.create(kGLDrawNeeded);
    NodePtr rotoPaint = nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( connect(generator, needed) );
    ASSERT_TRUE( connect(needed, rotoPaint) );
    ASSERT_TRUE( setMode(needed, 2) );
    ASSERT_TRUE( rotoPaint->getRotoContext() );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSolid, "Stroke", false);
    ASSERT_TRUE(stroke);
    std::vector<RotoPoint> points;
    for (int i = 0; i <= 50; ++i) {
        points.push_back( RotoPoint(100. + 4. * i, 100., 1., 0.01 * i) );
    }
    stroke->addStroke(points);
    stroke->setStrokeFinished();
    NodePtr merge = stroke->getMergeNode();
    ASSERT_TRUE(merge);
    {
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
        ParallelRenderArgsSetter frameArgs( 1., ViewIdx(0), false, false, abortInfo, rotoPaint, 0,
                                            rotoPaint->getApp()->getTimeLine().get(), NodePtr(), false, false, RenderStatsPtr() );
        ParallelRenderArgsPtr args = rotoPaint->getEffectInstance()->getParallelRenderArgsTLS();
        ASSERT_TRUE(args && args->openGLLease);
        ASSERT_TRUE( args->openGLLease->wanted() ) << "the frame can't render with OpenGL";
        EXPECT_TRUE(args->upstreamNeedsGPU);
        ParallelRenderArgsPtr mergeArgs = merge->getEffectInstance()->getParallelRenderArgsTLS();
        ASSERT_TRUE(mergeArgs);
        EXPECT_TRUE(mergeArgs->upstreamNeedsGPU) << "the internal Merge ignores the plug-in that needs OpenGL upstream";
    }
    // the RotoPaint node renders, its input with OpenGL
    const int glRenders = counter("GLDrawNeeded.glRenders");
    const RectI window(0, 0, 256, 256);
    EXPECT_TRUE( NatronTestPlugin::renderFrame(rotoPaint, 1., true, AbortableRenderInfoPtr(), &window) );
    EXPECT_LE( 1, counter("GLDrawNeeded.glRenders") - glRenders );
    EXPECT_FALSE( printed.hasPersistentMessage(rotoPaint) );
}

// The children of a multi-instance node (the tracks of a tracker of a Natron 1 project, TrackerPM instances) read the
// inputs of their parent: with a plug-in that needs OpenGL there, they render their tiles and thread functions on the
// frame's thread too (#2130)
TEST_F(OpenGLRender, MultiInstanceChildrenWithNeededUpstream)
{
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_TRACKERPM }, "openfx-misc") ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr needed = nodes.create(kGLDrawNeeded);
    ASSERT_TRUE( connect(generator, needed) );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    // TrackerPM is obsolete: not offered to the users, but created as in TrackMarkerPM
    const auto createTrackerPM = [&app](const std::string& parentName) {
        CreateNodeArgs args( PLUGINID_OFX_TRACKERPM, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        if ( !parentName.empty() ) {
            args.setProperty<std::string>(kCreateNodeArgsPropMultiInstanceParentName, parentName);
        }

        return app->createNode(args);
    };
    NodePtr tracker = nodes.add( createTrackerPM( std::string() ) );
    ASSERT_TRUE(tracker);
    ASSERT_TRUE( tracker->isMultiInstance() );
    ASSERT_TRUE( connect(needed, tracker) );
    NodePtr child = nodes.add( createTrackerPM( tracker->getScriptName() ) );
    ASSERT_TRUE(child);
    ASSERT_EQ( tracker, child->getParentMultiInstance() );
    ASSERT_EQ( needed, child->getInput(0) ) << "the child does not read the input of its parent";

    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameArgs( 1., ViewIdx(0), false, false, abortInfo, tracker, 0,
                                        app->getTimeLine().get(), NodePtr(), true /*isAnalysis*/, false, RenderStatsPtr() );
    ParallelRenderArgsPtr args = tracker->getEffectInstance()->getParallelRenderArgsTLS();
    ASSERT_TRUE(args && args->openGLLease);
    ASSERT_TRUE( args->openGLLease->wanted() ) << "the frame can't render with OpenGL";
    EXPECT_TRUE(args->upstreamNeedsGPU);
    ParallelRenderArgsPtr childFrameArgs = child->getEffectInstance()->getParallelRenderArgsTLS();
    ASSERT_TRUE(childFrameArgs);
    EXPECT_TRUE(childFrameArgs->upstreamNeedsGPU) << "the child ignores the plug-in that needs OpenGL upstream";
}

namespace {
// Two contexts of one device, for the lifetime of the object
class TwoContexts
{
public:
    TwoContexts()
        : _pool( *appPTR->getGPUContextPool() )
        , _devices( _pool.devices() )
        , _max( appPTR->getCurrentSettings()->getMaxOpenGLContexts() )
    {
        if ( !_devices.empty() ) {
            _pool.setDevices(std::vector<int>( 1, _devices.front() ), 2);
        }
    }

    ~TwoContexts() { _pool.setDevices(_devices, _max); }

    TwoContexts(const TwoContexts&) = delete;
    TwoContexts& operator=(const TwoContexts&) = delete;

    bool ok() const { return !_devices.empty(); }

private:
    GPUContextPool& _pool;
    std::vector<int> _devices;
    int _max;
};

// A GLDraw node (in mode 2) whose main instance is attached to one context and a render clone to the other (as in
// DeferredCloneDestroyedWithItsNode), in mode 0 and with both contexts held (first, second) at the end
void
attachToBothContexts(const NodePtr& gradient,
                     HeldContext& first,
                     HeldContext& second,
                     int attach)
{
    ASSERT_TRUE( first.context() && second.context() );
    ASSERT_NE( first.context(), second.context() );
    first.give();
    ASSERT_TRUE( NatronTestPlugin::renderFrame(gradient, 1.) );
    ASSERT_NE( nullptr, first.take() );
    // another mode: not the cached image
    ASSERT_TRUE( setMode(gradient, 0) );
    second.give();
    ASSERT_TRUE( NatronTestPlugin::renderFrame(gradient, 2.) );
    ASSERT_NE( nullptr, second.take() );
    ASSERT_EQ( 2, counter("GLDraw.attach") - attach ) << "no render clone attached to the second context";
}

// runs f on another thread, and fails (and aborts: the thread can't be stopped) if it doesn't return in 30 s
template <typename F>
void
runOnAnotherThread(F f,
                   const char* what)
{
    std::future<void> done = std::async(std::launch::async, f);
    if ( done.wait_for( std::chrono::seconds(30) ) != std::future_status::ready ) {
        ADD_FAILURE() << what << " did not return";
        std::abort();
    }
    done.get();
}

// runs f on this thread (the main one: the effects are destroyed there), and fails and aborts if it doesn't return in
// 30 s (a deadlock: f can't be stopped)
template <typename F>
void
runWithWatchdog(F f,
                const char* what)
{
    std::mutex mutex;
    std::condition_variable doneCond;
    bool done = false;
    std::thread watchdog([&]() {
        std::unique_lock<std::mutex> k(mutex);
        if ( !doneCond.wait_for( k, std::chrono::seconds(30), [&done]() { return done; } ) ) {
            std::cerr << "[  FAILED  ] " << what << " did not return" << std::endl;
            std::abort();
        }
    });
    f();
    {
        std::lock_guard<std::mutex> k(mutex);
        done = true;
    }
    doneCond.notify_all();
    watchdog.join();
}
} // anon namespace

// The last reference to an effect drops on a render thread that holds another context than those of the effect and of
// its render clones, after its node was deleted. A thread that holds a context waits for no other one, so the clone
// could not be detached there (and its OpenGL resources leaked until quit): the effect is destroyed later, on the
// main thread, which detaches the clone (#2133). The calls queued to it before are dropped, as its destructor does.
TEST_F(OpenGLRender, LastReferenceDroppedOnAnotherContextsThread)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    TwoContexts contexts;
    ASSERT_TRUE( contexts.ok() );
    const int attach = counter("GLDraw.attach");
    const int detach = counter("GLDraw.detach");
    {
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr gradient = NatronTest::createNode(kGLDraw);
        ASSERT_TRUE(gradient);
        ASSERT_TRUE( connect(generator, gradient) );
        ASSERT_TRUE( setMode(gradient, 2) );
        HeldContext first, second;
        ASSERT_NO_FATAL_FAILURE( attachToBothContexts(gradient, first, second, attach) );
        // the node is deleted while a render thread holds its effect: its main instance is detached (Node::deactivate)
        EffectInstancePtr effect = gradient->getEffectInstance();
        gradient->destroyNode(true, false);
        gradient.reset();
        EXPECT_EQ( 1, counter("GLDraw.detach") - detach );
        // a call queued to the effect before its last reference drops (as a parameter set by another thread posts its
        // changes, KnobHolder::endChanges()): it must not run once the effect is waiting for its destruction, its node gone
        bool queuedCallRan = false;
        QMetaObject::invokeMethod( effect.get(), [&queuedCallRan]() {
            queuedCallRan = true;
        }, Qt::QueuedConnection );
        // that thread holds the first context (the second is held by another frame) when the last reference drops
        first.give();
        runOnAnotherThread([&effect]() {
            HeldContext held;
            OFX::Host::OpenGL::Context* context = held.context();
            if (!context) {
                ADD_FAILURE() << "no context for the render thread";

                return;
            }
            OFX::Host::OpenGL::CurrentContext current(*context);
            EXPECT_TRUE( current.ok() );
            effect.reset();
        }, "dropping the last reference to the effect");
        // the clone's context is free: the main thread can detach it
        second.give();
        QCoreApplication::processEvents();
        EXPECT_FALSE(queuedCallRan) << "a call queued to the effect ran after its last reference dropped";
    }
    EXPECT_EQ( counter("GLDraw.attach") - attach, counter("GLDraw.detach") - detach ) << "an attachment was never detached";
}

namespace {
// the main instance of the clone of NestedDestroyKeepsTheMainInstance, and whether it was kept when the destruction
// of its clone dropped the last reference to it
EffectInstancePtr gNestedMain;
std::weak_ptr<EffectInstance> gNestedMainWeak;
bool gNestedMainKept = false;

// the kOfxActionDestroyInstance of the clone: what a dialog opened there could do, run the event loop, which runs a
// destroyDetached() posted by another render, and in which the user deletes the node
void
destroyDetachedAgainAndDropTheMainInstance()
{
    appPTR->getGPUContextPool()->destroyDetached();
    gNestedMain.reset();
    gNestedMainKept = !gNestedMainWeak.expired();
}
} // anon namespace

// A render clone detached by a frame render on its context is destroyed by GPUContextPool::destroyDetached(). If its
// kOfxActionDestroyInstance opens a dialog, the event loop may run destroyDetached() again, and the user may delete
// the node: its main instance waited for its clone, which this very thread destroys (a deadlock), or was destroyed
// before it, though they share its parameters (#1801). It is kept until its clones are destroyed (#2133).
TEST_F(OpenGLRender, NestedDestroyKeepsTheMainInstance)
{
    if ( !canRunTest() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    TwoContexts contexts;
    ASSERT_TRUE( contexts.ok() );
    const int attach = counter("GLDraw.attach");
    const int detach = counter("GLDraw.detach");
    {
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr gradient = NatronTest::createNode(kGLDraw);
        ASSERT_TRUE(gradient);
        ASSERT_TRUE( connect(generator, gradient) );
        ASSERT_TRUE( setMode(gradient, 2) );
        HeldContext first, second;
        ASSERT_NO_FATAL_FAILURE( attachToBothContexts(gradient, first, second, attach) );
        // a parameter change: the clone is deferred, then the node is deleted (its effect kept by the test)
        ASSERT_TRUE( setMode(gradient, 2) );
        gNestedMain = gradient->getEffectInstance();
        gNestedMainWeak = gNestedMain;
        gradient->destroyNode(true, false);
        gradient.reset();
        // a frame render takes the second context in its OpenGL action, and detaches the clone when it ends, for
        // destroyDetached()
        second.give();
        runOnAnotherThread([]() {
            AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
            OpenGLFrameLease lease(true, true /*isFrameRender*/, abortInfo);
            OpenGLActionContext action(lease);
            EXPECT_NE( nullptr, action.context() );
        }, "the frame render");
        EXPECT_EQ( 2, counter("GLDraw.detach") - detach ) << "the frame render did not detach the clone";
        first.give();
        // destroyDetached() on the main thread, as the posted one (a watchdog sees a deadlock), with the dialog in the
        // clone's destruction
        gNestedMainKept = false;
        ASSERT_TRUE( NatronTestPlugin::setGLDrawDestroyHook(&destroyDetachedAgainAndDropTheMainInstance) );
        runWithWatchdog([]() {
            appPTR->getGPUContextPool()->destroyDetached();
        }, "destroyDetached() with a nested destroyDetached()");
        NatronTestPlugin::setGLDrawDestroyHook(nullptr);
        EXPECT_TRUE(gNestedMainKept) << "the main instance was destroyed before its clone";
        EXPECT_TRUE( gNestedMainWeak.expired() ) << "the main instance was not destroyed after its clone";
        gNestedMain.reset();
        QCoreApplication::processEvents();
    }
    EXPECT_EQ( counter("GLDraw.attach") - attach, counter("GLDraw.detach") - detach ) << "an attachment was never detached";
}

// At Python exit (sys.exit() or natron.quit() in NatronRenderer -t), AppManager::cleanUpAtPythonExit() unloads the OFX
// plug-ins. An effect whose destruction was deferred to the main thread (its last reference dropped on a thread that
// holds an OpenGL context), and that no event loop destroyed since, is destroyed first, while its plug-in is loaded: it
// was destroyed by ~AppManager(), in the destroy action of an unloaded plug-in (a crash at exit, #2133). The test
// unloads the plug-ins, so it runs alone, in the ctest test TestsOpenGLAtExit (NATRON_TESTS_UNLOAD_PLUGINS=1).
TEST(OpenGLRenderAtExit, DeferredEffectDestroyedBeforeThePluginsAreUnloaded)
{
    if ( !qEnvironmentVariableIsSet("NATRON_TESTS_UNLOAD_PLUGINS") ) {
        // (not a skip: TestsOpenGLSoftware fails on any skip)
        std::cout << "note: it unloads the plug-ins: it runs in the ctest test TestsOpenGLAtExit" << std::endl;

        return;
    }
    if ( !canRunTest() ) {
        return;
    }
    const int attach = counter("GLDraw.attach");
    const int detach = counter("GLDraw.detach");
    {
        NatronTest::ScopedOpenGLRendering enabler;
        TwoContexts contexts;
        ASSERT_TRUE( contexts.ok() );
        NatronTest::NodeScope nodes;
        NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        NodePtr gradient = NatronTest::createNode(kGLDraw);
        ASSERT_TRUE(gradient);
        ASSERT_TRUE( connect(generator, gradient) );
        ASSERT_TRUE( setMode(gradient, 2) );
        HeldContext first, second;
        ASSERT_NO_FATAL_FAILURE( attachToBothContexts(gradient, first, second, attach) );
        // the node is deleted, and the last reference to its effect drops on a render thread that holds a context
        EffectInstancePtr effect = gradient->getEffectInstance();
        gradient->destroyNode(true, false);
        gradient.reset();
        first.give();
        runOnAnotherThread([&effect]() {
            HeldContext held;
            OFX::Host::OpenGL::Context* context = held.context();
            if (!context) {
                ADD_FAILURE() << "no context for the render thread";

                return;
            }
            OFX::Host::OpenGL::CurrentContext current(*context);
            effect.reset();
        }, "dropping the last reference to the effect");
        second.give();
    }
    // no event loop ran: the effect waits for destroyDetached(), its render clone still attached
    ASSERT_EQ( 1, (counter("GLDraw.attach") - attach) - (counter("GLDraw.detach") - detach) );
    appPTR->cleanUpAtPythonExit();
    EXPECT_TRUE( appPTR->areOFXPluginsUnloaded() );
    EXPECT_EQ( counter("GLDraw.attach") - attach, counter("GLDraw.detach") - detach )
        << "the effect was not destroyed before the plug-ins were unloaded";
}
