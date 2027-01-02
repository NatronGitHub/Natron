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

// A plug-in that returns kOfxStatGPURenderFailed (formerly kOfxStatGLRenderFailed) from an OpenGL render
// is rendered again on the CPU: "If a plug-in returns kOfxStatGLRenderFailed, the host should retry the
// render with OpenGL rendering disabled" (ofxGPURender.h, #1359). A plug-in that can't render on the
// CPU (kOfxImageEffectPropCPURenderSupported "false") gets an error instead.
// The same for kOfxStatErrMemory, which a plug-in returns when it can't load an input texture ("The plug-in
// should abort the GL render and return kOfxStatErrMemory, after which the host can decide to retry the
// operation with CPU based processing", clipLoadTexture), and for an input that can't be loaded into a
// texture, whatever the plug-in returns (#1945). Out of memory, the contexts give back the textures they keep idle for
// later renders, as the GPU APIs give back their idle device memory.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <ofxhOpenGLContext.h>
#include <ofxhOpenGLTexture.h>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>

#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// OpenGL first: without a usable OpenGL renderer at startup, the plug-in scan doesn't offer the plug-ins that can't
// render on the CPU (HostSupport's ImageEffect::canRenderOnHost()), and the test is skipped rather than failed
bool
canRunTest(const char* pluginID)
{
    return NatronTest::requireOpenGLRendering() &&
           NatronTestPlugin::requireTestPlugins({ pluginID, kNatronTestPluginGenerator });
}

// The counters of an OpenGL test plug-in, read before and after a render.
struct GLCounters
{
    explicit GLCounters(const std::string& id)
        : id(id)
        , glRenders( NatronTestPlugin::counter(id + ".glRenders") )
        , cpuRenders( NatronTestPlugin::counter(id + ".cpuRenders") )
        , textureOK( NatronTestPlugin::counter(id + ".textureOK") )
        , textureErrMemory( NatronTestPlugin::counter(id + ".textureErrMemory") )
        , textureFailed( NatronTestPlugin::counter(id + ".textureFailed") )
    {
    }

    // the increments since construction
    int glRendersSince() const { return NatronTestPlugin::counter(id + ".glRenders") - glRenders; }
    int cpuRendersSince() const { return NatronTestPlugin::counter(id + ".cpuRenders") - cpuRenders; }
    int textureOKSince() const { return NatronTestPlugin::counter(id + ".textureOK") - textureOK; }
    int textureErrMemorySince() const { return NatronTestPlugin::counter(id + ".textureErrMemory") - textureErrMemory; }
    int textureFailedSince() const { return NatronTestPlugin::counter(id + ".textureFailed") - textureFailed; }

    const std::string id;
    const int glRenders, cpuRenders, textureOK, textureErrMemory, textureFailed;
};

// A new node of pluginID, with a net.natron.test.Generator connected to its input, both destroyed with nodes;
// null if they could not be created and connected. wide sets the generator's region of definition to
// (0, 0, 2^17, 1), wider than any GL_MAX_TEXTURE_SIZE.
NodePtr
createGraph(NatronTest::NodeScope& nodes,
            const char* pluginID,
            bool wide)
{
    const NodePtr source = nodes.create(kNatronTestPluginGenerator);
    const NodePtr node = nodes.create(pluginID);

    if ( !source || !node || !node->getApp()->getProject()->connectNodes(0, source, node) ) {
        return NodePtr();
    }
    if (wide) {
        KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( source->getKnobByName("wide") );
        if (!knob) {
            return NodePtr();
        }
        knob->setValue(true);
    }

    return node;
}

// true if image is a RAM image whose pixel (0, 0) is 1 in all components: the CPU render of the test
// plug-ins, not the black frame of their OpenGL render
bool
isCPURender(const ImagePtr& image)
{
    if ( !image || (image->getStorageMode() != eStorageModeRAM) || !image->getBounds().contains(0, 0) ) {
        return false;
    }
    Image::ReadAccess acc( image.get() );
    const float* p = (const float*)acc.pixelAt(0, 0);

    return p && (p[0] == 1.f) && (p[1] == 1.f) && (p[2] == 1.f) && (p[3] == 1.f);
}
}
// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest)
class OpenGLRenderFailed
    : public NatronTestPlugin::NoImageLeftTest
{
};


