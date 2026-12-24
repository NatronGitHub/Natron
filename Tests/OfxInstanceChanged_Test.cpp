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

// "All change actions are bracketed by a pair of kOfxActionBeginInstanceChanged and kOfxActionEndInstanceChanged
// actions" (OFX 1.5.1 ofxCore.h, kOfxActionInstanceChanged), with the reason of the change, and "For
// BeginInstanceChanged, InstanceChanged will be called at least once". The test plug-in net.natron.test.Params
// (Tests/OfxTestPlugin) counts these actions, and the errors: an instance change outside a bracket or with another
// reason than its bracket, an end without a begin or with another reason, and these actions on another thread than
// the main one (they are not among the actions that "can be called on a render thread", ofxThreadSafety.rst).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <functional>
#include <list>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QTemporaryDir>
#include <QThread>


#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/PythonUndoGroup.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kCounters[] = {
    "Params.begin", "Params.end", "Params.instanceChanged", "Params.openBrackets",
    "Params.begin." kOfxChangeUserEdited, "Params.begin." kOfxChangePluginEdited,
    "Params.instanceChanged.chainSource", "Params.instanceChanged.chainTarget", "Params.instanceChanged.intFrom",
    "Params.error.instanceChangedOutsideBracket", "Params.error.instanceChangedReasonMismatch",
    "Params.error.unmatchedEnd", "Params.error.endReasonMismatch", "Params.error.noReason",
    "Params.error.offMainThread",
};

// Waits until the nodes of project that are not in before are gone, delivering the queued signals of the main thread
// meanwhile, as its event loop would; false if some are left after timeoutMs. A node destroyed (Effect.destroy()) while
// its renders have not quit yet, e.g. a Write's scheduler thread just after a blocking render returned, stays in the
// project, deactivated, until they have (Node::destroyNode()): a watcher thread waits for them, and its end is a queued
// signal (GenericWatcher::taskFinished()), whose slot completes the destruction.
bool
waitForDeferredDestructions(const ProjectPtr& project,
                            const NodesList& before,
                            int timeoutMs = 30000)
{
    QElapsedTimer timer;
    timer.start();
    for (;;) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        bool left = false;
        for (const NodePtr& node : project->getNodes()) {
            if ( std::find(before.begin(), before.end(), node) == before.end() ) {
                left = true;
                break;
            }
        }
        if (!left) {
            return true;
        }
        if (timer.elapsed() >= timeoutMs) {
            return false;
        }
        QThread::msleep(1);
    }
}

class OfxInstanceChangedTest
    : public NatronTestPlugin::ParamsNodeTest
{
protected:
    EffectInstancePtr _effect;
    std::map<std::string, int> _start;

    virtual void SetUp() OVERRIDE
    {
        ParamsNodeTest::SetUp();
        if (_node) {
            _effect = _node->getEffectInstance();
        }
        resetCounters();
    }

    virtual void TearDown() OVERRIDE
    {
        _effect.reset();
        ParamsNodeTest::TearDown();
    }

    void resetCounters()
    {
        for (std::size_t i = 0; i < sizeof(kCounters) / sizeof(kCounters[0]); ++i) {
            _start[kCounters[i]] = NatronTestPlugin::counter(kCounters[i]);
        }
    }

    // the change of a counter since the last resetCounters()
    int delta(const std::string& name)
    {
        return NatronTestPlugin::counter(name) - _start[name];
    }

    // no bracketing error, and no bracket left open
    void expectNoError()
    {
        EXPECT_EQ( 0, delta("Params.error.instanceChangedOutsideBracket") );
        EXPECT_EQ( 0, delta("Params.error.instanceChangedReasonMismatch") );
        EXPECT_EQ( 0, delta("Params.error.unmatchedEnd") );
        EXPECT_EQ( 0, delta("Params.error.endReasonMismatch") );
        EXPECT_EQ( 0, delta("Params.error.noReason") );
        EXPECT_EQ( 0, delta("Params.error.offMainThread") );
        EXPECT_EQ( 0, delta("Params.openBrackets") );
        EXPECT_EQ( delta("Params.begin"), delta("Params.end") );
    }

    KnobIntPtr intKnob(const std::string& name) const
    {
        return std::dynamic_pointer_cast<KnobInt>( _node->getKnobByName(name) );
    }
};
} // anonymous namespace

