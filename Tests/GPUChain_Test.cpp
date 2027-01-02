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

// Functional tests of the chains of OpenGL renders (Engine/GPUChain.h): between two connected nodes that render with
// OpenGL, the image stays on the GPU. Each test renders a small graph of net.natron.test.GLChain nodes
// (Tests/OfxTestPlugin/NatronTestPluginGLChain.cpp) on a render thread, as the frames of the viewer and of a render on
// disk, and checks what NATRON_GPU_RENDER_LOG=1 prints: the number of images copied to the GPU and back, and why an image
// was copied to RAM. Counters, never times. The pixels are compared with those of the same graph without the chains (the
// hidden setting "chainGPURenders"), where every node reads its output back and uploads its inputs.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <future>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <ofxNatron.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/RectI.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

#define kGLChain "net.natron.test.GLChain"
#define kGLChainHalf "net.natron.test.GLChainHalf"
#define kGLChainNeeded "net.natron.test.GLChainNeeded"
#define kGLChainHost "net.natron.test.GLChainHost"
#define kGLChainNoTiles "net.natron.test.GLChainNoTiles"

namespace {
bool
canRunTest()
{
    // OpenGL first: the plug-in scan doesn't offer GLChainNeeded without a usable OpenGL renderer at startup
    return NatronTest::requireOpenGLRendering() &&
           NatronTestPlugin::requireTestPlugins({ kGLChain, kGLChainHalf, kGLChainNeeded, kGLChainHost, kGLChainNoTiles, kNatronTestPluginGenerator });
}

// sets the integer, boolean, double, choice or string parameter name
template <typename KNOB, typename VALUE>
void
set(const NodePtr& node,
    const std::string& name,
    const VALUE& value)
{
    std::shared_ptr<KNOB> knob = std::dynamic_pointer_cast<KNOB>( node->getKnobByName(name) );
    ASSERT_TRUE(knob) << node->getScriptName_mt_safe() << " has no parameter " << name;
    knob->setValue(value);
}

void
set(const NodePtr& node,
    const std::string& name,
    int value)
{
    set<KnobInt>(node, name, value);
}

void
forceCaching(const NodePtr& node)
{
    set<KnobBool>(node, "forceCaching", true);
}

void
connect(const NodePtr& input,
        const NodePtr& output,
        const char* name = "Source")
{
    const int inputNb = NatronTest::inputNamed(output, name);
    ASSERT_NE(-1, inputNb) << "no input " << name;
    ASSERT_TRUE( output->connectInput(input, inputNb) );
}

// the setting "chainGPURenders", for the lifetime of the object
class ScopedChains
{
public:
    explicit ScopedChains(bool on)
        : _knob( std::dynamic_pointer_cast<KnobBool>( appPTR->getCurrentSettings()->getKnobByName("chainGPURenders") ) )
    {
        EXPECT_TRUE( _knob && _knob->getValue() ) << "the chains are not on by default";
        if (_knob) {
            _knob->setValue(on);
        }
    }

    ScopedChains(const ScopedChains&) = delete;
    ScopedChains& operator=(const ScopedChains&) = delete;

    ~ScopedChains()
    {
        if (_knob) {
            _knob->setValue(true);
        }
    }

private:
    KnobBoolPtr _knob;
};

// the budget of the images kept on a device, for the lifetime of the object
class ScopedBudget
{
public:
    explicit ScopedBudget(std::int64_t bytes) { appPTR->getGPUContextPool()->setKeptImagesBudgetForTests(bytes); }

    ~ScopedBudget() { appPTR->getGPUContextPool()->setKeptImagesBudgetForTests(-1); }

    ScopedBudget(const ScopedBudget&) = delete;
    ScopedBudget& operator=(const ScopedBudget&) = delete;
};

// the value of "name=" in a line of the log, "" if it isn't there
std::string
field(const std::string& line,
      const std::string& name)
{
    const std::size_t pos = line.find(" " + name + "=");
    if (pos == std::string::npos) {
        return std::string();
    }
    const std::size_t start = pos + name.size() + 2;

    return line.substr(start, line.find(' ', start) - start);
}

struct Transfers
{
    int uploads = 0, readbacks = 0, reused = 0, kept = 0, copies = 0;
};

void
add(const std::string& line,
    Transfers& t)
{
    const auto value = [&line](const char* name) { return std::atoi( field(line, name).c_str() ); };
    t.uploads += value("uploads");
    t.readbacks += value("readbacks");
    t.reused += value("reused");
    t.kept += value("kept");
    t.copies += value("copies");
}

// what a render printed
struct Log
{
    std::string text;
    Transfers total;          // the "total" lines: what the OpenGL actions copied
    Transfers nodes;          // the sum of the lines of the nodes
    int nTotals = 0;          // one per frame with OpenGL actions
    int late = 0;             // the images copied to RAM after the render that made them
    std::vector<std::pair<std::string, std::string>> broken; // "producer -> consumer", reason

    explicit Log( const std::string& err = std::string() )
        : text(err)
    {
        std::istringstream lines(err);
        std::string line;
        while ( std::getline(lines, line) ) {
            const std::string broke = "GPU chain broken: ";
            if (line.compare(0, broke.size(), broke) == 0) {
                broken.emplace_back( line.substr( broke.size(), line.find(" frame ") - broke.size() ), field(line, "reason") );
            } else if (line.compare(0, 21, "GPU transfers: total ") == 0) {
                ++nTotals;
                add(line, total);
            } else if (line.compare(0, 20, "GPU transfers: late ") == 0) {
                ++late;
            } else if (line.compare(0, 15, "GPU transfers: ") == 0) {
                add(line, nodes);
            }
        }
    }

