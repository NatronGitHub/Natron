/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "PyRoto.h"

#include <cassert>
#include <cmath> // isinf
#include <iterator> // advance
#include <stdexcept>
#include <string>
#include <vector>

#include "Engine/AppInstance.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/PyNode.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

// The items of a destroyed or deleted Roto node can't be used (see raiseIfNodeDeleted()). The items hold their context
// weakly, and the context its node: either goes away with the node.
static bool
raiseIfContextDeleted(const RotoContextPtr& context)
{
    return raiseIfNodeDeleted(context ? context->getNode().get() : nullptr, true);
}

static bool
raiseIfItemDeleted(const RotoItemPtr& item)
{
    return item && raiseIfContextDeleted( item->getContext() );
}

// A point index out of range raises IndexError: the Bezier functions throw a C++ exception, which must not go through
// the Python interpreter (see makeShape() below), or dereference a missing point (getControlPointPosition()).
static bool
raiseIfBadPointIndex(const BezierPtr& bezier,
                     int index)
{
    const int count = bezier->getControlPointsCount();

    if ( (index < 0) || (index >= count) ) {
        const std::string message = "BezierCurve: control point index " + std::to_string(index) + " out of range (the shape has " +
                                    std::to_string(count) + " control points)";
        PyErr_SetString( PyExc_IndexError, message.c_str() );

        return true;
    }

    return false;
}

// A width multiplier or a feather of an open shape that is negative or not finite raises ValueError
// (Bezier::setPointOpenSplineWidth() and setPointOpenSplineFeather() throw)
static bool
raiseIfBadOpenSplineValue(const char* name,
                          double value)
{
    if ( (value >= 0.) && !std::isinf(value) ) {
        return false;
    }
    const std::string message = std::string("BezierCurve: ") + name + " " + std::to_string(value) + " is not finite and 0 or more";
    PyErr_SetString( PyExc_ValueError, message.c_str() );

    return true;
}

// The same for the index of a segment (addControlPointOnSegment()): the segment from the point at index to the next
// one, -1 for the one from the last point to the first. A shape that is not finished has no segment from its last point
// to the first (index -1 or the last point), and a shape without points has none: Bezier::addControlPointAfterIndex()
// read past the points, or added a point on the missing segment.
static bool
raiseIfBadSegmentIndex(const BezierPtr& bezier,
                       int index)
{
    const int count = bezier->getControlPointsCount();
    const bool finished = bezier->isCurveFinished();
    const int begin = finished ? -1 : 0;
    const int end = finished ? count : count - 1;

    if ( (count == 0) || (index < begin) || (index >= end) ) {
        const std::string message = "BezierCurve: segment index " + std::to_string(index) + " out of range (the shape has " +
                                    std::to_string(count) + " control points" + ( finished ? "" : " and is not finished" ) + ")";
        PyErr_SetString( PyExc_IndexError, message.c_str() );

        return true;
    }

    return false;
}

ItemBase::ItemBase(const RotoItemPtr& item)
    : _item(item)
{
}

ItemBase::~ItemBase()
{
}

