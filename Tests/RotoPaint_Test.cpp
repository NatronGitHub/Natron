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

// Regression tests for https://github.com/NatronGitHub/Natron/issues/510
// ("Rotopaint doesn't apply stroke to pencil at the first frame it is created"), and for the other RotoPaint
// overlay issues cited by each test.
//
// The RotoPaint overlay interact is driven headless, with a mock viewport. Every user edit that changes what the
// node renders must evaluate the node (RotoContext::evaluateChange()), which increments the node hash: that is
// what invalidates the image cached for the current frame and makes the viewer render it again.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <list>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QPointF>
#include <QtCore/QString>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OverlaySupport.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/PyRoto.h"
#include "Engine/RenderScale.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoPaintInteract.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoUndoCommand.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// The overlay actions are protected in EffectInstance (and private in RotoPaint), and the public
// EffectInstance::onOverlayPen*_public() wrappers only forward them when the node has a GUI (hasHostOverlay()).
// A pointer to a protected member can be formed from a derived class: calling through it still dispatches
// to RotoPaint's override, without needing a GUI.
class OverlayActions
    : public EffectInstance
{
public:
    typedef bool (EffectInstance::*PenDownFn)(double, const RenderScale &, ViewIdx, const QPointF &, const QPointF &, double, double, PenType, KeyboardModifiers);
    typedef bool (EffectInstance::*PenMotionFn)(double, const RenderScale &, ViewIdx, const QPointF &, const QPointF &, double, double, KeyboardModifiers);
    typedef bool (EffectInstance::*PenUpFn)(double, const RenderScale &, ViewIdx, const QPointF &, const QPointF &, double, double, KeyboardModifiers);

    static PenDownFn penDown() { return &OverlayActions::onOverlayPenDown; }

    static PenMotionFn penMotion() { return &OverlayActions::onOverlayPenMotion; }

    static PenUpFn penUp() { return &OverlayActions::onOverlayPenUp; }

    typedef bool (EffectInstance::*KeyFn)(double, const RenderScale &, ViewIdx, Key, KeyboardModifiers, const QString &);

    static KeyFn keyDown() { return &OverlayActions::onOverlayKeyDown; }

    static KeyFn keyUp() { return &OverlayActions::onOverlayKeyUp; }
};

const double kTime = 1.;
} // anonymous namespace

class RotoPaintOverlayTest
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        _app = appPTR->getTopLevelInstance();

        // Every shape is backed by OpenFX nodes (see RotoDrawableItem::createNodes()).
        // Without them, the test is skipped: its body does not run.
        if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO }, "openfx-misc") ) {
            return;
        }

        CreateNodeArgs args( PLUGINID_NATRON_ROTOPAINT, _app->getProject() );
        _node = _app->createNode(args);
        ASSERT_TRUE( bool(_node) );
        _effect = _node->getEffectInstance();
        ASSERT_TRUE( bool(_effect) );
        _context = _node->getRotoContext();
        ASSERT_TRUE( bool(_context) );
        _effect->setCurrentViewportForOverlays_public(&_viewport);
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        if (_effect) {
            _effect->setCurrentViewportForOverlays_public(NULL);
        }
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        _context.reset();
        _effect.reset();
        _node.reset();
    }

    // Activates a toolbar knob like NodeViewerContext does: when it is already on (e.g. the default tool)
    // setting its value is not a change, so at least a knobChanged() call must be issued.
    template <typename KNOB>
    void activate(const std::shared_ptr<KNOB>& knob)
    {
        if (knob->getValue() != true) {
            knob->setValue(true);
        } else {
            _effect->onKnobValueChanged_public(knob.get(), eValueChangedReasonUserEdited, _effect->getCurrentTime(), ViewSpec(0), true);
        }
    }

    // Selects a tool like the toolbar does: its group (role) first, then the tool itself.
    void selectTool(const char* groupName,
                    const char* toolName)
    {
        KnobGroupPtr group = std::dynamic_pointer_cast<KnobGroup>( _node->getKnobByName(groupName) );
        KnobButtonPtr tool = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(toolName) );

        ASSERT_TRUE( bool(group) );
        ASSERT_TRUE( bool(tool) );
        activate(group);
        activate(tool);
    }

    void penDown(double x,
                 double y,
                 PenType pen = ePenTypeLMB)
    {
        EXPECT_TRUE( ( (*_effect).*OverlayActions::penDown() )(kTime, RenderScale(), ViewIdx(0), QPointF(x, y), QPointF(x, y), 1., 0., pen, KeyboardModifiers()) );
    }

    // A drag with the left button from (x0, y0) to (x1, y1)
    void drag(double x0,
              double y0,
              double x1,
              double y1)
    {
        penDown(x0, y0);
        penMotion(x1, y1);
        penUp(x1, y1);
    }

    void penMotion(double x,
                   double y)
    {
        EXPECT_TRUE( ( (*_effect).*OverlayActions::penMotion() )(kTime, RenderScale(), ViewIdx(0), QPointF(x, y), QPointF(x, y), 1., 0., KeyboardModifiers()) );
    }

    void penUp(double x,
               double y)
    {
        // The return value only tells whether the interact needs a redraw
        const bool redraw = ( (*_effect).*OverlayActions::penUp() )(kTime, RenderScale(), ViewIdx(0), QPointF(x, y), QPointF(x, y), 1., 0., KeyboardModifiers());

        Q_UNUSED(redraw);
    }

    void keyDown(Key key)
    {
        // The return value only tells whether the interact used the key
        const bool used = ( (*_effect).*OverlayActions::keyDown() )(kTime, RenderScale(), ViewIdx(0), key, KeyboardModifiers(), QString());

        Q_UNUSED(used);
    }

    void keyUp(Key key)
    {
        const bool used = ( (*_effect).*OverlayActions::keyUp() )(kTime, RenderScale(), ViewIdx(0), key, KeyboardModifiers(), QString());

        Q_UNUSED(used);
    }

    // Paints a stroke from (x1, y1) to (x2, y2) with the selected paint tool.
    void paintStroke(double x1,
                     double y1,
                     double x2,
                     double y2)
    {
        penDown(x1, y1);
        penMotion( (x1 + x2) / 2., (y1 + y2) / 2. );
        penMotion(x2, y2);
        penUp(x2, y2);
    }

    // The strokes in render order: the first one painted first.
    std::list<RotoStrokeItemPtr> getStrokes() const
    {
        std::list<RotoStrokeItemPtr> strokes;
        std::list<RotoDrawableItemPtr> items = _context->getCurvesByRenderOrder(false);

        for (std::list<RotoDrawableItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
            RotoStrokeItemPtr stroke = std::dynamic_pointer_cast<RotoStrokeItem>(*it);
            if (stroke) {
                strokes.push_back(stroke);
            }
        }

        return strokes;
    }

    // Two strokes with the Clone or Reveal tool from the foreground must be two items, the second one
    // cloning the first one.
    void checkForegroundStartsNewStroke(const char* toolName);

    BezierPtr getDrawnBezier() const
    {
        // onlyActivated = false: a closed bezier that is not finished yet is not listed otherwise
        std::list<RotoDrawableItemPtr> items = _context->getCurvesByRenderOrder(false);

        return items.empty() ? BezierPtr() : std::dynamic_pointer_cast<Bezier>( items.front() );
    }

    // A finished square from (x0, y0) to (x1, y1), by default (100, 100) to (300, 300), its points counterclockwise
    // from the bottom left one, not selected
    BezierPtr makeSquare(double x0 = 100.,
                         double y0 = 100.,
                         double x1 = 300.,
                         double y1 = 300.)
    {
        BezierPtr square = _context->makeBezier(x0, y0, kRotoBezierBaseName, kTime, false);

        if (!square) {
            return square;
        }
        square->addControlPoint(x1, y0, kTime);
        square->addControlPoint(x1, y1, kTime);
        square->addControlPoint(x0, y1, kTime);
        square->setCurveFinished(true);
        _context->clearSelection(RotoItem::eSelectionReasonOther);

        return square;
    }

    // Where the viewer shows a control point: with the transform of its shape
    static QPointF shownPoint(const BezierPtr& bezier,
                              int index)
    {
        Transform::Point3D p;
        p.z = 1.;
        bezier->getControlPointAtIndex(index)->getPositionAtTime(true, kTime, ViewIdx(0), &p.x, &p.y);
        Transform::Matrix3x3 transform;
        bezier->getTransformAtTime(kTime, &transform);
        p = Transform::matApply(transform, p);
        QPointF shown;
        EXPECT_TRUE( Transform::toEuclidean(p, &shown.rx(), &shown.ry()) );

        return shown;
    }

    // Checks where the viewer shows a control point
    static void expectShownAt(const BezierPtr& bezier,
                              int index,
                              double x,
                              double y)
    {
        const QPointF shown = shownPoint(bezier, index);

        EXPECT_NEAR(x, shown.x(), 1e-9) << "x of point " << index;
        EXPECT_NEAR(y, shown.y(), 1e-9) << "y of point " << index;
    }

    // Checks that the box of the selected points 0 and 2 of square is where the viewer shows them, and that its
    // crosshair and its handles move and scale them there
    void checkSelectedPointsBox(const BezierPtr& square);

    // Selects the control points shown at these positions, by clicking them (with Shift after the first one)
    void selectPoints(const std::vector<QPointF>& points)
    {
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (i == 1) {
                keyDown(Key_Shift_L);
            }
            penDown( points[i].x(), points[i].y() );
            penUp( points[i].x(), points[i].y() );
        }
        if (points.size() > 1) {
            keyUp(Key_Shift_L);
        }
    }

    AppInstancePtr _app;
    NodePtr _node;
    EffectInstancePtr _effect;
    RotoContextPtr _context;
    NatronTest::MockViewport _viewport;
};

