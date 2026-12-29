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

// The costs of operations that must stay fast (#2215), other than those of DeepGraphRender_Test.cpp and
// ProjectDefaultLayers_Test.cpp: reading a parameter, with and without an expression, creating nodes, and saving and
// loading a project. What has a countable cause is counted (expression evaluations, names read, render args set up,
// nodes declared in the scopes of expressions), on two sizes kGrowthSizeRatio apart (NatronTest::growsLinearly(), the
// budget of every such test). The time of the parameter reads has no countable cause: it is timed (best of three),
// which a loaded machine can change, so that test runs only in TestsPerf (Tests/CMakeLists.txt, label perf), alone
// (RUN_SERIAL), which sets NATRON_TESTS_TIMED.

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
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>

#include "Global/PythonUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// The best of three times of f, in microseconds (at least 1)
unsigned long long
bestTimeOf(const std::function<void()>& f)
{
    double best = std::numeric_limits<double>::max();

    for (int i = 0; i < 3; ++i) {
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        f();
        best = std::min( best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() );
    }

    return std::max(1ULL, (unsigned long long)best);
}

// false, and the test is skipped, unless NATRON_TESTS_TIMED is set: a test that times runs in the ctest entry TestsPerf
// only, alone (Tests/CMakeLists.txt), where a time ratio is not changed by the other tests. Add a new timed test to the
// filter of TestsPerf: it runs nowhere else.
[[nodiscard]] bool
requireTimedTests()
{
    if ( !std::getenv("NATRON_TESTS_TIMED") ) {
        NatronTest::skip("a timed test: set NATRON_TESTS_TIMED=1 to run it (ctest runs it in TestsPerf, alone)");

        return false;
    }

    return true;
}

// Evaluates the Python script in the main module, where the expressions are evaluated
bool
runPython(const std::string& script)
{
    std::string error;
    const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0);

    EXPECT_TRUE(ok) << script << ": " << error;

    return ok;
}

// The number of calls of natronTestCountedValue() since the last call
int
takeCountedEvaluations()
{
    runPython("natronTestEvaluationsTaken = natronTestEvaluations\nnatronTestEvaluations = 0\n");
    PythonGILLocker pgl;
    PyObject* taken = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestEvaluationsTaken"); // new ref
    EXPECT_TRUE(taken != 0);
    const int ret = taken ? static_cast<int>( PyLong_AsLong(taken) ) : -1;
    Py_XDECREF(taken);
    PyErr_Clear();

    return ret;
}
} // anon namespace

