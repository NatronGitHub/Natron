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

// A render recurses through every node upstream of the rendered node (renderRoI,
// renderInputImagesForRoI, getRegionOfDefinition...), on a render thread or a thread of the global
// thread pool. With the default stack size of secondary threads (512 KB on macOS), a linear chain of
// about 300 nodes overflowed the stack and crashed (#1434). The render threads and the global thread
// pool now get a stack of getRenderThreadStackSize() bytes (at least NATRON_RENDER_THREAD_STACK_SIZE).
// On Windows that is the size committed when the thread starts, and the thread reserves the
// executable's stack reserve (NATRON_MAIN_THREAD_STACK_SIZE, 8 MB) if it is larger.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>
#include <QThread>
#include <QThreadPool>

#include <ofxCore.h>

#include "Engine/AppInstance.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GraphDepthGuard.h"
#include "Engine/Hash64.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/RectD.h"
#include "Engine/ThreadPool.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// The chains of the tests that must render (600 MultiPAR filters, 1000 Dots) are a third as long in
// unoptimized (-O0) builds, whose stack frames are several times larger: there GraphDepthGuard, which stops
// a traversal before the stack overflows, reports a chain of about 600 MultiPAR nodes as too deep on macOS
// arm64 (#1865). The shorter chains use about as much stack as the long ones do in optimized builds. Any
// optimization level defines __OPTIMIZE__, so the builds at -O1 (the fast CI builds, the sanitizer builds)
// keep the long chains.
#ifdef __OPTIMIZE__
const int kStackFrameScale = 1;
#else
const int kStackFrameScale = 3;
#endif

// Number of filters in the chain: with 512 KB stacks, the render of this chain overflowed the stack
// of the render thread at a depth of about 440 nodes (in the getRegionOfDefinition recursion).
const int kChainLength = 600 / kStackFrameScale;

// Number of filters of a chain that is too deep for the stacks of Natron's threads (#1440): with
// 8 MB stacks, a render of about 3500 MultiPAR nodes overflowed it, and with GraphDepthGuard the
// limit is between 3000 and 3200 (macOS arm64). Such a chain must either render, or fail with the
// error "Node graph too deep", but never crash. The default length is above that limit on macOS
// arm64; on Linux, even 5000 filters render. NATRON_TEST_VERY_DEEP_CHAIN_LENGTH sets another
// length, e.g. 5000: creating and loading the nodes take most of the time, and grow faster than
// linearly (each new node looks for its name among the others), from 6 s for 3500 filters to 9 s
// for 5000 on macOS arm64.
int
getVeryDeepChainLength()
{
    const int kDefaultLength = 3500;
    const char* value = std::getenv("NATRON_TEST_VERY_DEEP_CHAIN_LENGTH");
    if (!value) {
        return kDefaultLength;
    }
    char* end = nullptr;
    const long length = std::strtol(value, &end, 10);
    if ( (end == value) || (*end != '\0') || (length < 1) || (length > 1000000) ) {
        std::cerr << "DeepGraphRender: NATRON_TEST_VERY_DEEP_CHAIN_LENGTH=" << value << " is not a length, using "
                  << kDefaultLength << std::endl;

        return kDefaultLength;
    }

    return (int)length;
}

// Create a node with a unique script name: finding a free default name ("MultiPAR1", "MultiPAR2"...)
// tries every number in turn, and each try scans every node, so that building a chain of thousands of
// nodes with default names takes minutes.
NodePtr
createChainNode(const char* pluginID)
{
    static int count = 0;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );

    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args.setProperty<std::string>( kCreateNodeArgsPropNodeInitialName, "DeepChain" + std::to_string(++count) + "_" );

    return app->createNode(args);
}

// net.natron.test.Generator -> length x filter (net.natron.test.MultiPAR, or another plug-in) -> DiskCache
//
// The generator and the filters are created and connected as one node tree, as when nodes are pasted
// or a PyPlug is created: their hashes are computed once for the whole chain when the tree is complete
// (#1847), then their input-related data. Connecting them one at a time also works, see
// ConnectingAChainIsLinear (the render args of the chain upstream of each new filter made it quadratic,
// #1845). The output is connected as usual, with the chain upstream of it.
struct DeepChain
{
    std::vector<NodePtr> nodes; // from the generator to the output
    int length;

    DeepChain(int length = kChainLength,
              const char* filterID = kNatronTestPluginMultiPAR)
        : nodes()
        , length(length)
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        ProjectPtr project = app->getProject();
        {
            CreatingNodeTreeFlag_RAII creatingNodeTree(app);
            NodePtr generator = createChainNode(kNatronTestPluginGenerator);
            if (!generator) {
                return;
            }
            nodes.push_back(generator);
            for (int i = 0; i < length; ++i) {
                NodePtr filter = createChainNode(filterID);
                if ( !filter || !project->connectNodes(0, nodes.back(), filter) ) {
                    return;
                }
                nodes.push_back(filter);
            }
        }
        project->forceComputeInputDependentDataOnAllTrees();
        NodePtr output = createChainNode(PLUGINID_NATRON_DISKCACHE);
        if ( !output || !project->connectNodes(0, nodes.back(), output) ) {
            return;
        }
        nodes.push_back(output);
    }

    ~DeepChain()
    {
        for (std::vector<NodePtr>::reverse_iterator it = nodes.rbegin(); it != nodes.rend(); ++it) {
            (*it)->destroyNode(true, false);
        }
    }

    bool isValid() const
    {
        return (int)nodes.size() == length + 2;
    }

    const NodePtr& output() const
    {
        return nodes.back();
    }

    // the last filter
    const NodePtr& lastFilter() const
    {
        return nodes[nodes.size() - 2];
    }
};

// Sets the maximum depth of GraphDepthGuard, and restores it even if an ASSERT fails
struct MaxGraphDepthSetter
{
    int saved;

    MaxGraphDepthSetter(int maxDepth)
        : saved( GraphDepthGuard::getMaxDepth() )
    {
        GraphDepthGuard::setMaxDepth(maxDepth);
    }

    ~MaxGraphDepthSetter()
    {
        GraphDepthGuard::setMaxDepth(saved);
    }
};

// Prints the time since the previous call on stderr (stdout is captured by some tests)
void
printStep(const char* step)
{
    static std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    std::cerr << "DeepGraphRender: " << step << " ("
              << std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count() << " ms)" << std::endl;
    last = now;
}

// The error reported by GraphDepthGuard. In background mode, persistent messages are printed.
bool
isGraphTooDeepError(const std::string& output)
{
    return output.find("Node graph too deep") != std::string::npos;
}

// Render the frame of node on a thread of the global thread pool, as the viewer does. Returns
// (rendered, ran on a pool thread).
std::pair<bool, bool>
renderFrameOnGlobalThreadPool(const NodePtr& node)
{
    // Not QtConcurrent::run(): QFuture::result() and waitForFinished() run the task on the calling
    // thread (the main thread, with the stack set by the linker) if no pool thread took it yet.
    std::promise<std::pair<bool, bool> > promise; // rendered, ran on a pool thread
    std::future<std::pair<bool, bool> > rendered = promise.get_future();
    QThread* const testThread = QThread::currentThread();
    QThreadPool::globalInstance()->start( [node, testThread, &promise]() {
        const bool onPoolThread = QThread::currentThread() != testThread;
        promise.set_value( std::make_pair(bool( NatronTestPlugin::renderFrame(node, 1.) ), onPoolThread) );
    } );

    return rendered.get();
}

bool
canRunTest()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginMultiPAR });
}
} // anon namespace

// At least NATRON_RENDER_THREAD_STACK_SIZE, and never less than the default stack size of new threads
TEST(DeepGraphRender, StackSize)
{
    EXPECT_GE( getRenderThreadStackSize(), (unsigned int)NATRON_RENDER_THREAD_STACK_SIZE );
}

// The stack size applies to the threads that the global pool creates after AppManager::load().
TEST(DeepGraphRender, GlobalThreadPoolStackSize)
{
    EXPECT_EQ( getRenderThreadStackSize(), QThreadPool::globalInstance()->stackSize() );
}

namespace {
// Derives from AbortableThread like RenderThreadTask, GenericSchedulerThread and OfxThread
class TestAbortableThread
    : public QThread
    , public AbortableThread
{
public:
    TestAbortableThread()
        : QThread()
        , AbortableThread(this)
    {
    }

private:
    void run() OVERRIDE {}
};
} // anon namespace

// Every thread that renders derives from AbortableThread, which sets its stack size.
TEST(DeepGraphRender, AbortableThreadStackSize)
{
    TestAbortableThread thread;

    EXPECT_EQ( getRenderThreadStackSize(), thread.stackSize() );
}

// Render a frame of the chain on disk: on a render thread (RenderThreadTask), as NatronRenderer does.
TEST(DeepGraphRender, RenderThread)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    appPTR->clearAllCaches();
    DeepChain chain;
    ASSERT_TRUE( chain.isValid() );

    const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
    NatronTestPlugin::renderSequence(chain.output(), 1, 1);
    EXPECT_EQ( kChainLength, NatronTestPlugin::counter("MultiPAR.render") - rendersBefore );
}

// Render the chain on a thread of the global thread pool, as the viewer does.
TEST(DeepGraphRender, GlobalThreadPool)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    appPTR->clearAllCaches();
    DeepChain chain;
    ASSERT_TRUE( chain.isValid() );

    const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
    const std::pair<bool, bool> result = renderFrameOnGlobalThreadPool( chain.lastFilter() );
    EXPECT_TRUE(result.second) << "the render must run on a thread of the global thread pool";
    EXPECT_TRUE(result.first);
    EXPECT_EQ( kChainLength, NatronTestPlugin::counter("MultiPAR.render") - rendersBefore );
}

namespace {
// Runs on an AbortableThread, like the render threads, and gets GraphDepthGuard::getStackLeft() there
class StackLeftThread
    : public QThread
    , public AbortableThread
{
public:
    std::size_t stackLeft;

    StackLeftThread()
        : QThread()
        , AbortableThread(this)
        , stackLeft(0)
    {
    }

private:
    void run() OVERRIDE
    {
        stackLeft = GraphDepthGuard::getStackLeft();
    }
};
} // anon namespace

// GraphDepthGuard knows the stack bounds of the main thread, of the render threads and of the threads
// of the global thread pool, on every platform: otherwise it falls back to a fixed maximum depth.
TEST(DeepGraphRender, StackBounds)
{
    const std::size_t MB = 1024 * 1024;
    // 8 MB on macOS, on Windows (set at link time) and usually on Linux (ulimit -s), minus the
    // safety margin and what is already used
    const std::size_t mainStackLeft = GraphDepthGuard::getStackLeft();
    EXPECT_GT(mainStackLeft, 4 * MB) << "the stack bounds of the main thread are unknown or wrong";

    // most of the stack of a fresh thread is left
#ifdef __NATRON_WIN32__
    // Qt passes the stack size to CreateThread() as the initial commit: the thread reserves the
    // executable's default stack reserve if it is larger, NATRON_MAIN_THREAD_STACK_SIZE (8 MB, see
    // CMakeLists.txt) since #1446.
    const std::size_t renderStackSize = std::max<std::size_t>(getRenderThreadStackSize(), NATRON_MAIN_THREAD_STACK_SIZE);
#else
    const std::size_t renderStackSize = getRenderThreadStackSize();
#endif
    StackLeftThread thread;
    thread.start();
    thread.wait();
    EXPECT_GT(thread.stackLeft, renderStackSize / 2) << "the stack bounds of a render thread are unknown or wrong";
    EXPECT_LT(thread.stackLeft, renderStackSize);

    std::promise<std::size_t> promise;
    std::future<std::size_t> poolStackLeft = promise.get_future();
    QThreadPool::globalInstance()->start( [&promise]() {
        promise.set_value( GraphDepthGuard::getStackLeft() );
    } );
    const std::size_t poolLeft = poolStackLeft.get();
    EXPECT_GT(poolLeft, renderStackSize / 2) << "the stack bounds of a thread of the global pool are unknown or wrong";
    EXPECT_LT(poolLeft, renderStackSize);
}

