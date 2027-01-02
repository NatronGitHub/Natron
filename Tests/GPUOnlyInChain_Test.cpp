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


// The rule "on the GPU only between GPU nodes" (Engine/GPUOnlyInChain.h): a node whose plug-in sets
// kNatronOfxImageEffectPropGPUOnlyInChain renders with a GPU API only if one of its image inputs and one of its readers
// render with it, directly or through other such nodes.
// - GPUOnlyInChainPasses: the two passes alone, on small graphs and against a slow version of the rule on random graphs;
// - GPUOnlyInChainRender: renders with OpenGL (on CI, a software renderer: TestsOpenGLSoftware) of trees of
//   net.natron.test.GPUApisInChain, which has the property, and net.natron.test.GPUApis, which hasn't
//   (OfxTestPlugin/NatronTestPluginGPUApis.cpp). Each counts its renders per API, and the red of an image is the API
//   that rendered it, its alpha the red of its Source.
// With several APIs: GPURender.OnlyInChainTakesTheAPIOfItsNeighbours; with CUDA: CUDARender.OnlyBetweenCUDANodes.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPUOnlyInChain.h"
#include "Engine/GPURender.h"
#include "Engine/Image.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "OfxTestPlugin/NatronTestPluginGPUApis.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

#define kGPUApis "net.natron.test.GPUApis"
#define kGLDraw "net.natron.test.GLDraw"
#define kInChain "net.natron.test.GPUApisInChain"
#define kInChainNoCPU "net.natron.test.GPUApisInChainNoCPU"

namespace {
const GPUApiSet kMetal = gpuApiBit(GPUApi::Metal);
const GPUApiSet kOpenCL = gpuApiBit(GPUApi::OpenCL);
const GPUApiSet kOpenGL = gpuApiBit(GPUApi::OpenGL);

GPUChainNode
chainNode(bool onlyInChain,
          GPUApiSet apis,
          std::vector<GPUChainNode::Input> inputs = {})
{
    GPUChainNode n;

    n.onlyInChain = onlyInChain;
    n.apis = apis;
    n.inputs = std::move(inputs);

    return n;
}

// The rule as it is written, for one API at a time: all the nodes that it applies to start with their APIs, and lose one
// while they have no image input or no reader with it, until nothing changes
std::vector<GPUApiSet>
slowVersion(const std::vector<GPUChainNode>& nodes)
{
    std::vector<GPUApiSet> apis;

    for (const GPUChainNode& n : nodes) {
        apis.push_back(n.apis);
    }
    for (GPUApi api : gpuApis()) {
        const GPUApiSet bit = gpuApiBit(api);
        for (bool changed = true; changed; ) {
            changed = false;
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                if ( !nodes[i].onlyInChain || !(apis[i] & bit) ) {
                    continue;
                }
                bool input = false, reader = false;
                for (const GPUChainNode::Input& in : nodes[i].inputs) {
                    input = input || ( in.isImage && (apis[in.node] & bit) );
                }
                for (std::size_t j = 0; j < nodes.size(); ++j) {
                    for (const GPUChainNode::Input& in : nodes[j].inputs) {
                        reader = reader || ( (in.node == (int)i) && (apis[j] & bit) );
                    }
                }
                if (!input || !reader) {
                    apis[i] &= ~bit;
                    changed = true;
                }
            }
        }
    }

    return apis;
}
} // anon namespace