    // the reasons, in the order of the log, separated by spaces
    std::string reasons() const
    {
        std::string ret;
        for (const auto& b : broken) {
            ret += (ret.empty() ? "" : " ") + b.second;
        }

        return ret;
    }
};

struct Frame
{
    double time = 1.;
    RectI window = RectI(37, 21, 237, 121); // off the origin
    unsigned int mipmapLevel = 0;
    AbortableRenderInfoPtr abortInfo;
};

// The images of frames, rendered at the same time on a thread each, as a render thread renders the frame of a viewer or of
// a render on disk. A render that doesn't end fails the test run: its thread can't be stopped.
std::vector<ImagePtr>
renderFrames(const NodePtr& node,
             const std::vector<Frame>& frames)
{
    std::vector<std::future<ImagePtr>> futures;
    for (const Frame& frame : frames) {
        futures.push_back( std::async(std::launch::async, [&node, &frame]() {
            return NatronTestPlugin::renderFrame(node, frame.time, true, frame.abortInfo, &frame.window, 0, true, true /*isFrameRender*/,
                                                 frame.mipmapLevel);
        }) );
    }
    std::vector<ImagePtr> images;
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    for (std::future<ImagePtr>& f : futures) {
        if (f.wait_until(deadline) != std::future_status::ready) {
            std::cerr << "a frame is still rendering after two minutes" << std::endl;
            std::abort();
        }
        images.push_back( f.get() );
    }

    return images;
}

// one frame, and its log
ImagePtr
render(const NodePtr& node,
       Log* log = nullptr,
       const Frame& frame = Frame())
{
    const NatronTest::ScopedGPURenderLog enabler;
    testing::internal::CaptureStderr();
    const ImagePtr image = renderFrames(node, { frame }).front();
    const Log l( testing::internal::GetCapturedStderr() );
    if (log) {
        *log = l;
    }

    return image;
}

// component i of the pixels from p, in [0, 1] for the integer depths
double
component(const unsigned char* p,
          int i,
          ImageBitDepthEnum depth)
{
    return depth == eImageBitDepthByte ? p[i] / 255. :
           depth == eImageBitDepthShort ? ( (const unsigned short*)p )[i] / 65535. : ( (const float*)p )[i];
}

// the largest difference between two images in window, -1 if they can't be compared, NaN if a pixel of one is NaN
double
maxDifference(const ImagePtr& a,
              const ImagePtr& b,
              const RectI& window)
{
    if ( !a || !b || !a->isRAMValid() || !b->isRAMValid() || !a->getBounds().contains(window) || !b->getBounds().contains(window) ||
         ( a->getComponentsCount() != b->getComponentsCount() ) || ( a->getBitDepth() != b->getBitDepth() ) ) {
        return -1.;
    }
    Image::ReadAccess ra( a.get() );
    Image::ReadAccess rb( b.get() );
    double d = 0.;
    for (int y = window.y1; y < window.y2; ++y) {
        const unsigned char* pa = ra.pixelAt(window.x1, y);
        const unsigned char* pb = rb.pixelAt(window.x1, y);
        for (int i = 0; i < (int)a->getComponentsCount() * window.width(); ++i) {
            const double e = std::fabs( component(pa, i, a->getBitDepth()) - component(pb, i, a->getBitDepth()) );
            if ( std::isnan(e) ) {
                return e;
            }
            d = std::max(d, e);
        }
    }

    return d;
}

// component c of pixel (x, y), NaN if outside
float
value(const ImagePtr& image,
      int x,
      int y,
      int c)
{
    if ( !image || !image->isRAMValid() || !image->getBounds().contains(x, y) ) {
        return std::nanf("");
    }
    Image::ReadAccess acc( image.get() );

    return (float)component( acc.pixelAt(x, y), c, image->getBitDepth() );
}

// The image that stays on the GPU has the values that the plug-in wrote, in a texture of the depth of the image that goes
// through RAM: the same
const double kPixelTolerance = 1e-6;

// Renders a frame of node with and without the chains, and checks that the pixels are the same. Returns the image with the
// chains, and its log in *log.
ImagePtr
checkSamePixels(const NodePtr& node,
                Log* log,
                const Frame& frame = Frame(),
                double tolerance = kPixelTolerance)
{
    appPTR->clearAllCaches(); // (of the nodes rendered on the CPU)
    const ImagePtr chained = render(node, log, frame);
    EXPECT_TRUE(chained) << log->text;
    Log separateLog;
    ImagePtr separate;
    {
        const ScopedChains off(false);
        appPTR->clearAllCaches();
        separate = render(node, &separateLog, frame);
    }
    EXPECT_TRUE(separate) << separateLog.text;
    EXPECT_EQ(0, separateLog.total.kept) << separateLog.text;
    EXPECT_EQ(0, separateLog.total.reused) << separateLog.text;
    EXPECT_TRUE( separateLog.broken.empty() ) << separateLog.text;
    const double d = maxDifference(chained, separate, frame.window);
    EXPECT_TRUE( (d >= 0.) && (d <= tolerance) ) << "the largest difference with the render without the chains: " << d;

    return chained;
}

// n nodes, each the input of the next, the first one below input: {the first, ..., the last}
std::vector<NodePtr>
createChain(NatronTest::NodeScope& nodes,
            const NodePtr& input,
            int n)
{
    std::vector<NodePtr> chain;
    for (int i = 0; i < n; ++i) {
        chain.push_back( nodes.create(kGLChain) );
        if ( !chain.back() ) {
            ADD_FAILURE() << "no node";

            return std::vector<NodePtr>();
        }
        connect(i == 0 ? input : chain[i - 1], chain[i]);
    }

    return chain;
}

// a node that draws the gradient of GLChain with OpenGL
NodePtr
createGradient(NatronTest::NodeScope& nodes,
               const char* pluginID = kGLChain)
{
    const NodePtr node = nodes.create(pluginID);
    if (node) {
        set(node, "gradient", 1);
    }

    return node;
}

int
glRenders()
{
    return NatronTestPlugin::counter("GLChain.glRenders");
}

// waits for condition, 30 s at most
template <typename F>
bool
waitUntil(const F& condition)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while ( !condition() ) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(1) );
    }

    return true;
}
} // anon namespace

// no OfxImage of the renders is left, nor is a texture pinned
class GPUChain
    : public NatronTestPlugin::NoImageLeftTest
{
};

// n OpenGL nodes below a CPU node: one upload and one read-back, whatever n
TEST_F(GPUChain, OneUploadAndOneReadbackPerChain)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const int n : { 1, 2, 4 }) {
        SCOPED_TRACE(n);
        NatronTest::NodeScope nodes;
        const NodePtr generator = nodes.create(kNatronTestPluginGenerator);
        const std::vector<NodePtr> chain = createChain(nodes, generator, n);
        ASSERT_EQ( n, (int)chain.size() );
        const int renders = glRenders();
        Log log;
        ASSERT_TRUE( render(chain.back(), &log) );
        EXPECT_EQ( n, glRenders() - renders );
        EXPECT_EQ(1, log.nTotals) << log.text;
        for (const Transfers& t : { log.total, log.nodes }) {
            EXPECT_EQ(1, t.uploads) << log.text;
            EXPECT_EQ(1, t.readbacks) << log.text;
            EXPECT_EQ(n - 1, t.reused) << log.text;
            EXPECT_EQ(n - 1, t.kept) << log.text;
            EXPECT_EQ(0, t.copies) << log.text;
        }
        EXPECT_EQ(0, log.late) << log.text;
        EXPECT_EQ( "", log.reasons() ) << log.text;

        // as before, without the chains
        const ScopedChains off(false);
        ASSERT_TRUE( render(chain.back(), &log) );
        EXPECT_EQ(n, log.total.uploads) << log.text;
        EXPECT_EQ(n, log.total.readbacks) << log.text;
        EXPECT_EQ(0, log.total.kept + log.total.reused + log.late) << log.text;
    }
}