// The functions that edit the items raise RuntimeError off the main thread (raiseIfNotMainThread()): the renders use
// the items and their internal nodes on other threads (#2523). Those that only set a parameter of an item, e.g.
// BezierCurve::setOpacity(), work on any thread, as the parameter itself does.
void
ItemBase::setLabel(const QString & name)
{
    if ( raiseIfNotMainThread("ItemBase.setLabel()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_item) ) {
        return;
    }
    _item->setLabel( name.toStdString() );
}

QString
ItemBase::getLabel() const
{
    // identity: answers for the items of a deleted node too, as Effect.getScriptName() does
    return QString::fromUtf8( _item->getLabel().c_str() );
}

bool
ItemBase::setScriptName(const QString& name)
{
    if ( raiseIfNotMainThread("ItemBase.setScriptName()") ) {
        return {};
    }
    if ( raiseIfItemDeleted(_item) ) {
        return {};
    }
    return _item->setScriptName( name.toStdString() );
}

QString
ItemBase::getScriptName() const
{
    // identity: answers for the items of a deleted node too, as Effect.getScriptName() does
    return QString::fromUtf8( _item->getScriptName().c_str() );
}

void
ItemBase::setLocked(bool locked)
{
    if ( raiseIfNotMainThread("ItemBase.setLocked()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_item) ) {
        return;
    }
    _item->setLocked(locked, true, RotoItem::eSelectionReasonOther);
}

bool
ItemBase::getLocked() const
{
    if ( raiseIfItemDeleted(_item) ) {
        return {};
    }
    return _item->getLocked();
}

bool
ItemBase::getLockedRecursive() const
{
    if ( raiseIfItemDeleted(_item) ) {
        return {};
    }
    return _item->isLockedRecursive();
}

void
ItemBase::setVisible(bool activated)
{
    if ( raiseIfNotMainThread("ItemBase.setVisible()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_item) ) {
        return;
    }
    _item->setGloballyActivated(activated, true);
}

bool
ItemBase::getVisible() const
{
    if ( raiseIfItemDeleted(_item) ) {
        return {};
    }
    return _item->isGloballyActivated();
}

Layer*
ItemBase::getParentLayer() const
{
    if ( raiseIfItemDeleted(_item) ) {
        return {};
    }
    RotoLayerPtr layer =  _item->getParentLayer();

    if (layer) {
        return new Layer(layer);
    } else {
        return 0;
    }
}

Param*
ItemBase::getParam(const QString& name) const
{
    if ( raiseIfItemDeleted(_item) ) {
        return {};
    }
    RotoDrawableItem* drawable = dynamic_cast<RotoDrawableItem*>( _item.get() );

    if (!drawable) {
        return 0;
    }
    KnobIPtr knob = drawable->getKnobByName( name.toStdString() );
    if (!knob) {
        return 0;
    }
    Param* ret = Effect::createParamWrapperForKnob(knob);

    return ret;
}

Layer::Layer(const RotoItemPtr& item)
    : ItemBase(item)
    , _layer( std::dynamic_pointer_cast<RotoLayer>(item) )
{
}

Layer::~Layer()
{
}

// Adds item to layer at index (at the end if index < 0).
// An item that is in no layer, e.g. after Layer.removeItem(), is added back as the Roto panel's undo does, with
// RotoContext::addItem(): it registers a layer in the context again, and tells the Roto panel (itemInserted).
// An item that is in a layer is moved, as before.
static void
addItemToLayer(const RotoLayerPtr& layer,
               ItemBase* item,
               int index)
{
    // item is NULL if Python passed None
    RotoItemPtr internalItem = item ? item->getInternalItem() : RotoItemPtr();

    if (!internalItem) {
        return;
    }
    if ( internalItem->getParentLayer() ) {
        if (index < 0) {
            layer->addItem(internalItem);
        } else {
            layer->insertItem(internalItem, index);
        }

        return;
    }
    RotoContextPtr ctx = layer->getContext();
    ctx->addItem(layer, index < 0 ? (int)layer->getItems().size() : index, internalItem, RotoItem::eSelectionReasonOther);
    ctx->evaluateChange();
}

void
Layer::addItem(ItemBase* item)
{
    if ( raiseIfNotMainThread("Layer.addItem()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_layer) ) {
        return;
    }
    addItemToLayer(_layer, item, -1);
}

void
Layer::insertItem(int pos,
                  ItemBase* item)
{
    if ( raiseIfNotMainThread("Layer.insertItem()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_layer) ) {
        return;
    }
    addItemToLayer(_layer, item, pos);
}

void
Layer::removeItem(ItemBase* item)
{
    if ( raiseIfNotMainThread("Layer.removeItem()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_layer) ) {
        return;
    }
    // item is NULL if Python passed None
    RotoItemPtr internalItem = item ? item->getInternalItem() : RotoItemPtr();

    // Only the children of this layer are removed, as before
    if ( !internalItem || (internalItem->getParentLayer() != _layer) ) {
        return;
    }
    // Remove it as the Roto panel does: RotoContext::removeItem() also deselects the item and its children,
    // and tells the Roto panel and the curve editor, which otherwise kept showing an empty item (#405).
    RotoContextPtr ctx = internalItem->getContext();
    ctx->removeItem(internalItem, RotoItem::eSelectionReasonOther);
    ctx->evaluateChange();
}

std::list<ItemBase*>
Layer::getChildren() const
{
    if ( raiseIfItemDeleted(_layer) ) {
        return {};
    }
    std::list<ItemBase*> ret;
    std::list<RotoItemPtr> items = _layer->getItems_mt_safe();

    for (std::list<RotoItemPtr>::iterator it = items.begin(); it != items.end(); ++it) {
        ret.push_back( new ItemBase(*it) );
    }

    return ret;
}

BezierCurve::BezierCurve(const RotoItemPtr& item)
    : ItemBase(item)
    , _bezier( std::dynamic_pointer_cast<Bezier>(item) )
{
}

BezierCurve::~BezierCurve()
{
}

void
BezierCurve::setCurveFinished(bool finished)
{
    if ( raiseIfNotMainThread("BezierCurve.setCurveFinished()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setCurveFinished(finished);
    _bezier->getContext()->emitRefreshViewerOverlays();
    _bezier->getContext()->evaluateChange();
}

bool
BezierCurve::isCurveFinished() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->isCurveFinished();
}

bool
BezierCurve::isOpenBezier() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->isOpenBezier();
}

void
BezierCurve::addControlPoint(double x,
                             double y)
{
    if ( raiseIfNotMainThread("BezierCurve.addControlPoint()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    const std::list<BezierCPPtr>& cps = _bezier->getControlPoints();
    double keyframeTime;

    if ( !cps.empty() ) {
        keyframeTime = cps.front()->getKeyframeTime(false, 0);
    } else {
        keyframeTime = _bezier->getContext()->getTimelineCurrentTime();
    }
    _bezier->addControlPoint(x, y, keyframeTime);
}

void
BezierCurve::addControlPointOnSegment(int index,
                                      double t)
{
    if ( raiseIfNotMainThread("BezierCurve.addControlPointOnSegment()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadSegmentIndex(_bezier, index) ) {
        return;
    }
    _bezier->addControlPointAfterIndex(index, t);
}

void
BezierCurve::removeControlPointByIndex(int index)
{
    if ( raiseIfNotMainThread("BezierCurve.removeControlPointByIndex()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->removeControlPointByIndex(index);
}

void
BezierCurve::movePointByIndex(int index,
                              double time,
                              double dx,
                              double dy)
{
    if ( raiseIfNotMainThread("BezierCurve.movePointByIndex()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->movePointByIndex(index, time, dx, dy);
}

void
BezierCurve::moveFeatherByIndex(int index,
                                double time,
                                double dx,
                                double dy)
{
    if ( raiseIfNotMainThread("BezierCurve.moveFeatherByIndex()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->moveFeatherByIndex(index, time, dx, dy);
}

void
BezierCurve::moveLeftBezierPoint(int index,
                                 double time,
                                 double dx,
                                 double dy)
{
    if ( raiseIfNotMainThread("BezierCurve.moveLeftBezierPoint()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->moveLeftBezierPoint(index, time, dx, dy);
}

void
BezierCurve::moveRightBezierPoint(int index,
                                  double time,
                                  double dx,
                                  double dy)
{
    if ( raiseIfNotMainThread("BezierCurve.moveRightBezierPoint()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->moveRightBezierPoint(index, time, dx, dy);
}

void
BezierCurve::setPointAtIndex(int index,
                             double time,
                             double x,
                             double y,
                             double lx,
                             double ly,
                             double rx,
                             double ry)
{
    if ( raiseIfNotMainThread("BezierCurve.setPointAtIndex()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->setPointAtIndex(false, index, time, x, y, lx, ly, rx, ry);
}

void
BezierCurve::setFeatherPointAtIndex(int index,
                                    double time,
                                    double x,
                                    double y,
                                    double lx,
                                    double ly,
                                    double rx,
                                    double ry)
{
    if ( raiseIfNotMainThread("BezierCurve.setFeatherPointAtIndex()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->setPointAtIndex(true, index, time, x, y, lx, ly, rx, ry);
}

void
BezierCurve::setPointBroken(int index,
                            bool broken)
{
    if ( raiseIfNotMainThread("BezierCurve.setPointBroken()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->setPointBroken(false, index, broken);
}

bool
BezierCurve::isPointBroken(int index) const
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return {};
    }

    return _bezier->isPointBroken(false, index);
}

void
BezierCurve::setPointOpenSplineWidth(int index,
                                     double multiplier)
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) || raiseIfBadOpenSplineValue("the width", multiplier) ) {
        return;
    }
    _bezier->setPointOpenSplineWidth(index, multiplier);
}

double
BezierCurve::getPointOpenSplineWidth(int index) const
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return {};
    }

    return _bezier->getPointOpenSplineWidth(index);
}

void
BezierCurve::setPointOpenSplineFeather(int index,
                                       double feather)
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) || raiseIfBadOpenSplineValue("the feather", feather) ) {
        return;
    }
    _bezier->setPointOpenSplineFeather(index, feather);
}

double
BezierCurve::getPointOpenSplineFeather(int index) const
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return {};
    }

    return _bezier->getPointOpenSplineFeather(index);
}

void
BezierCurve::setFeatherPointBroken(int index,
                                   bool broken)
{
    if ( raiseIfNotMainThread("BezierCurve.setFeatherPointBroken()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    _bezier->setPointBroken(true, index, broken);
}

bool
BezierCurve::isFeatherPointBroken(int index) const
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return {};
    }

    return _bezier->isPointBroken(true, index);
}

int
BezierCurve::getNumControlPoints() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->getControlPointsCount();
}

void
BezierCurve::getKeyframes(std::list<double>* keys) const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    std::set<double> keyframes;

    _bezier->getKeyframeTimes(&keyframes);
    for (std::set<double>::iterator it = keyframes.begin(); it != keyframes.end(); ++it) {
        keys->push_back(*it);
    }
}

bool
BezierCurve::setKeyframeInterpolation(double time,
                                      KeyframeTypeEnum interpolation)
{
    if ( raiseIfNotMainThread("BezierCurve.setKeyframeInterpolation()") ) {
        return {};
    }
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    // as the Curve Editor (Bezier::setKeyFrameInterpolation(), which takes an index and only sets the internal
    // curves), also on the GUI curves, which the Curve Editor and getKeyframes() read
    const std::list<BezierCPPtr> cps = _bezier->getControlPoints_mt_safe();
    const std::list<BezierCPPtr> fps = _bezier->getFeatherPoints_mt_safe();

    if ( cps.empty() || (cps.front()->getKeyFrameIndex(false, time) < 0) ) {
        return false;
    }
    for (const std::list<BezierCPPtr>* points : { &cps, &fps }) {
        for (std::list<BezierCPPtr>::const_iterator it = points->begin(); it != points->end(); ++it) {
            for (bool useGuiCurves : { false, true }) {
                const int index = (*it)->getKeyFrameIndex(useGuiCurves, time);
                if (index >= 0) {
                    (*it)->setKeyFrameInterpolation(useGuiCurves, interpolation, index);
                }
            }
        }
    }
    _bezier->incrementNodesAge();

    return true;
}

KeyframeTypeEnum
BezierCurve::getKeyframeInterpolation(double time) const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    const std::list<BezierCPPtr> cps = _bezier->getControlPoints_mt_safe();

    if ( cps.empty() ) {
        return eKeyframeTypeNone;
    }
    // the keyframe that setKeyframeInterpolation() finds
    const int index = cps.front()->getKeyFrameIndex(false, time);
    if (index < 0) {
        return eKeyframeTypeNone;
    }
    std::list<std::pair<double, KeyframeTypeEnum> > keys;
    cps.front()->getKeyFrames(false, &keys);
    std::list<std::pair<double, KeyframeTypeEnum> >::const_iterator it = keys.begin();
    std::advance(it, index);

    return ( it != keys.end() ) ? it->second : eKeyframeTypeNone;
}

void
BezierCurve::getControlPointPosition(int index,
                                     double time,
                                     double* x,
                                     double *y,
                                     double *lx,
                                     double *ly,
                                     double *rx,
                                     double *ry) const
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    BezierCPPtr cp = _bezier->getControlPointAtIndex(index);

    cp->getPositionAtTime(true, time, ViewIdx(0), x, y);
    cp->getLeftBezierPointAtTime(true, time, ViewIdx(0), lx, ly);
    cp->getRightBezierPointAtTime(true, time, ViewIdx(0), rx, ry);
}

void
BezierCurve::getFeatherPointPosition(int index,
                                     double time,
                                     double* x,
                                     double *y,
                                     double *lx,
                                     double *ly,
                                     double *rx,
                                     double *ry) const
{
    if ( raiseIfItemDeleted(_bezier) || raiseIfBadPointIndex(_bezier, index) ) {
        return;
    }
    BezierCPPtr cp = _bezier->getFeatherPointAtIndex(index);

    cp->getPositionAtTime(true, time, ViewIdx(0), x, y);
    cp->getLeftBezierPointAtTime(true, time, ViewIdx(0), lx, ly);
    cp->getRightBezierPointAtTime(true, time, ViewIdx(0), rx, ry);
}

void
BezierCurve::setActivated(double time,
                          bool activated)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setActivated(activated, time);
}

bool
BezierCurve::getIsActivated(double time)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->isActivated(time);
}

void
BezierCurve::setOpacity(double opacity,
                        double time)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setOpacity(opacity, time);
}

double
BezierCurve::getOpacity(double time) const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->getOpacity(time);
}

ColorTuple
BezierCurve::getOverlayColor() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    ColorTuple c;
    double color[4];

    _bezier->getOverlayColor(color);
    c.r = color[0];
    c.g = color[1];
    c.b = color[2];
    c.a = 1.;

    return c;
}

void
BezierCurve::setOverlayColor(double r,
                             double g,
                             double b)
{
    if ( raiseIfNotMainThread("BezierCurve.setOverlayColor()") ) {
        return;
    }
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    double color[4];

    color[0] = r;
    color[1] = g;
    color[2] = b;
    color[3] = 1.;
    _bezier->setOverlayColor(color);
}

double
BezierCurve::getFeatherDistance(double time) const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->getFeatherDistance(time);
}

void
BezierCurve::setFeatherDistance(double dist,
                                double time)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setFeatherDistance(dist, time);
}

double
BezierCurve::getFeatherFallOff(double time) const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return _bezier->getFeatherFallOff(time);
}

void
BezierCurve::setFeatherFallOff(double falloff,
                               double time)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setFeatherFallOff(falloff, time);
}

