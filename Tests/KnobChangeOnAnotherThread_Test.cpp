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

#include <atomic>
#include <functional>
#include <string>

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
// changes and its render requests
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

    virtual void onSignificantEvaluateAboutToBeCalled(KnobI* /*knob*/) OVERRIDE FINAL { ++hashChanges; }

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