TEST_F(OpenGLRenderFailed, RetriedOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGPURenderFailed) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGPURenderFailed, false);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, node->getCurrentOpenGLRenderSupport() );

    const int glRenders = NatronTestPlugin::counter("GPURenderFailed.glRenders");
    const int cpuRenders = NatronTestPlugin::counter("GPURenderFailed.cpuRenders");
    const NatronTest::ScopedGPURenderLog log;
    testing::internal::CaptureStderr();
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    const std::string err = testing::internal::GetCapturedStderr();
    // NATRON_GPU_RENDER_LOG=1 says so, and what renders next
    EXPECT_NE( std::string::npos, err.find("OpenGL render failed: " + node->getScriptName_mt_safe() + " frame 1, next: CPU\n") ) << err;
    EXPECT_EQ( std::string::npos, err.find("OpenGL render: ") ) << err;
    // the OpenGL render was tried, and failed
    EXPECT_EQ( glRenders + 1, NatronTestPlugin::counter("GPURenderFailed.glRenders") );
    // then the frame was rendered on the CPU
    EXPECT_TRUE( bool(image) ) << "the render failed instead of being retried on the CPU";
    EXPECT_EQ( cpuRenders + 1, NatronTestPlugin::counter("GPURenderFailed.cpuRenders") );
    if (image) {
        EXPECT_EQ( eStorageModeRAM, image->getStorageMode() );
    }
}

TEST_F(OpenGLRenderFailed, NoCPURenderIsAnError)
{
    if ( !canRunTest(kNatronTestPluginGPUOnlyRenderFailed) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGPUOnlyRenderFailed, false);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );

    const int glRenders = NatronTestPlugin::counter("GPUOnlyRenderFailed.glRenders");
    const int cpuRenders = NatronTestPlugin::counter("GPUOnlyRenderFailed.cpuRenders");
    const NatronTest::ScopedGPURenderLog log;
    testing::internal::CaptureStderr();
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    const std::string err = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, err.find("OpenGL render failed: " + node->getScriptName_mt_safe() +
                                           " frame 1, next: none (this plug-in cannot render on the CPU)\n") ) << err;
    EXPECT_EQ( glRenders + 1, NatronTestPlugin::counter("GPUOnlyRenderFailed.glRenders") );
    // never on the CPU (the user is told why in a persistent message, which is only printed in background
    // mode)
    EXPECT_EQ( cpuRenders, NatronTestPlugin::counter("GPUOnlyRenderFailed.cpuRenders") );
}

// kOfxStatFailed from the OpenGL render, which doesn't ask for another render: the frame isn't rendered on the CPU, and
// the line of NATRON_GPU_RENDER_LOG=1 doesn't say that the plug-in can't. If the render is aborted during the OpenGL render,
// which then returns the same error, no line is printed.
TEST_F(OpenGLRenderFailed, StatFailedIsLogged)
{
    if ( !canRunTest(kNatronTestPluginGPURenderFailed) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGPURenderFailed, false);
    ASSERT_TRUE( bool(node) );
    struct StatFailed
    {
        StatFailed() { NatronTestPlugin::setCounter("GPURenderFailed.statFailed", 1); }
        ~StatFailed() { NatronTestPlugin::setCounter("GPURenderFailed.statFailed", 0); }
    } statFailed;

    const int glRenders = NatronTestPlugin::counter("GPURenderFailed.glRenders");
    const int cpuRenders = NatronTestPlugin::counter("GPURenderFailed.cpuRenders");
    const NatronTest::ScopedGPURenderLog log;
    testing::internal::CaptureStderr();
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    std::string err = testing::internal::GetCapturedStderr();
    const std::string line = "OpenGL render failed: " + node->getScriptName_mt_safe() + " frame 1, next: none (the plug-in failed)\n";
    EXPECT_NE( std::string::npos, err.find(line) ) << err;
    EXPECT_EQ( err.find("OpenGL render failed: "), err.rfind("OpenGL render failed: ") ) << err;
    EXPECT_EQ( glRenders + 1, NatronTestPlugin::counter("GPURenderFailed.glRenders") );
    EXPECT_EQ( cpuRenders, NatronTestPlugin::counter("GPURenderFailed.cpuRenders") );

    // the OpenGL render of frame 2 waits until it is aborted
    NatronTestPlugin::setCounter("GPURenderFailed.statFailed", 2);
    const int abortSeen = NatronTestPlugin::counter("GPURenderFailed.abortSeen");
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
    testing::internal::CaptureStderr();
    {
        NatronTest::JoiningThread abortInRender([&]() {
            const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while ( (NatronTestPlugin::counter("GPURenderFailed.glRenders") < glRenders + 2) &&
                    (std::chrono::steady_clock::now() < deadline) ) {
                std::this_thread::sleep_for( std::chrono::milliseconds(1) );
            }
            abortInfo->setAborted();
        });
        EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 2., true, abortInfo) ) );
    }
    err = testing::internal::GetCapturedStderr();
    EXPECT_EQ( glRenders + 2, NatronTestPlugin::counter("GPURenderFailed.glRenders") );
    EXPECT_EQ( abortSeen + 1, NatronTestPlugin::counter("GPURenderFailed.abortSeen") ) << "not aborted in the OpenGL render";
    EXPECT_EQ( std::string::npos, err.find("OpenGL render failed: ") ) << err;
}