// With a maximum depth smaller than the chain, the renders fail with the "Node graph too deep" error
// (#1440), and once the limit is removed the same chain renders: nothing wrong was cached.
TEST(DeepGraphRender, TooDeepIsReported)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    appPTR->clearAllCaches();
    DeepChain chain;
    ASSERT_TRUE( chain.isValid() );

    {
        MaxGraphDepthSetter limit(kChainLength / 2);

        // on the main thread
        testing::internal::CaptureStdout();
        ImagePtr image = NatronTestPlugin::renderFrame(chain.lastFilter(), 1.);
        std::string output = testing::internal::GetCapturedStdout();
        EXPECT_FALSE( bool(image) );
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;
        // the generator and the filters, upstream of the last filter
        EXPECT_NE( std::string::npos, output.find("has a chain of " + std::to_string(kChainLength + 1) + " nodes") ) << output;
        EXPECT_FALSE( GraphDepthGuard::hasFailed() ) << "the outermost guard must reset the state of the thread";

        // the region of definition
        RectD rod;
        testing::internal::CaptureStdout();
        StatusEnum stat = chain.output()->getEffectInstance()->getRegionOfDefinition_public(chain.output()->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, nullptr);
        output = testing::internal::GetCapturedStdout();
        EXPECT_EQ(eStatusFailed, stat);
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;

        // the frame range (#1846), with new hashes, so that nothing is cached: it stops at the limit, before the
        // generator, with the frame range of an effect without inputs
        chain.nodes.front()->incrementKnobsAge();
        const EffectInstancePtr outputEffect = chain.output()->getEffectInstance();
        const int timeDomainsBefore = NatronTestPlugin::counter("Generator.getTimeDomain");
        double first = 0., last = 0.;
        testing::internal::CaptureStdout();
        outputEffect->getFrameRange_public(outputEffect->getHash(), &first, &last);
        output = testing::internal::GetCapturedStdout();
        EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.getTimeDomain") - timeDomainsBefore );
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;
        EXPECT_EQ( (double)std::numeric_limits<int>::min(), first );
        EXPECT_EQ( (double)std::numeric_limits<int>::max(), last );

        // on a thread of the global thread pool
        testing::internal::CaptureStdout();
        std::pair<bool, bool> result = renderFrameOnGlobalThreadPool( chain.lastFilter() );
        output = testing::internal::GetCapturedStdout();
        EXPECT_FALSE(result.first);
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;

        // on a render thread
        const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
        testing::internal::CaptureStdout();
        NatronTestPlugin::renderSequence(chain.output(), 1, 1);
        output = testing::internal::GetCapturedStdout();
        EXPECT_EQ( 0, NatronTestPlugin::counter("MultiPAR.render") - rendersBefore );
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;
    }

    // without the limit, the frame range is computed down to the generator: nothing was cached by the failure
    {
        const EffectInstancePtr outputEffect = chain.output()->getEffectInstance();
        const int timeDomainsBefore = NatronTestPlugin::counter("Generator.getTimeDomain");
        double first = 0., last = 0.;
        outputEffect->getFrameRange_public(outputEffect->getHash(), &first, &last);
        EXPECT_EQ( 1, NatronTestPlugin::counter("Generator.getTimeDomain") - timeDomainsBefore );
    }

    // without the limit, the chain renders on every kind of thread
    int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(chain.lastFilter(), 1.) ) );
    EXPECT_EQ( kChainLength, NatronTestPlugin::counter("MultiPAR.render") - rendersBefore );

    appPTR->clearAllCaches();
    rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
    std::pair<bool, bool> result = renderFrameOnGlobalThreadPool( chain.lastFilter() );
    EXPECT_TRUE(result.first);
    EXPECT_EQ( kChainLength, NatronTestPlugin::counter("MultiPAR.render") - rendersBefore );

    appPTR->clearAllCaches();
    rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
    NatronTestPlugin::renderSequence(chain.output(), 1, 1);
    EXPECT_EQ( kChainLength, NatronTestPlugin::counter("MultiPAR.render") - rendersBefore );
}

namespace {
// The renders of checkVeryDeepChain()
enum class DeepChainRenders
{
    eAllThreads, // on the main thread, on a thread of the global thread pool and on a render thread
    eRenderThread, // on a render thread only, as NatronRenderer does
};

// Each operation on a very deep chain either works or fails with the "Node graph too deep" error.
void
checkVeryDeepChain(const NodePtr& output,
                   const NodePtr& lastFilter,
                   int length,
                   DeepChainRenders threads)
{
    // the region of definition, on the main thread
    {
        RectD rod;
        testing::internal::CaptureStdout();
        StatusEnum stat = output->getEffectInstance()->getRegionOfDefinition_public(output->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, nullptr);
        std::string out = testing::internal::GetCapturedStdout();
        EXPECT_TRUE( (stat == eStatusOK) || isGraphTooDeepError(out) ) << out;
        printStep(stat == eStatusOK ? "region of definition: OK" : "region of definition: too deep");
    }

    // Each render starts from empty caches, so that it renders the whole chain on that thread, and
    // renders all the filters if it works.

    // render on the main thread
    if (threads == DeepChainRenders::eAllThreads) {
        appPTR->clearAllCaches();
        const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
        testing::internal::CaptureStdout();
        ImagePtr image = NatronTestPlugin::renderFrame(lastFilter, 1.);
        std::string out = testing::internal::GetCapturedStdout();
        const int renders = NatronTestPlugin::counter("MultiPAR.render") - rendersBefore;
        EXPECT_TRUE( (image && (renders == length)) || (!image && isGraphTooDeepError(out)) ) << out;
        printStep(image ? "render on the main thread: OK" : "render on the main thread: too deep");
    }

    // render on a thread of the global thread pool
    if (threads == DeepChainRenders::eAllThreads) {
        appPTR->clearAllCaches();
        const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
        testing::internal::CaptureStdout();
        std::pair<bool, bool> result = renderFrameOnGlobalThreadPool(lastFilter);
        std::string out = testing::internal::GetCapturedStdout();
        const int renders = NatronTestPlugin::counter("MultiPAR.render") - rendersBefore;
        EXPECT_TRUE(result.second) << "the render must run on a thread of the global thread pool";
        EXPECT_TRUE( (result.first && (renders == length)) || (!result.first && isGraphTooDeepError(out)) ) << out;
        printStep(result.first ? "render on the global thread pool: OK" : "render on the global thread pool: too deep");
    }

    // render on a render thread, on disk
    {
        appPTR->clearAllCaches();
        const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
        testing::internal::CaptureStdout();
        NatronTestPlugin::renderSequence(output, 1, 1);
        std::string out = testing::internal::GetCapturedStdout();
        const int renders = NatronTestPlugin::counter("MultiPAR.render") - rendersBefore;
        EXPECT_TRUE( (renders == length) || isGraphTooDeepError(out) ) << out;
        printStep(isGraphTooDeepError(out) ? "render on a render thread: too deep" : "render on a render thread: OK");
    }

    // the frame range, on the main thread, with new hashes so that nothing is cached (#1846)
    {
        NodePtr top = lastFilter;
        while ( top->getInput(0) ) {
            top = top->getInput(0);
        }
        top->incrementKnobsAge();
        const EffectInstancePtr outputEffect = output->getEffectInstance();
        const int timeDomainsBefore = NatronTestPlugin::counter("Generator.getTimeDomain");
        double first = 0., last = 0.;
        testing::internal::CaptureStdout();
        outputEffect->getFrameRange_public(outputEffect->getHash(), &first, &last);
        std::string out = testing::internal::GetCapturedStdout();
        const bool computed = NatronTestPlugin::counter("Generator.getTimeDomain") > timeDomainsBefore;
        EXPECT_TRUE( computed || isGraphTooDeepError(out) ) << out;
        printStep(computed ? "frame range: OK" : "frame range: too deep");
    }
}
} // anon namespace

// A chain of getVeryDeepChainLength() filters, deeper than the stack allows: building it (the refresh
// of its input-related data, and the connection of its output), a change at its top, its
// reconnection (which refreshes the hash and the metadata downstream), its region of definition, its
// renders, and saving and loading it work or report the "Node graph too deep" error, but never crash
// (#1440).
TEST(DeepGraphRender, VeryDeepChain)
{
    if ( !canRunTest() ) {
        return;
    }
    appPTR->clearAllCaches();
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const QString path = dir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("deep.ntp");
    // declared after dir, so that the project is reset before the directory it was saved to is removed
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const ProjectPtr& project = smallProject.project;
    ASSERT_EQ( 0, (int)project->getNodes().size() );
    {
        Format format;
        project->getProjectDefaultFormat(&format);
        EXPECT_EQ( 16, format.width() );
        EXPECT_EQ( 16, format.height() );
    }
    const int length = getVeryDeepChainLength();
    std::string outputName, lastFilterName;

    printStep("start");
    {
        DeepChain chain(length);
        ASSERT_TRUE( chain.isValid() );
        printStep("chain built");

        // changing the generator changes the hash of every node downstream
        const U64 hashBefore = chain.output()->getHashValue();
        chain.nodes.front()->incrementKnobsAge();
        EXPECT_NE( hashBefore, chain.output()->getHashValue() );
        printStep("hash changed");

        // reconnecting the generator refreshes the hash, the metadata and the other data of every node
        // downstream, recursively
        ASSERT_TRUE( Project::disconnectNodes(chain.nodes[0], chain.nodes[1]) );
        ASSERT_TRUE( Project::connectNodes(0, chain.nodes[0], chain.nodes[1]) );
        EXPECT_EQ( chain.nodes[0], chain.nodes[1]->getInput(0) );
        printStep("generator reconnected");

        checkVeryDeepChain(chain.output(), chain.lastFilter(), length, DeepChainRenders::eAllThreads);

        outputName = chain.output()->getScriptName();
        lastFilterName = chain.lastFilter()->getScriptName();
        ASSERT_TRUE( project->saveProject(path, name, 0) );
        printStep("project saved");
    }
    printStep("chain destroyed");
    ASSERT_TRUE( project->loadProject(path, name) );
    printStep("project loaded");
    NodePtr output = project->getNodeByName(outputName);
    NodePtr lastFilter = project->getNodeByName(lastFilterName);
    ASSERT_TRUE( bool(output) );
    ASSERT_TRUE( bool(lastFilter) );
    EXPECT_EQ( length + 2, (int)project->getNodes().size() );

    // the loaded chain: its region of definition and one render (the other renders run the same
    // code as before the save)
    checkVeryDeepChain(output, lastFilter, length, DeepChainRenders::eRenderThread);
}