// Reading a parameter costs the same each time: N reads take N times as long, without and with an expression, whose
// result is cached while nothing it reads changes (one evaluation for all the reads at the timeline's frame, then one
// more after a change of the parameter it reads).
TEST(OperationCost, ReadingAParameterIsLinear)
{
    if ( !requireTimedTests() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.add( NatronTestPlugin::createNode(kNatronTestPluginParams) );
    ASSERT_TRUE( bool(node) );
    KnobDoublePtr from = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("doubleFrom") );
    KnobDoublePtr to = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("doubleTo") );
    ASSERT_TRUE(from && to);
    // outside a render, the results of an expression are cached at the timeline's frame (#1578)
    const double frame = node->getApp()->getTimeLine()->currentFrame();
    const int shortReads = 20000;
    const int longReads = NatronTest::kGrowthSizeRatio * shortReads;
    const auto timeOfReads = [frame](const KnobDoublePtr& knob, int reads) {
        double sum = 0.;
        const unsigned long long t = bestTimeOf( [&]() {
            for (int i = 0; i < reads; ++i) {
                sum += knob->getValueAtTime(frame);
            }
        } );
        EXPECT_FALSE(sum < 0.); // the reads are used

        return t;
    };

    from->setValue(2.);
    unsigned long long shortTime = timeOfReads(from, shortReads);
    unsigned long long longTime = timeOfReads(from, longReads);
    std::cerr << "OperationCost: " << shortReads << " and " << longReads << " reads without an expression: " << shortTime
              << " and " << longTime << " us" << std::endl;
    EXPECT_TRUE( NatronTest::growsLinearly(shortTime, longTime) ) << "time of the reads (us), without an expression";

    ASSERT_TRUE( runPython("natronTestEvaluations = 0\n"
                           "def natronTestCountedValue(v):\n"
                           "    global natronTestEvaluations\n"
                           "    natronTestEvaluations += 1\n"
                           "    return v\n") );
    to->setExpression(0, "natronTestCountedValue(thisNode.doubleFrom.get() * 2)", false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    takeCountedEvaluations(); // the evaluations of setExpression()
    EXPECT_EQ( 4., to->getValueAtTime(frame) );
    shortTime = timeOfReads(to, shortReads);
    longTime = timeOfReads(to, longReads);
    std::cerr << "OperationCost: " << shortReads << " and " << longReads << " reads with an expression: " << shortTime
              << " and " << longTime << " us" << std::endl;
    EXPECT_TRUE( NatronTest::growsLinearly(shortTime, longTime) ) << "time of the reads (us), with an expression";
    EXPECT_EQ( 1, takeCountedEvaluations() ) << "evaluations of the expression for " << 1 + 3 * (shortReads + longReads)
                                             << " reads at the same frame";

    from->setValue(3.);
    takeCountedEvaluations(); // those of the change itself, if any
    EXPECT_EQ( 6., to->getValueAtTime(frame) );
    for (int i = 0; i < shortReads; ++i) {
        ignore_result( to->getValueAtTime(frame) );
    }
    EXPECT_EQ( 1, takeCountedEvaluations() ) << "evaluations of the expression for " << 1 + shortReads
                                             << " reads after a change of the parameter it reads";
    to->clearExpression(0, true);
}

// Creating nodes with their default names (Dot1, Dot2...) reads the names of the same number of nodes for each node:
// looking a name up read the name of every node of the group (to check the name, to find the smallest free number,
// and to find the node for its Python variable), which made creating n nodes quadratic (#1565, #2215). The names read
// are counted (NodeCollection::getNameReadsCount()); the time is only printed.
TEST(OperationCost, CreatingNodesIsLinear)
{
    const NatronTest::SmallProjectScope smallProject("OperationCost");
    const int shortCount = 100;
    const int longCount = NatronTest::kGrowthSizeRatio * shortCount;
    const auto namesReadByCreations = [](int count) {
        NatronTest::NodeScope nodes;
        const unsigned long long before = NodeCollection::getNameReadsCount();
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        for (int i = 0; i < count; ++i) {
            EXPECT_TRUE( bool( nodes.create(PLUGINID_NATRON_DOT) ) );
        }
        const unsigned long long reads = NodeCollection::getNameReadsCount() - before;
        std::cerr << "OperationCost: creating " << count << " Dot nodes read " << reads << " names, in "
                  << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms"
                  << std::endl;

        return reads;
    };
    const unsigned long long shortReads = namesReadByCreations(shortCount);
    const unsigned long long longReads = namesReadByCreations(longCount);
    EXPECT_TRUE( NatronTest::growsLinearly(shortReads, longReads) ) << "names read by the node creations";
}