// Drawing a Pencil stroke (an open bezier) must re-render the node when the pen is released. Otherwise the viewer
// keeps showing the image of the current frame cached before the stroke existed (the other frames are not cached
// yet, so they show it): issue 510.
TEST_F(RotoPaintOverlayTest, PencilStrokeEvaluatesNodeOnPenUp)
{
    selectTool(kRotoUIParamBezierEditionToolButton, kRotoUIParamPencilToolButtonAction);

    penDown(100., 100.);
    penMotion(140., 120.);
    const U64 ageBeforePenUp = _context->getAge();
    const U64 hashBeforePenUp = _node->getHashValue();
    penUp(140., 120.);

    BezierPtr bezier = getDrawnBezier();
    ASSERT_TRUE( bool(bezier) );
    EXPECT_TRUE( bezier->isOpenBezier() );
    EXPECT_GT(_context->getAge(), ageBeforePenUp);
    EXPECT_NE(_node->getHashValue(), hashBeforePenUp);

    // Extending the stroke with a second point must re-render it too.
    penDown(200., 150.);
    const U64 ageBeforeSecondPenUp = _context->getAge();
    const U64 hashBeforeSecondPenUp = _node->getHashValue();
    penUp(200., 150.);
    EXPECT_EQ(2, bezier->getControlPointsCount());
    EXPECT_GT(_context->getAge(), ageBeforeSecondPenUp);
    EXPECT_NE(_node->getHashValue(), hashBeforeSecondPenUp);
}

// With Multi-Stroke on (the default), a clone stroke from the foreground must start a new stroke, which clones
// what the strokes below it painted. It used to be appended to the previous clone stroke, so it could not clone
// what that one painted, and "foreground" did the same as "background": issue 629.
TEST_F(RotoPaintOverlayTest, CloneFromForegroundStartsNewStroke)
{
    checkForegroundStartsNewStroke(kRotoUIParamCloneToolButtonAction);
}

// The Reveal tool too: issue 629.
TEST_F(RotoPaintOverlayTest, RevealFromForegroundStartsNewStroke)
{
    checkForegroundStartsNewStroke(kRotoUIParamRevealToolButtonAction);
}

void
RotoPaintOverlayTest::checkForegroundStartsNewStroke(const char* toolName)
{
    selectTool(kRotoUIParamCloneBrushToolButton, toolName);
    KnobBoolPtr multiStroke = std::dynamic_pointer_cast<KnobBool>( _node->getKnobByName(kRotoUIParamMultiStrokeEnabled) );
    KnobChoicePtr sourceType = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(kRotoUIParamSourceType) );
    ASSERT_TRUE(multiStroke && sourceType);
    ASSERT_TRUE( multiStroke->getValue() );
    sourceType->setValue(0); // foreground

    paintStroke(100., 100., 150., 100.);
    paintStroke(300., 100., 350., 100.);

    std::list<RotoStrokeItemPtr> strokes = getStrokes();
    ASSERT_EQ( 2u, strokes.size() ) << "each foreground clone stroke must be a new stroke";
    RotoStrokeItemPtr first = strokes.front();
    RotoStrokeItemPtr second = strokes.back();
    EXPECT_EQ( 0, second->getBrushSourceTypeKnob()->getValue() );
    // the clone source of the second stroke is the output of the first one: its Transform node takes it directly,
    // without a time offset (#2489)
    NodePtr source = second->getEffectNode();
    ASSERT_TRUE( bool(source) );
    EXPECT_EQ( first->getMergeNode(), source->getInput(0) );
}

// #2485: the Clone tool clones the foreground (the image painted by the items below the stroke), as the reference
// host's Clone tool: its strokes have the foreground as their Source.
TEST_F(RotoPaintOverlayTest, CloneToolClonesTheForeground)
{
    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneToolButtonAction);
    KnobChoicePtr sourceType = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(kRotoUIParamSourceType) );
    ASSERT_TRUE( bool(sourceType) );
    EXPECT_EQ( 0, sourceType->getValue() );

    paintStroke(100., 100., 150., 100.);
    std::list<RotoStrokeItemPtr> strokes = getStrokes();
    ASSERT_EQ( 1u, strokes.size() );
    EXPECT_EQ( 0, strokes.front()->getBrushSourceTypeKnob()->getValue() );
}

// #1909: the Sharpen tool of the Effect group shows the Effect Strength, as the Blur tool does (the other paint tools
// hide it), and paints a Sharpen stroke with that effect.
TEST_F(RotoPaintOverlayTest, SharpenToolPaintsASharpenStroke)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_SHARPENCIMG }, "openfx-misc") ) {
        return;
    }
    KnobDoublePtr effect = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(kRotoUIParamEffect) );
    ASSERT_TRUE( bool(effect) );
    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamDrawBrushToolButtonAction);
    EXPECT_TRUE( effect->getInViewerContextSecret() ) << "the Draw tool";
    selectTool(kRotoUIParamEffectBrushToolButton, kRotoUIParamSharpenToolButtonAction);
    EXPECT_FALSE( effect->getInViewerContextSecret() ) << "the Sharpen tool";
    effect->setValue(7.);

    paintStroke(100., 100., 150., 100.);
    std::list<RotoStrokeItemPtr> strokes = getStrokes();
    ASSERT_EQ( 1u, strokes.size() );
    EXPECT_EQ( eRotoStrokeTypeSharpen, strokes.front()->getBrushType() );
    EXPECT_DOUBLE_EQ( 7., strokes.front()->getBrushEffectKnob()->getValue() );
}

// A clone stroke from a background input still goes to the same multi-stroke item: issue 629 must not change that.
TEST_F(RotoPaintOverlayTest, CloneFromBackgroundIsAppendedToMultiStroke)
{
    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneToolButtonAction);
    KnobChoicePtr sourceType = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(kRotoUIParamSourceType) );
    ASSERT_TRUE( bool(sourceType) );
    sourceType->setValue(1); // background

    paintStroke(100., 100., 150., 100.);
    paintStroke(300., 100., 350., 100.);

    EXPECT_EQ( 1u, getStrokes().size() );
    EXPECT_EQ( 1, getStrokes().back()->getBrushSourceTypeKnob()->getValue() );

    // changing the source starts a new stroke, with the new source
    sourceType->setValue(0);
    paintStroke(500., 100., 550., 100.);
    std::list<RotoStrokeItemPtr> strokes = getStrokes();
    ASSERT_EQ( 2u, strokes.size() );
    EXPECT_EQ( 0, strokes.back()->getBrushSourceTypeKnob()->getValue() );
}

// Unchecking Multi-Stroke after a multi-stroke must start a new item: the next stroke used to be painted into the
// item already in the hierarchy (added to it again), and undoing it removed the whole multi-stroke.
TEST_F(RotoPaintOverlayTest, UncheckingMultiStrokeStartsNewStroke)
{
    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamDrawBrushToolButtonAction);
    KnobBoolPtr multiStroke = std::dynamic_pointer_cast<KnobBool>( _node->getKnobByName(kRotoUIParamMultiStrokeEnabled) );
    ASSERT_TRUE( multiStroke && multiStroke->getValue() );

    paintStroke(100., 100., 150., 100.);
    paintStroke(300., 100., 350., 100.);
    ASSERT_EQ( 1u, getStrokes().size() );

    multiStroke->setValue(false);
    paintStroke(500., 100., 550., 100.);
    EXPECT_EQ( 2u, getStrokes().size() );
}

// The pen-up finishes the stroke it ends, whose nodes then render as for a finished stroke (and its neat render
// renders it so). With Multi-Stroke off, the pen-up prepares the next stroke first, and finished that one instead:
// the painted stroke stayed a stroke being painted.
TEST_F(RotoPaintOverlayTest, PenUpFinishesThePaintedStroke)
{
    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamDrawBrushToolButtonAction);
    KnobBoolPtr multiStroke = std::dynamic_pointer_cast<KnobBool>( _node->getKnobByName(kRotoUIParamMultiStrokeEnabled) );
    ASSERT_TRUE( bool(multiStroke) );
    for (int multi = 1; multi >= 0; --multi) {
        multiStroke->setValue( bool(multi) );
        paintStroke(100., 100. + 100. * multi, 150., 100. + 100. * multi);
        ASSERT_FALSE( getStrokes().empty() );
        RotoStrokeItemPtr stroke = getStrokes().back();
        ASSERT_TRUE( bool( stroke->getMergeNode() ) ) << "Multi-Stroke " << multi;
        EXPECT_FALSE( stroke->getMergeNode()->isDuringPaintStrokeCreation() ) << "Multi-Stroke " << multi;
    }
}

