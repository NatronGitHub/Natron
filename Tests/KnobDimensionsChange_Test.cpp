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

// A change of several dimensions of one knob is one change for its holder (#2637,
// https://github.com/NatronGitHub/Natron/issues/2637): the knobChanged handler (onKnobValueChanged(), i.e. an OpenFX
// effect's kOfxActionInstanceChanged and the Python onParamChanged callback) is called once, after all the
// dimensions are set. Here, for the values set while the holder can't take them (a node during a render), which
// Knob<T>::dequeueValuesSet() applies later. The OpenFX and Python writers are tested in
// OfxInstanceChanged_Test.cpp (MultiDimensionWriteIsOneChange).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_USING

namespace {
// A knob holder whose setValue() calls can be queued, as those of a node during a render
// (EffectInstance::canSetValue()), and that records the values of its 2D knob that each knobChanged handler call reads.
class DimensionsChangeTestHolder
    : public KnobHolder
{
public:
    DimensionsChangeTestHolder()
        : KnobHolder( appPTR->getTopLevelInstance() )
        , throwOnChange(false)
        , _canSet(true)
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}

    void setCanSetValue(bool canSet) { _canSet = canSet; }

    KnobDoublePtr knob;
    std::vector<std::pair<double, double> > changes;
    // for each change, whether the handler read the knob as one at once (KnobHelper::readDimensionsAsOne()): no write
    // of the knob was still marked while its handler ran
    std::vector<bool> readsAsOne;
    bool throwOnChange; // the handler throws after recording the values, as a host error would

protected:
    virtual bool canSetValue() const OVERRIDE FINAL { return _canSet; }

    virtual bool onKnobValueChanged(KnobI* k,
                                    ValueChangedReasonEnum /*reason*/,
                                    double /*time*/,
                                    ViewSpec /*view*/,
                                    bool /*originatedFromMainThread*/) OVERRIDE FINAL
    {
        if ( knob && (k == knob.get()) ) {
            changes.push_back( std::make_pair( knob->getValue(0), knob->getValue(1) ) );
            readsAsOne.push_back( knob->readDimensionsAsOne([]() {}, std::chrono::milliseconds(20)) );
            if (throwOnChange) {
                throw std::runtime_error("knobChanged failed");
            }
        }

        return true;
    }

private:
    std::atomic<bool> _canSet;
};
} // anonymous namespace

// A knobChanged handler that throws while the change of a write of several dimensions is reported: the exception
// reaches the writer, the change was ended once (before, its destructor ended it again during the unwinding, which
// failed an assertion), and the next write is one change again.
TEST(KnobDimensionsChange, ThrowingHandlerEndsTheChange)
{
    DimensionsChangeTestHolder holder;
    holder.initializeKnobsPublic();
    holder.knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 2);
    holder.knob->setName("value");
    holder.throwOnChange = true;
    EXPECT_THROW( holder.knob->setValues(1., 2., ViewSpec::all(), eValueChangedReasonUserEdited), std::runtime_error );
    ASSERT_EQ( 1u, holder.changes.size() );
    EXPECT_EQ( 1., holder.changes[0].first );
    EXPECT_EQ( 2., holder.changes[0].second );

    holder.throwOnChange = false;
    holder.changes.clear();
    holder.knob->setValues(3., 4., ViewSpec::all(), eValueChangedReasonUserEdited);
    ASSERT_EQ( 1u, holder.changes.size() );
    EXPECT_EQ( 3., holder.changes[0].first );
    EXPECT_EQ( 4., holder.changes[0].second );
    holder.knob.reset();
}