// A change by the user: one kOfxActionInstanceChanged in one bracket, with the reason kOfxChangeUserEdited.
TEST_F(OfxInstanceChangedTest, UserEdit)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr k = intKnob("intFrom");
    ASSERT_TRUE( bool(k) );

    k->setValue(3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( 1, delta("Params.instanceChanged") );
    EXPECT_EQ( 1, delta("Params.begin") );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) );
    expectNoError();
}

// The plug-in sets a parameter in kOfxActionInstanceChanged: the instance change of that parameter, with the reason
// kOfxChangePluginEdited, has its own bracket.
TEST_F(OfxInstanceChangedTest, PluginEditInInstanceChanged)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr source = intKnob("chainSource");
    KnobIntPtr target = intKnob("chainTarget");
    ASSERT_TRUE(source && target);

    source->setValue(4, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( 5, target->getValue() );
    EXPECT_EQ( 1, delta("Params.instanceChanged.chainSource") );
    EXPECT_EQ( 1, delta("Params.instanceChanged.chainTarget") );
    EXPECT_EQ( 2, delta("Params.instanceChanged") );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangePluginEdited) );
    expectNoError();
}

// A group of value changes (e.g. restoring the default values of a node): a single bracket for all the instance
// changes with the same reason. The instance changes they trigger still get their own bracket.
TEST_F(OfxInstanceChangedTest, Group)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr a = _node->getKnobByName("intFrom");
    KnobIPtr b = _node->getKnobByName("doubleFrom");
    KnobIPtr source = _node->getKnobByName("chainSource");
    ASSERT_TRUE(a && b && source);

    const double time = _effect->getCurrentTime();
    _effect->beginKnobsValuesChanged_public(eValueChangedReasonRestoreDefault);
    _effect->onKnobValueChanged_public(a.get(), eValueChangedReasonRestoreDefault, time, ViewIdx(0), true);
    _effect->onKnobValueChanged_public(b.get(), eValueChangedReasonRestoreDefault, time, ViewIdx(0), true);
    _effect->onKnobValueChanged_public(source.get(), eValueChangedReasonRestoreDefault, time, ViewIdx(0), true);
    _effect->endKnobsValuesChanged_public(eValueChangedReasonRestoreDefault);
    EXPECT_EQ( 4, delta("Params.instanceChanged") );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangePluginEdited) );
    EXPECT_EQ( 2, delta("Params.begin") );
    expectNoError();

    // no change: no bracket ("For BeginInstanceChanged, InstanceChanged will be called at least once")
    resetCounters();
    _effect->beginKnobsValuesChanged_public(eValueChangedReasonUserEdited);
    _effect->endKnobsValuesChanged_public(eValueChangedReasonUserEdited);
    EXPECT_EQ( 0, delta("Params.begin") );
    expectNoError();
}

// Several changes queued while the evaluation of the node is blocked: one bracket per sequence of changes with the
// same reason.
TEST_F(OfxInstanceChangedTest, QueuedChanges)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr a = _node->getKnobByName("intFrom");
    KnobIPtr b = _node->getKnobByName("doubleFrom");
    KnobIPtr c = _node->getKnobByName("boolFrom");
    ASSERT_TRUE(a && b && c);

    const double time = _effect->getCurrentTime();
    _effect->beginChanges();
    _effect->appendValueChange(a, -1, false, time, ViewIdx(0), eValueChangedReasonUserEdited, eValueChangedReasonUserEdited);
    _effect->appendValueChange(b, -1, false, time, ViewIdx(0), eValueChangedReasonUserEdited, eValueChangedReasonUserEdited);
    _effect->appendValueChange(c, -1, false, time, ViewIdx(0), eValueChangedReasonPluginEdited, eValueChangedReasonPluginEdited);
    _effect->endChanges();
    EXPECT_EQ( 3, delta("Params.instanceChanged") );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangePluginEdited) );
    EXPECT_EQ( 2, delta("Params.begin") );
    expectNoError();
}