// A graph on the CPU: nothing in the log, with the chains on
TEST_F(GPUChain, NothingForACPURender)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 2);
    ASSERT_EQ( 2u, chain.size() );
    const int renders = glRenders();
    Log log;
    ASSERT_TRUE( render(chain.back(), &log) );
    EXPECT_EQ( 0, glRenders() - renders );
    EXPECT_EQ( std::string::npos, log.text.find("GPU transfers") ) << log.text;
    EXPECT_EQ( std::string::npos, log.text.find("GPU chain") ) << log.text;
}

// The pixels of a chain are those of the same nodes that go through RAM: for each components, when the plug-in that made
// the image left other values in the channels that they lack, or sampling parameters on its texture that need mipmaps, which
// the next one doesn't set
TEST_F(GPUChain, SamePixelsForAllComponents)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const int components : { 1, 2, 3 }) {
        for (const int junk : { 0, 1 }) {
            SCOPED_TRACE( std::string(components == 1 ? "RGBA" : components == 2 ? "RGB" : "Alpha") + (junk ? ", junk" : "") );
            NatronTest::NodeScope nodes;
            const NodePtr gradient = createGradient(nodes);
            const std::vector<NodePtr> chain = createChain(nodes, gradient, 2);
            ASSERT_EQ( 2u, chain.size() );
            set(gradient, "components", components);
            set(gradient, "junk", junk);
            set(gradient, "linear", junk);
            for (const NodePtr& node : chain) {
                set(node, "linear", junk);
                set(node, "defaults", junk);
            }
            // the last one in RGBA: it has all the channels that it reads in the texture
            set(chain.back(), "components", 1);
            Log log;
            const ImagePtr image = checkSamePixels(chain.back(), &log);
            EXPECT_EQ(2, log.total.kept) << log.text;
            EXPECT_EQ(2, log.total.reused) << log.text;
            EXPECT_EQ( "", log.reasons() ) << log.text;
            // (the alpha of an RGB image reads 1)
            EXPECT_NEAR(components == 3 ? 0. : 0.25 * 100.5 / 4096., value(image, 100, 100, 0), 1e-4);
            EXPECT_NEAR(components == 2 ? 0.5 : 0.25 * 0.75, value(image, 100, 100, 3), 1e-4);
        }
    }
}

// The depths of the images, and of their textures
TEST_F(GPUChain, SamePixelsForAllDepths)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const int depth : { 0, 1, 2 }) {
        for (const int components : { 1, 2, 3 }) {
            SCOPED_TRACE( std::string(depth == 0 ? "float" : depth == 1 ? "byte" : "short") + ", components " + std::to_string(components) );
            NatronTest::NodeScope nodes;
            const NodePtr gradient = createGradient(nodes);
            const std::vector<NodePtr> chain = createChain(nodes, gradient, 2);
            ASSERT_EQ( 2u, chain.size() );
            set(gradient, "depth", depth);
            set(gradient, "components", components);
            set(chain.back(), "components", 1);
            Log log;
            const ImagePtr image = checkSamePixels(chain.back(), &log);
            ASSERT_TRUE(image);
            EXPECT_EQ( depth == 0 ? eImageBitDepthFloat : depth == 1 ? eImageBitDepthByte : eImageBitDepthShort, image->getBitDepth() );
            EXPECT_EQ(2, log.total.kept) << log.text;
            EXPECT_EQ(2, log.total.reused) << log.text;
            EXPECT_EQ(0, log.total.copies) << log.text;
            EXPECT_EQ( "", log.reasons() ) << log.text;
            EXPECT_NEAR(components == 2 ? 0.5 : 0.25 * 0.75, value(image, 100, 100, 3), depth == 1 ? 0.005 : 1e-4);
        }
    }
}

// A plug-in that renders whole images, and a node that reads a part of one; then a plug-in that loads the image in a
// texture of another depth: a copy on the GPU, at the right place
TEST_F(GPUChain, PartOrOtherDepthOfTheImage)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const bool half : { false, true }) {
        for (const unsigned int mipmapLevel : { 0u, 1u }) {
            SCOPED_TRACE( std::string(half ? "half float" : "a part") + ", level " + std::to_string(mipmapLevel) );
            NatronTest::NodeScope nodes;
            const NodePtr gradient = createGradient(nodes, half ? kGLChain : kGLChainNoTiles);
            const NodePtr reader = nodes.create(half ? kGLChainHalf : kGLChain);
            ASSERT_TRUE(gradient && reader);
            connect(gradient, reader);
            set(reader, "tx", 22);
            Frame frame;
            frame.mipmapLevel = mipmapLevel;
            Log log;
            // (the plug-in reads a half float texture, whose values are rounded on the GPU or by the upload)
            const ImagePtr image = checkSamePixels(reader, &log, frame, half ? 1e-3 : kPixelTolerance);
            EXPECT_EQ(1, log.total.kept) << log.text;
            EXPECT_EQ(1, log.total.reused) << log.text;
            EXPECT_EQ(1, log.total.copies) << log.text;
            EXPECT_EQ(0, log.total.uploads) << log.text;
            EXPECT_NEAR(0.5 * ( 100.5 + (22 >> mipmapLevel) ) / 4096., value(image, 100, 100, 0), 1e-4);
            EXPECT_NEAR(0.5 * 100.5 / 4096., value(image, 100, 100, 1), 1e-4);
        }
    }
}

// A node on the CPU between OpenGL nodes: two chains in the frame, each with one upload and one read-back
TEST_F(GPUChain, CPUNodeInTheMiddle)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, nodes.create(kNatronTestPluginGenerator), 5);
    ASSERT_EQ( 5u, chain.size() );
    set<KnobString>( chain[2], kGPUApiOrderKnobName, std::string("CPU") );
    Log log;
    checkSamePixels(chain.back(), &log);
    EXPECT_EQ(1, log.nTotals) << log.text;
    EXPECT_EQ(2, log.total.uploads) << log.text;
    EXPECT_EQ(2, log.total.readbacks) << log.text;
    EXPECT_EQ(2, log.total.kept) << log.text;
    EXPECT_EQ(2, log.total.reused) << log.text;
    EXPECT_EQ(0, log.late) << log.text;
    EXPECT_EQ( "planned-cpu planned-cpu", log.reasons() ) << log.text;
}