ColorTuple
BezierCurve::getColor(double time)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    ColorTuple c;
    double color[3];

    _bezier->getColor(time, color);
    c.r = color[0];
    c.g = color[1];
    c.b = color[2];
    c.a = 1.;

    return c;
}

void
BezierCurve::setColor(double time,
                      double r,
                      double g,
                      double b)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setColor(time, r, g, b);
}

void
BezierCurve::setCompositingOperator(MergingFunctionEnum op)
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return;
    }
    _bezier->setCompositingOperator( (int)op );
}

MergingFunctionEnum
BezierCurve::getCompositingOperator() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    return (MergingFunctionEnum)_bezier->getCompositingOperator();
}

BooleanParam*
BezierCurve::getActivatedParam() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    KnobBoolPtr ret = _bezier->getActivatedKnob();

    if (ret) {
        return new BooleanParam(ret);
    }

    return 0;
}

DoubleParam*
BezierCurve::getOpacityParam() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    KnobDoublePtr ret = _bezier->getOpacityKnob();

    if (ret) {
        return new DoubleParam(ret);
    }

    return 0;
}

DoubleParam*
BezierCurve::getFeatherDistanceParam() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    KnobDoublePtr ret = _bezier->getFeatherKnob();

    if (ret) {
        return new DoubleParam(ret);
    }

    return 0;
}