// The preset of the test plug-in sets other parameters in a paramEditBegin/paramEditEnd block, from
// kOfxActionInstanceChanged: every instance change is bracketed.
TEST_F(OfxInstanceChangedTest, EditBlockInInstanceChanged)
{
    if ( skipped() ) {
        return;
    }
    KnobChoicePtr preset = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("preset") );
    ASSERT_TRUE( bool(preset) );
    const int applied = NatronTestPlugin::counter("Params.presetApplied");

    preset->setValue(2, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( applied + 1, NatronTestPlugin::counter("Params.presetApplied") );
    EXPECT_EQ( 0, preset->getValue() );
    EXPECT_LE( 4, delta("Params.instanceChanged") );
    expectNoError();
}

// Restore Defaults (RestoreDefaultsCommand, KnobHolder::resetKnobsToDefaultValues()): one bracket, and one instance
// change per parameter, whether its value changed or not.
TEST_F(OfxInstanceChangedTest, RestoreDefaults)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr a = intKnob("intFrom");
    KnobDoublePtr b = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName("doubleFrom") );
    KnobIPtr c = _node->getKnobByName("boolFrom");
    ASSERT_TRUE(a && b && c);
    a->setValue(3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    b->setValueAtTime(1., 2., ViewSpec::all(), 0);
    b->setValueAtTime(5., 3., ViewSpec::all(), 0);
    resetCounters();
    const int icA = NatronTestPlugin::counter("Params.instanceChanged.intFrom");
    const int icB = NatronTestPlugin::counter("Params.instanceChanged.doubleFrom");
    const int icC = NatronTestPlugin::counter("Params.instanceChanged.boolFrom");

    std::list<KnobIPtr> knobs;
    knobs.push_back(a);
    knobs.push_back(b);
    knobs.push_back(c);
    _effect->resetKnobsToDefaultValues( knobs, -1, _effect->getCurrentTime() );
    EXPECT_EQ( 0, a->getValue() );
    EXPECT_EQ( 0, b->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( 3, delta("Params.instanceChanged") );
    EXPECT_EQ( icA + 1, NatronTestPlugin::counter("Params.instanceChanged.intFrom") );
    EXPECT_EQ( icB + 1, NatronTestPlugin::counter("Params.instanceChanged.doubleFrom") );
    EXPECT_EQ( icC + 1, NatronTestPlugin::counter("Params.instanceChanged.boolFrom") );
    EXPECT_EQ( 1, delta("Params.begin") );
    EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) );
    expectNoError();
}