// The next node reads another part of the image, outside it too, where it is black, or repeated if the plug-in asks for it
TEST_F(GPUChain, SamePixelsOutsideTheImage)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const std::vector<NodePtr> chain = createChain(nodes, gradient, 2);
    ASSERT_EQ( 2u, chain.size() );
    set(chain[0], "tx", -60); // the window starts at x = 37
    set(chain[1], "tx", 11);
    for (const int repeat : { 0, 1 }) {
        for (const unsigned int mipmapLevel : { 0u, 1u }) { // a part of the image, zoomed out
            SCOPED_TRACE( std::string(repeat ? "repeat" : "black") + ", level " + std::to_string(mipmapLevel) );
            set(chain[0], "repeat", repeat);
            set(chain[1], "repeat", repeat);
            Frame frame;
            frame.mipmapLevel = mipmapLevel;
            Log log;
            checkSamePixels(chain.back(), &log, frame);
            EXPECT_EQ(2, log.total.reused) << log.text;
            EXPECT_EQ( "", log.reasons() ) << log.text;
        }
    }
}

// Nodes that render nothing between two OpenGL nodes, one or several in a row: Dots, disabled nodes and nodes that are
// identity for this render (as a blur of size 0). The image goes through them without a copy to RAM, except through a node
// that takes its input at another time
TEST_F(GPUChain, ThroughNodesThatRenderNothing)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const std::string between : { "D", "X", "I", "DDD", "XX", "II", "DXID", "N" }) {
        for (const int components : { 1, 2, 3 }) {
            SCOPED_TRACE( between + ", components " + std::to_string(components) );
            appPTR->clearAllCaches();
            NatronTest::NodeScope nodes;
            const NodePtr gradient = createGradient(nodes);
            ASSERT_TRUE(gradient);
            set(gradient, "components", components);
            NodePtr last = gradient;
            for (const char c : between) {
                const NodePtr node = nodes.create(c == 'D' ? PLUGINID_NATRON_DOT : c == 'N' ? kGLChainHost : kGLChain);
                ASSERT_TRUE(node);
                ASSERT_TRUE( node->connectInput(last, 0) );
                if (c == 'X') {
                    node->setNodeDisabled(true);
                } else if (c != 'D') {
                    set(node, "identity", 1);
                }
                last = node;
            }
            const std::vector<NodePtr> chain = createChain(nodes, last, 1);
            ASSERT_EQ( 1u, chain.size() );
            set(chain[0], "components", 1);
            const int renders = glRenders();
            Log log;
            const ImagePtr image = render(chain[0], &log);
            ASSERT_TRUE(image) << log.text;
            EXPECT_EQ( 2, glRenders() - renders );
            EXPECT_EQ(0, log.total.uploads) << log.text;
            EXPECT_EQ(1, log.total.readbacks) << log.text;
            EXPECT_EQ(1, log.total.kept) << log.text;
            EXPECT_EQ(1, log.total.reused) << log.text;
            EXPECT_EQ(0, log.late) << log.text;
            EXPECT_EQ( "", log.reasons() ) << log.text;
            appPTR->clearAllCaches();
            const NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
            const double d = maxDifference( image, render(chain[0]), Frame().window );
            EXPECT_TRUE( (d >= 0.) && (d <= 1e-4) ) << "difference with the CPU render: " << d;
        }
    }

    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const std::vector<NodePtr> chain = createChain(nodes, gradient, 2);
    ASSERT_EQ( 2u, chain.size() );
    set(chain[0], "identity", 1);
    set(chain[0], "dt", 1);
    Log log;
    EXPECT_TRUE( render(chain.back(), &log) );
    EXPECT_EQ(0, log.total.kept) << log.text;
    EXPECT_EQ( "other-time", log.reasons() ) << log.text;
}

// Why an image goes through RAM between two nodes
TEST_F(GPUChain, BrokenChainSaysWhy)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    struct Case
    {
        const char* name;
        void (*change)(const NodePtr& first, const NodePtr& second);
        const char* reason;
        int glRenders = 2;
        const char* first = kGLChain;
        const char* second = kGLChain;
    };
    const Case cases[] = {
        {   "the first one on the CPU", [](const NodePtr& first, const NodePtr&) { set<KnobString>(first, kGPUApiOrderKnobName, std::string("CPU")); },
            "planned-cpu", 1
        },
        {   "the second one on the CPU", [](const NodePtr&, const NodePtr& second) { set<KnobString>(second, kGPUApiOrderKnobName, std::string("CPU")); },
            "planned-cpu", 1
        },
        { "declined by the first one", [](const NodePtr& first, const NodePtr&) { set(first, "decline", 1); }, "declined", 1 },
        { "declined by the second one", [](const NodePtr&, const NodePtr& second) { set(second, "decline", 1); }, "declined", 1 },
        { "the first one cached", [](const NodePtr& first, const NodePtr&) { forceCaching(first); }, "force-caching", 1 },
        { "the second one only between GPU nodes", [](const NodePtr&, const NodePtr& second) { set(second, "onlyInChain", 1); },
          "not-between-gpu-nodes", 1 },
        { "another time", [](const NodePtr&, const NodePtr& second) { set(second, "dt", 1); }, "other-time", 1 },
        { "host mix", [](const NodePtr&, const NodePtr& second) { set<KnobDouble>(second, "hostMix", 0.3); }, "host-mix", 2, kGLChain, kGLChainHost },
        {   "host channels", [](const NodePtr&, const NodePtr& second) { set<KnobBool>(second, kNatronOfxParamProcessG, false); },
            "host-channels", 2, kGLChain, kGLChainHost
        },
        { "half float textures", [](const NodePtr&, const NodePtr&) {}, "depth", 2, kGLChainHalf, kGLChain },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        appPTR->clearAllCaches();
        NatronTest::NodeScope nodes;
        const NodePtr gradient = createGradient(nodes);
        const NodePtr first = nodes.create(c.first);
        const NodePtr second = nodes.create(c.second);
        ASSERT_TRUE(gradient && first && second);
        set(gradient, "components", 1);
        set<KnobString>( gradient, kGPUApiOrderKnobName, std::string("CPU") ); // one link between OpenGL nodes
        connect(gradient, first);
        connect(first, second);
        c.change(first, second);
        const int renders = glRenders();
        Log log;
        const ImagePtr image = render(second, &log);
        ASSERT_TRUE(image) << log.text;
        EXPECT_EQ( c.glRenders, glRenders() - renders );
        EXPECT_EQ(0, log.total.kept) << log.text;
        const std::string link = first->getFullyQualifiedName() + " -> " + second->getFullyQualifiedName();
        bool found = false;
        for (const auto& b : log.broken) {
            if (b.first == link) {
                EXPECT_EQ(c.reason, b.second) << log.text;
                EXPECT_FALSE(found) << "twice: " << log.text;
                found = true;
            }
        }
        EXPECT_TRUE(found) << log.text;
        appPTR->clearAllCaches();
        const ScopedChains off(false);
        const double d = maxDifference( image, render(second), Frame().window );
        EXPECT_TRUE( (d >= 0.) && (d <= kPixelTolerance) ) << "difference without the chains: " << d;
    }
}

