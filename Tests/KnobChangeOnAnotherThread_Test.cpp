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

// A value set on another thread than the main one (KnobHolder::endChanges(), #2698): the value is set at once, the
// bracket of the change closes on that thread, and the rest is handled later on the main thread: the knob changed
// handler, the hash change (onSignificantEvaluateAboutToBeCalled()) and the render request (evaluate()), which
// endChanges(true) discards. Tests/OfxInstanceChanged_Test.cpp checks it with an OpenFX plug-in and a Python callback.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// A knob holder that counts its knob changed handler calls (and those on another thread than the main one), its hash
// changes and its render requests, and records whether each hash change marks the project modified
class ChangeCountingHolder
    : public KnobHolder
{
public:
    ChangeCountingHolder()
        : KnobHolder( appPTR->getTopLevelInstance() )
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}

    void setCanSetValue(bool canSet) { _canSet = canSet; }

    std::atomic<int> handlerCalls{0};
    std::atomic<int> handlerCallsOffMainThread{0};
    std::atomic<int> hashChanges{0};
    std::atomic<int> evaluations{0};
    // the hash changes (on the main thread): the first knob changed, and whether the change marks the project modified
    std::vector<std::pair<KnobI*, bool> > projectMarks;
    // called by the handler (on the main thread), e.g. to set a value on another thread while the change is handled
    std::function<void()> onChange;

protected:
    virtual bool canSetValue() const OVERRIDE FINAL { return _canSet; }

    virtual bool onKnobValueChanged(KnobI* /*k*/,
                                    ValueChangedReasonEnum /*reason*/,
                                    double /*time*/,
                                    ViewSpec /*view*/,
                                    bool /*originatedFromMainThread*/) OVERRIDE FINAL
    {
        ++handlerCalls;
        if ( QThread::currentThread() != qApp->thread() ) {
            ++handlerCallsOffMainThread;
        }
        if (onChange) {
            std::function<void()> f;
            f.swap(onChange); // once
            f();
        }

        return true;
    }

    virtual void onSignificantEvaluateAboutToBeCalled(KnobI* knob,
                                                      bool marksProjectModified,
                                                      bool /*hasNewValues*/) OVERRIDE FINAL
    {
        ++hashChanges;
        projectMarks.push_back( std::make_pair(knob, marksProjectModified) );
    }

    virtual void evaluate(bool /*isSignificant*/,
                          bool /*refreshMetadata*/) OVERRIDE FINAL { ++evaluations; }

private:
    std::atomic<bool> _canSet{true};
};
} // anonymous namespace

// A setValue() on another thread: nothing but the value before the main thread handles the change, then the handler,
// the hash change and the render request, once each, on the main thread
TEST(KnobChangeOnAnotherThread, IsHandledOnTheMainThread)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr knob = AppManager::createKnob<KnobInt>(&holder, std::string("value"), 1);
    knob->setName("value");
    std::atomic<bool> blockedAfterSet(true);
    {
        NatronTest::JoiningThread thread([&]() {
            knob->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
            blockedAfterSet = holder.isEvaluationBlocked();
        });
    }
    EXPECT_EQ( 1, knob->getValue() );
    EXPECT_FALSE(blockedAfterSet) << "the bracket of the change stayed open on the thread that set the value";
    EXPECT_FALSE( holder.isEvaluationBlocked() );
    EXPECT_EQ(0, holder.handlerCalls);
    EXPECT_EQ(0, holder.hashChanges);
    EXPECT_EQ(0, holder.evaluations);

    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ(1, holder.handlerCalls);
    EXPECT_EQ(0, holder.handlerCallsOffMainThread);
    EXPECT_EQ(1, holder.hashChanges);
    EXPECT_EQ(1, holder.evaluations);
    EXPECT_FALSE( holder.isEvaluationBlocked() );
}

// Two sets in a beginChanges()/endChanges(true) bracket on another thread: one change of the knob, handled on the main
// thread, and no render request (endChanges() keeps discardRendering)
TEST(KnobChangeOnAnotherThread, KeepsDiscardRendering)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr knob = AppManager::createKnob<KnobInt>(&holder, std::string("value"), 1);
    knob->setName("value");
    {
        NatronTest::JoiningThread thread([&]() {
            holder.beginChanges();
            knob->setValue(2, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
            knob->setValue(3, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
            holder.endChanges(true /*discardRendering*/);
        });
    }
    EXPECT_EQ( 3, knob->getValue() );
    EXPECT_FALSE( holder.isEvaluationBlocked() );
    EXPECT_EQ(0, holder.handlerCalls);

    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ(1, holder.handlerCalls);
    EXPECT_EQ(0, holder.handlerCallsOffMainThread);
    EXPECT_EQ(1, holder.hashChanges);
    EXPECT_EQ(0, holder.evaluations) << "endChanges(true) on another thread requested a render";
}

// The holder starts rendering (canSetValue() false) after a set on another thread, before the main thread handled its
// change: the next set is queued, as it is without that change (isSetValueCurrentlyPossible() does not answer from the
// beginChanges() of the earlier bracket)
TEST(KnobChangeOnAnotherThread, NextSetSeesTheRender)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr knob = AppManager::createKnob<KnobInt>(&holder, std::string("value"), 1);
    knob->setName("value");
    {
        NatronTest::JoiningThread thread([&]() {
            knob->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
        });
    }
    holder.setCanSetValue(false);
    EXPECT_FALSE( holder.isSetValueCurrentlyPossible() );

    holder.setCanSetValue(true);
    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ(1, holder.handlerCalls);
    EXPECT_TRUE( holder.isSetValueCurrentlyPossible() );
}