// kOfxStatErrMemory from the OpenGL render: the frame is rendered again on the CPU.
TEST_F(OpenGLRenderFailed, ErrMemoryRetriedOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLErrMemory) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGLErrMemory, false);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, node->getCurrentOpenGLRenderSupport() );

    const GLCounters counters("GLErrMemory");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_EQ( 1, counters.glRendersSince() );
    EXPECT_EQ( 1, counters.cpuRendersSince() ) << "the render was not retried on the CPU";
    EXPECT_TRUE( isCPURender(image) );
}

namespace {
// The OpenGL contexts that can be acquired now (all of them when no render runs), each with a texture of kIdleBounds
// given back to its pool of idle textures (a size that no render of these tests has), released when the object goes
class ContextsWithAnIdleTexture
{
public:
    ContextsWithAnIdleTexture()
        : _pool( *appPTR->getGPUContextPool() )
    {
        for (;;) {
            Held held;
            held.key.reset(new char);
            held.context = _pool.acquire(held.key.get(), &held.device, false);
            if (!held.context) {
                break;
            }
            {
                OFX::Host::OpenGL::CurrentContext current(*held.context);
                if ( current.ok() ) {
                    OFX::Host::OpenGL::Texture texture(*held.context, kIdleBounds, OFX::Host::OpenGL::PixelDepth::Float,
                                                       OFX::Host::OpenGL::Components::RGBA);
                }
            }
            held.textures = textures(*held.context);
            _held.push_back( std::move(held) );
        }
    }

    ~ContextsWithAnIdleTexture()
    {
        release();
    }

    ContextsWithAnIdleTexture(const ContextsWithAnIdleTexture&) = delete;
    ContextsWithAnIdleTexture& operator=(const ContextsWithAnIdleTexture&) = delete;

    /// gives the contexts back (a render can take them)
    void release()
    {
        for (Held& held : _held) {
            if (held.key) {
                _pool.release(held.key.get(), held.device);
                held.key.reset();
            }
        }
    }

    std::vector<OFX::Host::OpenGL::Context*> contexts() const
    {
        std::vector<OFX::Host::OpenGL::Context*> ret;
        for (const Held& held : _held) {
            ret.push_back(held.context);
        }

        return ret;
    }

    /// the contexts that made or reused a texture since the object was made (those of the renders since then), with
    /// the others()
    std::vector<OFX::Host::OpenGL::Context*> used() const
    {
        return select(true);
    }

    std::vector<OFX::Host::OpenGL::Context*> others() const
    {
        return select(false);
    }

