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

// The cache of the results of the Python expressions of a parameter (Knob<T>::_exprRes): a result computed
// while a parameter used by the expression changed, e.g. in the GUI or in another thread during a render,
// must not be stored, else it is used until the next change (#1309). The value that an expression gives the Curve
// Editor is released (#2615).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <list>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "Global/PythonUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/PythonObjectRef.h"
#include "Engine/TimeLine.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
class KnobExpressionCacheTest
    : public ::testing::Test
{
protected:
    NodePtr _node;
    SequenceTime _savedTimelineTime = 0;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        AppInstancePtr app = appPTR->getTopLevelInstance();
        // Outside a render, the results are cached only at the timeline's frame (#1578): the tests evaluate at frame 1
        _savedTimelineTime = app->getTimeLine()->currentFrame();
        app->getTimeLine()->seekFrame(1, false, NULL, eTimelineChangeReasonOtherSeek);
        CreateNodeArgs args( kNatronTestPluginParams, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);
    }

    virtual void TearDown() OVERRIDE
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
        if ( NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            appPTR->getTopLevelInstance()->getTimeLine()->seekFrame(_savedTimelineTime, false, NULL, eTimelineChangeReasonOtherSeek);
        }
    }

    bool skipped()
    {
        if (!_node) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }

    KnobDoublePtr knob(const std::string& name) const
    {
        return std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(name) );
    }
};
} // anonymous namespace

// The expression reads doubleFrom, then changes it, as another thread could do during the evaluation.
TEST_F(KnobExpressionCacheTest, ResultIsNotStoredIfAnInputChangedDuringTheEvaluation)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    from->setValue(10.);
    to->setExpression(0, "v = thisNode.doubleFrom.get()\nthisNode.doubleFrom.set(v + 1)\nret = v", true /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );

    // Evaluated with the value of doubleFrom when the evaluation started
    double v = from->getValue();
    EXPECT_EQ( v, to->getValueAtTime(1.) );
    EXPECT_EQ( v + 1, from->getValue() );

    // doubleFrom changed during that evaluation: its result must not be used again
    EXPECT_EQ( v + 1, to->getValueAtTime(1.) ) << "a result computed from an old value of doubleFrom was stored";

    to->clearExpression(0, true);
}

// Without changes, the cached results are those of the expression; a change clears them
TEST_F(KnobExpressionCacheTest, ResultIsStored)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    from->setValue(3.);
    to->setExpression(0, "thisNode.doubleFrom.get() * 2 + frame", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    EXPECT_EQ( 7., to->getValueAtTime(1.) );
    EXPECT_EQ( 8., to->getValueAtTime(2.) );
    from->setValue(4.);
    // the results were cleared by the change of doubleFrom
    EXPECT_EQ( 9., to->getValueAtTime(1.) );

    to->clearExpression(0, true);
}

// #1544: clearExpression() modified the dependencies of the expression under mastersMutex, while
// getExpressionDependencies() and getAllExpressionDependenciesRecursive() (e.g. from a render thread) read
// them under expressionMutex: a data race on the same std::list. Here the main thread sets and clears the
// expression while another thread reads its dependencies. Run under ThreadSanitizer, the old code reports
// a data race; without it, it may crash.
TEST_F(KnobExpressionCacheTest, DependenciesAreReadWhileTheExpressionIsCleared)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);

    std::atomic<bool> stop(false);
    std::atomic<int> nonEmptyReads(0);
    std::thread reader([&] {
        while (!stop) {
            std::list<std::pair<KnobIWPtr, int> > deps;
            if ( to->getExpressionDependencies(0, deps) && !deps.empty() ) {
                ++nonEmptyReads;
            }
            std::set<NodePtr> nodes;
            to->getAllExpressionDependenciesRecursive(nodes);
        }
    });
    for (int i = 0; i < 300; ++i) {
        to->setExpression(0, "thisNode.doubleFrom.get() + 1", false /*hasRetVariable*/, false /*failIfInvalid*/);
        to->clearExpression(0, true);
    }
    stop = true;
    reader.join();

    // the dependencies were all removed with the expression
    std::list<std::pair<KnobIWPtr, int> > deps;
    EXPECT_FALSE( to->getExpressionDependencies(0, deps) );
    to->setExpression(0, "thisNode.doubleFrom.get() + 1", false, false);
    ASSERT_TRUE( to->getExpressionDependencies(0, deps) );
    EXPECT_FALSE( deps.empty() );
    to->clearExpression(0, true);
}