// The undo and the redo of a Python undo group (app.undoGroup(), PythonUndoGroupCommand) put the values back with
// cloneAndUpdateGui(), which tells the plug-in nothing: it got no kOfxActionInstanceChanged for the parameters that
// changed, and kept the state of the edits that were undone (#2788). They are user edits: one bracket with
// kOfxChangeUserEdited ("this includes undo/redos", OFX 1.5.1 ofxCore.h, kOfxActionBeginInstanceChanged) around one
// kOfxActionInstanceChanged per restored parameter.
TEST_F(OfxInstanceChangedTest, PythonUndoGroupUndoAndRedo)
{
    if ( skipped() ) {
        return;
    }
    KnobIntPtr a = intKnob("intFrom");
    KnobDoublePtr b = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName("doubleFrom") );
    ASSERT_TRUE(a && b);
    const int a0 = a->getValue();
    const double b0 = b->getValue();
    ASSERT_TRUE( (a0 != 3) && (b0 != 2.5) );

    // what "with app.undoGroup('Two values'): a.setValue(3); b.setValue(2.5)" does
    PythonUndoGroupCommand command("Two values");
    command.recordKnob(a);
    command.recordKnob(b);
    a->setValue(3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    b->setValue(2.5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    command.redo(); // the first redo does nothing: the edits are made

    for (int step = 0; step < 2; ++step) {
        const bool undo = (step == 0);
        SCOPED_TRACE(undo ? "undo" : "redo");
        resetCounters();
        const int icA = NatronTestPlugin::counter("Params.instanceChanged.intFrom");
        const int icB = NatronTestPlugin::counter("Params.instanceChanged.doubleFrom");
        if (undo) {
            command.undo();
        } else {
            command.redo();
        }
        EXPECT_EQ( undo ? a0 : 3, a->getValue() );
        EXPECT_DOUBLE_EQ( undo ? b0 : 2.5, b->getValue() );
        EXPECT_EQ( icA + 1, NatronTestPlugin::counter("Params.instanceChanged.intFrom") );
        EXPECT_EQ( icB + 1, NatronTestPlugin::counter("Params.instanceChanged.doubleFrom") );
        EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) );
        expectNoError();
    }
}

// Setting or removing an expression from Python (Param.setExpression()) changes the value of the parameter: the
// plug-in gets one kOfxActionInstanceChanged in one bracket, with the reason of a user edit, as when the expression
// is set in the GUI, for an int, double, bool and choice parameter (#1336). As with setValue(), nothing is sent if
// nothing changed.
TEST_F(OfxInstanceChangedTest, PythonSetExpression)
{
    if ( skipped() ) {
        return;
    }
    // each step: the expression to set, whether setExpression() succeeds, the expression after it, and the number of
    // kOfxActionInstanceChanged
    struct Step
    {
        const char* expr;
        bool ok;
        const char* exprAfter;
        int instanceChanged;
    };
    const Step steps[] = {
        { "1", true, "1", 1 },           // set
        { "1", true, "1", 0 },           // the same again: no change
        { "1 +", false, "", 1 },         // invalid: removes the previous expression
        { "1 +", false, "", 0 },         // invalid, with no previous expression: no change
        { "1", true, "1", 1 },
        { "", true, "", 1 },             // remove
        { "", true, "", 0 },             // remove again: no change
    };
    const char* const names[] = { "intTo", "doubleTo", "boolTo", "choiceTo" };
    const std::string node = _node->getApp()->getAppIDString() + '.' + _node->getFullyQualifiedName();
    for (std::size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        const std::string name = names[i];
        KnobIPtr knob = _node->getKnobByName(name);
        ASSERT_TRUE( bool(knob) ) << name;
        for (std::size_t s = 0; s < sizeof(steps) / sizeof(steps[0]); ++s) {
            const Step& step = steps[s];
            resetCounters();
            const int ic = NatronTestPlugin::counter("Params.instanceChanged." + name);
            std::string error;
            testing::internal::CaptureStdout(); // the error message of an invalid expression
            const bool ran = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                std::string("assert ") + (step.ok ? "" : "not ") + node + '.' + name + ".setExpression('" + step.expr + "', False)\n",
                &error, 0);
            testing::internal::GetCapturedStdout();
            EXPECT_TRUE(ran) << name << " step " << s << ": " << error;
            EXPECT_EQ( step.exprAfter, knob->getExpression(0) ) << name << " step " << s;
            EXPECT_EQ( ic + step.instanceChanged, NatronTestPlugin::counter("Params.instanceChanged." + name) ) << name << " step " << s;
            EXPECT_EQ( step.instanceChanged, delta("Params.instanceChanged") ) << name << " step " << s;
            EXPECT_EQ( step.instanceChanged, delta("Params.begin") ) << name << " step " << s;
            EXPECT_EQ( step.instanceChanged, delta("Params.begin." kOfxChangeUserEdited) ) << name << " step " << s;
            expectNoError();
        }
    }
}