// The time to render a chain is linear in its length. renderRoI() walked the whole graph upstream of
// each node it rendered (in isFrameVaryingOrAnimated_Recursive(), and to copy the render args of every
// node of the project), so that the render of a chain was quadratic in its length: 5000 filters took
// 30 s on Linux CI.
TEST(DeepGraphRender, RenderTimeIsLinear)
{
    if ( !canRunTest() ) {
        return;
    }
    // Below the limit of GraphDepthGuard: a chain of 2000 filters rendered on macOS arm64. In unoptimized builds,
    // whose stack frames are larger, the limit is about 600 filters and the chains are a third as long (as
    // kChainLength): 1200 filters were "too deep" there (#2125).
    const int longLength = 1200 / kStackFrameScale;
    const int shortLength = longLength / 24;
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");

    // the shortest of best and of a few renders of a chain, each from empty caches. One chain at a time: the
    // render used to walk every node of the project for each rendered node.
    const auto renderTime = [](int length, double best) {
        DeepChain chain(length);
        EXPECT_TRUE( chain.isValid() );
        for (int i = 0; chain.isValid() && i < 5; ++i) {
            appPTR->clearAllCaches();
            const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(chain.lastFilter(), 1.) ) );
            best = std::min( best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() );
        }

        return best;
    };
    // 24 times longer if linear, 576 times if quadratic. Measured on macOS arm64: 30 to 38 times, and
    // 140 times with only the walk of isFrameVaryingOrAnimated_Recursive() quadratic.
    // A loaded machine only makes a render longer, and the load may change between the short chain and the long one: over
    // the limit, both are measured again, and the shortest times of all the rounds are compared. They get closer to the
    // times of an idle machine, so that a render that isn't linear stays over the limit.
    const double limit = 80.;
    double shortTime = std::numeric_limits<double>::infinity();
    double longTime = std::numeric_limits<double>::infinity();
    for (int round = 0; round < 5; ++round) {
        shortTime = renderTime(shortLength, shortTime);
        longTime = renderTime(longLength, longTime);
        if (longTime < limit * shortTime) {
            break;
        }
        std::cerr << "DeepGraphRender: round " << round + 1 << ": " << longTime / shortTime << " times longer" << std::endl;
    }
    EXPECT_LT(longTime, limit * shortTime) << "rendering " << shortLength << " filters took " << shortTime
                                        << " s, and " << longLength << " filters " << longTime << " s";
    std::cerr << "DeepGraphRender: rendering " << shortLength << " filters took " << shortTime << " s, and "
              << longLength << " filters " << longTime << " s" << std::endl;
}

// Connecting the nodes of a chain one at a time, as a script or the user does, gives render args to O(1) nodes per
// connection: the "input changed" action of each new filter got render args on the whole chain upstream of it, so that
// building a chain of n filters was quadratic (4000 filters took 43 s on macOS arm64, #1845). The render args are
// counted, not timed, so that a slow machine can't make the test fail.
TEST(DeepGraphRender, ConnectingAChainIsLinear)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int shortLength = 100;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;

    // the nodes that got render args while length filters were connected one at a time after a generator
    const auto renderArgsOfConnections = [](int length) {
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        NatronTest::NodeScope scope;
        NodePtr previous = scope.add( createChainNode(kNatronTestPluginGenerator) );
        EXPECT_TRUE( bool(previous) );
        unsigned long long count = 0;
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        for (int i = 0; previous && i < length; ++i) {
            NodePtr filter = scope.add( createChainNode(kNatronTestPluginMultiPAR) );
            EXPECT_TRUE( bool(filter) );
            if (!filter) {
                break;
            }
            const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
            EXPECT_TRUE( project->connectNodes(0, previous, filter) );
            count += ParallelRenderArgsSetter::getNodesSetUpCount() - before;
            previous = filter;
        }
        std::cerr << "DeepGraphRender: creating and connecting " << length << " filters took "
                  << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s, "
                  << count << " nodes got render args" << std::endl;

        return count;
    };
    const unsigned long long shortCount = renderArgsOfConnections(shortLength);
    const unsigned long long longCount = renderArgsOfConnections(longLength);
    // 1 node per connection: the new filter; 5150 and 501500 nodes when the whole chain upstream got render args
    EXPECT_EQ( (unsigned long long)shortLength, shortCount );
    EXPECT_EQ( (unsigned long long)longLength, longCount );
    EXPECT_TRUE( NatronTest::growsLinearly(shortCount, longCount) ) << "render args given by " << shortLength << " and "
                                                                    << longLength << " connections";
}

// After the creation of a node tree (a paste, a clone, a PyPlug instance, a Python project), each effect whose inputs
// were connected gets an instanceChanged (AppInstance::notifyInputsConnectedInNodeTree(), #1100), which needs the render
// thread storage of its tree. It is set once per tree, as after a project load, not once per effect, which set up the
// whole chain upstream of each of them: O(n^2) on a chain of n effects (#2289).
TEST(DeepGraphRender, InstanceChangedAfterANodeTreeIsLinear)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int shortLength = 50;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;

    // the nodes that got render args when the effects of a chain of length filters, created and connected as one node
    // tree, were told that their inputs are connected
    const auto renderArgsAfterNodeTree = [](int length) {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        ProjectPtr project = app->getProject();
        NatronTest::NodeScope scope;
        {
            CreatingNodeTreeFlag_RAII creatingNodeTree(app);
            NodePtr previous = scope.add( createChainNode(kNatronTestPluginGenerator) );
            EXPECT_TRUE( bool(previous) );
            for (int i = 0; previous && i < length; ++i) {
                NodePtr filter = scope.add( createChainNode(kNatronTestPluginMultiPAR) );
                EXPECT_TRUE( filter && project->connectNodes(0, previous, filter) );
                previous = filter;
            }
        }
        const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
        // computes the clip preferences of the tree, then tells the effects
        project->forceComputeInputDependentDataOnAllTrees();

        return ParallelRenderArgsSetter::getNodesSetUpCount() - before;
    };
    const unsigned long long shortCount = renderArgsAfterNodeTree(shortLength);
    const unsigned long long longCount = renderArgsAfterNodeTree(longLength);
    EXPECT_TRUE( NatronTest::growsLinearly(shortCount, longCount) ) << "render args given after node trees of " << shortLength
                                                                    << " and " << longLength << " filters";
}

// The "input changed" action of an effect that looks upstream (it reads the frame rate and the region of definition of
// its Source, as writers do) still gets the render args of the whole tree (#1845): reading its input (the frame rate
// first) sets up the tree, once, and the action gets the region of the input. "setFromSource" is off, so that the
// action sets no parameter: the change of a parameter that reads upstream sets up the tree on its own, and would hide a
// missed set-up (see ChangingAParameterThatLooksUpstreamSetsUpTheTree).
TEST(DeepGraphRender, ConnectingAnEffectThatLooksUpstreamSetsUpTheTree)
{
    const char* const projectLoadID = "net.natron.test.ProjectLoad";
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ projectLoadID }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int length = 20;
    DeepChain chain(length);
    ASSERT_TRUE( chain.isValid() );
    NatronTest::NodeScope scope;
    const NodePtr effect = scope.add( createChainNode(projectLoadID) );
    ASSERT_TRUE( bool(effect) );
    KnobBoolPtr setFromSource = std::dynamic_pointer_cast<KnobBool>( effect->getKnobByName("setFromSource") );
    ASSERT_TRUE( bool(setFromSource) );
    setFromSource->setValue(false);

    // the region of definition of the input of the effect
    const EffectInstancePtr input = chain.lastFilter()->getEffectInstance();
    RectD inputRoD;
    ASSERT_NE( eStatusFailed, input->getRegionOfDefinition_public(input->getHash(), effect->getApp()->getTimeLine()->currentFrame(),
                                                                  RenderScale::identity, ViewIdx(0), &inputRoD, nullptr) );
    ASSERT_FALSE( inputRoD.isNull() );

    const int rodBefore = NatronTestPlugin::counter("ProjectLoad.rod");
    const int rodWidthBefore = NatronTestPlugin::counter("ProjectLoad.rodWidth");
    const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
    ASSERT_TRUE( effect->getApp()->getProject()->connectNodes(0, chain.lastFilter(), effect) );
    const unsigned long long count = ParallelRenderArgsSetter::getNodesSetUpCount() - before;
    // the action got the region of definition of its input
    EXPECT_EQ( rodBefore + 1, NatronTestPlugin::counter("ProjectLoad.rod") );
    EXPECT_EQ( rodWidthBefore + (int)(inputRoD.width() + 0.5), NatronTestPlugin::counter("ProjectLoad.rodWidth") );
    // the effect, the filters and the generator, once each (the DiskCache node at the end of the chain is not
    // upstream); 1 if no read of the input set up the tree
    EXPECT_EQ(length + 2, (int)count);
}

namespace {
// How renderArgsOfParameterChanges() sets the parameters
enum class ParameterChange
{
    eValue,
    eExpression // a Python expression, which setExpression() evaluates (#1791)
};

// The nodes that got render args while the parameter name was set on each filter of a chain of length
// net.natron.test.Params filters (one at a time, as a script does)
unsigned long long
renderArgsOfParameterChanges(int length,
                             const char* name,
                             ParameterChange change = ParameterChange::eValue)
{
    DeepChain chain(length, kNatronTestPluginParams);
    EXPECT_TRUE( chain.isValid() );
    unsigned long long count = 0;
    for (int i = 1; chain.isValid() && i <= length; ++i) {
        KnobIPtr knob = chain.nodes[i]->getKnobByName(name);
        KnobDouble* isDouble = dynamic_cast<KnobDouble*>( knob.get() );
        KnobInt* isInt = dynamic_cast<KnobInt*>( knob.get() );
        EXPECT_TRUE(isDouble || isInt) << name;
        if (!isDouble && !isInt) {
            break;
        }
        const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
        if (change == ParameterChange::eExpression) {
            knob->setExpression(0, isDouble ? "0.5" : "5", false /*hasRetVariable*/, true /*failIfInvalid*/);
        } else if (isDouble) {
            isDouble->setValue(0.5);
        } else {
            isInt->setValue(5);
        }
        count += ParallelRenderArgsSetter::getNodesSetUpCount() - before;
    }
    std::cerr << "DeepGraphRender: setting " << ( change == ParameterChange::eExpression ? "an expression on " : "" ) << name
              << " on each of " << length << " filters gave render args to " << count << " nodes" << std::endl;

    return count;
}
} // anon namespace

// Setting a parameter of each node of a chain, as a script does, gives render args to O(1) nodes per change: the
// "instance changed" action of each node got render args on the whole chain upstream of it, so that a script that sets
// a parameter on each node of a chain, or a slider drag at the bottom of a long tree, was quadratic (#2185). Counted,
// not timed, as in ConnectingAChainIsLinear.
TEST(DeepGraphRender, SettingAParameterOnEachNodeOfAChainIsLinear)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int shortLength = 20;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;
    const unsigned long long shortCount = renderArgsOfParameterChanges(shortLength, "doubleFrom");
    const unsigned long long longCount = renderArgsOfParameterChanges(longLength, "doubleFrom");

    // 1 node per change: the node; 230 and 20300 nodes when the whole chain upstream got render args
    EXPECT_EQ( (unsigned long long)shortLength, shortCount );
    EXPECT_EQ( (unsigned long long)longLength, longCount );
    EXPECT_TRUE( NatronTest::growsLinearly(shortCount, longCount) ) << "render args given by " << shortLength << " and "
                                                                    << longLength << " parameter changes";
}

// The same with an expression on each parameter, as the script of #2213 sets: setExpression() evaluates the expression
// and changes the parameter as setValue() does (#1791), with O(1) render args per change, and the default layers of the
// project, which the metadata refresh reads, are decoded once at most (they were decoded at each call, #2213).
TEST(DeepGraphRender, SettingAnExpressionOnEachNodeOfAChainIsLinear)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const int shortLength = 20;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;
    project->getProjectDefaultLayers(); // decoded, if it was not yet
    project->takeDefaultLayersDecodeCountForTesting();
    const unsigned long long shortCount = renderArgsOfParameterChanges(shortLength, "doubleFrom", ParameterChange::eExpression);
    const unsigned long long longCount = renderArgsOfParameterChanges(longLength, "doubleFrom", ParameterChange::eExpression);

    // at most the node per change (no render args at all now: the evaluation of a constant expression reads nothing
    // upstream); 230 and 20300 nodes if the whole chain upstream got render args
    EXPECT_LE( shortCount, (unsigned long long)shortLength );
    EXPECT_LE( longCount, (unsigned long long)longLength );
    EXPECT_LE( project->takeDefaultLayersDecodeCountForTesting(), 1u ) << "default layers decoded while expressions were set";

    // an expression on a parameter that drives the metadata, at the top of the chain: the metadata of every node
    // downstream is refreshed, which reads the default layers several times per node
    DeepChain chain(longLength, kNatronTestPluginParams);
    ASSERT_TRUE( chain.isValid() );
    KnobBoolPtr disabled = chain.nodes[1]->getDisabledKnob();
    ASSERT_TRUE( bool(disabled) );
    project->takeDefaultLayersDecodeCountForTesting();
    disabled->setExpression(0, "1", false /*hasRetVariable*/, true /*failIfInvalid*/);
    EXPECT_TRUE( chain.nodes[1]->isNodeDisabled() );
    EXPECT_LE( project->takeDefaultLayersDecodeCountForTesting(), 1u ) << "default layers decoded while the expression of "
                                                                       << "a node at the top of a chain of " << longLength
                                                                       << " nodes was set";
    disabled->clearExpression(0, true);
}