// The mask that Natron applies after the render, and the image that it blends with, come through RAM; not the other input
TEST_F(GPUChain, HostMask)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const NodePtr mask = createGradient(nodes);
    const NodePtr other = createGradient(nodes);
    const NodePtr masked = nodes.create(kGLChainHost);
    ASSERT_TRUE(gradient && mask && other && masked);
    connect(gradient, masked);
    connect(other, masked, "Other");
    connect(mask, masked, "Mask");
    set<KnobBool>(masked, "enableMask_Mask", true);
    const KnobChoicePtr channel = std::dynamic_pointer_cast<KnobChoice>( masked->getKnobByName("maskChannel_Mask") );
    ASSERT_TRUE(channel);
    channel->setValue(1); // R
    Log log;
    checkSamePixels(masked, &log);
    EXPECT_EQ(1, log.total.kept) << log.text;
    EXPECT_EQ(1, log.total.reused) << log.text;
    EXPECT_EQ( "host-mask host-mask", log.reasons() ) << log.text;
}

// A node that two others read is rendered once, on the CPU, to be cached
TEST_F(GPUChain, SeveralReaders)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const std::vector<NodePtr> left = createChain(nodes, gradient, 1);
    const std::vector<NodePtr> right = createChain(nodes, gradient, 1);
    const NodePtr sum = nodes.create(kGLChain);
    ASSERT_TRUE( (left.size() == 1) && (right.size() == 1) && sum );
    connect(left[0], sum);
    connect(right[0], sum, "Other");
    const int cpuRenders = NatronTestPlugin::counter("GLChain.cpuRenders");
    Log log;
    checkSamePixels(sum, &log);
    EXPECT_EQ( 2, NatronTestPlugin::counter("GLChain.cpuRenders") - cpuRenders ) << "the gradient, once with the chains and once without";
    EXPECT_EQ(2, log.total.kept) << log.text;
    EXPECT_EQ(2, log.total.reused) << log.text;
    // the image of the second reader comes from the cache
    EXPECT_EQ( "several-readers cached", log.reasons() ) << log.text;
}

// Two nodes read the same one through a Dot or a disabled node, or one node reads it on its two inputs. Each reader that
// takes the texture of an image must not take it from another reader: the node may render once per reader, as it does
// without the chains, each time in an image of its own
TEST_F(GPUChain, SeveralReadersThroughAnotherNode)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    enum Graph { eThroughADot, eThroughADisabledNode, eOnTwoInputs };
    for (const Graph graph : { eThroughADot, eThroughADisabledNode, eOnTwoInputs }) {
        SCOPED_TRACE(graph == eThroughADot ? "Dot" : graph == eThroughADisabledNode ? "disabled node" : "two inputs");
        NatronTest::NodeScope nodes;
        const NodePtr gradient = createGradient(nodes);
        const NodePtr sum = nodes.create(kGLChain);
        ASSERT_TRUE(gradient && sum);
        double gain = 1.;
        if (graph == eOnTwoInputs) {
            connect(gradient, sum);
            connect(gradient, sum, "Other");
        } else {
            const NodePtr between = nodes.create(graph == eThroughADot ? PLUGINID_NATRON_DOT : kGLChain);
            ASSERT_TRUE(between);
            if (graph == eThroughADot) {
                ASSERT_TRUE( between->connectInput(gradient, 0) );
            } else {
                connect(gradient, between);
                between->setNodeDisabled(true);
            }
            const std::vector<NodePtr> left = createChain(nodes, between, 1);
            const std::vector<NodePtr> right = createChain(nodes, between, 1);
            ASSERT_TRUE( (left.size() == 1) && (right.size() == 1) );
            connect(left[0], sum);
            connect(right[0], sum, "Other");
            gain = 0.5;
        }
        const auto renders = [&sum]() {
            const int before = glRenders() + NatronTestPlugin::counter("GLChain.cpuRenders");
            Log log;
            const ImagePtr image = render(sum, &log);
            EXPECT_TRUE(image) << log.text;

            return std::make_pair(glRenders() + NatronTestPlugin::counter("GLChain.cpuRenders") - before, image);
        };
        appPTR->clearAllCaches();
        const std::pair<int, ImagePtr> chained = renders();
        appPTR->clearAllCaches();
        const ScopedChains off(false);
        const std::pair<int, ImagePtr> separate = renders();
        EXPECT_EQ(separate.first, chained.first) << "the chains change the number of renders";
        const double d = maxDifference(chained.second, separate.second, Frame().window);
        EXPECT_TRUE( (d >= 0.) && (d <= kPixelTolerance) ) << d;
        EXPECT_NEAR(gain * 100.5 / 4096., value(chained.second, 100, 100, 0), 1e-4);
        EXPECT_NEAR(gain * 0.75, value(chained.second, 100, 100, 3), 1e-4);
    }
}

// A node that renders on the GPU only between nodes that do takes its input there, and leaves its output there
TEST_F(GPUChain, NodeOnlyBetweenGPUNodes)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 2);
    ASSERT_EQ( 2u, chain.size() );
    set(chain[0], "onlyInChain", 1);
    Log log;
    checkSamePixels(chain.back(), &log);
    EXPECT_EQ(2, log.total.kept) << log.text;
    EXPECT_EQ(2, log.total.reused) << log.text;
    EXPECT_EQ( "", log.reasons() ) << log.text;
}

