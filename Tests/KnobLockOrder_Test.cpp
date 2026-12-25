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

// Stress tests for the lock-order inversions of #1543, which could deadlock two threads:
// - a Curve change (Curve::_lock, then the knob's expression results) against
//   Knob<T>::dequeueValuesSet() (the knob's _valueMutex, then Curve::_lock);
// - A.clone(B) against B.clone(A) (each locked its own _valueMutex, then the other knob's).
// Each test runs both sides in two threads; a watchdog aborts the test binary if they don't finish,
// so a deadlock fails the test instead of hanging it. A ThreadSanitizer build also reports the
// inversion itself ("lock-order-inversion"), even when the threads don't actually deadlock.
// Also the values read on the main thread while a set is queued, and the keyframe edits made just after a render that
// queued values ended (#1955).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/Knob.h"
#include "Engine/KnobGuiI.h"
#include "Engine/KnobTypes.h"
#include "Engine/RectD.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_USING

namespace {
// A knob holder whose setValue() calls can be queued, as those of a node during a render
// (EffectInstance::canSetValue()): they are applied later by dequeueValuesSet().
class LockOrderTestHolder
    : public KnobHolder
{
public:
    LockOrderTestHolder()
        : KnobHolder( appPTR->getTopLevelInstance() )
        , _canSet(true)
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}

    void setCanSetValue(bool canSet) { _canSet = canSet; }

protected:
    virtual bool canSetValue() const OVERRIDE FINAL { return _canSet; }

private:
    std::atomic<bool> _canSet;
};

// A holder that renders to disk (EffectInstance::isDiskRenderInProgress()): the parameters that one of its parameters
// listens to hold their values until the render ends (KnobHelper::holdForDiskRender()).
class DiskRenderTestHolder
    : public KnobHolder
{
public:
    DiskRenderTestHolder()
        : KnobHolder( appPTR->getTopLevelInstance() )
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}

    virtual bool isDiskRenderInProgress() const OVERRIDE FINAL { return true; }
};

// The GUI of a knob, for its GUI curves only (KnobGui keeps a copy of each internal curve, which the main thread edits
// during a render)
class CurvesOnlyKnobGui
    : public KnobGuiI
{
public:
    explicit CurvesOnlyKnobGui(const KnobIPtr& knob)
    {
        for (int i = 0; i < knob->getDimension(); ++i) {
            _curves.push_back( std::make_shared<Curve>( *knob->getCurve(ViewIdx(0), i) ) );
        }
    }

    virtual CurvePtr getCurve(ViewSpec /*view*/, int dimension) const OVERRIDE FINAL { return _curves[dimension]; }
    virtual void swapOpenGLBuffers() OVERRIDE FINAL {}
    virtual void redraw() OVERRIDE FINAL {}
    virtual void getViewportSize(double &width, double &height) const OVERRIDE FINAL { width = height = 1.; }
    virtual void getPixelScale(double & xScale, double & yScale) const OVERRIDE FINAL { xScale = yScale = 1.; }
#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE FINAL { return 1.; }
#endif
    virtual void getBackgroundColour(double &r, double &g, double &b) const OVERRIDE FINAL { r = g = b = 0.; }
    virtual bool isGuiFrozenForPlayback() const OVERRIDE FINAL { return false; }
    virtual void saveOpenGLContext() OVERRIDE FINAL {}
    virtual void restoreOpenGLContext() OVERRIDE FINAL {}
    virtual bool getAllDimensionsVisible() const OVERRIDE FINAL { return true; }
    virtual RectD getViewportRect() const OVERRIDE FINAL { return RectD(); }
    virtual void getCursorPosition(double& x, double& y) const OVERRIDE FINAL { x = y = 0.; }
    virtual void toWidgetCoordinates(double* /*x*/, double* /*y*/) const OVERRIDE FINAL {}
    virtual void toCanonicalCoordinates(double* /*x*/, double* /*y*/) const OVERRIDE FINAL {}
    virtual int getWidgetFontHeight() const OVERRIDE FINAL { return 10; }
    virtual int getStringWidthForCurrentFont(const std::string& string) const OVERRIDE FINAL { return (int)string.size() * 10; }

protected:
    virtual void setKnobGuiPointer() OVERRIDE FINAL {}

private:
    std::vector<CurvePtr> _curves;
};