// A write of several dimensions of one parameter is one change (#2637): the plug-in gets one kOfxActionInstanceChanged
// for it, in one bracket, and the Python "After param changed" callback runs once and reads all the new values. Before,
// paramCopy and the Python set() of an Int2D, Int3D or Color parameter reported every dimension, the first ones with
// the next dimensions not set yet. Double2D and Double3D set() went through Knob<T>::setValues() and were already one
// call; they are here for the parity of the Python API.
TEST_F(OfxInstanceChangedTest, MultiDimensionWriteIsOneChange)
{
    if ( skipped() ) {
        return;
    }
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "natronTestChanges = []\n"
                     "def natronTestRecordChange(thisParam, thisNode, thisGroup, app, userEdited):\n"
                     "    natronTestChanges.append((thisParam.getScriptName(),\n"
                     "                              tuple(thisParam.getValue(i) for i in range(thisParam.getNumDimensions()))))\n",
                     &error, 0) ) << error;
    KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( _node->getKnobByName("onParamChanged") );
    ASSERT_TRUE( bool(callback) );
    callback->setValue( std::string("natronTestRecordChange") );

    const std::string node = _node->getApp()->getAppIDString() + '.' + _node->getFullyQualifiedName();
    // each case: its id, the parameter that changes, the Python script that changes it (or empty for a paramCopy
    // from <prefix>From, set first with the script `from`), and the values that the callback must read
    struct Case
    {
        const char* id;
        const char* param;
        std::string from;   // paramCopy: the Python script that sets <prefix>From
        std::string script; // Python set(): the script
        const char* values;
    };
    const Case cases[] = {
        { "paramCopy double2D", "double2DTo", node + ".double2DFrom.set(1.5, 2.5)", "", "(1.5, 2.5)" },
        { "paramCopy int2D", "int2DTo", node + ".int2DFrom.set(3, 4)", "", "(3, 4)" },
        { "paramCopy double3D", "double3DTo", node + ".double3DFrom.set(1.5, 2.5, 3.5)", "", "(1.5, 2.5, 3.5)" },
        { "paramCopy int3D", "int3DTo", node + ".int3DFrom.set(3, 4, 5)", "", "(3, 4, 5)" },
        { "paramCopy rgb", "rgbTo", node + ".rgbFrom.set(0.25, 0.5, 0.75, 1.)", "", "(0.25, 0.5, 0.75)" },
        { "paramCopy rgba", "rgbaTo", node + ".rgbaFrom.set(0.25, 0.5, 0.75, 0.125)", "", "(0.25, 0.5, 0.75, 0.125)" },
        { "Python Int2DParam.set", "int2DTo", "", node + ".int2DTo.set(6, 7)", "(6, 7)" },
        { "Python Int3DParam.set", "int3DTo", "", node + ".int3DTo.set(6, 7, 8)", "(6, 7, 8)" },
        { "Python Double2DParam.set", "double2DTo", "", node + ".double2DTo.set(6.5, 7.5)", "(6.5, 7.5)" },
        { "Python Double3DParam.set", "double3DTo", "", node + ".double3DTo.set(6.5, 7.5, 8.5)", "(6.5, 7.5, 8.5)" },
        { "Python ColorParam.set rgb", "rgbTo", "", node + ".rgbTo.set(0.5, 0.25, 0.125, 1.)", "(0.5, 0.25, 0.125)" },
        { "Python ColorParam.set rgba", "rgbaTo", "", node + ".rgbaTo.set(0.5, 0.25, 0.125, 0.75)", "(0.5, 0.25, 0.125, 0.75)" },
        { "Python ColorParam.set rgba at a frame", "rgbaTo", "", node + ".rgbaTo.set(0.75, 0.5, 0.25, 0.125, 1)", "(0.75, 0.5, 0.25, 0.125)" },
    };
    for (const Case& c : cases) {
        const std::string param = c.param;
        if ( !c.from.empty() ) {
            ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(c.from + '\n', &error, 0) ) << c.id << ": " << error;
        }
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestChanges[:]\n", &error, 0) ) << error;
        resetCounters();
        const int ic = NatronTestPlugin::counter("Params.instanceChanged." + param);
        if ( !c.from.empty() ) {
            std::string prefix = param.substr(0, param.size() - 2); // without "To"
            OFX::Host::Param::Instance* to = NatronTestPlugin::ofxParam(_node, param);
            OFX::Host::Param::Instance* from = NatronTestPlugin::ofxParam(_node, prefix + "From");
            ASSERT_TRUE(to && from) << c.id;
            EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramCopy(to->getHandle(), from->getHandle(), 0., NULL) ) << c.id;
        } else {
            EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(c.script + '\n', &error, 0) ) << c.id << ": " << error;
        }
        EXPECT_EQ( ic + 1, NatronTestPlugin::counter("Params.instanceChanged." + param) ) << c.id;
        EXPECT_EQ( 1, delta("Params.instanceChanged") ) << c.id;
        EXPECT_EQ( 1, delta("Params.begin") ) << c.id;
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                         std::string("assert natronTestChanges == [('") + param + "', " + c.values + ")], natronTestChanges\n",
                         &error, 0) ) << c.id << ": " << error;
        expectNoError();
    }
    callback->setValue( std::string() );
}