// A set on another thread while the main thread handles a change of the holder, in its bracket: the other thread's
// bracket is not the outermost one, and its change, made after the main thread took the changes of its bracket, is
// handled on the main thread once that bracket ends
TEST(KnobChangeOnAnotherThread, IsHandledAfterAnOpenBracketOfTheMainThread)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr first = AppManager::createKnob<KnobInt>(&holder, std::string("first"), 1);
    first->setName("first");
    KnobIntPtr second = AppManager::createKnob<KnobInt>(&holder, std::string("second"), 1);
    second->setName("second");
    holder.onChange = [&]() {
        NatronTest::JoiningThread thread([&]() {
            second->setValue(2, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
        });
    };
    first->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( 2, second->getValue() );
    EXPECT_EQ(1, holder.handlerCalls) << "the change of the other thread was handled in the bracket of the main thread";
    EXPECT_FALSE( holder.isEvaluationBlocked() );

    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ(2, holder.handlerCalls) << "the change of the other thread was not handled";
    EXPECT_EQ(0, holder.handlerCallsOffMainThread);
    EXPECT_EQ(2, holder.evaluations);
}

// The same, in a bracket of the main thread that ends with endChanges(true): the change of the other thread, left to
// that bracket, is handled without a render request, as the changes of the brackets nested in it on the main thread
TEST(KnobChangeOnAnotherThread, LeftOverKeepsDiscardRendering)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr first = AppManager::createKnob<KnobInt>(&holder, std::string("first"), 1);
    first->setName("first");
    KnobIntPtr second = AppManager::createKnob<KnobInt>(&holder, std::string("second"), 1);
    second->setName("second");
    holder.onChange = [&]() {
        NatronTest::JoiningThread thread([&]() {
            second->setValue(2, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
        });
    };
    // the change of first is handled by this endChanges(true) itself, not by a bracket nested in it
    holder.beginChanges();
    holder.appendValueChange(first, -1, false, 0, ViewSpec::all(), eValueChangedReasonUserEdited, eValueChangedReasonUserEdited);
    holder.endChanges(true /*discardRendering*/);
    EXPECT_EQ( 2, second->getValue() );
    EXPECT_EQ(1, holder.handlerCalls);
    EXPECT_FALSE( holder.isEvaluationBlocked() );

    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ(2, holder.handlerCalls) << "the change of the other thread was not handled";
    EXPECT_EQ(0, holder.handlerCallsOffMainThread);
    EXPECT_EQ(0, holder.evaluations) << "the change left to an endChanges(true) bracket requested a render";
}