// The same when the "instance changed" action of the change sets another parameter of the node, as many plug-ins do
// ("chainSource" sets "chainTarget"): the change of that parameter, inside the action, made render args of its own,
// which set up the whole tree of the first change, still unused (#2185). It only gets the render args of the node
// now, and the two trees are set up together if the action uses an input.
TEST(DeepGraphRender, SettingAParameterThatSetsAnotherIsLinear)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int shortLength = 20;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;
    const unsigned long long shortCount = renderArgsOfParameterChanges(shortLength, "chainSource");
    const unsigned long long longCount = renderArgsOfParameterChanges(longLength, "chainSource");

    // 2 per change: the node, for each of the two parameters
    EXPECT_EQ( 2ULL * shortLength, shortCount );
    EXPECT_EQ( 2ULL * longLength, longCount );
    EXPECT_TRUE( NatronTest::growsLinearly(shortCount, longCount) ) << "render args given by " << shortLength << " and "
                                                                    << longLength << " parameter changes";
}

// The "instance changed" action of a parameter change that looks upstream (it reads the region of definition of its
// Source, as an analysis button does) still gets the render args of the whole tree: reading its input sets up the
// tree, once, and the action gets the region of the input (#2185), as ConnectingAnEffectThatLooksUpstreamSetsUpTheTree
// checks for the "input changed" action.
TEST(DeepGraphRender, ChangingAParameterThatLooksUpstreamSetsUpTheTree)
{
    const char* const projectLoadID = "net.natron.test.ProjectLoad";
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ projectLoadID }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int length = 20;
    DeepChain chain(length);
    ASSERT_TRUE( chain.isValid() );
    NatronTest::NodeScope scope;
    const NodePtr effect = scope.add( createChainNode(projectLoadID) );
    ASSERT_TRUE( bool(effect) );
    KnobBoolPtr setFromSource = std::dynamic_pointer_cast<KnobBool>( effect->getKnobByName("setFromSource") );
    KnobBoolPtr readSource = std::dynamic_pointer_cast<KnobBool>( effect->getKnobByName("readSource") );
    ASSERT_TRUE(setFromSource && readSource);
    setFromSource->setValue(false);
    ASSERT_TRUE( effect->getApp()->getProject()->connectNodes(0, chain.lastFilter(), effect) );

    // the region of definition of the input of the effect
    const EffectInstancePtr input = chain.lastFilter()->getEffectInstance();
    RectD inputRoD;
    ASSERT_NE( eStatusFailed, input->getRegionOfDefinition_public(input->getHash(), effect->getApp()->getTimeLine()->currentFrame(),
                                                                  RenderScale::identity, ViewIdx(0), &inputRoD, nullptr) );
    ASSERT_FALSE( inputRoD.isNull() );

    const int rodBefore = NatronTestPlugin::counter("ProjectLoad.paramRoD");
    const int rodWidthBefore = NatronTestPlugin::counter("ProjectLoad.paramRoDWidth");
    const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
    readSource->setValue(true);
    const unsigned long long count = ParallelRenderArgsSetter::getNodesSetUpCount() - before;
    // the action got the region of definition of its input
    EXPECT_EQ( rodBefore + 1, NatronTestPlugin::counter("ProjectLoad.paramRoD") );
    EXPECT_EQ( rodWidthBefore + (int)(inputRoD.width() + 0.5), NatronTestPlugin::counter("ProjectLoad.paramRoDWidth") );
    // the effect, the filters and the generator, once each; 1 if no read of the input set up the tree
    EXPECT_EQ(length + 2, (int)count);
}

// The same when the parameter change sets another parameter of the node in its action (#2185), the nested setter of
// render args keeping the tree of the first change pending:
// - "chainRead" = 1 sets "readSource", whose change reads Source: the nested setter sets up the tree of the first
//   change, then its own, from inside its own action;
// - "chainRead" = 2 sets "frameRate", whose change reads nothing, then reads Source: the nested setter, unused, makes
//   the tree of the first change pending again, which the read sets up.
// Each time, the action gets the region of definition of the input.
TEST(DeepGraphRender, ChangingAParameterThatSetsAnotherAndLooksUpstreamSetsUpTheTree)
{
    const char* const projectLoadID = "net.natron.test.ProjectLoad";
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ projectLoadID }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int length = 20;
    DeepChain chain(length);
    ASSERT_TRUE( chain.isValid() );
    const EffectInstancePtr input = chain.lastFilter()->getEffectInstance();
    RectD inputRoD;
    ASSERT_NE( eStatusFailed, input->getRegionOfDefinition_public(input->getHash(), input->getApp()->getTimeLine()->currentFrame(),
                                                                  RenderScale::identity, ViewIdx(0), &inputRoD, nullptr) );
    ASSERT_FALSE( inputRoD.isNull() );

    // the trees set up: one of each setter for chainRead 1 (both read Source), one for chainRead 2; plus the two roots
    const int treeSize = length + 2; // the effect, the filters and the generator
    const struct
    {
        int chainRead;
        int nodesSetUp;
    } cases[] = { { 1, 2 * treeSize }, { 2, treeSize + 1 } };
    for (const auto& c : cases) {
        NatronTest::NodeScope scope;
        const NodePtr effect = scope.add( createChainNode(projectLoadID) );
        ASSERT_TRUE( bool(effect) );
        KnobBoolPtr setFromSource = std::dynamic_pointer_cast<KnobBool>( effect->getKnobByName("setFromSource") );
        KnobIntPtr chainRead = std::dynamic_pointer_cast<KnobInt>( effect->getKnobByName("chainRead") );
        ASSERT_TRUE(setFromSource && chainRead);
        setFromSource->setValue(false);
        ASSERT_TRUE( effect->getApp()->getProject()->connectNodes(0, chain.lastFilter(), effect) );

        const int rodBefore = NatronTestPlugin::counter("ProjectLoad.paramRoD");
        const int rodWidthBefore = NatronTestPlugin::counter("ProjectLoad.paramRoDWidth");
        const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
        chainRead->setValue(c.chainRead);
        const unsigned long long count = ParallelRenderArgsSetter::getNodesSetUpCount() - before;
        EXPECT_EQ( rodBefore + 1, NatronTestPlugin::counter("ProjectLoad.paramRoD") ) << "chainRead " << c.chainRead;
        EXPECT_EQ( rodWidthBefore + (int)(inputRoD.width() + 0.5), NatronTestPlugin::counter("ProjectLoad.paramRoDWidth") )
                << "chainRead " << c.chainRead;
        EXPECT_EQ(c.nodesSetUp, (int)count) << "chainRead " << c.chainRead;
    }
}

// The region of definition and the frame range of a Dot (and of the other effects that use the default
// implementations of EffectInstance) are those of its input, from the cache of the input: the RoD of
// the input was cached under the hash of the Dot, which the lookups of the input never find, and its
// frame range was not cached, so that the RoD and the frame range of a chain of Dots were computed
// again over the whole chain upstream of each Dot, quadratic in the length of the chain.
TEST(DeepGraphRender, DotsUseTheCacheOfTheirInput)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int length = 3;
    DeepChain chain(length, PLUGINID_NATRON_DOT);
    ASSERT_TRUE( chain.isValid() );
    // new hashes: nothing is cached yet
    chain.nodes.front()->incrementKnobsAge();

    const EffectInstancePtr lastDot = chain.lastFilter()->getEffectInstance();
    RectD rod;
    ASSERT_EQ( eStatusOK, lastDot->getRegionOfDefinition_public(lastDot->getHash(), 1., RenderScale::identity, ViewIdx(0), &rod, nullptr) );
    // the generator and the Dots upstream of the last one
    for (int i = 0; i < length; ++i) {
        const EffectInstancePtr effect = chain.nodes[i]->getEffectInstance();
        RectD cached;
        EXPECT_EQ( eStatusOK, effect->getRegionOfDefinitionFromCache(effect->getHash(), 1., RenderScale::identity, ViewIdx(0), &cached, nullptr) )
                << "the RoD of " << chain.nodes[i]->getScriptName() << " is not in its cache";
        EXPECT_EQ(rod, cached);
    }

    // the frame range of each Dot, from the last one: the time domain of the generator is computed once
    const int before = NatronTestPlugin::counter("Generator.getTimeDomain");
    for (int i = length; i > 0; --i) {
        const EffectInstancePtr effect = chain.nodes[i]->getEffectInstance();
        double first = 0., last = 0.;
        effect->getFrameRange_public(effect->getHash(), &first, &last);
    }
    EXPECT_EQ( 1, NatronTestPlugin::counter("Generator.getTimeDomain") - before );
}

// A chain of Dot nodes, which are identities: renderRoI goes straight to the input. Rendering very
// deep Dot chains is still quadratic (tryConcatenateTransforms() walks up through every Dot, an
// identity transform, for each node), so this uses a shorter chain (the test takes 0.6 s with 1000
// Dots on macOS arm64, 1.1 s with 1500), still deeper than the 440 nodes that overflowed 512 KB
// stacks (#1434), and a lower maximum depth.
TEST(DeepGraphRender, DotChain)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const int length = 1000 / kStackFrameScale;
    appPTR->clearAllCaches();
    DeepChain chain(length, PLUGINID_NATRON_DOT);
    ASSERT_TRUE( chain.isValid() );

    {
        MaxGraphDepthSetter limit(length / 3);

        testing::internal::CaptureStdout();
        std::pair<bool, bool> result = renderFrameOnGlobalThreadPool( chain.lastFilter() );
        std::string output = testing::internal::GetCapturedStdout();
        EXPECT_FALSE(result.first);
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;

        testing::internal::CaptureStdout();
        NatronTestPlugin::renderSequence(chain.output(), 1, 1);
        output = testing::internal::GetCapturedStdout();
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;
    }

    // without the limit, the chain renders
    int rendersBefore = NatronTestPlugin::counter("Generator.render");
    std::pair<bool, bool> result = renderFrameOnGlobalThreadPool( chain.lastFilter() );
    EXPECT_TRUE(result.first);
    EXPECT_LT( 0, NatronTestPlugin::counter("Generator.render") - rendersBefore );

    appPTR->clearAllCaches();
    rendersBefore = NatronTestPlugin::counter("Generator.render");
    testing::internal::CaptureStdout();
    NatronTestPlugin::renderSequence(chain.output(), 1, 1);
    std::string output = testing::internal::GetCapturedStdout();
    EXPECT_FALSE( isGraphTooDeepError(output) ) << output;
    EXPECT_LT( 0, NatronTestPlugin::counter("Generator.render") - rendersBefore );
}