DoubleParam*
BezierCurve::getFeatherFallOffParam() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    KnobDoublePtr ret = _bezier->getFeatherFallOffKnob();

    if (ret) {
        return new DoubleParam(ret);
    }

    return 0;
}

ColorParam*
BezierCurve::getColorParam() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    KnobColorPtr ret = _bezier->getColorKnob();

    if (ret) {
        return new ColorParam(ret);
    }

    return 0;
}

ChoiceParam*
BezierCurve::getCompositingOperatorParam() const
{
    if ( raiseIfItemDeleted(_bezier) ) {
        return {};
    }
    KnobChoicePtr ret = _bezier->getOperatorKnob();

    if (ret) {
        return new ChoiceParam(ret);
    }

    return 0;
}

StrokeItem::StrokeItem(const RotoItemPtr& item)
    : ItemBase(item)
    , _stroke( std::dynamic_pointer_cast<RotoStrokeItem>(item) )
{
}

StrokeItem::~StrokeItem()
{
}

RotoStrokeType
StrokeItem::getBrushType() const
{
    if ( raiseIfItemDeleted(_stroke) ) {
        return {};
    }
    return _stroke->getBrushType();
}

int
StrokeItem::getNumStrokes() const
{
    if ( raiseIfItemDeleted(_stroke) ) {
        return {};
    }
    return (int)_stroke->getStrokesPoints().size();
}