TEST(GPUOnlyInChainPasses, SmallGraphs)
{
    EXPECT_TRUE( gpuOnlyInChainApis({}).empty() );
    // OpenGL -> two nodes -> OpenGL: both. The readers come first in the list: the order of the nodes doesn't matter
    EXPECT_EQ( ( std::vector<GPUApiSet> { kOpenGL, kOpenGL, kOpenGL, kOpenGL } ),
    gpuOnlyInChainApis({ chainNode(false, kOpenGL, { { 1, true } }), chainNode(true, kOpenGL | kMetal, { { 2, true } }),
        chainNode(true, kOpenGL, { { 3, true } }), chainNode(false, kOpenGL) }) );
    // one side only: none
    EXPECT_EQ( ( std::vector<GPUApiSet> { kOpenGL, 0, 0 } ),
    gpuOnlyInChainApis({ chainNode(false, kOpenGL), chainNode(true, kOpenGL, { { 0, true } }), chainNode(false, 0, { { 1, true } }) }) );
    EXPECT_EQ( ( std::vector<GPUApiSet> { 0, 0, kOpenGL } ),
    gpuOnlyInChainApis({ chainNode(false, 0), chainNode(true, kOpenGL, { { 0, true } }), chainNode(false, kOpenGL, { { 1, true } }) }) );
    // a mask isn't an image input, but the node that reads it is a reader
    EXPECT_EQ( ( std::vector<GPUApiSet> { kOpenGL, 0, kOpenGL } ),
    gpuOnlyInChainApis({ chainNode(false, kOpenGL), chainNode(true, kOpenGL, { { 0, false } }), chainNode(false, kOpenGL, { { 1, true } }) }) );
    EXPECT_EQ( ( std::vector<GPUApiSet> { kOpenGL, kOpenGL, kOpenGL } ),
    gpuOnlyInChainApis({ chainNode(false, kOpenGL), chainNode(true, kOpenGL, { { 0, true } }), chainNode(false, kOpenGL, { { 1, false } }) }) );
    // the same API on both sides
    EXPECT_EQ( ( std::vector<GPUApiSet> { kOpenCL, 0, kOpenGL } ),
    gpuOnlyInChainApis({ chainNode(false, kOpenCL), chainNode(true, kOpenCL | kOpenGL, { { 0, true } }), chainNode(false, kOpenGL, { { 1, true } }) }) );
}

// The two passes give the rule as it is written, on random graphs: several inputs and readers, masks, several roots, the
// nodes in any order, up to all the APIs
TEST(GPUOnlyInChainPasses, RandomGraphsAgainstTheSlowVersion)
{
    std::mt19937 gen(20270102); // (not std::uniform_int_distribution, whose numbers depend on the library)
    const auto random = [&gen](unsigned int n) { return static_cast<unsigned int>(gen() % n); };
    int kept = 0, refused = 0;

    for (int g = 0; g < 20000; ++g) {
        SCOPED_TRACE(g);
        const int n = 1 + random(14);
        std::vector<int> place(n); // the place in the list of the i-th node from the sources
        std::iota(place.begin(), place.end(), 0);
        for (int i = n - 1; i > 0; --i) {
            std::swap( place[i], place[random(i + 1)] );
        }
        const unsigned int inChainOf10 = 2 + random(8);
        std::vector<GPUChainNode> nodes(n);
        for (int i = 0; i < n; ++i) {
            GPUChainNode& node = nodes[place[i]];
            node.onlyInChain = random(10) < inChainOf10;
            node.apis = node.onlyInChain ? ( random(3) ? 15 : random(16) ) : random(4) ? gpuApiBit( gpuApis()[random(2) ? 3 : random(4)] ) : 0;
            for (unsigned int k = i ? random(4) : 0; k > 0; --k) {
                // mostly near, for long runs
                const int input = random(3) ? i - 1 - (int)random( std::min(i, 2) ) : (int)random(i);
                node.inputs.push_back( GPUChainNode::Input{ place[input], random(4) != 0 } );
            }
        }
        const std::vector<GPUApiSet> expected = slowVersion(nodes);
        ASSERT_EQ( expected, gpuOnlyInChainApis(nodes) );
        for (int i = 0; i < n; ++i) {
            if (nodes[i].onlyInChain && nodes[i].apis) {
                ++(expected[i] ? kept : refused);
            }
        }
    }
    RecordProperty("kept", kept);
    RecordProperty("refused", refused);
    EXPECT_GT(kept, 1000) << "the graphs have nodes of both kinds";
    EXPECT_GT(refused, 1000);
}