// Two branches of OpenGL nodes that meet in one: the images of both stay on the GPU
TEST_F(GPUChain, TwoBranches)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> left = createChain(nodes, createGradient(nodes), 2);
    const std::vector<NodePtr> right = createChain(nodes, createGradient(nodes), 1);
    const NodePtr sum = nodes.create(kGLChain);
    ASSERT_TRUE( (left.size() == 2) && (right.size() == 1) && sum );
    connect(left.back(), sum);
    connect(right.back(), sum, "Other");
    Log log;
    const ImagePtr image = checkSamePixels(sum, &log);
    EXPECT_EQ(0, log.total.uploads) << log.text;
    EXPECT_EQ(1, log.total.readbacks) << log.text;
    EXPECT_EQ(5, log.total.kept) << log.text;
    EXPECT_EQ(5, log.total.reused) << log.text;
    EXPECT_EQ( "", log.reasons() ) << log.text;
    EXPECT_NEAR(0.5 * (0.25 + 0.5) * 100.5 / 4096., value(image, 100, 100, 0), 1e-4);
}

// More frames at the same time than OpenGL contexts, each with two branches whose images are on a context that another
// frame may hold: they all end, and each has one read-back
TEST_F(GPUChain, FramesInFlight)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> left = createChain(nodes, createGradient(nodes), 3);
    const std::vector<NodePtr> right = createChain(nodes, createGradient(nodes), 3);
    const NodePtr sum = nodes.create(kGLChain);
    ASSERT_TRUE( (left.size() == 3) && (right.size() == 3) && sum );
    connect(left.back(), sum);
    connect(right.back(), sum, "Other");
    const ImagePtr reference = render(sum);
    ASSERT_TRUE(reference);
    GPUContextPool& pool = *appPTR->getGPUContextPool();
    const std::vector<int> devices = pool.devices();
    for (const int contexts : { 2, 1 }) {
        SCOPED_TRACE( std::to_string(contexts) + " contexts" );
        pool.setDevices(devices, contexts);
        const int nFrames = 4;
        std::vector<Frame> frames;
        for (int i = 0; i < nFrames; ++i) {
            Frame frame;
            frame.time = i + 1.;
            frames.push_back(frame);
        }
        const NatronTest::ScopedGPURenderLog enabledLog;
        testing::internal::CaptureStderr();
        const std::vector<ImagePtr> images = renderFrames(sum, frames);
        const Log log( testing::internal::GetCapturedStderr() );
        for (const ImagePtr& image : images) {
            const double d = maxDifference(reference, image, Frame().window);
            EXPECT_TRUE( (d >= 0.) && (d <= kPixelTolerance) ) << d;
        }
        EXPECT_EQ(nFrames, log.nTotals) << log.text;
        EXPECT_EQ(0, log.total.uploads) << log.text;
        EXPECT_EQ(nFrames, log.total.readbacks) << log.text;
        EXPECT_EQ(8 * nFrames, log.total.reused) << log.text;
        EXPECT_EQ( "", log.reasons() ) << log.text;
    }
    pool.setDevices( devices, appPTR->getCurrentSettings()->getMaxOpenGLContexts() );
}

// The context that the images of a frame are on is used by another frame: the next OpenGL node waits for it, and ends
// when it is released, or when the render is aborted. A render that can't be aborted (that of another viewer during a playback)
// waits all the same when its viewer aborts its renders. The texture that an aborted render leaves counts in the budget until
// it is deleted
TEST_F(GPUChain, WaitsForTheContextOfItsImages)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ "net.natron.test.GatedRender" }) ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    const NodePtr gradient = createGradient(nodes);
    const NodePtr gated = nodes.create("net.natron.test.GatedRender");
    const NodePtr sum = nodes.create(kGLChain);
    // the gradient renders first: treeRecurseFunctor() renders the inputs in the order of the addresses of their effects, here
    // two dots
    NodePtr first = nodes.create(PLUGINID_NATRON_DOT);
    NodePtr second = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(generator && gradient && gated && sum && first && second);
    if ( second->getEffectInstance() < first->getEffectInstance() ) {
        std::swap(first, second);
    }
    connect(generator, gated);
    ASSERT_TRUE( first->connectInput(gradient, 0) );
    ASSERT_TRUE( second->connectInput(gated, 0) );
    connect(second, sum);
    connect(first, sum, "Other");
    GPUContextPool& pool = *appPTR->getGPUContextPool();
    enum class Case { Released, Aborted, NotAbortable };
    for (const Case c : { Case::Released, Case::Aborted, Case::NotAbortable }) {
        const bool abort = (c == Case::Aborted);
        SCOPED_TRACE(abort ? "aborted" : c == Case::Released ? "released" : "aborted, but not abortable");
        appPTR->clearAllCaches();
        NatronTestPlugin::CounterScope inRender("GatedRender.inRender", 0);
        NatronTestPlugin::CounterScope go("GatedRender.go", 0);
        Frame frame;
        frame.window = RectI(0, 0, 64, 64);
        frame.abortInfo = AbortableRenderInfo::create(c != Case::NotAbortable, 0);
        const int renders = glRenders();
        std::future<ImagePtr> image = std::async( std::launch::async, [&sum, &frame]() { return renderFrames(sum, { frame }).front(); } );
        // the gradient is on a context, which its frame doesn't hold while its other input renders on the CPU
        EXPECT_TRUE( waitUntil([]() { return NatronTestPlugin::counter("GatedRender.inRender") != 0; }) );
        EXPECT_EQ( 1, glRenders() - renders );
        std::vector<std::pair<char, int>> held( pool.maxContexts() );
        for (std::pair<char, int>& h : held) {
            h.second = -1;
            EXPECT_TRUE( pool.acquire(&h, &h.second, false) ) << "the frame holds a context between its OpenGL renders";
        }
        NatronTestPlugin::setCounter("GatedRender.go", 1);
        if (c == Case::NotAbortable) {
            EXPECT_EQ( std::future_status::timeout, image.wait_for( std::chrono::milliseconds(100) ) );
            frame.abortInfo->setAborted(); // while it waits
        }
        // (it can't be seen to wait: only that it doesn't render meanwhile)
        EXPECT_EQ( std::future_status::timeout, image.wait_for( std::chrono::milliseconds(200) ) );
        EXPECT_EQ( 1, glRenders() - renders );
        if (abort) {
            frame.abortInfo->setAborted();
            EXPECT_FALSE( image.get() );
            EXPECT_EQ( 1, glRenders() - renders );
        }
        const int device = held.front().second;
        const std::size_t imageBytes = (std::size_t)frame.window.area() * 4 * sizeof(float);
        if (abort) {
            EXPECT_EQ( imageBytes, pool.pendingDeletionBytes(device) );
            // a context that a render uses isn't touched
            const ScopedBudget budget(imageBytes);
            EXPECT_FALSE( pool.keptImageFits(device, imageBytes) );
            EXPECT_EQ( imageBytes, pool.pendingDeletionBytes(device) );
        }
        for (std::pair<char, int>& h : held) {
            pool.release(&h, h.second);
        }
        if (abort) {
            {
                const ScopedBudget budget(imageBytes - 1);
                EXPECT_FALSE( pool.keptImageFits(device, imageBytes) );
                EXPECT_EQ( imageBytes, pool.pendingDeletionBytes(device) ) << "no texture is deleted when that would not be enough";
            }
            const ScopedBudget budget(imageBytes);
            EXPECT_TRUE( pool.keptImageFits(device, imageBytes) ) << "the texture is deleted to make room";
            EXPECT_EQ( 0u, pool.pendingDeletionBytes(device) );
        }
        if (!abort) {
            EXPECT_NEAR(0.5 * (40.5 / 4096. + 0.5), value(image.get(), 40, 40, 0), 1e-4);
            EXPECT_EQ( 2, glRenders() - renders );
        }
    }
}