// A closed bezier is not rendered before it is finished (see RotoContextPrivate::renderBezier()): adding a point
// to it must not re-render the node. FinishingBezierByChangingToolEvaluatesNode checks that finishing it does.
TEST_F(RotoPaintOverlayTest, UnfinishedBezierPointDoesNotEvaluateNodeOnPenUp)
{
    selectTool(kRotoUIParamBezierEditionToolButton, kRotoUIParamDrawBezierToolButtonAction);

    penDown(100., 100.);
    penUp(100., 100.);
    penDown(300., 100.);
    const U64 ageBeforePenUp = _context->getAge();
    const U64 hashBeforePenUp = _node->getHashValue();
    penUp(300., 100.);

    BezierPtr bezier = getDrawnBezier();
    ASSERT_TRUE( bool(bezier) );
    EXPECT_FALSE( bezier->isOpenBezier() );
    EXPECT_FALSE( bezier->isCurveFinished() );
    EXPECT_EQ(2, bezier->getControlPointsCount());
    EXPECT_EQ(_context->getAge(), ageBeforePenUp);
    EXPECT_EQ(_node->getHashValue(), hashBeforePenUp);
}

// Choosing another tool of the same group finishes the closed bezier being drawn, which makes it renderable
// (closed beziers are not rendered before they are finished): that must evaluate the node as well.
TEST_F(RotoPaintOverlayTest, FinishingBezierByChangingToolEvaluatesNode)
{
    selectTool(kRotoUIParamBezierEditionToolButton, kRotoUIParamDrawBezierToolButtonAction);

    penDown(100., 100.);
    penUp(100., 100.);
    penDown(300., 100.);
    penUp(300., 100.);
    penDown(200., 250.);
    penUp(200., 250.);

    BezierPtr bezier = getDrawnBezier();
    ASSERT_TRUE( bool(bezier) );
    EXPECT_EQ(3, bezier->getControlPointsCount());
    EXPECT_FALSE( bezier->isCurveFinished() );

    const U64 ageBeforeToolChange = _context->getAge();
    const U64 hashBeforeToolChange = _node->getHashValue();
    selectTool(kRotoUIParamBezierEditionToolButton, kRotoUIParamPencilToolButtonAction);

    EXPECT_TRUE( bezier->isCurveFinished() );
    EXPECT_GT(_context->getAge(), ageBeforeToolChange);
    EXPECT_NE(_node->getHashValue(), hashBeforeToolChange);
}

// Python Layer.removeItem() must remove the item as the Roto panel does: deselect it and emit itemRemoved,
// which the Roto panel uses to remove the item from its tree. It used to call RotoLayer::removeItem() only,
// which left an empty item in the panel: issue 405.
TEST_F(RotoPaintOverlayTest, PythonLayerRemoveItemDeselectsAndNotifies)
{
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Roto PyRotoContext;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Layer PyLayer;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::BezierCurve PyBezierCurve;
    PyRotoContext roto(_context);
    std::unique_ptr<PyBezierCurve> ellipse( roto.createEllipse(500., 500., 100., true, kTime) );
    ASSERT_TRUE( bool(ellipse) );
    BezierPtr bezier = std::dynamic_pointer_cast<Bezier>( ellipse->getInternalItem() );
    ASSERT_TRUE( bool(bezier) );
    RotoLayerPtr layer = bezier->getParentLayer();
    ASSERT_TRUE( bool(layer) );

    // Created before the selection is set: creating a layer selects it.
    std::unique_ptr<PyLayer> otherLayer( roto.createLayer() );
    ASSERT_TRUE( bool(otherLayer) );

    _context->clearSelection(RotoItem::eSelectionReasonOther);
    _context->select(bezier, RotoItem::eSelectionReasonOther);
    ASSERT_EQ( 1u, _context->getSelectedItems().size() );

    int removedCount = 0;
    QMetaObject::Connection connection =
        QObject::connect( _context.get(), &RotoContext::itemRemoved, [&removedCount, &bezier](const RotoItemPtr& item, int) {
        if (item == bezier) {
            ++removedCount;
        }
    } );

    // Removing an item from a layer it doesn't belong to does nothing.
    otherLayer->removeItem( ellipse.get() );
    EXPECT_EQ( layer, bezier->getParentLayer() );
    EXPECT_EQ(0, removedCount);
    EXPECT_EQ( 1u, _context->getSelectedItems().size() );

    PyLayer pyLayer(layer);
    pyLayer.removeItem( ellipse.get() );
    QObject::disconnect(connection);

    EXPECT_FALSE( bool( bezier->getParentLayer() ) );
    EXPECT_TRUE( _context->getSelectedItems().empty() ) << "the removed item must be deselected";
    EXPECT_EQ(1, removedCount) << "itemRemoved must be emitted, for the Roto panel";
    const std::list<RotoItemPtr>& items = layer->getItems();
    EXPECT_TRUE( std::find(items.begin(), items.end(), RotoItemPtr(bezier)) == items.end() );
}

// Python Roto.getSelectedItems() returns the selected items, with the wrapper of their type: issue 406.
TEST_F(RotoPaintOverlayTest, PythonRotoGetSelectedItems)
{
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Roto PyRotoContext;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::ItemBase PyItemBase;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::BezierCurve PyBezierCurve;
    PyRotoContext roto(_context);
    std::unique_ptr<PyBezierCurve> ellipse( roto.createEllipse(500., 500., 100., true, kTime) );
    std::unique_ptr<PyBezierCurve> rectangle( roto.createRectangle(100., 100., 50., kTime) );
    ASSERT_TRUE( ellipse && rectangle );

    _context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_TRUE( roto.getSelectedItems().empty() );

    _context->select(rectangle->getInternalItem(), RotoItem::eSelectionReasonOther);
    std::list<PyItemBase*> selected = roto.getSelectedItems();
    ASSERT_EQ( 1u, selected.size() );
    EXPECT_EQ( rectangle->getInternalItem(), selected.front()->getInternalItem() );
    EXPECT_TRUE( dynamic_cast<PyBezierCurve*>( selected.front() ) != NULL ) << "a Bezier is returned as a BezierCurve";
    for (std::list<PyItemBase*>::iterator it = selected.begin(); it != selected.end(); ++it) {
        delete *it;
    }

    _context->clearSelection(RotoItem::eSelectionReasonOther);
    EXPECT_TRUE( roto.getSelectedItems().empty() );
}

// Python Roto.selectItem(), deselectItem() and clearSelection() select as the Roto panel does: the selected item's
// parameters follow the node's; None does nothing, and an item of another node, or a removed one, raises ValueError
// (#2455, which Python projects need to keep the selection). Another thread than the main one gets RuntimeError; a
// layer selects its shapes, also those of its layers, as a project that saved the layer selected does.
TEST_F(RotoPaintOverlayTest, PythonRotoSelectItem)
{
    const std::string node = _app->getAppIDString() + "." + _node->getFullyQualifiedName();
    const std::string script =
        "roto = " + node + ".getRotoContext()\n"
        "a = roto.createRectangle(100., 100., 50., 1.)\n"
        "b = roto.createEllipse(500., 500., 100., True, 1.)\n"
        "c = roto.createEllipse(300., 300., 100., True, 1.)\n"
        "roto.clearSelection()\n"
        "roto.selectItem(b)\n"
        "roto.selectItem(a)\n"
        "roto.selectItem(b)\n" // already selected: nothing changes
        "roto.selectItem(None)\n"
        "names = [i.getScriptName() for i in roto.getSelectedItems()]\n"
        "assert names == [b.getScriptName(), a.getScriptName()], names\n"
        "roto.deselectItem(b)\n"
        "roto.deselectItem(c)\n" // not selected: nothing changes
        "roto.deselectItem(None)\n"
        "names = [i.getScriptName() for i in roto.getSelectedItems()]\n"
        "assert names == [a.getScriptName()], names\n"
        "roto.getBaseLayer().removeItem(c)\n"
        "for f in (roto.selectItem, roto.deselectItem):\n"
        "    try:\n"
        "        f(c)\n"
        "        assert False, 'a removed item'\n"
        "    except ValueError:\n"
        "        pass\n"
        "assert [i.getScriptName() for i in roto.getSelectedItems()] == [a.getScriptName()]\n"
        // from another thread: RuntimeError, nothing changes
        "import threading\n"
        "errors = []\n"
        "def other_thread():\n"
        "    for f, args in ((roto.selectItem, (b,)), (roto.deselectItem, (a,)), (roto.clearSelection, ())):\n"
        "        try:\n"
        "            f(*args)\n"
        "        except RuntimeError:\n"
        "            errors.append(f.__name__)\n"
        "t = threading.Thread(target=other_thread)\n"
        "t.start()\n"
        "t.join()\n"
        "assert errors == ['selectItem', 'deselectItem', 'clearSelection'], errors\n"
        "assert [i.getScriptName() for i in roto.getSelectedItems()] == [a.getScriptName()]\n"
        // a layer: alone, without its shapes nor those of its layers, as a project saves it; then one of its shapes
        "layer = roto.createLayer()\n"
        "inner = roto.createLayer()\n"
        "layer.addItem(inner)\n"
        "d = roto.createRectangle(700., 100., 50., 1.)\n"
        "e = roto.createRectangle(700., 300., 50., 1.)\n"
        "layer.addItem(d)\n"
        "inner.addItem(e)\n"
        "roto.clearSelection()\n"
        "roto.selectItem(layer)\n"
        "names = [i.getScriptName() for i in roto.getSelectedItems()]\n"
        "assert names == [layer.getScriptName()], names\n"
        "roto.selectItem(e)\n"
        "names = [i.getScriptName() for i in roto.getSelectedItems()]\n"
        "assert names == [layer.getScriptName(), e.getScriptName()], names\n"
        "roto.clearSelection()\n"
        "roto.selectItem(a)\n"
        "layer.removeItem(d)\n"
        "inner.removeItem(e)\n"
        "roto.getBaseLayer().removeItem(layer)\n"
        "del roto, a, b, c, d, e, layer, inner, names, f, t, errors, other_thread, threading\n";
    std::string error, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    const std::list<RotoItemPtr> selected = _context->getSelectedItems();
    ASSERT_EQ( 1u, selected.size() );
    BezierPtr a = std::dynamic_pointer_cast<Bezier>( selected.front() );
    ASSERT_TRUE( bool(a) );
    EXPECT_TRUE( a->getOpacityKnob()->isSlave(0) ) << "the selected shape follows the node's parameters";

    const std::string clear = node + ".getRotoContext().clearSelection()\n";
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(clear, &error, &output) ) << error << output;
    EXPECT_TRUE( _context->getSelectedItems().empty() );
    EXPECT_FALSE( a->getOpacityKnob()->isSlave(0) );
}