void
StrokeItem::getPoints(int index,
                      std::list<std::vector<double> >* points) const
{
    if ( raiseIfItemDeleted(_stroke) ) {
        return;
    }
    const std::vector<std::vector<RotoPoint> > strokes = _stroke->getStrokesPoints();

    if ( (index < 0) || ( index >= (int)strokes.size() ) ) {
        return;
    }
    for (std::vector<RotoPoint>::const_iterator it = strokes[index].begin(); it != strokes[index].end(); ++it) {
        const double point[4] = { it->pos().x, it->pos().y, it->pressure(), it->timestamp() };
        points->push_back( std::vector<double>(point, point + 4) );
    }
}

bool
StrokeItem::addStroke(const std::list<std::vector<double> >& points)
{
    if ( raiseIfNotMainThread("StrokeItem.addStroke()") ) {
        return {};
    }
    if ( raiseIfItemDeleted(_stroke) ) {
        return {};
    }
    std::vector<RotoPoint> rotoPoints;

    for (std::list<std::vector<double> >::const_iterator it = points.begin(); it != points.end(); ++it) {
        // a point with the timestamp of the previous one would replace it (a keyframe at the same time)
        if ( (it->size() != 4) || ( !rotoPoints.empty() && ( (*it)[3] <= rotoPoints.back().timestamp() ) ) ) {
            return false;
        }
        rotoPoints.push_back( RotoPoint( (*it)[0], (*it)[1], (*it)[2], (*it)[3] ) );
    }
    if ( rotoPoints.empty() ) {
        return false;
    }
    _stroke->addStroke(rotoPoints);
    // as when a stroke is loaded (RotoStrokeItem::load()) or painted
    _stroke->setStrokeFinished();
    _stroke->getContext()->evaluateChange();

    return true;
}