// A value set on another thread than the main one, on a node that is not rendering, e.g. by a Python render callback on
// a node outside the tree it renders, or by a Python thread (#2698): the plug-in's kOfxActionInstanceChanged and its
// bracket run later on the main thread, not on that thread, and so does the Python "After param changed" callback, and
// the node's hash changes then. The value is set at once.
TEST_F(OfxInstanceChangedTest, ValueSetOnAnotherThread)
{
    if ( skipped() ) {
        return;
    }
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "import threading\n"
                     "natronTestCallbackThreads = []\n"
                     "def natronTestRecordThread(thisParam, thisNode, thisGroup, app, userEdited):\n"
                     "    natronTestCallbackThreads.append(threading.current_thread() is threading.main_thread())\n",
                     &error, 0) ) << error;
    KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( _node->getKnobByName("onParamChanged") );
    ASSERT_TRUE( bool(callback) );
    callback->setValue( std::string("natronTestRecordThread") );
    KnobIntPtr k = intKnob("intFrom");
    ASSERT_TRUE( bool(k) );

    const std::string node = _node->getApp()->getAppIDString() + '.' + _node->getFullyQualifiedName();
    const std::function<void()> setFromCpp = [&k]() {
        k->setValue(5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    };
    const std::function<void()> setFromPython = [&node]() {
        std::string pythonError;
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(node + ".intFrom.set(6)\n", &pythonError, 0) ) << pythonError;
    };
    // each case: its id, the value it sets, and what sets it on the other thread
    struct Case
    {
        const char* id;
        int value;
        std::function<void()> set;
    };
    const Case cases[] = {
        { "C++ setValue", 5, setFromCpp },
        { "Python set", 6, setFromPython },
    };
    for (const Case& c : cases) {
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestCallbackThreads[:]\n", &error, 0) ) << error;
        resetCounters();
        const U64 knobsAge = _node->getKnobsAge();
        {
            NatronTest::JoiningThread thread(c.set);
        }
        EXPECT_EQ( c.value, k->getValue() ) << c.id;
        EXPECT_EQ( 0, delta("Params.instanceChanged") ) << c.id << ": the action ran on the thread that set the value";
        EXPECT_EQ( knobsAge, _node->getKnobsAge() ) << c.id << ": the hash changed on the thread that set the value";
        KnobHolder::handleChangesPostedToMainThread();
        EXPECT_NE( knobsAge, _node->getKnobsAge() ) << c.id;
        EXPECT_EQ( 1, delta("Params.instanceChanged") ) << c.id;
        EXPECT_EQ( 1, delta("Params.begin." kOfxChangeUserEdited) ) << c.id;
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                         "assert natronTestCallbackThreads == [True], natronTestCallbackThreads\n", &error, 0) ) << c.id << ": " << error;
        expectNoError();
    }
    callback->setValue( std::string() );
}