// A layer removed with Layer.removeItem() and added back with Layer.addItem() must be registered in the context
// again and shown in the Roto panel (itemInserted), with its children: removeItem() takes it out of the context.
TEST_F(RotoPaintOverlayTest, PythonLayerAddItemAfterRemoveItem)
{
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Roto PyRotoContext;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Layer PyLayer;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::BezierCurve PyBezierCurve;
    PyRotoContext roto(_context);
    std::unique_ptr<PyLayer> baseLayer( roto.getBaseLayer() );
    std::unique_ptr<PyLayer> layer( roto.createLayer() );
    std::unique_ptr<PyBezierCurve> ellipse( roto.createEllipse(500., 500., 100., true, kTime) );
    ASSERT_TRUE( baseLayer && layer && ellipse );
    RotoLayerPtr internalLayer = std::dynamic_pointer_cast<RotoLayer>( layer->getInternalItem() );
    ASSERT_TRUE( bool(internalLayer) );
    layer->addItem( ellipse.get() ); // a move: the ellipse is in a layer
    ASSERT_EQ( internalLayer, ellipse->getInternalItem()->getParentLayer() );

    baseLayer->removeItem( layer.get() );
    const std::list<RotoLayerPtr>& layersAfterRemove = _context->getLayers();
    EXPECT_TRUE( std::find(layersAfterRemove.begin(), layersAfterRemove.end(), internalLayer) == layersAfterRemove.end() );

    int insertedCount = 0;
    QMetaObject::Connection connection =
        QObject::connect( _context.get(), &RotoContext::itemInserted, [&insertedCount](int, int) {
        ++insertedCount;
    } );
    baseLayer->addItem( layer.get() );
    QObject::disconnect(connection);

    EXPECT_EQ(1, insertedCount) << "itemInserted must be emitted, for the Roto panel";
    EXPECT_EQ( baseLayer->getInternalItem(), internalLayer->getParentLayer() );
    EXPECT_EQ( layer->getInternalItem(), _context->getLastInsertedItem() );
    const std::list<RotoLayerPtr>& layers = _context->getLayers();
    EXPECT_TRUE( std::find(layers.begin(), layers.end(), internalLayer) != layers.end() ) << "the layer must be in the context again";
    EXPECT_EQ( internalLayer, ellipse->getInternalItem()->getParentLayer() ) << "the children stay in the layer";

    // Python None is ignored
    baseLayer->addItem(NULL);
    baseLayer->insertItem(0, NULL);
}

// With a paint tool, Ctrl+Shift+drag changes the brush opacity, and Shift+drag the brush size. Ctrl+Shift+drag
// used to change the size, and a small move to the left made the brush more opaque: issue 1813.
TEST_F(RotoPaintOverlayTest, CtrlShiftDragChangesBrushOpacity)
{
    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamDrawBrushToolButtonAction);
    KnobDoublePtr opacity = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(kRotoUIParamOpacity) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(kRotoUIParamSize) );
    ASSERT_TRUE(opacity && size);
    opacity->setValue(0.5);
    const double sizeBefore = size->getValue();

    keyDown(Key_Control_L);
    keyDown(Key_Shift_L);
    penDown(100., 100.);
    penMotion(110., 110.); // to the right: more opaque
    EXPECT_NEAR(0.55, opacity->getValue(), 1e-9);
    penMotion(109.5, 109.5); // a little to the left: less opaque
    penUp(109.5, 109.5);
    keyUp(Key_Shift_L);
    keyUp(Key_Control_L);

    EXPECT_DOUBLE_EQ( sizeBefore, size->getValue() );
    EXPECT_NEAR(0.5, opacity->getValue(), 1e-9);
    EXPECT_TRUE( _context->getCurvesByRenderOrder(false).empty() ) << "the drag must not paint";
}

// Selecting the Clone or Reveal tool again keeps the source the user chose for it: it used to be reset to
// the tool's default (foreground for Clone, as the reference host's Clone tool since #2485), also when a tablet eraser
// switched back to the tool: issue 1814.
TEST_F(RotoPaintOverlayTest, CloneToolKeepsChosenSource)
{
    KnobChoicePtr sourceType = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(kRotoUIParamSourceType) );
    ASSERT_TRUE( bool(sourceType) );

    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneToolButtonAction);
    EXPECT_EQ( 0, sourceType->getValue() ); // foreground, the default of the Clone tool
    sourceType->setValue(1); // background

    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamRevealToolButtonAction);
    EXPECT_EQ( 2, sourceType->getValue() ); // background 2, the default of the Reveal tool
    sourceType->setValue(3); // background 3

    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamDrawBrushToolButtonAction);
    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneToolButtonAction);
    EXPECT_EQ( 1, sourceType->getValue() ) << "the Clone tool lost its source";

    // as a tablet eraser does: the eraser, then back to the last paint tool
    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamEraserToolButtonAction);
    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneToolButtonAction);
    EXPECT_EQ( 1, sourceType->getValue() ) << "the Clone tool lost its source after the eraser";

    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamRevealToolButtonAction);
    EXPECT_EQ( 3, sourceType->getValue() ) << "the Reveal tool lost its source";
}

// A Clone or Reveal stroke made from Python (Roto.createStroke(), RotoContext::makeStroke()) has the Source of its tool:
// the foreground for Clone (#2485), background 2 for Reveal.
TEST_F(RotoPaintOverlayTest, StrokesMadeFromPythonHaveTheSourceOfTheirTool)
{
    RotoStrokeItemPtr clone = _context->makeStroke(eRotoStrokeTypeClone, "Clone", false);
    RotoStrokeItemPtr reveal = _context->makeStroke(eRotoStrokeTypeReveal, "Reveal", false);
    ASSERT_TRUE(clone && reveal);
    EXPECT_EQ( 0, clone->getBrushSourceTypeKnob()->getValue() ) << "Clone: the foreground";
    EXPECT_EQ( 2, reveal->getBrushSourceTypeKnob()->getValue() ) << "Reveal: background 2";
}

// A stroke made from the points of a painted one (RotoStrokeItem::addStroke(), which Python projects use, see
// StrokeItem.addStroke()) must be the same stroke: the same points and the same interpolation between them, also
// for points that came too close in time, which appendPoint() spaces out (issue 1928).
TEST_F(RotoPaintOverlayTest, StrokeFromPointsMatchesPaintedStroke)
{
    selectTool(kRotoUIParamPaintBrushToolButton, kRotoUIParamDrawBrushToolButtonAction);
    // (x, y, pressure, timestamp in seconds), as a tablet gives them: the second point is 4 ms after the first one
    const double points[][4] = { { 100., 100., 0.3, 1000. }, { 120., 110., 0.5, 1000.004 }, { 150.3, 130., 0.8, 1000.03 },
                                 { 190., 135.7, 0.6, 1000.07 } };
    const int count = sizeof(points) / sizeof(points[0]);
    for (int i = 0; i < count; ++i) {
        const QPointF pos(points[i][0], points[i][1]);
        if (i == 0) {
            EXPECT_TRUE( ( (*_effect).*OverlayActions::penDown() )(kTime, RenderScale(), ViewIdx(0), pos, pos, points[i][2], points[i][3], ePenTypeLMB, KeyboardModifiers()) );
        } else {
            EXPECT_TRUE( ( (*_effect).*OverlayActions::penMotion() )(kTime, RenderScale(), ViewIdx(0), pos, pos, points[i][2], points[i][3], KeyboardModifiers()) );
        }
    }
    const QPointF last(points[count - 1][0], points[count - 1][1]);
    const bool redraw = ( (*_effect).*OverlayActions::penUp() )(kTime, RenderScale(), ViewIdx(0), last, last, points[count - 1][2], points[count - 1][3], KeyboardModifiers());
    Q_UNUSED(redraw);

    const std::list<RotoStrokeItemPtr> strokes = getStrokes();
    ASSERT_EQ( 1u, strokes.size() );
    const RotoStrokeItemPtr painted = strokes.front();
    const std::vector<std::vector<RotoPoint> > lines = painted->getStrokesPoints();
    ASSERT_EQ( 1u, lines.size() );
    ASSERT_GE( lines[0].size(), 3u );

    RotoStrokeItemPtr copy = _context->makeStroke(eRotoStrokeTypeSolid, "Copy", false);
    ASSERT_TRUE( bool(copy) );
    for (std::size_t i = 0; i < lines.size(); ++i) {
        copy->addStroke(lines[i]);
    }
    copy->setStrokeFinished();

    const std::vector<std::vector<RotoPoint> > copiedLines = copy->getStrokesPoints();
    ASSERT_EQ( lines.size(), copiedLines.size() );
    for (std::size_t i = 0; i < lines.size(); ++i) {
        ASSERT_EQ( lines[i].size(), copiedLines[i].size() );
        for (std::size_t j = 0; j < lines[i].size(); ++j) {
            EXPECT_EQ( lines[i][j].pos().x, copiedLines[i][j].pos().x );
            EXPECT_EQ( lines[i][j].pos().y, copiedLines[i][j].pos().y );
            EXPECT_EQ( lines[i][j].pressure(), copiedLines[i][j].pressure() );
            EXPECT_EQ( lines[i][j].timestamp(), copiedLines[i][j].timestamp() );
        }
    }
    // the interpolated points, which depend on the derivatives of the curves
    std::list<std::list<std::pair<Point, double> > > paintedPoints, copiedPoints;
    painted->evaluateStroke(0, kTime, &paintedPoints);
    copy->evaluateStroke(0, kTime, &copiedPoints);
    ASSERT_EQ( paintedPoints.size(), copiedPoints.size() );
    std::list<std::list<std::pair<Point, double> > >::const_iterator c = copiedPoints.begin();
    for (std::list<std::list<std::pair<Point, double> > >::const_iterator p = paintedPoints.begin(); p != paintedPoints.end(); ++p, ++c) {
        ASSERT_EQ( p->size(), c->size() );
        ASSERT_FALSE( p->empty() );
        std::list<std::pair<Point, double> >::const_iterator cp = c->begin();
        for (std::list<std::pair<Point, double> >::const_iterator pp = p->begin(); pp != p->end(); ++pp, ++cp) {
            EXPECT_EQ( pp->first.x, cp->first.x );
            EXPECT_EQ( pp->first.y, cp->first.y );
            EXPECT_EQ( pp->second, cp->second );
        }
    }
}