Roto::Roto(const RotoContextPtr& ctx)
    : _ctx(ctx)
{
}

Roto::~Roto()
{
}

Layer*
Roto::getBaseLayer() const
{
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    const std::list<RotoLayerPtr> layers = _ctx->getLayers();

    if ( !layers.empty() ) {
        return new Layer( layers.front() );
    }

    return 0;
}

// Returns a new wrapper of the type of item: Layer, BezierCurve or StrokeItem
static ItemBase*
createItemWrapper(const RotoItemPtr& item)
{
    if (!item) {
        return 0;
    }
    RotoLayer* isLayer = dynamic_cast<RotoLayer*>( item.get() );
    if (isLayer) {
        return new Layer(item);
    }
    Bezier* isBezier = dynamic_cast<Bezier*>( item.get() );
    if (isBezier) {
        return new BezierCurve(item);
    }
    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( item.get() );
    if (isStroke) {
        return new StrokeItem(item);
    }

    return 0;
}

ItemBase*
Roto::getItemByName(const QString& name) const
{
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    return createItemWrapper( _ctx->getItemByName( name.toStdString() ) );
}

std::list<ItemBase*>
Roto::getSelectedItems() const
{
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    std::list<ItemBase*> ret;
    const std::list<RotoItemPtr> items = _ctx->getSelectedItems();

    for (std::list<RotoItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        ItemBase* item = createItemWrapper(*it);
        if (item) {
            ret.push_back(item);
        }
    }

    return ret;
}