namespace {
// Whether one of the hash changes of the holder marks the project modified
bool
marksTheProject(const ChangeCountingHolder& holder)
{
    for (const auto& mark : holder.projectMarks) {
        if (mark.second) {
            return true;
        }
    }

    return false;
}

// The marks of the hash changes of the holder that the changes of a knob made
std::vector<bool>
marksOf(const ChangeCountingHolder& holder,
        const KnobIPtr& knob)
{
    std::vector<bool> marks;
    for (const auto& mark : holder.projectMarks) {
        if ( mark.first == knob.get() ) {
            marks.push_back(mark.second);
        }
    }

    return marks;
}

// Sets the values on another thread while the holder renders (canSetValue() false): they are queued
void
setDuringARender(ChangeCountingHolder& holder,
                 const KnobIntPtr& knob,
                 const std::vector<int>& values)
{
    holder.setCanSetValue(false);
    {
        NatronTest::JoiningThread thread([&]() {
            for (int v : values) {
                knob->setValue(v, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
            }
        });
    }
    holder.setCanSetValue(true);
}
} // anonymous namespace

// Values that a render thread queued and that end as the knob was (here set, then set back): dequeued when the render
// ends, they are evaluated, but they don't change the project, which isn't marked modified
// (Knob<T>::dequeueValuesSet(), KnobHolder::UnchangedValuesScope)
TEST(KnobChangeOnAnotherThread, QueuedValuesSetBackDontMarkTheProject)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr knob = AppManager::createKnob<KnobInt>(&holder, std::string("value"), 1);
    knob->setName("value");
    knob->setValue(5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    holder.projectMarks.clear();

    setDuringARender(holder, knob, {7, 5});
    EXPECT_EQ( 5, knob->getValue() );
    KnobHolder::handleChangesPostedToMainThread();
    holder.dequeueValuesSet();
    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ( 5, knob->getValue() );
    EXPECT_FALSE( holder.projectMarks.empty() ) << "the dequeued values were not evaluated";
    EXPECT_FALSE( marksTheProject(holder) ) << "values set back to the knob's value marked the project";
}

// A value that a render thread queued and that changes the knob marks the project modified when it is dequeued
TEST(KnobChangeOnAnotherThread, QueuedValueChangeMarksTheProject)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr knob = AppManager::createKnob<KnobInt>(&holder, std::string("value"), 1);
    knob->setName("value");
    knob->setValue(5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    holder.projectMarks.clear();

    setDuringARender(holder, knob, {7});
    KnobHolder::handleChangesPostedToMainThread();
    holder.dequeueValuesSet();
    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ( 7, knob->getValue() );
    EXPECT_TRUE( marksTheProject(holder) ) << "a dequeued value that changed the knob didn't mark the project";
}

// A save rebases the file paths of the nodes on the new folder of the project, in a KnobHolder::UnchangedValuesScope:
// that doesn't mark the project modified, also from another thread, whose changes are handled later, or during a render,
// which queues them; but an edit made before it in the same bracket or render does
TEST(KnobChangeOnAnotherThread, UnchangedValuesScopeDoesntMarkTheProject)
{
    for (const bool rendering : { false, true }) {
        for (const bool edited : { false, true }) {
            SCOPED_TRACE(std::string(rendering ? "during a render" : "no render") + (edited ? ", after an edit" : ""));
            ChangeCountingHolder holder;
            holder.initializeKnobsPublic();
            KnobIntPtr knob = AppManager::createKnob<KnobInt>(&holder, std::string("value"), 1);
            knob->setName("value");
            knob->setValue(5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
            holder.projectMarks.clear();

            holder.setCanSetValue(!rendering);
            {
                NatronTest::JoiningThread thread([&]() {
                    KnobChanges_RAII changes(&holder);
                    if (edited) {
                        knob->setValue(6, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
                    }
                    const KnobHolder::UnchangedValuesScope unchanged( knob.get() );
                    knob->setValue(7, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, NULL);
                });
            }
            holder.setCanSetValue(true);
            KnobHolder::handleChangesPostedToMainThread();
            holder.dequeueValuesSet();
            KnobHolder::handleChangesPostedToMainThread();
            EXPECT_EQ( 7, knob->getValue() );
            EXPECT_FALSE( holder.projectMarks.empty() ) << "the change was not evaluated";
            EXPECT_EQ( edited, marksTheProject(holder) );
        }
    }
}

// The knob changed handler of queued values that leave their knob as it was sets another knob: that knock-on change
// marks the project modified (the UnchangedValuesScope covers the dequeued knob only)
TEST(KnobChangeOnAnotherThread, KnockOnChangeOfUnchangedQueuedValuesMarksTheProject)
{
    ChangeCountingHolder holder;
    holder.initializeKnobsPublic();
    KnobIntPtr first = AppManager::createKnob<KnobInt>(&holder, std::string("first"), 1);
    first->setName("first");
    KnobIntPtr second = AppManager::createKnob<KnobInt>(&holder, std::string("second"), 1);
    second->setName("second");
    first->setValue(5, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    holder.projectMarks.clear();

    setDuringARender(holder, first, {7, 5});
    KnobHolder::handleChangesPostedToMainThread();
    holder.onChange = [&]() {
        second->setValue(3, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
    };
    holder.dequeueValuesSet();
    KnobHolder::handleChangesPostedToMainThread();
    EXPECT_EQ( 5, first->getValue() );
    EXPECT_EQ( 3, second->getValue() ) << "the handler didn't run";
    // per knob: the dequeued knob, unchanged, marks nothing; the knock-on change of the other knob marks the project
    const std::vector<bool> firstMarks = marksOf(holder, first);
    const std::vector<bool> secondMarks = marksOf(holder, second);
    const auto isMarked = [](bool marked) { return marked; };
    EXPECT_TRUE( std::none_of(firstMarks.begin(), firstMarks.end(), isMarked) ) << "the unchanged dequeued knob marked the project";
    EXPECT_FALSE( secondMarks.empty() ) << "the handler's change of another knob was not evaluated";
    EXPECT_TRUE( std::all_of(secondMarks.begin(), secondMarks.end(), isMarked) ) << "the handler's change of another knob didn't mark the project";
}