namespace {
// The hash propagation of Node::computeHash() was a recursion until #1611. This is that recursion, written with the
// public API, so that the test checks that the iterative version gives the same hashes.

typedef std::map<const Node*, U64> HashMap;

// Node::computeHashInternal() for the nodes of these tests (no Viewer, no RotoPaint), where the hash
// of each input is read from hashes
U64
referenceNodeHash(const NodePtr& node,
                  const HashMap& hashes)
{
    Hash64 hash;

    hash.append( node->getKnobsAge() );
    for (int i = 0; i < node->getNInputs(); ++i) {
        NodePtr input = node->getInput(i);
        if (input) {
            hash.append( hashes.at( input.get() ) + (U32)i );
        }
    }
    Hash64_appendQString( &hash, QString::fromUtf8( node->getScriptName().c_str() ) );
    hash.append( node->getApp()->getProject()->getProjectCreationTime() );
    hash.append( node->getApp()->getProject()->getCacheIDTag() );
    hash.append( static_cast<U64>( node->getApp()->getProject()->getAlphaToColor() ) );
    hash.computeHash();

    return hash.value();
}

// The former Node::computeHashRecursive(): hashes holds the hash of every node before the change,
// and gets the new ones.
void
referenceComputeHashRecursive(const NodePtr& node,
                              std::list<const Node*>& marked,
                              HashMap& hashes)
{
    if ( std::find( marked.begin(), marked.end(), node.get() ) != marked.end() ) {
        return;
    }
    const U64 oldHash = hashes.at( node.get() );
    const U64 newHash = referenceNodeHash(node, hashes);
    hashes[node.get()] = newHash;
    marked.push_back( node.get() );
    if (oldHash == newHash) {
        return;
    }
    NodesList outputs;
    node->getOutputsWithGroupRedirection(outputs);
    for (NodesList::iterator it = outputs.begin(); it != outputs.end(); ++it) {
        referenceComputeHashRecursive(*it, marked, hashes);
    }
}

ParallelRenderArgsSetter*
makeRenderArgs(const NodePtr& root,
               const AbortableRenderInfoPtr& abortInfo)
{
    return new ParallelRenderArgsSetter( 1., ViewIdx(0),
                                         true, // isRenderUserInteraction
                                         false, // isSequential
                                         abortInfo,
                                         root, // tree root
                                         0, // texture index
                                         root->getApp()->getTimeLine().get(),
                                         NodePtr(), // rotoPaint node
                                         false, // isAnalysis
                                         false, // isDraft
                                         RenderStatsPtr() );
}

// Sets up the render args of the tree of root on the calling thread, and checks the visits count of
// the first and last node of the chain: they are only reached through the inputs, once.
bool
setRenderArgsOfChain(const NodePtr& root,
                     const NodePtr& first)
{
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    std::unique_ptr<ParallelRenderArgsSetter> setter( makeRenderArgs(root, abortInfo) );
    ParallelRenderArgsPtr rootArgs = root->getEffectInstance()->getParallelRenderArgsTLS();
    ParallelRenderArgsPtr firstArgs = first->getEffectInstance()->getParallelRenderArgsTLS();

    return rootArgs && firstArgs && (rootArgs->visitsCount == 1) && (firstArgs->visitsCount == 1);
}

// Sets up the render args of the tree of root on the calling thread, as a render does, and asks first whether to cache
// its output, as renderRoI() does: Node::shouldCacheOutput() walks downstream of first through every identity node (the
// Dot nodes of the chain) to the first node that is not one (addIdentityNodesDownstream(), a recursion before #1611).
// Returns true once it is done (whether to cache doesn't matter here).
bool
askCachingOfChain(const NodePtr& root,
                  const NodePtr& first)
{
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    std::unique_ptr<ParallelRenderArgsSetter> setter( makeRenderArgs(root, abortInfo) );

    first->shouldCacheOutput(false /*isFrameVaryingOrAnimated*/, 1., ViewIdx(0), 1 /*visitsCount*/);

    return true;
}
} // anon namespace

// The iterative traversals (#1611) give the same render args and the same hashes as the former
// recursions, on a graph where the order of the visits matters: the hash of a node reached through
// two paths is computed when the first path reaches it, with the hash that the other path has not
// updated yet.
//
//  Generator --> A (MultiPAR) --> M (MultiPAR, inputs A and B) --> P (Params) --> Dot --> DiskCache
//            \-> B (MultiPAR) -/
//
// An expression of P reads X (Params, not connected).
TEST(DeepGraphRender, IterativeTraversalsKeepResults)
{
    if ( !canRunTest() ) {
        return;
    }
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    std::vector<NodePtr> nodes;
    struct Destroy
    {
        std::vector<NodePtr>& nodes;
        // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure that
        // names the node, and the teardown goes on with the next node, as in NatronTest::NodeScope (the
        // SmallProjectScope then resets the project)
        ~Destroy()
        {
            for (std::vector<NodePtr>::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                try {
                    const KnobsVec& knobs = (*it)->getKnobs();
                    for (KnobsVec::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
                        for (int i = 0; i < (*k)->getDimension(); ++i) {
                            if ( !(*k)->getExpression(i).empty() ) {
                                (*k)->clearExpression(i, true);
                            }
                        }
                    }
                } catch (const std::exception& e) {
                    ADD_FAILURE() << "clearing the expressions of " << (*it)->getScriptName_mt_safe() << ": " << e.what();
                } catch (...) {
                    ADD_FAILURE() << "clearing the expressions of " << (*it)->getScriptName_mt_safe() << ": unknown exception";
                }
            }
            for (std::vector<NodePtr>::reverse_iterator it = nodes.rbegin(); it != nodes.rend(); ++it) {
                try {
                    (*it)->destroyNode(true, false);
                } catch (const std::exception& e) {
                    ADD_FAILURE() << "destroying node " << (*it)->getScriptName_mt_safe() << ": " << e.what();
                } catch (...) {
                    ADD_FAILURE() << "destroying node " << (*it)->getScriptName_mt_safe() << ": unknown exception";
                }
            }
        }
    } destroy = { nodes };
    const char* ids[] = { kNatronTestPluginGenerator, kNatronTestPluginMultiPAR, kNatronTestPluginMultiPAR, kNatronTestPluginMultiPAR,
                          kNatronTestPluginParams, PLUGINID_NATRON_DOT, PLUGINID_NATRON_DISKCACHE, kNatronTestPluginParams
                        };
    for (std::size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        NodePtr node = createChainNode(ids[i]);
        ASSERT_TRUE( bool(node) ) << ids[i];
        nodes.push_back(node);
    }
    const NodePtr generator = nodes[0], a = nodes[1], b = nodes[2], m = nodes[3], p = nodes[4], dot = nodes[5], output = nodes[6], x = nodes[7];
    ASSERT_LE( 2, m->getNInputs() );
    ASSERT_LE( 1, p->getNInputs() );
    ProjectPtr project = generator->getApp()->getProject();
    ASSERT_TRUE( project->connectNodes(0, generator, a) );
    ASSERT_TRUE( project->connectNodes(0, generator, b) );
    ASSERT_TRUE( project->connectNodes(0, a, m) );
    ASSERT_TRUE( project->connectNodes(1, b, m) );
    ASSERT_TRUE( project->connectNodes(0, m, p) );
    ASSERT_TRUE( project->connectNodes(0, p, dot) );
    ASSERT_TRUE( project->connectNodes(0, dot, output) );
    KnobDoublePtr pTo = std::dynamic_pointer_cast<KnobDouble>( p->getKnobByName("doubleTo") );
    ASSERT_TRUE( bool(pTo) );
    pTo->setExpression(0, x->getScriptName_mt_safe() + ".doubleFrom.get()",
                       false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( pTo->getExpression(0).empty() );

    // the render args, as with the former recursion: the visits count of a node upstream is its number of connections
    // downstream (the generator has two), and X, read by an expression, has render args but no visit
    {
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
        std::unique_ptr<ParallelRenderArgsSetter> setter( makeRenderArgs(output, abortInfo) );
        const int expectedVisits[] = { 2, 1, 1, 1, 1, 1, 1, 0 }; // in the order of nodes
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            ParallelRenderArgsPtr args = nodes[i]->getEffectInstance()->getParallelRenderArgsTLS();
            ASSERT_TRUE( bool(args) ) << nodes[i]->getScriptName();
            EXPECT_EQ(expectedVisits[i], args->visitsCount) << nodes[i]->getScriptName();
        }
    }

    // the hashes: change the generator, and compare with the former recursion
    HashMap hashes;
    for (std::vector<NodePtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        hashes[it->get()] = (*it)->getHashValue();
    }
    // check referenceNodeHash(): the graph is up to date
    for (std::vector<NodePtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        ASSERT_EQ( hashes[it->get()], referenceNodeHash(*it, hashes) ) << (*it)->getScriptName();
    }
    generator->incrementKnobsAge();
    {
        std::list<const Node*> marked;
        referenceComputeHashRecursive(generator, marked, hashes);
    }
    HashMap actual;
    for (std::vector<NodePtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        actual[it->get()] = (*it)->getHashValue();
    }
    for (std::vector<NodePtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        EXPECT_EQ( hashes[it->get()], actual[it->get()] ) << (*it)->getScriptName();
    }
    EXPECT_EQ( x->getHashValue(), hashes[x.get()] );
    // The test depends on the order: M was computed through A, before B changed.
    EXPECT_NE( actual[m.get()], referenceNodeHash(m, actual) ) << "the order of the visits does not matter in this graph";
}

namespace {
// The length of the Dot chain of VeryDeepDotChainRenderArgsAndHash: 1.6 times the depth at which the former recursions
// overflowed the stack with little stack left (1871 nodes for the hash propagation and 1570 for the upstream traversal
// of ParallelRenderArgsSetter, macOS arm64; see #1627).
const int kVeryDeepDotChainLength = 3000;

// The stack size of the thread that sets up the render args in VeryDeepDotChainRenderArgsAndHash
const unsigned int kSmallStackSize = 256 * 1024;

// A thread with a stack of kSmallStackSize bytes, which runs a function
class SmallStackThread
    : public QThread
{
public:
    explicit SmallStackThread(const std::function<void()>& f)
        : QThread()
        , _f(f)
    {
        setStackSize(kSmallStackSize);
    }

private:
    void run() OVERRIDE
    {
        _f();
    }

    std::function<void()> _f;
};

// see callWithLittleStackLeft()
char* volatile gStackChunk = nullptr;

// The chunks of GraphDepthGuard's safety margin that callWithLittleStackLeft() uses to leave 128 KB of stack (56 of the
// 64 chunks of 16 KB of the 1 MB margin)
const int kLittleStackMarginChunks = 56;

// Calls f with about 256 KB of stack left on the main thread, whose stack size can't be changed, to overflow its stack
// with a short chain: first uses the stack down to GraphDepthGuard's safety margin, then 768 KB of that margin, which is
// 1 MB on stacks of 8 MB or more (the main thread's on every platform, see StackBounds).
NEVER_INLINE void
callWithLittleStackLeft(const std::function<void()>& f,
                        int marginChunksToUse = 48)
{
    const std::size_t kChunkSize = 16 * 1024;
    const bool aboveMargin = GraphDepthGuard::getStackLeft() >= 2 * kChunkSize;

    if ( !aboveMargin && (marginChunksToUse <= 0) ) {
        f();

        return;
    }
    char chunk[kChunkSize];
    // The address of the chunk escapes, so that the compiler keeps it on the stack, and the store after the call keeps
    // it from being a tail call that would reuse this frame.
    gStackChunk = chunk;
    callWithLittleStackLeft(f, aboveMargin ? marginChunksToUse : marginChunksToUse - 1);
    gStackChunk = nullptr;
}
} // anon namespace