// The item of a Python item that is in context, or null with ValueError set (a removed item, or one of another node)
static RotoItemPtr
itemOfContext(const RotoContextPtr& context,
              const ItemBase& item,
              const char* function)
{
    RotoItemPtr internalItem = item.getInternalItem();

    if ( !internalItem || (context->getItemByName( internalItem->getScriptName() ) != internalItem) ) {
        const std::string message = std::string("Roto.") + function + "(): the item is not in this Roto node";
        PyErr_SetString( PyExc_ValueError, message.c_str() );

        return RotoItemPtr();
    }

    return internalItem;
}

void
Roto::selectItem(ItemBase* item)
{
    if ( !item || raiseIfContextDeleted(_ctx) || raiseIfNotMainThread("Roto.selectItem()") ) {
        return;
    }
    if ( const RotoItemPtr internalItem = itemOfContext(_ctx, *item, "selectItem") ) {
        _ctx->selectAlone(internalItem, RotoItem::eSelectionReasonOther); // a layer without its items, as a .ntp saves it
    }
}

void
Roto::deselectItem(ItemBase* item)
{
    if ( !item || raiseIfContextDeleted(_ctx) || raiseIfNotMainThread("Roto.deselectItem()") ) {
        return;
    }
    if ( const RotoItemPtr internalItem = itemOfContext(_ctx, *item, "deselectItem") ) {
        _ctx->deselect(internalItem, RotoItem::eSelectionReasonOther);
    }
}

void
Roto::clearSelection()
{
    if ( raiseIfContextDeleted(_ctx) || raiseIfNotMainThread("Roto.clearSelection()") ) {
        return;
    }
    _ctx->clearSelection(RotoItem::eSelectionReasonOther);
}

Layer*
Roto::createLayer()
{
    if ( raiseIfNotMainThread("Roto.createLayer()") ) {
        return {};
    }
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    RotoLayerPtr  layer = _ctx->addLayer();

    if (layer) {
        _ctx->onLayerMadeByScript();

        return new Layer(layer);
    }

    return 0;
}

// A shape or a stroke needs internal nodes (RotoDrawableItem::createNodes()), whose creation throws if it fails: a C++
// exception must not go through the Python interpreter, which it leaves broken ("SystemError: unknown opcode",
// then a hang or a crash, #1828). Print the error and return null (None), as App.createNode() does: the Python
// reference documents None (Roto.rst), not an exception.
template <typename MakeShape>
static auto
makeShape(const RotoContextPtr& context,
          MakeShape make) -> decltype( make() )
{
    std::string error;
    try {
        return make();
    } catch (const std::exception& e) {
        error = e.what();
    } catch (...) {
        error = "Unknown error while creating the shape";
    }
    NodePtr node = context->getNode();
    AppInstancePtr app = node ? node->getApp() : AppInstancePtr();
    if (app) {
        app->appendPlainTextToScriptEditor(error);
    }

    return decltype( make() )();
}