// A render to disk in progress, for KnobHelper::isListenedToByDiskRender() (EffectInstance::setDiskRenderInProgress())
class DiskRenderCounted_RAII
{
public:
    DiskRenderCounted_RAII() { KnobHelper::countDiskRender(true); }
    ~DiskRenderCounted_RAII() { end(); }
    void end()
    {
        if (_counted) {
            _counted = false;
            KnobHelper::countDiskRender(false);
        }
    }

private:
    bool _counted = true;
};

// Run f1 and f2 in two threads; abort the process if they don't finish within timeoutSeconds (deadlock).
template <typename F1, typename F2>
void
runConcurrently(const char* what,
                F1 f1,
                F2 f2,
                int timeoutSeconds = 120)
{
    std::atomic<int> done(0);
    std::thread t1([&] { f1(); ++done; });
    std::thread t2([&] { f2(); ++done; });
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
    while (done < 2) {
        if (std::chrono::steady_clock::now() > deadline) {
            std::fprintf(stderr, "%s: the two threads did not finish within %d s (deadlock, #1543)\n", what, timeoutSeconds);
            std::fflush(stderr);
            std::abort();
        }
        std::this_thread::sleep_for( std::chrono::milliseconds(10) );
    }
    t1.join();
    t2.join();
}

const int kIterations = 20000;
} // anonymous namespace

// Thread 1 queues keyframes and dequeues them (Knob::_valueMutex, then Curve::_lock); thread 2 replaces
// the curve (Curve::_lock, then Curve::onCurveChanged() -> Knob::clearExpressionsResults()).
TEST(KnobLockOrder, CurveChangeWhileDequeuingKeyframes)
{
    LockOrderTestHolder holder;
    KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 1);
    knob->setName("value");
    // animate the curve, then queue the following setValueAtTime() calls
    knob->setValueAtTime(0., 0., ViewSpec::all(), 0);
    ASSERT_EQ( 1, knob->getKeyFramesCount(ViewIdx(0), 0) );
    holder.setCanSetValue(false);

    CurvePtr curve = knob->getCurve(ViewIdx(0), 0, true /*byPassMaster*/);
    ASSERT_TRUE( bool(curve) );
    Curve source;
    source.addKeyFrame( KeyFrame(0., 1.) );
    source.addKeyFrame( KeyFrame(10., 2.) );

    runConcurrently("CurveChangeWhileDequeuingKeyframes",
                    [&] {
        for (int i = 0; i < kIterations; ++i) {
            knob->setValueAtTime(1 + i % 8, (double)i, ViewSpec::all(), 0);
            knob->dequeueValuesSet(true /*disableEvaluation*/);
        }
    },
                    [&] {
        for (int i = 0; i < kIterations; ++i) {
            curve->clone(source);
            ignore_result( knob->getValueAtTime(1 + i % 8, 0) );
        }
    });

    holder.setCanSetValue(true);
    knob->dequeueValuesSet(true);
    EXPECT_GE(curve->getKeyFramesCount(), 2);
    knob.reset();
}

// A.clone(B) and B.clone(A) at the same time.
TEST(KnobLockOrder, CloneBothWays)
{
    LockOrderTestHolder holder;
    KnobDoublePtr a = AppManager::createKnob<KnobDouble>(&holder, std::string("a"), 2);
    a->setName("a");
    KnobDoublePtr b = AppManager::createKnob<KnobDouble>(&holder, std::string("b"), 2);
    b->setName("b");
    a->setValue(1., ViewSpec::all(), 0);
    a->setValue(2., ViewSpec::all(), 1);
    b->setValue(3., ViewSpec::all(), 0);
    b->setValue(4., ViewSpec::all(), 1);

    runConcurrently("CloneBothWays",
                    [&] {
        for (int i = 0; i < kIterations; ++i) {
            if (i % 2) {
                a->clone( b.get() );
            } else {
                ignore_result( a->cloneAndCheckIfChanged( b.get(), i % 4 == 0 ? -1 : 1, i % 4 == 0 ? -1 : 1 ) );
            }
        }
    },
                    [&] {
        for (int i = 0; i < kIterations; ++i) {
            if (i % 2) {
                b->clone( a.get() );
            } else {
                ignore_result( b->cloneAndCheckIfChanged( a.get(), i % 4 == 0 ? -1 : 0, i % 4 == 0 ? -1 : 0 ) );
            }
        }
    });

    // each dimension holds one of the initial values of that dimension
    EXPECT_TRUE(a->getValue(0) == 1. || a->getValue(0) == 3.);
    EXPECT_TRUE(b->getValue(1) == 2. || b->getValue(1) == 4.);
    a.reset();
    b.reset();
}