// The render args of a very deep chain are set up on every kind of thread, a change at its top changes the hash of
// every node downstream, and shouldCacheOutput() walks down the chain, without overflowing the stack (#1611). To keep
// the chain short, the traversals run on a thread with a small stack, or with little stack left on the main thread.
TEST(DeepGraphRender, VeryDeepDotChainRenderArgsAndHash)
{
    if ( !canRunTest() ) {
        return;
    }
    const int length = kVeryDeepDotChainLength;
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    printStep("start");
    DeepChain chain(length, PLUGINID_NATRON_DOT);
    ASSERT_TRUE( chain.isValid() );
    printStep("Dot chain built");
    const NodePtr root = chain.output();
    const NodePtr first = chain.nodes.front();

    // the hash propagation, downstream, on the main thread (where the hash is always computed)
    {
        const U64 hashBefore = root->getHashValue();
        callWithLittleStackLeft( [&first]() {
            first->incrementKnobsAge();
        } );
        EXPECT_NE( hashBefore, root->getHashValue() );
        printStep("hash changed");
    }

    // the upstream traversal of ParallelRenderArgsSetter, on the main thread
    {
        bool set = false;
        callWithLittleStackLeft( [&root, &first, &set]() {
            set = setRenderArgsOfChain(root, first);
        } );
        EXPECT_TRUE(set);
        printStep("render args on the main thread");
    }

    // on a thread with a small stack
    {
        bool set = false;
        SmallStackThread thread( [&root, &first, &set]() {
            set = setRenderArgsOfChain(root, first);
        } );
        thread.start();
        thread.wait();
        EXPECT_TRUE(set);
        printStep("render args on a thread with a small stack");
    }

    // the downstream walk of Node::shouldCacheOutput(), from the top of the chain, on the main thread and on a thread
    // with a small stack
    {
        bool asked = false;
        callWithLittleStackLeft( [&root, &first, &asked]() {
            asked = askCachingOfChain(root, first);
        } );
        EXPECT_TRUE(asked);
        printStep("shouldCacheOutput on the main thread");
    }
    {
        bool asked = false;
        SmallStackThread thread( [&root, &first, &asked]() {
            asked = askCachingOfChain(root, first);
        } );
        thread.start();
        thread.wait();
        EXPECT_TRUE(asked);
        printStep("shouldCacheOutput on a thread with a small stack");
    }

    // on a thread of the global thread pool
    {
        std::promise<bool> promise;
        std::future<bool> set = promise.get_future();
        QThreadPool::globalInstance()->start( [root, first, &promise]() {
            promise.set_value( setRenderArgsOfChain(root, first) );
        } );
        EXPECT_TRUE( set.get() );
        printStep("render args on the global thread pool");
    }

    // on a render thread: a render on disk sets up the render args before anything else (#1564), so
    // it reaches the depth limit afterwards, in the region of definition
    {
        MaxGraphDepthSetter limit(100);
        testing::internal::CaptureStdout();
        NatronTestPlugin::renderSequence(root, 1, 1);
        const std::string output = testing::internal::GetCapturedStdout();
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;
        printStep("render on a render thread");
    }

    // the frame range, which recurses upstream once per node, with 128 KB of stack left on the main thread and new
    // hashes (nothing cached): it fails with the "Node graph too deep" error instead of overflowing the stack (#1846)
    {
        first->incrementKnobsAge();
        const EffectInstancePtr rootEffect = root->getEffectInstance();
        double firstFrame = 0., lastFrame = 0.;
        testing::internal::CaptureStdout();
        callWithLittleStackLeft( [&rootEffect, &firstFrame, &lastFrame]() {
            rootEffect->getFrameRange_public(rootEffect->getHash(), &firstFrame, &lastFrame);
        }, kLittleStackMarginChunks );
        const std::string output = testing::internal::GetCapturedStdout();
        EXPECT_TRUE( isGraphTooDeepError(output) ) << output;
        printStep("frame range with little stack left");

        // with the whole stack of the main thread, it is computed down to the generator: the failure wasn't cached
        const int timeDomainsBefore = NatronTestPlugin::counter("Generator.getTimeDomain");
        rootEffect->getFrameRange_public(rootEffect->getHash(), &firstFrame, &lastFrame);
        EXPECT_EQ( 1, NatronTestPlugin::counter("Generator.getTimeDomain") - timeDomainsBefore );
        printStep("frame range");
    }
}


namespace {
// The layers available at the output of a chain, after a change at its top (new hashes: nothing is cached), with little
// stack left on the main thread
std::list<ImagePlaneDesc>
layersAfterAChangeAtTheTop(const NodePtr& top,
                           const NodePtr& output)
{
    top->incrementKnobsAge();
    const EffectInstancePtr effect = output->getEffectInstance();
    std::list<ImagePlaneDesc> layers;
    callWithLittleStackLeft( [&effect, &layers]() {
        effect->getAvailableLayers(1., ViewIdx(0), -1, &layers);
    } );

    return layers;
}

// The names of layers, to compare and print them
std::vector<std::string>
layerNames(const std::list<ImagePlaneDesc>& layers)
{
    std::vector<std::string> names;
    for (const ImagePlaneDesc& layer : layers) {
        names.push_back( layer.getPlaneID() + "." + layer.getChannelsLabel() );
    }

    return names;
}

// Generator -> length x MaskIdentity, each with the Generator on its Source input and the previous node on its Mask
// input -> DiskCache: a chain through an input that is not the preferred one (Source)
struct MaskChain
{
    NatronTest::NodeScope nodes;
    NodePtr top;
    NodePtr output;

    explicit MaskChain(int length)
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        ProjectPtr project = app->getProject();
        {
            CreatingNodeTreeFlag_RAII creatingNodeTree(app);
            top = nodes.add( createChainNode(kNatronTestPluginGenerator) );
            NodePtr previous = top;
            for (int i = 0; previous && i < length; ++i) {
                NodePtr node = nodes.add( createChainNode(kNatronTestPluginMaskIdentity) );
                int source = -1, mask = -1;
                for (int k = 0; node && k < node->getNInputs(); ++k) {
                    ( node->getEffectInstance()->isInputMask(k) ? mask : source ) = k;
                }
                if ( !node || (source < 0) || (mask < 0) || !node->connectInput(top, source) || !node->connectInput(previous, mask) ) {
                    previous.reset();
                    break;
                }
                previous = node;
            }
            if (previous) {
                output = nodes.add( createChainNode(PLUGINID_NATRON_DISKCACHE) );
                if ( output && !output->connectInput(previous, 0) ) {
                    output.reset();
                }
            }
        }
        project->forceComputeInputDependentDataOnAllTrees();
    }
};
} // anon namespace

// The layers available at the bottom of a very deep chain whose results are not cached (a change at its top gave every
// node a new hash): getAvailableLayers() recursed once per node upstream (through getComponentsNeededAndProduced_public()
// and getComponentsNeededDefault(), which asks every input), which overflowed the stack of the main thread when the
// channel selectors of a node at the bottom of a chain of thousands of Dot nodes were refreshed (a GUI test connecting
// 10000 Dots crashed). The results upstream are now computed first, upstream first, through every input: through a
// chain of Dots (the preferred inputs), and through the Mask inputs of a chain of MaskIdentity nodes (not the preferred
// ones). With little stack left on the main thread, the layers are those of a short chain.
TEST(DeepGraphRender, VeryDeepDotChainLayers)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    std::vector<std::string> expected;
    {
        DeepChain shortChain(3, PLUGINID_NATRON_DOT);
        ASSERT_TRUE( shortChain.isValid() );
        expected = layerNames( layersAfterAChangeAtTheTop( shortChain.nodes.front(), shortChain.output() ) );
    }
    ASSERT_FALSE( expected.empty() );
    DeepChain chain(10000, PLUGINID_NATRON_DOT);
    ASSERT_TRUE( chain.isValid() );
    printStep("Dot chain built");
    EXPECT_EQ( expected, layerNames( layersAfterAChangeAtTheTop( chain.nodes.front(), chain.output() ) ) );
    printStep("available layers");
}

// When the hash of the bottom of a chain changes, the layers of the nodes above it are still cached: each node caches its
// components under its own render hash, and the walk upstream first of the bottom node stops at its first cached input.
// Here a chain of ClipComponentsView nodes (whose getClipComponents action succeeds: cached) under a DiskCache node: the
// layers of the DiskCache are asked once, then its hash alone changes, and its layers are asked again. No action of the
// chain is called again. When the walk keyed each input by the hash of the node downstream (which getAvailableLayers()
// no longer uses: it asks an input with the input's own hash), it found the last node of the chain not cached under
// the new hash of the DiskCache and called its action again (one action here, and one more cache entry per node and
// per hash of the node below).
TEST(DeepGraphRender, LayersAfterAChangeAtTheBottomStopAtTheFirstCachedInput)
{
    const char* const kClipComponentsView = "net.natron.test.ClipComponentsView";
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kClipComponentsView }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    NatronTestPlugin::setCounter("ClipComponentsView.status", kOfxStatOK);
    const int length = 200;
    DeepChain chain(length, kClipComponentsView);
    ASSERT_TRUE( chain.isValid() );
    const EffectInstancePtr output = chain.output()->getEffectInstance();
    std::list<ImagePlaneDesc> layers;
    output->getAvailableLayers(1., ViewIdx(0), -1, &layers);
    const std::vector<std::string> expected = layerNames(layers);
    ASSERT_FALSE( expected.empty() );

    chain.output()->incrementKnobsAge(); // a new hash for the DiskCache alone
    const int before = NatronTestPlugin::counter("ClipComponentsView.view0");
    layers.clear();
    output->getAvailableLayers(1., ViewIdx(0), -1, &layers);
    const int actions = NatronTestPlugin::counter("ClipComponentsView.view0") - before;
    EXPECT_EQ(0, actions) << "getClipComponents actions of the chain of " << length << " above the changed node";
    EXPECT_EQ( expected, layerNames(layers) );
}

TEST(DeepGraphRender, VeryDeepMaskChainLayers)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMaskIdentity }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    std::vector<std::string> expected;
    {
        MaskChain shortChain(3);
        ASSERT_TRUE( bool(shortChain.output) );
        expected = layerNames( layersAfterAChangeAtTheTop(shortChain.top, shortChain.output) );
    }
    ASSERT_FALSE( expected.empty() );
    MaskChain chain(10000);
    ASSERT_TRUE( bool(chain.output) );
    printStep("MaskIdentity chain built");
    EXPECT_EQ( expected, layerNames( layersAfterAChangeAtTheTop(chain.top, chain.output) ) );
    printStep("available layers");
}

// The same through a run of nodes whose components are not cached: the getClipComponents action of
// net.natron.test.ClipComponentsView returns kOfxStatFailed, which gives the defaults, not cached (#2063). Each node of the
// run, asked again by the node below and by the walk upstream first, called its action again and asked its own input
// again (three actions per node here, as this plug-in's action doesn't ask its inputs; one recursion and one action per
// node and per node downstream for an action that does). Within the outermost call, such a node now gives the same
// result without calling its action again: one action per node, for chains of two lengths.
TEST(DeepGraphRender, UncachedComponentsAreComputedOncePerCall)
{
    const char* const kClipComponentsView = "net.natron.test.ClipComponentsView";
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ kClipComponentsView }) ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    const auto actionsForAChain = [kClipComponentsView](int length) {
        DeepChain chain(length, kClipComponentsView);
        EXPECT_TRUE( chain.isValid() );
        NatronTestPlugin::setCounter("ClipComponentsView.status", kOfxStatFailed);
        chain.nodes.front()->incrementKnobsAge(); // new hashes: nothing is cached
        const EffectInstancePtr output = chain.output()->getEffectInstance();
        const int before = NatronTestPlugin::counter("ClipComponentsView.view0");
        std::list<ImagePlaneDesc> layers;
        output->getAvailableLayers(1., ViewIdx(0), -1, &layers);
        const int actions = NatronTestPlugin::counter("ClipComponentsView.view0") - before;
        NatronTestPlugin::setCounter("ClipComponentsView.status", kOfxStatOK);
        std::cerr << "DeepGraphRender: " << actions << " getClipComponents actions for a chain of " << length << std::endl;

        return (unsigned long long)actions;
    };
    const int shortLength = 20;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;
    const unsigned long long shortActions = actionsForAChain(shortLength);
    const unsigned long long longActions = actionsForAChain(longLength);
    // one action per node (three per node before: asked by the walk upstream first, by the node below, and by the
    // output; more if the actions asked their inputs)
    EXPECT_EQ( (unsigned long long)shortLength, shortActions );
    EXPECT_EQ( (unsigned long long)longLength, longActions );
}