// The Filter of the Clone page is linked by index to the Filter of the selected strokes, which their Transform
// node gets: the RotoPaint node's had no Box option, so every option after Impulse gave the stroke the next one
// (Cubic gave Bilinear): issues 2158 and 2232.
TEST_F(RotoPaintOverlayTest, CloneFilterGivesTheStrokeTheChosenFilter)
{
    KnobChoicePtr nodeFilter = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("cloneFilter") );
    ASSERT_TRUE( bool(nodeFilter) );
    selectTool(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneToolButtonAction);
    paintStroke(100., 100., 150., 100.);
    const std::list<RotoStrokeItemPtr> strokes = getStrokes();
    ASSERT_EQ( 1u, strokes.size() );
    const RotoStrokeItemPtr stroke = strokes.front();
    KnobChoicePtr strokeFilter = std::dynamic_pointer_cast<KnobChoice>( stroke->getKnobByName("cloneFilter") );
    ASSERT_TRUE( bool(strokeFilter) );
    NodePtr transform = stroke->getEffectNode();
    ASSERT_TRUE( bool(transform) );
    KnobChoicePtr transformFilter = std::dynamic_pointer_cast<KnobChoice>( transform->getKnobByName("filter") );
    ASSERT_TRUE( bool(transformFilter) );

    EXPECT_EQ( strokeFilter->getNumEntries(), nodeFilter->getNumEntries() );
    EXPECT_EQ( "cubic", nodeFilter->getEntryID_mt_safe( nodeFilter->getDefaultValue(0) ) );

    // the panel shows the filter of the selected stroke
    _context->select(stroke, RotoItem::eSelectionReasonSettingsPanel);
    EXPECT_EQ( "cubic", nodeFilter->getEntryID_mt_safe( nodeFilter->getValue() ) );

    // picking each option of the panel while the stroke is selected
    const int count = std::min( nodeFilter->getNumEntries(), strokeFilter->getNumEntries() );
    for (int i = 0; i < count; ++i) {
        nodeFilter->setValue(i);
        const std::string chosen = nodeFilter->getEntryID_mt_safe(i);
        EXPECT_EQ( chosen, strokeFilter->getEntryID_mt_safe( strokeFilter->getValue() ) );
        EXPECT_EQ( chosen, transformFilter->getEntryID_mt_safe( transformFilter->getValue() ) );
    }

    // a project saved before the fix stores the option of the panel as "Cubic"
    nodeFilter->setValueFromID("Cubic", 0);
    EXPECT_EQ( "cubic", strokeFilter->getEntryID_mt_safe( strokeFilter->getValue() ) );

    // the stroke keeps it when it is deselected
    _context->deselect(stroke, RotoItem::eSelectionReasonSettingsPanel);
    EXPECT_EQ( "cubic", strokeFilter->getEntryID_mt_safe( strokeFilter->getValue() ) );
    EXPECT_EQ( "cubic", transformFilter->getEntryID_mt_safe( transformFilter->getValue() ) );
}

// Two aligned points of a shape, selected, are moved together by dragging the crosshair of their box: the box was
// flat, so its middle handles were on the crosshair, and they were all on the curve, which the click dragged
// instead, with the whole shape (issue 833). The box now has a margin of 10 screen pixels, its crosshair comes before
// its middle handles, and its handles before the curve of the selected points.
TEST_F(RotoPaintOverlayTest, AlignedSelectedPointsMoveWithTheBoxCrosshair)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    selectPoints({ QPointF(100., 100.), QPointF(300., 100.) }); // the bottom side

    // the crosshair is in the middle of the bottom side: a click a few pixels off its centre, where the middle
    // handles of the flat box used to be, takes it too
    drag(203., 105., 203., 135.);
    expectShownAt(square, 0, 100., 130.);
    expectShownAt(square, 1, 300., 130.);
    expectShownAt(square, 2, 300., 300.);
    expectShownAt(square, 3, 100., 300.);

    // zoomed out to 50%, the margin and the reach of the crosshair are twice as large in the image
    _viewport.pixelScale = 2.;
    drag(206., 140., 206., 160.);
    _viewport.pixelScale = 1.;
    expectShownAt(square, 0, 100., 150.);
    expectShownAt(square, 1, 300., 150.);
    expectShownAt(square, 2, 300., 300.);
}

// The margin of the box is in screen pixels: zoomed out to 50%, a middle handle is 20 image units out, where only the
// scaled margin puts it (issue 833).
TEST_F(RotoPaintOverlayTest, SelectedPointsBoxMarginIsInScreenPixels)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    _viewport.pixelScale = 2.;
    selectPoints({ QPointF(100., 100.), QPointF(300., 300.) });

    // The middle of the right side is at x = 300 + 2 * 10, picked within 2 * 8 of it: x in [304, 336]. A margin in image
    // units would put it at 310 (picked in [294, 326]) and its arrow at 340 ([330, 350]): x = 328 is only the scaled one.
    // Dragging it twice as far from the centre (200, 200) scales the points by 2 horizontally.
    drag(328., 200., 456., 200.);
    _viewport.pixelScale = 1.;
    expectShownAt(square, 0, 0., 100.);
    expectShownAt(square, 2, 400., 300.);
    expectShownAt(square, 1, 300., 100.);
}

// The curve under the box still gets the clicks that are its own: Ctrl+Alt+click adds a point to it, and a right
// click opens its menu (issue 833).
TEST_F(RotoPaintOverlayTest, CurveUnderTheBoxStillAddsPointsAndOpensItsMenu)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    selectPoints({ QPointF(100., 100.), QPointF(300., 100.) }); // the bottom side, its crosshair at (200, 100)

    keyDown(Key_Control_L);
    keyDown(Key_Alt_L);
    penDown(200., 100.);
    penUp(200., 100.);
    keyUp(Key_Alt_L);
    keyUp(Key_Control_L);
    EXPECT_EQ( 5, square->getControlPointsCount() ) << "Ctrl+Alt+click did not add a point to the curve";
    expectShownAt(square, 0, 100., 100.);

    KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(kRotoUIParamRightClickMenu) );
    ASSERT_TRUE( bool(menu) );
    selectPoints({ QPointF(100., 100.), QPointF(300., 100.) });
    penDown(250., 100., ePenTypeRMB);
    penUp(250., 100.);
    const std::vector<ChoiceOption> entries = menu->getEntries_mt_safe();
    EXPECT_TRUE( std::find_if( entries.begin(), entries.end(), [](const ChoiceOption& o) {
        return o.id == kRotoUIParamRightClickMenuActionLockShapes; // in the menu of a curve, not of a point
    } ) != entries.end() ) << "the right click did not open the menu of the curve";
}