// The parameters that an expression reads are registered as its dependencies by running it with each get() replaced
// by a call that registers its parameter: the symbol before ".get()" is found back to an operator, a space, a comma or
// an opening parenthesis, bracket or brace that are not inside the symbol's own parentheses, brackets or braces, and
// string literals are skipped whole. Before, a space or an operator inside the parentheses of the symbol, a comma
// without a space, a comparison or a dict literal made an invalid script: the expression was refused (an assertion
// in a build with assertions). Each expression reads doubleFrom, so a change of doubleFrom changes its value.
TEST_F(KnobExpressionCacheTest, DependenciesAreFoundThroughParenthesesAndOperators)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("def natronTestPick(s, group, name):\n"
                                                                                  "    return getattr(group, name)\n", &error, 0) ) << error;
    const std::string name = _node->getScriptName();
    const std::string head = name.substr(0, 2);
    const std::string tail = name.substr(2);
    struct Case
    {
        std::string expression;
        double valueFrom2, valueFrom3; // with doubleFrom 2, then 3
    };
    const Case cases[] = {
        { "getattr(thisGroup, '" + head + "' + '" + tail + "').doubleFrom.get() * 2", 4., 6. },
        { "max(" + name + ".doubleFrom.get()," + name + ".doubleFrom.get() * 2)", 4., 6. },
        { "1 + natronTestPick(\")\", thisGroup, '" + name + "').doubleFrom.get()", 3., 4. },
        // a string that ends with an escaped backslash ("a\\" in Python), then one with an escaped quote
        { "1 + natronTestPick(\"a\\\\\", thisGroup, '" + name + "').doubleFrom.get()", 3., 4. },
        { "1 + natronTestPick(\"(\\\"\", thisGroup, '" + name + "').doubleFrom.get()", 3., 4. },
        // raw strings: r")\\" ends with two backslashes; in r"(\")", the backslash doesn't end the string either
        { "1 + natronTestPick(r\")\\\\\", thisGroup, '" + name + "').doubleFrom.get()", 3., 4. },
        { "1 + natronTestPick(r\"(\\\")\", thisGroup, '" + name + "').doubleFrom.get()", 3., 4. },
        { "float(0<thisNode.doubleFrom.get()) + thisNode.doubleFrom.get()", 3., 4. },
        { "{'k':thisNode.doubleFrom.get()}['k'] * 3", 6., 9. },
    };
    for (const Case& c : cases) {
        from->setValue(2.);
        to->setExpression(0, c.expression, false /*hasRetVariable*/, true /*failIfInvalid*/);
        EXPECT_TRUE( to->isExpressionValid(0, &error) ) << c.expression << ": " << error;
        EXPECT_EQ( c.valueFrom2, to->getValueAtTime(1.) ) << c.expression;
        from->setValue(3.);
        EXPECT_EQ( c.valueFrom3, to->getValueAtTime(1.) ) << c.expression << ": not a dependency";
        to->clearExpression(0, true);
    }
}