    /// whether a new texture of kIdleBounds on context takes an idle one (its pool kept the one given back), on a
    /// context that no thread holds
    static bool reusesAnIdleTexture(OFX::Host::OpenGL::Context& context)
    {
        OFX::Host::OpenGL::CurrentContext current(context);
        if ( !current.ok() ) {
            return false;
        }
        const long long reuses = context.texturePoolStats().reuses;
        OFX::Host::OpenGL::Texture texture(context, kIdleBounds, OFX::Host::OpenGL::PixelDepth::Float,
                                           OFX::Host::OpenGL::Components::RGBA);

        return context.texturePoolStats().reuses > reuses;
    }

private:
    static constexpr OfxRectI kIdleBounds = {0, 0, 61, 67};
    struct Held
    {
        std::unique_ptr<char> key;
        OFX::Host::OpenGL::Context* context = nullptr;
        int device = -1;
        long long textures = 0; ///< textures(context) when the object was made
    };

    /// the textures made or reused on context so far (read when no render uses it)
    static long long textures(const OFX::Host::OpenGL::Context& context)
    {
        const OFX::Host::GPUBufferPoolStats stats = context.texturePoolStats();

        return stats.allocations + stats.reuses;
    }

    std::vector<OFX::Host::OpenGL::Context*> select(bool used) const
    {
        std::vector<OFX::Host::OpenGL::Context*> ret;
        for (const Held& held : _held) {
            if ( (textures(*held.context) > held.textures) == used ) {
                ret.push_back(held.context);
            }
        }

        return ret;
    }

    GPUContextPool& _pool;
    std::vector<Held> _held;
};
} // anon namespace

// kOfxStatErrMemory from the OpenGL render (the plug-in ran out of OpenGL memory): the textures that the render's
// context keeps idle, the render's own output included, are given back at once, before the CPU render ("the host may
// choose to free resources on the GPU", ofxGPURender.h); the other contexts keep theirs
TEST_F(OpenGLRenderFailed, ErrMemoryGivesBackTheIdleTextures)
{
    if ( !canRunTest(kNatronTestPluginGLErrMemory) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGLErrMemory, false);
    ASSERT_TRUE( bool(node) );

    ContextsWithAnIdleTexture idle;
    ASSERT_FALSE( idle.contexts().empty() );
    for (OFX::Host::OpenGL::Context* context : idle.contexts()) {
        EXPECT_GE(context->texturePoolStats().idle, 1);
    }
    idle.release();
    const GLCounters counters("GLErrMemory");
    EXPECT_TRUE( isCPURender( NatronTestPlugin::renderFrame(node, 1.) ) );
    ASSERT_EQ( 1, counters.glRendersSince() );
    const std::vector<OFX::Host::OpenGL::Context*> used = idle.used();
    ASSERT_EQ( 1u, used.size() ) << "the render didn't run on one of the contexts";
    // (read with no render on it) its idle textures, those of the render that ran out of memory included
    EXPECT_EQ( 0, used[0]->texturePoolStats().idle ) << "the render's context kept idle textures";
    EXPECT_FALSE( ContextsWithAnIdleTexture::reusesAnIdleTexture(*used[0]) ) << "an idle texture was kept";
    for (OFX::Host::OpenGL::Context* context : idle.others()) {
        EXPECT_TRUE( ContextsWithAnIdleTexture::reusesAnIdleTexture(*context) ) << "another context's idle texture was deleted";
    }
}

// kOfxStatErrMemory from the OpenGL render of a plug-in that can't render on the CPU: the render fails.
TEST_F(OpenGLRenderFailed, ErrMemoryNoCPURenderIsAnError)
{
    if ( !canRunTest(kNatronTestPluginGLOnlyErrMemory) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGLOnlyErrMemory, false);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );

    const GLCounters counters("GLOnlyErrMemory");
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    EXPECT_EQ( 1, counters.glRendersSince() );
    // (the user is told why in a persistent message, which is only printed in background mode)
    EXPECT_EQ( 0, counters.cpuRendersSince() );
}