// https://github.com/NatronGitHub/Natron/issues/1955: a value set on the main thread while the holder can't set values
// (a node during a render) is queued until dequeueValuesSet(). getValue() returned it on the main thread, but
// getValueAtTime() returned the value before it, so the undo command of an overlay drag read a stale old value and the
// overlays drew from it.
TEST(KnobQueuedValue, GetValueAtTimeReturnsTheQueuedValueOnTheMainThread)
{
    ASSERT_EQ( QThread::currentThread(), qApp->thread() );
    LockOrderTestHolder holder;
    KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 1);
    knob->setName("value");
    knob->setValue(1.);
    holder.setCanSetValue(false);
    knob->setValue(2.); // queued
    EXPECT_EQ( 2., knob->getValue(0) );
    EXPECT_EQ( 2., knob->getValueAtTime(0., 0) );
    EXPECT_EQ( 2., knob->getValueAtTime(10., 0) );

    holder.setCanSetValue(true);
    knob->dequeueValuesSet(true /*disableEvaluation*/);
    EXPECT_EQ( 2., knob->getValueAtTime(0., 0) );
    knob.reset();
}

// #1955: a render that queued values has ended, and the main thread hasn't handled its Node::dequeueActions() yet. A
// keyframe edit in that window (here the undo of an overlay drag, which removes the key that the drag added during the
// render) changed the internal curve, which didn't have the queued key yet, and the key came back with the dragged value
// when the queued values were set (gui.overlay_drag_undo, under load). The edit sets the queued values first, as a set does.
TEST(KnobQueuedValue, KeyRemovedAfterTheRenderEndedStaysRemoved)
{
    ASSERT_EQ( QThread::currentThread(), qApp->thread() );
    LockOrderTestHolder holder;

    // The overlay drag: the knob has a GUI, whose curve gets the queued key at once (addQueuedKeyFrameToGuiCurve()).
    KnobDoublePtr dragged = AppManager::createKnob<KnobDouble>(&holder, std::string("dragged"), 1);
    dragged->setName("dragged");
    dragged->setValueAtTime(1., 0., ViewSpec::all(), 0);
    dragged->setValueAtTime(30., 0., ViewSpec::all(), 0);
    const std::shared_ptr<KnobGuiI> draggedGui = std::make_shared<CurvesOnlyKnobGui>(dragged);
    dragged->setKnobGuiPointer(draggedGui);
    ASSERT_EQ( 2, dragged->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );

    holder.setCanSetValue(false); // the render
    dragged->setValueAtTime(10., 5., ViewSpec::all(), 0); // queued: a key added by the drag
    ASSERT_EQ( 3, draggedGui->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    holder.setCanSetValue(true); // the render has ended
    // the undo: KnobGui::removeKeyFrame() (KnobI's interface, which KnobHelper implements privately)
    KnobIPtr( dragged )->onKeyFrameRemoved(10., ViewSpec::all(), 0, false);
    dragged->dequeueValuesSet(false /*disableEvaluation*/); // Node::dequeueActions()
    EXPECT_EQ( 2, dragged->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    EXPECT_EQ( 2, draggedGui->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    EXPECT_EQ( 0., dragged->getValueAtTime(10., 0) );
    dragged.reset();

    // The first key of a static parameter, queued, then the removal of the animation: the parameter stays static.
    KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(&holder, std::string("value"), 1);
    knob->setName("value");
    knob->setValue(3.);
    ASSERT_FALSE( knob->isAnimated(0) );
    holder.setCanSetValue(false);
    knob->setValueAtTime(10., 5., ViewSpec::all(), 0);
    holder.setCanSetValue(true);
    knob->removeAnimation(ViewSpec::all(), 0);
    knob->dequeueValuesSet(false);
    EXPECT_FALSE( knob->isAnimated(0) );
    EXPECT_EQ( 0, knob->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );

    // During a render, a parameter without a GUI (e.g. in NatronRenderer) edits its internal curve, and its queued
    // values stay queued until the render ends, as for a set: the edit doesn't set them in the middle of the render.
    knob->setValueAtTime(1., 0., ViewSpec::all(), 0);
    knob->setValueAtTime(30., 0., ViewSpec::all(), 0);
    holder.setCanSetValue(false);
    knob->setValueAtTime(10., 5., ViewSpec::all(), 0); // queued
    KnobIPtr( knob )->onKeyFrameRemoved(30., ViewSpec::all(), 0, false);
    EXPECT_TRUE( knob->hasQueuedValues() );
    EXPECT_EQ( 1, knob->getCurve(ViewIdx(0), 0)->getKeyFramesCount() ); // only the key at 1: 10 is still queued
    holder.setCanSetValue(true);
    knob->dequeueValuesSet(false);
    EXPECT_EQ( 2, knob->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    knob.reset();

    // Set Key (KnobGui::setKeyframe(): onKeyFrameSet()) after the render ended, with a key queued: the new key gets the
    // value of the curve with the queued key, and a key set at the time of the queued one keeps its own value.
    KnobDoublePtr reference = AppManager::createKnob<KnobDouble>(&holder, std::string("reference"), 1);
    reference->setName("reference");
    reference->setValueAtTime(1., 0., ViewSpec::all(), 0);
    reference->setValueAtTime(10., 5., ViewSpec::all(), 0);
    reference->setValueAtTime(30., 0., ViewSpec::all(), 0);
    const double expectedAt20 = reference->getValueAtTime(20., 0);
    ASSERT_NE( 0., expectedAt20 );
    KnobDoublePtr keyed = AppManager::createKnob<KnobDouble>(&holder, std::string("keyed"), 1);
    keyed->setName("keyed");
    keyed->setValueAtTime(1., 0., ViewSpec::all(), 0);
    keyed->setValueAtTime(30., 0., ViewSpec::all(), 0);
    holder.setCanSetValue(false);
    keyed->setValueAtTime(10., 5., ViewSpec::all(), 0); // queued
    holder.setCanSetValue(true);
    KnobIPtr( keyed )->onKeyFrameSet(20., ViewIdx(0), 0); // a view, as KnobGui::setKeyframe()
    keyed->dequeueValuesSet(false);
    EXPECT_EQ( 4, keyed->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    EXPECT_NEAR( expectedAt20, keyed->getValueAtTime(20., 0), 1e-9 ); // 0 from the curve without the queued key
    // setKeyFrame() (a paste in the curve editor) at the time of a queued key
    holder.setCanSetValue(false);
    keyed->setValueAtTime(10., 6., ViewSpec::all(), 0); // queued
    holder.setCanSetValue(true);
    KeyFrame pasted(10., 7.);
    KnobIPtr( keyed )->setKeyFrame(pasted, ViewIdx(0), 0, eValueChangedReasonUserEdited);
    keyed->dequeueValuesSet(false);
    EXPECT_EQ( 7., keyed->getValueAtTime(10., 0) );
    keyed.reset();
    reference.reset();

    // A parameter that a render to disk listens to (a parameter of a Write linked to it) holds its values until that
    // render ends, even though its own node can set values (KnobHelper::holdForDiskRender()): a key removed meanwhile is
    // removed from the GUI curve, which the end of the render copies, as during a render; on the internal curve, the
    // held key came back when the render ended. Set Key and a pasted key go to the GUI curve too. The removal of the
    // animation of a static parameter whose first key is held finds it animated on the GUI curve, which has the key;
    // the internal curve doesn't have it yet. The first render to disk below tests the key removal alone, so that a
    // later edit on the GUI curve doesn't hide its result; the second tests the other three edits: the removal of the
    // animation of the static parameter, Set Key and the pasted key.
    KnobDoublePtr held = AppManager::createKnob<KnobDouble>(&holder, std::string("held"), 1);
    held->setName("held");
    held->setValueAtTime(1., 0., ViewSpec::all(), 0);
    held->setValueAtTime(30., 0., ViewSpec::all(), 0);
    const std::shared_ptr<KnobGuiI> gui = std::make_shared<CurvesOnlyKnobGui>(held);
    held->setKnobGuiPointer(gui);
    KnobDoublePtr heldStatic = AppManager::createKnob<KnobDouble>(&holder, std::string("heldStatic"), 1);
    heldStatic->setName("heldStatic");
    heldStatic->setValue(3.);
    const std::shared_ptr<KnobGuiI> staticGui = std::make_shared<CurvesOnlyKnobGui>(heldStatic);
    heldStatic->setKnobGuiPointer(staticGui);
    DiskRenderTestHolder writeHolder;
    KnobDoublePtr writeParam = AppManager::createKnob<KnobDouble>(&writeHolder, std::string("linked"), 1);
    writeParam->setName("linked");
    held->addListener(false /*isExpression*/, 0, 0, writeParam);
    heldStatic->addListener(false /*isExpression*/, 0, 0, writeParam);
    // the end of a render to disk: EffectInstance::applyValuesQueuedDuringDiskRender()
    const auto endDiskRender = [&](DiskRenderCounted_RAII& diskRender) {
        diskRender.end();
        int dequeued = 0;
        for (const KnobIPtr& k : KnobHelper::takeKnobsHeldForDiskRender() ) {
            if ( (k == held) || (k == heldStatic) ) {
                ++dequeued;
                k->dequeueValuesSet(false /*disableEvaluation*/);
            }
        }

        return dequeued;
    };
    {
        // the undo of a drag that added a key
        DiskRenderCounted_RAII diskRender;
        ASSERT_TRUE( held->isListenedToByDiskRender() );
        held->setValueAtTime(10., 5., ViewSpec::all(), 0); // held: a key added by a drag
        KnobIPtr( held )->onKeyFrameRemoved(10., ViewSpec::all(), 0, false); // its undo
        EXPECT_EQ( 1, endDiskRender(diskRender) );
    }
    // the keys at 1 and 30, not the removed one at 10
    EXPECT_EQ( 2, held->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    EXPECT_EQ( 2, gui->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    {
        KeyFrame k;
        EXPECT_FALSE( held->getCurve(ViewIdx(0), 0)->getKeyFrameWithTime(10., &k) );
    }
    {
        // the removal of the animation of a static parameter whose first key is held; Set Key and a pasted key
        // (Knob<T>::onKeyFrameSet(), setKeyFrame()): on the GUI curve until the render ends, which keeps the settings
        // it started with
        DiskRenderCounted_RAII diskRender;
        heldStatic->setValueAtTime(10., 5., ViewSpec::all(), 0); // held: its first key
        ASSERT_TRUE( staticGui->getCurve(ViewIdx(0), 0)->isAnimated() );
        heldStatic->removeAnimation(ViewSpec::all(), 0);
        KnobIPtr( held )->onKeyFrameSet(20., ViewIdx(0), 0);
        KnobIPtr( held )->setKeyFrame(KeyFrame(25., 9.), ViewIdx(0), 0, eValueChangedReasonUserEdited);
        EXPECT_EQ( 2, held->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
        EXPECT_EQ( 4, gui->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
        EXPECT_EQ( 2, endDiskRender(diskRender) );
    }
    // the keys at 1, 20, 25 and 30
    EXPECT_EQ( 4, held->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    EXPECT_EQ( 4, gui->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    {
        KeyFrame k;
        ASSERT_TRUE( held->getCurve(ViewIdx(0), 0)->getKeyFrameWithTime(25., &k) );
        EXPECT_EQ( 9., k.getValue() );
    }
    EXPECT_FALSE( heldStatic->isAnimated(0) );
    EXPECT_EQ( 0, heldStatic->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    EXPECT_EQ( 0, staticGui->getCurve(ViewIdx(0), 0)->getKeyFramesCount() );
    held->removeListener(writeParam.get(), 0);
    heldStatic->removeListener(writeParam.get(), 0);
    writeParam.reset();
    heldStatic.reset();
    held.reset();
}