// With Sticky Bounding Box, the curve of another shape inside the box of the selected points is still picked: the
// box used to come first (issue 833).
TEST_F(RotoPaintOverlayTest, StickyBoxDoesNotHideTheCurvesOfOtherShapes)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    KnobButtonPtr sticky = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamStickyBbox) );
    ASSERT_TRUE( bool(sticky) );
    sticky->setValue(true);
    BezierPtr square = makeSquare();
    BezierPtr inner = makeSquare(180., 180., 220., 220.);
    ASSERT_TRUE(square && inner);
    selectPoints({ QPointF(100., 100.), QPointF(300., 300.) }); // the box is the whole square

    // the bottom side of the inner square: it is dragged, not the selected points
    drag(200., 180., 200., 190.);
    expectShownAt(inner, 0, 180., 190.);
    expectShownAt(inner, 2, 220., 230.);
    expectShownAt(square, 0, 100., 100.);
    expectShownAt(square, 2, 300., 300.);

    // selecting the inner square deselected the points of the square: their box is gone, a drag inside it moves
    // nothing (issue 178: the box stayed, around points that were no longer selected)
    const QPointF inside(150., 150.);
    const QPointF moved(150., 170.);
    bool used = ( (*_effect).*OverlayActions::penDown() )(kTime, RenderScale(), ViewIdx(0), inside, inside, 1., 0., ePenTypeLMB, KeyboardModifiers());
    used = ( (*_effect).*OverlayActions::penMotion() )(kTime, RenderScale(), ViewIdx(0), moved, moved, 1., 0., KeyboardModifiers()) || used;
    Q_UNUSED(used);
    penUp( moved.x(), moved.y() );
    expectShownAt(square, 0, 100., 100.);
    expectShownAt(square, 2, 300., 300.);
}

// With Sticky Bounding Box, a click inside the box on the curve of the selected points drags them, not the whole
// shape (issue 833).
TEST_F(RotoPaintOverlayTest, StickyBoxComesBeforeTheCurveOfTheSelectedPoints)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    KnobButtonPtr sticky = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamStickyBbox) );
    ASSERT_TRUE( bool(sticky) );
    sticky->setValue(true);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    selectPoints({ QPointF(100., 100.), QPointF(300., 300.) });

    // the bottom side of the square, inside the box
    drag(200., 100., 200., 110.);
    expectShownAt(square, 0, 100., 110.);
    expectShownAt(square, 1, 300., 100.);
    expectShownAt(square, 2, 300., 310.);
    expectShownAt(square, 3, 100., 300.);
}

void
RotoPaintOverlayTest::checkSelectedPointsBox(const BezierPtr& square)
{
    // the box of the selected points 0 and 2, where they are shown
    const QPointF p0 = shownPoint(square, 0);
    const QPointF p1 = shownPoint(square, 1);
    const QPointF p2 = shownPoint(square, 2);
    const double left = std::min( p0.x(), p2.x() );
    const double right = std::max( p0.x(), p2.x() );
    const double centerX = ( left + right ) / 2.;
    const double centerY = ( p0.y() + p2.y() ) / 2.;

    // dragging its crosshair moves them by the drag
    drag(centerX, centerY, centerX + 30., centerY);
    expectShownAt(square, 0, p0.x() + 30., p0.y());
    expectShownAt(square, 2, p2.x() + 30., p2.y());
    expectShownAt(square, 1, p1.x(), p1.y()); // not selected

    // dragging the middle of its right side (plus the margin) twice as far from its centre scales them by 2
    // horizontally around it, where they are shown
    const double center = centerX + 30.;
    const double handle = right + 30. + 10.;
    drag(handle, centerY, center + 2. * (handle - center), centerY);
    expectShownAt(square, 0, center + 2. * (p0.x() + 30. - center), p0.y());
    expectShownAt(square, 2, center + 2. * (p2.x() + 30. - center), p2.y());
    expectShownAt(square, 1, p1.x(), p1.y());
}

// The box of the selected points of a transformed shape is where the viewer shows them, and its handles transform
// them there: the box stayed where the points were before the shape's transform, and scaling it scaled the points
// around a center in the shape's own coordinates (issue 178).
TEST_F(RotoPaintOverlayTest, SelectedPointsBoxFollowsTheShapeTransform)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( square->getKnobByName("translate") );
    ASSERT_TRUE( bool(translate) );
    translate->setValues(100., 50., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    expectShownAt(square, 0, 200., 150.);

    selectPoints({ shownPoint(square, 0), shownPoint(square, 2) });
    checkSelectedPointsBox(square);
}

// The box follows a change of the transform made while the points are selected, in the Transform tab of the node,
// to which the selected shapes are linked: it stayed where the shape was when the points were selected (issue 178).
TEST_F(RotoPaintOverlayTest, SelectedPointsBoxFollowsTheTransformTab)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    selectPoints({ QPointF(100., 100.), QPointF(300., 300.) });
    KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName("translate") );
    ASSERT_TRUE( bool(translate) );
    translate->setValues(100., 50., ViewSpec::all(), eValueChangedReasonUserEdited);
    expectShownAt(square, 0, 200., 150.);
    checkSelectedPointsBox(square);
}

// The same with a change made from Python (issue 178).
TEST_F(RotoPaintOverlayTest, SelectedPointsBoxFollowsATransformSetFromPython)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    selectPoints({ QPointF(100., 100.), QPointF(300., 300.) });
    const std::string script = _app->getAppIDString() + "." + _node->getFullyQualifiedName() +
                               ".getParam('translate').set(100., 50.)\n";
    std::string error, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    expectShownAt(square, 0, 200., 150.);
    checkSelectedPointsBox(square);
}

// With a rotation of 90 degrees, scaling the box horizontally changes the shape's y: the box's axes are the shown
// ones (issue 178).
TEST_F(RotoPaintOverlayTest, SelectedPointsBoxOfARotatedShape)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( square->getKnobByName("center") );
    KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( square->getKnobByName("rotate") );
    ASSERT_TRUE(center && rotate);
    center->setValues(200., 200., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    rotate->setValue(90.);
    // the points turned by a quarter turn around (200, 200)
    const QPointF bottomLeft = shownPoint(square, 0);
    EXPECT_NEAR(200., std::abs( bottomLeft.x() - 200. ) + std::abs( bottomLeft.y() - 200. ), 1e-9);
    EXPECT_GT(std::abs( bottomLeft.x() - 100. ) + std::abs( bottomLeft.y() - 100. ), 1.) << "the shape did not turn";

    selectPoints({ shownPoint(square, 0), shownPoint(square, 2) });
    checkSelectedPointsBox(square);
}

// The same with a shape scaled by 2 horizontally (issue 178).
TEST_F(RotoPaintOverlayTest, SelectedPointsBoxOfAScaledShape)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( square->getKnobByName("center") );
    KnobDoublePtr scale = std::dynamic_pointer_cast<KnobDouble>( square->getKnobByName("scale") );
    ASSERT_TRUE(center && scale);
    center->setValues(200., 200., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    KnobBoolPtr uniform = std::dynamic_pointer_cast<KnobBool>( square->getKnobByName("uniform") );
    ASSERT_TRUE( bool(uniform) );
    uniform->setValue(false);
    scale->setValues(2., 1., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    expectShownAt(square, 0, 0., 100.);
    expectShownAt(square, 2, 400., 300.);

    selectPoints({ shownPoint(square, 0), shownPoint(square, 2) });
    checkSelectedPointsBox(square);
}

// A shape with selected points removed from Python, e.g. by layer.removeItem(), deselects its points: the box of the
// selected points, which reads their shapes every time it is drawn or picked, would read a shape that is gone
// (issue 178).
TEST_F(RotoPaintOverlayTest, RemovingAShapeFromPythonDeselectsItsPoints)
{
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Roto PyRotoContext;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Layer PyLayer;
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::BezierCurve PyBezierCurve;
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    PyRotoContext roto(_context);
    std::unique_ptr<PyBezierCurve> curve( roto.createRectangle(100., 100., 200., kTime) );
    ASSERT_TRUE( bool(curve) );
    QPointF first, third;
    RotoLayerPtr layer;
    {
        BezierPtr bezier = std::dynamic_pointer_cast<Bezier>( curve->getInternalItem() );
        ASSERT_TRUE( bool(bezier) );
        layer = bezier->getParentLayer();
        first = shownPoint(bezier, 0);
        third = shownPoint(bezier, 2);
    }
    ASSERT_TRUE( bool(layer) );
    _context->clearSelection(RotoItem::eSelectionReasonOther);
    selectPoints({ first, third });
    const QPointF center( ( first.x() + third.x() ) / 2., ( first.y() + third.y() ) / 2. );

    PyLayer(layer).removeItem( curve.get() );
    curve.reset();

    // no box is left: moving over its crosshair and clicking there do nothing
    const bool redraw = ( (*_effect).*OverlayActions::penMotion() )(kTime, RenderScale(), ViewIdx(0), center, center, 1., 0., KeyboardModifiers());
    Q_UNUSED(redraw);
    EXPECT_FALSE( ( (*_effect).*OverlayActions::penDown() )(kTime, RenderScale(), ViewIdx(0), center, center, 1., 0., ePenTypeLMB, KeyboardModifiers()) )
        << "the box of the removed shape's points is still there";
    penUp( center.x(), center.y() );
}

// A feather point dragged back to its control point keeps the rounding of the drags, about 1e-13. Its feather bar
// (Bezier::expandToFeatherDistance()) used to follow this rounding, and could turn into the shape, away from the
// pointer: it goes out of the shape, as when the feather was never moved.
TEST_F(RotoPaintOverlayTest, FeatherBarIgnoresTheRoundingOfTheFeatherPoint)
{
    BezierPtr square = makeSquare(100., 100., 300., 300.);
    ASSERT_TRUE(square);
    const std::list<BezierCPPtr>& cps = square->getControlPoints();
    const std::list<BezierCPPtr>& fps = square->getFeatherPoints();
    ASSERT_EQ( 4u, fps.size() );
    const std::list<BezierCPPtr>::const_iterator cur = fps.begin();
    const std::list<BezierCPPtr>::const_iterator next = std::next(cur);
    const std::list<BezierCPPtr>::const_iterator prev = std::prev( fps.end() );
    const auto barEnd = [&]() {
        Point cp, fp;
        cps.front()->getPositionAtTime(true, kTime, ViewIdx(0), &cp.x, &cp.y);
        (*cur)->getPositionAtTime(true, kTime, ViewIdx(0), &fp.x, &fp.y);
        Bezier::expandToFeatherDistance(true, cp, &fp, 20., kTime, square->isFeatherPolygonClockwiseOriented(true, kTime),
                                        Transform::Matrix3x3(1., 0., 0., 0., 1., 0., 0., 0., 1.), prev, cur, next);

        return fp;
    };
    const double diagonal = 20. / std::sqrt(2.);
    Point end = barEnd();
    EXPECT_NEAR(100. - diagonal, end.x, 1e-6);
    EXPECT_NEAR(100. - diagonal, end.y, 1e-6);

    // into the shape by a rounding error
    square->moveFeatherByIndex(0, kTime, 2e-13, 2e-13);
    double x, y;
    (*cur)->getPositionAtTime(true, kTime, ViewIdx(0), &x, &y);
    ASSERT_TRUE(x > 100. && y > 100.) << "the feather point didn't move";
    end = barEnd();
    EXPECT_NEAR(100. - diagonal, end.x, 1e-6);
    EXPECT_NEAR(100. - diagonal, end.y, 1e-6);

    // into the shape by a small distance: the bar follows the feather point
    square->moveFeatherByIndex(0, kTime, 0.01, 0.01);
    end = barEnd();
    EXPECT_GT(end.x, 100.);
    EXPECT_GT(end.y, 100.);
}

// The same with the pen: a drag of the feather bar from outside the shape, where the bar is, moves the feather point.
TEST_F(RotoPaintOverlayTest, FeatherBarIsDraggedFromOutsideAfterARoundTrip)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr square = makeSquare(100., 100., 300., 300.);
    ASSERT_TRUE(square);
    square->moveFeatherByIndex(0, kTime, 2e-13, 2e-13);
    selectPoints({ QPointF(100., 100.) }); // the bars are those of the selected shapes
    // near the end of the bar (20 pixels): a bar into the shape is out of reach there (10 pixels)
    const double along = 18. / std::sqrt(2.);
    drag(100. - along, 100. - along, 90. - along, 90. - along);
    double x, y;
    square->getFeatherPoints().front()->getPositionAtTime(true, kTime, ViewIdx(0), &x, &y);
    EXPECT_NEAR(90., x, 1e-6);
    EXPECT_NEAR(90., y, 1e-6);
    expectShownAt(square, 0, 100., 100.); // its control point stays
}