// The create*() functions don't select the new shape or stroke (they call the make*() functions of RotoContext with
// selectItem false): the parameters of a selected item follow the ones of the Roto node (RotoContext::selectInternal()),
// so the values a script then gave the item were not rendered while it stayed selected, and selecting it gave the
// node the item's parameters (e.g. its center, which a PyPlug or a Python project had set on the node, #2015, #2158).
template <typename Wrapper, typename MakeShape>
static Wrapper*
newShape(const RotoContextPtr& ctx,
         MakeShape make)
{
    const auto shape = makeShape(ctx, make);
    if (!shape) {
        return 0;
    }
    ctx->onShapeMadeByScript(shape);

    return new Wrapper(shape);
}

BezierCurve*
Roto::createBezier(double x,
                   double y,
                   double time)
{
    if ( raiseIfNotMainThread("Roto.createBezier()") ) {
        return {};
    }
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    return newShape<BezierCurve>( _ctx, [&] { return _ctx->makeBezier(x, y, kRotoBezierBaseName, time, /*isOpenBezier=*/ false, /*selectItem=*/ false); } );
}

BezierCurve*
Roto::createOpenBezier(double x,
                       double y,
                       double time)
{
    if ( raiseIfNotMainThread("Roto.createOpenBezier()") ) {
        return {};
    }
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    return newShape<BezierCurve>( _ctx, [&] { return _ctx->makeBezier(x, y, kRotoOpenBezierBaseName, time, /*isOpenBezier=*/ true, /*selectItem=*/ false); } );
}

BezierCurve*
Roto::createEllipse(double x,
                    double y,
                    double diameter,
                    bool fromCenter,
                    double time)
{
    if ( raiseIfNotMainThread("Roto.createEllipse()") ) {
        return {};
    }
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    return newShape<BezierCurve>( _ctx, [&] { return _ctx->makeEllipse(x, y, diameter, fromCenter, time, /*selectItem=*/ false); } );
}

BezierCurve*
Roto::createRectangle(double x,
                      double y,
                      double size,
                      double time)
{
    if ( raiseIfNotMainThread("Roto.createRectangle()") ) {
        return {};
    }
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    return newShape<BezierCurve>( _ctx, [&] { return _ctx->makeSquare(x, y, size, time, /*selectItem=*/ false); } );
}

// The base of the script name of a new stroke of type, as in the viewer (RotoPaintInteract::makeStroke())
static const char*
strokeBaseName(RotoStrokeType type)
{
    switch (type) {
    case eRotoStrokeTypeSolid:
        break;
    case eRotoStrokeTypeEraser:
        return kRotoPaintEraserBaseName;
    case eRotoStrokeTypeClone:
        return kRotoPaintCloneBaseName;
    case eRotoStrokeTypeReveal:
        return kRotoPaintRevealBaseName;
    case eRotoStrokeTypeBlur:
        return kRotoPaintBlurBaseName;
    case eRotoStrokeTypeSharpen:
        return kRotoPaintSharpenBaseName;
    case eRotoStrokeTypeSmear:
        return kRotoPaintSmearBaseName;
    case eRotoStrokeTypeDodge:
        return kRotoPaintDodgeBaseName;
    case eRotoStrokeTypeBurn:
        return kRotoPaintBurnBaseName;
    }

    return kRotoPaintBrushBaseName;
}

StrokeItem*
Roto::createStroke(RotoStrokeType type)
{
    if ( raiseIfNotMainThread("Roto.createStroke()") ) {
        return {};
    }
    if ( raiseIfContextDeleted(_ctx) ) {
        return {};
    }
    return newShape<StrokeItem>( _ctx, [&] { return _ctx->makeStroke(type, strokeBaseName(type), /*selectItem=*/ false); } );
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