// An input too large for a texture, asked for in getRegionsOfInterest: Natron can't load it before the OpenGL
// render, and renders the frame on the CPU, instead of giving the plug-in no texture or a broken one (which made
// it render a black frame).
TEST_F(OpenGLRenderFailed, InputTextureFailedRetriedOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLTextureFailed) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGLTextureFailed, true);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, node->getCurrentOpenGLRenderSupport() );

    ContextsWithAnIdleTexture idle;
    ASSERT_FALSE( idle.contexts().empty() );
    idle.release();
    const GLCounters counters("GLTextureFailed");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_EQ( 0, counters.textureOKSince() ) << "the plug-in got a texture of an input larger than GL_MAX_TEXTURE_SIZE";
    // its clipLoadTexture gave kOfxStatErrMemory (NatronGitHub/openfx#430)
    EXPECT_EQ( 0, counters.textureFailedSince() );
    EXPECT_EQ( 1, counters.textureErrMemorySince() );
    EXPECT_EQ( 1, counters.cpuRendersSince() ) << "the render was not retried on the CPU";
    EXPECT_TRUE( isCPURender(image) ) << "black frame";
    // the plug-in went on and returned kOfxStatOK, but its input ran out of OpenGL memory: the render's context gave
    // back its idle textures, its output's included, as for a render that returns kOfxStatErrMemory
    const std::vector<OFX::Host::OpenGL::Context*> used = idle.used();
    ASSERT_EQ( 1u, used.size() ) << "the render didn't run on one of the contexts";
    EXPECT_EQ( 0, used[0]->texturePoolStats().idle ) << "the render's context kept idle textures";
}

// The same, with the input region asked for in the OpenGL render only (clipLoadTexture's bounds), so that Natron
// renders the input during the action: clipLoadTexture fails with kOfxStatErrMemory (openfx HostSupport's
// RenderSession: a texture larger than GL_MAX_TEXTURE_SIZE is out of OpenGL memory, NatronGitHub/openfx#430), and the
// frame is rendered again on the CPU, although the plug-in ignores the failure and returns kOfxStatOK.
TEST_F(OpenGLRenderFailed, InputTextureFailedInRenderRetriedOnTheCPU)
{
    if ( !canRunTest(kNatronTestPluginGLTextureFailedInRender) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGLTextureFailedInRender, true);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportYes, node->getCurrentOpenGLRenderSupport() );

    ContextsWithAnIdleTexture idle;
    ASSERT_FALSE( idle.contexts().empty() );
    idle.release();
    const GLCounters counters("GLTextureFailedInRender");
    ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    EXPECT_EQ( 1, counters.glRendersSince() );
    EXPECT_EQ( 0, counters.textureOKSince() ) << "the plug-in got a texture of an input larger than GL_MAX_TEXTURE_SIZE";
    // the clipLoadTexture of the OpenGL render failed ("kOfxStatErrMemory - not enough OpenGL memory was available for
    // the effect to load the texture", ofxGPURender.h: the input is larger than GL_MAX_TEXTURE_SIZE)
    EXPECT_EQ( 0, counters.textureFailedSince() );
    EXPECT_EQ( 1, counters.textureErrMemorySince() );
    EXPECT_EQ( 1, counters.cpuRendersSince() ) << "the render was not retried on the CPU";
    EXPECT_TRUE( isCPURender(image) ) << "black frame";
    // the input texture of the action ran out of OpenGL memory: the render's context gave back its idle textures
    const std::vector<OFX::Host::OpenGL::Context*> used = idle.used();
    ASSERT_EQ( 1u, used.size() ) << "the render didn't run on one of the contexts";
    EXPECT_EQ( 0, used[0]->texturePoolStats().idle ) << "the render's context kept idle textures";
}

// An input too large for a texture, for a plug-in that can't render on the CPU: the render fails.
TEST_F(OpenGLRenderFailed, InputTextureFailedNoCPURenderIsAnError)
{
    if ( !canRunTest(kNatronTestPluginGLOnlyTextureFailed) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler;
    ASSERT_TRUE( enabler.isEnabled() );
    NatronTest::NodeScope nodes;
    const NodePtr node = createGraph(nodes, kNatronTestPluginGLOnlyTextureFailed, true);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );

    const GLCounters counters("GLOnlyTextureFailed");
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    EXPECT_EQ( 0, counters.textureOKSince() );
    // (the user is told why in a persistent message, which is only printed in background mode)
    EXPECT_EQ( 0, counters.cpuRendersSince() );
}