// RotoContext::isNearbyBezier() gives the control point index, the parameter and whether the point is on the
// feather of the curve it returns. It used to give the feather flag of the last curve it tested, and to leave the flag
// unset when no curve was near, which onOverlayPenMotion() then read (uninitialised memory under valgrind):
// https://github.com/NatronGitHub/Natron/issues/2661
TEST_F(RotoPaintOverlayTest, NearbyBezierGivesTheFeatherFlagOfTheCurveItReturns)
{
    BezierPtr a = makeSquare(100., 100., 300., 300.);
    // b's curve is 50 below a's; its feather is moved up by 50, onto a's curve
    BezierPtr b = makeSquare(100., 50., 300., 250.);
    ASSERT_TRUE(a && b);
    for (int i = 0; i < 4; ++i) {
        b->moveFeatherByIndex(i, kTime, 0., 50.);
    }
    _context->clearSelection(RotoItem::eSelectionReasonOther);

    int index = -2;
    double t = -2.;
    bool feather = true;
    // nothing near
    EXPECT_FALSE( bool( _context->isNearbyBezier(1000., 1000., kBezierSelectionTolerance, &index, &t, &feather) ) );
    EXPECT_EQ(-1, index);
    EXPECT_FALSE(feather);

    // on the bottom side of a's curve and of b's feather: whichever curve comes first, the flag is its own
    BezierPtr nearby = _context->isNearbyBezier(200., 100., kBezierSelectionTolerance, &index, &t, &feather);
    ASSERT_TRUE( (nearby == a) || (nearby == b) );
    EXPECT_EQ(nearby == b, feather);

    // a selected curve comes first
    for (const BezierPtr& selected : { a, b }) {
        SCOPED_TRACE( selected == a ? "a selected" : "b selected" );
        _context->clearSelection(RotoItem::eSelectionReasonOther);
        _context->select(selected, RotoItem::eSelectionReasonOther);
        feather = (selected == a);
        EXPECT_EQ( selected, _context->isNearbyBezier(200., 100., kBezierSelectionTolerance, &index, &t, &feather) );
        EXPECT_EQ(selected == b, feather);
    }
}

// Add Keyframe keys every point of a selected shape whose points are only partly keyed at the current frame (a shape
// edited before Bezier::setKeyframe() keyed the whole shape): it skipped any shape whose first point had a keyframe
// there, so such a shape couldn't be repaired with the button. Its undo step (ShapeKeyframesUndoCommand, which a headless
// node runs and drops, so the test runs one itself) gives the other points back their state: it kept only the shapes
// whose keyframe times changed, which read the first point, so its Undo and Redo did nothing on such a shape.
TEST_F(RotoPaintOverlayTest, AddKeyframeKeysAPartlyKeyedShape)
{
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    square->setKeyframe(10.); // the points keep a keyframe when their keyframes at kTime are removed
    for (int i = 1; i < 4; ++i) {
        square->getControlPointAtIndex(i)->removeKeyframe(false, kTime);
        square->getFeatherPointAtIndex(i)->removeKeyframe(false, kTime);
    }
    std::set<double> keyframes;
    square->getKeyframeTimes(&keyframes);
    ASSERT_EQ( 1u, keyframes.count(kTime) ) << "the first point is keyed";
    ASSERT_FALSE( square->hasKeyframeOnEveryPoint(kTime) );
    // whether only the first point (control and feather) is keyed at kTime
    const auto firstPointOnly = [&square]() {
        for (int i = 0; i < 4; ++i) {
            if ( (square->getControlPointAtIndex(i)->hasKeyFrameAtTime(false, kTime) != (i == 0)) ||
                 (square->getFeatherPointAtIndex(i)->hasKeyFrameAtTime(false, kTime) != (i == 0)) ) {
                return false;
            }
        }

        return true;
    };
    ASSERT_TRUE( firstPointOnly() );

    // the undo step of the button, with its action
    ShapeKeyframesUndoCommand command(_context, "Add keyframe", [square]() {
        square->setKeyframe(kTime);
    });
    command.redo();
    EXPECT_TRUE( square->hasKeyframeOnEveryPoint(kTime) );
    command.undo();
    EXPECT_TRUE( firstPointOnly() ) << "undo";
    command.redo();
    EXPECT_TRUE( square->hasKeyframeOnEveryPoint(kTime) ) << "redo";
    command.undo();
    ASSERT_TRUE( firstPointOnly() );

    _context->select(square, RotoItem::eSelectionReasonOther);
    KnobButtonPtr addKeyframe = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamAddKeyFrame) );
    ASSERT_TRUE( bool(addKeyframe) );
    _effect->onKnobValueChanged_public(addKeyframe.get(), eValueChangedReasonUserEdited, kTime, ViewSpec(0), true);
    EXPECT_TRUE( square->hasKeyframeOnEveryPoint(kTime) );
}

// A locked shape can still be selected in the settings panel, but the Viewer doesn't edit it: the commands of the menu of
// a shape, which also have shortcuts, leave it alone. Once it is unlocked, each of them edits it.
TEST_F(RotoPaintOverlayTest, ShapeActionsLeaveLockedShapesAlone)
{
    const char* const names[] = { kRotoUIParamRightClickMenuActionSmoothItems, kRotoUIParamRightClickMenuActionCuspItems,
                                  kRotoUIParamRightClickMenuActionReverseItemsFeather, kRotoUIParamRightClickMenuActionNudgeLeft,
                                  kRotoUIParamRightClickMenuActionRemoveItemsFeather };

    for (const char* name : names) {
        SCOPED_TRACE(name);
        const BezierPtr square = makeSquare();
        const KnobButtonPtr action = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(name) );
        ASSERT_TRUE(square && action);
        square->moveFeatherByIndex(0, kTime, -10., -10.);
        for (const bool locked : { true, false }) {
            square->setLocked(locked, false, RotoItem::eSelectionReasonSettingsPanel);
            _context->clearSelection(RotoItem::eSelectionReasonSettingsPanel);
            _context->select(RotoItemPtr(square), RotoItem::eSelectionReasonSettingsPanel);
            const U64 age = _context->getAge();
            activate(action);
            EXPECT_EQ( locked, age == _context->getAge() ) << (locked ? "locked" : "unlocked");
        }
    }
}