namespace {
int
counter(const std::string& name)
{
    return NatronTestPlugin::counter(name);
}

bool
setBool(const NodePtr& node,
        const char* name,
        bool value)
{
    KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName(name) );
    if (!knob) {
        return false;
    }
    knob->setValue(value);

    return true;
}

// the clips of net.natron.test.GPUApisInChain
enum
{
    eSource,
    eOther,
    eMask
};

// the renders of a plug-in with OpenGL and on the CPU, since the object was made
class Renders
{
public:
    explicit Renders(const std::string& label)
        : _label(label)
        , _gpu( counter(label + ".OpenGL") )
        , _cpu( counter(label + ".CPU") )
    {
    }

    int gpu() const { return counter(_label + ".OpenGL") - _gpu; }
    int cpu() const { return counter(_label + ".CPU") - _cpu; }

private:
    std::string _label;
    int _gpu, _cpu;
};
} // anon namespace

// the tests of the suite check that no OfxImage of their renders is left (NoImageLeftTest)
class GPUOnlyInChainRender
    : public NatronTestPlugin::NoImageLeftTest
{
protected:
    void SetUp() OVERRIDE
    {
        NoImageLeftTest::SetUp();
        // (OpenGL first: the plug-in scan offers GPUApisInChainNoCPU only with a GPU API)
        _canRun = NatronTest::requireOpenGLRendering() && NatronTestPlugin::requireTestPlugins({ kGPUApis, kInChain, kInChainNoCPU });
        if (_canRun) {
            _openGL = std::make_unique<NatronTest::ScopedOpenGLRendering>();
        }
    }

    void TearDown() OVERRIDE
    {
        _openGL.reset();
        NoImageLeftTest::TearDown();
    }

    // a node with the property, and nodes without it that render with OpenGL or on the CPU, reading input
    NodePtr inChain(const NodePtr& input = NodePtr()) { return node(kInChain, input); }

    NodePtr gpu(const NodePtr& input = NodePtr()) { return node(kGPUApis, input); }

    NodePtr cpu(const NodePtr& input = NodePtr())
    {
        NodePtr n = node(kGPUApis, input);
        EXPECT_TRUE( n && NatronTest::allowGPUApi(n, GPUApi::OpenGL, false) );

        return n;
    }

    NodePtr node(const char* pluginID,
                 const NodePtr& input)
    {
        NodePtr n = _nodes.create(pluginID);
        EXPECT_TRUE( n && ( !input || n->connectInput(input, 0) ) );

        return n;
    }

    // renders frame time of root with empty caches: the nodes with the property render gpu times with OpenGL, and cpu
    // times on the CPU
    void expectRenders(const NodePtr& root,
                       int gpu,
                       int cpu,
                       double time = 0.,
                       int view = 0,
                       bool requestPass = true)
    {
        _image.reset(); // (an image in use stays in the cache)
        appPTR->clearAllCaches();
        const Renders renders("GPUApisInChain");
        _image = NatronTestPlugin::renderFrame(root, time, true, AbortableRenderInfoPtr(), nullptr, view, requestPass);
        EXPECT_TRUE( bool(_image) );
        EXPECT_EQ( gpu, renders.gpu() );
        EXPECT_EQ( cpu, renders.cpu() );
    }

    // component c of the last image
    float value(int c) const
    {
        if ( !_image || !_image->getBounds().contains(5, 5) ) {
            return std::nanf("");
        }
        Image::ReadAccess acc( _image.get() );

        return ( (const float*)acc.pixelAt(5, 5) )[c];
    }

    bool _canRun = false;
    std::unique_ptr<NatronTest::ScopedOpenGLRendering> _openGL;
    NatronTest::NodeScope _nodes;
    ImagePtr _image;
};