// The length of the chain of VeryDeepChainOfDisabledNodes
const int kVeryDeepDisabledChainLength = 10000;

// The length of the chain of VeryDeepChainOfDisabledNodesNeedingOpenGL, and the chunks of the margin that its search
// uses: callWithLittleStackLeft() stops above the margin with less than two chunks left, so about 32 to 64 KB of stack
// are left, 16 to 32 bytes per node. A plain recursive search (no std::function) overflows it with GCC 14 at -O0, -O1
// and -O3 and with Apple clang at -O0 (at -O1, not with 32 KB more left), and the loop still passes with 16 KB less.
const int kDeepDisabledOpenGLChainLength = 2000;
const int kDeepDisabledOpenGLMarginChunks = 62;

namespace {
// A chain of length disabled filters (net.natron.test.MultiPAR) below a node of the plug-in topID, then a DiskCache
// node, built as one node tree: the hashes and the input-related data are computed once for the whole chain (#1847).
// The nodes go into nodes, which destroys them.
struct DisabledChain
{
    NodePtr top;
    NodePtr last;
    NodePtr output;
};

void
buildDisabledChain(NatronTest::NodeScope& nodes,
                   const char* topID,
                   int length,
                   DisabledChain* chain)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    {
        CreatingNodeTreeFlag_RAII creatingNodeTree(app);
        chain->top = nodes.add( createChainNode(topID) );
        ASSERT_TRUE( bool(chain->top) );
        chain->last = chain->top;
        for (int i = 0; i < length; ++i) {
            NodePtr filter = nodes.add( createChainNode(kNatronTestPluginMultiPAR) );
            ASSERT_TRUE( bool(filter) );
            filter->setNodeDisabled(true); // before it is connected: only its own hash changes
            ASSERT_TRUE( project->connectNodes(0, chain->last, filter) );
            chain->last = filter;
        }
    }
    project->forceComputeInputDependentDataOnAllTrees();
    chain->output = nodes.add( createChainNode(PLUGINID_NATRON_DISKCACHE) );
    ASSERT_TRUE( chain->output && project->connectNodes(0, chain->last, chain->output) );
    ASSERT_TRUE( chain->last->isNodeDisabled() );
}
} // anon namespace

// The walks that follow a run of disabled or identity nodes (EffectInstance::getNearestNonDisabled(),
// getNearestNonIdentity()) were recursions as deep as the chain: on a chain of 10000 disabled filters, with little
// stack left on the main thread, they overflowed it. The search of the nodes that need OpenGL upstream is in
// VeryDeepChainOfDisabledNodesNeedingOpenGL.
TEST(DeepGraphRender, VeryDeepChainOfDisabledNodes)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    printStep("start");
    NatronTest::NodeScope nodes;
    DisabledChain chain;
    buildDisabledChain(nodes, kNatronTestPluginGenerator, kVeryDeepDisabledChainLength, &chain);
    if ( ::testing::Test::HasFatalFailure() ) {
        return;
    }
    printStep("chain of disabled filters built");

    const EffectInstancePtr lastEffect = chain.last->getEffectInstance();
    EffectInstancePtr nearest;
    callWithLittleStackLeft( [&lastEffect, &nearest]() {
        nearest = lastEffect->getNearestNonDisabled();
    } );
    EXPECT_EQ( chain.top->getEffectInstance(), nearest ) << "nearest node that is not disabled";
    printStep("getNearestNonDisabled");

    nearest.reset();
    callWithLittleStackLeft( [&lastEffect, &nearest]() {
        nearest = lastEffect->getNearestNonIdentity(1.);
    } );
    EXPECT_EQ( chain.top->getEffectInstance(), nearest ) << "nearest node that is not an identity";
    printStep("getNearestNonIdentity");
}

// The search of the nodes that need OpenGL upstream (ParallelRenderArgsSetter::setUpTree(), on the thread that
// renders, before any GraphDepthGuard, and only when the frame has an OpenGL context) was a recursion as deep as the
// chain, which overflowed the stack. The chain starts with a plug-in that needs OpenGL. It needs an OpenGL renderer:
// on Linux CI, TestsOpenGLSoftware runs it with the software renderer (it skips in Tests there).
TEST(DeepGraphRender, VeryDeepChainOfDisabledNodesNeedingOpenGL)
{
    if ( !canRunTest() ) {
        return;
    }
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginGPUOnlyRenderFailed) ||
         !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering) ||
         appPTR->getOpenGLRenderers().empty() ) {
        GTEST_SKIP() << "no OpenGL renderer can be used, or no test plug-in that needs OpenGL";
    }
    const NatronTest::ScopedOpenGLRendering openGL;
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    printStep("start");
    NatronTest::NodeScope nodes;
    DisabledChain chain;
    buildDisabledChain(nodes, kNatronTestPluginGPUOnlyRenderFailed, kDeepDisabledOpenGLChainLength, &chain);
    if ( ::testing::Test::HasFatalFailure() ) {
        return;
    }
    printStep("chain of disabled filters built");
    ASSERT_EQ( ePluginOpenGLRenderSupportNeeded, chain.top->getCurrentOpenGLRenderSupport() );
    bool needsOpenGL = false;
    const NodePtr output = chain.output;
    callWithLittleStackLeft( [&output, &needsOpenGL]() {
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
        std::unique_ptr<ParallelRenderArgsSetter> setter( makeRenderArgs(output, abortInfo) );
        ParallelRenderArgsPtr args = output->getEffectInstance()->getParallelRenderArgsTLS();
        needsOpenGL = args && args->upstreamNeedsGPU;
    }, kDeepDisabledOpenGLMarginChunks );
    EXPECT_TRUE(needsOpenGL) << "the plug-in that needs OpenGL at the top of the chain was not found";
    printStep("nodes upstream that need OpenGL");
}

namespace {
// The nodes created by a test (createChainNode()), in creation order, destroyed in the reverse order at the end,
// even if an ASSERT fails
struct TestNodes
{
    NatronTest::NodeScope scope;
    std::vector<NodePtr> nodes;

    NodePtr add(const char* pluginID)
    {
        NodePtr node = scope.add( createChainNode(pluginID) );

        if (node) {
            nodes.push_back(node);
        }

        return node;
    }
};

// The number of diamonds of NodesOnPathsUpstreamOfDiamonds: a walk that visits each node once per path to it makes
// about 2^kDiamondsCount visits, and never finishes.
const int kDiamondsCount = 40;

// The diamonds of the reference walks, which make about 2^kReferenceDiamondsCount visits
const int kReferenceDiamondsCount = 10;

// The former isRotoPaintNodeInputRecursive() (ViewerInstance.cpp) and isBranchConnectedToRotoNodeRecursive()
// (RotoPaintInteract.cpp): whether target is node or upstream of it. Counts its calls.
bool
referenceLeadsTo(const NodePtr& node,
                 const Node* target,
                 int* calls)
{
    ++*calls;
    if (node.get() == target) {
        return true;
    }
    for (int i = 0; i < node->getNInputs(); ++i) {
        NodePtr input = node->getInput(i);
        if ( input && referenceLeadsTo(input, target, calls) ) {
            return true;
        }
    }

    return false;
}

// The former updateLastStrokeDataRecursively() (ViewerInstance.cpp), which appends the nodes it updates to updated
void
referenceUpdateRecursively(const NodePtr& node,
                           const Node* target,
                           NodesList* updated,
                           int* calls)
{
    if ( !referenceLeadsTo(node, target, calls) ) {
        return;
    }
    updated->push_back(node);
    if (node.get() == target) {
        return;
    }
    for (int i = 0; i < node->getNInputs(); ++i) {
        NodePtr input = node->getInput(i);
        if (input) {
            referenceUpdateRecursively(input, target, updated, calls);
        }
    }
}

// The nodes, each once, in the order in which they first appear
NodesList
firstOccurrences(const NodesList& nodes)
{
    NodesList first;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( std::find(first.begin(), first.end(), *it) == first.end() ) {
            first.push_back(*it);
        }
    }

    return first;
}

std::string
scriptNames(const NodesList& nodes)
{
    std::string names;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        names += (*it)->getScriptName() + ' ';
    }

    return names;
}
} // anon namespace