// Reverse Feather and Remove Feather change nothing, and don't render the node again (nor add an undo step), when all the
// feather points of the selected shapes are on the shape, within the rounding of the drags, and Feather is 0. With an open shape and a
// square selected, only the square changes.
TEST_F(RotoPaintOverlayTest, FeatherActionsWithoutFeatherPoints)
{
    const BezierPtr square = makeSquare();
    const BezierPtr open = _context->makeBezier(100., 400., kRotoBezierBaseName, kTime, true /*isOpenBezier*/);
    ASSERT_TRUE(square && open);
    open->addControlPoint(300., 400., kTime);
    square->getFeatherKnob()->setValue(0.);
    square->moveFeatherByIndex(0, kTime, 2e-13, 2e-13);
    _context->clearSelection(RotoItem::eSelectionReasonSettingsPanel);
    _context->select(std::list<RotoItemPtr>({ square, open }), RotoItem::eSelectionReasonSettingsPanel);
    const auto featherX = [&square]() {
        double x, y;
        square->getFeatherPoints().front()->getPositionAtTime(true, kTime, ViewIdx(0), &x, &y);

        return x;
    };
    const char* const names[] = { kRotoUIParamRightClickMenuActionReverseItemsFeather, kRotoUIParamRightClickMenuActionRemoveItemsFeather };
    const double expected[] = { 110., 100. }; // the feather point, 10 pixels out of the corner at 100, after each action
    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(names[i]);
        const KnobButtonPtr action = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(names[i]) );
        ASSERT_TRUE( bool(action) );
        U64 age = _context->getAge();
        activate(action);
        EXPECT_EQ( age, _context->getAge() ) << "no feather point";

        square->moveFeatherByIndex(0, kTime, -10., -10.);
        age = _context->getAge();
        activate(action);
        EXPECT_NE( age, _context->getAge() ) << "a feather point 10 pixels out";
        EXPECT_NEAR(expected[i], featherX(), 1e-9);
        square->removeFeatherAtIndex(0);
    }
}

// The feather of a new shape comes from the default value of its Feather parameter only: Reverse Feather negates it, in the
// shape and in the properties panel, which shows the selected shape. An expression keeps its value: with one, the command
// changes nothing on this shape, and doesn't render the node again.
TEST_F(RotoPaintOverlayTest, ReverseFeatherOfANewShape)
{
    const BezierPtr square = makeSquare();
    const KnobButtonPtr action = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamRightClickMenuActionReverseItemsFeather) );
    ASSERT_TRUE(square && action);
    const KnobDoublePtr feather = square->getFeatherKnob();
    const KnobDoublePtr shown = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName( feather->getName() ) );
    ASSERT_TRUE(feather && shown);
    const double value = feather->getValue();
    ASSERT_GT(value, 0.);
    _context->clearSelection(RotoItem::eSelectionReasonSettingsPanel);
    _context->select(RotoItemPtr(square), RotoItem::eSelectionReasonSettingsPanel);
    U64 age = _context->getAge();
    activate(action);
    EXPECT_NE( age, _context->getAge() );
    EXPECT_EQ( -value, feather->getValue() );
    EXPECT_EQ( -value, shown->getValue() );
    EXPECT_FALSE( square->hasFeatherPointsOffShape() );
    activate(action);
    EXPECT_EQ( value, feather->getValue() ) << "reversed twice";
    EXPECT_EQ( value, shown->getValue() ) << "reversed twice";

    feather->setExpression(0, "7", false, true);
    ASSERT_EQ( 7., feather->getValue() );
    age = _context->getAge();
    activate(action);
    EXPECT_EQ( age, _context->getAge() ) << "expression";
    EXPECT_EQ( 7., feather->getValue() ) << "expression";
}

// Two new shapes selected together: the Feather parameter of both follows the one of the node, and each of them is negated
// once. The undo gives both values back.
TEST_F(RotoPaintOverlayTest, ReverseFeatherOfTwoSelectedShapes)
{
    const BezierPtr squares[] = { makeSquare(), makeSquare() };
    ASSERT_TRUE(squares[0] && squares[1]);
    const KnobDoublePtr shown = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName( squares[0]->getFeatherKnob()->getName() ) );
    ASSERT_TRUE( bool(shown) );
    _context->clearSelection(RotoItem::eSelectionReasonSettingsPanel);
    _context->select(std::list<RotoItemPtr>({ squares[0], squares[1] }), RotoItem::eSelectionReasonSettingsPanel);
    const double value = shown->getValue();
    ASSERT_GT(value, 0.);
    for (const BezierPtr& square : squares) {
        ASSERT_EQ( shown, square->getFeatherKnob()->getMaster(0).second );
    }
    const auto expectFeather = [&](double expected, const char* what) {
        EXPECT_EQ( expected, squares[0]->getFeatherKnob()->getValue() ) << what;
        EXPECT_EQ( expected, squares[1]->getFeatherKnob()->getValue() ) << what;
        EXPECT_EQ( expected, shown->getValue() ) << what << ", the properties panel";
    };
    const KnobButtonPtr action = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamRightClickMenuActionReverseItemsFeather) );
    ASSERT_TRUE( bool(action) );
    activate(action);
    expectFeather(-value, "reversed");
    activate(action);
    expectFeather(value, "reversed twice");

    // without the GUI, the node keeps no undo stack: the command itself, on the shapes selected again
    _context->clearSelection(RotoItem::eSelectionReasonSettingsPanel);
    _context->select(std::list<RotoItemPtr>({ squares[0], squares[1] }), RotoItem::eSelectionReasonSettingsPanel);
    ReverseFeatherUndoCommand command({ squares[0], squares[1] });
    command.redo();
    expectFeather(-value, "the command");
    command.undo();
    expectFeather(value, "undone");
    command.redo();
    expectFeather(-value, "redone");
}

// A selected shape whose Feather parameter has keyframes: each is negated, in the shape and in the properties panel
TEST_F(RotoPaintOverlayTest, ReverseFeatherOfASelectedShapeWithAnimatedFeather)
{
    const BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    const KnobDoublePtr feather = square->getFeatherKnob();
    const KnobDoublePtr shown = std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName( feather->getName() ) );
    const KnobButtonPtr action = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamRightClickMenuActionReverseItemsFeather) );
    ASSERT_TRUE(shown && action);
    _context->clearSelection(RotoItem::eSelectionReasonSettingsPanel);
    feather->setValueAtTime(1., 10., ViewSpec::all(), 0);
    feather->setValueAtTime(11., 30., ViewSpec::all(), 0);
    _context->select(RotoItemPtr(square), RotoItem::eSelectionReasonSettingsPanel);
    ASSERT_EQ( 2, shown->getKeyFramesCount(ViewIdx(0), 0) );
    for (const double sign : { -1., 1. }) {
        activate(action);
        for (const KnobDoublePtr& knob : { feather, shown }) {
            EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
            EXPECT_NEAR(sign * 10., knob->getValueAtTime(1.), 1e-9);
            EXPECT_NEAR(sign * 20., knob->getValueAtTime(6.), 1e-9);
            EXPECT_NEAR(sign * 30., knob->getValueAtTime(11.), 1e-9);
        }
    }
}

// #2330: the Viewer's Widen Ribbon and Narrow Ribbon at Selected Point(s) (RotoPaintInteract::
// scaleRibbonWidthOfSelectedPoints()) scale the width of the selected points of the open shapes by 1.25, and leave the
// closed shapes and the points that are not selected alone; with no point of an open shape selected, they change
// nothing.
TEST_F(RotoPaintOverlayTest, RibbonWidthActionsScaleTheSelectedPointsOfOpenShapes)
{
    selectTool(kRotoUIParamSelectionToolButton, kRotoUIParamSelectAllToolButtonAction);
    BezierPtr open = _context->makeBezier(100., 400., kRotoBezierBaseName, kTime, true /*isOpenBezier*/);
    ASSERT_TRUE( bool(open) );
    open->addControlPoint(300., 400., kTime);
    open->addControlPoint(500., 400., kTime);
    BezierPtr square = makeSquare();
    ASSERT_TRUE( bool(square) );
    KnobButtonPtr widen = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamRightClickMenuActionWidenRibbon) );
    KnobButtonPtr narrow = std::dynamic_pointer_cast<KnobButton>( _node->getKnobByName(kRotoUIParamRightClickMenuActionNarrowRibbon) );
    ASSERT_TRUE(widen && narrow);

    // a point of the open shape and one of the square
    selectPoints({ QPointF(300., 400.), QPointF(100., 100.) });
    activate(widen);
    EXPECT_DOUBLE_EQ( 1.25, open->getPointOpenSplineWidth(1) ) << "the selected point";
    EXPECT_EQ( 1., open->getPointOpenSplineWidth(0) ) << "a point that is not selected";
    EXPECT_EQ( 1., open->getPointOpenSplineWidth(2) ) << "a point that is not selected";
    EXPECT_EQ( 1., square->getPointOpenSplineWidth(0) ) << "the closed shape";
    activate(narrow);
    EXPECT_DOUBLE_EQ( 1., open->getPointOpenSplineWidth(1) ) << "narrowed back";

    // only the square's points (a click outside of the shapes first clears the selection; the overlay doesn't take
    // it): nothing changes
    const QPointF outside(700., 700.);
    const bool used = ( (*_effect).*OverlayActions::penDown() )(kTime, RenderScale(), ViewIdx(0), outside, outside, 1., 0., ePenTypeLMB, KeyboardModifiers());
    Q_UNUSED(used);
    penUp( outside.x(), outside.y() );
    selectPoints({ QPointF(300., 100.), QPointF(300., 300.) });
    activate(widen);
    EXPECT_EQ( 1., square->getPointOpenSplineWidth(1) );
    EXPECT_EQ( 1., square->getPointOpenSplineWidth(2) );
    EXPECT_DOUBLE_EQ( 1., open->getPointOpenSplineWidth(1) );
}