TEST_F(GPUOnlyInChainRender, RunBetweenGPUNodes)
{
    if (!_canRun) {
        return;
    }
    NodePtr c = inChain( inChain( inChain( gpu() ) ) );
    NodePtr root = gpu(c);
    EXPECT_EQ( 1, counter("GPUApisInChain.hostHasInChain") ) << "the host took the property";
    EXPECT_TRUE( c->isGPUOnlyInChain() );
    EXPECT_FALSE( root->isGPUOnlyInChain() );
    expectRenders(root, 3, 0);
    EXPECT_EQ( kNatronTestGPUApisOpenGL, value(0) );
    EXPECT_EQ( kNatronTestGPUApisOpenGL, value(3) ) << "its input too";
}

// A GPU node on one side only: the whole run on the CPU, as when there is none, and when the node is rendered alone
TEST_F(GPUOnlyInChainRender, OneSide)
{
    if (!_canRun) {
        return;
    }
    NodePtr afterGPU = inChain( inChain( gpu() ) );
    {
        SCOPED_TRACE("no reader");
        expectRenders(afterGPU, 0, 2);
        EXPECT_EQ( kNatronTestGPUApisCPU, value(0) );
        EXPECT_EQ( kNatronTestGPUApisCPU, value(3) );
    }
    {
        SCOPED_TRACE("a reader on the CPU");
        expectRenders(cpu(afterGPU), 0, 2);
    }
    {
        SCOPED_TRACE("an input on the CPU");
        expectRenders(gpu( inChain( inChain( cpu() ) ) ), 0, 2);
        EXPECT_EQ( kNatronTestGPUApisOpenGL, value(0) );
        EXPECT_EQ( kNatronTestGPUApisCPU, value(3) );
    }
    {
        SCOPED_TRACE("no input");
        expectRenders(gpu( inChain() ), 0, 1);
    }
    {
        SCOPED_TRACE("no GPU node");
        expectRenders(cpu( inChain( cpu() ) ), 0, 1);
    }
}

// One image input is enough, and a mask isn't one; but a node that reads only a mask from it is a reader
TEST_F(GPUOnlyInChainRender, Masks)
{
    if (!_canRun) {
        return;
    }
    {
        SCOPED_TRACE("the GPU node is the second image");
        NodePtr c = inChain( cpu() );
        ASSERT_TRUE( c->connectInput(gpu(), eOther) );
        expectRenders(gpu(c), 1, 0);
    }
    {
        SCOPED_TRACE("the GPU node is only the mask");
        NodePtr c = inChain( cpu() );
        ASSERT_TRUE( c->connectInput(gpu(), eMask) );
        expectRenders(gpu(c), 0, 1);
    }
    {
        SCOPED_TRACE("the GPU node is the mask and an image");
        NodePtr c = inChain( cpu() );
        // (asked twice: one that can render on the CPU would, to be cached)
        NodePtr both = node(kInChainNoCPU, NodePtr());
        ASSERT_TRUE( c->connectInput(both, eOther) && c->connectInput(both, eMask) );
        expectRenders(gpu(c), 1, 0);
    }
    {
        SCOPED_TRACE("the GPU reader reads only a mask");
        NodePtr reader = inChain( cpu() );
        ASSERT_TRUE( setBool(reader, "inChain", false) );
        ASSERT_TRUE( reader->connectInput(inChain( gpu() ), eMask) );
        expectRenders(reader, 2, 0); // (the reader counts as well)
    }
}