// The walks of a RotoPaint stroke (#1628) visit each node once: Node::getNodesOnPathsUpstreamTo(), which updates the
// paint stroke data of the nodes between the Viewer and the RotoPaint node during a stroke, and tells whether the
// Viewer's inputs lead to the RotoPaint node, on a chain of diamonds where the former recursions never finished. It
// gives the nodes in the order of the first visits of the former recursion. The refresh of the input-related data also
// runs on these nodes with two inputs.
//
//  Generator --> Dot A1 --> MultiPAR M1 (inputs A1, B1) --> Dot A2 --> M2 ... --> Mk --> MultiPAR Top (inputs Mk, C)
//            \-> Dot B1 -/                              \-> Dot B2 -/                 Generator X --> Dot C -/
//            \=> MultiPAR Twice (both inputs)
TEST(DeepGraphRender, NodesOnPathsUpstreamOfDiamonds)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    TestNodes nodes;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    std::vector<NodePtr> a(1), b(1), m; // a[i], b[i] and m[i] for i >= 1; m[0] is the generator
    NodePtr x, c, top, twice;
    {
        CreatingNodeTreeFlag_RAII creatingNodeTree(app);
        m.push_back( nodes.add(kNatronTestPluginGenerator) );
        ASSERT_TRUE( bool( m.back() ) );
        for (int i = 1; i <= kDiamondsCount; ++i) {
            a.push_back( nodes.add(PLUGINID_NATRON_DOT) );
            b.push_back( nodes.add(PLUGINID_NATRON_DOT) );
            m.push_back( nodes.add(kNatronTestPluginMultiPAR) );
            ASSERT_TRUE( a[i] && b[i] && m[i] );
            ASSERT_LE( 2, m[i]->getNInputs() );
            ASSERT_TRUE( project->connectNodes(0, m[i - 1], a[i]) );
            ASSERT_TRUE( project->connectNodes(0, m[i - 1], b[i]) );
            ASSERT_TRUE( project->connectNodes(0, a[i], m[i]) );
            ASSERT_TRUE( project->connectNodes(1, b[i], m[i]) );
        }
        x = nodes.add(kNatronTestPluginGenerator);
        c = nodes.add(PLUGINID_NATRON_DOT);
        top = nodes.add(kNatronTestPluginMultiPAR);
        ASSERT_TRUE( x && c && top );
        ASSERT_TRUE( project->connectNodes(0, x, c) );
        ASSERT_TRUE( project->connectNodes(0, m.back(), top) );
        ASSERT_TRUE( project->connectNodes(1, c, top) );
        // a node connected to the generator through both of its inputs
        twice = nodes.add(kNatronTestPluginMultiPAR);
        ASSERT_TRUE( bool(twice) );
        ASSERT_TRUE( project->connectNodes(0, m.front(), twice) );
        ASSERT_TRUE( project->connectNodes(1, m.front(), twice) );
    }
    project->forceComputeInputDependentDataOnAllTrees();
    const NodePtr& generator = m.front();

    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const NodesList toGenerator = top->getNodesOnPathsUpstreamTo( generator.get() );
    const int middle = kDiamondsCount / 2;
    const NodesList toMiddle = top->getNodesOnPathsUpstreamTo( m[middle].get() );
    const NodesList toX = top->getNodesOnPathsUpstreamTo( x.get() );
    const NodesList fromMToX = m.back()->getNodesOnPathsUpstreamTo( x.get() );
    const NodesList toTop = top->getNodesOnPathsUpstreamTo( top.get() );
    const NodesList fromGeneratorToTop = generator->getNodesOnPathsUpstreamTo( top.get() );
    // The former recursions never finished here: ctest's timeout would catch a regression.
    std::cerr << "DeepGraphRender: walks on " << kDiamondsCount << " diamonds ("
              << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()
              << " ms)" << std::endl;

    // the order of the former recursion: down the A branches, then the B branches on the way back
    NodesList expected;
    expected.push_back(top);
    for (int i = kDiamondsCount; i >= 1; --i) {
        expected.push_back(m[i]);
        expected.push_back(a[i]);
    }
    expected.push_back(generator);
    for (int i = 1; i <= kDiamondsCount; ++i) {
        expected.push_back(b[i]);
    }
    EXPECT_EQ( scriptNames(expected), scriptNames(toGenerator) );

    expected.clear();
    expected.push_back(top);
    for (int i = kDiamondsCount; i > middle; --i) {
        expected.push_back(m[i]);
        expected.push_back(a[i]);
    }
    expected.push_back(m[middle]);
    for (int i = middle + 1; i <= kDiamondsCount; ++i) {
        expected.push_back(b[i]);
    }
    EXPECT_EQ( scriptNames(expected), scriptNames(toMiddle) );

    expected.clear();
    expected.push_back(top);
    expected.push_back(c);
    expected.push_back(x);
    EXPECT_EQ( scriptNames(expected), scriptNames(toX) );
    EXPECT_TRUE( fromMToX.empty() ) << scriptNames(fromMToX);
    EXPECT_EQ( scriptNames( NodesList(1, top) ), scriptNames(toTop) );
    EXPECT_TRUE( fromGeneratorToTop.empty() ) << scriptNames(fromGeneratorToTop);

    // the same nodes, in the same order, as the former recursion, on a part of the chain where it finishes
    const NodePtr& root = m[kReferenceDiamondsCount];
    const NodePtr targets[] = { generator, m[kReferenceDiamondsCount / 2], m[kReferenceDiamondsCount], x };
    for (std::size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i) {
        NodesList updated;
        int calls = 0;
        referenceUpdateRecursively(root, targets[i].get(), &updated, &calls);
        EXPECT_EQ( scriptNames( firstOccurrences(updated) ), scriptNames( root->getNodesOnPathsUpstreamTo( targets[i].get() ) ) )
                << "to " << targets[i]->getScriptName();
        if (targets[i] == generator) {
            // the former recursion is exponential on this graph
            EXPECT_LE(1 << kReferenceDiamondsCount, calls);
        }
    }
    {
        NodesList updated;
        int calls = 0;
        referenceUpdateRecursively(twice, generator.get(), &updated, &calls);
        EXPECT_EQ( scriptNames( firstOccurrences(updated) ), scriptNames( twice->getNodesOnPathsUpstreamTo( generator.get() ) ) );
        expected.clear();
        expected.push_back(twice);
        expected.push_back(generator);
        EXPECT_EQ( scriptNames(expected), scriptNames( twice->getNodesOnPathsUpstreamTo( generator.get() ) ) );
    }

    // The walks of the input-related data on nodes with several inputs, shared by two branches: as on project load
    // (upstream from the outputs), then after a change at the top (downstream). Every node is refreshed.
    const auto countDirty = [&nodes]() {
        int dirty = 0;
        for (std::vector<NodePtr>::const_iterator it = nodes.nodes.begin(); it != nodes.nodes.end(); ++it) {
            if ( (*it)->isInputRelatedDataDirty() ) {
                ++dirty;
            }
        }

        return dirty;
    };
    project->forceComputeInputDependentDataOnAllTrees();
    EXPECT_EQ( 0, countDirty() );
    generator->forceRefreshAllInputRelatedData();
    EXPECT_EQ( 0, countDirty() );
}

// After a change at the top, the refresh of the input-related data reaches every node downstream, also the other outputs
// of a node that was refreshed through the dirty inputs of another node (#1951). Here the walk downstream from D refreshes
// A, then M, whose dirty input B is refreshed first, upstream; the walk downstream must still visit B to reach C, which is
// not downstream of M. Before #1951, the two walks shared their visited set, the walk downstream skipped B, and C stayed
// dirty.
//
//  Generator --> Dot D --> Dot A --> MultiPAR M (inputs A, B)
//                      \-> Dot B -/
//                                \-> Dot C
TEST(DeepGraphRender, InputRelatedDataOfOtherOutputsOfInputsRefreshedUpstream)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    TestNodes nodes;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NodePtr generator, d, a, b, m, c;
    {
        CreatingNodeTreeFlag_RAII creatingNodeTree(app);
        generator = nodes.add(kNatronTestPluginGenerator);
        d = nodes.add(PLUGINID_NATRON_DOT);
        a = nodes.add(PLUGINID_NATRON_DOT);
        b = nodes.add(PLUGINID_NATRON_DOT);
        m = nodes.add(kNatronTestPluginMultiPAR);
        c = nodes.add(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( generator && d && a && b && m && c );
        ASSERT_LE( 2, m->getNInputs() );
        ASSERT_TRUE( project->connectNodes(0, generator, d) );
        // A before B in the outputs of D: the walk downstream reaches M through A, before it reaches B
        ASSERT_TRUE( project->connectNodes(0, d, a) );
        ASSERT_TRUE( project->connectNodes(0, d, b) );
        ASSERT_TRUE( project->connectNodes(0, a, m) );
        ASSERT_TRUE( project->connectNodes(1, b, m) );
        ASSERT_TRUE( project->connectNodes(0, b, c) );
    }
    NodesList outputsOfD;
    d->getOutputsWithGroupRedirection(outputsOfD);
    NodesList expected;
    expected.push_back(a);
    expected.push_back(b);
    ASSERT_EQ( scriptNames(expected), scriptNames(outputsOfD) );
    const auto dirtyNodes = [&nodes]() {
        NodesList dirty;
        for (std::vector<NodePtr>::const_iterator it = nodes.nodes.begin(); it != nodes.nodes.end(); ++it) {
            if ( (*it)->isInputRelatedDataDirty() ) {
                dirty.push_back(*it);
            }
        }

        return scriptNames(dirty);
    };
    project->forceComputeInputDependentDataOnAllTrees();
    EXPECT_EQ( "", dirtyNodes() );

    // the refresh that Node::endInputEdition() runs after a change of the input of D
    d->forceRefreshAllInputRelatedData();
    EXPECT_EQ( "", dirtyNodes() );

    // the same change, as the user makes it
    ASSERT_TRUE( Project::disconnectNodes(generator, d) );
    EXPECT_EQ( "", dirtyNodes() );
    ASSERT_TRUE( Project::connectNodes(0, generator, d) );
    EXPECT_EQ( "", dirtyNodes() );
}

// The refresh of the input-related data (metadata, layer menus...) on project load and after a connection doesn't
// overflow the stack in a very deep chain (#1628). On project load, the nodes are split into trees, and each tree is
// refreshed from its output, which first refreshes its dirty inputs; after a connection, the data of every node
// downstream is marked dirty, then refreshed, from the top. These walks were recursions, one stack frame per node of the
// chain. As in VeryDeepDotChainRenderArgsAndHash, they run with little stack left on the main thread, to keep the chain
// short.
TEST(DeepGraphRender, VeryDeepDotChainInputRelatedData)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    printStep("start");
    DeepChain chain(kVeryDeepDotChainLength, PLUGINID_NATRON_DOT);
    ASSERT_TRUE( chain.isValid() );
    printStep("Dot chain built");
    const NodePtr generator = chain.nodes[0];
    const NodePtr firstDot = chain.nodes[1];
    ProjectPtr project = generator->getApp()->getProject();
    const auto countDirty = [&chain]() {
        int dirty = 0;
        for (std::vector<NodePtr>::const_iterator it = chain.nodes.begin(); it != chain.nodes.end(); ++it) {
            if ( (*it)->isInputRelatedDataDirty() ) {
                ++dirty;
            }
        }

        return dirty;
    };

    // as on project load: from the output, upstream
    callWithLittleStackLeft( [&project]() {
        project->forceComputeInputDependentDataOnAllTrees();
    } );
    EXPECT_EQ( 0, countDirty() );
    printStep("input-related data refreshed upstream");

    // after a connection at the top (Node::endInputEdition()): downstream. The former recursions use less stack per node
    // there: 3000 nodes didn't overflow 256 KB, so this leaves 128 KB (56 of the 64 chunks of the margin).
    const int kDownstreamMarginChunks = 56;
    callWithLittleStackLeft( [&firstDot]() {
        firstDot->forceRefreshAllInputRelatedData();
    }, kDownstreamMarginChunks );
    EXPECT_EQ( 0, countDirty() );
    printStep("input-related data refreshed downstream");

    // the walks downstream to the output nodes and the Viewers, which every connection runs (#1950)
    {
        std::list<OutputEffectInstance*> outputs;
        std::list<ViewerInstance*> viewers;
        callWithLittleStackLeft( [&firstDot, &outputs, &viewers]() {
            outputs = firstDot->getConnectedOutputNodes();
            viewers = firstDot->getConnectedViewers();
        }, kDownstreamMarginChunks );
        ASSERT_EQ( 1u, outputs.size() );
        EXPECT_EQ( chain.output()->getEffectInstance().get(), outputs.front() );
        EXPECT_TRUE( viewers.empty() );
        printStep("output nodes and Viewers downstream found");
    }

    // a disconnection and a connection at the top, as the user makes them: each aborts the renders of the output nodes
    // downstream, then refreshes the input-related data downstream and asks the Viewers downstream to render
    bool disconnected = false;
    callWithLittleStackLeft( [&generator, &firstDot, &disconnected]() {
        disconnected = Project::disconnectNodes(generator, firstDot);
    }, kDownstreamMarginChunks );
    ASSERT_TRUE(disconnected);
    EXPECT_FALSE( firstDot->getInput(0) );
    EXPECT_EQ( 0, countDirty() );
    printStep("top of the chain disconnected");
    bool connected = false;
    callWithLittleStackLeft( [&generator, &firstDot, &connected]() {
        connected = Project::connectNodes(0, generator, firstDot);
    }, kDownstreamMarginChunks );
    ASSERT_TRUE(connected);
    EXPECT_EQ( generator, firstDot->getInput(0) );
    EXPECT_EQ( 0, countDirty() );
    printStep("top of the chain connected");
}

// A metadata-changing edit at the top of a very deep chain (the frame rate of the generator, a clip preferences slave
// parameter) refreshes the metadata of every node downstream without overflowing the stack: the refresh
// (EffectInstance::refreshMetadata_recursive()) was a recursion, one stack frame per node (#1988). With little stack
// left, as in VeryDeepDotChainInputRelatedData.
TEST(DeepGraphRender, VeryDeepDotChainMetadata)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("DeepGraphRender");
    DeepChain chain(kVeryDeepDotChainLength, PLUGINID_NATRON_DOT);
    ASSERT_TRUE( chain.isValid() );
    printStep("Dot chain built");
    KnobDoublePtr fps = std::dynamic_pointer_cast<KnobDouble>( chain.nodes.front()->getKnobByName("fps") );
    ASSERT_TRUE( bool(fps) );
    const double newFps = chain.output()->getEffectInstance()->getFrameRate() * 2.;

    callWithLittleStackLeft( [&fps, newFps]() {
        fps->setValue(newFps);
    }, kLittleStackMarginChunks );
    // every node downstream, the output included
    int stale = 0;
    for (std::vector<NodePtr>::const_iterator it = chain.nodes.begin(); it != chain.nodes.end(); ++it) {
        if ( (*it)->getEffectInstance()->getFrameRate() != newFps ) {
            ++stale;
        }
    }
    EXPECT_EQ(0, stale);
    printStep("metadata refreshed downstream");
}