// A render that may not wait for a context (on the main thread, as a preview) goes through RAM: the context of its images
// may be used by another frame when the next node renders
TEST_F(GPUChain, NotInARenderThatMayNotWait)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 1);
    ASSERT_EQ( 1u, chain.size() );
    const NatronTest::ScopedGPURenderLog enabledLog;
    testing::internal::CaptureStderr();
    const ImagePtr image = NatronTestPlugin::renderFrame(chain[0], 1.);
    const Log log( testing::internal::GetCapturedStderr() );
    EXPECT_TRUE(image);
    EXPECT_EQ(0, log.total.kept) << log.text;
    EXPECT_EQ( "no-wait", log.reasons() ) << log.text;
}

// The OpenGL render of a node in a chain fails after it read its input: the nodes render again, and the frame is right
TEST_F(GPUChain, FailureInAChain)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 3);
    ASSERT_EQ( 3u, chain.size() );
    const ImagePtr reference = render(chain.back());
    set(chain[1], "fail", 1);
    const int cpuRenders = NatronTestPlugin::counter("GLChain.cpuRenders");
    Log log;
    const ImagePtr image = checkSamePixels(chain.back(), &log);
    const double d = maxDifference(reference, image, Frame().window);
    EXPECT_TRUE( (d >= 0.) && (d <= 1e-4) ) << "difference with the render that doesn't fail: " << d;
    // the node that failed, with and without the chains
    EXPECT_EQ( 2, NatronTestPlugin::counter("GLChain.cpuRenders") - cpuRenders ) << log.text;
    EXPECT_NE( std::string::npos, log.text.find("status=failed") ) << log.text;
    // the node above it renders again, and its image goes to RAM; then its own
    EXPECT_EQ( "failed failed", log.reasons() ) << log.text;
}

// The plug-in that fails in a chain can't render on the CPU: the render fails, and nothing of it is left on the GPU
TEST_F(GPUChain, FailureOfANodeThatNeedsOpenGL)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const NodePtr needed = nodes.create(kGLChainNeeded);
    ASSERT_TRUE(gradient && needed);
    connect(gradient, needed);
    Log log;
    checkSamePixels(needed, &log);
    EXPECT_EQ(1, log.total.reused) << log.text;
    set(needed, "fail", 1);
    EXPECT_FALSE( render(needed) );
    set(needed, "fail", 0);
    EXPECT_TRUE( render(needed) );
}

// The images that may stay on a device are bounded: above, they go through RAM. An image is freed when the next node has
// read it, so the same chain of any length needs the memory of two images
TEST_F(GPUChain, Budget)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 4);
    ASSERT_EQ( 4u, chain.size() );
    const std::int64_t imageBytes = (std::int64_t)Frame().window.area() * 4 * sizeof(float);
    {
        const ScopedBudget budget(0);
        Log log;
        checkSamePixels(chain.back(), &log);
        EXPECT_EQ(0, log.total.kept) << log.text;
        EXPECT_EQ( "budget budget budget budget", log.reasons() ) << log.text;
    }
    {
        const ScopedBudget budget(imageBytes);
        Log log;
        checkSamePixels(chain.back(), &log);
        EXPECT_EQ(2, log.total.kept) << log.text;
        EXPECT_EQ( "budget budget", log.reasons() ) << log.text;
    }
    {
        const ScopedBudget budget(2 * imageBytes);
        Log log;
        checkSamePixels(chain.back(), &log);
        EXPECT_EQ(4, log.total.kept) << log.text;
        EXPECT_EQ( "", log.reasons() ) << log.text;
    }
}

// A transform folded into the next node: the image of the node above it stays on the GPU, with the transform
TEST_F(GPUChain, FoldedTransform)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginTransformEdges, "net.natron.test.GLDraw" }) ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const NodePtr transform = nodes.create(kNatronTestPluginTransformEdges);
    const NodePtr draw = nodes.create("net.natron.test.GLDraw");
    ASSERT_TRUE(gradient && transform && draw);
    connect(gradient, transform);
    connect(transform, draw);
    set<KnobDouble>(transform, "tx", 3.);
    NatronTestPlugin::setCounter("GLDraw.sourceTx", -2);
    Log log;
    checkSamePixels(draw, &log);
    EXPECT_EQ( 3, NatronTestPlugin::counter("GLDraw.sourceTx") );
    EXPECT_EQ(1, log.total.reused) << log.text;
    EXPECT_EQ(1, log.total.kept) << log.text;
    EXPECT_EQ( "", log.reasons() ) << log.text;
}