namespace {
// The best time (us) of three saves, then of three loads, of a project with length nodes: a generator, then a chain
// of net.natron.test.Params filters, each with an expression that reads the node above it, then a Group with one
// inside, and the nodes that got render args during one load
struct SaveLoadCost
{
    unsigned long long saveTime;
    unsigned long long loadTime;
    unsigned long long renderArgs;
    unsigned long long scopeNodes; // the nodes declared in the scopes of the expressions, during one load
};

SaveLoadCost
saveAndLoadChain(int length,
                 const QString& dir)
{
    SaveLoadCost cost = {0, 0, 0, 0};
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        NodePtr previous = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
        EXPECT_TRUE( bool(previous) );
        for (int i = 0; previous && i < length; ++i) {
            NodePtr filter = NatronTestPlugin::createNode(kNatronTestPluginParams);
            EXPECT_TRUE( filter && project->connectNodes(0, previous, filter) );
            if (filter && i > 0) {
                filter->getKnobByName("doubleTo")->setExpression(0, previous->getScriptName() + ".doubleFrom.get() + 1",
                                                                 false /*hasRetVariable*/, true /*failIfInvalid*/);
            }
            previous = filter;
        }
        // a Group: GroupInput -> Params -> GroupOutput, after the chain
        NodePtr group = NatronTestPlugin::createNode( PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone );
        NodeCollectionPtr inside = std::dynamic_pointer_cast<NodeCollection>( group ? group->getEffectInstance() : EffectInstancePtr() );
        EXPECT_TRUE( bool(inside) );
        if (inside) {
            NodePtr input = NatronTestPlugin::createNode(PLUGINID_NATRON_INPUT, inside);
            NodePtr filter = NatronTestPlugin::createNode(kNatronTestPluginParams, inside);
            NodePtr output = NatronTestPlugin::createNode(PLUGINID_NATRON_OUTPUT, inside);
            EXPECT_TRUE( input && filter && output && filter->connectInput(input, 0) && output->connectInput(filter, 0) );
            EXPECT_TRUE( previous && group->connectInput(previous, 0) );
        }
    }
    const QString name = QString::fromUtf8("OperationCost%1.ntp").arg(length);
    cost.saveTime = bestTimeOf( [&]() {
        QString savedPath;
        EXPECT_TRUE( project->saveProject(dir, name, &savedPath) );
    } );
    bool first = true;
    cost.loadTime = bestTimeOf( [&]() {
        const unsigned long long before = ParallelRenderArgsSetter::getNodesSetUpCount();
        const unsigned long long scopeBefore = KnobHelper::getExpressionScopeNodesCount();
        EXPECT_TRUE( project->loadProject(dir, name) );
        if (first) {
            cost.renderArgs = ParallelRenderArgsSetter::getNodesSetUpCount() - before;
            cost.scopeNodes = KnobHelper::getExpressionScopeNodesCount() - scopeBefore;
            first = false;
        }
    } );
    NodesList nodes;
    project->getNodes_recursive(nodes, true);
    EXPECT_EQ( (std::size_t)length + 5, nodes.size() ) << "nodes loaded"; // with the Group and the 3 nodes inside
    project->resetProject();
    std::cerr << "OperationCost: a project of " << length << " filters saved in " << cost.saveTime << " us, loaded in "
              << cost.loadTime << " us, with render args given to " << cost.renderArgs << " nodes and " << cost.scopeNodes
              << " nodes declared in the scopes of the expressions" << std::endl;

    return cost;
}
} // anon namespace

// Loading a project gives render args to a number of nodes linear in its size (the actions that need them get those of
// their tree, set once per tree, #1447), and declares in the scopes of its expressions a number of nodes linear in its
// size (each expression declared every node of its group, which made the load quadratic). A load that asked each
// node of a chain for something upstream of it was quadratic too (#1850, #1447). The times of the saves and loads,
// best of three, are printed only. A generated project, with the expressions and the Group that a production project
// has: the projects of Natron-Tests (BayMax) are not available to the unit tests.
TEST(OperationCost, SavingAndLoadingAProjectIsLinear)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginParams }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope projectReset; // before the directory is removed
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const int shortLength = 50;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    const SaveLoadCost shortCost = saveAndLoadChain(shortLength, dir);
    const SaveLoadCost longCost = saveAndLoadChain(longLength, dir);
    // the times are printed only: the counts below catch a quadratic load deterministically
    EXPECT_TRUE( NatronTest::growsLinearly(shortCost.renderArgs, longCost.renderArgs) ) << "render args given by the loads";
    // each expression declares the nodes it names, not every node of its group
    EXPECT_TRUE( NatronTest::growsLinearly(shortCost.scopeNodes, longCost.scopeNodes) ) << "nodes declared in the scopes of the expressions";
}