// A disabled node gives its input's image: it is neither an input nor a reader, and the nodes on both sides of it meet
TEST_F(GPUOnlyInChainRender, DisabledNodes)
{
    if (!_canRun) {
        return;
    }
    {
        SCOPED_TRACE("between the node and the GPU nodes");
        NodePtr before = cpu( gpu() );
        NodePtr c = inChain(before);
        NodePtr after = cpu(c);
        NodePtr root = gpu(after);
        expectRenders(root, 0, 1);
        ASSERT_TRUE( setBool(before, kDisableNodeKnobName, true) && setBool(after, kDisableNodeKnobName, true) );
        expectRenders(root, 1, 0);
    }
    {
        SCOPED_TRACE("the GPU node is disabled");
        NodePtr input = gpu( cpu() );
        NodePtr c = inChain(input);
        NodePtr reader = gpu(c);
        NodePtr root = cpu(reader);
        expectRenders(root, 1, 0);
        ASSERT_TRUE( setBool(input, kDisableNodeKnobName, true) );
        expectRenders(root, 0, 1);
        ASSERT_TRUE( setBool(input, kDisableNodeKnobName, false) && setBool(reader, kDisableNodeKnobName, true) );
        expectRenders(root, 0, 1);
    }
    {
        SCOPED_TRACE("a disabled node of the run");
        NodePtr disabled = inChain( gpu() );
        ASSERT_TRUE( setBool(disabled, kDisableNodeKnobName, true) );
        expectRenders(gpu( inChain(disabled) ), 1, 0);
    }
}

// A transform that its reader applies (a concatenated transform) doesn't render: the reader reads the node before it
TEST_F(GPUOnlyInChainRender, ConcatenatedTransform)
{
    if ( !_canRun || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginTransformEdges, kGLDraw }) ) {
        return;
    }
    NodePtr transform = node( kNatronTestPluginTransformEdges, inChain( gpu() ) );
    NodePtr root = node(kGLDraw, transform); // (renders with OpenGL)
    expectRenders(root, 1, 0);
    ASSERT_TRUE( setBool(transform, "fold", false) );
    expectRenders(root, 0, 1); // (the transform renders, on the CPU)
}

// The nodes inside a group count, not the group nor its Input and Output
TEST_F(GPUOnlyInChainRender, Groups)
{
    if (!_canRun) {
        return;
    }
    const NatronTest::GroupInitialNodes noInitialNodes = NatronTest::GroupInitialNodes::eNone;
    NodePtr groupNode = _nodes.add( NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), noInitialNodes) );
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr input = NatronTest::createNode(PLUGINID_NATRON_INPUT, group);
    NodePtr c = NatronTest::createNode(kInChain, group);
    NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group);
    ASSERT_TRUE( input && c && output );
    ASSERT_TRUE( c->connectInput(input, 0) && output->connectInput(c, 0) );
    ASSERT_TRUE( groupNode->connectInput(gpu(), 0) );
    NodePtr onCPU = cpu(groupNode);
    expectRenders(onCPU, 0, 1);
    onCPU->disconnectInput(0); // (a node with two readers is cached)
    expectRenders(gpu(groupNode), 1, 0);
}