// An OpenGL render that loads the texture of its input, frees it, and fetches the input again, as a texture or in RAM: the
// texture was the image itself, so the nodes above render again. The next renders give it a copy, and render each node once.
// The pixels are right
TEST_F(GPUChain, TwoFetchesOfAnInput)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const bool inRAM : { false, true }) {
        SCOPED_TRACE(inRAM ? "then clipGetImage" : "twice clipLoadTexture");
        NatronTest::NodeScope nodes;
        const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 2);
        ASSERT_EQ( 2u, chain.size() );
        set(chain.back(), inRAM ? "cpuFetch" : "fetches", inRAM ? 3 : 2);
        const double expected = inRAM ? 0.5 * 37.5 / 4096. : 0.25 * 100.5 / 4096.;
        int before = glRenders();
        Log log;
        const ImagePtr first = render(chain.back(), &log);
        EXPECT_NEAR(expected, value(first, 100, 100, 0), 1e-4) << log.text;
        EXPECT_EQ(5, glRenders() - before) << "the node, and twice the two nodes above\n" << log.text;
        before = glRenders();
        const ImagePtr image = checkSamePixels(chain.back(), &log);
        EXPECT_NEAR(expected, value(image, 100, 100, 0), 1e-4) << log.text;
        EXPECT_EQ(6, glRenders() - before) << "each node once, with and without the chains\n" << log.text;
        EXPECT_EQ(2, log.total.kept) << log.text;
        EXPECT_EQ(inRAM ? 1 : 2, log.total.copies) << log.text;
        EXPECT_EQ(inRAM ? 1 : 0, log.late) << log.text;
    }
}

// The same by a render clone: the node remembers it when its clones are destroyed, as when an input changes, since they share
// its clips. A clone renders because the main instance is attached to a context that another frame uses
TEST_F(GPUChain, TwoFetchesOfAnInputByRenderClones)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const std::vector<NodePtr> chain = createChain(nodes, createGradient(nodes), 1);
    ASSERT_EQ( 1u, chain.size() );
    const EffectInstancePtr effect = chain[0]->getEffectInstance();
    GPUContextPool& pool = *appPTR->getGPUContextPool();
    if (pool.maxContexts() < 2) {
        GTEST_SKIP() << "one OpenGL context";
    }
    ASSERT_TRUE( render(chain[0]) );
    const OFX::Host::OpenGL::Context* const attached = effect->getAttachedOpenGLContext();
    ASSERT_TRUE(attached);
    const char key = 0;
    int device = -1;
    for (int d : pool.devices()) {
        if ( pool.acquireContext(&key, d, attached, {}) ) {
            device = d;
        }
    }
    ASSERT_NE(-1, device);
    set(chain[0], "fetches", 2);
    int before = glRenders();
    Log log;
    EXPECT_TRUE( render(chain[0], &log) );
    EXPECT_EQ(3, glRenders() - before) << "the node, and twice the node above\n" << log.text;
    effect->clearRenderInstances();
    before = glRenders();
    EXPECT_TRUE( render(chain[0], &log) );
    EXPECT_EQ(2, glRenders() - before) << "each node once\n" << log.text;
    EXPECT_EQ(2, log.total.copies) << log.text;
    EXPECT_EQ( attached, effect->getAttachedOpenGLContext() ) << "the main instance rendered";
    pool.release(&key, device);
}

// An OpenGL render that asks for the image of its input in RAM (clipGetImage), also in a function of the multi-thread suite,
// which runs on the thread of the render: it is copied there then, and the log says so. The render stays on the GPU
TEST_F(GPUChain, ImageInRAMDuringAnOpenGLRender)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    for (const char* const pluginID : { kGLChain, kGLChainNeeded }) {
        for (const int cpuFetch : { 1, 2 }) {
            SCOPED_TRACE( std::string(pluginID) + (cpuFetch == 1 ? "" : ", multi-thread suite") );
            NatronTest::NodeScope nodes;
            const NodePtr gradient = createGradient(nodes);
            const NodePtr reader = nodes.create(pluginID);
            ASSERT_TRUE(gradient && reader);
            connect(gradient, reader);
            set(reader, "cpuFetch", cpuFetch);
            const int cpuRenders = NatronTestPlugin::counter("GLChain.cpuRenders");
            Log log;
            const ImagePtr image = checkSamePixels(reader, &log);
            EXPECT_EQ( 0, NatronTestPlugin::counter("GLChain.cpuRenders") - cpuRenders ) << log.text;
            EXPECT_NEAR(37.5 / 4096., value(image, 100, 100, 0), 1e-4);
            EXPECT_EQ(1, log.total.kept) << log.text;
            EXPECT_EQ(0, log.total.reused) << log.text;
            EXPECT_EQ(1, log.late) << log.text;
        }
    }
}

// An OpenGL render that also asks for its output with clipGetImage gets memory for it, and the output is still its texture,
// which stays on the GPU
TEST_F(GPUChain, OutputImageDuringAnOpenGLRender)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const std::vector<NodePtr> chain = createChain(nodes, gradient, 1);
    ASSERT_EQ( 1u, chain.size() );
    set(gradient, "outputImage", 1);
    const int before = NatronTestPlugin::counter("GLChain.outputImages");
    Log log;
    const ImagePtr image = checkSamePixels(chain[0], &log);
    EXPECT_EQ( 2, NatronTestPlugin::counter("GLChain.outputImages") - before ) << "with and without the chains";
    EXPECT_NEAR(0.5 * 37.5 / 4096., value(image, 37, 21, 0), 1e-4) << log.text;
    EXPECT_EQ(1, log.total.kept) << log.text;
    EXPECT_EQ(1, log.total.reused) << log.text;
    EXPECT_EQ(0, log.late) << log.text;
}

// "Convert NaN values": in a chain, when the image reaches RAM, at its end; the image that a node in the chain makes
// keeps them for the next one
TEST_F(GPUChain, NaNsAreConvertedAtTheEnd)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::ScopedOpenGLRendering enabler;
    NatronTest::NodeScope nodes;
    const NodePtr gradient = createGradient(nodes);
    const std::vector<NodePtr> chain = createChain(nodes, gradient, 1);
    ASSERT_EQ( 1u, chain.size() );
    set(gradient, "nan", 1);
    Log log;
    const ImagePtr chained = render(chain[0], &log);
    EXPECT_EQ(1, log.total.reused) << log.text;
    EXPECT_EQ( 1.f, value(chained, 100, 100, 0) ) << "0.5 * NaN, converted";
    {
        // through RAM, they are converted after each node
        const ScopedChains off(false);
        EXPECT_EQ( 0.5f, value(render(chain[0]), 100, 100, 0) ) << "0.5 * (NaN, converted)";
    }
    // when the next node asks for the image in RAM, too
    set(chain[0], "cpuFetch", 1);
    const ImagePtr fetched = render(chain[0], &log);
    EXPECT_EQ(1, log.late) << log.text;
    EXPECT_EQ( 1.f, value(fetched, 100, 100, 0) ) << "NaN, converted";
}