// The two dimensions set during the render by another thread (the render's) are applied by dequeueValuesSet() as one
// change, which reads both values. Before, each dimension was reported, the first one with the second one not set yet.
// Set on the main thread during the render, each value is reported when it is set, as outside a render, and not again
// by dequeueValuesSet(); a setValues() of both dimensions is one change there too.
TEST(KnobDimensionsChange, QueuedDimensionsAreOneChange)
{
    DimensionsChangeTestHolder holder;
    holder.initializeKnobsPublic();
    holder.knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 2);
    holder.knob->setName("value");
    holder.setCanSetValue(false);
    std::thread render([&holder]() {
        holder.knob->setValue(1., ViewSpec::all(), 0); // queued
        holder.knob->setValue(2., ViewSpec::all(), 1); // queued
    });
    render.join();
    EXPECT_TRUE( holder.changes.empty() ); // reported when the render is over, on the main thread

    holder.setCanSetValue(true);
    holder.knob->dequeueValuesSet(false /*disableEvaluation*/);
    ASSERT_EQ( 1u, holder.changes.size() );
    EXPECT_EQ( 1., holder.changes[0].first );
    EXPECT_EQ( 2., holder.changes[0].second );
    // the queued values are set: the handler runs unmarked
    ASSERT_EQ( 1u, holder.readsAsOne.size() );
    EXPECT_TRUE(holder.readsAsOne[0]);

    holder.changes.clear();
    holder.setCanSetValue(false);
    holder.knob->setValue(3., ViewSpec::all(), 0); // queued
    holder.knob->setValue(4., ViewSpec::all(), 1); // queued
    ASSERT_EQ( 2u, holder.changes.size() );
    EXPECT_EQ( 3., holder.changes[0].first );
    EXPECT_EQ( 2., holder.changes[0].second );
    EXPECT_EQ( 3., holder.changes[1].first );
    EXPECT_EQ( 4., holder.changes[1].second );
    holder.changes.clear();
    holder.setCanSetValue(true);
    holder.knob->dequeueValuesSet(false /*disableEvaluation*/);
    EXPECT_TRUE( holder.changes.empty() );
    EXPECT_EQ( 3., holder.knob->getValue(0) );
    EXPECT_EQ( 4., holder.knob->getValue(1) );

    // setValues() on the main thread during the render: one change when it is set, which reads both values, and not
    // again by dequeueValuesSet() (KnobDimensionsChange_RAII::collectQueued())
    holder.changes.clear();
    holder.setCanSetValue(false);
    holder.knob->setValues(5., 6., ViewSpec::all(), eValueChangedReasonUserEdited); // queued
    ASSERT_EQ( 1u, holder.changes.size() );
    EXPECT_EQ( 5., holder.changes[0].first );
    EXPECT_EQ( 6., holder.changes[0].second );
    holder.setCanSetValue(true);
    holder.knob->dequeueValuesSet(false /*disableEvaluation*/);
    EXPECT_EQ( 1u, holder.changes.size() );
    EXPECT_EQ( 5., holder.knob->getValue(0) );
    EXPECT_EQ( 6., holder.knob->getValue(1) );
    holder.knob.reset();
}

// Knob<T>::setValues() refreshes the listeners of every dimension that it sets. A knob linked dimension by dimension
// to another one (as the knobs of the selected Roto shapes are linked to the panel's) gets a copy of each value of its
// master, which it keeps when it is unlinked. setValues() set its first dimensions with their value changes blocked,
// which skipped their listeners: once unlinked, the knob had its old first value back (the note at the top of
// Gui/HostOverlay.cpp).
TEST(KnobDimensionsChange, SetValuesRefreshesTheListenersOfEveryDimension)
{
    DimensionsChangeTestHolder holder;
    holder.initializeKnobsPublic();
    KnobDoublePtr master = AppManager::createKnob<KnobDouble>(&holder, std::string("master"), 2);
    master->setName("master");
    KnobDoublePtr slave = AppManager::createKnob<KnobDouble>(&holder, std::string("slave"), 2);
    slave->setName("slave");
    for (int i = 0; i < 2; ++i) {
        ASSERT_TRUE( slave->slaveTo(i, master, i) );
    }
    master->setValues(3., 4., ViewSpec::all(), eValueChangedReasonUserEdited);
    for (int i = 0; i < 2; ++i) {
        slave->unSlave(i, false /*copyState*/);
    }
    EXPECT_EQ( 3., slave->getValue(0) );
    EXPECT_EQ( 4., slave->getValue(1) );
}

// A KnobDimensionsChange_RAII given the time, view and reason of the change makes all the changes of the knob one
// change, also those of the key functions, which take other reasons and views: the undo of a value edit of an
// animated knob sets the values and sets the old keys back or removes the new ones. Without them, each dimension was a
// change of its own, which read the dimensions after it not set yet.
TEST(KnobDimensionsChange, ValuesAndKeysAreOneChange)
{
    DimensionsChangeTestHolder holder;
    holder.initializeKnobsPublic();
    holder.knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 2);
    holder.knob->setName("value");
    KeyFrame key;
    for (int i = 0; i < 2; ++i) {
        holder.knob->setValueAtTime(1., 0., ViewSpec::all(), i, eValueChangedReasonPluginEdited, &key);
        holder.knob->setValueAtTime(2., 0., ViewSpec::all(), i, eValueChangedReasonPluginEdited, &key);
    }
    holder.changes.clear();
    {
        KnobDimensionsChange_RAII change(holder.knob, 1., ViewSpec::current(), eValueChangedReasonUserEdited);
        for (int i = 0; i < 2; ++i) {
            holder.knob->setValueAtTime(1., 5. + i, ViewSpec::current(), i, eValueChangedReasonUserEdited, &key);
            // as the undo removes a key: reported with eValueChangedReasonNatronInternalEdited
            holder.knob->onKeyFrameRemoved(2., ViewIdx(0), i, false);
        }
    }
    ASSERT_EQ( 1u, holder.changes.size() );
    EXPECT_EQ( 5., holder.changes[0].first );
    EXPECT_EQ( 6., holder.changes[0].second );
    holder.knob.reset();
}