// Each view by itself: the input of the node is a GPU node on the left, and a CPU node on the right
TEST_F(GPUOnlyInChainRender, TwoViews)
{
    if (!_canRun) {
        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    KnobPathPtr viewsList = std::dynamic_pointer_cast<KnobPath>( project->getKnobByName("viewsList") );
    ASSERT_TRUE( bool(viewsList) );
    const std::string saved = viewsList->getValue();
    project->setupProjectForStereo();
    {
        NatronTest::NodeScope nodes;
        NodePtr join = nodes.create(PLUGINID_NATRON_JOINVIEWS);
        // (the inputs are in the reverse order of the views)
        EXPECT_TRUE( join && join->connectInput(gpu(), 1) && join->connectInput(cpu(), 0) );
        NodePtr c = nodes.create(kInChain);
        NodePtr root = nodes.create(kGPUApis);
        EXPECT_TRUE( c && root && c->connectInput(join, 0) && root->connectInput(c, 0) );
        for (int view : { 0, 1, 0 }) {
            SCOPED_TRACE(view);
            expectRenders(root, view == 0 ? 1 : 0, view == 0 ? 0 : 1, 0., view);
        }
    }
    viewsList->setValue(saved);
}

// A node asked at another time than its reader's renders on the CPU, to be cached, as without the rule: it isn't an input
// on the GPU, and the node with the property isn't between GPU nodes
TEST_F(GPUOnlyInChainRender, AnotherTime)
{
    if ( !_canRun || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginIdentityFrames }) ) {
        return;
    }
    const auto retime = [this](const NodePtr & input) {
        // an identity at the frame t + identityOffset
        NodePtr n = node(kNatronTestPluginIdentityFrames, input);
        KnobDoublePtr offset = std::dynamic_pointer_cast<KnobDouble>( n->getKnobByName("identityOffset") );
        EXPECT_TRUE( bool(offset) );
        if (offset) {
            offset->setValue(2.);
        }

        return n;
    };
    {
        SCOPED_TRACE("the node is asked at another time than its reader's");
        expectRenders(gpu( retime( inChain( gpu() ) ) ), 0, 1);
    }
    {
        SCOPED_TRACE("its input is asked at another time");
        expectRenders(gpu( inChain( retime( gpu() ) ) ), 0, 1);
    }
    {
        SCOPED_TRACE("its reader is asked at another time");
        const Renders others("GPUApis");
        expectRenders(gpu( retime( gpu( inChain( gpu() ) ) ) ), 0, 1);
        EXPECT_EQ( 2, others.gpu() );
        EXPECT_EQ( 1, others.cpu() ) << "the reader, to be cached";
    }
    {
        SCOPED_TRACE("the run has one time, from a node upstream of the change");
        expectRenders(gpu( retime( cpu( gpu( inChain( gpu() ) ) ) ) ), 1, 0);
    }
}

// The answer is given before the render: if the GPU render of a neighbour fails, the neighbour renders again on the CPU,
// and the others don't change. If its own fails, it renders again on the CPU
TEST_F(GPUOnlyInChainRender, FailedRenders)
{
    if (!_canRun) {
        return;
    }
    NodePtr input = gpu();
    NodePtr c = inChain(input);
    NodePtr root = gpu(c);
    ASSERT_TRUE( setBool(input, "failOpenGL", true) );
    const Renders others("GPUApis");
    expectRenders(root, 1, 0);
    EXPECT_EQ( 2, others.gpu() );
    EXPECT_EQ( 1, others.cpu() );
    EXPECT_EQ( kNatronTestGPUApisOpenGL, value(3) );
    ASSERT_TRUE( setBool(input, "failOpenGL", false) && setBool(c, "failOpenGL", true) );
    expectRenders(root, 1, 1);
    EXPECT_EQ( kNatronTestGPUApisCPU, value(3) );
}

// Without a request pass (an analysis, an image that an overlay asks for), nothing is known of the nodes around: the CPU.
// The nodes without the property render as ever
TEST_F(GPUOnlyInChainRender, NoRequestPass)
{
    if (!_canRun) {
        return;
    }
    NodePtr root = gpu( inChain( gpu() ) );
    const Renders others("GPUApis");
    expectRenders(root, 0, 1, 0., 0, false);
    EXPECT_EQ( 2, others.gpu() );
    EXPECT_EQ( 0, others.cpu() );
}