// A value set on another thread than the main one, e.g. by a Python render callback: its listeners are refreshed later
// on the main thread (KnobHolder::endChanges(), #2698), but an expression that reads it on that thread right after the
// set does not return its result from before the set
TEST_F(KnobExpressionCacheTest, ResultIsClearedOnTheThreadThatSetTheValue)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    from->setValue(3.);
    to->setExpression(0, "thisNode.doubleFrom.get() * 2", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    EXPECT_EQ( 6., to->getValueAtTime(1.) ); // cached

    double readOnTheThread = 0.;
    std::thread setter([&] {
        from->setValue(5.);
        readOnTheThread = to->getValueAtTime(1.);
    });
    setter.join();
    EXPECT_EQ(10., readOnTheThread) << "the expression returned its result from before the set";
    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ( 10., to->getValueAtTime(1.) );

    to->clearExpression(0, true);
}

// The dimension that a getValue(), getValueAtTime(), getDerivativeAtTime() or getIntegrateFromTimeToTime() call reads
// is one of its arguments (getValue(): the first, getValueAtTime() and getDerivativeAtTime(): the second,
// getIntegrateFromTimeToTime(): the third). The arguments are split at the commas that are not inside parentheses,
// brackets, braces or a string literal. They used to be split at the whitespace too, and a parenthesis that follows an
// opening one was not counted, so that a time written as an operation, e.g. getValueAtTime(((frame - 1) * 2), 0) or
// getValueAtTime(frame - 1, 0), gave an operator as the dimension: the expression was refused (#2647). A call without
// its dimension, getValueAtTime(frame), made the parser give up, so that no parameter of the expression was
// registered: it reads the dimension 0, the default in Python. A comment inside a call, outside a string, is left out
// of its arguments, and a triple-quoted string is read whole; a comment inside the parentheses of the name of the
// parameter, e.g. in getattr(thisNode, ...), is skipped, and a call in a comment or a string literal is not read,
// except in the replacement field of an f-string. A dimension given by its keyword is read. A dimension that is
// neither an integer literal nor the variable dimension (a variable of the expression, of a for statement, a generator
// or a comprehension, a call, arithmetic) registers all the dimensions: it registered the value that it had after a
// run at frame 0, or made the script fail (#2848). A name that ends with the name of a method (a function target(),
// or a variable budget at the end of the text) is not a call of it, nor is a method read without a call; the get() of
// something that isn't a parameter (a dict) registers nothing; a negative dimension reads nothing. Each case must be
// accepted, give its value at frame 5 and register the parameters and dimensions it reads.
TEST_F(KnobExpressionCacheTest, DependenciesAreFoundThroughTheArgumentsOfTheCall)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr from2D = knob("double2DFrom");
    KnobDoublePtr to = knob("doubleTo");
    KnobIPtr intFrom = _node->getKnobByName("intFrom");
    ASSERT_TRUE(from && from2D && to && intFrom);
    // doubleFrom is 10 x the frame, from frame 0 to frame 20; double2DFrom is (3, 7); intFrom is 0
    from->setValueAtTime(0., 0., ViewSpec::all(), 0);
    from->setValueAtTime(20., 200., ViewSpec::all(), 0);
    from2D->setValue(3., ViewSpec::all(), 0);
    from2D->setValue(7., ViewSpec::all(), 1);

    struct Read
    {
        KnobIPtr knob;
        int dimension; // get() reads them all: -1
    };
    struct Case
    {
        const char* id;
        std::string expression;
        std::vector<Read> reads;
        double valueAt5;
        bool hasRetVariable = false; // a multi-line expression, that sets ret
    };
    const Case cases[] = {
        { "time that starts with two parentheses", "thisNode.doubleFrom.getValueAtTime(((frame - 1) * 2), 0)", { {from, 0} }, 80. },
        { "time that reads another parameter, in nested parentheses", "((thisNode.doubleFrom.getValueAtTime((((frame - 1)) * thisNode.intFrom.get()) + 1, 0)) * 2) + 1", { {from, 0}, {intFrom, -1} }, 21. },
        { "time with spaces and no parentheses", "thisNode.doubleFrom.getValueAtTime(frame - 1, 0)", { {from, 0} }, 40. },
        { "spaces around the arguments", "thisNode.doubleFrom.getValueAtTime( frame * 2 , 0 )", { {from, 0} }, 100. },
        { "a comma and a parenthesis in a string, a comma in a call", "thisNode.doubleFrom.getValueAtTime(len(\"a,b)\") + max(frame, 2), 0)", { {from, 0} }, 90. },
        { "a time written as a call, before the dimension", "thisNode.double2DFrom.getValueAtTime(max(frame, 2), 1)", { {from2D, 1} }, 7. },
        { "getValue() with spaces around its dimension", "thisNode.double2DFrom.getValue( 1 )", { {from2D, 1} }, 7. },
        { "getDerivativeAtTime(): the dimension is the second argument", "thisNode.doubleFrom.getDerivativeAtTime(frame - 1, 0)", { {from, 0} }, 10. },
        { "getIntegrateFromTimeToTime(): the dimension is the third argument", "thisNode.doubleFrom.getIntegrateFromTimeToTime(frame - 1, frame, 0)", { {from, 0} }, 45. },
        // without its dimension, a call reads the dimension 0, the default in Python; it dropped every dependency
        { "getValueAtTime(frame) without its dimension", "thisNode.doubleFrom.getValueAtTime(frame)", { {from, 0} }, 50. },
        { "getValueAtTime() without its dimension", "thisNode.doubleFrom.getValueAtTime(frame - 1)", { {from, 0} }, 40. },
        { "getValueAtTime() without its dimension, after another parameter", "thisNode.intFrom.get() + thisNode.doubleFrom.getValueAtTime(frame - 1)", { {intFrom, -1}, {from, 0} }, 40. },
        { "getDerivativeAtTime() without its dimension", "thisNode.doubleFrom.getDerivativeAtTime(frame - 1)", { {from, 0} }, 10. },
        { "getIntegrateFromTimeToTime() without its dimension", "thisNode.doubleFrom.getIntegrateFromTimeToTime(frame - 1, frame)", { {from, 0} }, 45. },
        // a comment inside a multi-line call is left out of its arguments: it hid the closing parenthesis, or its
        // apostrophe was taken for a string
        { "a comment before the closing parenthesis", "ret = thisNode.doubleFrom.getValueAtTime(frame,\n    0  # the dimension\n    )", { {from, 0} }, 50., true },
        { "a comment with an apostrophe and parentheses", "ret = thisNode.doubleFrom.getValueAtTime(frame - 1,  # don't read frame (the current one), 1\n    0)", { {from, 0} }, 40., true },
        { "a triple-quoted string that holds a quote", "thisNode.doubleFrom.getValueAtTime(len('''it's''') + frame, 0)", { {from, 0} }, 90. },
        { "a # in a string is not a comment", "thisNode.doubleFrom.getValueAtTime(len(\"#,)\") + frame, 0)", { {from, 0} }, 80. },
        // a comment inside the parentheses of the parameter's name: its parenthesis was counted, or its apostrophe was
        // taken for a string, so that the name was wrong and no dependency was registered
        { "a comment with a parenthesis in the name of the parameter", "ret = getattr(thisNode,  # see (\n    \"doubleFrom\").getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        { "a comment with an apostrophe in the name of the parameter", "x = 1\nret = getattr(thisNode,  # don't\n    \"doubleFrom\").getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        // a call in a comment or in a string literal is not read: it registered a parameter that the expression doesn't
        // read, or gave a name that made the script that registers the dependencies invalid
        { "an older call kept in a comment", "ret = thisNode.doubleFrom.getValueAtTime(frame, 0)  # was thisNode.double2DFrom.getValue(1)", { {from, 0} }, 50., true },
        { "a line commented out", "# ret = thisNode.double2DFrom.getValue(1)\nret = thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        { "a call in a string literal", "x = \"thisNode.double2DFrom.getValue(1)\"\nret = thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        // the examples of #2848 (case 2): a parameter b that doesn't exist, in a comment and in a string
        { "a call of a missing parameter in a comment", "ret = thisNode.doubleFrom.getValueAtTime(frame,  # b.getValue() is slow\n    0)", { {from, 0} }, 50., true },
        { "a call of a missing parameter in a string", "thisNode.doubleFrom.getValueAtTime(frame, 0) + len(\" b.getValue() \")", { {from, 0} }, 64. },
        // the replacement fields of an f-string are code, its text is not
        { "a call in the field of an f-string", "ret = float(f\"{thisNode.doubleFrom.getValueAtTime(frame, 0):.3f}\")", { {from, 0} }, 50., true },
        { "an f-string in the name of the parameter", "n = \"From\"\nret = getattr(thisNode, f\"double{n}\").getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        { "a format spec with a # before a call", "ret = float(f\"{1.5:#.3g}\") * 0 + thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        { "a format spec with the = alignment before a call", "ret = float(f\"{1.5:=#8.3g}\") * 0 + thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        { "a format spec with a quote fill and a nested field", "w = 4\nret = float(f\"{thisNode.doubleFrom.getValueAtTime(frame, 0):'>{w}}\".strip(\"'\"))", { {from, 0} }, 50., true },
        { "a call in the braces of the text of an f-string", "x = f\"{{thisNode.double2DFrom.getValue(1)}}\"\nret = thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        // a dimension by its keyword; a dimension that the script that registers the dependencies can't evaluate (the
        // variable of a generator or a comprehension) registers them all: it made the script fail, and the expression
        // was refused
        { "dimension by its keyword", "thisNode.double2DFrom.getValueAtTime(frame, dimension=1)", { {from2D, 1} }, 7. },
        { "loop variable as the dimension of getValue()", "sum(thisNode.double2DFrom.getValue(i) for i in range(2))", { {from2D, -1} }, 10. },
        { "loop variable as the index of get()", "sum([thisNode.double2DFrom.get()[i] for i in range(2)])", { {from2D, -1} }, 10. },
        // a dimension that is neither an integer literal nor the variable dimension registers all the dimensions: the
        // script evaluated it at the top level after one run at frame 0, so that the variable of a for statement
        // registered only its last value, a variable set from the frame its value at frame 0 (#2848)
        { "the variable of a for statement as the dimension", "ret = 0\nfor i in range(2):\n    ret += thisNode.double2DFrom.getValue(i)", { {from2D, -1} }, 10., true },
        { "the variable of a for statement as the index of get()", "ret = 0\nfor i in range(2):\n    ret += thisNode.double2DFrom.get()[i]", { {from2D, -1} }, 10., true },
        { "a dimension that depends on the frame", "d = int(frame) % 2\nret = thisNode.double2DFrom.getValue(d)", { {from2D, -1} }, 7., true },
        { "a dimension written as a call", "thisNode.double2DFrom.getValueAtTime(max(frame, 2), min(1, 3))", { {from2D, -1} }, 7. },
        { "arithmetic on dimension", "thisNode.double2DFrom.getValue(dimension + 1)", { {from2D, -1} }, 7. },
        { "dimension, the expression's own", "thisNode.double2DFrom.getValue(dimension)", { {from2D, 0} }, 3. },
        { "dimension by its keyword, the expression's own", "thisNode.double2DFrom.getValueAtTime(frame, dimension = dimension)", { {from2D, 0} }, 3. },
        // a name that ends with the name of a method is not a call of it: the search gave up and registered nothing
        { "a function whose name ends in get", "def target(x): return x\nret = target(thisNode.doubleFrom.getValueAtTime(frame, 0))", { {from, 0} }, 50., true },
        { "a variable whose name ends in get, at the end", "budget = 0\nret = thisNode.doubleFrom.getValueAtTime(frame, 0) + budget", { {from, 0} }, 50., true },
        { "a method read without a call, at the end", "ret = thisNode.doubleFrom.getValueAtTime(frame, 0)\nf = {}.get", { {from, 0} }, 50., true },
        // the get() of something that isn't a parameter registers nothing: it made the script fail, and the expression
        // was refused
        { "the get() of a dict", "d = {\"k\": 1}\nret = d.get(\"k\", 0) * thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        { "the get() of a dict, with an index", "d = {\"k\": [0, 1]}\nret = d.get(\"k\")[1] * thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50., true },
        // a negative dimension reads nothing (getValue() returns 0) and registers nothing: it was registered (an
        // assertion in builds with assertions)
        { "a negative dimension of getValue()", "thisNode.double2DFrom.getValue(-2) + thisNode.doubleFrom.getValueAtTime(frame, 0)", { {from, 0} }, 50. },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.id);
        to->clearExpression(0, true);
        try {
            to->setExpression(0, c.expression, c.hasRetVariable, true /*failIfInvalid*/);
        } catch (const std::exception& e) {
            ADD_FAILURE() << c.expression << " was refused: " << e.what();
            continue;
        }
        std::string error;
        EXPECT_TRUE( to->isExpressionValid(0, &error) ) << c.expression << ": " << error;
        EXPECT_NEAR( c.valueAt5, to->getValueAtTime(5.), 1e-9 ) << c.expression;
        std::list<std::pair<KnobIWPtr, int> > deps;
        EXPECT_TRUE( to->getExpressionDependencies(0, deps) ) << c.expression << ": no dependency";
        EXPECT_EQ( c.reads.size(), deps.size() ) << c.expression;
        for (const Read& r : c.reads) {
            bool found = false;
            for (std::list<std::pair<KnobIWPtr, int> >::const_iterator it = deps.begin(); it != deps.end(); ++it) {
                found = found || ( (it->first.lock() == r.knob) && (it->second == r.dimension) );
            }
            EXPECT_TRUE(found) << c.expression << ": " << r.knob->getName() << " dimension " << r.dimension << " is not a dependency";
        }
    }
    // a negative index of get() (#2848, case 5): the tuples that get() returns refuse it (IndexError), as in Natron
    // 2.5, so the expression is refused when it is validated, before any dependency is registered (no assertion)
    to->clearExpression(0, true);
    EXPECT_THROW( to->setExpression(0, "thisNode.double2DFrom.get()[-2]", false, true /*failIfInvalid*/), std::exception );
    std::list<std::pair<KnobIWPtr, int> > negativeDeps;
    to->getExpressionDependencies(0, negativeDeps);
    EXPECT_TRUE( negativeDeps.empty() ) << negativeDeps.size() << " dependencies registered for get()[-2]";
    to->clearExpression(0, true);
}

// A call on a name that exists only inside a function of the expression, such as its argument, can't be registered:
// the script that registers the dependencies runs at the top level, where the name doesn't exist. It made that script
// fail, so that the expression was refused (#2848). The expression is accepted, and the other parameters it reads are
// registered.
TEST_F(KnobExpressionCacheTest, ACallOnAFunctionArgumentDoesNotRefuseTheExpression)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr from2D = knob("double2DFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && from2D && to);
    from->setValue(2., ViewSpec::all(), 0);
    from2D->setValue(3., ViewSpec::all(), 0);
    from2D->setValue(7., ViewSpec::all(), 1);

    const std::string expression = "def f(p):\n    return p.getValue()\nret = f(thisNode.doubleFrom) + thisNode.double2DFrom.getValue(1)";
    try {
        to->setExpression(0, expression, true /*hasRetVariable*/, true /*failIfInvalid*/);
    } catch (const std::exception& e) {
        FAIL() << expression << " was refused: " << e.what();
    }
    std::string error;
    EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
    EXPECT_NEAR( 9., to->getValue(), 1e-9 );
    std::list<std::pair<KnobIWPtr, int> > deps;
    EXPECT_TRUE( to->getExpressionDependencies(0, deps) );
    bool found = false;
    for (std::list<std::pair<KnobIWPtr, int> >::const_iterator it = deps.begin(); it != deps.end(); ++it) {
        found = found || ( (it->first.lock() == from2D) && (it->second == 1) );
    }
    EXPECT_TRUE(found) << "double2DFrom dimension 1 is not a dependency";
    to->clearExpression(0, true);
}

// The script that registers the parameters that an expression reads runs the expression at the top level, at frame 0
// (KnobHelperPrivate::parseListenersFromExpression()), where an expression that validation accepts, at the current
// frame, can fail: 1 / frame. The expression was refused, and a project load, whose restoreExpressions() catches the
// error outside its loop over the dimensions, skipped the expressions of the knob's other dimensions (#3121). It is now
// accepted and restored, with its value. The parameters it reads are not registered (the script fails before it gets
// to them), as for an expression that Natron 2.5.0 could not parse, such as the second case.
TEST_F(KnobExpressionCacheTest, AnExpressionThatFailsAtFrame0IsAccepted)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr from = knob("doubleFrom");
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(from && to);
    // doubleFrom is 10 x the frame, from frame 0 to frame 20
    from->setValueAtTime(0., 0., ViewSpec::all(), 0);
    from->setValueAtTime(20., 200., ViewSpec::all(), 0);

    const std::string expressions[] = {
        "ret = thisNode.doubleFrom.getValueAtTime(frame, 0) / frame",
        "def target(x): return x\nret = target(thisNode.doubleFrom.getValueAtTime(frame, 0)) / frame",
    };
    for (const std::string& expression : expressions) {
        SCOPED_TRACE(expression);
        to->clearExpression(0, true);
        try {
            to->setExpression(0, expression, true /*hasRetVariable*/, true /*failIfInvalid*/);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "refused: " << e.what();
            continue;
        }
        std::string error;
        EXPECT_TRUE( to->isExpressionValid(0, &error) ) << error;
        EXPECT_NEAR( 10., to->getValueAtTime(5.), 1e-9 );

        // as a project load restores it
        to->clearExpression(0, true);
        EXPECT_NO_THROW( to->restoreExpression(0, expression, true /*hasRetVariable*/) );
        EXPECT_EQ( expression, to->getExpression(0) );
        EXPECT_NEAR( 10., to->getValueAtTime(5.), 1e-9 );
    }
    to->clearExpression(0, true);
}

// The value of an expression that the Curve Editor draws (getValueAtWithExpression(), evaluateExpression_pod()) was
// never released: one Python object leaked per sample at each repaint (#2615). The frames are not the timeline's, so
// that no result is cached and each read evaluates the expression.
TEST_F(KnobExpressionCacheTest, TheValueOfAnExpressionDrawnByTheCurveEditorIsReleased)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr to = knob("doubleTo");
    ASSERT_TRUE(to);
    std::string err;
    // a float that is not shared with other code: only __main__ and the results of the expression refer to it
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTestValue2615 = 1.5e300\n", &err, 0) ) << err;
    to->setExpression(0, "natronTestValue2615", false /*hasRetVariable*/, false /*failIfInvalid*/);
    ASSERT_FALSE( to->getExpression(0).empty() );
    {
        PythonGILLocker pgl;
        const PythonObjectRef value( PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestValue2615") );
        ASSERT_TRUE( value.get() );
        EXPECT_EQ( 1.5e300, to->getValueAtWithExpression(100., ViewIdx(0), 0) );
        const Py_ssize_t count = Py_REFCNT( value.get() );
        for (int frame = 101; frame <= 110; ++frame) {
            EXPECT_EQ( 1.5e300, to->getValueAtWithExpression(frame, ViewIdx(0), 0) );
        }
        EXPECT_EQ( count, Py_REFCNT( value.get() ) ) << "a reference leaked at each evaluation";
    }
    to->clearExpression(0, true);
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestValue2615\n", &err, 0) ) << err;
}