// A value set by a Python render callback (the beforeFrameRender of a Write node, on a render thread) on a node outside
// the tree it renders, in a render that blocks the main thread without its event loop, as NatronRenderer's and
// app.render() are: the main thread handles the change while it waits for the render (AppInstance::startWritersRendering()),
// and has handled it when the render returns: the plug-in's kOfxActionInstanceChanged and the Python callback ran, on
// the main thread (#2698).
TEST_F(OfxInstanceChangedTest, ValueSetByARenderCallbackInABlockingRender)
{
    if ( skipped() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const std::string app = _node->getApp()->getAppIDString();
    const std::string node = app + '.' + _node->getFullyQualifiedName();
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "import os, threading, __main__\n"
                     "__main__.natronTestCallbackThreads = []\n"
                     "def natronTestRecordThread(thisParam, thisNode, thisGroup, app, userEdited):\n"
                     "    __main__.natronTestCallbackThreads.append(threading.current_thread() is threading.main_thread())\n"
                     "__main__.natronTestRecordThread = natronTestRecordThread\n"
                     "def natronTestBeforeFrame(frame, thisNode, app):\n"
                     "    " + node + ".intFrom.set(int(frame) + 10)\n"
                     "__main__.natronTestBeforeFrame = natronTestBeforeFrame\n",
                     &error, 0) ) << error;
    KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( _node->getKnobByName("onParamChanged") );
    ASSERT_TRUE( bool(callback) );
    callback->setValue( std::string("natronTestRecordThread") );
    KnobIntPtr k = intKnob("intFrom");
    ASSERT_TRUE( bool(k) );
    resetCounters();

    const ProjectPtr project = _node->getApp()->getProject();
    const NodesList nodesBefore = project->getNodes();
    // the test writer (Tests/OfxTestPlugin/NatronTestPluginVersions.cpp), which writes nothing
    const std::string path = QDir( dir.path() ).filePath( QString::fromUtf8("frame_####.natrontestversion") ).toStdString();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "natronTestGenerator = " + app + ".createNode('" kNatronTestPluginGenerator "')\n"
                     "natronTestWriter = " + app + ".createWriter(" + "r'" + path + "')\n"
                     "natronTestWriter.connectInput(0, natronTestGenerator)\n"
                     "natronTestWriter.getParam('beforeFrameRender').set('natronTestBeforeFrame')\n"
                     "try:\n"
                     "    " + app + ".render(natronTestWriter, 1, 2)\n"
                     "    natronTestThreadsAtReturn = list(__main__.natronTestCallbackThreads)\n"
                     "finally:\n"
                     "    natronTestWriter.destroy()\n"
                     "    natronTestGenerator.destroy()\n"
                     "assert natronTestThreadsAtReturn and all(natronTestThreadsAtReturn), natronTestThreadsAtReturn\n",
                     &error, 0) ) << error;
    // The Write's threads may still run when destroy() is called: the nodes are then destroyed once they have quit. The
    // test waits for it, so that neither the nodes nor the watcher's thread outlive it: the queued end of the destruction
    // stayed in the main thread's queue until the program exited, where ThreadSanitizer reported its destruction as a data
    // race with its construction on the watcher's thread (the queue's mutex, inside libQt5Core, orders them).
    EXPECT_TRUE( waitForDeferredDestructions(project, nodesBefore) ) << "the generator and the writer are still in the project";
    EXPECT_EQ( 12, k->getValue() );
    EXPECT_LE( 1, delta("Params.instanceChanged") ) << "the change was not handled when the render returned";
    EXPECT_EQ( delta("Params.instanceChanged"), delta("Params.instanceChanged.intFrom") );
    expectNoError();
    callback->setValue( std::string() );
}