// The user's list for the node, or for its plug-in, is followed as it is: the rule doesn't apply. One that the user
// changed for all the nodes, in the Preferences, only gives the order of the APIs: the rule applies
TEST_F(GPUOnlyInChainRender, ListOfTheUser)
{
    if (!_canRun) {
        return;
    }
    NodePtr c = inChain( cpu() );
    KnobStringPtr all = std::dynamic_pointer_cast<KnobString>( appPTR->getCurrentSettings()->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE( bool(all) ); // (restored by _openGL)
    all->setValue("OpenGL,CPU,OpenCL,CUDA,Metal");
    EXPECT_TRUE( c->isGPUOnlyInChain() );
    expectRenders(c, 0, 1);
    {
        NatronTest::ScopedPluginGPUApi plugin(kInChain, GPUApi::OpenGL, true);
        EXPECT_FALSE( c->isGPUOnlyInChain() );
        expectRenders(c, 1, 0);
    }
    expectRenders(c, 0, 1);
    ASSERT_TRUE( NatronTest::allowGPUApi(c, GPUApi::OpenGL, true) );
    EXPECT_FALSE( c->isGPUOnlyInChain() );
    expectRenders(c, 1, 0);
    {
        SCOPED_TRACE("it is then a GPU node for the others");
        expectRenders(gpu( inChain(c) ), 2, 0);
    }
    ASSERT_TRUE( NatronTest::allowGPUApi(c, GPUApi::OpenGL, false) );
    expectRenders(gpu(c), 0, 1);

    // the GPU APIs below CPU for all the nodes: every node on the CPU
    NodePtr root = node( kGPUApis, inChain( node( kGPUApis, NodePtr() ) ) );
    expectRenders(root, 1, 0);
    all->setValue("CPU,OpenGL,OpenCL,CUDA,Metal");
    const Renders others("GPUApis");
    expectRenders(root, 0, 1);
    EXPECT_EQ( 0, others.gpu() );
    EXPECT_EQ( 2, others.cpu() );
}

// A plug-in that can't render on the CPU renders on the GPU, alone too, and is a GPU node for the others
TEST_F(GPUOnlyInChainRender, NoCPURender)
{
    if (!_canRun) {
        return;
    }
    NodePtr alone = node( kInChainNoCPU, cpu() );
    EXPECT_FALSE( alone->isGPUOnlyInChain() );
    const Renders noCPU("GPUApisInChainNoCPU");
    for (bool requestPass : { true, false }) {
        expectRenders(alone, 0, 0, 0., 0, requestPass);
    }
    EXPECT_EQ( 2, noCPU.gpu() );
    EXPECT_EQ( 0, noCPU.cpu() );
    expectRenders(gpu( inChain(alone) ), 1, 0);
}

// The same node for two roots: each render by itself
TEST_F(GPUOnlyInChainRender, TwoRoots)
{
    if (!_canRun) {
        return;
    }
    NodePtr c = inChain( gpu() );
    NodePtr onGPU = gpu(c);
    NodePtr onCPU = cpu(c);
    expectRenders(onGPU, 1, 0);
    expectRenders(onCPU, 0, 1);
    expectRenders(c, 0, 1);
    expectRenders(onGPU, 1, 0);
}

// A node read by two others is cached, thus on the CPU, as without the rule: for its neighbours too
TEST_F(GPUOnlyInChainRender, CachedNodes)
{
    if (!_canRun) {
        return;
    }
    {
        SCOPED_TRACE("two readers");
        NodePtr c = inChain( gpu() );
        NodePtr join = inChain( gpu(c) );
        ASSERT_TRUE( join->connectInput(gpu(c), eOther) );
        expectRenders(gpu(join), 1, 1);
    }
    for (const char* identity : { kGPUApis, PLUGINID_NATRON_DOT }) {
        SCOPED_TRACE( std::string("two readers, through ") + identity );
        NodePtr c = inChain( gpu() );
        NodePtr through = node(identity, c);
        ASSERT_TRUE( bool(through) );
        if (identity == std::string(kGPUApis)) {
            ASSERT_TRUE( setBool(through, kDisableNodeKnobName, true) );
        }
        NodePtr join = inChain( gpu(through) );
        ASSERT_TRUE( join->connectInput(gpu(through), eOther) );
        expectRenders(gpu(join), 1, 1);
    }
    {
        SCOPED_TRACE("two inputs of a reader, through a disabled node");
        NodePtr c = inChain( gpu() );
        NodePtr through = cpu(c);
        ASSERT_TRUE( setBool(through, kDisableNodeKnobName, true) );
        NodePtr reader = inChain( gpu() );
        ASSERT_TRUE( reader->connectInput(through, eOther) && reader->connectInput(through, eMask) );
        expectRenders(gpu(reader), 1, 1);
    }
    {
        SCOPED_TRACE("force caching of the input");
        NodePtr input = gpu();
        NodePtr root = gpu( inChain(input) );
        expectRenders(root, 1, 0);
        ASSERT_TRUE( setBool(input, "forceCaching", true) );
        expectRenders(root, 0, 1);
    }
}

// What the instance says now: its property, and the GPU support of its neighbours
TEST_F(GPUOnlyInChainRender, PropertiesOfTheInstance)
{
    if (!_canRun) {
        return;
    }
    NodePtr c = inChain( cpu() );
    ASSERT_TRUE( setBool(c, "inChain", false) );
    EXPECT_FALSE( c->isGPUOnlyInChain() );
    expectRenders(c, 1, 0);
    ASSERT_TRUE( setBool(c, "inChain", true) );
    expectRenders(c, 0, 1);

    NodePtr input = inChain();
    ASSERT_TRUE( setBool(input, "inChain", false) );
    NodePtr root = gpu( inChain(input) );
    expectRenders(root, 2, 0);
    ASSERT_TRUE( setBool(input, "noGPU", true) );
    expectRenders(root, 0, 2);
}

// NATRON_GPU_RENDER_LOG=1 says which nodes render on the CPU because of the rule
TEST_F(GPUOnlyInChainRender, Log)
{
    if (!_canRun) {
        return;
    }
    NatronTest::ScopedGPURenderLog log;
    NodePtr c = inChain( gpu() );
    NodePtr root = gpu(c);
    const std::string line = "CPU render: " + c->getScriptName_mt_safe() + " frame 3 (not between GPU nodes, else OpenGL)";
    const auto logged = [&](const NodePtr & n, int gpu, int cpu, bool requestPass = true) {
        testing::internal::CaptureStderr();
        expectRenders(n, gpu, cpu, 3., 0, requestPass);
        const std::string out = testing::internal::GetCapturedStderr();
        std::cerr << out;

        return out.find(line) != std::string::npos;
    };
    EXPECT_TRUE( logged(c, 0, 1) );
    EXPECT_FALSE( logged(root, 1, 0) );
    EXPECT_FALSE( logged(root, 0, 1, false) ) << "nothing is known of the nodes around";
    // on the CPU for another reason
    ASSERT_TRUE( setBool(c, "noGPU", true) );
    EXPECT_FALSE( logged(c, 0, 1) );
}

// A project without a node that has the property: the passes answer nothing, and every node renders as ever, a GPU node
// alone included
TEST_F(GPUOnlyInChainRender, NothingWithoutTheProperty)
{
    if (!_canRun) {
        return;
    }
    NodePtr a = gpu( cpu() );
    NodePtr b = cpu(a);
    NodePtr root = gpu(b);
    FrameRequestMap request;
    ASSERT_EQ( eStatusOK, EffectInstance::computeRequestPass(0., ViewIdx(0), 0, RectD(0., 0., 64., 64.), root, request) );
    applyGPUOnlyInChain(request);
    int frames = 0;
    for (const FrameRequestMap::value_type& r : request) {
        for (const auto& f : r.second->frames) {
            ++frames;
            EXPECT_FALSE(f.second.gpuOnlyInChain.applies);
            for (GPUApi api : gpuApis()) {
                EXPECT_TRUE( f.second.gpuOnlyInChain.allows(api) );
            }
        }
    }
    EXPECT_EQ(4, frames);
    const Renders renders("GPUApis");
    expectRenders(root, 0, 0);
    EXPECT_EQ( 2, renders.gpu() );
    EXPECT_EQ( 2, renders.cpu() );
}
