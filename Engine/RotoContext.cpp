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

#include "RotoContext.h"

#include <algorithm> // min, max
#include <sstream>
#include <locale>
#include <limits>
#include <cassert>
#include <stdexcept>
#include <cstdint>
#include <cmath> // exp, hypot
#include <cstring> // for std::memcpy, std::memset
#include <optional>
#include <set>
#include <sstream> // stringstream
#include <iterator> // prev, next
#include <utility> // pair

#include <QCoreApplication>
#include <QDateTime>
#include <QLineF>
#include <QDebug>
#include <QTimer>

//#define ROTO_RENDER_TRIANGLES_ONLY

#include "libtess.h"

#include "Engine/RotoContextPrivate.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // pythonGetAttr
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/CoonsRegularization.h"
#include "Engine/FeatherPoint.h"
#include "Engine/Format.h"
#include "Engine/Hash64.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/MemoryInfo.h" // printAsRAM
#include "Engine/NodeSerialization.h"
#include "Engine/OutputSchedulerThread.h" // RenderEngine
#include "Engine/Interpolation.h"
#include "Engine/Project.h"
#include "Engine/RenderStats.h"
#include "Engine/RotoContextSerialization.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoPaint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/ViewerInstance.h"
#include "Engine/ViewIdx.h"

#define kMergeOFXParamOperation "operation"
#define kMergeOFXParamInvertMask "maskInvert"

#define kBlurCImgParamSize "size"
#define kTimeOffsetParamOffset "timeOffset"
#define kFrameHoldParamFirstFrame "firstFrame"

#define kTransformParamTranslate "translate"
#define kTransformParamRotate "rotate"
#define kTransformParamScale "scale"
#define kTransformParamUniform "uniform"
#define kTransformParamSkewX "skewX"
#define kTransformParamSkewY "skewY"
#define kTransformParamSkewOrder "skewOrder"
#define kTransformParamCenter "center"
#define kTransformParamFilter "filter"
#define kTransformParamResetCenter "resetCenter"
#define kTransformParamBlackOutside "black_outside"

//This will enable correct evaluation of beziers
//#define ROTO_USE_MESH_PATTERN_ONLY

// The number of pressure levels is 256 on an old Wacom Graphire 4, and 512 on an entry-level Wacom Bamboo
// 512 should be OK, see:
// http://www.davidrevoy.com/article182/calibrating-wacom-stylus-pressure-on-krita
#define ROTO_PRESSURE_LEVELS 512

#ifndef M_PI
#define M_PI        3.14159265358979323846264338327950288   /* pi             */
#endif

NATRON_NAMESPACE_ENTER

////////////////////////////////////RotoContext////////////////////////////////////

namespace {
// The names of the parameters of a shape or a stroke: those that RotoDrawableItemPrivate makes, the same for both
// (its argument, whether the item is a stroke, only changes a default value), read once per process
std::set<std::string>
knobNamesOfAnItem()
{
    const RotoDrawableItemPrivate item(false);
    std::set<std::string> names;
    for (const KnobIPtr& k : item.knobs) {
        names.insert( k->getName() );
    }

    return names;
}

const std::set<std::string>&
itemKnobNames()
{
    static const std::set<std::string> names = knobNamesOfAnItem();

    return names;
}
} // anonymous namespace


RotoContext::RotoContext(const NodePtr& node)
    : _imp( new RotoContextPrivate(node) )
{
    // The node's parameters that the selected items follow (getNodeKnobFollowedBy(): the first of each name in
    // _imp->knobs that an item has) only show the expression of the selected item, and give the one set on them to the
    // selected items, where each is evaluated with its item (onNodeKnobExpressionChanged()): they compile, evaluate,
    // save and report none themselves. The others (the buttons, the pressure separator, Interactive, the motion blur
    // of the node) keep their own expressions.
    {
        const std::set<std::string>& itemNames = itemKnobNames();
        std::set<std::string> flagged;
        for (std::list<KnobIWPtr>::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
            KnobHelper* k = dynamic_cast<KnobHelper*>( it->lock().get() );
            if ( k && itemNames.count( k->getName() ) && flagged.insert( k->getName() ).second ) {
                k->setExpressionsShownOnly(true);
            }
        }
    }
    QObject::connect( _imp->lifeTime.lock()->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)), this, SLOT(onLifeTimeKnobValueChanged(ViewSpec,int,int)) );
    // the edits of the parameters of the node, which set the selected items (see onNodeKnobEdited())
    for (std::list<KnobIWPtr>::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        KnobIPtr k = it->lock();
        KnobSignalSlotHandler* handler = k ? k->getSignalSlotHandler().get() : NULL;
        if (!handler) {
            continue;
        }
        QObject::connect( handler, SIGNAL(valueChanged(ViewSpec,int,int)), this, SLOT(onNodeKnobValueChanged(ViewSpec,int,int)) );
        QObject::connect( handler, SIGNAL(keyFrameSet(double,ViewSpec,int,int,bool)), this, SLOT(onNodeKnobEdited()) );
        QObject::connect( handler, SIGNAL(keyFrameRemoved(double,ViewSpec,int,int)), this, SLOT(onNodeKnobEdited()) );
        QObject::connect( handler, SIGNAL(keyFrameMoved(ViewSpec,int,double,double)), this, SLOT(onNodeKnobEdited()) );
        QObject::connect( handler, SIGNAL(animationRemoved(ViewSpec,int)), this, SLOT(onNodeKnobEdited()) );
        QObject::connect( handler, SIGNAL(derivativeMoved(double,ViewSpec,int)), this, SLOT(onNodeKnobEdited()) );
        QObject::connect( handler, SIGNAL(keyFrameInterpolationChanged(double,ViewSpec,int)), this, SLOT(onNodeKnobEdited()) );
        QObject::connect( handler, SIGNAL(expressionChanged(int)), this, SLOT(onNodeKnobExpressionChanged(int)) );
    }
}


// make_shared enabler (because make_shared needs access to the private constructor)
// see https://stackoverflow.com/a/20961251/2607517
struct RotoContext::MakeSharedEnabler: public RotoContext
{
    MakeSharedEnabler(const NodePtr& node) : RotoContext(node) {
    }
};


RotoContextPtr
RotoContext::create(const NodePtr& node)
{
    return std::make_shared<RotoContext::MakeSharedEnabler>(node);
}

bool
RotoContext::isRotoPaint() const
{
    return _imp->isPaintNode;
}

void
RotoContext::setWhileCreatingPaintStrokeOnMergeNodes(bool b)
{
    getNode()->setWhileCreatingPaintStroke(b);
    QMutexLocker k(&_imp->rotoContextMutex);
    for (NodesList::iterator it = _imp->globalMergeNodes.begin(); it != _imp->globalMergeNodes.end(); ++it) {
        (*it)->setWhileCreatingPaintStroke(b);
    }
}

NodePtr
RotoContext::getRotoPaintBottomMergeNode() const
{
    std::list<RotoDrawableItemPtr> items = getCurvesByRenderOrder(false /*onlyActiveItems*/);

    if ( items.empty() ) {
        return NodePtr();
    }

    int bop;
    if ( isRotoPaintTreeConcatenatableInternal(items, &bop) ) {
        QMutexLocker k(&_imp->rotoContextMutex);
        if ( !_imp->globalMergeNodes.empty() ) {
            return _imp->globalMergeNodes.front();
        }
    }

    const RotoDrawableItemPtr& firstStrokeItem = items.back();
    assert(firstStrokeItem);
    NodePtr bottomMerge = firstStrokeItem->getMergeNode();
    assert(bottomMerge);

    return bottomMerge;
}

void
RotoContext::getRotoPaintTreeNodes(NodesList* nodes) const
{
    std::list<RotoDrawableItemPtr> items = getCurvesByRenderOrder(false);

    for (std::list<RotoDrawableItemPtr>::iterator it = items.begin(); it != items.end(); ++it) {
        NodePtr effectNode = (*it)->getEffectNode();
        NodePtr mergeNode = (*it)->getMergeNode();
        NodePtr timeOffsetNode = (*it)->getTimeOffsetNode();
        NodePtr frameHoldNode = (*it)->getFrameHoldNode();
        if (effectNode) {
            nodes->push_back(effectNode);
        }
        const std::vector<NodePtr> blendNodes = (*it)->getBlendNodes();
        nodes->insert( nodes->end(), blendNodes.begin(), blendNodes.end() );
        if (mergeNode) {
            nodes->push_back(mergeNode);
        }
        if (timeOffsetNode) {
            nodes->push_back(timeOffsetNode);
        }
        if (frameHoldNode) {
            nodes->push_back(frameHoldNode);
        }
    }

    QMutexLocker k(&_imp->rotoContextMutex);
    for (NodesList::const_iterator it = _imp->globalMergeNodes.begin(); it != _imp->globalMergeNodes.end(); ++it) {
        nodes->push_back(*it);
    }
    // it gets the render args of the frame, whose time it holds the Bg at, like the other nodes of the tree
    if (_imp->backgroundHoldNode) {
        nodes->push_back(_imp->backgroundHoldNode);
    }
}

RotoMotionBlurModeEnum
RotoContext::getMotionBlurMode() const
{
    KnobChoicePtr mode = _imp->motionBlurModeKnob.lock();

    return ( mode && (mode->getValue() == static_cast<int>(eRotoMotionBlurModeGlobal) ) ) ? eRotoMotionBlurModeGlobal : eRotoMotionBlurModePerShape;
}

std::vector<double>
RotoContext::getGlobalMotionBlurSampleTimes(double time) const
{
    if (getMotionBlurMode() != eRotoMotionBlurModeGlobal) {
        return std::vector<double>(1, time);
    }
    KnobDoublePtr samples = _imp->globalMotionBlurKnob.lock();
    KnobDoublePtr shutter = _imp->globalShutterKnob.lock();
    KnobChoicePtr offset = _imp->globalShutterOffsetKnob.lock();
    KnobDoublePtr customOffset = _imp->globalCustomOffsetKnob.lock();
    if (!samples || !shutter || !offset || !customOffset) {
        return std::vector<double>(1, time);
    }

    return rotoMotionBlurSampleTimes( time, samples->getValueAtTime(time), shutter->getValueAtTime(time),
                                      static_cast<RotoMotionBlurShutterOffsetEnum>( offset->getValueAtTime(time) ),
                                      customOffset->getValueAtTime(time) );
}

NodePtr
RotoContext::getBackgroundHoldNode() const
{
    QMutexLocker k(&_imp->rotoContextMutex);

    return _imp->backgroundHoldNode;
}

NodePtr
RotoContext::getTreeBackgroundNode() const
{
    NodePtr input = getNode()->getInput(0);
    NodePtr hold = getBackgroundHoldNode();

    // connected to the Bg by refreshRotoPaintTree() in the Global mode only
    if ( input && hold && (getMotionBlurMode() == eRotoMotionBlurModeGlobal) && (hold->getInput(0) == input) ) {
        return hold;
    }

    return input;
}

void
RotoContext::refreshMotionBlurModeKnobs()
{
    const bool global = getMotionBlurMode() == eRotoMotionBlurModeGlobal;
    const KnobIPtr knobs[] = {
        _imp->globalMotionBlurKnob.lock(), _imp->globalShutterKnob.lock(), _imp->globalShutterOffsetKnob.lock(),
        _imp->globalCustomOffsetKnob.lock()
    };
    for (const KnobIPtr& knob : knobs) {
        if (knob) {
            knob->setAllDimensionsEnabled(global);
        }
    }
}

void
RotoContext::onMotionBlurModeChanged()
{
    refreshMotionBlurModeKnobs();
    // the masks and the boxes of the shapes ignore their own motion blur in the Global mode
    // (Bezier::getMotionBlurSampleTimes()): their cached masks and regions of definition are not used again
    for (const RotoDrawableItemPtr& item : getCurvesByRenderOrder(false /*onlyActivated*/)) {
        item->incrementNodesAge();
    }
    // the Bg goes through the RenderTimeHold node in the Global mode only
    refreshRotoPaintTree();
}

///Must be done here because at the time of the constructor, the shared_ptr doesn't exist yet but
///addLayer() needs it to get a shared ptr to this
void
RotoContext::createBaseLayer()
{
    ////Add the base layer
    RotoLayerPtr base = addLayerInternal(false);

    deselect(base, RotoItem::eSelectionReasonOther);
}

RotoContext::~RotoContext()
{
}

RotoLayerPtr
RotoContext::getOrCreateBaseLayer()
{
    QMutexLocker k(&_imp->rotoContextMutex);

    if ( _imp->layers.empty() ) {
        k.unlock();
        addLayer();
        k.relock();
    }
    assert( !_imp->layers.empty() );

    return _imp->layers.front();
}

RotoLayerPtr
RotoContext::addLayerInternal(bool declarePython)
{
    RotoContextPtr this_shared = shared_from_this();

    assert(this_shared);

    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    RotoLayerPtr item;
    std::string name = generateUniqueName(kRotoLayerBaseName);
    int indexInLayer = -1;
    {
        RotoLayerPtr deepestLayer;
        RotoLayerPtr parentLayer;
        {
            QMutexLocker l(&_imp->rotoContextMutex);
            deepestLayer = _imp->findDeepestSelectedLayer();

            if (!deepestLayer) {
                ///find out if there's a base layer, if so add to the base layer,
                ///otherwise create the base layer
                for (std::list<RotoLayerPtr>::iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
                    int hierarchy = (*it)->getHierarchyLevel();
                    if (hierarchy == 0) {
                        parentLayer = *it;
                        break;
                    }
                }
            } else {
                parentLayer = deepestLayer;
            }
        }

        item.reset( new RotoLayer( this_shared, name, RotoLayerPtr() ) );
        if (parentLayer) {
            parentLayer->addItem(item, declarePython);
            indexInLayer = parentLayer->getItems().size() - 1;
        }

        QMutexLocker l(&_imp->rotoContextMutex);

        _imp->layers.push_back(item);

        _imp->lastInsertedItem = item;
    }
    Q_EMIT itemInserted(indexInLayer, RotoItem::eSelectionReasonOther);


    clearSelection(RotoItem::eSelectionReasonOther);
    select(item, RotoItem::eSelectionReasonOther);

    return item;
} // RotoContext::addLayerInternal

RotoLayerPtr
RotoContext::addLayer()
{
    return addLayerInternal(true);
} // addLayer

void
RotoContext::addLayer(const RotoLayerPtr & layer)
{
    // the render threads read the layers (getMaskRegionOfDefinition())
    QMutexLocker l(&_imp->rotoContextMutex);
    std::list<RotoLayerPtr>::iterator it = std::find(_imp->layers.begin(), _imp->layers.end(), layer);

    if ( it == _imp->layers.end() ) {
        _imp->layers.push_back(layer);
    }
}

RotoItemPtr
RotoContext::makeItemCopy(const RotoItemPtr& item,
                          const std::string& name,
                          const RotoLayerPtr& parent)
{
    const RotoContextPtr context = item ? item->getContext() : RotoContextPtr();

    if (!context) {
        return RotoItemPtr();
    }
    // made without a parent: the nodes connect to the items below the copy in its layer (findPreviousInHierarchy()),
    // which it is not in yet
    RotoItemPtr copy;
    if ( const BezierPtr bezier = std::dynamic_pointer_cast<Bezier>(item) ) {
        const BezierPtr b( new Bezier( context, name, RotoLayerPtr(), bezier->isOpenBezier() ) );
        b->createNodes();
        copy = b;
    } else if ( const RotoStrokeItemPtr stroke = std::dynamic_pointer_cast<RotoStrokeItem>(item) ) {
        const RotoStrokeItemPtr s( new RotoStrokeItem( stroke->getBrushType(), context, name, RotoLayerPtr() ) );
        s->createNodes();
        copy = s;
    } else if ( std::dynamic_pointer_cast<RotoLayer>(item) ) {
        copy.reset( new RotoLayer( context, name, RotoLayerPtr() ) );
    } else {
        return RotoItemPtr();
    }
    copy->clone( item.get() );
    // clone() gives the copy the name, the label and the parent of item
    if ( name != item->getScriptName() ) {
        copy->setScriptName(name);
        copy->setLabel(name);
    }
    if (parent) {
        copy->setParentLayer(parent);
    }

    return copy;
}

bool
RotoContext::isOnlyItemNamed(const RotoItem* item,
                             const std::string& name) const
{
    bool found = false;
    QMutexLocker l(&_imp->rotoContextMutex);

    // _imp->layers has every layer, those in other layers too
    for (const RotoLayerPtr& layer : _imp->layers) {
        if (layer->getScriptName() == name) {
            if (layer.get() != item) {
                return false;
            }
            found = true;
        }
        for (const RotoItemPtr& child : layer->getItems()) {
            if ( !std::dynamic_pointer_cast<RotoLayer>(child) && (child->getScriptName() == name) ) {
                if (child.get() != item) {
                    return false;
                }
                found = true;
            }
        }
    }

    return found;
}

std::string
RotoContext::getItemCopyName(const RotoItemPtr& item,
                             std::set<std::string>* given) const
{
    // the name as RotoItem::setScriptName() makes it (a space would become '_')
    std::string name = item->getScriptName() + "_copy";

    for (int i = 1; getItemByName(name) || ( given && given->count(name) ); ++i) {
        std::stringstream ss;
        ss << item->getScriptName() << "_copy_" << i;
        name = ss.str();
    }
    if (given) {
        given->insert(name);
    }

    return name;
}

void
RotoContext::setItemCopyNames(const RotoItemPtr& copy,
                              std::set<std::string>* given) const
{
    copy->setScriptName( getItemCopyName(copy, given) );
    if ( const RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(copy) ) {
        for (const RotoItemPtr& item : isLayer->getItems_mt_safe()) {
            setItemCopyNames(item, given);
        }
    }
}

RotoItemPtr
RotoContext::getLastInsertedItem() const
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->lastInsertedItem;
}

#ifdef NATRON_ROTO_INVERTIBLE
KnobBoolPtr
RotoContext::getInvertedKnob() const
{
    return _imp->inverted.lock();
}

#endif

KnobColorPtr
RotoContext::getColorKnob() const
{
    return _imp->colorKnob.lock();
}

void
RotoContext::setAutoKeyingEnabled(bool enabled)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->autoKeying = enabled;
}

bool
RotoContext::isAutoKeyingEnabled() const
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->autoKeying;
}

void
RotoContext::setFeatherLinkEnabled(bool enabled)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->featherLink = enabled;
}

bool
RotoContext::isFeatherLinkEnabled() const
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->featherLink;
}

void
RotoContext::setRippleEditEnabled(bool enabled)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->rippleEdit = enabled;
}

bool
RotoContext::isRippleEditEnabled() const
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->rippleEdit;
}

NodePtr
RotoContext::getNode() const
{
    return _imp->node.lock();
}

int
RotoContext::getTimelineCurrentTime() const
{
    return getNode()->getApp()->getTimeLine()->currentFrame();
}

std::string
RotoContext::generateUniqueName(const std::string& baseName)
{
    int no = 1;
    bool foundItem;
    std::string name;

    do {
        std::stringstream ss;
        ss << baseName;
        ss << no;
        name = ss.str();
        if ( getItemByName(name) ) {
            foundItem = true;
        } else {
            foundItem = false;
        }
        ++no;
    } while (foundItem);

    return name;
}

BezierPtr
RotoContext::makeBezier(double x,
                        double y,
                        const std::string & baseName,
                        double time,
                        bool isOpenBezier,
                        bool selectItem)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    RotoLayerPtr parentLayer;
    RotoContextPtr this_shared = std::dynamic_pointer_cast<RotoContext>( shared_from_this() );
    assert(this_shared);
    std::string name = generateUniqueName(baseName);

    {
        QMutexLocker l(&_imp->rotoContextMutex);
        RotoLayerPtr deepestLayer = _imp->findDeepestSelectedLayer();


        if (!deepestLayer) {
            ///if there is no base layer, create one
            if ( _imp->layers.empty() ) {
                l.unlock();
                addLayer();
                l.relock();
            }
            parentLayer = _imp->layers.front();
        } else {
            parentLayer = deepestLayer;
        }
    }
    assert(parentLayer);
    BezierPtr curve( new Bezier(this_shared, name, RotoLayerPtr(), isOpenBezier) );
    curve->createNodes();

    int indexInLayer = -1;
    if (parentLayer) {
        indexInLayer = 0;
        parentLayer->insertItem(curve, 0);
    }
    _imp->lastInsertedItem = curve;

    Q_EMIT itemInserted(indexInLayer, RotoItem::eSelectionReasonOther);


    if (selectItem) {
        clearSelection(RotoItem::eSelectionReasonOther);
        select(curve, RotoItem::eSelectionReasonOther);
    }

    if ( isAutoKeyingEnabled() ) {
        curve->setKeyframe( getTimelineCurrentTime() );
    }
    curve->addControlPoint(x, y, time);

    return curve;
} // makeBezier

RotoStrokeItemPtr
RotoContext::makeStroke(RotoStrokeType type,
                        const std::string& baseName,
                        bool selectItem)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    RotoLayerPtr parentLayer;
    RotoContextPtr this_shared = std::dynamic_pointer_cast<RotoContext>( shared_from_this() );
    assert(this_shared);
    std::string name = generateUniqueName(baseName);

    {
        QMutexLocker l(&_imp->rotoContextMutex);
        ++_imp->age; // increase age

        RotoLayerPtr deepestLayer = _imp->findDeepestSelectedLayer();


        if (!deepestLayer) {
            ///if there is no base layer, create one
            if ( _imp->layers.empty() ) {
                l.unlock();
                addLayer();
                l.relock();
            }
            parentLayer = _imp->layers.front();
        } else {
            parentLayer = deepestLayer;
        }
    }
    assert(parentLayer);
    RotoStrokeItemPtr curve( new RotoStrokeItem( type, this_shared, name, RotoLayerPtr() ) );
    // Its nodes first, as makeBezier() and the paint brush do: inserting it rebuilds the RotoPaint tree
    // (RotoLayer::insertItem()), which uses them, and if a plug-in is missing (createNodes() throws), there is
    // no stroke without nodes in the layer.
    curve->createNodes();
    curve->setNewStrokeDefaults();
    int indexInLayer = -1;
    if (parentLayer) {
        indexInLayer = 0;
        parentLayer->insertItem(curve, 0);
    }

    _imp->lastInsertedItem = curve;

    Q_EMIT itemInserted(indexInLayer, RotoItem::eSelectionReasonOther);

    if (selectItem) {
        clearSelection(RotoItem::eSelectionReasonOther);
        select(curve, RotoItem::eSelectionReasonOther);
    }

    return curve;
}

BezierPtr
RotoContext::makeEllipse(double x,
                         double y,
                         double diameter,
                         bool fromCenter,
                         double time,
                         bool selectItem)
{
    const double half = diameter / 2.;
    // the centre (otherwise, (x, y) is the top-left corner of the enclosing square, y up)
    const double centerX = fromCenter ? x : x + half;
    const double centerY = fromCenter ? y : y - half;
    BezierPtr curve = makeBezier(centerX, centerY - half, kRotoEllipseBaseName, time, false, selectItem);

    curve->addControlPoint(centerX + half, centerY, time);
    curve->addControlPoint(centerX, centerY + half, time);
    curve->addControlPoint(centerX - half, centerY, time);

    // the tangents of a circle, as the ellipse tool of the viewer sets them; they were at half the radius, up to 2.8 %
    // inside the circle (#2415)
    setEllipseTangents(curve, time, false);
    curve->setCurveFinished(true);

    return curve;
}

void
RotoContext::setEllipseTangents(const BezierPtr& curve,
                                double time,
                                bool useGuiCurves)
{
    BezierCPPtr top = curve->getControlPointAtIndex(0);
    BezierCPPtr right = curve->getControlPointAtIndex(1);
    BezierCPPtr bottom = curve->getControlPointAtIndex(2);
    BezierCPPtr left = curve->getControlPointAtIndex(3);
    double topX, topY, rightX, rightY, btmX, btmY, leftX, leftY;

    top->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &topX, &topY);
    right->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &rightX, &rightY);
    bottom->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &btmX, &btmY);
    left->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &leftX, &leftY);

    // The bezier control points of a quarter of the unit circle: P_0 = (0,1), P_1 = (c,1), P_2 = (1,c), P_3 = (1,0)
    const double c = kRotoEllipseTangentRatio;
    curve->setLeftBezierPoint(0, time,  topX + (leftX  - topX) * c, topY);
    curve->setRightBezierPoint(0, time, topX + (rightX - topX) * c, topY);

    curve->setLeftBezierPoint(1, time,  rightX, rightY + (topY - rightY) * c);
    curve->setRightBezierPoint(1, time, rightX, rightY + (btmY - rightY) * c);

    curve->setLeftBezierPoint(2, time,  btmX + (rightX - btmX) * c, btmY);
    curve->setRightBezierPoint(2, time, btmX + (leftX  - btmX) * c, btmY);

    curve->setLeftBezierPoint(3, time,  leftX, leftY + (btmY - leftY) * c);
    curve->setRightBezierPoint(3, time, leftX, leftY + (topY - leftY) * c);
}

BezierPtr
RotoContext::makeSquare(double x,
                        double y,
                        double initialSize,
                        double time,
                        bool selectItem)
{
    BezierPtr curve = makeBezier(x, y, kRotoRectangleBaseName, time, false, selectItem);

    curve->addControlPoint(x + initialSize, y, time);
    curve->addControlPoint(x + initialSize, y - initialSize, time);
    curve->addControlPoint(x, y - initialSize, time);
    curve->setCurveFinished(true);

    return curve;
}

void
RotoContext::removeItemRecursively(const RotoItemPtr& item,
                                   RotoItem::SelectionReasonEnum reason)
{
    RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(item);
    RotoItemPtr foundSelected;

    {
        QMutexLocker l(&_imp->rotoContextMutex);
        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            if (*it == item) {
                foundSelected = *it;
                break;
            }
        }
    }

    if (foundSelected) {
        deselectInternal(foundSelected);
    }
    // the functions of its expressions hold the item (a removed item's are compiled again if it comes back, addItem())
    uninstallItemExpressions(item);

    if (isLayer) {
        const RotoItems & items = isLayer->getItems();
        for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
            removeItemRecursively(*it, reason);
        }
        QMutexLocker l(&_imp->rotoContextMutex);

        for (std::list<RotoLayerPtr>::iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
            if (*it == isLayer) {
                _imp->layers.erase(it);
                break;
            }
        }
    }
    {
        // Nor is it the last item inserted or locked any longer: the context kept it alive, with its parameters and
        // internal nodes, until another item was inserted or locked (the undo commands keep the items they remove).
        // Those are read only by the handlers of itemInserted() and itemLockedChanged(), which have already run.
        QMutexLocker l(&_imp->rotoContextMutex);
        if (_imp->lastInsertedItem == item) {
            _imp->lastInsertedItem.reset();
        }
        if (_imp->lastLockedItem == item) {
            _imp->lastLockedItem.reset();
        }
    }
    Q_EMIT itemRemoved(item, (int)reason);
}

void
RotoContext::removeItem(const RotoItemPtr& item,
                        RotoItem::SelectionReasonEnum reason)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    RotoLayerPtr layer = item->getParentLayer();
    if (layer) {
        layer->removeItem(item);
    }

    removeItemRecursively(item, reason);

    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::addItem(const RotoLayerPtr& layer,
                     int indexInLayer,
                     const RotoItemPtr & item,
                     RotoItem::SelectionReasonEnum reason)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    {
        if (layer) {
            layer->insertItem(item, indexInLayer);
        }

        // the layer and the layers in it (removeItemRecursively() removes them all, e.g. on the undo of a paste)
        std::list<RotoLayerPtr> addedLayers;
        if ( RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(item) ) {
            addedLayers.push_back(isLayer);
        }
        for (std::list<RotoLayerPtr>::iterator it = addedLayers.begin(); it != addedLayers.end(); ++it) {
            const RotoItems children = (*it)->getItems_mt_safe();
            for (RotoItems::const_iterator c = children.begin(); c != children.end(); ++c) {
                if ( RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*c) ) {
                    addedLayers.push_back(isLayer);
                }
            }
        }
        QMutexLocker l(&_imp->rotoContextMutex);
        for (const RotoLayerPtr& added : addedLayers) {
            if ( std::find(_imp->layers.begin(), _imp->layers.end(), added) == _imp->layers.end() ) {
                _imp->layers.push_back(added);
            }
        }
        _imp->lastInsertedItem = item;
    }
    // the expressions of the item and of those in it, compiled with the item in its context (thisItem): a copy
    // (duplicate, paste) was compiled with the name of the original, and a removed item's were removed
    recompileExpressionsRecursive(item);
    Q_EMIT itemInserted(indexInLayer, reason);
}

std::list<RotoLayerPtr>
RotoContext::getLayers() const
{
    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->layers;
}

BezierPtr
RotoContext::isNearbyBezier(double x,
                            double y,
                            double acceptance,
                            int* index,
                            double* t,
                            bool* feather) const
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    // with nothing nearby, the outputs are defined too (onOverlayPenMotion() reads *feather either way)
    *index = -1;
    *t = 0.;
    *feather = false;

    QMutexLocker l(&_imp->rotoContextMutex);
    // each curve with its own hit: isPointOnCurve() sets the feather flag of the curve it tests, so the flag
    // returned is the one of the curve returned, not of the last curve tested
    struct NearbyBezier
    {
        BezierPtr bezier;
        int index;
        double t;
        bool feather;
    };
    std::list<NearbyBezier> nearbyBeziers;
    for (std::list<RotoLayerPtr>::const_iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
        const RotoItems & items = (*it)->getItems();
        for (RotoItems::const_iterator it2 = items.begin(); it2 != items.end(); ++it2) {
            BezierPtr b = std::dynamic_pointer_cast<Bezier>(*it2);
            if ( b && !b->isLockedRecursive() ) {
                double param = 0.;
                bool isFeather = false;
                int i = b->isPointOnCurve(x, y, acceptance, &param, &isFeather);
                if (i != -1) {
                    const NearbyBezier nearby = { b, i, param, isFeather };
                    nearbyBeziers.push_back(nearby);
                }
            }
        }
    }

    // the first selected curve, else the first curve
    std::list<NearbyBezier>::const_iterator found = nearbyBeziers.end();
    for (std::list<NearbyBezier>::const_iterator it = nearbyBeziers.begin(); it != nearbyBeziers.end(); ++it) {
        bool foundSelected = false;
        for (std::list<RotoItemPtr>::iterator it2 = _imp->selectedItems.begin(); it2 != _imp->selectedItems.end(); ++it2) {
            if ( it2->get() == it->bezier.get() ) {
                foundSelected = true;
                break;
            }
        }
        if (foundSelected) {
            found = it;
            break;
        } else if ( found == nearbyBeziers.end() ) {
            found = it;
        }
    }
    if ( found != nearbyBeziers.end() ) {
        *index = found->index;
        *t = found->t;
        *feather = found->feather;

        return found->bezier;
    }

    return BezierPtr();
}

void
RotoContext::onLifeTimeKnobValueChanged(ViewSpec view,
                                        int /*dim*/,
                                        int reason)
{
    if ( (ValueChangedReasonEnum)reason != eValueChangedReasonUserEdited ) {
        return;
    }
    int lifetime_i = _imp->lifeTime.lock()->getValue();
    _imp->activated.lock()->setSecret(lifetime_i != 4);
    KnobIntPtr frame = _imp->lifeTimeFrame.lock();
    frame->setSecret(lifetime_i == 4 || lifetime_i == 0);
    if (lifetime_i != 4) {
        frame->setValue(getTimelineCurrentTime(), view);
    }
}

void
RotoContext::onAutoKeyingChanged(bool enabled)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->autoKeying = enabled;
}

void
RotoContext::onFeatherLinkChanged(bool enabled)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->featherLink = enabled;
}

void
RotoContext::onRippleEditChanged(bool enabled)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->rippleEdit = enabled;
}

void
RotoContext::getItemsRegionOfDefinition(const std::list<RotoItemPtr>& items,
                                        double time,
                                        double frame,
                                        ViewIdx /*view*/,
                                        RectD* rod) const
{
    NodePtr activeRotoPaintNode;
    RotoStrokeItemPtr activeStroke;
    bool isDrawing = false;
    getNode()->getApp()->getActiveRotoDrawingStroke(&activeRotoPaintNode, &activeStroke, &isDrawing);
    if (!isDrawing) {
        activeStroke.reset();
    }

    // No lock: items is a copy, and the parameters of the items, which an expression may give, are read with the
    // Roto locks released (CP.22: Python takes the GIL, and a script that holds it may call the Roto context).
    // The box of a motion-blurred shape covers its shutter (Bezier::getBoundingBox()).
    bool first = true;
    RectD bbox;
    for (std::list<RotoItemPtr>::const_iterator it2 = items.begin(); it2 != items.end(); ++it2) {
        Bezier* isBezier = dynamic_cast<Bezier*>( it2->get() );
        RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( it2->get() );
        if (isBezier && !isStroke) {
            if ( isBezier->isActivatedAtFrame(frame)  && (isBezier->getControlPointsCount() > 1) ) {
                // an inverted shape covers the format (renderMaskFromStroke())
                RectD splineRoD = isBezier->getInverted(time) ? getInvertedShapesRegion() : isBezier->getBoundingBox(time);
                if ( splineRoD.isNull() ) {
                    continue;
                }

                if (first) {
                    first = false;
                    bbox = splineRoD;
                } else {
                    bbox.merge(splineRoD);
                }
            }
        } else if (isStroke) {
            RectD strokeRod;
            if ( isStroke->isActivatedAtFrame(frame) ) {
                if ( isStroke == activeStroke.get() ) {
                    strokeRod = isStroke->getMergeNode()->getPaintStrokeRoD_duringPainting();
                } else {
                    strokeRod = isStroke->getBoundingBox(frame);
                }
                if ( strokeRod.isNull() ) {
                    // e.g. a stroke without points: merging it would add the origin (#2144)
                    continue;
                }
                if (first) {
                    first = false;
                    bbox = strokeRod;
                } else {
                    bbox.merge(strokeRod);
                }
            }
        }
    }
    if ( bbox.isNull() ) {
        rod->clear();
    } else {
        *rod = bbox;
    }
} // RotoContext::getItemsRegionOfDefinition

RectD
RotoContext::getInvertedShapesRegion() const
{
    // the format of the node: the Bg's, or the Output Format without a Bg
    const RotoPaint* rotoPaint = dynamic_cast<const RotoPaint*>( getNode()->getEffectInstance().get() );

    return rotoPaint ? rotoPaint->getFormatRegion() : RectD();
}

void
RotoContext::onFormatRegionChanged()
{
    for (const RotoDrawableItemPtr& item : getCurvesByRenderOrder(false /*onlyActivated*/)) {
        item->incrementNodesAge();
    }
}

void
RotoContext::getMaskRegionOfDefinition(double time,
                                       ViewIdx view,
                                       RectD* rod) // rod is in canonical coordinates
const
{
    std::list<RotoItemPtr> allItems;
    {
        QMutexLocker l(&_imp->rotoContextMutex);

        for (std::list<RotoLayerPtr>::const_iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
            RotoItems items = (*it)->getItems_mt_safe();
            for (RotoItems::iterator it2 = items.begin(); it2 != items.end(); ++it2) {
                allItems.push_back(*it2);
            }
        }
    }

    // in the Global mode of the motion blur, the items at every time the tree is rendered at (RotoPaint::render()),
    // their lifetime judged at the frame, also outside a render, where no render args give the frame
    // (RotoDrawableItem::getRenderFrame())
    rod->clear();
    for (double t : getGlobalMotionBlurSampleTimes(time)) {
        RectD atTime;
        getItemsRegionOfDefinition(allItems, t, time, view, &atTime);
        if ( atTime.isNull() ) {
            continue;
        }
        if ( rod->isNull() ) {
            *rod = atTime;
        } else {
            rod->merge(atTime);
        }
    }
}

bool
RotoContext::isRotoPaintTreeConcatenatableInternal(const std::list<RotoDrawableItemPtr>& items,
                                                   int* blendingMode)
{
    bool operatorSet = false;
    int comp_i = -1;

    for (std::list<RotoDrawableItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        KnobBoolPtr invertedKnob = (*it)->getInvertedKnob();
        if ( invertedKnob && (*it)->canBeInverted() && (invertedKnob->getValue() || invertedKnob->isAnimated(0)) ) {
            // an inverted shape: its own Merge, whose mask renderMaskFromStroke() inverts (the Inverted parameter of
            // a paint stroke or an open shape is ignored)
            return false;
        }
        int op = (*it)->getCompositingOperator();
        if ( rotoBlendsColor( (MergingFunctionEnum)op ) ) {
            // a blending mode is masked by each item (RotoDrawableItem::refreshNodesConnections())
            return false;
        }
        if ( (*it)->isOperatorAnimatedPerFrame() ) {
            // an animated operator (#2406): the Merge of the item has its keyframes, a Merge shared by the items would
            // have one operator. Concatenation is all or nothing: every item gets its own Merge.
            return false;
        }
        if (!operatorSet) {
            operatorSet = true;
            comp_i = op;
        } else {
            if (op != comp_i) {
                //2 items have a different compositing operator
                return false;
            }
        }
        RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( it->get() );
        if (!isStroke) {
            assert( dynamic_cast<Bezier*>( it->get() ) );
        } else {
            if (isStroke->getBrushType() != eRotoStrokeTypeSolid) {
                return false;
            }
        }
    }
    if (operatorSet) {
        *blendingMode = comp_i;

        return true;
    }

    return false;
}

bool
RotoContext::isRotoPaintTreeConcatenatable() const
{
    // Do not use only activated items when defining the shape of the RotoPaint tree otherwise we would have to adjust the tree at each frame.
    std::list<RotoDrawableItemPtr> items = getCurvesByRenderOrder(false /*onlyActivatedItems*/);
    int bop;

    return isRotoPaintTreeConcatenatableInternal(items, &bop);
}

bool
RotoContext::isEmpty() const
{
    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->layers.empty();
}

void
RotoContext::save(RotoContextSerialization* obj) const
{
    QMutexLocker l(&_imp->rotoContextMutex);

    obj->_autoKeying = _imp->autoKeying;
    obj->_featherLink = _imp->featherLink;
    obj->_rippleEdit = _imp->rippleEdit;

    if ( _imp->layers.empty() ) {
        // no base layer (it was deleted): an empty one, as a new node has (see NodeSerialization, #2540). The cast
        // only gives the temporary layer its context, which it keeps as a weak pointer: neither the layer nor its
        // save() modifies the context.
        const RotoLayer emptyBaseLayer( std::const_pointer_cast<RotoContext>( shared_from_this() ),
                                        std::string(kRotoLayerBaseName) + "1", RotoLayerPtr() );
        emptyBaseLayer.save(&obj->_baseLayer);
    } else {
        ///Serializing this layer will recursively serialize everything
        _imp->layers.front()->save( dynamic_cast<RotoItemSerialization*>(&obj->_baseLayer) );
    }

    ///the age of the context is not serialized as the images are wiped from the cache anyway

    ///Serialize the selection
    for (std::list<RotoItemPtr>::const_iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
        obj->_selectedItems.push_back( (*it)->getScriptName() );
    }
}

// A selected layer of a project of Natron 2.5, loaded as Natron 2.5 loaded it: its shapes are selected, also those of its
// layers, not the layer itself nor its strokes
static void
linkItemsKnobsRecursively(RotoContext* ctx,
                          const RotoLayerPtr & layer)
{
    const RotoItems & items = layer->getItems();

    for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);

        if (isBezier) {
            ctx->select(isBezier, RotoItem::eSelectionReasonOther);
        } else if (isLayer) {
            linkItemsKnobsRecursively(ctx, isLayer);
        }
    }
}

bool
RotoContext::isLoadingNatron25Items() const
{
    return _imp->loadingNatron25Items;
}

void
RotoContext::load(const RotoContextSerialization & obj,
                  bool savedByNatron25)
{
    assert( QThread::currentThread() == qApp->thread() );
    ///no need to lock here, when this is called the main-thread is the only active thread

    _imp->isCurrentlyLoading = true;
    _imp->loadingNatron25Items = savedByNatron25;
    _imp->autoKeying = obj._autoKeying;
    _imp->featherLink = obj._featherLink;
    _imp->rippleEdit = obj._rippleEdit;

    for (std::list<KnobIWPtr>::iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        it->lock()->setDefaultAllDimensionsEnabled(false);
    }

    assert( !_imp->layers.empty() );

    RotoLayerPtr baseLayer = _imp->layers.front();

    // The serialization replaces the current items: when presets are loaded on
    // an existing node (or that is undone), or when a PyPlug child made by its
    // script is restored from the project, remove the current items first
    // (they would otherwise be kept, and the loaded ones appended to them, #1247).
    // While _imp->isCurrentlyLoading is set, the Python attributes are removed
    // and declared without printing them in the Script Editor.
    {
        RotoItems oldItems = baseLayer->getItems();
        for (RotoItems::iterator it = oldItems.begin(); it != oldItems.end(); ++it) {
            removeItem(*it, RotoItem::eSelectionReasonOther);
        }
    }
    assert(_imp->layers.size() == 1);

    baseLayer->load(obj._baseLayer);

    // Tell the GUI (settings panel, curve editor) about the loaded items
    {
        const RotoItems newItems = baseLayer->getItems();
        int index = 0;
        for (RotoItems::const_iterator it = newItems.begin(); it != newItems.end(); ++it, ++index) {
            {
                QMutexLocker l(&_imp->rotoContextMutex);
                _imp->lastInsertedItem = *it;
            }
            Q_EMIT itemInserted(index, RotoItem::eSelectionReasonOther);
        }
    }

    for (std::list<std::string>::const_iterator it = obj._selectedItems.begin(); it != obj._selectedItems.end(); ++it) {
        RotoItemPtr item = getItemByName(*it);
        // the shapes and the strokes (a selected stroke was not selected again, #2455), and the layers, alone: the
        // selection is the one saved, in its order (the Roto panel saves the items of a layer that it selects with it)
        RotoDrawableItemPtr isDrawable = std::dynamic_pointer_cast<RotoDrawableItem>(item);
        RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(item);
        if (isDrawable) {
            select(isDrawable, RotoItem::eSelectionReasonOther);
        } else if (isLayer && savedByNatron25) {
            linkItemsKnobsRecursively(this, isLayer);
        } else if (isLayer) {
            selectAlone(isLayer, RotoItem::eSelectionReasonOther);
        }
    }
    // A node that is already created had its items declared to Python
    // (Node::declareRotoPythonField()): declare the loaded ones. When the node
    // is being created, Node::load() declares them after loading.
    if ( getNode()->isNodeCreated() ) {
        declarePythonFields();
    }

    _imp->isCurrentlyLoading = false;
    _imp->loadingNatron25Items = false;
    refreshRotoPaintTree();
}

void
RotoContext::select(const RotoItemPtr & b,
                    RotoItem::SelectionReasonEnum reason)
{
    selectInternal(b);
    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::selectAlone(const RotoItemPtr & item,
                         RotoItem::SelectionReasonEnum reason)
{
    selectInternal(item, true, false);
    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::selectFromLayer(const RotoItemPtr & b,
                    RotoItem::SelectionReasonEnum reason)
{
    selectInternal(b, false);
    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::select(const std::list<RotoDrawableItemPtr> & beziers,
                    RotoItem::SelectionReasonEnum reason)
{
    for (std::list<RotoDrawableItemPtr>::const_iterator it = beziers.begin(); it != beziers.end(); ++it) {
        selectInternal(*it);
    }

    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::select(const std::list<RotoItemPtr> & items,
                    RotoItem::SelectionReasonEnum reason)
{
    for (std::list<RotoItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        selectInternal(*it);
    }

    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::deselect(const RotoItemPtr & b,
                      RotoItem::SelectionReasonEnum reason)
{
    deselectInternal(b);

    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::deselect(const std::list<BezierPtr> & beziers,
                      RotoItem::SelectionReasonEnum reason)
{
    for (std::list<BezierPtr>::const_iterator it = beziers.begin(); it != beziers.end(); ++it) {
        deselectInternal(*it);
    }

    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::deselect(const std::list<RotoItemPtr> & items,
                      RotoItem::SelectionReasonEnum reason)
{
    for (std::list<RotoItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        deselectInternal(*it);
    }

    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

void
RotoContext::clearAndSelectPreviousItem(const RotoItemPtr& item,
                                        RotoItem::SelectionReasonEnum reason)
{
    clearSelection(reason);
    assert(item);
    RotoItemPtr prev = item->getPreviousItemInLayer();
    if (prev) {
        select(prev, reason);
    }
}

void
RotoContext::clearSelection(RotoItem::SelectionReasonEnum reason)
{
    bool empty;
    {
        QMutexLocker l(&_imp->rotoContextMutex);
        empty = _imp->selectedItems.empty();
    }

    while (!empty) {
        RotoItemPtr item;
        {
            QMutexLocker l(&_imp->rotoContextMutex);
            item = _imp->selectedItems.front();
        }
        deselectInternal(item);

        QMutexLocker l(&_imp->rotoContextMutex);
        empty = _imp->selectedItems.empty();
    }
    endNatron25ScriptRule();
    Q_EMIT selectionChanged( (int)reason );
}

namespace {
// Sets *counter while it exists (RotoContextPrivate::changingLinks).
class ChangingLinks
{
public:
    explicit ChangingLinks(int* counter)
        : _counter(counter)
    {
        ++*_counter;
    }

    ~ChangingLinks()
    {
        --*_counter;
    }

    ChangingLinks(const ChangingLinks&) = delete;
    ChangingLinks& operator=(const ChangingLinks&) = delete;

private:
    int* _counter;
};

// Whether the own (static) values of dimension of knobs a and b differ; *sameType whether they are of type T.
template <typename T>
bool
rawValuesDiffer(const KnobI& a,
                const KnobI& b,
                int dimension,
                bool* sameType)
{
    const Knob<T>* ka = dynamic_cast<const Knob<T>*>(&a);
    const Knob<T>* kb = dynamic_cast<const Knob<T>*>(&b);
    *sameType = ka && kb;

    return *sameType && ( ka->getRawValue(dimension) != kb->getRawValue(dimension) );
}

bool
rawValuesDiffer(const KnobI& a,
                const KnobI& b,
                int dimension)
{
    bool sameType = false;
    bool differs = rawValuesDiffer<double>(a, b, dimension, &sameType);
    if (!sameType) {
        differs = rawValuesDiffer<int>(a, b, dimension, &sameType);
    }
    if (!sameType) {
        differs = rawValuesDiffer<bool>(a, b, dimension, &sameType);
    }
    if (!sameType) {
        differs = rawValuesDiffer<std::string>(a, b, dimension, &sameType);
    }

    return differs;
}

// Whether the own keyframes of dimension of knobs a and b differ.
bool
keyFramesDiffer(const KnobI& a,
                const KnobI& b,
                int dimension)
{
    const CurvePtr ca = a.getCurve(ViewIdx(0), dimension, true /*byPassMaster*/);
    const CurvePtr cb = b.getCurve(ViewIdx(0), dimension, true /*byPassMaster*/);
    if (!ca || !cb) {
        return false;
    }
    const KeyFrameSet ka = ca->getKeyFrames_mt_safe();
    const KeyFrameSet kb = cb->getKeyFrames_mt_safe();

    return ( ka.size() != kb.size() ) || !std::equal( ka.begin(), ka.end(), kb.begin() );
}

// Whether the own expressions of dimension of knobs a and b differ (their text, and whether they use ret).
bool
expressionsDiffer(const KnobI& a,
                  const KnobI& b,
                  int dimension)
{
    const std::string ea = a.getExpression(dimension);
    const std::string eb = b.getExpression(dimension);

    return (ea != eb) || ( !ea.empty() && ( a.isExpressionUsingRetVariable(dimension) != b.isExpressionUsingRetVariable(dimension) ) );
}

// Gives dimension (-1: all) of to the expression of from, or none if from has none (Knob<T>::clone() only copies an
// expression, and keeps the one of to when from has none). Returns whether an expression of to changed.
bool
copyExpressions(KnobI& to,
                const KnobI& from,
                int dimension)
{
    bool changed = false;
    const int dims = std::min( to.getDimension(), from.getDimension() );

    for (int i = 0; i < dims; ++i) {
        if ( ( (dimension != -1) && (i != dimension) ) || !expressionsDiffer(to, from, i) ) {
            continue;
        }
        changed = setKnobExpressionIfDifferent( to, i, from.getExpression(i), from.isExpressionUsingRetVariable(i) ) || changed;
    }

    return changed;
}

// Whether a value set on dimension of a parameter of an item differs from the node's parameter that it follows. When
// either is animated, the keyframes are compared: setValueAtTime() at the time of an existing keyframe changes it and
// only emits valueChanged (keyFrameSet is for a new keyframe), and an animated parameter shows its keyframes. An
// expression set on the item's parameter (from Python) differs too.
bool
setValueDiffers(const KnobI& itemKnob,
                const KnobI& nodeKnob,
                int dimension)
{
    if ( expressionsDiffer(itemKnob, nodeKnob, dimension) ) {
        return true;
    }
    const CurvePtr ownCurve = itemKnob.getCurve(ViewIdx(0), dimension, true /*byPassMaster*/);
    if ( ( ownCurve && ownCurve->isAnimated() ) || nodeKnob.isAnimated(dimension) ) {
        return keyFramesDiffer(itemKnob, nodeKnob, dimension);
    }

    return rawValuesDiffer(itemKnob, nodeKnob, dimension);
}

// Whether the item's parameter has the values, keyframes and expressions of the node's.
bool
sameState(const KnobI& itemKnob,
          const KnobI& nodeKnob)
{
    for (int i = 0; i < itemKnob.getDimension(); ++i) {
        if ( rawValuesDiffer(itemKnob, nodeKnob, i) || keyFramesDiffer(itemKnob, nodeKnob, i) || expressionsDiffer(itemKnob, nodeKnob, i) ) {
            return false;
        }
    }

    return true;
}

// The parameter of item of the name of nodeKnob
KnobIPtr
itemKnobNamed(const RotoDrawableItem& item,
              const KnobI& nodeKnob)
{
    const std::list<KnobIPtr>& knobs = item.getKnobs();
    for (std::list<KnobIPtr>::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
        if ( (*k)->getName() == nodeKnob.getName() ) {
            return *k;
        }
    }

    return KnobIPtr();
}
} // anonymous namespace

KnobIPtr
RotoContext::getNodeKnobFollowedBy(const KnobIPtr& itemKnob) const
{
    for (std::list<KnobIWPtr>::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        KnobIPtr k = it->lock();
        if ( k && ( k->getName() == itemKnob->getName() ) ) {
            return k;
        }
    }

    return KnobIPtr();
}

KnobIPtr
RotoContext::getItemKnobShownBy(const KnobI& nodeKnob,
                                bool anyExpression) const
{
    for (std::list<RotoDrawableItemWPtr>::const_iterator it = _imp->panelItems.begin(); it != _imp->panelItems.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        const KnobIPtr k = item ? itemKnobNamed(*item, nodeKnob) : KnobIPtr();
        if ( !k || (k->getMaster(0).second.get() != &nodeKnob) ) {
            continue;
        }
        bool same = true;
        for (int i = 0; !anyExpression && same && i < std::min( k->getDimension(), nodeKnob.getDimension() ); ++i) {
            same = !expressionsDiffer(*k, nodeKnob, i);
        }
        if (same) {
            return k;
        }
    }
    // an expression that a script sets goes to the last item that it made, if no item is selected (see
    // natron25ScriptRule and onNodeKnobExpressionChanged())
    const RotoDrawableItemPtr scriptShape = _imp->panelItems.empty() ? _imp->natron25ScriptShape.lock() : RotoDrawableItemPtr();
    const KnobIPtr scriptKnob = scriptShape ? itemKnobNamed(*scriptShape, nodeKnob) : KnobIPtr();
    if (!scriptKnob || anyExpression) {
        return scriptKnob;
    }
    // and its value, while it has the node's expression, as the node's parameter gave the value of its expression in
    // Natron 2.5, which the shape followed: a script that reads it gets the expression's value
    bool anyNodeExpression = false;
    bool same = true;
    for (int i = 0; same && i < std::min( scriptKnob->getDimension(), nodeKnob.getDimension() ); ++i) {
        anyNodeExpression = anyNodeExpression || !nodeKnob.getExpression(i).empty();
        same = !expressionsDiffer(*scriptKnob, nodeKnob, i);
    }

    return (anyNodeExpression && same) ? scriptKnob : KnobIPtr();
}

int
RotoContext::countItemsFollowing(const KnobIPtr& nodeKnob) const
{
    int count = 0;
    for (std::list<RotoDrawableItemWPtr>::const_iterator it = _imp->panelItems.begin(); it != _imp->panelItems.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        const KnobIPtr k = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
        if ( k && (k->getMaster(0).second == nodeKnob) ) {
            ++count;
        }
    }

    return count;
}

// All the dimensions: a parameter of a selected item follows the node's or keeps its own value, never a part of each.
// A parameter that follows the node's has its expressions too: its own, evaluated with the item (thisItem, thisParam),
// which it keeps when the item is deselected (#3156).
void
RotoContext::linkItemKnob(const KnobIPtr& itemKnob,
                          const KnobIPtr& nodeKnob)
{
    assert(_imp->changingLinks > 0);
    for (int i = 0; i < itemKnob->getDimension(); ++i) {
        itemKnob->slaveTo(i, nodeKnob, i);
    }
    copyExpressions(*itemKnob, *nodeKnob, -1);
}

// The parameters of the selected items follow the node's parameters of the same name (see selectInternal()): the
// properties panel edits the node's, and so every selected item. A script sets the item's parameter itself: its
// values or keyframes. When the item is the only one that follows the node's parameter, the dimensions set are copied
// to it, so that the item gets them (#2352). Otherwise the others would get them too: the item's parameter stops
// following the node's, and keeps its own values and keyframes (#2509).
// Only the dimensions signalled are compared: while the node's parameter changes several dimensions, the item's others
// still have the node's former values.
// A panel edit also comes here: the node's parameter clones its new value into each item that follows it
// (KnobHelper::refreshListenersAfterValueChange(), reason NatronInternalEdited), and the item then has the node's values
// and keyframes, so nothing differs and nothing is changed.
void
RotoContext::routeSelectedItemKnobChange(const KnobIPtr& itemKnob,
                                         int dimension,
                                         bool keyFrames)
{
    if ( (_imp->changingLinks > 0) || _imp->isCurrentlyLoading ) {
        return;
    }
    const KnobIPtr nodeKnob = getNodeKnobFollowedBy(itemKnob);
    if ( !nodeKnob || (itemKnob->getMaster(0).second != nodeKnob) ) {
        return;
    }
    std::vector<int> changed;
    for (int i = 0; i < itemKnob->getDimension(); ++i) {
        if ( ( (dimension < 0) || (dimension == i) ) &&
             ( keyFrames ? keyFramesDiffer(*itemKnob, *nodeKnob, i) : setValueDiffers(*itemKnob, *nodeKnob, i) ) ) {
            changed.push_back(i);
        }
    }
    if ( changed.empty() ) {
        return;
    }
    const ChangingLinks changingLinks(&_imp->changingLinks);
    if (countItemsFollowing(nodeKnob) > 1) {
        for (int i = 0; i < itemKnob->getDimension(); ++i) {
            itemKnob->unSlave(i, false);
        }
    } else {
        for (std::size_t i = 0; i < changed.size(); ++i) {
            nodeKnob->clone(itemKnob.get(), changed[i], changed[i]);
            copyExpressions(*nodeKnob, *itemKnob, changed[i]);
        }
    }
}

bool
RotoContext::isSelectionLink(const KnobIPtr& knob,
                             const KnobIPtr& master)
{
    if ( !knob || !master || knob->getHolder() ) {
        return false; // the parameters of the items have no holder
    }
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( master->getHolder() );
    const NodePtr node = effect ? effect->getNode() : NodePtr();
    const RotoContextPtr context = node ? node->getRotoContext() : RotoContextPtr();

    return context && (context->getNodeKnobFollowedBy(knob) == master);
}

void
RotoItemKnobStates::record(const KnobIPtr& nodeKnob)
{
    const EffectInstance* effect = nodeKnob ? dynamic_cast<const EffectInstance*>( nodeKnob->getHolder() ) : NULL;
    const NodePtr node = effect ? effect->getNode() : NodePtr();
    const RotoContextPtr context = node ? node->getRotoContext() : RotoContextPtr();

    if (!context) {
        return;
    }
    for (const auto& r : _records) {
        if (r.first.lock() == nodeKnob) {
            return;
        }
    }
    std::list<Record> records;
    for (std::list<RotoDrawableItemWPtr>::const_iterator it = context->_imp->panelItems.begin(); it != context->_imp->panelItems.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        const KnobIPtr k = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
        if (!k) {
            continue;
        }
        // a parameter that follows the node's (the selection's link), or that the user or a script linked to
        // another one, is not given the node's value by an edit (see linkItemKnob())
        bool linked = false;
        for (int i = 0; i < k->getDimension() && !linked; ++i) {
            linked = bool( k->getMaster(i).second );
        }
        if (linked) {
            continue;
        }
        Record r;
        r.itemKnob = k;
        r.copy = createKnobCopy(k);
        for (int i = 0; i < k->getDimension(); ++i) {
            r.expressions.push_back( std::make_pair( k->getExpression(i), k->isExpressionUsingRetVariable(i) ) );
        }
        if (r.copy) {
            records.push_back(r);
        }
    }
    _records.push_back( std::make_pair(KnobIWPtr(nodeKnob), records) );
}

void
RotoItemKnobStates::append(const RotoItemKnobStates& other)
{
    for (const auto& o : other._records) {
        const KnobIPtr nodeKnob = o.first.lock();
        bool recorded = false;
        for (const auto& r : _records) {
            recorded = recorded || (r.first.lock() == nodeKnob);
        }
        if (nodeKnob && !recorded) {
            _records.push_back(o);
        }
    }
}

void
RotoItemKnobStates::restore() const
{
    for (const auto& r : _records) {
        const KnobIPtr nodeKnob = r.first.lock();
        if (!nodeKnob) {
            continue;
        }
        for (const Record& record : r.second) {
            const KnobIPtr k = record.itemKnob.lock();
            if (!k) {
                continue;
            }
            // only the selection's link to nodeKnob: the edit made it (linkPanelItemsTo())
            for (int i = 0; i < k->getDimension(); ++i) {
                if (k->getMaster(i).second == nodeKnob) {
                    k->unSlave(i, false);
                }
            }
            k->cloneAndUpdateGui( record.copy.get() );
            // the copy has no expression (it has no holder): the item's own are set back after it, as
            // PythonUndoGroupCommand does, and the item renders with them
            bool changed = false;
            for (std::size_t i = 0; i < record.expressions.size() && (int)i < k->getDimension(); ++i) {
                const std::pair<std::string, bool>& e = record.expressions[i];
                changed = setKnobExpressionIfDifferent(*k, (int)i, e.first, e.second) || changed;
            }
            if (changed) {
                k->evaluateValueChange(-1, k->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronInternalEdited);
            }
        }
    }
}

// The node's parameter was edited (properties panel, viewer handles, shape list, script on the node): every selected
// item gets the edit, also those that kept their own value (see selectInternal() and routeSelectedItemKnobChange()).
void
RotoContext::linkPanelItemsTo(const KnobIPtr& nodeKnob)
{
    if ( (_imp->changingLinks > 0) || _imp->isCurrentlyLoading ) {
        return;
    }
    const ChangingLinks changingLinks(&_imp->changingLinks);
    const std::list<RotoDrawableItemWPtr> items = _imp->panelItems;
    for (std::list<RotoDrawableItemWPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        const KnobIPtr k = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
        if ( k && (k->getMaster(0).second != nodeKnob) ) {
            linkItemKnob(k, nodeKnob);
        }
    }
}

void
RotoContext::onNodeKnobValueChanged(ViewSpec /*view*/,
                                    int dimension,
                                    int reason)
{
    switch ( (ValueChangedReasonEnum)reason ) {
    case eValueChangedReasonUserEdited:
    case eValueChangedReasonNatronGuiEdited:
        // an edit in the properties panel, which shows no item, is not one of the script (see natron25ScriptRule)
        if (_imp->changingLinks == 0) {
            endNatron25ScriptRule();
        }
        onNodeKnobEdited();
        break;
    case eValueChangedReasonPluginEdited:
    case eValueChangedReasonNatronInternalEdited:
    case eValueChangedReasonRestoreDefault: {
        onNodeKnobEdited();
        KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );
        if ( const KnobIPtr knob = handler ? handler->getKnob() : KnobIPtr() ) {
            giveNodeKnobToNatron25ScriptShape(knob, dimension);
        }
        break;
    }
    default: // a slave refresh, the time changed...
        break;
    }
}

void
RotoContext::onNodeKnobEdited()
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );
    const KnobIPtr knob = handler ? handler->getKnob() : KnobIPtr();

    if (!knob) {
        return;
    }
    // the evaluation of an expression set on knob, its values and keyframes unchanged, is no edit of them
    const KnobIPtr expressionEditState = _imp->expressionEditState;
    const bool afterExpressionEdit = expressionEditState && (_imp->expressionEditKnob.lock() == knob);
    _imp->expressionEditKnob.reset();
    _imp->expressionEditState.reset();
    if (afterExpressionEdit) {
        bool edited = false;
        for (int i = 0; !edited && i < knob->getDimension(); ++i) {
            edited = rawValuesDiffer(*knob, *expressionEditState, i) || keyFramesDiffer(*knob, *expressionEditState, i);
        }
        if (!edited) {
            return;
        }
    }
    linkPanelItemsTo(knob);
}

// An expression set on (or removed from) the node's parameter, from a script or from the properties panel, goes to
// the parameter of every selected item, where it is evaluated with the item (thisItem), and which keeps it when it is
// deselected, as in the reference host (#3156). Unlike a value, it doesn't link the items that kept their own value to
// the node's parameter (linkPanelItemsTo()): each keeps its own value and keyframes under the expression (curve()).
void
RotoContext::onNodeKnobExpressionChanged(int dimension)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );
    const KnobIPtr nodeKnob = handler ? handler->getKnob() : KnobIPtr();

    // while the node restores its expressions (load, paste, duplicate), each item restores its own
    // (restoreItemsExpressions()): the node's parameter only shows that of the selected item
    if ( !nodeKnob || (_imp->changingLinks > 0) || _imp->isCurrentlyLoading || (_imp->restoringExpressions > 0) ) {
        return;
    }
    _imp->expressionEditKnob = nodeKnob;
    _imp->expressionEditState = createKnobCopy(nodeKnob);
    const ChangingLinks changingLinks(&_imp->changingLinks);
    std::list<RotoDrawableItemWPtr> items = _imp->panelItems;
    // with no item selected, the last one that a script made, as Natron 2.5 selected it (see natron25ScriptRule)
    if ( items.empty() ) {
        items.push_back(_imp->natron25ScriptShape);
    }
    for (std::list<RotoDrawableItemWPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        const KnobIPtr k = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
        if (!k) {
            continue;
        }
        const KnobIPtr master = k->getMaster(dimension).second;
        if ( master && (master != nodeKnob) ) {
            continue; // linked to another parameter by the user or a script
        }
        if ( copyExpressions(*k, *nodeKnob, dimension) ) {
            // the item renders with its new expression (RotoDrawableItem::rotoKnobChanged())
            k->evaluateValueChange(dimension, k->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronInternalEdited);
        }
    }
    // kept for the next shape that the script makes, after Roto.createLayer() (see natron25ScriptRule)
    if ( keepsNatron25ScriptExpressions() && ( (dimension < 0) || !nodeKnob->getExpression(dimension).empty() ) ) {
        _imp->natron25KeptExpressions.push_back( std::make_pair(KnobIWPtr(nodeKnob), dimension) );
    }
}

void
RotoContext::onShapeMadeByScript(const RotoDrawableItemPtr& item)
{
    const NodePtr node = getNode();
    const AppInstancePtr app = node ? node->getApp() : AppInstancePtr();

    // not by the script of a file of Natron 2.6 or later (a Python project, a PyPlug that it exported), which sets the
    // items' own parameters
    if ( !item || !app || app->isRunningScriptOfNatron26File() ) {
        endNatron25ScriptRule();

        return;
    }
    startNatron25ScriptRule();
    _imp->natron25ScriptShape = item;
    if ( !_imp->panelItems.empty() || _imp->isCurrentlyLoading ) {
        return;
    }
    // As Natron 2.5 selected it (selectInternal()): the node's parameters take its values and keyframes, and keep their
    // expressions (Knob<T>::clone() copies only an expression), which it gets
    _imp->natron25KeptExpressions.clear();
    const ChangingLinks changingLinks(&_imp->changingLinks);
    const std::list<KnobIPtr>& knobs = item->getKnobs();
    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobIPtr nodeKnob = getNodeKnobFollowedBy(*it);
        if (!nodeKnob) {
            continue;
        }
        nodeKnob->cloneAndUpdateGui( it->get() );
        if ( copyExpressions(**it, *nodeKnob, -1) ) {
            for (int i = 0; i < (*it)->getDimension(); ++i) {
                (*it)->evaluateValueChange(i, (*it)->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronInternalEdited);
            }
        }
    }
}

void
RotoContext::onLayerMadeByScript()
{
    const NodePtr node = getNode();
    const AppInstancePtr app = node ? node->getApp() : AppInstancePtr();

    // Natron 2.5 selected the new layer alone (addLayer() still does), whose items don't follow the node's parameters:
    // they keep the expressions then set, for the next shape (see natron25ScriptRule)
    if ( !app || app->isRunningScriptOfNatron26File() ) {
        endNatron25ScriptRule();

        return;
    }
    startNatron25ScriptRule();
    _imp->natron25ScriptShape.reset();
}

bool
RotoContext::keepsNatron25ScriptExpressions() const
{
    return _imp->natron25ScriptRule && _imp->panelItems.empty() && !_imp->natron25ScriptShape.lock();
}

void
RotoContext::startNatron25ScriptRule()
{
    if (_imp->natron25ScriptRule) {
        return;
    }
    _imp->natron25ScriptRule = true;
    // when the script returns: the outermost one, also after a nested event loop (app.loadProject(),
    // app.waitForRenders(), a progress bar); otherwise (the -t prompt, which runs no event loop while it waits), when
    // the main thread gets back to its event loop
    if ( NATRON_PYTHON_NAMESPACE::isRunningMainThreadScript() ) {
        const RotoContextWPtr weakThis = shared_from_this();
        NATRON_PYTHON_NAMESPACE::callWhenMainThreadScriptReturns([weakThis]() {
            if ( const RotoContextPtr context = weakThis.lock() ) {
                context->onNatron25ScriptReturned();
            }
        });
    } else {
        QTimer::singleShot( 0, this, SLOT(onNatron25ScriptReturned()) );
    }
}

void
RotoContext::endNatron25ScriptRule()
{
    _imp->natron25ScriptRule = false;
    _imp->natron25ScriptShape.reset();
}

void
RotoContext::onNatron25ScriptReturned()
{
    endNatron25ScriptRule();
    // the expressions that the script set after Roto.createLayer() and that no shape got: Natron 2.5 saved them on the
    // node, which no shape followed; only the items' expressions are saved now
    std::list<std::pair<KnobIWPtr, int> > kept;
    kept.swap(_imp->natron25KeptExpressions);
    const NodePtr node = getNode();
    if (!node) {
        return;
    }
    std::set<std::pair<KnobIPtr, int> > logged;
    for (std::list<std::pair<KnobIWPtr, int> >::const_iterator it = kept.begin(); it != kept.end(); ++it) {
        const KnobIPtr nodeKnob = it->first.lock();
        if (!nodeKnob) {
            continue;
        }
        for (int i = 0; i < nodeKnob->getDimension(); ++i) {
            const std::string expression = nodeKnob->getExpression(i);
            if ( ( (it->second >= 0) && (i != it->second) ) || expression.empty() ||
                 !logged.insert( std::make_pair(nodeKnob, i) ).second ) {
                continue;
            }
            // (a shape selected since then has it, and the node shows it)
            bool given = false;
            for (std::list<RotoDrawableItemWPtr>::const_iterator p = _imp->panelItems.begin(); !given && p != _imp->panelItems.end(); ++p) {
                const RotoDrawableItemPtr item = p->lock();
                const KnobIPtr itemKnob = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
                given = itemKnob && (i < itemKnob->getDimension()) && (itemKnob->getExpression(i) == expression);
            }
            if (given) {
                continue;
            }
            const QString message = tr("The expression %1 of the parameter %2, which a script set after it made a "
                                       "layer, and which no shape got, is not kept: the shapes and strokes have their "
                                       "own expressions, which the node's parameters show for the selected shape.")
                                    .arg( QString::fromUtf8( expression.c_str() ), QString::fromUtf8( nodeKnob->getName().c_str() ) );
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( node->getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(), message );
        }
    }
}

// A value or keyframes set on the node's parameter with no item selected go to the last item that a script made, as
// in Natron 2.5, which selected it (see natron25ScriptRule): copied, not linked, so that the item keeps them once the
// selection changes, as a deselected item does, and the node's parameter doesn't stay linked to an unselected item.
void
RotoContext::giveNodeKnobToNatron25ScriptShape(const KnobIPtr& nodeKnob,
                                               int dimension)
{
    if ( (_imp->changingLinks > 0) || _imp->isCurrentlyLoading || (_imp->restoringExpressions > 0) ||
         !_imp->panelItems.empty() ) {
        return;
    }
    const RotoDrawableItemPtr item = _imp->natron25ScriptRule ? _imp->natron25ScriptShape.lock() : RotoDrawableItemPtr();
    const KnobIPtr k = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
    if ( !k || ( (dimension >= k->getDimension()) || (dimension >= nodeKnob->getDimension()) ) ) {
        return;
    }
    for (int i = 0; i < k->getDimension(); ++i) {
        if ( ( (dimension < 0) || (i == dimension) ) && k->getMaster(i).second ) {
            return; // linked to another parameter by the user or a script
        }
    }
    const ChangingLinks changingLinks(&_imp->changingLinks);
    k->cloneAndCheckIfChanged(nodeKnob.get(), dimension, dimension);
}

void
RotoContext::routeSenderChange(int dimension,
                               bool keyFrames)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );
    const KnobIPtr knob = handler ? handler->getKnob() : KnobIPtr();

    if (knob) {
        routeSelectedItemKnobChange(knob, dimension, keyFrames);
    }
}

// When the node's parameter changes, the item's parameter gets its value (KnobHelper::refreshListenersAfterValueChange(),
// eValueChangedReasonSlaveRefresh) or its keyframes (KnobSignalSlotHandler::onMasterKeyFrameSet()...): they are then
// the same as the node's, and nothing is copied back.
void
RotoContext::onSelectedKnobValueChanged(ViewSpec /*view*/,
                                        int dimension,
                                        int reason)
{
    if (reason != eValueChangedReasonSlaveRefresh) {
        routeSenderChange(dimension, false);
    }
}

void
RotoContext::onSelectedKnobKeyFrameSet(double /*time*/,
                                       ViewSpec /*view*/,
                                       int dimension,
                                       int /*reason*/,
                                       bool /*added*/)
{
    routeSenderChange(dimension, true);
}

void
RotoContext::onSelectedKnobKeyFrameRemoved(double /*time*/,
                                           ViewSpec /*view*/,
                                           int dimension,
                                           int /*reason*/)
{
    routeSenderChange(dimension, true);
}

void
RotoContext::onSelectedKnobKeyFrameMoved(ViewSpec /*view*/,
                                         int dimension,
                                         double /*oldTime*/,
                                         double /*newTime*/)
{
    routeSenderChange(dimension, true);
}

void
RotoContext::onSelectedKnobAnimationRemoved(ViewSpec /*view*/,
                                            int dimension)
{
    routeSenderChange(dimension, true);
}

void
RotoContext::onSelectedKnobKeyFrameChanged(double /*time*/,
                                           ViewSpec /*view*/,
                                           int dimension)
{
    routeSenderChange(dimension, true);
}

// When the selection has only one item that follows the node's parameters, the panel shows and edits all of its
// parameters again: those that kept their own values give them to the node's, and follow them.
void
RotoContext::linkTheOnlyPanelItem()
{
    if (_imp->panelItems.size() != 1) {
        return;
    }
    const RotoDrawableItemPtr item = _imp->panelItems.front().lock();
    if (!item) {
        return;
    }
    const ChangingLinks changingLinks(&_imp->changingLinks);
    const std::list<KnobIPtr>& knobs = item->getKnobs();
    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobIPtr nodeKnob = getNodeKnobFollowedBy(*it);
        if ( nodeKnob && ( (*it)->getMaster(0).second != nodeKnob ) ) {
            nodeKnob->cloneAndUpdateGui( it->get() );
            copyExpressions(*nodeKnob, **it, -1);
            linkItemKnob(*it, nodeKnob);
        }
    }
}

static bool usesNatron25Brush(const RotoDrawableItem& item, double time);

void
RotoContext::selectInternal(const RotoItemPtr & item, bool slaveKnobs, bool withLayerItems)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    int nbUnlockedBeziers = 0;
    int nbUnlockedStrokes = 0;
    int nbStrokeWithoutStrength = 0;
    int nbStrokeWithoutCloneFunctions = 0;
    int nbPaintStrokes = 0; // the strokes, not the open shapes
    int nbRibbons = 0; // the open shapes drawn as a ribbon
    int nbBrushOpenShapes = 0; // the open shapes painted with the brush, as in Natron 2.5
    const double time = getTimelineCurrentTime();
    bool foundItem = false;

    {
        QMutexLocker l(&_imp->rotoContextMutex);
        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
            RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( it->get() );
            if ( !isStroke && isBezier && !isBezier->isLockedRecursive() ) {
                if ( isBezier->isOpenBezier() ) {
                    ++nbUnlockedStrokes;
                    ++( usesNatron25Brush(*isBezier, time) ? nbBrushOpenShapes : nbRibbons );
                } else {
                    ++nbUnlockedBeziers;
                }
            } else if (isStroke) {
                ++nbUnlockedStrokes;
                ++nbPaintStrokes;
            }
            if ( it->get() == item.get() ) {
                foundItem = true;
            }
        }
    }
    ///the item is already selected, exit
    if (foundItem) {
        return;
    }


    BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(item);
    RotoStrokeItemPtr isStroke = std::dynamic_pointer_cast<RotoStrokeItem>(item);
    RotoDrawableItem* isDrawable = dynamic_cast<RotoDrawableItem*>( item.get() );
    RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(item);

    if (isDrawable) {
        if ( !isStroke && isBezier && !isBezier->isLockedRecursive() ) {
            if ( isBezier->isOpenBezier() ) {
                ++nbUnlockedStrokes;
                ++( usesNatron25Brush(*isBezier, time) ? nbBrushOpenShapes : nbRibbons );
            } else {
                ++nbUnlockedBeziers;
            }
            ++nbStrokeWithoutCloneFunctions;
            ++nbStrokeWithoutStrength;
        } else if (isStroke) {
            ++nbUnlockedStrokes;
            ++nbPaintStrokes;
            if ( (isStroke->getBrushType() != eRotoStrokeTypeBlur) && (isStroke->getBrushType() != eRotoStrokeTypeSharpen) ) {
                ++nbStrokeWithoutStrength;
            }
            if ( (isStroke->getBrushType() != eRotoStrokeTypeClone) && (isStroke->getBrushType() != eRotoStrokeTypeReveal) ) {
                ++nbStrokeWithoutCloneFunctions;
            }
        }

        // A parameter of the item follows the node's parameter of the same name, which the properties panel edits. The
        // node's parameter shows the first selected item's. An item selected next follows it if it has the same
        // state; otherwise it keeps its own until the panel edits the parameter (onNodeKnobEdited()), so that items
        // with different values keep them when they are selected together (#2509).
        const ChangingLinks changingLinks(&_imp->changingLinks);
        const std::list<KnobIPtr>& drawableKnobs = isDrawable->getKnobs();
        for (std::list<KnobIPtr>::const_iterator it = drawableKnobs.begin(); it != drawableKnobs.end(); ++it) {
            KnobIPtr thisKnob = getNodeKnobFollowedBy(*it);
            if (!thisKnob) {
                continue;
            }
            assert( (*it)->getDimension() == thisKnob->getDimension() );
            const bool followed = countItemsFollowing(thisKnob) > 0;
            if (!followed) {
                //Clone current state
                thisKnob->cloneAndUpdateGui( it->get() );
                copyExpressions(*thisKnob, **it, -1);
            }
            //Slave internal knobs of the bezier
            if ( slaveKnobs && ( !followed || sameState(**it, *thisKnob) ) ) {
                linkItemKnob(*it, thisKnob);
            }
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)),
                              this, SLOT(onSelectedKnobValueChanged(ViewSpec,int,int)) );
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameSet(double,ViewSpec,int,int,bool)),
                              this, SLOT(onSelectedKnobKeyFrameSet(double,ViewSpec,int,int,bool)) );
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameRemoved(double,ViewSpec,int,int)),
                              this, SLOT(onSelectedKnobKeyFrameRemoved(double,ViewSpec,int,int)) );
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameMoved(ViewSpec,int,double,double)),
                              this, SLOT(onSelectedKnobKeyFrameMoved(ViewSpec,int,double,double)) );
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(animationRemoved(ViewSpec,int)),
                              this, SLOT(onSelectedKnobAnimationRemoved(ViewSpec,int)) );
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(derivativeMoved(double,ViewSpec,int)),
                              this, SLOT(onSelectedKnobKeyFrameChanged(double,ViewSpec,int)) );
            QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameInterpolationChanged(double,ViewSpec,int)),
                              this, SLOT(onSelectedKnobKeyFrameChanged(double,ViewSpec,int)) );
        }
        if (slaveKnobs) {
            _imp->panelItems.push_back( std::dynamic_pointer_cast<RotoDrawableItem>(item) );
        }
    } else if (isLayer && withLayerItems) {
        const RotoItems & children = isLayer->getItems();
        for (RotoItems::const_iterator it = children.begin(); it != children.end(); ++it) {
            selectInternal(*it, false);
        }
    }

    ///enable the knobs
    if ( (nbUnlockedBeziers > 0) || (nbUnlockedStrokes > 0) ) {
        KnobIPtr strengthKnob = _imp->brushEffectKnob.lock();
        KnobIPtr sourceTypeKnob = _imp->sourceTypeKnob.lock();
        KnobIPtr timeOffsetKnob = _imp->timeOffsetKnob.lock();
        KnobIPtr timeOffsetModeKnob = _imp->timeOffsetModeKnob.lock();
        for (std::list<KnobIWPtr>::iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
            KnobIPtr k = it->lock();
            if (!k) {
                continue;
            }

            if (k == strengthKnob) {
                if (nbStrokeWithoutStrength) {
                    k->setAllDimensionsEnabled(false);
                } else {
                    k->setAllDimensionsEnabled(true);
                }
            } else {
                bool mustDisable = false;
                if (nbStrokeWithoutCloneFunctions) {
                    bool isCloneKnob = false;
                    for (std::list<KnobIWPtr>::iterator it2 = _imp->cloneKnobs.begin(); it2 != _imp->cloneKnobs.end(); ++it2) {
                        if (it2->lock() == k) {
                            isCloneKnob = true;
                        }
                    }
                    mustDisable |= isCloneKnob;
                }
                if (nbUnlockedBeziers && !mustDisable) {
                    bool isStrokeKnob = false;
                    for (std::list<KnobIWPtr>::iterator it2 = _imp->strokeKnobs.begin(); it2 != _imp->strokeKnobs.end(); ++it2) {
                        if (it2->lock() == k) {
                            isStrokeKnob = true;
                        }
                    }
                    mustDisable |= isStrokeKnob;
                }
                if (nbUnlockedStrokes && !mustDisable) {
                    bool isBezierKnob = false;
                    for (std::list<KnobIWPtr>::iterator it2 = _imp->shapeKnobs.begin(); it2 != _imp->shapeKnobs.end(); ++it2) {
                        if (it2->lock() == k) {
                            isBezierKnob = true;
                        }
                    }
                    mustDisable |= isBezierKnob;
                }
                if ( (nbUnlockedBeziers || nbPaintStrokes || nbBrushOpenShapes) && !mustDisable ) {
                    // the ribbon of an open shape: not for the others, nor for the open shapes painted with the brush
                    for (std::list<KnobIWPtr>::iterator it2 = _imp->openSplineKnobs.begin(); it2 != _imp->openSplineKnobs.end(); ++it2) {
                        mustDisable |= (it2->lock() == k);
                    }
                }
                if ( (nbPaintStrokes || nbBrushOpenShapes) && !mustDisable ) {
                    // motion blur (#2400): not for the strokes, nor for the open shapes painted with the brush
                    for (std::list<KnobIWPtr>::iterator it2 = _imp->motionBlurKnobs.begin(); it2 != _imp->motionBlurKnobs.end(); ++it2) {
                        mustDisable |= (it2->lock() == k);
                    }
                }
                if (nbRibbons && !mustDisable) {
                    // the brush, which a ribbon doesn't use (its Visible portion it does)
                    const std::string& name = k->getName();
                    mustDisable |= (name == kRotoBrushSizeParam) || (name == kRotoBrushSpacingParam) ||
                                   (name == kRotoBrushHardnessParam) || (name == kRotoBrushPressureLabelParam) ||
                                   (name == kRotoBrushPressureOpacityParam) || (name == kRotoBrushPressureSizeParam) ||
                                   (name == kRotoBrushPressureHardnessParam) || (name == kRotoBrushBuildupParam);
                }
                k->setAllDimensionsEnabled(!mustDisable);
            }
            if ( (nbUnlockedBeziers >= 2) || (nbUnlockedStrokes >= 2) ) {
                k->setDirty(true);
            }
        }

        //show activated/frame knob according to lifetime
        int lifetime_i = _imp->lifeTime.lock()->getValue();
        _imp->activated.lock()->setSecret(lifetime_i != 4);
        _imp->lifeTimeFrame.lock()->setSecret(lifetime_i == 4 || lifetime_i == 0);
    }

    QMutexLocker l(&_imp->rotoContextMutex);
    _imp->selectedItems.push_back(item);
} // selectInternal

void
RotoContext::deselectInternal(RotoItemPtr b)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    int nbBeziersUnLockedBezier = 0;
    int nbStrokesUnlocked = 0;
    {
        QMutexLocker l(&_imp->rotoContextMutex);
        std::list<RotoItemPtr>::iterator foundSelected = std::find(_imp->selectedItems.begin(), _imp->selectedItems.end(), b);

        ///if the item is not selected, exit
        if ( foundSelected == _imp->selectedItems.end() ) {
            return;
        }

        _imp->selectedItems.erase(foundSelected);

        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
            RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( it->get() );
            if ( !isStroke && isBezier && !isBezier->isLockedRecursive() ) {
                ++nbBeziersUnLockedBezier;
            } else if (isStroke) {
                ++nbStrokesUnlocked;
            }
        }
    }
    bool bezierDirty = nbBeziersUnLockedBezier > 1;
    bool strokeDirty = nbStrokesUnlocked > 1;
    BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(b);
    RotoDrawableItem* isDrawable = dynamic_cast<RotoDrawableItem*>( b.get() );
    RotoStrokeItemPtr isStroke = std::dynamic_pointer_cast<RotoStrokeItem>(b);
    RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(b);
    if (isDrawable) {
        // The node's parameters are not given the item's state: the item followed them (its state is theirs), or it
        // kept its own values, which the other selected items would get (#2509).
        const ChangingLinks changingLinks(&_imp->changingLinks);
        const std::list<KnobIPtr>& drawableKnobs = isDrawable->getKnobs();
        for (std::list<KnobIPtr>::const_iterator it = drawableKnobs.begin(); it != drawableKnobs.end(); ++it) {
            const KnobIPtr nodeKnob = getNodeKnobFollowedBy(*it);
            if (!nodeKnob) {
                continue;
            }
            // only the selection's link: a link to another parameter, made by the user or a script, stays
            for (int i = 0; i < (*it)->getDimension(); ++i) {
                if ( (*it)->getMaster(i).second == nodeKnob ) {
                    (*it)->unSlave(i, isBezier ? !bezierDirty : !strokeDirty);
                }
            }

            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)),
                                 this, SLOT(onSelectedKnobValueChanged(ViewSpec,int,int)) );
            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameSet(double,ViewSpec,int,int,bool)),
                                 this, SLOT(onSelectedKnobKeyFrameSet(double,ViewSpec,int,int,bool)) );
            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameRemoved(double,ViewSpec,int,int)),
                                 this, SLOT(onSelectedKnobKeyFrameRemoved(double,ViewSpec,int,int)) );
            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameMoved(ViewSpec,int,double,double)),
                                 this, SLOT(onSelectedKnobKeyFrameMoved(ViewSpec,int,double,double)) );
            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(animationRemoved(ViewSpec,int)),
                                 this, SLOT(onSelectedKnobAnimationRemoved(ViewSpec,int)) );
            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(derivativeMoved(double,ViewSpec,int)),
                                 this, SLOT(onSelectedKnobKeyFrameChanged(double,ViewSpec,int)) );
            QObject::disconnect( (*it)->getSignalSlotHandler().get(), SIGNAL(keyFrameInterpolationChanged(double,ViewSpec,int)),
                                 this, SLOT(onSelectedKnobKeyFrameChanged(double,ViewSpec,int)) );
        }
        for (std::list<RotoDrawableItemWPtr>::iterator it = _imp->panelItems.begin(); it != _imp->panelItems.end(); ) {
            const RotoDrawableItemPtr item = it->lock();
            if ( !item || (item.get() == isDrawable) ) {
                it = _imp->panelItems.erase(it);
            } else {
                ++it;
            }
        }
    } else if (isLayer) {
        const RotoItems & children = isLayer->getItems();
        for (RotoItems::const_iterator it = children.begin(); it != children.end(); ++it) {
            deselectInternal(*it);
        }
    }
    linkTheOnlyPanelItem();


    ///if the selected beziers count reaches 0 notify the gui knobs so they appear not enabled

    if ( (nbBeziersUnLockedBezier == 0) || (nbStrokesUnlocked == 0) ) {
        for (std::list<KnobIWPtr>::iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
            KnobIPtr k = it->lock();
            if (!k) {
                continue;
            }
            k->setAllDimensionsEnabled(false);
            if (!bezierDirty || !strokeDirty) {
                k->setDirty(false);
            }
        }
    }
} // deselectInternal

void
RotoContext::resetTransformsCenter(bool doClone,
                                   bool doTransform)
{
    double time = getNode()->getApp()->getTimeLine()->currentFrame();
    RectD bbox;

    getItemsRegionOfDefinition(getSelectedItems(), time, time, ViewIdx(0), &bbox);
    if (doTransform) {
        KnobDoublePtr centerKnob = _imp->centerKnob.lock();
        const KnobChanges_RAII changes( centerKnob->getHolder() );
        dynamic_cast<KnobI*>( centerKnob.get() )->removeAnimation(ViewSpec::all(), 0);
        dynamic_cast<KnobI*>( centerKnob.get() )->removeAnimation(ViewSpec::all(), 1);
        centerKnob->setValues( (bbox.x1 + bbox.x2) / 2., (bbox.y1 + bbox.y2) / 2., ViewSpec::all(), eValueChangedReasonNatronInternalEdited );
    }
    if (doClone) {
        KnobDoublePtr centerKnob = _imp->cloneCenterKnob.lock();
        const KnobChanges_RAII changes( centerKnob->getHolder() );
        dynamic_cast<KnobI*>( centerKnob.get() )->removeAnimation(ViewSpec::all(), 0);
        dynamic_cast<KnobI*>( centerKnob.get() )->removeAnimation(ViewSpec::all(), 1);
        centerKnob->setValues( (bbox.x1 + bbox.x2) / 2., (bbox.y1 + bbox.y2) / 2., ViewSpec::all(), eValueChangedReasonNatronInternalEdited );
    }
}

void
RotoContext::resetTransformCenter()
{
    resetTransformsCenter(false, true);
}

void
RotoContext::resetCloneTransformCenter()
{
    resetTransformsCenter(true, false);
}

void
RotoContext::resetTransformInternal(const KnobDoublePtr& translate,
                                    const KnobDoublePtr& scale,
                                    const KnobDoublePtr& center,
                                    const KnobDoublePtr& rotate,
                                    const KnobDoublePtr& skewX,
                                    const KnobDoublePtr& skewY,
                                    const KnobBoolPtr& scaleUniform,
                                    const KnobChoicePtr& skewOrder,
                                    const KnobDoublePtr& extraMatrix)
{
    std::list<KnobI*> knobs;

    knobs.push_back( translate.get() );
    knobs.push_back( scale.get() );
    knobs.push_back( center.get() );
    knobs.push_back( rotate.get() );
    knobs.push_back( skewX.get() );
    knobs.push_back( skewY.get() );
    knobs.push_back( scaleUniform.get() );
    knobs.push_back( skewOrder.get() );
    if (extraMatrix) {
        knobs.push_back( extraMatrix.get() );
    }
    bool wasEnabled = translate->isEnabled(0);
    for (std::list<KnobI*>::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        for (int i = 0; i < (*it)->getDimension(); ++i) {
            (*it)->resetToDefaultValue(i);
        }
        (*it)->setAllDimensionsEnabled(wasEnabled);
    }
}

void
RotoContext::resetTransform()
{
    KnobDoublePtr translate = _imp->translateKnob.lock();
    KnobDoublePtr center = _imp->centerKnob.lock();
    KnobDoublePtr scale = _imp->scaleKnob.lock();
    KnobDoublePtr rotate = _imp->rotateKnob.lock();
    KnobBoolPtr uniform = _imp->scaleUniformKnob.lock();
    KnobDoublePtr skewX = _imp->skewXKnob.lock();
    KnobDoublePtr skewY = _imp->skewYKnob.lock();
    KnobChoicePtr skewOrder = _imp->skewOrderKnob.lock();
    KnobDoublePtr extraMatrix = _imp->extraMatrixKnob.lock();

    resetTransformInternal(translate, scale, center, rotate, skewX, skewY, uniform, skewOrder, extraMatrix);
}

void
RotoContext::resetCloneTransform()
{
    KnobDoublePtr translate = _imp->cloneTranslateKnob.lock();
    KnobDoublePtr center = _imp->cloneCenterKnob.lock();
    KnobDoublePtr scale = _imp->cloneScaleKnob.lock();
    KnobDoublePtr rotate = _imp->cloneRotateKnob.lock();
    KnobBoolPtr uniform = _imp->cloneUniformKnob.lock();
    KnobDoublePtr skewX = _imp->cloneSkewXKnob.lock();
    KnobDoublePtr skewY = _imp->cloneSkewYKnob.lock();
    KnobChoicePtr skewOrder = _imp->cloneSkewOrderKnob.lock();

    resetTransformInternal( translate, scale, center, rotate, skewX, skewY, uniform, skewOrder, KnobDoublePtr() );
}

bool
RotoContext::knobChanged(KnobI* k,
                         ValueChangedReasonEnum /*reason*/,
                         ViewSpec /*view*/,
                         double /*time*/,
                         bool /*originatedFromMainThread*/)
{
    bool ret = true;

    if ( k == _imp->resetCenterKnob.lock().get() ) {
        resetTransformCenter();
    } else if ( k == _imp->resetCloneCenterKnob.lock().get() ) {
        resetCloneTransformCenter();
    } else if ( k == _imp->resetTransformKnob.lock().get() ) {
        resetTransform();
    } else if ( k == _imp->resetCloneTransformKnob.lock().get() ) {
        resetCloneTransform();
    } else if ( k == _imp->motionBlurModeKnob.lock().get() ) {
        onMotionBlurModeChanged();
    }
    else {
        ret = false;
    }

    return ret;
}

RotoItemPtr
RotoContext::getLastItemLocked() const
{
    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->lastLockedItem;
}

static void
addOrRemoveKeyRecursively(const RotoLayerPtr& isLayer,
                          double time,
                          bool add,
                          bool removeAll)
{
    const RotoItems & items = isLayer->getItems();

    for (RotoItems::const_iterator it2 = items.begin(); it2 != items.end(); ++it2) {
        RotoLayerPtr layer = std::dynamic_pointer_cast<RotoLayer>(*it2);
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it2);
        if (isBezier) {
            if (add) {
                isBezier->setKeyframe(time);
            } else {
                if (!removeAll) {
                    isBezier->removeKeyframe(time);
                } else {
                    isBezier->removeAnimation();
                }
            }
        } else if (layer) {
            addOrRemoveKeyRecursively(layer, time, add, removeAll);
        }
    }
}

void
RotoContext::setKeyframeOnSelectedCurves()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getTimelineCurrentTime();
    QMutexLocker l(&_imp->rotoContextMutex);
    for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
        RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        if (isBezier) {
            isBezier->setKeyframe(time);
        } else if (isLayer) {
            addOrRemoveKeyRecursively(isLayer, time, true, false);
        }
    }
}

void
RotoContext::removeAnimationOnSelectedCurves()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getTimelineCurrentTime();
    for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
        RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        if (isBezier) {
            isBezier->removeAnimation();
        } else if (isLayer) {
            addOrRemoveKeyRecursively(isLayer, time, false, true);
        }
    }
    if ( !_imp->selectedItems.empty() ) {
        evaluateChange();
    }
}

void
RotoContext::removeKeyframeOnSelectedCurves()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getTimelineCurrentTime();
    for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
        RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        if (isBezier) {
            isBezier->removeKeyframe(time);
        } else if (isLayer) {
            addOrRemoveKeyRecursively(isLayer, time, false, false);
        }
    }
}

static void
findOutNearestKeyframeRecursively(const RotoLayerPtr& layer,
                                  bool previous,
                                  double time,
                                  int* nearest)
{
    const RotoItems & items = layer->getItems();

    for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
        RotoLayerPtr layer = std::dynamic_pointer_cast<RotoLayer>(*it);
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        if (isBezier) {
            if (previous) {
                int t = isBezier->getPreviousKeyframeTime(time);
                if ( (t != std::numeric_limits<int>::min()) && (t > *nearest) ) {
                    *nearest = t;
                }
            } else if (layer) {
                int t = isBezier->getNextKeyframeTime(time);
                if ( (t != std::numeric_limits<int>::max()) && (t < *nearest) ) {
                    *nearest = t;
                }
            }
        } else {
            assert(layer);
            if (layer) {
                findOutNearestKeyframeRecursively(layer, previous, time, nearest);
            }
        }
    }
}

void
RotoContext::goToPreviousKeyframe()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getTimelineCurrentTime();
    int minimum = std::numeric_limits<int>::min();

    {
        QMutexLocker l(&_imp->rotoContextMutex);
        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            RotoLayerPtr layer = std::dynamic_pointer_cast<RotoLayer>(*it);
            BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
            if (isBezier) {
                int t = isBezier->getPreviousKeyframeTime(time);
                if ( (t != std::numeric_limits<int>::min()) && (t > minimum) ) {
                    minimum = t;
                }
            } else {
                assert(layer);
                if (layer) {
                    findOutNearestKeyframeRecursively(layer, true, time, &minimum);
                }
            }
        }
    }

    if (minimum != std::numeric_limits<int>::min()) {
        getNode()->getApp()->setLastViewerUsingTimeline( NodePtr() );
        getNode()->getApp()->getTimeLine()->seekFrame(minimum, false,  NULL, eTimelineChangeReasonOtherSeek);
    }
}

void
RotoContext::goToNextKeyframe()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getTimelineCurrentTime();
    int maximum = std::numeric_limits<int>::max();

    {
        QMutexLocker l(&_imp->rotoContextMutex);
        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
            BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
            if (isBezier) {
                int t = isBezier->getNextKeyframeTime(time);
                if ( (t != std::numeric_limits<int>::max()) && (t < maximum) ) {
                    maximum = t;
                }
            } else {
                assert(isLayer);
                if (isLayer) {
                    findOutNearestKeyframeRecursively(isLayer, false, time, &maximum);
                }
            }
        }
    }
    if (maximum != std::numeric_limits<int>::max()) {
        getNode()->getApp()->setLastViewerUsingTimeline( NodePtr() );
        getNode()->getApp()->getTimeLine()->seekFrame(maximum, false, NULL, eTimelineChangeReasonOtherSeek);
    }
}

// The drawable items of isLayer and of its active layers, in the order of the render. Called with rotoContextMutex
// held: it reads no parameter of an item (isActivated() reads them, and an expression may give them), the callers
// keep the activated items once the lock is released (filterActivated()).
static void
appendToSelectedCurvesRecursively(std::list<RotoDrawableItemPtr> * curves,
                                  const RotoLayerPtr& isLayer,
                                  bool addStrokes)
{
    RotoItems items = isLayer->getItems_mt_safe();

    for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
        RotoLayerPtr layer = std::dynamic_pointer_cast<RotoLayer>(*it);
        RotoDrawableItemPtr isDrawable = std::dynamic_pointer_cast<RotoDrawableItem>(*it);
        RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( isDrawable.get() );
        if (isStroke && !addStrokes) {
            continue;
        }
        if (isDrawable) {
            curves->push_front(isDrawable);
        } else if ( layer && layer->isGloballyActivated() ) {
            appendToSelectedCurvesRecursively(curves, layer, addStrokes);
        }
    }
}

// Removes the items that are not activated at time (isActivated()), without a Roto lock
static void
filterActivated(std::list<RotoDrawableItemPtr>* curves,
                double time)
{
    for (std::list<RotoDrawableItemPtr>::iterator it = curves->begin(); it != curves->end(); ) {
        if ( (*it)->isActivated(time) ) {
            ++it;
        } else {
            it = curves->erase(it);
        }
    }
}

std::list<RotoItemPtr>
RotoContext::getSelectedItems() const
{
    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->selectedItems;
}

std::list<RotoDrawableItemPtr>
RotoContext::getSelectedCurves() const
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    std::list<RotoDrawableItemPtr> drawables;
    {
        QMutexLocker l(&_imp->rotoContextMutex);
        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            assert(*it);
            RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
            RotoDrawableItemPtr isDrawable = std::dynamic_pointer_cast<RotoDrawableItem>(*it);
            if (isDrawable) {
                drawables.push_back(isDrawable);
            } else {
                assert(isLayer);
                if (isLayer) {
                    appendToSelectedCurvesRecursively(&drawables, isLayer, true);
                }
            }
        }
    }

    return drawables;
}

std::list<RotoDrawableItemPtr>
RotoContext::getCurvesByRenderOrder(bool onlyActivated) const
{
    std::list<RotoDrawableItemPtr> ret;
    NodePtr node = getNode();

    if (!node) {
        return ret;
    }
    ///Note this might not be the timeline's current frame if this is a render thread.
    EffectInstancePtr effect = node->getEffectInstance();
    if (!effect) {
        return ret;
    }
    double time = effect->getCurrentTime();
    {
        QMutexLocker l(&_imp->rotoContextMutex);
        if ( !_imp->layers.empty() ) {
            appendToSelectedCurvesRecursively(&ret, _imp->layers.front(), true);
        }
    }
    if (onlyActivated) {
        filterActivated(&ret, time);
    }

    return ret;
}

std::list<RotoDrawableItemPtr>
RotoContext::getAllDrawableItems() const
{
    std::list<RotoLayerPtr> layers;
    {
        QMutexLocker l(&_imp->rotoContextMutex);
        layers = _imp->layers;
    }
    std::list<RotoDrawableItemPtr> ret;
    for (std::list<RotoLayerPtr>::const_iterator layer = layers.begin(); layer != layers.end(); ++layer) {
        const RotoItems items = (*layer)->getItems_mt_safe();
        for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
            if ( const RotoDrawableItemPtr isDrawable = std::dynamic_pointer_cast<RotoDrawableItem>(*it) ) {
                ret.push_back(isDrawable);
            }
        }
    }

    return ret;
}

void
RotoContext::onItemKnobMayReadOtherParameters()
{
    _imp->itemKnobsMayReadOtherParameters.store(true);
    const NodePtr node = getNode();
    if ( const EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr() ) {
        effect->onKnobMayReadOtherParameters();
    }
}

bool
RotoContext::mayItemKnobsReadOtherParameters() const
{
    return _imp->itemKnobsMayReadOtherParameters.load();
}

int
RotoContext::getNCurves() const
{
    std::list<RotoDrawableItemPtr> curves = getCurvesByRenderOrder();

    return (int)curves.size();
}

RotoLayerPtr
RotoContext::getLayerByName(const std::string & n) const
{
    QMutexLocker l(&_imp->rotoContextMutex);

    for (std::list<RotoLayerPtr>::const_iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
        if ( (*it)->getScriptName() == n ) {
            return *it;
        }
    }

    return RotoLayerPtr();
}

static void
findItemRecursively(const std::string & n,
                    const RotoLayerPtr & layer,
                    RotoItemPtr* ret)
{
    if (layer->getScriptName() == n) {
        *ret = std::dynamic_pointer_cast<RotoItem>(layer);
    } else {
        const RotoItems items = layer->getItems_mt_safe();
        for (RotoItems::const_iterator it2 = items.begin(); it2 != items.end(); ++it2) {
            RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it2);
            if ( (*it2)->getScriptName() == n ) {
                *ret = *it2;

                return;
            } else if (isLayer) {
                findItemRecursively(n, isLayer, ret);
            }
        }
    }
}

RotoItemPtr
RotoContext::getItemByName(const std::string & n) const
{
    RotoItemPtr ret;
    QMutexLocker l(&_imp->rotoContextMutex);

    for (std::list<RotoLayerPtr>::const_iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
        findItemRecursively(n, *it, &ret);
    }

    return ret;
}

RotoLayerPtr
RotoContext::findDeepestSelectedLayer() const
{
    QMutexLocker k(&_imp->rotoContextMutex);

    return _imp->findDeepestSelectedLayer();
}

void
RotoContext::incrementAge()
{
    _imp->incrementRotoAge();
}

void
RotoContext::evaluateChange()
{
    _imp->incrementRotoAge();
    getNode()->getEffectInstance()->incrHashAndEvaluate(true, false);
}

void
RotoContext::evaluateChange_noIncrement()
{
    //Used for the rotopaint to optimize the portion to render (render only the bbox of the last tick of the mouse move)
    std::list<ViewerInstance* > viewers = getNode()->getConnectedViewers();
    for (std::list<ViewerInstance* >::iterator it = viewers.begin();
         it != viewers.end();
         ++it) {
        (*it)->renderCurrentFrame(true);
    }
}

void
RotoContext::clearViewersLastRenderedStrokes()
{
    std::list<ViewerInstance* > viewers = getNode()->getConnectedViewers();
    for (std::list<ViewerInstance* >::iterator it = viewers.begin();
         it != viewers.end();
         ++it) {
        (*it)->clearLastRenderedImage();
    }
}

U64
RotoContext::getAge()
{
    QMutexLocker l(&_imp->rotoContextMutex);

    return _imp->age;
}

void
RotoContext::onItemLockedChanged(const RotoItemPtr& item,
                                 RotoItem::SelectionReasonEnum reason)
{
    assert(item);
    ///refresh knobs
    int nbBeziersUnLockedBezier = 0;

    {
        QMutexLocker l(&_imp->rotoContextMutex);

        for (std::list<RotoItemPtr>::iterator it = _imp->selectedItems.begin(); it != _imp->selectedItems.end(); ++it) {
            BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
            if ( isBezier && !isBezier->isLockedRecursive() ) {
                ++nbBeziersUnLockedBezier;
            }
        }
    }
    bool dirty = nbBeziersUnLockedBezier > 1;
    bool enabled = nbBeziersUnLockedBezier > 0;

    for (std::list<KnobIWPtr>::iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        KnobIPtr knob = it->lock();
        if (!knob) {
            continue;
        }
        knob->setDirty(dirty);
        knob->setAllDimensionsEnabled(enabled);
    }
    _imp->lastLockedItem = item;
    Q_EMIT itemLockedChanged( (int)reason );
}

void
RotoContext::onItemGloballyActivatedChanged(const RotoItemPtr& item)
{
    Q_EMIT itemGloballyActivatedChanged(item);
}

void
RotoContext::onItemScriptNameChanged(const RotoItemPtr& item)
{
    // the expressions of the item's parameters are compiled with its name (thisItem, see
    // KnobHelper::validateExpressionInternal()): they are compiled again once the item is in this context (a copy not
    // inserted yet is compiled by addItem())
    if ( const RotoDrawableItem * drawable = dynamic_cast<const RotoDrawableItem * >( item.get() ) ) {
        if ( isOnlyItemNamed( item.get(), item->getScriptName() ) ) {
            recompileExpressions(*drawable);
        }
    }
    Q_EMIT itemScriptNameChanged(item);
}

void
RotoContext::recompileExpressions(const RotoDrawableItem& item)
{
    const std::list<KnobIPtr>& knobs = item.getKnobs();

    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        for (int d = 0; d < (*it)->getDimension(); ++d) {
            const std::string expr = (*it)->getExpression(d);
            if ( !expr.empty() ) {
                try {
                    (*it)->setExpression(d, expr, (*it)->isExpressionUsingRetVariable(d), false);
                } catch (const std::exception& e) {
                    qDebug() << "Roto: cannot compile the expression of" << (*it)->getName().c_str() << ':' << e.what();
                }
            }
        }
    }
}

void
RotoContext::recompileExpressionsRecursive(const RotoItemPtr& item)
{
    if ( const RotoDrawableItem * drawable = dynamic_cast<const RotoDrawableItem * >( item.get() ) ) {
        recompileExpressions(*drawable);
    } else if ( const RotoLayer * layer = dynamic_cast<const RotoLayer * >( item.get() ) ) {
        const RotoItems children = layer->getItems_mt_safe();
        for (RotoItems::const_iterator it = children.begin(); it != children.end(); ++it) {
            recompileExpressionsRecursive(*it);
        }
    }
}

// Releases the Python functions of the expressions of item's parameters: their arguments hold the item (thisItem), and
// the item holds them (KnobHelper::releaseExpressionFunctions()).
void
RotoContext::uninstallExpressions(const RotoDrawableItem& item)
{
    for (const KnobIPtr& knob : item.getKnobs()) {
        if ( KnobHelper * helper = dynamic_cast<KnobHelper * >( knob.get() ) ) {
            helper->releaseExpressionFunctions();
        }
    }
}

void
RotoContext::uninstallAllExpressions()
{
    for (const RotoDrawableItemPtr& item : getAllDrawableItems()) {
        uninstallExpressions(*item);
    }
}

void
RotoContext::uninstallItemExpressions(const RotoItemPtr& item)
{
    if ( const RotoDrawableItem * drawable = dynamic_cast<const RotoDrawableItem * >( item.get() ) ) {
        uninstallExpressions(*drawable);
    }
}

void
RotoContext::onItemLabelChanged(const RotoItemPtr& item)
{
    Q_EMIT itemLabelChanged(item);
}

void
RotoContext::onItemKnobChanged()
{
    if ( QThread::currentThread() != qApp->thread() ) {
        // A script set a parameter of an item in a render callback or a Python thread (#2523). The context is the
        // receiver, so the call is dropped if the context is deleted first.
        QMetaObject::invokeMethod(this, [this]() {
            // the node may have been deleted since, if something else keeps the context alive
            if ( getNode() ) {
                onItemKnobChanged();
            }
        }, Qt::QueuedConnection);

        return;
    }
    emitRefreshViewerOverlays();
    evaluateChange();
}

std::string
RotoContext::getRotoNodeName() const
{
    return getNode()->getScriptName_mt_safe();
}

void
RotoContext::emitRefreshViewerOverlays()
{
    Q_EMIT refreshViewerOverlays();
}

void
RotoContext::getBeziersKeyframeTimes(std::list<double> *times) const
{
    std::list<RotoDrawableItemPtr> splines = getCurvesByRenderOrder();

    for (std::list<RotoDrawableItemPtr> ::iterator it = splines.begin(); it != splines.end(); ++it) {
        std::set<double> splineKeys;
        Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
        if (!isBezier) {
            continue;
        }
        isBezier->getKeyframeTimes(&splineKeys);
        for (std::set<double>::iterator it2 = splineKeys.begin(); it2 != splineKeys.end(); ++it2) {
            times->push_back(*it2);
        }
    }
}

static void
dequeueActionForLayer(RotoLayer* layer,
                      bool *evaluate)
{
    RotoItems items = layer->getItems_mt_safe();

    for (RotoItems::iterator it = items.begin(); it != items.end(); ++it) {
        Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
        RotoLayer* isLayer = dynamic_cast<RotoLayer*>( it->get() );
        if (isBezier) {
            *evaluate = *evaluate | isBezier->dequeueGuiActions();
        } else if (isLayer) {
            dequeueActionForLayer(isLayer, evaluate);
        }
    }
}

void
RotoContext::dequeueGuiActions()
{
    bool evaluate = false;
    RotoLayerPtr baseLayer;
    {
        QMutexLocker l(&_imp->rotoContextMutex);
        if ( !_imp->layers.empty() ) {
            baseLayer = _imp->layers.front();
        }
    }
    // without the lock: a shape that gets an edit computes the hash of the node again, which takes it
    // (Bezier::dequeueGuiActions(), getCurvesByRenderOrder())
    if (baseLayer) {
        dequeueActionForLayer(baseLayer.get(), &evaluate);
    }

    if (evaluate) {
        evaluateChange();
    }
}

bool
RotoContext::isDoingNeatRender() const
{
    QMutexLocker k(&_imp->doingNeatRenderMutex);

    return _imp->doingNeatRender;
}

bool
RotoContext::mustDoNeatRender() const
{
    QMutexLocker k(&_imp->doingNeatRenderMutex);

    return _imp->mustDoNeatRender;
}

void
RotoContext::setIsDoingNeatRender(bool doing)
{
    QMutexLocker k(&_imp->doingNeatRenderMutex);

    if (doing && _imp->mustDoNeatRender) {
        assert(!_imp->doingNeatRender);
        _imp->doingNeatRender = true;
        _imp->mustDoNeatRender = false;
    } else if (_imp->doingNeatRender) {
        _imp->doingNeatRender = false;
        _imp->doingNeatRenderCond.wakeAll();
    }
}

void
RotoContext::evaluateNeatStrokeRender()
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker k(&_imp->doingNeatRenderMutex);
        _imp->mustDoNeatRender = true;
    }
    evaluateChange();

    // The render below and the wait run as the posted request would, from the event loop: without the Python GIL
    // (if this thread holds it, e.g. for a pen-up sent by a script), so that a render thread that evaluates a Python
    // expression doesn't wait for it while this thread waits for that render (a lock of a node, the pixels it
    // computes). natron.quit() waits for the end of the nested loop below.
    AppManager::NestedEventLoopRAII nestedLoop;
    PythonGILUnlocker gilUnlocker; // before the mutex, which the render takes

    // evaluateChange() only posts the render requests of the viewers (RenderEngine::renderCurrentFrame()): start them
    // now, so that the neat render has started (setIsDoingNeatRender(true)) when the wait below begins. Otherwise the
    // wait returned at once, and a pen-down that came before the posted request started the next stroke before the
    // neat render of this one, or while it ran. The request posted stays, and finds nothing left to render.
    std::list<ViewerInstance*> viewers = getNode()->getConnectedViewers();
    for (std::list<ViewerInstance*>::iterator it = viewers.begin(); it != viewers.end(); ++it) {
        RenderEnginePtr engine = (*it)->getRenderEngine();
        if (engine) {
            engine->onCurrentFrameRenderRequestPosted();
        }
    }

    // Wait for the end of the neat render. The render may need the main thread (a plug-in's message dialog): serve the
    // events, but not the user input, which waits until the neat render is done, as Project::saveProject_imp() does
    // for a running save.
    QMutexLocker k(&_imp->doingNeatRenderMutex);
    // No viewer started the neat render (none is connected or visible, a playback goes on, the frame was cached): no
    // later render is the neat one (a started one has cleared it already, setIsDoingNeatRender())
    _imp->mustDoNeatRender = false;
    while (_imp->doingNeatRender) {
        if ( !_imp->doingNeatRenderCond.wait(k.mutex(), 50) ) {
            k.unlock();
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
            k.relock();
        }
    }
}

CairoImageWrapper::~CairoImageWrapper()
{
    if (ctx) {
        cairo_destroy(ctx);
    }
    ////Free the buffer used by Cairo
    if (cairoImg) {
        cairo_surface_destroy(cairoImg);
    }
}

static void
adjustToPointToScale(unsigned int mipmapLevel,
                     double &x,
                     double &y)
{
    if (mipmapLevel != 0) {
        int pot = (1 << mipmapLevel);
        x /= pot;
        y /= pot;
    }
}

template <typename PIX, int maxValue, int dstNComps, int srcNComps, bool useOpacity, bool inverted>
static void
convertCairoImageToNatronImageForInverted_noColor(cairo_surface_t* cairoImg,
                                                  Image* image,
                                                  const RectI & pixelRod,
                                                  double shapeColor[3],
                                                  double opacity)
{
    unsigned char* cdata = cairo_image_surface_get_data(cairoImg);
    unsigned char* srcPix = cdata;
    int stride = cairo_image_surface_get_stride(cairoImg);
    Image::WriteAccess acc = image->getWriteRights();
    double r = useOpacity ? shapeColor[0] * opacity : shapeColor[0];
    double g = useOpacity ? shapeColor[1] * opacity : shapeColor[1];
    double b = useOpacity ? shapeColor[2] * opacity : shapeColor[2];
#ifdef DEBUG_NAN
    assert( !std::isnan(r) ); // check for NaN
    assert( !std::isnan(g) ); // check for NaN
    assert( !std::isnan(b) ); // check for NaN
#endif
    int width = pixelRod.width();
    int srcNElements = width * srcNComps;

    for ( int y = 0; y < pixelRod.height(); ++y,
          srcPix += (stride - srcNElements) ) {
        PIX* dstPix = (PIX*)acc.pixelAt(pixelRod.x1, pixelRod.y1 + y);
        assert(dstPix);

        for (int x = 0; x < width; ++x,
             dstPix += dstNComps,
             srcPix += srcNComps) {
            float cairoPixel = !inverted ? ( (float)*srcPix * (maxValue / 255.f) ) : 1. - ( (float)*srcPix * (maxValue / 255.f) );
#         ifdef DEBUG_NAN
            assert( !std::isnan(cairoPixel) ); // check for NaN
#         endif
            switch (dstNComps) {
            case 4:
                dstPix[0] = PIX(cairoPixel * r);
                dstPix[1] = PIX(cairoPixel * g);
                dstPix[2] = PIX(cairoPixel * b);
                dstPix[3] = useOpacity ? PIX(cairoPixel * opacity) : PIX(cairoPixel);
                break;
            case 1:
                dstPix[0] = useOpacity ? PIX(cairoPixel * opacity) : PIX(cairoPixel);
                break;
            case 3:
                dstPix[0] = PIX(cairoPixel * r);
                dstPix[1] = PIX(cairoPixel * g);
                dstPix[2] = PIX(cairoPixel * b);
                break;
            case 2:
                dstPix[0] = PIX(cairoPixel * r);
                dstPix[1] = PIX(cairoPixel * g);
                break;

            default:
                break;
            }
#         ifdef DEBUG_NAN
            for (int c = 0; c < dstNComps; ++c) {
                assert( !std::isnan(dstPix[c]) ); // check for NaN
            }
#         endif
        }
    }
} // convertCairoImageToNatronImageForInverted_noColor

template <typename PIX, int maxValue, int dstNComps, int srcNComps, bool useOpacity>
static void
convertCairoImageToNatronImageForDstComponents_noColor(cairo_surface_t* cairoImg,
                                                       Image* image,
                                                       const RectI & pixelRod,
                                                       double shapeColor[3],
                                                       bool inverted,
                                                       double opacity)
{
    if (inverted) {
        convertCairoImageToNatronImageForInverted_noColor<PIX, maxValue, dstNComps, srcNComps, useOpacity, true>(cairoImg, image, pixelRod, shapeColor, opacity);
    } else {
        convertCairoImageToNatronImageForInverted_noColor<PIX, maxValue, dstNComps, srcNComps, useOpacity, false>(cairoImg, image, pixelRod, shapeColor, opacity);
    }
}

template <typename PIX, int maxValue, int dstNComps, int srcNComps>
static void
convertCairoImageToNatronImageForOpacity(cairo_surface_t* cairoImg,
                                         Image* image,
                                         const RectI & pixelRod,
                                         double shapeColor[3],
                                         double opacity,
                                         bool inverted,
                                         bool useOpacity)
{
    if (useOpacity) {
        convertCairoImageToNatronImageForDstComponents_noColor<PIX, maxValue, dstNComps, srcNComps, true>(cairoImg, image, pixelRod, shapeColor, inverted, opacity);
    } else {
        convertCairoImageToNatronImageForDstComponents_noColor<PIX, maxValue, dstNComps, srcNComps, false>(cairoImg, image, pixelRod, shapeColor, inverted, opacity);
    }
}

template <typename PIX, int maxValue, int dstNComps>
static void
convertCairoImageToNatronImageForSrcComponents_noColor(cairo_surface_t* cairoImg,
                                                       int srcNComps,
                                                       Image* image,
                                                       const RectI & pixelRod,
                                                       double shapeColor[3],
                                                       double opacity,
                                                       bool inverted,
                                                       bool useOpacity)
{
    if (srcNComps == 1) {
        convertCairoImageToNatronImageForOpacity<PIX, maxValue, dstNComps, 1>(cairoImg, image, pixelRod, shapeColor, opacity, inverted, useOpacity);
    } else if (srcNComps == 4) {
        convertCairoImageToNatronImageForOpacity<PIX, maxValue, dstNComps, 4>(cairoImg, image, pixelRod, shapeColor, opacity, inverted, useOpacity);
    } else {
        assert(false);
    }
}

// The same as convertCairoImageToNatronImage_noColor() with useOpacity, from the alpha of a shape computed in floating
// point (RotoContextPrivate::renderBezierCoverage())
template <typename PIX, int maxValue>
static void
convertCoverageToNatronImage(const std::vector<float>& coverage,
                             Image* image,
                             const RectI & pixelRod,
                             const double shapeColor[3],
                             double opacity,
                             bool inverted)
{
    const int nComps = (int)image->getComponentsCount();
    const int width = pixelRod.width();
    const double color[3] = { shapeColor[0] * opacity, shapeColor[1] * opacity, shapeColor[2] * opacity };
    Image::WriteAccess acc = image->getWriteRights();

    for (int y = 0; y < pixelRod.height(); ++y) {
        PIX* dstPix = (PIX*)acc.pixelAt(pixelRod.x1, pixelRod.y1 + y);
        assert(dstPix);
        const float* src = &coverage[(std::size_t)y * width];
        for (int x = 0; x < width; ++x, dstPix += nComps) {
            const double value = ( inverted ? 1. - src[x] : src[x] ) * maxValue;
            if (nComps == 1) {
                dstPix[0] = PIX(value * opacity);
            } else {
                // R, G, B (premultiplied) and A, as many as the image has
                for (int c = 0; c < nComps; ++c) {
                    dstPix[c] = PIX( value * ( (c < 3) ? color[c] : opacity ) );
                }
            }
        }
    }
} // convertCoverageToNatronImage

static void
convertCoverageToImage(const std::vector<float>& coverage,
                       Image* image,
                       const RectI & pixelRod,
                       const double shapeColor[3],
                       double opacity,
                       bool inverted,
                       ImageBitDepthEnum depth)
{
    switch (depth) {
    case eImageBitDepthFloat:
        convertCoverageToNatronImage<float, 1>(coverage, image, pixelRod, shapeColor, opacity, inverted);
        break;
    case eImageBitDepthByte:
        convertCoverageToNatronImage<unsigned char, 255>(coverage, image, pixelRod, shapeColor, opacity, inverted);
        break;
    case eImageBitDepthShort:
        convertCoverageToNatronImage<unsigned short, 65535>(coverage, image, pixelRod, shapeColor, opacity, inverted);
        break;
    case eImageBitDepthHalf:
    case eImageBitDepthNone:
        assert(false);
        break;
    }
}

// Whether item, a paint stroke or an open shape, is painted as in Natron 2.5: a stroke with the Natron 2.5 brush, an
// open shape with the Natron 2.5 fall-off curve (the projects saved by Natron 2.5 and earlier)
static bool
usesNatron25Brush(const RotoDrawableItem& item,
                  double time)
{
    return dynamic_cast<const RotoStrokeItem*>(&item) ? item.getNatron25BrushKnob()->getValueAtTime(time) :
           ( item.getFeatherFallOffCurve(time) == eRotoFeatherFallOffCurveNatron25 );
}

template <typename PIX, int maxValue>
static void
convertCairoImageToNatronImage_noColor(cairo_surface_t* cairoImg,
                                       int srcNComps,
                                       Image* image,
                                       const RectI & pixelRod,
                                       double shapeColor[3],
                                       double opacity,
                                       bool inverted,
                                       bool useOpacity)
{
    int comps = (int)image->getComponentsCount();

    switch (comps) {
    case 1:
        convertCairoImageToNatronImageForSrcComponents_noColor<PIX, maxValue, 1>(cairoImg, srcNComps, image, pixelRod, shapeColor, opacity, inverted, useOpacity);
        break;
    case 2:
        convertCairoImageToNatronImageForSrcComponents_noColor<PIX, maxValue, 2>(cairoImg, srcNComps, image, pixelRod, shapeColor, opacity, inverted, useOpacity);
        break;
    case 3:
        convertCairoImageToNatronImageForSrcComponents_noColor<PIX, maxValue, 3>(cairoImg, srcNComps, image, pixelRod, shapeColor, opacity, inverted, useOpacity);
        break;
    case 4:
        convertCairoImageToNatronImageForSrcComponents_noColor<PIX, maxValue, 4>(cairoImg, srcNComps, image, pixelRod, shapeColor, opacity, inverted, useOpacity);
        break;
    default:
        break;
    }
}

template <typename PIX, int maxValue, int srcNComps, int dstNComps>
static void
convertNatronImageToCairoImageForComponents(unsigned char* cairoImg,
                                            std::size_t stride,
                                            Image* image,
                                            const RectI& roi,
                                            const RectI& dstBounds,
                                            double shapeColor[3])
{
    unsigned char* dstPix = cairoImg;

    dstPix += ( (roi.y1 - dstBounds.y1) * stride + (roi.x1 - dstBounds.x1) );

    // for writing, though it only reads: RotoStrokeItem::renderSingleStroke() holds the lock of the image for writing,
    // and a thread that holds a QReadWriteLock for writing can't lock it for reading
    Image::WriteAccess acc = image->getWriteRights();
    // without alpha (2 or 3 channels), the colour channel that holds the coverage best (-1 if the colour is black there)
    int colourChannel = -1;
    if (srcNComps < 4) {
        for (int c = 0; c < srcNComps; ++c) {
            if ( (shapeColor[c] > 0) && ( (colourChannel < 0) || (shapeColor[c] > shapeColor[colourChannel]) ) ) {
                colourChannel = c;
            }
        }
    }

    for (int y = 0; y < roi.height(); ++y, dstPix += stride) {
        const PIX* srcPix = (const PIX*)acc.pixelAt(roi.x1, roi.y1 + y);
        assert(srcPix);

        for (int x = 0; x < roi.width(); ++x) {
#         ifdef DEBUG_NAN
            for (int c = 0; c < srcNComps; ++c) {
                assert( !std::isnan(srcPix[x * srcNComps + c]) ); // check for NaN
            }
#         endif
            if (dstNComps == 1) {
                dstPix[x] = (float)srcPix[x * srcNComps] * (255.f / maxValue);
            } else if (dstNComps == 4) {
                if (srcNComps >= 2) {
                    // We are in the !buildUp case, do exactly the opposite that is done in
                    // convertCairoImageToNatronImageForInverted_noColor(): Cairo draws grey levels (the coverage), which
                    // that function writes to alpha, and multiplied by the colour of the stroke to the colour channels.
                    // The coverage is read back from alpha (4 channels), or from the channel of the largest component
                    // of the colour over that component (2 or 3 channels), as copyImageToCoverage() does, and rounded
                    // to the level it came from, so that the parts painted so far are kept whatever the colour, and an
                    // RGB or two-channel stroke image is read at its own offsets (it asserted, and read the wrong pixels).
                    float coverage = 0.f;
                    if (srcNComps == 4) {
                        coverage = (float)srcPix[x * srcNComps + 3] * (255.f / maxValue);
                    } else if (colourChannel >= 0) {
                        coverage = (float)( srcPix[x * srcNComps + colourChannel] * (255.f / maxValue) / shapeColor[colourChannel] );
                    }
                    const unsigned char level = (unsigned char)std::min(std::max(coverage + 0.5f, 0.f), 255.f);
                    dstPix[x * dstNComps + 0] = level;
                    dstPix[x * dstNComps + 1] = level;
                    dstPix[x * dstNComps + 2] = level;
                    dstPix[x * dstNComps + 3] = 255;
                } else {
                    assert(srcNComps == 1);
                    float pix = (float)srcPix[x];
                    dstPix[x * dstNComps + 0] = pix * (255.f / maxValue);
                    dstPix[x * dstNComps + 1] = pix * (255.f / maxValue);
                    dstPix[x * dstNComps + 2] = pix * (255.f / maxValue);
                    dstPix[x * dstNComps + 3] = pix * (255.f / maxValue);
                }
            }
            // no need to check for NaN, dstPix is unsigned char
        }
    }
}

template <typename PIX, int maxValue, int srcComps>
static void
convertNatronImageToCairoImageForSrcComponents(unsigned char* cairoImg,
                                               int dstNComps,
                                               std::size_t stride,
                                               Image* image,
                                               const RectI& roi,
                                               const RectI& dstBounds,
                                               double shapeColor[3])
{
    if (dstNComps == 1) {
        convertNatronImageToCairoImageForComponents<PIX, maxValue, srcComps, 1>(cairoImg, stride, image, roi, dstBounds, shapeColor);
    } else if (dstNComps == 4) {
        convertNatronImageToCairoImageForComponents<PIX, maxValue, srcComps, 4>(cairoImg, stride, image, roi, dstBounds, shapeColor);
    } else {
        assert(false);
    }
}

template <typename PIX, int maxValue>
static void
convertNatronImageToCairoImage(unsigned char* cairoImg,
                               int dstNComps,
                               std::size_t stride,
                               Image* image,
                               const RectI& roi,
                               const RectI& dstBounds,
                               double shapeColor[3])
{
    int numComps = (int)image->getComponentsCount();

    switch (numComps) {
    case 1:
        convertNatronImageToCairoImageForSrcComponents<PIX, maxValue, 1>(cairoImg, dstNComps, stride, image, roi, dstBounds, shapeColor);
        break;
    case 2:
        convertNatronImageToCairoImageForSrcComponents<PIX, maxValue, 2>(cairoImg, dstNComps, stride, image, roi, dstBounds, shapeColor);
        break;
    case 3:
        convertNatronImageToCairoImageForSrcComponents<PIX, maxValue, 3>(cairoImg, dstNComps, stride, image, roi, dstBounds, shapeColor);
        break;
    case 4:
        convertNatronImageToCairoImageForSrcComponents<PIX, maxValue, 4>(cairoImg, dstNComps, stride, image, roi, dstBounds, shapeColor);
        break;
    default:
        break;
    }
}

// Reads into coverage the alpha of the stroke painted so far in image, over bounds (for the floating-point brush,
// RotoStrokeItem::renderSingleStroke()): its alpha (1 or 4 channels); without alpha (2 or 3 channels, colour times the
// alpha), the channel of the largest component of the colour of the stroke over that component, 0 if the colour is black
static void
copyImageToCoverage(Image* image,
                    const RectI& bounds,
                    const double shapeColor[3],
                    std::vector<float>* coverage)
{
    const int nComps = (int)image->getComponentsCount();
    int channel = 0;
    double scale = 1.;

    if (nComps >= 4) {
        channel = 3;
    } else if (nComps > 1) {
        for (int c = 1; c < nComps; ++c) {
            if (shapeColor[c] > shapeColor[channel]) {
                channel = c;
            }
        }
        scale = (shapeColor[channel] > 0.) ? 1. / shapeColor[channel] : 0.;
    }
    // for writing, though it only reads, as in convertNatronImageToCairoImageForComponents()
    Image::WriteAccess acc = image->getWriteRights();

    for (int y = bounds.y1; y < bounds.y2; ++y) {
        float* dst = &(*coverage)[(std::size_t)(y - bounds.y1) * bounds.width()];
        for (int x = bounds.x1; x < bounds.x2; ++x) {
            const float* pix = (const float*)acc.pixelAt(x, y);
            dst[x - bounds.x1] = pix ? (float)( std::min( std::max(pix[channel] * scale, 0.), 1. ) ) : 0.f;
        }
    }
}

double
RotoStrokeItem::renderSingleStroke(const RectD& pointsBbox,
                                   const std::list<std::pair<Point, double> >& points,
                                   unsigned int mipmapLevel,
                                   double par,
                                   const ImagePlaneDesc& components,
                                   ImageBitDepthEnum depth,
                                   double distToNext,
                                   ImagePtr *image)
{
    double time = getContext()->getTimelineCurrentTime();
    double shapeColor[3];

    getColor(time, shapeColor);

    ImagePtr source = *image;
    const RectI pixelPointsBbox = pointsBbox.toPixelEnclosing(mipmapLevel, par);

    NodePtr node = getContext()->getNode();
    ImageFieldingOrderEnum fielding = node->getEffectInstance()->getFieldingOrder();
    ImagePremultiplicationEnum premult = node->getEffectInstance()->getPremult();
    bool copyFromImage = false;
    bool mipmapLevelChanged = false;
    // the lock of the stroke image of the previous ticks for writing, held to the end of the drawing (below)
    std::optional<Image::WriteAccess> strokeImageLock;
    if (!source) {
        source.reset( new Image(components,
                                pointsBbox,
                                pixelPointsBbox,
                                mipmapLevel,
                                par,
                                depth,
                                premult,
                                fielding,
                                false) );
        *image = source;
    } else {
        if ( (*image)->getMipmapLevel() > mipmapLevel ) {
            mipmapLevelChanged = true;

            RectD otherRoD = (*image)->getRoD();
            const RectI oldBounds = otherRoD.toPixelEnclosing( (*image)->getMipmapLevel(), par);
            RectD mergeRoD = pointsBbox;
            mergeRoD.merge(otherRoD);
            const RectI mergeBounds = mergeRoD.toPixelEnclosing(mipmapLevel, par);

            //upscale the original image
            source.reset( new Image(components,
                                    mergeRoD,
                                    mergeBounds,
                                    mipmapLevel,
                                    par,
                                    depth,
                                    premult,
                                    fielding,
                                    false) );
            source->fillZero(pixelPointsBbox);
            (*image)->upscaleMipmap( oldBounds, (*image)->getMipmapLevel(), source->getMipmapLevel(), source.get() );
            *image = source;
        } else if ( (*image)->getMipmapLevel() < mipmapLevel ) {
            mipmapLevelChanged = true;

            RectD otherRoD = (*image)->getRoD();
            const RectI oldBounds = otherRoD.toPixelEnclosing( (*image)->getMipmapLevel(), par );
            RectD mergeRoD = pointsBbox;
            mergeRoD.merge(otherRoD);
            const RectI mergeBounds = mergeRoD.toPixelEnclosing(mipmapLevel, par);

            //downscale the original image
            source.reset( new Image(components,
                                    mergeRoD,
                                    mergeBounds,
                                    mipmapLevel,
                                    par,
                                    depth,
                                    premult,
                                    fielding,
                                    false) );
            source->fillZero(pixelPointsBbox);
            (*image)->downscaleMipmap( otherRoD, oldBounds, (*image)->getMipmapLevel(), source->getMipmapLevel(), false, source.get() );
            *image = source;
        } else {
            RectD mergeRoD = pointsBbox;
            mergeRoD.merge( source->getRoD() );
            // The image of the previous ticks may be held by an OfxImage of a render that still runs (the image that
            // getOrRenderLastStrokeImage() returned to it), which pins it (Image::BufferPin) and doesn't lock it
            // (#2556): its buffer must not change, nor its pixels while the plug-in reads them. The stroke is then
            // drawn into a copy, which becomes the stroke image. The image's lock for writing from the last check of
            // the pins to the end of the drawing: no OfxImage pins it meanwhile (a BufferPin takes the lock for
            // reading), and a render that got it unpinned reads it before or after the stroke is drawn. The drawing
            // reads the stroke's knobs under that lock (build-up, opacity, the 2.5-brush switch, and the brush size,
            // spacing, hardness, visible portion and pressure in renderStroke()), which may evaluate a Python
            // expression and take the GIL (CP.22). No cycle: the only threads that lock this image are the renders of
            // the paint stroke and this drawing, which take it for short times only and never while they hold the GIL
            // or a knob lock.
            bool pinned = source->isPinned();
            if (!pinned) {
                // (before the lock: ensureBounds() takes it for reading first)
                source->ensureBounds(pixelPointsBbox, true, false, &pinned);
            }
            if (!pinned) {
                strokeImageLock.emplace( source.get() );
                pinned = source->isPinned();
                if (pinned) {
                    strokeImageLock.reset();
                }
            }
            if (pinned) {
                ImagePtr copy;
                source->copyAndResize(pixelPointsBbox, true, false, &copy);
                source = copy;
                *image = source;
                strokeImageLock.emplace( source.get() );
            }
            source->setRoD(mergeRoD);
        }
        copyFromImage = true;
    }

    bool doBuildUp = getBuildupKnob()->getValueAtTime(time);
    double opacity = getOpacity(time);
    std::list<std::list<std::pair<Point, double> > > strokes;
    std::list<std::pair<Point, double> > toScalePoints;
    int pot = 1 << mipmapLevel;
    if (mipmapLevel == 0) {
        toScalePoints = points;
    } else {
        for (std::list<std::pair<Point, double> >::const_iterator it = points.begin(); it != points.end(); ++it) {
            std::pair<Point, double> p = *it;
            p.first.x /= pot;
            p.first.y /= pot;
            toScalePoints.push_back(p);
        }
    }
    strokes.push_back(toScalePoints);

    if ( !usesNatron25Brush(*this, time) ) {
        // the brush in floating point (#2398), over the alpha of the stroke painted so far
        std::vector<float> coverage( (std::size_t)pixelPointsBbox.width() * pixelPointsBbox.height(), 0.f );
        if (copyFromImage) {
            copyImageToCoverage(source.get(), pixelPointsBbox, shapeColor, &coverage);
        }
        distToNext = RotoContextPrivate::renderStrokeCoverage(strokes, distToNext, this, doBuildUp, opacity, time, mipmapLevel, pixelPointsBbox, &coverage);
        convertCoverageToNatronImage<float, 1>(coverage, source.get(), pixelPointsBbox, shapeColor, 1., false);

        return distToNext;
    }

    cairo_format_t cairoImgFormat;
    int srcNComps;
    //For the non build-up case, we use the LIGHTEN compositing operator, which only works on colors
    if ( !doBuildUp || (components.getNumComponents() > 1) ) {
        cairoImgFormat = CAIRO_FORMAT_ARGB32;
        srcNComps = 4;
    } else {
        cairoImgFormat = CAIRO_FORMAT_A8;
        srcNComps = 1;
    }


    ////Allocate the cairo temporary buffer
    CairoImageWrapper imgWrapper;
    std::vector<unsigned char> buf;
    if (copyFromImage) {
        std::size_t stride = cairo_format_stride_for_width( cairoImgFormat, pixelPointsBbox.width() );
        std::size_t memSize = stride * pixelPointsBbox.height();
        buf.resize(memSize);
        std::memset(&buf.front(), 0, sizeof(unsigned char) * memSize);
        convertNatronImageToCairoImage<float, 1>(&buf.front(), srcNComps, stride, source.get(), pixelPointsBbox, pixelPointsBbox, shapeColor);
        imgWrapper.cairoImg = cairo_image_surface_create_for_data(&buf.front(), cairoImgFormat, pixelPointsBbox.width(), pixelPointsBbox.height(),
                                                                  stride);
    } else {
        imgWrapper.cairoImg = cairo_image_surface_create( cairoImgFormat, pixelPointsBbox.width(), pixelPointsBbox.height() );
        cairo_surface_set_device_offset(imgWrapper.cairoImg, -pixelPointsBbox.x1, -pixelPointsBbox.y1);
    }
    if (cairo_surface_status(imgWrapper.cairoImg) != CAIRO_STATUS_SUCCESS) {
        return 0;
    }
    cairo_surface_set_device_offset(imgWrapper.cairoImg, -pixelPointsBbox.x1, -pixelPointsBbox.y1);
    imgWrapper.ctx = cairo_create(imgWrapper.cairoImg);
    //cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD); // creates holes on self-overlapping shapes
    cairo_set_fill_rule(imgWrapper.ctx, CAIRO_FILL_RULE_WINDING);

    // these Roto shapes must be rendered WITHOUT antialias, or the junction between the inner
    // polygon and the feather zone will have artifacts. This is partly due to the fact that cairo
    // meshes are not antialiased.
    // Use a default feather distance of 1 pixel instead!
    // UPDATE: unfortunately, this produces less artifacts, but there are still some remaining (use opacity=0.5 to test)
    // maybe the inner polygon should be made of mesh patterns too?
    cairo_set_antialias(imgWrapper.ctx, CAIRO_ANTIALIAS_NONE);

    QMutexLocker k(&_imp->strokeDotPatternsMutex);
    std::vector<cairo_pattern_t*> dotPatterns = getPatternCache();
    if (mipmapLevelChanged) {
        for (std::size_t i = 0; i < dotPatterns.size(); ++i) {
            if (dotPatterns[i]) {
                cairo_pattern_destroy(dotPatterns[i]);
                dotPatterns[i] = 0;
            }
        }
        dotPatterns.clear();
    }
    if ( dotPatterns.empty() ) {
        dotPatterns.resize(ROTO_PRESSURE_LEVELS);
        for (std::size_t i = 0; i < dotPatterns.size(); ++i) {
            dotPatterns[i] = (cairo_pattern_t*)0;
        }
    }

    distToNext = RotoContextPrivate::renderStroke(imgWrapper.ctx, dotPatterns, strokes, distToNext, this, doBuildUp, opacity, time, mipmapLevel);

    updatePatternCache(dotPatterns);

    assert(cairo_surface_status(imgWrapper.cairoImg) == CAIRO_STATUS_SUCCESS);

    ///A call to cairo_surface_flush() is required before accessing the pixel data
    ///to ensure that all pending drawing operations are finished.
    cairo_surface_flush(imgWrapper.cairoImg);

    //Never use invert while drawing
    const bool inverted = false;
    convertCairoImageToNatronImage_noColor<float, 1>(imgWrapper.cairoImg, srcNComps, source.get(), pixelPointsBbox, shapeColor, 1., inverted, false);

    return distToNext;
} // RotoStrokeItem::renderSingleStroke

namespace {
// The area of r in pixels, in floating point: the width of a saturated box overflows an int
double
pixelArea(const RectI& r)
{
    return r.isNull() ? 0. : ( (double)r.x2 - r.x1 ) * ( (double)r.y2 - r.y1 );
}

// The mask of an item covers its whole box, in pixels, as it always did, unless the box is unreasonable for a render of
// the pixels request: infinite (saturated to the infinite flags of OpenFX: an inverted shape over an infinite source,
// a shape sent close to the line at infinity by a perspective transform, #1942), or more than kMaxMaskAreaRatio times
// as large as the request and as the project format. The mask then covers only the part of the box in the request.
const double kMaxMaskAreaRatio = 4.;

bool
maskIsClippedToRequest(const RectI& pixelBox,
                       const RectI& request,
                       const RectI& format)
{
    return pixelBox.isInfinite() ||
           pixelArea(pixelBox) > kMaxMaskAreaRatio * std::max( pixelArea(request), pixelArea(format) );
}
} // anonymous namespace

// The samples of a curve, one list per segment, and their keys, the index of the segment plus the parameter
// (Bezier::visiblePortionInWindow())
static void
keyedSamples(const std::list<std::list<ParametricPoint> >& curve,
             std::vector<Point>* points,
             std::vector<double>* keys)
{
    std::size_t k = 0;

    for (std::list<std::list<ParametricPoint> >::const_iterator it = curve.begin(); it != curve.end(); ++it, ++k) {
        for (const ParametricPoint& q : *it) {
            const Point p = { q.x, q.y };
            points->push_back(p);
            keys->push_back(k + q.t);
        }
    }
}

// The window, in pixels at mipmapLevel, in which the parts of item far from it (near the line at infinity of a
// perspective extra matrix) are sampled only where they may draw (Bezier::sampleSegmentInWindow()), for a render of
// request: the format of its node joined with request, if request meets it, so that every tile of a render inside the
// format gets the same samples, and so the same dabs and Visible portion (#1954); else request alone. A tile that
// reaches past the format (No Clip, or a region grown by a Mask or a Mix), one that straddles its edge included, gets
// its own samples: the dabs after a part left out may differ from the next tile's by rounding.
static RectI
samplingWindow(const RotoDrawableItem& item,
               unsigned int mipmapLevel,
               const RectI& request)
{
    const RotoContextPtr context = item.getContext();
    if (!context) {
        return request;
    }
    RectI window = context->getInvertedShapesRegion().toPixelEnclosing(mipmapLevel, 1.); // the format of the node
    if ( window.isNull() || !window.intersects(request) ) {
        return request;
    }
    window.merge(request);

    return window;
}

ImagePtr
RotoDrawableItem::renderMaskFromStroke(const ImagePlaneDesc& components,
                                       const double askedTime,
                                       const ViewIdx view,
                                       const ImageBitDepthEnum depth,
                                       const unsigned int mipmapLevel,
                                       const RectD* roi)
{
    // In the Global motion-blur mode, a paint stroke is drawn at the frame, not at the sample times: it is not blurred,
    // as in the reference host (getRenderFrame())
    const double time = dynamic_cast<RotoStrokeItem*>(this) ? getRenderFrame(askedTime) : askedTime;
    NodePtr node = getContext()->getNode();
    ImagePtr image; // = stroke->getStrokeTimePreview();
    // the pixels of the mask that the render needs (the masks are rendered with a pixel aspect ratio of 1, below), or
    // without roi the project format, to which an unreasonable box is clipped (maskIsClippedToRequest())
    RectI format;
    {
        Format f;
        node->getApp()->getProject()->getProjectDefaultFormat(&f);
        format = f.toCanonicalFormat().toPixelEnclosing(mipmapLevel, 1.);
    }
    const RectI request = roi ? roi->toPixelEnclosing(mipmapLevel, 1.) : format;
    if ( roi && request.isNull() ) {
        return ImagePtr(); // no pixel needed
    }

    ///compute an enhanced hash different from the one of the merge node of the item in order to differentiate within the cache
    ///the output image of the node and the mask image.
    U64 rotoHash;
    {
        Hash64 hash;
        U64 mergeNodeHash = getMergeNode()->getEffectInstance()->getRenderHash();
        hash.append(mergeNodeHash);
        hash.computeHash();
        rotoHash = hash.value();
        assert(mergeNodeHash != rotoHash);
    }
    std::unique_ptr<ImageKey> key( new ImageKey(this,
                                                  rotoHash,
                                                  /*frameVaryingOrAnimated=*/ true,
                                                  time,
                                                  view,
                                                  /*pixelAspect=*/ 1.,
                                                  /*draftMode=*/ false,
                                                  /*fullScaleWithDownscaleInputs=*/ false,
                                                  /*thumbnail=*/ false) );

    {
        QReadLocker k(&_imp->cacheAccessMutex);
        // The colour channels of a mask are its alpha (renderMaskInternal()), but a cached mask with fewer channels
        // than asked would be converted up with black colour channels: the Alpha mask that Premultiply by the shapes
        // asks for, then the RGBA one that the item's effect asks for. When there is such a mask, only a cached mask
        // with the channels asked, at this level, is used (and returned below if it covers the pixels needed);
        // otherwise the mask is rendered with those channels (below), next to the other.
        bool lacksChannels = false;
        ImagePtr asked;
        {
            ImageList cached;
            appPTR->getImage(*key, &cached);
            for (const ImagePtr& c : cached) {
                if ( (int)c->getComponentsCount() < components.getNumComponents() ) {
                    lacksChannels = true;
                } else if ( !asked && (c->getComponents() == components) && (c->getMipmapLevel() == mipmapLevel) &&
                            (c->getBitDepth() == depth) && !c->getBounds().isNull() ) {
                    asked = c;
                }
            }
        }
        if (lacksChannels) {
            image = asked;
        } else {
            node->getEffectInstance()->getImageFromCacheAndConvertIfNeeded(true, eStorageModeRAM, *key, mipmapLevel, NULL, NULL, depth, components, EffectInstance::InputImagesMap(), RenderStatsPtr(), &image);
        }
    }

    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>(this);
    Bezier* isBezier = dynamic_cast<Bezier*>(this);
    // the times at which the shape is rendered: several over the shutter if it is motion blurred (#2400)
    const std::vector<double> sampleTimes = isBezier ? isBezier->getMotionBlurSampleTimes(time) : std::vector<double>(1, time);

#ifdef NATRON_ROTO_INVERTIBLE
    const bool inverted = getInverted(time);
#else
    const bool inverted = false;
#endif

    // The box of the item, from its control points (a stroke's box from its points is below), which says whether the
    // mask is clipped to the request (maskIsClippedToRequest()) before the stroke is sampled: its parts far from the
    // mask are then sampled only where they may draw in it.
    RectD rotoBbox;
    if (isStroke) {
        rotoBbox = isStroke->getBoundingBox(time);
    } else if (isBezier) {
        rotoBbox = isBezier->getBoundingBox(time); // over the shutter if it is motion blurred
    }
    if (inverted) {
        // an inverted shape covers the format of the node outside the shape, as in the reference host (#2804), and
        // nothing past it
        rotoBbox = getContext()->getInvertedShapesRegion();
    }
    const bool clipped = maskIsClippedToRequest(rotoBbox.toPixelEnclosing(mipmapLevel, 1.), request, format);

    // The cached mask is returned if it has the pixels needed: its whole box (its RoD, the same box as below, since
    // the key is the same), or the part of an unreasonable box in the request. Otherwise it is rendered again (below).
    RectI cachedBounds;
    if (image) {
        const RectI cachedBox = image->getRoD().toPixelEnclosing(mipmapLevel, 1.);
        const RectI needed = clipped ? cachedBox.intersect(request) : cachedBox;
        if ( needed.isNull() || image->getBounds().contains(needed) ) {
            return image;
        }
        cachedBounds = image->getBounds();
    }

    // The mask covers the box, or if it is unreasonable only its part in the request, and in the cached mask that it
    // replaces unless they are far apart: the mask then covers only the request, so that two renders far apart (two
    // viewers, a downstream transform) don't make it cover the huge box between them.
    RectI wanted;
    if (clipped) {
        wanted = request;
        if ( !cachedBounds.isNull() ) {
            RectI both = request;
            both.merge(cachedBounds);
            if ( pixelArea(both) <= 2. * ( pixelArea(request) + pixelArea(cachedBounds) ) ) {
                wanted = both;
            }
        }
    }

    std::list<std::list<std::pair<Point, double> > > strokes;
    // with a window, the Visible portion of each stroke, cut where it is without the window (renderStroke())
    std::vector<std::pair<double, double> > visiblePortions;
    if (isStroke) {
        // the parts of the stroke far from the mask are sampled only where they may draw in it. The box of those
        // samples depends on the window (the stroke between the ends of a part left out may go beyond it): a clipped
        // mask keeps the box of the stroke (above), the one that the cached mask is checked against.
        if (clipped) {
            const RectD strokeWindow = samplingWindow(*this, mipmapLevel, wanted).toCanonical_noClipping(mipmapLevel, 1.);
            RectD samplesBox;
            isStroke->evaluateStroke(mipmapLevel, time, &strokes, &samplesBox, &strokeWindow, &visiblePortions);
        } else {
            rotoBbox = RectD();
            isStroke->evaluateStroke(mipmapLevel, time, &strokes, &rotoBbox, NULL); // a stroke is never inverted
        }
    } else if (isBezier) {
        if ( isBezier->isOpenBezier() && usesNatron25Brush(*isBezier, time) ) {
            // painted with the brush, as in Natron 2.5 (the others are drawn as a ribbon, renderOpenSplineCoverage()):
            // the parts of the curve far from the mask are sampled only where they may draw in it
            // (the window in pixels, expanded by the radius of the dabs and the margin of
            // RotoContextPrivate::dabsToSkip())
            RectD curveWindow;
            if (clipped) {
                double margin = getBrushSizeKnob()->getValueAtTime(time) / 2.;
                if (mipmapLevel != 0) {
                    margin /= (1 << mipmapLevel);
                }
                margin += 4.;
                const RectI window = samplingWindow(*this, mipmapLevel, wanted);
                curveWindow = RectD(window.x1 - margin, window.y1 - margin, window.x2 + margin, window.y2 + margin);
            }
            std::list<std::list<ParametricPoint> > decastelJauPolygon;
            isBezier->evaluateAtTime_DeCasteljau_autoNbPoints(false, time, mipmapLevel, &decastelJauPolygon, 0, clipped ? &curveWindow : NULL);
            std::list<std::pair<Point, double> > points;
            for (std::list<std::list<ParametricPoint> > ::iterator it = decastelJauPolygon.begin(); it != decastelJauPolygon.end(); ++it) {
                for (std::list<ParametricPoint>::iterator it2 = it->begin(); it2 != it->end(); ++it2) {
                    Point p = {it2->x, it2->y};
                    points.push_back( std::make_pair(p, 1.) );
                }
            }
            if ( !points.empty() ) {
                strokes.push_back(points);
                KnobDoublePtr visiblePortionKnob = getBrushVisiblePortionKnob();
                const double start = visiblePortionKnob->getValueAtTime(time, 0);
                const double end = visiblePortionKnob->getValueAtTime(time, 1);
                if ( clipped && ( (start > 0.) || (end < 1.) ) && (end > start) &&
                     !isBezier->isNearWindow(time, mipmapLevel, curveWindow) ) {
                    // cut where the curve sampled without the window is cut, by count of samples
                    std::list<std::list<ParametricPoint> > freePolygon;
                    isBezier->evaluateAtTime_DeCasteljau_autoNbPoints(false, time, mipmapLevel, &freePolygon, 0, NULL);
                    std::vector<Point> freePoints, windowPoints;
                    std::vector<double> freeKeys, windowKeys;
                    keyedSamples(freePolygon, &freePoints, &freeKeys);
                    keyedSamples(decastelJauPolygon, &windowPoints, &windowKeys);
                    visiblePortions.push_back( Bezier::visiblePortionInWindow(freePoints, freeKeys, windowPoints, windowKeys, start, end, true) );
                }
            }
        }
    }

    RectI pixelRod = rotoBbox.toPixelEnclosing(mipmapLevel, 1.);
    if (clipped) {
        pixelRod = pixelRod.intersect(wanted);
        if ( pixelRod.isNull() ) {
            return ImagePtr();
        }
    }

    ImageParamsPtr params = Image::makeParams( rotoBbox,
                                                               pixelRod,
                                                               1., // par
                                                               mipmapLevel,
                                                               false,
                                                               components,
                                                               depth,
                                                               node->getEffectInstance()->getPremult(),
                                                               node->getEffectInstance()->getFieldingOrder() );
    /*
       At this point we take the cacheAccessMutex so that no other thread can retrieve this image from the cache while it has not been
       finished rendering. You might wonder why we do this differently here than in EffectInstance::renderRoI, this is because we do not use
       the trimap and notification system here in the rotocontext, which would be to much just for this small object, rather we just lock
       it once, which is fine.
     */
    QWriteLocker k(&_imp->cacheAccessMutex);
    {
        // The masks of this level cached meanwhile by other threads, or before: one that covers these bounds is
        // returned, the others lack pixels and are replaced by this one (a render that holds one keeps it alive).
        ImageList cached;
        appPTR->getImage(*key, &cached);
        for (const ImagePtr& c : cached) {
            if ( (c->getMipmapLevel() != mipmapLevel) || (c->getBitDepth() != depth) || (c->getComponents() != components) ) {
                continue;
            }
            if ( c->getBounds().contains(pixelRod) ) {
                return c;
            }
            appPTR->removeFromNodeCache(c);
        }
    }
    image.reset();
    appPTR->getImageOrCreate(*key, params, &image);
    if (!image) {
        std::stringstream ss;
        ss << "Failed to allocate an image of ";
        std::size_t size = params->getStorageInfo().bounds.area() * params->getStorageInfo().numComponents * params->getStorageInfo().dataTypeSize;
        ss << printAsRAM( size ).toStdString();
        Dialogs::errorDialog( tr("Out of memory").toStdString(), ss.str() );

        return image;
    }

    ///Does nothing if image is already alloc
    image->allocateMemory();


    image = renderMaskInternal(pixelRod, components, sampleTimes, time, inverted, depth, mipmapLevel, strokes,
                               visiblePortions.empty() ? NULL : &visiblePortions, image);

    return image;
} // RotoDrawableItem::renderMaskFromStroke

ImagePtr
RotoDrawableItem::renderMaskInternal(const RectI & roi,
                                     const ImagePlaneDesc& components,
                                     const std::vector<double>& sampleTimes,
                                     const double time,
                                     const bool inverted,
                                     const ImageBitDepthEnum depth,
                                     const unsigned int mipmapLevel,
                                     const std::list<std::list<std::pair<Point, double> > >& strokes,
                                     const std::vector<std::pair<double, double> >* visiblePortions,
                                     const ImagePtr &image)
{
    NodePtr node = getContext()->getNode();
    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>(this);
    Bezier* isBezier = dynamic_cast<Bezier*>(this);
    cairo_format_t cairoImgFormat;
    int srcNComps;
    bool doBuildUp = true;

    if (isStroke) {
        // paint strokes are not motion blurred
        assert(sampleTimes.size() == 1);

        doBuildUp = getBuildupKnob()->getValueAtTime(time);
        //For the non build-up case, we use the LIGHTEN compositing operator, which only works on colors
        if ( !doBuildUp || (components.getNumComponents() > 1) ) {
            cairoImgFormat = CAIRO_FORMAT_ARGB32;
            srcNComps = 4;
        } else {
            cairoImgFormat = CAIRO_FORMAT_A8;
            srcNComps = 1;
        }
    } else {
        cairoImgFormat = CAIRO_FORMAT_A8;
        srcNComps = 1;
    }


    double shapeColor[3];
    getColor(time, shapeColor);

    double opacity = getOpacity(time);

    assert(isStroke || isBezier);
    const bool isPaintStroke = isStroke || !isBezier || isBezier->isOpenBezier();
    if ( isPaintStroke && !usesNatron25Brush(*this, time) ) {
        std::vector<float> coverage( (std::size_t)roi.width() * roi.height(), 0.f );
        if (isBezier) {
            // an open shape: its ribbon, as the reference host's open splines (#2330)
            RotoContextPrivate::renderOpenSplineCoverage(isBezier, time, sampleTimes, mipmapLevel, roi, &coverage);
            convertCoverageToImage(coverage, image.get(), roi, shapeColor, opacity, inverted, depth);
        } else {
            // the brush in floating point (#2398), without cairo
            RotoContextPrivate::renderStrokeCoverage(strokes, 0, this, doBuildUp, opacity, time, mipmapLevel, roi, &coverage,
                                                     visiblePortions);
            convertCoverageToImage(coverage, image.get(), roi, shapeColor, 1., inverted, depth);
        }

        return image;
    }

    ////Allocate the cairo temporary buffer
    CairoImageWrapper imgWrapper;

    imgWrapper.cairoImg = cairo_image_surface_create( cairoImgFormat, roi.width(), roi.height() );
    cairo_surface_set_device_offset(imgWrapper.cairoImg, -roi.x1, -roi.y1);
    if (cairo_surface_status(imgWrapper.cairoImg) != CAIRO_STATUS_SUCCESS) {
        return image;
    }
    imgWrapper.ctx = cairo_create(imgWrapper.cairoImg);
    //cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD); // creates holes on self-overlapping shapes
    cairo_set_fill_rule(imgWrapper.ctx, CAIRO_FILL_RULE_WINDING);

    // these Roto shapes must be rendered WITHOUT antialias, or the junction between the inner
    // polygon and the feather zone will have artifacts. This is partly due to the fact that cairo
    // meshes are not antialiased.
    // Use a default feather distance of 1 pixel instead!
    // UPDATE: unfortunately, this produces less artifacts, but there are still some remaining (use opacity=0.5 to test)
    // maybe the inner polygon should be made of mesh patterns too?
    // (The shapes computed in floating point, renderBezierCoverage(), antialias their edge in a pass of their own,
    // #2395.)
    cairo_set_antialias(imgWrapper.ctx, CAIRO_ANTIALIAS_NONE);


    if (isPaintStroke) {
        std::vector<cairo_pattern_t*> dotPatterns(ROTO_PRESSURE_LEVELS);
        for (std::size_t i = 0; i < dotPatterns.size(); ++i) {
            dotPatterns[i] = (cairo_pattern_t*)0;
        }
        RotoContextPrivate::renderStroke(imgWrapper.ctx, dotPatterns, strokes, 0, this, doBuildUp, opacity, time, mipmapLevel,
                                         visiblePortions);

        for (std::size_t i = 0; i < dotPatterns.size(); ++i) {
            if (dotPatterns[i]) {
                cairo_pattern_destroy(dotPatterns[i]);
                dotPatterns[i] = 0;
            }
        }
    } else if (isBezier->getFeatherFallOffCurve(time) != eRotoFeatherFallOffCurveNatron25) {
        // the feather in floating point (#2394)
        std::vector<float> coverage( (std::size_t)roi.width() * roi.height(), 0.f );
        RotoContextPrivate::renderBezierCoverage(imgWrapper.ctx, isBezier, time, sampleTimes, mipmapLevel, roi, &coverage);
        convertCoverageToImage(coverage, image.get(), roi, shapeColor, opacity, inverted, depth);

        return image;
    } else if (sampleTimes.size() == 1) {
        RotoContextPrivate::renderBezier(imgWrapper.ctx, isBezier, opacity, time, sampleTimes.front(), mipmapLevel);
    } else {
        // motion blur (#2400): the average of the shape rendered at each time
        // (summed in double and divided once, so that a pixel that every render covers is exactly 1)
        std::vector<double> sum( (std::size_t)roi.width() * roi.height(), 0. );
        for (double t : sampleTimes) {
            cairo_save(imgWrapper.ctx);
            cairo_set_operator(imgWrapper.ctx, CAIRO_OPERATOR_CLEAR);
            cairo_paint(imgWrapper.ctx);
            cairo_restore(imgWrapper.ctx);
            RotoContextPrivate::renderBezier(imgWrapper.ctx, isBezier, opacity, time, t, mipmapLevel);
            cairo_surface_flush(imgWrapper.cairoImg);
            const unsigned char* data = cairo_image_surface_get_data(imgWrapper.cairoImg);
            const int stride = cairo_image_surface_get_stride(imgWrapper.cairoImg);
            for (int y = 0; y < roi.height(); ++y) {
                for (int x = 0; x < roi.width(); ++x) {
                    sum[(std::size_t)y * roi.width() + x] += data[y * stride + x] / 255.;
                }
            }
        }
        std::vector<float> coverage( sum.size() );
        for (std::size_t i = 0; i < sum.size(); ++i) {
            coverage[i] = (float)(sum[i] / sampleTimes.size());
        }
        convertCoverageToImage(coverage, image.get(), roi, shapeColor, opacity, inverted, depth);

        return image;
    }

    bool useOpacityToConvert = (isBezier != 0);


    switch (depth) {
    case eImageBitDepthFloat:
        convertCairoImageToNatronImage_noColor<float, 1>(imgWrapper.cairoImg, srcNComps, image.get(), roi, shapeColor, opacity, inverted, useOpacityToConvert);
        break;
    case eImageBitDepthByte:
        convertCairoImageToNatronImage_noColor<unsigned char, 255>(imgWrapper.cairoImg, srcNComps,  image.get(), roi, shapeColor, opacity, inverted,  useOpacityToConvert);
        break;
    case eImageBitDepthShort:
        convertCairoImageToNatronImage_noColor<unsigned short, 65535>(imgWrapper.cairoImg, srcNComps, image.get(), roi, shapeColor, opacity, inverted, useOpacityToConvert);
        break;
    case eImageBitDepthHalf:
    case eImageBitDepthNone:
        assert(false);
        break;
    }


    assert(cairo_surface_status(imgWrapper.cairoImg) == CAIRO_STATUS_SUCCESS);

    ///A call to cairo_surface_flush() is required before accessing the pixel data
    ///to ensure that all pending drawing operations are finished.
    cairo_surface_flush(imgWrapper.cairoImg);

    return image;
} // RotoDrawableItem::renderMaskInternal

static inline
double
hardnessGaussLookup(double f)
{
    //2 hyperbolas + 1 parabola to approximate a gauss function
    if (f < -0.5) {
        f = -1. - f;

        return (2. * f * f);
    }

    if (f < 0.5) {
        return (1. - 2. * f * f);
    }
    f = 1. - f;

    return (2. * f * f);
}

void
RotoContextPrivate::renderDot(cairo_t* cr,
                              std::vector<cairo_pattern_t*>* dotPatterns,
                              const Point &center,
                              double internalDotRadius,
                              double externalDotRadius,
                              double pressure,
                              bool doBuildUp,
                              const std::vector<std::pair<double, double> >& opacityStops,
                              double opacity)
{
    if ( !opacityStops.empty() ) {
        cairo_pattern_t* pattern;
        // sometimes, Qt gives a pressure level > 1... so we clamp it
        int pressureInt = int(std::max( 0., std::min(pressure, 1.) ) * (ROTO_PRESSURE_LEVELS - 1) + 0.5);
        assert(pressureInt >= 0 && pressureInt < ROTO_PRESSURE_LEVELS);
        if (dotPatterns && (*dotPatterns)[pressureInt]) {
            pattern = (*dotPatterns)[pressureInt];
        } else {
            pattern = cairo_pattern_create_radial(0, 0, internalDotRadius, 0, 0, externalDotRadius);
            for (std::size_t i = 0; i < opacityStops.size(); ++i) {
                if (doBuildUp) {
                    cairo_pattern_add_color_stop_rgba(pattern, opacityStops[i].first, 1., 1., 1., opacityStops[i].second);
                } else {
                    cairo_pattern_add_color_stop_rgba(pattern, opacityStops[i].first, opacityStops[i].second, opacityStops[i].second, opacityStops[i].second, 1);
                }
            }
        }
        cairo_translate(cr, center.x, center.y);
        cairo_set_source(cr, pattern);
        cairo_translate(cr, -center.x, -center.y);
        if ( !dotPatterns || ( (*dotPatterns)[pressureInt] != pattern ) ) {
            // made for this dot: cr holds it as its source until the next one
            cairo_pattern_destroy(pattern);
        }
    } else {
        if (doBuildUp) {
            cairo_set_source_rgba(cr, 1., 1., 1., opacity);
        } else {
            cairo_set_source_rgba(cr, opacity, opacity, opacity, 1.);
        }
    }
    // the dot may be partly or wholly outside the image: the mask of a shape whose box is unreasonable covers only the
    // RoI (RotoDrawableItem::renderMaskFromStroke())
    cairo_arc(cr, center.x, center.y, externalDotRadius, 0, M_PI * 2);
    cairo_fill(cr);
}

static void
getRenderDotParams(double alpha,
                   double brushSizePixel,
                   double brushHardness,
                   double brushSpacing,
                   double pressure,
                   bool pressureAffectsOpacity,
                   bool pressureAffectsSize,
                   bool pressureAffectsHardness,
                   double* internalDotRadius,
                   double* externalDotRadius,
                   double * spacing,
                   std::vector<std::pair<double, double> >* opacityStops)
{
    if (pressureAffectsSize) {
        brushSizePixel *= pressure;
    }
    if (pressureAffectsHardness) {
        brushHardness *= pressure;
    }
    if (pressureAffectsOpacity) {
        alpha *= pressure;
    }

    *internalDotRadius = std::max(brushSizePixel * brushHardness, 1.) / 2.;
    *externalDotRadius = std::max(brushSizePixel, 1.) / 2.;
    *spacing = *externalDotRadius * 2. * brushSpacing;


    opacityStops->clear();

    double exp = brushHardness != 1.0 ?  0.4 / (1.0 - brushHardness) : 0.;
    const int maxStops = 8;
    double incr = 1. / maxStops;

    if (brushHardness != 1.) {
        for (double d = 0; d <= 1.; d += incr) {
            double o = hardnessGaussLookup( std::pow(d, exp) );
            opacityStops->push_back( std::make_pair(d, o * alpha) );
        }
    }
}

double
RotoContextPrivate::renderStroke(cairo_t* cr,
                                 std::vector<cairo_pattern_t*>& dotPatterns,
                                 const std::list<std::list<std::pair<Point, double> > >& strokes,
                                 double distToNext,
                                 const RotoDrawableItem* stroke,
                                 bool doBuildup,
                                 double alpha,
                                 double time,
                                 unsigned int mipmapLevel,
                                 const std::vector<std::pair<double, double> >* visiblePortions)
{
    if ( strokes.empty() ) {
        return distToNext;
    }
    assert( !visiblePortions || visiblePortions->size() == strokes.size() );

    if ( !stroke || !stroke->isActivated(time) ) {
        return distToNext;
    }

    assert(dotPatterns.size() == ROTO_PRESSURE_LEVELS);

    KnobDoublePtr brushSizeKnob = stroke->getBrushSizeKnob();
    double brushSize = brushSizeKnob->getValueAtTime(time);
    KnobDoublePtr brushSpacingKnob = stroke->getBrushSpacingKnob();
    double brushSpacing = brushSpacingKnob->getValueAtTime(time);
    if (brushSpacing == 0.) {
        return distToNext;
    }


    brushSpacing = std::max(brushSpacing, 0.05);

    KnobDoublePtr brushHardnessKnob = stroke->getBrushHardnessKnob();
    double brushHardness = brushHardnessKnob->getValueAtTime(time);
    KnobDoublePtr visiblePortionKnob = stroke->getBrushVisiblePortionKnob();
    double writeOnStart = visiblePortionKnob->getValueAtTime(time, 0);
    double writeOnEnd = visiblePortionKnob->getValueAtTime(time, 1);
    if ( (writeOnEnd - writeOnStart) <= 0. ) {
        return distToNext;
    }

    KnobBoolPtr pressureOpacityKnob = stroke->getPressureOpacityKnob();
    KnobBoolPtr pressureSizeKnob = stroke->getPressureSizeKnob();
    KnobBoolPtr pressureHardnessKnob = stroke->getPressureHardnessKnob();
    bool pressureAffectsOpacity = pressureOpacityKnob->getValueAtTime(time);
    bool pressureAffectsSize = pressureSizeKnob->getValueAtTime(time);
    bool pressureAffectsHardness = pressureHardnessKnob->getValueAtTime(time);
    double brushSizePixel = brushSize;
    if (mipmapLevel != 0) {
        brushSizePixel = std::max( 1., brushSizePixel / (1 << mipmapLevel) );
    }
    cairo_set_operator(cr, doBuildup ? CAIRO_OPERATOR_OVER : CAIRO_OPERATOR_LIGHTEN);
    // the pixels of the image (the surface of cr, at the coordinates of the strokes)
    RectI bounds;
    {
        double x1, y1, x2, y2;
        cairo_clip_extents(cr, &x1, &y1, &x2, &y2);
        bounds = RectI( (int)std::floor(x1), (int)std::floor(y1), (int)std::ceil(x2), (int)std::ceil(y2) );
    }


    std::size_t strokeIndex = 0;
    for (std::list<std::list<std::pair<Point, double> > >::const_iterator strokeIt = strokes.begin(); strokeIt != strokes.end(); ++strokeIt, ++strokeIndex) {
        const double strokeStart = visiblePortions ? (*visiblePortions)[strokeIndex].first : writeOnStart;
        const double strokeEnd = visiblePortions ? (*visiblePortions)[strokeIndex].second : writeOnEnd;
        if (strokeEnd <= strokeStart) {
            continue; // nothing of it in the visible portion
        }
        int firstPoint = (int)std::floor( (strokeIt->size() * strokeStart) );
        int endPoint = (int)std::ceil( (strokeIt->size() * strokeEnd) );
        assert( firstPoint >= 0 && firstPoint < (int)strokeIt->size() && endPoint > firstPoint && endPoint <= (int)strokeIt->size() );


        ///The visible portion of the paint's stroke with points adjusted to pixel coordinates
        std::list<std::pair<Point, double> > visiblePortion;
        std::list<std::pair<Point, double> >::const_iterator startingIt = strokeIt->begin();
        std::list<std::pair<Point, double> >::const_iterator endingIt = strokeIt->begin();
        std::advance(startingIt, firstPoint);
        std::advance(endingIt, endPoint);
        for (std::list<std::pair<Point, double> >::const_iterator it = startingIt; it != endingIt; ++it) {
            visiblePortion.push_back(*it);
        }
        if ( visiblePortion.empty() ) {
            return distToNext;
        }

        std::list<std::pair<Point, double> >::iterator it = visiblePortion.begin();

        if (visiblePortion.size() == 1) {
            double internalDotRadius, externalDotRadius, spacing;
            std::vector<std::pair<double, double> > opacityStops;
            getRenderDotParams(alpha, brushSizePixel, brushHardness, brushSpacing, it->second, pressureAffectsOpacity, pressureAffectsSize, pressureAffectsHardness, &internalDotRadius, &externalDotRadius, &spacing, &opacityStops);
            renderDot(cr, &dotPatterns, it->first, internalDotRadius, externalDotRadius, it->second, doBuildup, opacityStops, alpha);
            continue;
        }

        std::list<std::pair<Point, double> >::iterator next = it;
        ++next;

        while ( next != visiblePortion.end() ) {
            //Render for each point a dot. Spacing is a percentage of brushSize:
            //Spacing at 1 means no dot is overlapping another (so the spacing is in fact brushSize)
            //Spacing at 0 we do not render the stroke

            double dist = std::sqrt( (next->first.x - it->first.x) * (next->first.x - it->first.x) +  (next->first.y - it->first.y) * (next->first.y - it->first.y) );

            // A long segment outside the image (e.g. the chord of a part of the stroke near the line at infinity of a
            // perspective extra matrix) may hold billions of dots, which draw nothing: they are skipped at once, at the
            // spacing of the mean pressure of the segment (the spacing changes along it only if the pressure changes the
            // size). The segments of an ordinary stroke, sampled a few pixels apart, have fewer dots, which are drawn
            // one by one as they always were.
            {
                double internalDotRadius, externalDotRadius, spacing;
                std::vector<std::pair<double, double> > opacityStops;
                getRenderDotParams(alpha, brushSizePixel, brushHardness, brushSpacing, (it->second + next->second) / 2., pressureAffectsOpacity,
                                   pressureAffectsSize, pressureAffectsHardness, &internalDotRadius, &externalDotRadius, &spacing, &opacityStops);
                // a dot draws within its external radius, at most that of the largest pressure, which is at an end
                const double margin = std::max( brushSizePixel * std::max( 1., std::max(it->second, next->second) ), 1. ) / 2. + 3.;
                distToNext += RotoContext::strokeDabsToSkip(it->first, next->first, dist, distToNext, spacing, margin, bounds) * spacing;
            }

            // while the next point can be drawn on this segment, draw a point and advance
            while (distToNext <= dist) {
                double a = dist == 0. ? 0. : distToNext / dist;
                Point center = {
                    it->first.x * (1 - a) + next->first.x * a,
                    it->first.y * (1 - a) + next->first.y * a
                };
                double pressure = it->second * (1 - a) + next->second * a;

                // draw the dot
                double internalDotRadius, externalDotRadius, spacing;
                std::vector<std::pair<double, double> > opacityStops;
                getRenderDotParams(alpha, brushSizePixel, brushHardness, brushSpacing, pressure, pressureAffectsOpacity, pressureAffectsSize, pressureAffectsHardness, &internalDotRadius, &externalDotRadius, &spacing, &opacityStops);
                renderDot(cr, &dotPatterns, center, internalDotRadius, externalDotRadius, pressure, doBuildup, opacityStops, alpha);

                distToNext += spacing;
            }

            // go to the next segment
            distToNext -= dist;
            ++next;
            ++it;
        }
    }


    return distToNext;
} // RotoContextPrivate::renderStroke

namespace {
// A dab is drawn where the distance along the stroke reaches the next dab, within this many pixels: the sum of the
// spacings is not exact in binary, and a stroke whose length is a multiple of the spacing would lose its last dab
// (#2419)
const double kStrokeDabTolerance = 1e-6;

// A dab of the brush, as the reference host draws it (#2398): the dab is sampled at the integer offsets (i, j) from its
// centre, at the distance d: 1 up to the radius times the hardness (the core), then exp(-3 pi t), where t goes from 0
// at the core to 1 at the radius (t = (d^2 - core^2) / (radius^2 - core^2)), and 0 from the radius on. Those samples
// are drawn at the centre of the dab by bilinear interpolation.
class BrushDab
{
public:
    // Samples the dab of that radius and hardness, unless it is the last one sampled
    void setShape(double radius,
                  double hardness)
    {
        hardness = std::min(std::max(hardness, 0.), 1.);
        if ( !_samples.empty() && (radius == _radius) && (hardness == _hardness) ) {
            return;
        }
        _radius = radius;
        _hardness = hardness;
        _k = std::max(0, (int)std::ceil(radius) - 1); // the samples are at the offsets -k..k
        _n = 2 * _k + 1;
        const double radius2 = radius * radius;
        const double core2 = (radius * hardness) * (radius * hardness);
        _samples.assign( (std::size_t)_n * _n, 0. );
        for (int j = -_k; j <= _k; ++j) {
            for (int i = -_k; i <= _k; ++i) {
                const double d2 = (double)(i * i + j * j);
                if (d2 < radius2) {
                    _samples[(std::size_t)(j + _k) * _n + (i + _k)] = (d2 <= core2) ? 1. : std::exp( -3. * M_PI * (d2 - core2) / (radius2 - core2) );
                }
            }
        }
    }

    // Draws the dab at center into alpha (bounds.width() x bounds.height() values, by rows from the bottom one). With
    // build-up, the dab of alpha opacity times its value goes over the alpha; without, the largest of the two is kept.
    void draw(const Point& center,
              double opacity,
              bool buildUp,
              const RectI& bounds,
              std::vector<float>* alpha) const
    {
        if ( !(_radius > 0.) || !(opacity > 0.) || bounds.isNull() ) {
            return;
        }
        // the pixels whose centre is less than one sample away from a sample
        const int x1 = std::max( bounds.x1, (int)std::floor(center.x - _k - 1.5) );
        const int x2 = std::min( bounds.x2, (int)std::ceil(center.x + _k + 1.5) );
        const int y1 = std::max( bounds.y1, (int)std::floor(center.y - _k - 1.5) );
        const int y2 = std::min( bounds.y2, (int)std::ceil(center.y + _k + 1.5) );
        const int width = bounds.width();
        for (int y = y1; y < y2; ++y) {
            // the position of the pixel centre among the samples
            const double v = y + 0.5 - center.y + _k;
            const int j = (int)std::floor(v);
            const double fv = v - j;
            float* row = &(*alpha)[(std::size_t)(y - bounds.y1) * width];
            for (int x = x1; x < x2; ++x) {
                const double u = x + 0.5 - center.x + _k;
                const int i = (int)std::floor(u);
                const double fu = u - i;
                const double value = (1. - fv) * ( (1. - fu) * sample(i, j) + fu * sample(i + 1, j) ) +
                                     fv * ( (1. - fu) * sample(i, j + 1) + fu * sample(i + 1, j + 1) );
                if (value > 0.) {
                    const double a = opacity * value;
                    float& dst = row[x - bounds.x1];
                    dst = buildUp ? (float)(dst + a * (1. - dst)) : std::max( dst, (float)a );
                }
            }
        }
    }

private:
    double sample(int i,
                  int j) const
    {
        return ( (i < 0) || (i >= _n) || (j < 0) || (j >= _n) ) ? 0. : _samples[(std::size_t)j * _n + i];
    }

    double _radius = 0.;
    double _hardness = 0.;
    int _k = 0;
    int _n = 0;
    std::vector<double> _samples; // by rows, from the offset -k
};

} // anonymous namespace

double
RotoContext::strokeDabsToSkip(const Point& p,
                              const Point& q,
                              double dist,
                              double distToNext,
                              double spacing,
                              double margin,
                              const RectI& bounds)
{
    // the number of dabs on a segment from which they are skipped at once if the segment is outside the image: the
    // dabs of the segments of an ordinary stroke, sampled a few pixels apart, are fewer, and are drawn one by one as
    // they always were, so that their positions don't change
    const double kManyDabs = 1024.;

    if ( !(spacing > 0.) || (distToNext > dist) || ( (dist - distToNext) / spacing <= kManyDabs ) ) {
        return 0.;
    }
    // whether the segment is farther than margin from bounds (all on one side of it)
    const bool outside = std::max(p.x, q.x) < bounds.x1 - margin || std::min(p.x, q.x) > bounds.x2 + margin ||
                         std::max(p.y, q.y) < bounds.y1 - margin || std::min(p.y, q.y) > bounds.y2 + margin;

    return outside ? std::floor( (dist - distToNext) / spacing ) + 1. : 0.;
}

double
RotoContext::walkStrokeDabs(const std::list<std::list<std::pair<Point, double> > >& strokes,
                            double distToNext,
                            const RotoDrawableItem* stroke,
                            double time,
                            unsigned int mipmapLevel,
                            const RectI& bounds,
                            const std::vector<std::pair<double, double> >* visiblePortions,
                            const std::function<void(const Point& center, double pressure)>& dab)
{
    assert( !visiblePortions || visiblePortions->size() == strokes.size() );
    if ( strokes.empty() || !stroke || !stroke->isActivated(time) ) {
        return distToNext;
    }
    double brushSpacing = stroke->getBrushSpacingKnob()->getValueAtTime(time);
    if (brushSpacing == 0.) {
        return distToNext;
    }
    brushSpacing = std::max(brushSpacing, 0.05);
    KnobDoublePtr visiblePortionKnob = stroke->getBrushVisiblePortionKnob();
    const double writeOnStart = visiblePortionKnob->getValueAtTime(time, 0);
    const double writeOnEnd = visiblePortionKnob->getValueAtTime(time, 1);
    if ( (writeOnEnd - writeOnStart) <= 0. ) {
        return distToNext;
    }
    double brushSizePixel = stroke->getBrushSizeKnob()->getValueAtTime(time);
    if (mipmapLevel != 0) {
        brushSizePixel = std::max( 1., brushSizePixel / (1 << mipmapLevel) );
    }
    // the dabs are spaced by the size of the brush, whatever the pressure (#2421)
    const double spacing = brushSizePixel * brushSpacing;

    std::size_t strokeIndex = 0;
    for (std::list<std::list<std::pair<Point, double> > >::const_iterator strokeIt = strokes.begin(); strokeIt != strokes.end(); ++strokeIt, ++strokeIndex) {
        const std::list<std::pair<Point, double> >& points = *strokeIt;
        const double strokeStart = visiblePortions ? (*visiblePortions)[strokeIndex].first : writeOnStart;
        const double strokeEnd = visiblePortions ? (*visiblePortions)[strokeIndex].second : writeOnEnd;
        if ( points.empty() ) {
            continue;
        }
        if (points.size() == 1) {
            dab(points.front().first, points.front().second);
            continue;
        }
        // The visible portion (#2422), as the reference host draws it: the dabs are where they are on the whole stroke,
        // spacing apart from its start, and a dab is drawn if the stretch of the stroke from it to the next one is in
        // the visible portion; up to the end of the stroke, its last point included, if the visible portion ends there.
        double length = 0.;
        std::list<std::pair<Point, double> >::const_iterator it = points.begin();
        std::list<std::pair<Point, double> >::const_iterator next = it;
        for (++next; next != points.end(); ++it, ++next) {
            length += std::hypot(next->first.x - it->first.x, next->first.y - it->first.y);
        }
        const double visibleStart = (writeOnStart > 0.) ? strokeStart * length - spacing + kStrokeDabTolerance : -std::numeric_limits<double>::infinity();
        const double visibleEnd = (writeOnEnd < 1.) ? strokeEnd * length - kStrokeDabTolerance : std::numeric_limits<double>::infinity();
        double s = 0.; // the length of the stroke up to it
        it = points.begin();
        next = it;
        for (++next; next != points.end(); ++it, ++next) {
            const double dist = std::hypot(next->first.x - it->first.x, next->first.y - it->first.y);
            // A long segment outside bounds (e.g. the chord of a part of the stroke near the line at infinity of a
            // perspective extra matrix) may hold billions of dabs, which draw nothing: they are skipped at once. A dab
            // of radius r draws at most r + 2.5 pixels from its centre (BrushDab::draw()).
            distToNext += RotoContext::strokeDabsToSkip(it->first, next->first, dist + kStrokeDabTolerance, distToNext, spacing,
                                                        brushSizePixel / 2. + 3., bounds) * spacing;
            // while the next dab is on this segment (its end included, #2419), draw it and advance
            while (distToNext <= dist + kStrokeDabTolerance) {
                const double a = (dist == 0.) ? 0. : std::min(distToNext / dist, 1.);
                const double dabS = s + distToNext;
                if ( (dabS > visibleStart) && (dabS < visibleEnd) ) {
                    Point center;
                    center.x = it->first.x * (1. - a) + next->first.x * a;
                    center.y = it->first.y * (1. - a) + next->first.y * a;
                    dab(center, it->second * (1. - a) + next->second * a);
                }
                distToNext += spacing;
            }
            // go to the next segment
            distToNext -= dist;
            s += dist;
        }
    }

    return distToNext;
} // RotoContext::walkStrokeDabs

double
RotoContextPrivate::renderStrokeCoverage(const std::list<std::list<std::pair<Point, double> > >& strokes,
                                         double distToNext,
                                         const RotoDrawableItem* stroke,
                                         bool doBuildup,
                                         double alpha,
                                         double time,
                                         unsigned int mipmapLevel,
                                         const RectI& bounds,
                                         std::vector<float>* coverage,
                                         const std::vector<std::pair<double, double> >* visiblePortions)
{
    assert( coverage->size() == (std::size_t)bounds.width() * bounds.height() );
    if ( strokes.empty() || !stroke || !stroke->isActivated(time) ) {
        return distToNext;
    }
    const double brushHardness = stroke->getBrushHardnessKnob()->getValueAtTime(time);
    const bool pressureAffectsOpacity = stroke->getPressureOpacityKnob()->getValueAtTime(time);
    const bool pressureAffectsSize = stroke->getPressureSizeKnob()->getValueAtTime(time);
    const bool pressureAffectsHardness = stroke->getPressureHardnessKnob()->getValueAtTime(time);
    double brushSizePixel = stroke->getBrushSizeKnob()->getValueAtTime(time);
    if (mipmapLevel != 0) {
        brushSizePixel = std::max( 1., brushSizePixel / (1 << mipmapLevel) );
    }
    BrushDab dab;
    const auto drawDab = [&](const Point& center, double pressure) {
        pressure = std::max( 0., std::min(pressure, 1.) ); // sometimes, Qt gives a pressure level > 1
        const double size = pressureAffectsSize ? brushSizePixel * pressure : brushSizePixel;
        dab.setShape(size / 2., pressureAffectsHardness ? brushHardness * pressure : brushHardness);
        dab.draw(center, pressureAffectsOpacity ? alpha * pressure : alpha, doBuildup, bounds, coverage);
    };

    return RotoContext::walkStrokeDabs(strokes, distToNext, stroke, time, mipmapLevel, bounds, visiblePortions, drawDab);
} // RotoContextPrivate::renderStrokeCoverage

namespace {
// A point of the curve of an open shape, in the pixels of the mipmap level, with the width and the feather of its
// ribbon there (#2330)
struct OpenSplineSample
{
    double x, y;
    double width; // from the curve to the edge
    double feather; // beyond the edge
};

// The curve of the open shape bezier at time as a polyline, with the width and the feather of its ribbon at each
// point, in the pixels of the mipmap level: the shape's Width times the width of each control point, and the feather of
// each control point, interpolated along each segment by its parameter (as in the reference host); only the part
// between the start and the end of its Visible portion, by length along the curve (as for paint strokes), which a
// write-on animates; cut where the curve sampled without a window is cut, so that the cut doesn't move from a tile to
// the next. region is the sampling window of the render (samplingWindow())
void
sampleOpenSpline(const Bezier& bezier,
                 double time,
                 unsigned int mipmapLevel,
                 const RectI& region,
                 std::vector<OpenSplineSample>* samples)
{
    samples->clear();
    std::vector<std::pair<double, double> > points; // the width multiplier and the feather of each control point
    bezier.getOpenSplinePoints(&points);
    if ( points.empty() ) {
        return;
    }
    const double scale = (mipmapLevel != 0) ? 1. / (1 << mipmapLevel) : 1.;
    const double width = bezier.getOpenSplineWidthKnob()->getValueAtTime(time) * scale;
    // The segments far from region (e.g. near the line at infinity of a perspective extra matrix) are sampled only where
    // they may draw in it (Bezier::sampleSegmentInWindow(), #1954): region expanded by the widest ribbon and its feather,
    // the pixel of antialiasing and the margin of the brush (renderMaskFromStroke()). The segments near it are sampled
    // as without a window.
    double pad = 0.;
    for (const std::pair<double, double>& p : points) {
        pad = std::max(pad, width * p.first + scale * p.second);
    }
    pad += 1.5 + 4.;
    const RectD window(region.x1 - pad, region.y1 - pad, region.x2 + pad, region.y2 + pad);
    std::list<std::list<ParametricPoint> > segments;
    bezier.evaluateAtTime_DeCasteljau_autoNbPoints(false, time, mipmapLevel, &segments, 0, &window);
    std::size_t k = 0; // the segment, from control point k to k + 1
    for (std::list<std::list<ParametricPoint> >::const_iterator it = segments.begin(); it != segments.end(); ++it, ++k) {
        const std::pair<double, double>& a = points[std::min(k, points.size() - 1)];
        const std::pair<double, double>& b = points[std::min(k + 1, points.size() - 1)];
        for (std::list<ParametricPoint>::const_iterator it2 = it->begin(); it2 != it->end(); ++it2) {
            const double t = it2->t;
            const OpenSplineSample sample = {
                it2->x, it2->y, width * ( (1. - t) * a.first + t * b.first ), scale * ( (1. - t) * a.second + t * b.second )
            };
            samples->push_back(sample);
        }
    }

    // the visible portion
    KnobDoublePtr visiblePortion = bezier.getBrushVisiblePortionKnob();
    double start = visiblePortion->getValueAtTime(time, 0);
    double end = visiblePortion->getValueAtTime(time, 1);
    if ( (start <= 0.) && (end >= 1.) ) {
        return;
    }
    if ( (end <= start) || (samples->size() < 2) ) {
        samples->clear();

        return;
    }
    if ( !bezier.isNearWindow(time, mipmapLevel, window) ) {
        // cut where the curve sampled without the window is cut, whatever the window
        std::list<std::list<ParametricPoint> > freeSegments;
        bezier.evaluateAtTime_DeCasteljau_autoNbPoints(false, time, mipmapLevel, &freeSegments, 0, NULL);
        std::vector<Point> freePoints, windowPoints;
        std::vector<double> freeKeys, windowKeys;
        keyedSamples(freeSegments, &freePoints, &freeKeys);
        keyedSamples(segments, &windowPoints, &windowKeys);
        const std::pair<double, double> portion = Bezier::visiblePortionInWindow(freePoints, freeKeys, windowPoints, windowKeys, start, end, false);
        start = portion.first;
        end = portion.second;
        if (end <= start) {
            samples->clear();

            return;
        }
    }
    std::vector<double> along(samples->size(), 0.); // the length of the curve up to each sample
    for (std::size_t i = 1; i < samples->size(); ++i) {
        const OpenSplineSample& p = (*samples)[i - 1];
        const OpenSplineSample& q = (*samples)[i];
        along[i] = along[i - 1] + std::hypot(q.x - p.x, q.y - p.y);
    }
    const double length = along.back();
    const double from = std::max(start, 0.) * length;
    const double to = std::min(end, 1.) * length;
    // the sample at the length l along the curve, between samples i - 1 and i
    const auto at = [&](std::size_t i, double l) {
        const OpenSplineSample& p = (*samples)[i - 1];
        const OpenSplineSample& q = (*samples)[i];
        const double u = (along[i] > along[i - 1]) ? (l - along[i - 1]) / (along[i] - along[i - 1]) : 0.;
        const OpenSplineSample r = {
            p.x + u * (q.x - p.x), p.y + u * (q.y - p.y), p.width + u * (q.width - p.width), p.feather + u * (q.feather - p.feather)
        };

        return r;
    };
    std::vector<OpenSplineSample> visible;
    for (std::size_t i = 1; i < samples->size(); ++i) {
        if ( (along[i] < from) || (along[i - 1] > to) ) {
            continue;
        }
        if ( visible.empty() ) {
            visible.push_back( at(i, from) );
        }
        if (along[i] < to) {
            visible.push_back( (*samples)[i] );
        } else {
            visible.push_back( at(i, to) );
            break;
        }
    }
    samples->swap(visible);
} // sampleOpenSpline

// The alpha of the ribbon at the distance d from the curve, where its width is w and its feather f: 1 up to the edge,
// antialiased over a pixel, then the feather, linear from 1 at the edge to 0 at f beyond it
inline double
openSplineValue(double d,
                double w,
                double f)
{
    const double core = std::min(std::max(w + 0.5 - d, 0.), 1.);

    return (f > 0.) ? std::max( core, std::min(std::max( (w + f - d) / f, 0. ), 1.) ) : core;
}

// Draws the ribbon of the polyline samples into values (the bounds.width() x bounds.height() pixels of bounds, from the
// bottom row), as the reference host draws an open spline (measured with it, 17.1v3): along each piece of the polyline,
// the pixels whose centre projects onto it get the value at their distance from it, with the width and the feather
// interpolated along the piece; at a corner, the gap outside both pieces is filled around the corner; a rounded end is
// a half disc around the end point, a square end cuts the ribbon at the end point, perpendicular to the curve, with a
// pixel of antialiasing. Where the pieces overlap, the larger value is kept.
void
drawOpenSpline(const std::vector<OpenSplineSample>& samples,
               bool squareStart,
               bool squareEnd,
               const RectI& bounds,
               std::vector<float>* values)
{
    struct Piece
    {
        double ax, ay, aw, af, bw, bf; // the start, the width and feather at the start and at the end
        double tx, ty, length; // the unit direction and the length
    };
    std::vector<Piece> pieces;
    for (std::size_t i = 0; i + 1 < samples.size(); ++i) {
        const OpenSplineSample& a = samples[i];
        const OpenSplineSample& b = samples[i + 1];
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (length > 0.) {
            const Piece piece = { a.x, a.y, a.width, a.feather, b.width, b.feather, (b.x - a.x) / length, (b.y - a.y) / length, length };
            pieces.push_back(piece);
        }
    }
    if ( pieces.empty() ) {
        return;
    }
    const int width = bounds.width();
    // calls f(x, y, value) for the pixels of bounds whose centre (x, y) is in the box x1 y1 x2 y2, which may reach
    // beyond the range of int on either side (a piece near the line at infinity of a perspective extra matrix): each
    // coordinate is clamped to the range of bounds before the conversion (a NaN to its low end, an empty range)
    const auto clampTo = [](double v, int lo, int hi) {
        return (int)std::min( (double)hi, std::max( (double)lo, v ) );
    };
    const auto forPixels = [&](double x1, double y1, double x2, double y2, auto&& f) {
        const int px1 = clampTo(std::floor(x1), bounds.x1, bounds.x2);
        const int py1 = clampTo(std::floor(y1), bounds.y1, bounds.y2);
        const int px2 = clampTo(std::ceil(x2) + 1., bounds.x1, bounds.x2);
        const int py2 = clampTo(std::ceil(y2) + 1., bounds.y1, bounds.y2);
        for (int y = py1; y < py2; ++y) {
            for (int x = px1; x < px2; ++x) {
                f( x + 0.5, y + 0.5, (*values)[(std::size_t)(y - bounds.y1) * width + (x - bounds.x1)] );
            }
        }
    };
    // the position of the projection of (x, y) along piece p: 0 at its start, 1 at its end
    const auto along = [](const Piece& p, double x, double y) {
        return ( (x - p.ax) * p.tx + (y - p.ay) * p.ty ) / p.length;
    };
    const std::size_t last = pieces.size() - 1;

    // the pieces
    for (std::size_t k = 0; k < pieces.size(); ++k) {
        const Piece& p = pieces[k];
        const double pad = std::max(p.aw, p.bw) + std::max(p.af, p.bf) + 1.5;
        const double bx = p.ax + p.tx * p.length;
        const double by = p.ay + p.ty * p.length;
        // a square end goes half a pixel past the end point, where it is antialiased (below)
        const double lo = ( (k == 0) && squareStart ) ? -0.5 / p.length : 0.;
        const double hi = ( (k == last) && squareEnd ) ? 1. + 0.5 / p.length : 1.;
        forPixels(std::min(p.ax, bx) - pad, std::min(p.ay, by) - pad, std::max(p.ax, bx) + pad, std::max(p.ay, by) + pad,
                  [&](double x, double y, float& v) {
            const double u = along(p, x, y);
            if ( (u < lo) || (u > hi) ) {
                return;
            }
            const double d = std::abs( -(x - p.ax) * p.ty + (y - p.ay) * p.tx );
            const double uc = std::min(std::max(u, 0.), 1.);
            v = (float)std::max( (double)v, openSplineValue( d, p.aw + uc * (p.bw - p.aw), p.af + uc * (p.bf - p.af) ) );
        });
    }
    // the corners, the rounded ends
    const auto disc = [&](double cx, double cy, double w, double f, auto&& where) {
        const double pad = w + f + 1.5;
        forPixels(cx - pad, cy - pad, cx + pad, cy + pad, [&](double x, double y, float& v) {
            if ( where(x, y) ) {
                v = (float)std::max( (double)v, openSplineValue(std::hypot(x - cx, y - cy), w, f) );
            }
        });
    };
    for (std::size_t k = 1; k < pieces.size(); ++k) {
        const Piece& prev = pieces[k - 1];
        const Piece& next = pieces[k];
        disc(next.ax, next.ay, next.aw, next.af, [&](double x, double y) {
            return (along(prev, x, y) > 1.) && (along(next, x, y) < 0.);
        });
    }
    const Piece& first = pieces.front();
    const Piece& end = pieces.back();
    const double ex = end.ax + end.tx * end.length;
    const double ey = end.ay + end.ty * end.length;
    if (!squareStart) {
        disc(first.ax, first.ay, first.aw, first.af, [&](double x, double y) {
            return along(first, x, y) < 0.;
        });
    }
    if (!squareEnd) {
        disc(ex, ey, end.bw, end.bf, [&](double x, double y) {
            return along(end, x, y) > 1.;
        });
    }
    // the square ends: the cut through the end point, antialiased over a pixel
    const auto cut = [&](double cx, double cy, double w, double f, double tx, double ty) {
        const double radius = w + f + 1.5;
        forPixels(cx - radius, cy - radius, cx + radius, cy + radius, [&](double x, double y, float& v) {
            if (std::hypot(x - cx, y - cy) <= radius) {
                v = (float)( v * std::min(std::max( (x - cx) * tx + (y - cy) * ty + 0.5, 0. ), 1.) );
            }
        });
    };
    if (squareStart) {
        cut(first.ax, first.ay, first.aw, first.af, first.tx, first.ty);
    }
    if (squareEnd) {
        cut(ex, ey, end.bw, end.bf, -end.tx, -end.ty);
    }
} // drawOpenSpline
} // anonymous namespace

void
RotoContextPrivate::renderOpenSplineCoverage(const Bezier* bezier,
                                             double time,
                                             const std::vector<double>& sampleTimes,
                                             unsigned int mipmapLevel,
                                             const RectI& roi,
                                             std::vector<float>* coverage)
{
    assert( coverage->size() == (std::size_t)roi.width() * roi.height() );
    if ( !bezier->isActivated(time) || (bezier->getControlPointsCount() <= 1) ) {
        return;
    }
    std::vector<float> values( coverage->size() );
    std::vector<OpenSplineSample> samples;
    // the sum of the times, in double, divided once at the end (motion blur, #2400): a pixel that every time covers
    // is exactly 1. A single time is written directly
    const bool average = (sampleTimes.size() > 1);
    std::vector<double> sum(average ? coverage->size() : 0, 0.);
    for (double t : sampleTimes) {
        if ( !bezier->hasFiniteImageAtTime(false, t) ) {
            continue;
        }
        sampleOpenSpline(*bezier, t, mipmapLevel, samplingWindow(*bezier, mipmapLevel, roi), &samples);
        std::fill(values.begin(), values.end(), 0.f);
        drawOpenSpline(samples, bezier->getOpenSplineStartTypeKnob()->getValueAtTime(t) == (int)eRotoOpenSplineEndTypeSquare,
                       bezier->getOpenSplineEndTypeKnob()->getValueAtTime(t) == (int)eRotoOpenSplineEndTypeSquare, roi, &values);
        if (!average) {
            coverage->swap(values);
            break;
        }
        for (std::size_t i = 0; i < values.size(); ++i) {
            sum[i] += values[i];
        }
    }
    for (std::size_t i = 0; i < sum.size(); ++i) {
        (*coverage)[i] = (float)(sum[i] / sampleTimes.size());
    }
} // RotoContextPrivate::renderOpenSplineCoverage

bool
RotoContext::allocateAndRenderSingleDotStroke(int brushSizePixel,
                                              double brushHardness,
                                              double alpha,
                                              CairoImageWrapper& wrapper)
{
    wrapper.cairoImg = cairo_image_surface_create(CAIRO_FORMAT_A8, brushSizePixel + 1, brushSizePixel + 1);
    cairo_surface_set_device_offset(wrapper.cairoImg, 0, 0);
    if (cairo_surface_status(wrapper.cairoImg) != CAIRO_STATUS_SUCCESS) {
        return false;
    }
    wrapper.ctx = cairo_create(wrapper.cairoImg);
    //cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD); // creates holes on self-overlapping shapes
    cairo_set_fill_rule(wrapper.ctx, CAIRO_FILL_RULE_WINDING);

    // these Roto shapes must be rendered WITHOUT antialias, or the junction between the inner
    // polygon and the feather zone will have artifacts. This is partly due to the fact that cairo
    // meshes are not antialiased.
    // Use a default feather distance of 1 pixel instead!
    // UPDATE: unfortunately, this produces less artifacts, but there are still some remaining (use opacity=0.5 to test)
    // maybe the inner polygon should be made of mesh patterns too?
    cairo_set_antialias(wrapper.ctx, CAIRO_ANTIALIAS_NONE);

    cairo_set_operator(wrapper.ctx, CAIRO_OPERATOR_OVER);

    double internalDotRadius, externalDotRadius, spacing;
    std::vector<std::pair<double, double> > opacityStops;
    Point p;
    p.x = brushSizePixel / 2.;
    p.y = brushSizePixel / 2.;

    const double pressure = 1.;
    const double brushspacing = 0.;

    getRenderDotParams(alpha, brushSizePixel, brushHardness, brushspacing, pressure, false, false, false, &internalDotRadius, &externalDotRadius, &spacing, &opacityStops);
    RotoContextPrivate::renderDot(wrapper.ctx, 0, p, internalDotRadius, externalDotRadius, pressure, true, opacityStops, alpha);

    return true;
}

void
RotoContext::renderBrushDab(double radius,
                            double hardness,
                            double opacity,
                            const Point& center,
                            const RectI& bounds,
                            std::vector<float>* alpha)
{
    BrushDab dab;

    dab.setShape(radius, hardness);
    dab.draw(center, opacity, false, bounds, alpha);
}

namespace {
// The feather of a closed Bezier at a given time, sampled: the points of the shape, and the matching points of the
// feather, with the feather distance applied. The feather is inward at a point if it is inside the shape (#157):
// the shape is then transparent at the shape point and opaque at the feather point, instead of the opposite.
struct SampledFeather
{
    std::vector<Point> shape;
    std::vector<Point> feather;
    std::vector<bool> inward;
    bool hasInwardPoint = false;
    // the feather polygon before the feather distance, and the distance to move it along the left normal of its
    // segments (the outward normal for its orientation): the feather computed in floating point (#2394) moves each
    // segment, feather moves each point
    std::vector<Point> featherPolygon;
    double featherOffset = 0.;
    // twice the signed area of the shape (its orientation), and whether some segments are sampled only where they
    // are near the render window (Bezier::evaluateShapeAndFeatherInWindow()): the polygon of the samples then leaves
    // out parts of the shape far from the window, and is not fit for the area
    double orientation = 0.;
    bool sampledInWindow = false;
};

std::vector<Point>
toPoints(const std::list<ParametricPoint>& polygon)
{
    std::vector<Point> points;

    points.reserve( polygon.size() );
    for (const ParametricPoint& p : polygon) {
        Point q;
        q.x = p.x;
        q.y = p.y;
        points.push_back(q);
    }

    return points;
}

// Twice the signed area of the polygon: positive if it is counterclockwise (with y up)
double
signedDoubleArea(const std::vector<Point>& polygon)
{
    double area = 0.;

    for (std::size_t i = 0, n = polygon.size(); i < n; ++i) {
        const Point& p = polygon[i];
        const Point& q = polygon[(i + 1) % n];
        area += p.x * q.y - q.x * p.y;
    }

    return area;
}

// Whether p is inside the closed polygon, with the nonzero winding rule (the fill rule of the shapes)
bool
isInsidePolygon(const Point& p,
                const std::vector<Point>& polygon)
{
    int winding = 0;

    for (std::size_t i = 0, n = polygon.size(); i < n; ++i) {
        Bezier::point_line_intersection(polygon[i], polygon[(i + 1) % n], p, &winding);
    }

    return winding != 0;
}

#ifdef ROTO_BEZIER_EVAL_ITERATIVE
// The largest distance between a curve and the polygon of its points sampled at a uniform step of t (that of
// Bezier::evaluateAtTime_DeCasteljau(), where each segment starts at t = 0), estimated from the second differences:
// the distance of a chord to the curve is |B''| h^2 / 8, and the second difference of the points around it is
// B'' h^2. The second difference at a point that starts a segment (a corner) is not a curvature.
double
largestChordDeviation(const std::list<ParametricPoint>& polygon)
{
    double deviation = 0.;

    if (polygon.size() < 3) {
        return deviation;
    }
    std::list<ParametricPoint>::const_iterator prev = std::prev( polygon.end() ); // closed: the last point
    for (std::list<ParametricPoint>::const_iterator cur = polygon.begin(); cur != polygon.end(); ++cur) {
        std::list<ParametricPoint>::const_iterator next = std::next(cur);
        if ( next == polygon.end() ) {
            next = polygon.begin();
        }
        if (cur->t != 0.) {
            deviation = std::max( deviation, std::hypot(prev->x - 2. * cur->x + next->x, prev->y - 2. * cur->y + next->y) / 8. );
        }
        prev = cur;
    }

    return deviation;
}

#endif

// Empty if there is nothing to render, e.g. if the shape crosses the line at infinity of a perspective transform (see
// Bezier::hasFiniteImageAtTime()), which may have changed since renderBezier() checked it.
// window: if not null, the render window, in pixels at mipmapLevel: the segments far from it are sampled only where
// they may draw in it (Bezier::evaluateShapeAndFeatherInWindow()).
// With closeToTheCurves, the curves are sampled densely enough for both polygons to be within cairo's flattening
// tolerance (0.1 px) of them, so that the polygon of the shape agrees with cairo's fill of the curves: 50 points per
// segment are enough for a shape of a few hundred pixels, but not for a larger or more curved one (about 1.5 px on the
// arch of RotoRenderTest.LargeCurvedEdgeHasNoHoleAndNoStrayPixel, 2 px on a quarter circle of radius 16 000 px). When
// the segments are sampled in the window, they already follow their curves at one point per pixel there, and the
// fill is the polygon of the samples, not the curves.
SampledFeather
sampleFeather(const Bezier& bezier,
              double time,
              unsigned int mipmapLevel,
              double featherDist,
              const RectI* window = nullptr,
              bool closeToTheCurves = false)
{
    /*
     * We descretize the feather control points to obtain a polygon so that the feather distance will be of the same thickness around all the shape.
     * If we were to extend only the end points, the resulting bezier interpolation would create a feather with different thickness around the shape,
     * yielding an unwanted behaviour for the end user.
     */
    std::list<ParametricPoint> featherPolygon;
    std::list<ParametricPoint> bezierPolygon;
    SampledFeather sampled;

#ifdef ROTO_BEZIER_EVAL_ITERATIVE
    int pointsPerSegment = 50;
#else
    const double errorScale = 1.;
    (void)closeToTheCurves; // the recursive sampling has its own tolerance
#endif
    double exactDoubleArea = 0.;
    const auto evaluate = [&]() {
        featherPolygon.clear();
        bezierPolygon.clear();
        if (window) {
            // the window, expanded by the feather distance and a margin for the antialiasing and the corner triangles
            const double margin = std::abs(featherDist) + 2.;
            const RectD expanded(window->x1 - margin, window->y1 - margin, window->x2 + margin, window->y2 + margin);
            sampled.sampledInWindow = !bezier.evaluateShapeAndFeatherInWindow(time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                                              pointsPerSegment,
#else
                                                                              1,
#endif
                                                                              expanded, &bezierPolygon, &featherPolygon, &exactDoubleArea);
        } else {
            RectD featherPolyBBox;

            featherPolyBBox.setupInfinity();
            bezier.evaluateFeatherPointsAtTime_DeCasteljau(false, time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                           pointsPerSegment,
#else
                                                           errorScale,
#endif
                                                           true, &featherPolygon, &featherPolyBBox);
            bezier.evaluateAtTime_DeCasteljau(false, time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                              pointsPerSegment,
#else
                                              errorScale,
#endif
                                              &bezierPolygon, NULL);
        }
    };

    evaluate();
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
    if (closeToTheCurves && !sampled.sampledInWindow) {
        const double kTolerance = 0.1; // cairo's default tolerance, in pixels
        const double kMaxPointsPerSegment = 10000.; // 0.1 px on a quarter circle of radius 3*10^7 px
        const double deviation = std::max( largestChordDeviation(bezierPolygon), largestChordDeviation(featherPolygon) );
        if (deviation > kTolerance) {
            // the deviation goes as the square of the step
            pointsPerSegment = (int)std::min( std::ceil( (pointsPerSegment - 1) * std::sqrt(deviation / kTolerance) ) + 1., kMaxPointsPerSegment );
            evaluate();
        }
    }
#endif

    // both have the same number of points per segment, or are empty
    assert( featherPolygon.empty() || bezierPolygon.empty() || featherPolygon.size() == bezierPolygon.size() );
    if ( (featherPolygon.size() < 2) || ( featherPolygon.size() != bezierPolygon.size() ) ) {
        return sampled;
    }

    sampled.shape = toPoints(bezierPolygon);
    const std::vector<Point> feather = toPoints(featherPolygon);
    const std::size_t n = feather.size();

    // move each feather point by the feather distance, along the normal of the feather polygon, outward (inward if
    // the distance is negative, #2397)
    const bool clockWise = bezier.isFeatherPolygonClockwiseOriented(false, time);
    sampled.featherPolygon = feather;
    sampled.featherOffset = clockWise ? featherDist : -featherDist;
    sampled.feather.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Point& prev = feather[(i + n - 1) % n];
        const Point& next = feather[(i + 1) % n];
        const double norm = std::sqrt( (next.x - prev.x) * (next.x - prev.x) + (next.y - prev.y) * (next.y - prev.y) );
        const double dx = (norm != 0) ? -( (next.y - prev.y) / norm ) : 0.;
        const double dy = (norm != 0) ? ( (next.x - prev.x) / norm ) : 0.;
        Point p = feather[i];
        if (!clockWise) {
            p.x -= dx * featherDist;
            p.y -= dy * featherDist;
        } else {
            p.x += dx * featherDist;
            p.y += dy * featherDist;
        }
        sampled.feather.push_back(p);
    }

    // A feather point is inward if it is on the inner side of the shape there (from the outward normal of the
    // shape, for its orientation as a whole), and inside the shape. Both are needed: on a lobe of a self-intersecting
    // shape that turns the other way, the normal points inward; and a long outward feather may end inside another
    // part of the shape.
    sampled.orientation = sampled.sampledInWindow ? exactDoubleArea : signedDoubleArea(sampled.shape);
    const double orientation = sampled.orientation;
    sampled.inward.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const Point& prev = sampled.shape[(i + n - 1) % n];
        const Point& next = sampled.shape[(i + 1) % n];
        // the tangent (next - prev) turned a quarter turn clockwise: outward for a counterclockwise shape
        const double normalX = next.y - prev.y;
        const double normalY = -(next.x - prev.x);
        const double offset = (sampled.feather[i].x - sampled.shape[i].x) * normalX + (sampled.feather[i].y - sampled.shape[i].y) * normalY;
        const bool inward = (orientation * offset < 0.) && isInsidePolygon(sampled.feather[i], sampled.shape);
        sampled.inward.push_back(inward);
        sampled.hasInwardPoint = sampled.hasInwardPoint || inward;
    }

    return sampled;
} // sampleFeather

// Appends the side of a feather patch from point from to point to (one is a shape point, the other the matching
// feather point): a cubic curve along the segment, whose control points the feather fall-off moves toward one end.
// fromIsOpaque says which end is opaque.
void
appendFeatherPatchSide(cairo_pattern_t* mesh,
                       const Point& from,
                       const Point& to,
                       bool fromIsOpaque,
                       double fallOff)
{
    const Point& opaque = fromIsOpaque ? from : to;
    const Point& transparent = fromIsOpaque ? to : from;
    const double fallOffInverse = 1. / fallOff;
    Point nearOpaque, nearTransparent;

    nearOpaque.x = (opaque.x * fallOff * 2. + fallOffInverse * transparent.x) / (fallOff * 2. + fallOffInverse);
    nearOpaque.y = (opaque.y * fallOff * 2. + fallOffInverse * transparent.y) / (fallOff * 2. + fallOffInverse);
    nearTransparent.x = (opaque.x * fallOff + 2. * fallOffInverse * transparent.x) / (fallOff + 2. * fallOffInverse);
    nearTransparent.y = (opaque.y * fallOff + 2. * fallOffInverse * transparent.y) / (fallOff + 2. * fallOffInverse);
    const Point& first = fromIsOpaque ? nearOpaque : nearTransparent;
    const Point& second = fromIsOpaque ? nearTransparent : nearOpaque;
    cairo_mesh_pattern_curve_to(mesh, first.x, first.y, second.x, second.y, to.x, to.y);
}

// Adds to mesh the feather patch k (1 <= k <= the number of points) as an opaque gray: between the segment of the
// shape from point k - 1 to point k (modulo the number of points) and the matching segment of the feather, 1 on the
// inner side and 0 on the outer side.
void
addFeatherPatch(const SampledFeather& sampled,
                std::size_t k,
                double fallOff,
                cairo_pattern_t* mesh)
{
    const std::size_t a = k - 1;
    const std::size_t b = k % sampled.shape.size();
    const Point& p0 = sampled.shape[a];
    const Point& p1 = sampled.feather[a];
    const Point& p2 = sampled.feather[b];
    const Point& p3 = sampled.shape[b];

    cairo_mesh_pattern_begin_patch(mesh);
    cairo_mesh_pattern_move_to(mesh, p0.x, p0.y);
    appendFeatherPatchSide(mesh, p0, p1, !sampled.inward[a], fallOff);
    cairo_mesh_pattern_line_to(mesh, p2.x, p2.y);
    appendFeatherPatchSide(mesh, p2, p3, sampled.inward[b], fallOff);
    cairo_mesh_pattern_line_to(mesh, p0.x, p0.y);
    // the corners 0 to 3 are p0 to p3
    const double shapeValue[2] = { sampled.inward[a] ? 0. : 1., sampled.inward[b] ? 0. : 1. };
    cairo_mesh_pattern_set_corner_color_rgb(mesh, 0, shapeValue[0], shapeValue[0], shapeValue[0]);
    cairo_mesh_pattern_set_corner_color_rgb(mesh, 1, 1. - shapeValue[0], 1. - shapeValue[0], 1. - shapeValue[0]);
    cairo_mesh_pattern_set_corner_color_rgb(mesh, 2, 1. - shapeValue[1], 1. - shapeValue[1], 1. - shapeValue[1]);
    cairo_mesh_pattern_set_corner_color_rgb(mesh, 3, shapeValue[1], shapeValue[1], shapeValue[1]);
    assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);
    cairo_mesh_pattern_end_patch(mesh);
}

// The product of two 8-bit values, rounded as cairo (pixman) does when it composites
unsigned char
multiplyUnorm8(unsigned int a,
               unsigned int b)
{
    const unsigned int t = a * b + 0x80;

    return (unsigned char)( ( (t >> 8) + t ) >> 8 );
}

// Paints the feather onto cr, over what it holds.
// Where feather patches overlap (e.g. at a concave corner of the shape, or where feather points cross), each pixel
// takes the largest of their values (#147): in a cairo mesh pattern, a patch covers the patches added before it, with a
// hard edge where it ends over one of them. So each patch is painted on its own, as an opaque gray, with the LIGHTEN
// (maximum) operator, in an RGB image. The alpha of the feather is the square of that gray, as the former
// cairo_mask() of the mesh pattern of all the patches by itself gave, rounded the same way.
void
paintFeather(cairo_t* cr,
             const SampledFeather& sampled,
             double fallOff)
{
    if ( sampled.shape.empty() ) {
        return;
    }

    // the pixels of the target image that the patches cover (their sides are inside the bounding box of their corners)
    double x1 = std::numeric_limits<double>::infinity();
    double y1 = x1;
    double x2 = -x1;
    double y2 = -x1;
    for (const std::vector<Point>* polygon : { &sampled.shape, &sampled.feather }) {
        for (const Point& p : *polygon) {
            x1 = std::min(x1, p.x);
            y1 = std::min(y1, p.y);
            x2 = std::max(x2, p.x);
            y2 = std::max(y2, p.y);
        }
    }
    cairo_surface_t* target = cairo_get_target(cr);
    double offsetX, offsetY;
    cairo_surface_get_device_offset(target, &offsetX, &offsetY);
    // in user space, the target covers [-offsetX, -offsetX + width) x [-offsetY, -offsetY + height)
    const double left = std::max(std::floor(x1), -offsetX);
    const double bottom = std::max(std::floor(y1), -offsetY);
    const double right = std::min(std::ceil(x2) + 1., -offsetX + cairo_image_surface_get_width(target));
    const double top = std::min(std::ceil(y2) + 1., -offsetY + cairo_image_surface_get_height(target));
    if ( (left >= right) || (bottom >= top) ) {
        return;
    }
    const int width = (int)(right - left);
    const int height = (int)(top - bottom);

    cairo_surface_t* gray = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_surface_t* alpha = cairo_image_surface_create(CAIRO_FORMAT_A8, width, height);
    if ( (cairo_surface_status(gray) == CAIRO_STATUS_SUCCESS) && (cairo_surface_status(alpha) == CAIRO_STATUS_SUCCESS) ) {
        cairo_t* grayCr = cairo_create(gray); // a new RGB24 image is black
        cairo_translate(grayCr, -left, -bottom);
        cairo_set_operator(grayCr, CAIRO_OPERATOR_LIGHTEN);
        for (std::size_t k = 1; k <= sampled.shape.size(); ++k) {
            cairo_pattern_t* patch = cairo_pattern_create_mesh();
            addFeatherPatch(sampled, k, fallOff, patch);
            cairo_set_source(grayCr, patch);
            cairo_paint(grayCr);
            cairo_pattern_destroy(patch);
        }
        cairo_destroy(grayCr);
        cairo_surface_flush(gray);

        const unsigned char* grayRow = cairo_image_surface_get_data(gray);
        const int grayStride = cairo_image_surface_get_stride(gray);
        unsigned char* alphaRow = cairo_image_surface_get_data(alpha);
        const int alphaStride = cairo_image_surface_get_stride(alpha);
        for (int y = 0; y < height; ++y, grayRow += grayStride, alphaRow += alphaStride) {
            for (int x = 0; x < width; ++x) {
                std::uint32_t pixel; // native-endian
                std::memcpy(&pixel, grayRow + 4 * x, sizeof(pixel));
                const unsigned int value = (pixel >> 16) & 0xff; // the red channel
                alphaRow[x] = multiplyUnorm8(value, value);
            }
        }
        cairo_surface_mark_dirty(alpha);

        cairo_set_source_rgba(cr, 1., 1., 1., 1.);
        cairo_mask_surface(cr, alpha, left, bottom);
    }
    cairo_surface_destroy(alpha);
    cairo_surface_destroy(gray);
} // paintFeather

// The alpha at the fraction t of the feather (0 at its outer edge, 1 at the opaque edge) with a fall-off curve other
// than Natron 2.5, and the fall-off as its exponent, as the reference host computes it (#2394)
double
featherFallOffValue(RotoFeatherFallOffCurveEnum curve,
                    double t,
                    double fallOff)
{
    t = std::min(std::max(t, 0.), 1.);
    double value = t;
    switch (curve) {
    case eRotoFeatherFallOffCurveEaseIn:
        value = t * t;
        break;
    case eRotoFeatherFallOffCurveEaseOut:
        value = 1. - (1. - t) * (1. - t);
        break;
    case eRotoFeatherFallOffCurveSmooth:
        value = t * t * (3. - 2. * t);
        break;
    case eRotoFeatherFallOffCurveLinear:
    case eRotoFeatherFallOffCurveNatron25:
        break;
    }

    return std::pow(value, fallOff);
}

// The ramp of a feather, sampled at the pixel centres of bounds: 1 at the shape, 0 at the feather distance (the
// largest value where pieces of the feather overlap, #147). inside says which pixels the shape fills: a piece of an
// outward feather sets the pixels outside the shape, a piece of an inward one (#157) the pixels inside, and a piece
// whose feather crosses the shape (#2428) the pixels on both sides.
struct FeatherRamp
{
    RectI bounds;
    std::vector<float> values; // by rows, from the bottom one
    std::vector<unsigned char> inside;
};

// Draws the triangle p0 p1 p2 into ramp, with the values v0 v1 v2 at its corners interpolated linearly, in the pixels
// whose centre is in the triangle and which are inside the shape or not, as inward says.
void
drawRampTriangle(const Point& p0,
                 const Point& p1,
                 const Point& p2,
                 double v0,
                 double v1,
                 double v2,
                 bool inward,
                 FeatherRamp* ramp)
{
    const double area = (p1.x - p0.x) * (p2.y - p0.y) - (p2.x - p0.x) * (p1.y - p0.y);

    if ( !(std::abs(area) > 1e-12) ) { // also NaN
        return;
    }
    const RectI& bounds = ramp->bounds;
    // the pixels whose centre (x + 0.5, y + 0.5) may be in the triangle
    const double xMin = std::max( std::floor(std::min( p0.x, std::min(p1.x, p2.x) ) - 0.5), (double)bounds.x1 );
    const double xMax = std::min( std::ceil(std::max( p0.x, std::max(p1.x, p2.x) ) - 0.5), (double)bounds.x2 - 1. );
    const double yMin = std::max( std::floor(std::min( p0.y, std::min(p1.y, p2.y) ) - 0.5), (double)bounds.y1 );
    const double yMax = std::min( std::ceil(std::max( p0.y, std::max(p1.y, p2.y) ) - 0.5), (double)bounds.y2 - 1. );
    if ( !(xMin <= xMax) || !(yMin <= yMax) ) {
        // the triangle doesn't meet bounds: its range, which may be beyond the range of int, isn't converted
        return;
    }
    const unsigned char side = inward ? 1 : 0;
    // a pixel centre on a side of the triangle is in it: neighbouring triangles may both draw it
    const double epsilon = -1e-9;
    for (int y = (int)yMin; y <= (int)yMax; ++y) {
        const double cy = y + 0.5;
        const std::size_t row = (std::size_t)(y - bounds.y1) * (std::size_t)bounds.width();
        for (int x = (int)xMin; x <= (int)xMax; ++x) {
            const double cx = x + 0.5;
            // barycentric coordinates of the centre
            const double b1 = ( (cx - p0.x) * (p2.y - p0.y) - (p2.x - p0.x) * (cy - p0.y) ) / area;
            const double b2 = ( (p1.x - p0.x) * (cy - p0.y) - (cx - p0.x) * (p1.y - p0.y) ) / area;
            const double b0 = 1. - b1 - b2;
            if ( (b0 < epsilon) || (b1 < epsilon) || (b2 < epsilon) ) {
                continue;
            }
            const std::size_t i = row + (std::size_t)(x - bounds.x1);
            if (ramp->inside[i] != side) {
                continue;
            }
            const float value = (float)std::min( std::max(b0 * v0 + b1 * v1 + b2 * v2, 0.), 1. );
            ramp->values[i] = std::max(ramp->values[i], value);
        }
    }
} // drawRampTriangle

// Draws into ramp the ramp between the shape segment s0 s1 and the feather segment f0 f1: the point
// s(u) + v (f(u) - s(u)), where s(u) and f(u) are the points at the fraction u of the two segments, has the value
// 1 - v, from 1 on the shape to 0 on the feather. This is the bilinear patch of the four points, so the ramp is the
// same whichever way the shape goes: two triangles split along a diagonal would change with the direction wherever
// the feather segment is not parallel to the shape segment (a diagonal from s0 to f1 is not one from s1 to f0), by
// up to 0.9 where a feather crosses the shape (#2428). Where
// the patch folds over itself (a feather segment that crosses the shape segment), a pixel takes the largest value.
// The patch sets the pixels inside the shape on the inner side of the line of the shape segment (orientation is that
// of the shape, as in drawFeatherRamp()), with the inward rule (#157), and those outside it on the outer side, with the
// outward rule; a patch whose feather crosses the shape sets both (#2428). Where the shape is not on the inner side
// next to the segment (shapeOnInnerSide false: a lobe of a shape that crosses itself, whose orientation is the other
// one), the whole patch is outward. Where the shape is concave, a patch on the inner side may lie over pixels outside
// the shape, and one on the outer side over pixels inside it: those are another part of the feather, which the patch
// doesn't set.
void
drawRampQuad(const Point& s0,
             const Point& s1,
             const Point& f1,
             const Point& f0,
             double orientation,
             bool shapeOnInnerSide,
             FeatherRamp* ramp)
{
    const RectI& bounds = ramp->bounds;
    // the pixels whose centre (x + 0.5, y + 0.5) may be in the patch, which is inside the box of its corners
    const double xMin = std::max( std::floor(std::min( std::min(s0.x, s1.x), std::min(f0.x, f1.x) ) - 0.5), (double)bounds.x1 );
    const double xMax = std::min( std::ceil(std::max( std::max(s0.x, s1.x), std::max(f0.x, f1.x) ) - 0.5), (double)bounds.x2 - 1. );
    const double yMin = std::max( std::floor(std::min( std::min(s0.y, s1.y), std::min(f0.y, f1.y) ) - 0.5), (double)bounds.y1 );
    const double yMax = std::min( std::ceil(std::max( std::max(s0.y, s1.y), std::max(f0.y, f1.y) ) - 0.5), (double)bounds.y2 - 1. );
    if ( !(xMin <= xMax) || !(yMin <= yMax) ) {
        // the patch doesn't meet bounds (or a corner is NaN): its range, which may be beyond the range of int, isn't
        // converted
        return;
    }
    // p = s0 + u e + v f + u v g
    const double ex = s1.x - s0.x;
    const double ey = s1.y - s0.y;
    const double fx = f0.x - s0.x;
    const double fy = f0.y - s0.y;
    const double gx = (f1.x - f0.x) - ex;
    const double gy = (f1.y - f0.y) - ey;
    const auto cross = [](double ax, double ay, double bx, double by) {
        return ax * by - ay * bx;
    };
    // the coefficients of the quadratic in v, k2 v^2 + k1 v + k0 = 0, that do not depend on p, and the scale of the
    // patch
    const double k2 = cross(gx, gy, fx, fy);
    const double k1Base = cross(ex, ey, fx, fy);
    const double size = std::max( std::max( std::abs(ex), std::abs(ey) ), std::max( std::abs(fx), std::abs(fy) ) ) +
                        std::max( std::abs(gx), std::abs(gy) );
    if ( !(size > 1e-9) ) {
        return; // a point
    }
    // a pixel centre on a side of the patch is in it: neighbouring patches may both draw it
    const double epsilon = 1e-9;
    for (int y = (int)yMin; y <= (int)yMax; ++y) {
        const double hy = y + 0.5 - s0.y;
        const std::size_t row = (std::size_t)(y - bounds.y1) * (std::size_t)bounds.width();
        for (int x = (int)xMin; x <= (int)xMax; ++x) {
            const std::size_t i = row + (std::size_t)(x - bounds.x1);
            const double hx = x + 0.5 - s0.x;
            // whether the centre is on the inner side of the line of the shape segment (the normal of
            // drawFeatherRamp()), where the shape is next to the segment
            const bool inward = shapeOnInnerSide && (orientation * (hx * ey - hy * ex) < 0.);
            if ( inward != (bool)ramp->inside[i] ) {
                continue;
            }
            const double k1 = k1Base + cross(hx, hy, gx, gy);
            const double k0 = cross(hx, hy, ex, ey);
            // the roots, computed so that neither loses its precision (Numerical Recipes, 5.6), or the root of the
            // linear equation if the patch is a parallelogram (k2 = 0)
            double roots[2];
            int count = 0;
            if ( std::abs(k2) <= 1e-12 * size * size ) {
                if (k1 != 0.) {
                    roots[count++] = -k0 / k1;
                }
            } else {
                const double discriminant = k1 * k1 - 4. * k2 * k0;
                if ( !(discriminant >= 0.) ) {
                    continue;
                }
                const double q = -0.5 * ( k1 + std::copysign(std::sqrt(discriminant), k1) );
                roots[count++] = q / k2;
                if (q != 0.) {
                    roots[count++] = k0 / q;
                }
            }
            double value = -1.;
            for (int k = 0; k < count; ++k) {
                const double v = roots[k];
                if ( !(v >= -epsilon) || !(v <= 1. + epsilon) ) { // also NaN
                    continue;
                }
                // u, from the larger component of the side of the patch at v
                const double dx = ex + gx * v;
                const double dy = ey + gy * v;
                const double u = ( std::abs(dx) >= std::abs(dy) ) ? (hx - fx * v) / dx : (hy - fy * v) / dy;
                if ( !(u >= -epsilon) || !(u <= 1. + epsilon) ) {
                    continue;
                }
                value = std::max(value, 1. - v);
            }
            if (value >= 0.) {
                ramp->values[i] = std::max( ramp->values[i], (float)std::min(value, 1.) );
            }
        }
    }
} // drawRampQuad

// Draws the feather of sampled into ramp, as the reference host has it (#2394): a linear ramp along each segment of
// the shape, from the shape (1) to the matching segment of the feather polygon moved by the feather distance along its
// normal (0); and at each point, a triangle from the shape point (1) to the ends of the two moved feather segments
// there (0), which bevels the corner where they diverge, and is below them where they overlap. Each end of a moved
// feather segment is inward (#157) if it is on the inner side of the shape segment, where the shape is next to it
// (not on a lobe of a shape that crosses itself whose orientation is the other one); a segment whose two ends are on
// either side crosses the shape (#2428), and its ramp sets the pixels on both sides.
// Near such a crossing, the reference host's ramp depends on how the shape lies on the pixel grid: a shape and the
// same shape turned by a quarter turn have ramps that differ by up to 0.9 there, once turned back. That is not copied.
void
drawFeatherRamp(const SampledFeather& sampled,
                FeatherRamp* ramp)
{
    struct Segment
    {
        std::size_t a, b; // the points
        Point featherA, featherB; // the moved feather segment
        bool shapeOnInnerSide; // whether the shape is next to the segment on its inner side (not on a reversed lobe)
        bool inwardA, inwardB; // the side of each end of the moved feather segment
    };

    const std::vector<Point>& shape = sampled.shape;
    const std::vector<Point>& feather = sampled.featherPolygon;
    const std::size_t n = shape.size();
    if ( (n < 2) || (feather.size() != n) ) {
        return;
    }
    const double orientation = sampled.orientation;
    std::vector<Segment> segments;
    segments.reserve(n);
    for (std::size_t a = 0; a < n; ++a) {
        const std::size_t b = (a + 1) % n;
        // the direction of the feather segment, or of the shape segment if the feather one has no length
        double dx = feather[b].x - feather[a].x;
        double dy = feather[b].y - feather[a].y;
        double length = std::sqrt(dx * dx + dy * dy);
        if ( !(length > 1e-9) ) {
            dx = shape[b].x - shape[a].x;
            dy = shape[b].y - shape[a].y;
            length = std::sqrt(dx * dx + dy * dy);
        }
        if ( !(length > 1e-9) ) {
            continue; // the points are the same as the previous ones
        }
        // the left normal (the same as sampleFeather() uses for the points), moved by the feather distance
        const double ox = -dy / length * sampled.featherOffset;
        const double oy = dx / length * sampled.featherOffset;
        Segment s;
        s.a = a;
        s.b = b;
        s.featherA.x = feather[a].x + ox;
        s.featherA.y = feather[a].y + oy;
        s.featherB.x = feather[b].x + ox;
        s.featherB.y = feather[b].y + oy;
        // whether the shape is next to the segment on its inner side, for the orientation of the shape as a whole: not
        // on a lobe of a shape that crosses itself whose orientation is the other one, where a feather on the inner
        // side is outside the shape, outward
        const double normalX = shape[b].y - shape[a].y;
        const double normalY = -(shape[b].x - shape[a].x);
        const double normalLength = std::sqrt(normalX * normalX + normalY * normalY);
        // the side of each end of the moved feather segment: inward if it is on the inner side of the line of the shape
        // segment, where the shape is. Such an end may be outside the shape (in a notch of a concave shape), where the
        // ramp sets nothing (drawRampQuad())
        const bool innerA = orientation * ( (s.featherA.x - shape[a].x) * normalX + (s.featherA.y - shape[a].y) * normalY ) < 0.;
        const bool innerB = orientation * ( (s.featherB.x - shape[b].x) * normalX + (s.featherB.y - shape[b].y) * normalY ) < 0.;
        // (only needed if an end is on the inner side: otherwise the patch is on the outer side of the line, outward
        // whatever it is, and the test, linear in the number of points, is not made for most pieces of most shapes)
        s.shapeOnInnerSide = innerA || innerB;
        if ( s.shapeOnInnerSide && (normalLength > 1e-9) ) {
            const double step = (orientation > 0. ? -1e-3 : 1e-3) / normalLength;
            Point probe;
            probe.x = (shape[a].x + shape[b].x) / 2. + step * normalX;
            probe.y = (shape[a].y + shape[b].y) / 2. + step * normalY;
            s.shapeOnInnerSide = isInsidePolygon(probe, shape);
        }
        s.inwardA = s.shapeOnInnerSide && innerA;
        s.inwardB = s.shapeOnInnerSide && innerB;
        segments.push_back(s);
    }
    for (std::size_t k = 0; k < segments.size(); ++k) {
        const Segment& s = segments[k];
        drawRampQuad(shape[s.a], shape[s.b], s.featherB, s.featherA, orientation, s.shapeOnInnerSide, ramp);
        // the corner at the start of the next segment, on the side of the feather there: that of the ends of the two
        // segments at the corner (#2428: the other end of a feather segment that crosses the shape is on the other side)
        const Segment& next = segments[(k + 1) % segments.size()];
        if ( (segments.size() > 1) && (next.inwardA == s.inwardB) ) {
            drawRampTriangle(shape[next.a], s.featherB, next.featherA, 1., 0., 0., s.inwardB, ramp);
        }
    }
} // drawFeatherRamp

// Replaces the current path of cr by the closed polygon
void
setPolygonPath(cairo_t* cr,
              const std::vector<Point>& polygon)
{
    cairo_new_path(cr);
    for (const Point& p : polygon) {
        cairo_line_to(cr, p.x, p.y);
    }
    cairo_close_path(cr);
}
// The closed polygon clipped to box (Sutherland-Hodgman, one side of box at a time). The winding number of every
// point inside box is unchanged, so the fill there is too, even for a polygon that is not convex or crosses itself:
// clipping by a half-plane replaces the parts outside it by pieces of its boundary line.
std::vector<Point>
clipPolygonToBox(const std::vector<Point>& polygon,
                 const RectD& box)
{
    std::vector<Point> clipped = polygon;

    for (int side = 0; side < 4; ++side) {
        // the signed distance of p to the side, positive inside
        const auto inside = [&](const Point & p) {
            switch (side) {
            case 0: return p.x - box.x1;
            case 1: return box.x2 - p.x;
            case 2: return p.y - box.y1;
            default: return box.y2 - p.y;
            }
        };
        const std::vector<Point> input = clipped;
        clipped.clear();
        for (std::size_t i = 0, n = input.size(); i < n; ++i) {
            const Point& p = input[i];
            const Point& q = input[(i + 1) % n];
            const double dp = inside(p);
            const double dq = inside(q);
            if (dp >= 0.) {
                clipped.push_back(p);
            }
            if ( (dp >= 0.) != (dq >= 0.) ) {
                // where the edge crosses the side, computed from the inner end, so that it is on the side
                const Point& in = (dp >= 0.) ? p : q;
                const Point& out = (dp >= 0.) ? q : p;
                const double din = (dp >= 0.) ? dp : dq;
                const double dout = (dp >= 0.) ? dq : dp;
                const double a = din / (din - dout);
                Point c;
                c.x = in.x + a * (out.x - in.x);
                c.y = in.y + a * (out.y - in.y);
                if (side < 2) {
                    c.x = (side == 0) ? box.x1 : box.x2;
                } else {
                    c.y = (side == 2) ? box.y1 : box.y2;
                }
                clipped.push_back(c);
            }
        }
    }

    return clipped;
}

// The contour of the opaque part of the shape: the shape, with its inward points moved to the feather
std::vector<Point>
opaqueContour(const SampledFeather& sampled)
{
    std::vector<Point> contour = sampled.shape;

    for (std::size_t i = 0; i < contour.size(); ++i) {
        if (sampled.inward[i]) {
            contour[i] = sampled.feather[i];
        }
    }

    return contour;
}
} // anonymous namespace

void
RotoContextPrivate::renderBezier(cairo_t* cr,
                                 const Bezier* bezier,
                                 double opacity,
                                 double time,
                                 double sampleTime,
                                 unsigned int mipmapLevel)
{
    ///render the bezier only if finished (closed) and activated
    if ( !bezier->isCurveFinished() || !bezier->isActivated(time) || ( bezier->getControlPointsCount() <= 1 ) ) {
        return;
    }

    {
        const double t = sampleTime;

        if ( !bezier->hasFiniteImageAtTime(false, t) ) {
            // the shape crosses the line at infinity (e.g. with a perspective extra matrix): nothing to render
            return;
        }

        double fallOff = bezier->getFeatherFallOff(t);
        double featherDist = bezier->getFeatherDistance(t);
        double shapeColor[3];
        bezier->getColor(t, shapeColor);


        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

        cairo_new_path(cr);

#if defined(ROTO_RENDER_TRIANGLES_ONLY) || defined(ROTO_USE_MESH_PATTERN_ONLY)
        ////Define the feather edge pattern
        cairo_pattern_t* mesh = cairo_pattern_create_mesh();
        if (cairo_pattern_status(mesh) != CAIRO_STATUS_SUCCESS) {
            cairo_pattern_destroy(mesh);

            return;
        }
#else
        // the feather is painted by paintFeather(), the fill by renderInternalShape()
        cairo_pattern_t* const mesh = nullptr;
#endif

        ///Adjust the feather distance so it takes the mipmap level into account
        if (mipmapLevel != 0) {
            featherDist /= (1 << mipmapLevel);
        }

        Transform::Matrix3x3 transform;
        bezier->getTransformAtTime(t, &transform);


#ifdef ROTO_RENDER_TRIANGLES_ONLY
        // compiled out: this path has neither the inward feathers (#157) nor the overlapping feathers (#147) fixes
        std::list<RotoFeatherVertex> featherMesh;
        std::list<RotoTriangleFans> internalFans;
        std::list<RotoTriangles> internalTriangles;
        std::list<RotoTriangleStrips> internalStrips;
        computeTriangles(bezier, t, mipmapLevel, featherDist, &featherMesh, &internalFans, &internalTriangles, &internalStrips);
        renderFeather_cairo(featherMesh, shapeColor, fallOff, mesh);
        renderInternalShape_cairo(internalTriangles, internalFans, internalStrips, shapeColor, mesh);
        Q_UNUSED(opacity);
#else
        const SampledFeather feather = sampleFeather(*bezier, t, mipmapLevel, featherDist);

        // Where the feather is inward, the fill stops at the feather, and the feather patches fade it out from there to
        // the shape (#157): the fill is clipped to the shape whose inward points are moved to the feather (not to the
        // whole feather polygon, which may leave out parts of the shape where the feather is outward).
        if (feather.hasInwardPoint) {
            cairo_save(cr);
            setPolygonPath(cr, opaqueContour(feather));
            cairo_clip(cr);
        }
        // (with ROTO_USE_MESH_PATTERN_ONLY, compiled out, the fill goes into mesh, which the clip doesn't apply to)
        BezierCPs cps = bezier->getControlPoints_mt_safe();
        renderInternalShape(t, mipmapLevel, shapeColor, opacity, transform, cr, mesh, cps);
        if (feather.hasInwardPoint) {
            cairo_restore(cr);
        }
        paintFeather(cr, feather, fallOff);
#endif

#if defined(ROTO_RENDER_TRIANGLES_ONLY) || defined(ROTO_USE_MESH_PATTERN_ONLY)
        RotoContextPrivate::applyAndDestroyMask(cr, mesh);
#endif
    }
} // RotoContextPrivate::renderBezier

void
RotoContextPrivate::renderBezierCoverage(cairo_t* cr,
                                         const Bezier* bezier,
                                         double time,
                                         const std::vector<double>& sampleTimes,
                                         unsigned int mipmapLevel,
                                         const RectI& roi,
                                         std::vector<float>* coverage)
{
    if ( !bezier->isCurveFinished() || !bezier->isActivated(time) || ( bezier->getControlPointsCount() <= 1 ) ) {
        return;
    }
    cairo_surface_t* surface = cairo_get_target(cr);
    const int width = roi.width();
    const int height = roi.height();
    assert( (cairo_image_surface_get_format(surface) == CAIRO_FORMAT_A8) && (cairo_image_surface_get_width(surface) == width) &&
            (cairo_image_surface_get_height(surface) == height) && (coverage->size() == (std::size_t)width * height) );
    FeatherRamp ramp;
    ramp.bounds = roi;
    std::vector<unsigned char> covered( (std::size_t)width * height ); // the antialiased fill (#2395)
    // the sum of the alphas of the times, in double, divided once at the end (motion blur, #2400): a pixel that every
    // time covers is exactly 1. A single time is written directly
    const bool average = (sampleTimes.size() > 1);
    std::vector<double> sum(average ? coverage->size() : 0, 0.);
    for (double t : sampleTimes) {
        if ( !bezier->hasFiniteImageAtTime(false, t) ) {
            // the shape crosses the line at infinity (e.g. with a perspective extra matrix): nothing to render
            continue;
        }
        const RotoFeatherFallOffCurveEnum curve = bezier->getFeatherFallOffCurve(t);
        const double fallOff = bezier->getFeatherFallOff(t);
        double featherDist = bezier->getFeatherDistance(t);
        if (mipmapLevel != 0) {
            featherDist /= (1 << mipmapLevel);
        }
        double shapeColor[3];
        bezier->getColor(t, shapeColor);
        Transform::Matrix3x3 transform;
        bezier->getTransformAtTime(t, &transform);

        // the shape and its feather, sampled where they may draw in roi, densely enough to follow the curves
        const SampledFeather feather = sampleFeather(*bezier, t, mipmapLevel, featherDist, &roi, true);
        // the antialiased fill: the curves of the shape, or, if some of its segments are far from roi (e.g. near the
        // line at infinity of a perspective extra matrix), beyond the range of cairo's coordinates, the polygon of its
        // samples clipped to a box around roi, where it is the same
        BezierCPs cps = bezier->getControlPoints_mt_safe();
        std::vector<Point> fillPolygon;
        if (feather.sampledInWindow) {
            const double margin = Bezier::kSamplingSafeMargin;
            fillPolygon = clipPolygonToBox( feather.shape, RectD(roi.x1 - margin, roi.y1 - margin, roi.x2 + margin, roi.y2 + margin) );
        }
        const auto fillShape = [&]() {
            if (feather.sampledInWindow) {
                if ( !fillPolygon.empty() ) {
                    cairo_set_source_rgba(cr, 1, 1, 1, 1);
                    setPolygonPath(cr, fillPolygon);
                    cairo_fill(cr);
                }
            } else {
                renderInternalShape(t, mipmapLevel, shapeColor, 1., transform, cr, nullptr, cps);
            }
        };

        // the fill of the shape, without antialiasing: a pixel is in it if its centre is (for the feather). It is the
        // polygon that the feather ramp starts from: the curves that cairo flattens are another polygon, and a pixel
        // centre between the two was in neither the fill nor the ramp, which left a notch on the edge (at a render
        // scale, where the pixels are larger, half of a pixel of the edge, #2413). The antialiased fill below is that
        // of the curves (fillShape()), which keeps the edge of a shape without feather where it was: the polygon is
        // sampled densely enough to be within cairo's flattening tolerance of them, so that a pixel that the curves
        // cover entirely has its centre inside the polygon, and one that they don't touch has it outside. When the
        // shape is sampled in the window, both fills are the polygon of the samples
        cairo_save(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(cr);
        cairo_restore(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        cairo_new_path(cr);
        if ( feather.sampledInWindow || feather.shape.empty() ) {
            fillShape();
        } else {
            cairo_save(cr);
            cairo_set_source_rgba(cr, 1., 1., 1., 1.);
            setPolygonPath(cr, feather.shape);
            cairo_fill(cr);
            cairo_restore(cr);
        }
        cairo_surface_flush(surface);
        const unsigned char* fill = cairo_image_surface_get_data(surface);
        const int stride = cairo_image_surface_get_stride(surface);
        ramp.inside.assign( (std::size_t)width * height, 0 );
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                ramp.inside[(std::size_t)y * width + x] = (fill[y * stride + x] >= 128) ? 1 : 0;
            }
        }

        // the fill again, antialiased: the part of each pixel that the shape covers
        cairo_save(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        cairo_set_antialias(cr, CAIRO_ANTIALIAS_GOOD);
        cairo_new_path(cr);
        fillShape();
        cairo_restore(cr);
        cairo_surface_flush(surface);
        for (int y = 0; y < height; ++y) {
            std::memcpy(&covered[(std::size_t)y * width], fill + y * stride, width);
        }

        // the feather ramp, outward and inward
        ramp.values.assign( (std::size_t)width * height, 0.f );
        drawFeatherRamp(feather, &ramp);

        // the alpha at the centre of pixel i
        const auto centre = [&](std::size_t i) {
            const double r = ramp.values[i];

            return (r == 0.) ? (double)ramp.inside[i] : // the fill, or nothing: most of the pixels
                   ramp.inside[i] ? featherFallOffValue(curve, 1. - r, fallOff) : featherFallOffValue(curve, r, fallOff);
        };

        // the alpha of this time, averaged with the others (motion blur, #2400). The pixels on the edge of the shape
        // are antialiased (#2395): the part c of the pixel inside the shape has the alpha inside the edge there, the
        // rest the alpha outside, each that of the pixel itself on its side of the edge, or else the largest of its
        // neighbours on the other side (1 inside and 0 outside without any): where the feather starts at the edge,
        // the alpha is about the same on both sides; without feather, the alpha is c.
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const std::size_t i = (std::size_t)y * width + x;
                double alpha = centre(i);
                const unsigned char c8 = covered[i];
                if ( (c8 > 0) && (c8 < 255) ) {
                    const bool inside = ramp.inside[i];
                    double other = -1.;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = x + dx;
                            const int ny = y + dy;
                            if ( (nx < 0) || (nx >= width) || (ny < 0) || (ny >= height) ) {
                                continue;
                            }
                            const std::size_t j = (std::size_t)ny * width + nx;
                            if ( (bool)ramp.inside[j] != inside ) {
                                other = std::max( other, centre(j) );
                            }
                        }
                    }
                    if (other < 0.) {
                        other = inside ? 0. : 1.;
                    }
                    const double cov = c8 / 255.;
                    alpha = inside ? cov * alpha + (1. - cov) * other : cov * other + (1. - cov) * alpha;
                }
                if (average) {
                    sum[i] += alpha;
                } else {
                    (*coverage)[i] = (float)alpha;
                }
            }
        }
    }
    for (std::size_t i = 0; i < sum.size(); ++i) {
        (*coverage)[i] = (float)(sum[i] / sampleTimes.size());
    }
} // RotoContextPrivate::renderBezierCoverage


void
RotoContextPrivate::renderFeather_cairo(const std::list<RotoFeatherVertex>& vertices, double shapeColor[3], double fallOff, cairo_pattern_t * mesh)
{
    // Roto feather is rendered as triangles
    assert(vertices.size() >= 3 && vertices.size() % 3 == 0);

    double fallOffInverse = 1. / fallOff;
    
    std::list<RotoFeatherVertex>::const_iterator next = vertices.begin();
    ++next;
    std::list<RotoFeatherVertex>::const_iterator nextNext = next;
    ++nextNext;
    for (std::list<RotoFeatherVertex>::const_iterator it = vertices.begin(); it!=vertices.end(); ) {


        cairo_mesh_pattern_begin_patch(mesh);

        // Only 3 of the 4 vertices are valid
        const RotoFeatherVertex* innerVertices[2] = {0, 0};
        const RotoFeatherVertex* outterVertices[2] = {0, 0};

        {
            int innerIndex = 0;
            int outterIndex = 0;
            if (it->isInner) {
                innerVertices[innerIndex] = &(*it);
                ++innerIndex;
            } else {
                outterVertices[outterIndex] = &(*it);
                ++outterIndex;
            }
            if (next->isInner) {
                assert(innerIndex <= 1);
                if (innerIndex <= 1) {
                    innerVertices[innerIndex] = &(*next);
                    ++innerIndex;
                }
            } else {
                assert(outterIndex <= 1);
                if (outterIndex <= 1) {
                    outterVertices[outterIndex] = &(*next);
                    ++outterIndex;
                }
            }
            if (nextNext->isInner) {
                assert(innerIndex <= 1);
                if (innerIndex <= 1) {
                    innerVertices[innerIndex] = &(*nextNext);
                    ++innerIndex;
                }
            } else {
                assert(outterIndex <= 1);
                if (outterIndex <= 1) {
                    outterVertices[outterIndex] = &(*nextNext);
                    ++outterIndex;
                }
            }
            assert((outterIndex == 1 && innerIndex == 2) || (innerIndex == 1 && outterIndex == 2));
        }
        // make a degenerated coons patch out of the triangle so that we can assign a color to each vertex to emulate simple gouraud shaded triangles
        Point p0, p0p1, p1, p1p0, p2, p2p3, p3p2, p3;
        p0.x = innerVertices[0]->x;
        p0.y = innerVertices[0]->y;
        p1.x = outterVertices[0]->x;
        p1.y = outterVertices[0]->y;
        if (outterVertices[1]) {
            p2.x = outterVertices[1]->x;
            p2.y = outterVertices[1]->y;
        } else {
            // Repeat p1 if only 1 outer vertex
            p2 = p1;
        }
        if (innerVertices[1]) {
            p3.x = innerVertices[1]->x;
            p3.y = innerVertices[1]->y;
        } else {
            // Repeat p0 if only 1 inner vertex
            p3 = p0;
        }


        ///linear interpolation
        p0p1.x = (p0.x * fallOff * 2. + fallOffInverse * p1.x) / (fallOff * 2. + fallOffInverse);
        p0p1.y = (p0.y * fallOff * 2. + fallOffInverse * p1.y) / (fallOff * 2. + fallOffInverse);
        p1p0.x = (p0.x * fallOff + 2. * fallOffInverse * p1.x) / (fallOff + 2. * fallOffInverse);
        p1p0.y = (p0.y * fallOff + 2. * fallOffInverse * p1.y) / (fallOff + 2. * fallOffInverse);


        p2p3.x = (p3.x * fallOff + 2. * fallOffInverse * p2.x) / (fallOff + 2. * fallOffInverse);
        p2p3.y = (p3.y * fallOff + 2. * fallOffInverse * p2.y) / (fallOff + 2. * fallOffInverse);
        p3p2.x = (p3.x * fallOff * 2. + fallOffInverse * p2.x) / (fallOff * 2. + fallOffInverse);
        p3p2.y = (p3.y * fallOff * 2. + fallOffInverse * p2.y) / (fallOff * 2. + fallOffInverse);


        // move to the initial point
        cairo_mesh_pattern_move_to(mesh, p0.x, p0.y);
        cairo_mesh_pattern_curve_to(mesh, p0p1.x, p0p1.y, p1p0.x, p1p0.y, p1.x, p1.y);
        cairo_mesh_pattern_line_to(mesh, p2.x, p2.y);
        cairo_mesh_pattern_curve_to(mesh, p2p3.x, p2p3.y, p3p2.x, p3p2.y, p3.x, p3.y);
        cairo_mesh_pattern_line_to(mesh, p0.x, p0.y);

        // Set the 4 corners color
        // inner is full color

        // IMPORTANT NOTE:
        // The two sqrt below are due to a probable cairo bug.
        // To check whether the bug is present is a given cairo version,
        // make any shape with a very large feather and set
        // opacity to 0.5. Then, zoom on the polygon border to check if the intensity is continuous
        // and approximately equal to 0.5.
        // If the bug if ixed in cairo, please use #if CAIRO_VERSION>xxx to keep compatibility with
        // older Cairo versions.
        cairo_mesh_pattern_set_corner_color_rgba( mesh, 0, shapeColor[0], shapeColor[1], shapeColor[2], 1.);
        // outer is faded
        cairo_mesh_pattern_set_corner_color_rgba(mesh, 1, shapeColor[0], shapeColor[1], shapeColor[2], 0.);
        cairo_mesh_pattern_set_corner_color_rgba(mesh, 2, shapeColor[0], shapeColor[1], shapeColor[2], 0.);
        // inner is full color
        cairo_mesh_pattern_set_corner_color_rgba(mesh, 3, shapeColor[0], shapeColor[1], shapeColor[2], 1.);
        assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);

        cairo_mesh_pattern_end_patch(mesh);


        assert(nextNext != vertices.end());
        ++nextNext;

        // check if we reached the end
        if (nextNext == vertices.end()) {
            break;
        }
        // advance a second time
        ++nextNext;
        if (nextNext == vertices.end()) {
            break;
        }
        // advance a 3rd time
        ++nextNext;
        if (nextNext == vertices.end()) {
            break;
        }

        assert(next != vertices.end());
        ++next;
        assert(next != vertices.end());
        ++next;
        assert(next != vertices.end());
        ++next;
        assert(next != vertices.end());

        assert(it != vertices.end());
        ++it;
        assert(it != vertices.end());
        ++it;
        assert(it != vertices.end());
        ++it;
        assert(it != vertices.end());
    } // for (std::list<RotoFeatherVertex>::const_iterator it = vertices.begin(); it!=vertices.end(); ) 
} // RotoContextPrivate::renderFeather_cairo


struct tessPolygonData
{
    std::list<RotoTriangleFans>* internalFans;
    std::list<RotoTriangles>* internalTriangles;
    std::list<RotoTriangleStrips>* internalStrips;

    std::unique_ptr<RotoTriangleFans> fanBeingEdited;
    std::unique_ptr<RotoTriangles> trianglesBeingEdited;
    std::unique_ptr<RotoTriangleStrips> stripsBeingEdited;

    std::list<std::shared_ptr<Point> > allocatedIntersections;
    unsigned int error;
};

static void tess_begin_primitive_callback(unsigned int which, void *polygonData)
{

    tessPolygonData* myData = (tessPolygonData*)polygonData;
    assert(myData);

    switch (which) {
        case LIBTESS_GL_TRIANGLE_STRIP:
            assert(!myData->stripsBeingEdited);
            // scoped_ptr
            myData->stripsBeingEdited.reset(new RotoTriangleStrips);
            break;
        case LIBTESS_GL_TRIANGLE_FAN:
            assert(!myData->fanBeingEdited);
            // scoped_ptr
            myData->fanBeingEdited.reset(new RotoTriangleFans);
            break;
        case LIBTESS_GL_TRIANGLES:
            assert(!myData->trianglesBeingEdited);
            // scoped_ptr
            myData->trianglesBeingEdited.reset(new RotoTriangles);
            break;
        default:
            assert(false);
            break;
    }
}

static void tess_end_primitive_callback(void *polygonData)
{
    tessPolygonData* myData = (tessPolygonData*)polygonData;
    assert(myData);

    assert((myData->stripsBeingEdited && !myData->fanBeingEdited && !myData->trianglesBeingEdited) ||
           (!myData->stripsBeingEdited && myData->fanBeingEdited && !myData->trianglesBeingEdited) ||
           (!myData->stripsBeingEdited && !myData->fanBeingEdited && myData->trianglesBeingEdited));

    if (myData->stripsBeingEdited) {
        myData->internalStrips->push_back(*myData->stripsBeingEdited);
        myData->stripsBeingEdited.reset();
    } else if (myData->fanBeingEdited) {
        myData->internalFans->push_back(*myData->fanBeingEdited);
        myData->fanBeingEdited.reset();
    } else if (myData->trianglesBeingEdited) {
        myData->internalTriangles->push_back(*myData->trianglesBeingEdited);
        myData->trianglesBeingEdited.reset();
    }

}

static void tess_vertex_callback(void* data /*per-vertex client data*/, void *polygonData)
{
    tessPolygonData* myData = (tessPolygonData*)polygonData;
    assert(myData);

    assert((myData->stripsBeingEdited && !myData->fanBeingEdited && !myData->trianglesBeingEdited) ||
           (!myData->stripsBeingEdited && myData->fanBeingEdited && !myData->trianglesBeingEdited) ||
           (!myData->stripsBeingEdited && !myData->fanBeingEdited && myData->trianglesBeingEdited));

    Point* p = (Point*)data;
    assert(p);

    if (myData->stripsBeingEdited) {
        myData->stripsBeingEdited->vertices.push_back(*p);
    } else if (myData->fanBeingEdited) {
        myData->fanBeingEdited->vertices.push_back(*p);
    } else if (myData->trianglesBeingEdited) {
        myData->trianglesBeingEdited->vertices.push_back(*p);
    }

}

static void tess_error_callback(unsigned int error, void *polygonData)
{
    tessPolygonData* myData = (tessPolygonData*)polygonData;
    assert(myData);
    myData->error = error;
}

static void tess_intersection_combine_callback(double coords[3], void */*data*/[4] /*4 original vertices*/, double /*w*/[4] /*weights*/, void **dataOut, void *polygonData)
{
    tessPolygonData* myData = (tessPolygonData*)polygonData;
    assert(myData);

    std::shared_ptr<Point> ret = std::make_shared<Point>();
    ret->x = coords[0];
    ret->y = coords[1];
    /*new->r = w[0]*d[0]->r + w[1]*d[1]->r + w[2]*d[2]->r + w[3]*d[3]->r;
    new->g = w[0]*d[0]->g + w[1]*d[1]->g + w[2]*d[2]->g + w[3]*d[3]->g;
    new->b = w[0]*d[0]->b + w[1]*d[1]->b + w[2]*d[2]->b + w[3]*d[3]->b;
    new->a = w[0]*d[0]->a + w[1]*d[1]->a + w[2]*d[2]->a + w[3]*d[3]->a;*/
    *dataOut = ret.get();
    myData->allocatedIntersections.push_back(ret);
}

void
RotoContextPrivate::computeTriangles(const Bezier * bezier, double time, unsigned int mipmapLevel, double featherDist,
                                     std::list<RotoFeatherVertex>* featherMesh,
                                     std::list<RotoTriangleFans>* internalFans,
                                     std::list<RotoTriangles>* internalTriangles,
                                     std::list<RotoTriangleStrips>* internalStrips)
{
    ///Note that we do not use the opacity when rendering the bezier, it is rendered with correct floating point opacity/color when converting
    ///to the Natron image.

    bool clockWise = bezier->isFeatherPolygonClockwiseOriented(false, time);

    const double absFeatherDist = std::abs(featherDist);

    std::list<std::list<ParametricPoint> > featherPolygon;
    std::list<std::list<ParametricPoint> > bezierPolygon;

    RectD featherPolyBBox;
    featherPolyBBox.setupInfinity();

#ifdef ROTO_BEZIER_EVAL_ITERATIVE
    int error = -1;
#else
    double error = 1;
#endif

    bezier->evaluateFeatherPointsAtTime_DeCasteljau(false, time, mipmapLevel,error, true, &featherPolygon, &featherPolyBBox);
    bezier->evaluateAtTime_DeCasteljau(false, time, mipmapLevel, error,&bezierPolygon, NULL);


    // First compute the mesh composed of triangles of the feather
    if ( featherPolygon.empty() || bezierPolygon.empty() ) {
        // e.g. the shape crosses the line at infinity of a perspective transform (see Bezier::hasFiniteImageAtTime()),
        // which may have changed since renderBezier() checked it
        return;
    }
    assert( featherPolygon.size() == bezierPolygon.size() );

    std::list<std::list<ParametricPoint> >::const_iterator fIt = featherPolygon.begin();
    for (std::list<std::list<ParametricPoint> > ::const_iterator it = bezierPolygon.begin(); it != bezierPolygon.end(); ++it, ++fIt) {

        // Iterate over each bezier segment.
        // There are the same number of bezier segments for the feather and the internal bezier. Each discretized segment is a contour (list of vertices)

        std::list<ParametricPoint>::const_iterator bSegmentIt = it->begin();
        std::list<ParametricPoint>::const_iterator fSegmentIt = fIt->begin();

        assert(!it->empty() && !fIt->empty());


        // prepare iterators to compute derivatives for feather distance
        std::list<ParametricPoint>::const_iterator fnext = fSegmentIt;
        ++fnext;  // can only be valid since we assert the list is not empty
        if ( fnext == fIt->end() ) {
            fnext = fIt->begin();
        }
        std::list<ParametricPoint>::const_iterator fprev = fIt->end();
        --fprev; // can only be valid since we assert the list is not empty


        // initialize the state with a segment between the first inner vertex and first outer vertex
        RotoFeatherVertex lastInnerVert,lastOutterVert;
        {
            lastInnerVert.x = bSegmentIt->x;
            lastInnerVert.y = bSegmentIt->y;
            lastInnerVert.isInner = true;
            featherMesh->push_back(lastInnerVert);
            ++bSegmentIt;
        }
        if ( fSegmentIt != fIt->end() ) {
            lastOutterVert.x = fSegmentIt->x;
            lastOutterVert.y = fSegmentIt->y;

            if (absFeatherDist) {
                double diffx = fnext->x - fprev->x;
                double diffy = fnext->y - fprev->y;
                double norm = std::sqrt( diffx * diffx + diffy * diffy );
                double dx = (norm != 0) ? -( diffy / norm ) : 0;
                double dy = (norm != 0) ? ( diffx / norm ) : 1;

                if (!clockWise) {
                    lastOutterVert.x -= dx * absFeatherDist;
                    lastOutterVert.y -= dy * absFeatherDist;
                } else {
                    lastOutterVert.x += dx * absFeatherDist;
                    lastOutterVert.y += dy * absFeatherDist;
                }
            }

            lastOutterVert.isInner = false;
            featherMesh->push_back(lastOutterVert);
            ++fSegmentIt;
        }

        if ( fprev != fIt->end() ) {
            ++fprev;
        }
        if ( fnext != fIt->end() ) {
            ++fnext;
        }



        for (;;) {

            if ( fnext == fIt->end() ) {
                fnext = fIt->begin();
            }
            if ( fprev == fIt->end() ) {
                fprev = fIt->begin();
            }

            double inner_t = std::numeric_limits<int>::max();
            double outter_t = std::numeric_limits<int>::max();
            bool gotOne = false;
            if (bSegmentIt != it->end()) {
                inner_t = bSegmentIt->t;
                gotOne = true;
            }
            if (fSegmentIt != fIt->end()) {
                outter_t = fSegmentIt->t;
                gotOne = true;
            }

            if (!gotOne) {
                break;
            }

            // Pick the point with the minimum t
            if (inner_t <= outter_t) {
                if ( bSegmentIt != it->end() ) {
                    lastInnerVert.x = bSegmentIt->x;
                    lastInnerVert.y = bSegmentIt->y;
                    lastInnerVert.isInner = true;
                    featherMesh->push_back(lastInnerVert);
                    ++bSegmentIt;
                }
            } else {
                if ( fSegmentIt != fIt->end() ) {
                    lastOutterVert.x = fSegmentIt->x;
                    lastOutterVert.y = fSegmentIt->y;

                    if (absFeatherDist) {
                        double diffx = fnext->x - fprev->x;
                        double diffy = fnext->y - fprev->y;
                        double norm = std::sqrt( diffx * diffx + diffy * diffy );
                        double dx = (norm != 0) ? -( diffy / norm ) : 0;
                        double dy = (norm != 0) ? ( diffx / norm ) : 1;

                        if (!clockWise) {
                            lastOutterVert.x -= dx * absFeatherDist;
                            lastOutterVert.y -= dy * absFeatherDist;
                        } else {
                            lastOutterVert.x += dx * absFeatherDist;
                            lastOutterVert.y += dy * absFeatherDist;
                        }
                    }
                    lastOutterVert.isInner = false;
                    featherMesh->push_back(lastOutterVert);
                    ++fSegmentIt;
                }


                if ( fprev != fIt->end() ) {
                    ++fprev;
                }
                if ( fnext != fIt->end() ) {
                    ++fnext;
                }
            }

            // Initialize the first segment of the next triangle if we did not reach the end
            if (fSegmentIt == fIt->end() && bSegmentIt == it->end()) {
                break;
            }
            featherMesh->push_back(lastOutterVert);
            featherMesh->push_back(lastInnerVert);


        } // for(;;)


    } // for all points in polygon

    // Now tessellate the internal bezier using glu
    tessPolygonData tessData;
    tessData.internalStrips = internalStrips;
    tessData.internalFans = internalFans;
    tessData.internalTriangles = internalTriangles;
    tessData.error = 0;
    libtess_GLUtesselator* tesselator = libtess_gluNewTess();

    libtess_gluTessCallback(tesselator, LIBTESS_GLU_TESS_BEGIN_DATA, (void (*)())tess_begin_primitive_callback);
    libtess_gluTessCallback(tesselator, LIBTESS_GLU_TESS_VERTEX_DATA, (void (*)())tess_vertex_callback);
    libtess_gluTessCallback(tesselator, LIBTESS_GLU_TESS_END_DATA, (void (*)())tess_end_primitive_callback);
    libtess_gluTessCallback(tesselator, LIBTESS_GLU_TESS_ERROR_DATA, (void (*)())tess_error_callback);
    libtess_gluTessCallback(tesselator, LIBTESS_GLU_TESS_COMBINE_DATA, (void (*)())tess_intersection_combine_callback);

    // From README: if you know that all polygons lie in the x-y plane, call
    // gluTessNormal(tess, 0.0, 0.0, 1.0) before rendering any polygons.
    libtess_gluTessNormal(tesselator, 0, 0, 1);
    libtess_gluTessBeginPolygon(tesselator, (void*)&tessData);
    libtess_gluTessBeginContour(tesselator);

    for (std::list<std::list<ParametricPoint> >::const_iterator it = bezierPolygon.begin(); it != bezierPolygon.end(); ++it) {
        for (std::list<ParametricPoint>::const_iterator it2 = it->begin(); it2 != it->end(); ++it2) {
            double coords[3] = {it2->x, it2->y, 1.};
            libtess_gluTessVertex(tesselator, coords, (void*)&(*it2) /*per-vertex client data*/);
        }
    }


    libtess_gluTessEndContour(tesselator);
    libtess_gluTessEndPolygon(tesselator);
    libtess_gluDeleteTess(tesselator);

    // libtess reports the errors it recovers from: a NaN control point is skipped
    // (GLU_TESS_COORD_TOO_LARGE), and a degenerate shape which it can't tessellate
    // is not filled (GLU_INVALID_OPERATION, e.g. a shape collapsed onto a line).
    if (tessData.error != 0) {
        qDebug() << "Roto: tessellation error" << tessData.error << "for the shape" << QString::fromUtf8( bezier->getScriptName().c_str() ) << "at time" << time;
    }
} // RotoContextPrivate::computeFeatherTriangles

void
RotoContextPrivate::renderInternalShape_cairo(const std::list<RotoTriangles>& triangles,
                                              const std::list<RotoTriangleFans>& fans,
                                              const std::list<RotoTriangleStrips>& strips,
                                              double shapeColor[3], cairo_pattern_t * mesh)
{
    for (std::list<RotoTriangles>::const_iterator it = triangles.begin(); it!=triangles.end(); ++it ) {

        assert(it->vertices.size() >= 3 && it->vertices.size() % 3 == 0);

        int c = 0;
        const Point* coonsPatchStart = 0;
        for (std::list<Point>::const_iterator it2 = it->vertices.begin(); it2!=it->vertices.end(); ++it2) {
            if (c == 0) {
                cairo_mesh_pattern_begin_patch(mesh);
                cairo_mesh_pattern_move_to(mesh, it2->x, it2->y);
                coonsPatchStart = &(*it2);
            } else {
                cairo_mesh_pattern_line_to(mesh, it2->x, it2->y);
            }
            if (c == 2) {
                assert(coonsPatchStart);
                // close coons patch by transforming the triangle into a degenerated coons patch
                cairo_mesh_pattern_line_to(mesh, coonsPatchStart->x, coonsPatchStart->y);
                // IMPORTANT NOTE:
                // The two sqrt below are due to a probable cairo bug.
                // To check whether the bug is present is a given cairo version,
                // make any shape with a very large feather and set
                // opacity to 0.5. Then, zoom on the polygon border to check if the intensity is continuous
                // and approximately equal to 0.5.
                // If the bug if ixed in cairo, please use #if CAIRO_VERSION>xxx to keep compatibility with
                // older Cairo versions.
                cairo_mesh_pattern_set_corner_color_rgba(mesh, 0, shapeColor[0], shapeColor[1], shapeColor[2], 1);
                cairo_mesh_pattern_set_corner_color_rgba(mesh, 1, shapeColor[0], shapeColor[1], shapeColor[2], 1);
                cairo_mesh_pattern_set_corner_color_rgba(mesh, 2, shapeColor[0], shapeColor[1], shapeColor[2], 1);
                cairo_mesh_pattern_set_corner_color_rgba(mesh, 3, shapeColor[0], shapeColor[1], shapeColor[2], 1);
                assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);

                cairo_mesh_pattern_end_patch(mesh);
                c = 0;
            } else {
                ++c;
            }
        }
    }
    for (std::list<RotoTriangleFans>::const_iterator it = fans.begin(); it!=fans.end(); ++it ) {

        assert(it->vertices.size() >= 3);
        std::list<Point>::const_iterator cur = it->vertices.begin();
        const Point* fanStart = &(*(cur));
        ++cur;
        std::list<Point>::const_iterator next = cur;
        ++next;
        for (;next != it->vertices.end();) {
            cairo_mesh_pattern_begin_patch(mesh);
            cairo_mesh_pattern_move_to(mesh, fanStart->x, fanStart->y);
            cairo_mesh_pattern_line_to(mesh, cur->x, cur->y);
            cairo_mesh_pattern_line_to(mesh, next->x, next->y);
            cairo_mesh_pattern_line_to(mesh, fanStart->x, fanStart->y);
            // IMPORTANT NOTE:
            // The two sqrt below are due to a probable cairo bug.
            // To check whether the bug is present is a given cairo version,
            // make any shape with a very large feather and set
            // opacity to 0.5. Then, zoom on the polygon border to check if the intensity is continuous
            // and approximately equal to 0.5.
            // If the bug if ixed in cairo, please use #if CAIRO_VERSION>xxx to keep compatibility with
            // older Cairo versions.
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 0, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 1, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 2, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 3, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);

            cairo_mesh_pattern_end_patch(mesh);

            ++next;
            ++cur;
        }
    }
    for (std::list<RotoTriangleStrips>::const_iterator it = strips.begin(); it!=strips.end(); ++it ) {

        assert(it->vertices.size() >= 3);

        std::list<Point>::const_iterator cur = it->vertices.begin();
        const Point* prevPrev = &(*(cur));
        ++cur;
        const Point* prev = &(*(cur));
        ++cur;
        for (; cur != it->vertices.end(); ++cur) {
            cairo_mesh_pattern_begin_patch(mesh);
            cairo_mesh_pattern_move_to(mesh, prevPrev->x, prevPrev->y);
            cairo_mesh_pattern_line_to(mesh, prev->x, prev->y);
            cairo_mesh_pattern_line_to(mesh, cur->x, cur->y);
            cairo_mesh_pattern_line_to(mesh, prevPrev->x, prevPrev->y);

            // IMPORTANT NOTE:
            // The two sqrt below are due to a probable cairo bug.
            // To check whether the bug is present is a given cairo version,
            // make any shape with a very large feather and set
            // opacity to 0.5. Then, zoom on the polygon border to check if the intensity is continuous
            // and approximately equal to 0.5.
            // If the bug if ixed in cairo, please use #if CAIRO_VERSION>xxx to keep compatibility with
            // older Cairo versions.
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 0, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 1, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 2, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 3, shapeColor[0], shapeColor[1], shapeColor[2], 1);
            assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);

            cairo_mesh_pattern_end_patch(mesh);
            
            prevPrev = prev;
            prev = &(*(cur));
        }
    }
}


void
RotoContextPrivate::renderInternalShape(double time,
                                        unsigned int mipmapLevel,
                                        double /*shapeColor*/[3],
                                        double /*opacity*/,
                                        const Transform::Matrix3x3& transform,
                                        cairo_t* cr,
#ifdef ROTO_USE_MESH_PATTERN_ONLY
                                        cairo_pattern_t* mesh,
#else
                                        cairo_pattern_t* /*mesh*/,
#endif
                                        const BezierCPs & cps)
{
    assert( !cps.empty() );
#ifdef ROTO_USE_MESH_PATTERN_ONLY
    std::list<BezierCPs> coonPatches;
    bezulate(time, cps, &coonPatches);

    for (std::list<BezierCPs>::iterator it = coonPatches.begin(); it != coonPatches.end(); ++it) {
        std::list<BezierCPs> fixedPatch;
        CoonsRegularization::regularize(*it, time, &fixedPatch);
        for (std::list<BezierCPs>::iterator it2 = fixedPatch.begin(); it2 != fixedPatch.end(); ++it2) {
            std::size_t size = it2->size();
            assert(size <= 4 && size >= 2);

            BezierCPs::iterator patchIT = it2->begin();
            BezierCPPtr p0ptr, p1ptr, p2ptr, p3ptr;
            p0ptr = *patchIT;
            ++patchIT;
            if (size == 2) {
                p1ptr = p0ptr;
                p2ptr = *patchIT;
                p3ptr = p2ptr;
            } else if (size == 3) {
                p1ptr = *patchIT;
                p2ptr = *patchIT;
                ++patchIT;
                p3ptr = *patchIT;
            } else if (size == 4) {
                p1ptr = *patchIT;
                ++patchIT;
                p2ptr = *patchIT;
                ++patchIT;
                p3ptr = *patchIT;
            }
            assert(p0ptr && p1ptr && p2ptr && p3ptr);

            Point p0, p0p1, p1p0, p1, p1p2, p2p1, p2p3, p3p2, p2, p3, p3p0, p0p3;

            p0ptr->getLeftBezierPointAtTime(time, &p0p3.x, &p0p3.y);
            p0ptr->getPositionAtTime(time, &p0.x, &p0.y);
            p0ptr->getRightBezierPointAtTime(time, &p0p1.x, &p0p1.y);

            p1ptr->getLeftBezierPointAtTime(time, &p1p0.x, &p1p0.y);
            p1ptr->getPositionAtTime(time, &p1.x, &p1.y);
            p1ptr->getRightBezierPointAtTime(time, &p1p2.x, &p1p2.y);

            p2ptr->getLeftBezierPointAtTime(time, &p2p1.x, &p2p1.y);
            p2ptr->getPositionAtTime(time, &p2.x, &p2.y);
            p2ptr->getRightBezierPointAtTime(time, &p2p3.x, &p2p3.y);

            p3ptr->getLeftBezierPointAtTime(time, &p3p2.x, &p3p2.y);
            p3ptr->getPositionAtTime(time, &p3.x, &p3.y);
            p3ptr->getRightBezierPointAtTime(time, &p3p0.x, &p3p0.y);


            adjustToPointToScale(mipmapLevel, p0.x, p0.y);
            adjustToPointToScale(mipmapLevel, p0p1.x, p0p1.y);
            adjustToPointToScale(mipmapLevel, p1p0.x, p1p0.y);
            adjustToPointToScale(mipmapLevel, p1.x, p1.y);
            adjustToPointToScale(mipmapLevel, p1p2.x, p1p2.y);
            adjustToPointToScale(mipmapLevel, p2p1.x, p2p1.y);
            adjustToPointToScale(mipmapLevel, p2.x, p2.y);
            adjustToPointToScale(mipmapLevel, p2p3.x, p2p3.y);
            adjustToPointToScale(mipmapLevel, p3p2.x, p3p2.y);
            adjustToPointToScale(mipmapLevel, p3.x, p3.y);
            adjustToPointToScale(mipmapLevel, p3p0.x, p3p0.y);
            adjustToPointToScale(mipmapLevel, p0p3.x, p0p3.y);

            // Add a Coons patch such as:

            //         C1  Side 1   C2
            //        +---------------+
            //        |               |
            //        |  P1       P2  |
            //        |               |
            // Side 0 |               | Side 2
            //        |               |
            //        |               |
            //        |  P0       P3  |
            //        |               |
            //        +---------------+
            //        C0     Side 3   C3

            // In the above drawing, C0 is p0, P0 is p0p1, P1 is p1p0, C1 is p1 and so on...

            ///move to C0
            cairo_mesh_pattern_begin_patch(mesh);
            cairo_mesh_pattern_move_to(mesh, p0.x, p0.y);
            if (size == 4) {
                cairo_mesh_pattern_curve_to(mesh, p0p1.x, p0p1.y, p1p0.x, p1p0.y, p1.x, p1.y);
                cairo_mesh_pattern_curve_to(mesh, p1p2.x, p1p2.y, p2p1.x, p2p1.y, p2.x, p2.y);
                cairo_mesh_pattern_curve_to(mesh, p2p3.x, p2p3.y, p3p2.x, p3p2.y, p3.x, p3.y);
                cairo_mesh_pattern_curve_to(mesh, p3p0.x, p3p0.y, p0p3.x, p0p3.y, p0.x, p0.y);
            } else if (size == 3) {
                cairo_mesh_pattern_curve_to(mesh, p0p1.x, p0p1.y, p1p0.x, p1p0.y, p1.x, p1.y);
                cairo_mesh_pattern_line_to(mesh, p2.x, p2.y);
                cairo_mesh_pattern_curve_to(mesh, p2p3.x, p2p3.y, p3p2.x, p3p2.y, p3.x, p3.y);
                cairo_mesh_pattern_curve_to(mesh, p3p0.x, p3p0.y, p0p3.x, p0p3.y, p0.x, p0.y);
            } else {
                assert(size == 2);
                cairo_mesh_pattern_line_to(mesh, p1.x, p1.y);
                cairo_mesh_pattern_curve_to(mesh, p1p2.x, p1p2.y, p2p1.x, p2p1.y, p2.x, p2.y);
                cairo_mesh_pattern_line_to(mesh, p3.x, p3.y);
                cairo_mesh_pattern_curve_to(mesh, p3p0.x, p3p0.y, p0p3.x, p0p3.y, p0.x, p0.y);
            }
            ///Set the 4 corners color

            // IMPORTANT NOTE:
            // The two sqrt below are due to a probable cairo bug.
            // To check whether the bug is present is a given cairo version,
            // make any shape with a very large feather and set
            // opacity to 0.5. Then, zoom on the polygon border to check if the intensity is continuous
            // and approximately equal to 0.5.
            // If the bug if ixed in cairo, please use #if CAIRO_VERSION>xxx to keep compatibility with
            // older Cairo versions.
            cairo_mesh_pattern_set_corner_color_rgba( mesh, 0, shapeColor[0], shapeColor[1], shapeColor[2],
                                                      std::sqrt(opacity) );
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 1, shapeColor[0], shapeColor[1], shapeColor[2],
                                                     opacity);
            cairo_mesh_pattern_set_corner_color_rgba(mesh, 2, shapeColor[0], shapeColor[1], shapeColor[2],
                                                     opacity);
            cairo_mesh_pattern_set_corner_color_rgba( mesh, 3, shapeColor[0], shapeColor[1], shapeColor[2],
                                                      std::sqrt(opacity) );
            assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);

            cairo_mesh_pattern_end_patch(mesh);
        }
    }
#else // ifdef ROTO_USE_MESH_PATTERN_ONLY

    cairo_set_source_rgba(cr, 1, 1, 1, 1);

    BezierCPs::const_iterator point = cps.begin();
    assert( point != cps.end() );
    if ( point == cps.end() ) {
        return;
    }
    BezierCPs::const_iterator nextPoint = point;
    if ( nextPoint != cps.end() ) {
        ++nextPoint;
    }


    Transform::Point3D initCp;
    (*point)->getPositionAtTime(false, time, ViewIdx(0), &initCp.x, &initCp.y);
    initCp.z = 1.;
    // the fill goes through the Euclidean images of the control points, as the feather does (bezierSegmentEval(),
    // #1943); the caller checked that they have one (Bezier::hasFiniteImageAtTime())
    if ( !Transform::mapPoint(transform, &initCp) ) {
        return;
    }

    adjustToPointToScale(mipmapLevel, initCp.x, initCp.y);

    cairo_move_to(cr, initCp.x, initCp.y);

    while ( point != cps.end() ) {
        if ( nextPoint == cps.end() ) {
            nextPoint = cps.begin();
        }

        Transform::Point3D right, nextLeft, next;
        (*point)->getRightBezierPointAtTime(false, time, ViewIdx(0), &right.x, &right.y);
        right.z = 1;
        (*nextPoint)->getLeftBezierPointAtTime(false, time, ViewIdx(0), &nextLeft.x, &nextLeft.y);
        nextLeft.z = 1;
        (*nextPoint)->getPositionAtTime(false, time, ViewIdx(0), &next.x, &next.y);
        next.z = 1;

        if ( !Transform::mapPoint(transform, &right) || !Transform::mapPoint(transform, &nextLeft) || !Transform::mapPoint(transform, &next) ) {
            cairo_new_path(cr);

            return;
        }

        adjustToPointToScale(mipmapLevel, right.x, right.y);
        adjustToPointToScale(mipmapLevel, next.x, next.y);
        adjustToPointToScale(mipmapLevel, nextLeft.x, nextLeft.y);
        cairo_curve_to(cr, right.x, right.y, nextLeft.x, nextLeft.y, next.x, next.y);

        // increment for next iteration
        ++point;
        if ( nextPoint != cps.end() ) {
            ++nextPoint;
        }
    } // while()
//    if (cairo_get_antialias(cr) != CAIRO_ANTIALIAS_NONE ) {
//        cairo_fill_preserve(cr);
//        // These line properties make for a nicer looking polygon mesh
//        cairo_set_line_join(cr, CAIRO_LINE_JOIN_BEVEL);
//        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
//        // Comment out the following call to cairo_set_line width
//        // since the hard-coded width value of 1.0 is not appropriate
//        // for fills of small areas. Instead, use the line width that
//        // has already been set by the user via the above call of
//        // poly_line which in turn calls set_current_context which in
//        // turn calls cairo_set_line_width for the user-specified
//        // width.
//        cairo_set_line_width(cr, 1.0);
//        cairo_stroke(cr);
//    } else {
    cairo_fill(cr);
//    }
#endif // ifdef ROTO_USE_MESH_PATTERN_ONLY
} // RotoContextPrivate::renderInternalShape

struct qpointf_compare_less
{
    bool operator() (const QPointF& lhs,
                     const QPointF& rhs) const
    {
        if (std::abs( lhs.x() - rhs.x() ) < 1e-6) {
            if (std::abs( lhs.y() - rhs.y() ) < 1e-6) {
                return false;
            } else if ( lhs.y() < rhs.y() ) {
                return true;
            } else {
                return false;
            }
        } else if ( lhs.x() < rhs.x() ) {
            return true;
        } else {
            return false;
        }
    }
};

static bool
pointInPolygon(const Point & p,
               const std::list<Point> & polygon,
               const RectD & featherPolyBBox,
               Bezier::FillRuleEnum rule)
{
    ///first check if the point lies inside the bounding box
    if ( (p.x < featherPolyBBox.x1) || (p.x >= featherPolyBBox.x2) || (p.y < featherPolyBBox.y1) || (p.y >= featherPolyBBox.y2)
         || polygon.empty() ) {
        return false;
    }

    int winding_number = 0;
    std::list<Point>::const_iterator last_pt = polygon.begin();
    std::list<Point>::const_iterator last_start = last_pt;
    std::list<Point>::const_iterator cur = last_pt;
    ++cur;
    for (; cur != polygon.end(); ++cur, ++last_pt) {
        Bezier::point_line_intersection(*last_pt, *cur, p, &winding_number);
    }

    // implicitly close last subpath
    if (last_pt != last_start) {
        Bezier::point_line_intersection(*last_pt, *last_start, p, &winding_number);
    }

    return rule == Bezier::eFillRuleWinding
           ? (winding_number != 0)
           : ( (winding_number % 2) != 0 );
}

//From http://www.math.ualberta.ca/~bowman/publications/cad10.pdf
void
RotoContextPrivate::bezulate(double time,
                             const BezierCPs& cps,
                             std::list<BezierCPs>* patches)
{
    BezierCPs simpleClosedCurve = cps;

    while (simpleClosedCurve.size() > 4) {
        bool found = false;
        for (int n = 3; n >= 2; --n) {
            assert( (int)simpleClosedCurve.size() > n );

            //next points at point i + n
            BezierCPs::iterator next = simpleClosedCurve.begin();
            std::advance(next, n);
            std::list<Point> polygon;
            RectD bbox;
            bbox.setupInfinity();
            for (BezierCPs::iterator it = simpleClosedCurve.begin(); it != simpleClosedCurve.end(); ++it) {
                Point p;
                (*it)->getPositionAtTime(false, time, ViewIdx(0), &p.x, &p.y);
                polygon.push_back(p);
                if (p.x < bbox.x1) {
                    bbox.x1 = p.x;
                }
                if (p.x > bbox.x2) {
                    bbox.x2 = p.x;
                }
                if (p.y < bbox.y1) {
                    bbox.y1 = p.y;
                }
                if (p.y > bbox.y2) {
                    bbox.y2 = p.y;
                }
            }


            for (BezierCPs::iterator it = simpleClosedCurve.begin(); it != simpleClosedCurve.end(); ++it) {
                bool nextIsPassedEnd = false;
                if ( next == simpleClosedCurve.end() ) {
                    next = simpleClosedCurve.begin();
                    nextIsPassedEnd = true;
                }

                //mid-point of the line segment between points i and i + n
                Point nextPoint, curPoint;
                (*it)->getPositionAtTime(false, time, ViewIdx(0), &curPoint.x, &curPoint.y);
                (*next)->getPositionAtTime(false, time, ViewIdx(0), &nextPoint.x, &nextPoint.y);

                /*
                 * Compute the number of intersections between the current line segment [it,next] and all other line segments
                 * If the number of intersections is different of 2, ignore this segment.
                 */
                QLineF line( QPointF(curPoint.x, curPoint.y), QPointF(nextPoint.x, nextPoint.y) );
                std::set<QPointF, qpointf_compare_less> intersections;
                std::list<Point>::const_iterator last_pt = polygon.begin();
                std::list<Point>::const_iterator cur = last_pt;
                ++cur;
                QPointF intersectionPoint;
                for (; cur != polygon.end(); ++cur, ++last_pt) {
                    QLineF polygonSegment( QPointF(last_pt->x, last_pt->y), QPointF(cur->x, cur->y) );
                    QLineF::IntersectionType intersectType = line.intersects(polygonSegment, &intersectionPoint);

                    if (intersectType == QLineF::BoundedIntersection) {
                        intersections.insert(intersectionPoint);
                    }
                    if (intersections.size() > 2) {
                        break;
                    }
                }

                if (intersections.size() != 2) {
                    continue;
                }

                /*
                 * Check if the midpoint of the line segment [it,next] lies inside the simple closed curve (polygon), otherwise
                 * ignore it.
                 */
                Point midPoint;
                midPoint.x = (nextPoint.x + curPoint.x) / 2.;
                midPoint.y = (nextPoint.y + curPoint.y) / 2.;
                bool isInside = pointInPolygon(midPoint, polygon, bbox, Bezier::eFillRuleWinding);

                if (isInside) {
                    //Make the sub closed curve composed of the path from points i to i + n
                    BezierCPs subCurve;
                    subCurve.push_back(*it);
                    BezierCPs::iterator pointIt = it;
                    for (int i = 0; i < n - 1; ++i) {
                        ++pointIt;
                        if ( pointIt == simpleClosedCurve.end() ) {
                            pointIt = simpleClosedCurve.begin();
                        }
                        subCurve.push_back(*pointIt);
                    }
                    subCurve.push_back(*next);

                    // Ensure that all interior angles are less than 180 degrees.


                    patches->push_back(subCurve);

                    //Remove i + 1 to i + n
                    BezierCPs::iterator eraseStart = it;
                    ++eraseStart;
                    bool eraseStartIsPassedEnd = false;
                    if ( eraseStart == simpleClosedCurve.end() ) {
                        eraseStart = simpleClosedCurve.begin();
                        eraseStartIsPassedEnd = true;
                    }
                    //"it" is  invalidated after the next instructions but we leave the loop anyway
                    assert( !simpleClosedCurve.empty() );
                    if ( (!nextIsPassedEnd && !eraseStartIsPassedEnd) || (nextIsPassedEnd && eraseStartIsPassedEnd) ) {
                        simpleClosedCurve.erase(eraseStart, next);
                    } else {
                        simpleClosedCurve.erase( eraseStart, simpleClosedCurve.end() );
                        if ( !simpleClosedCurve.empty() ) {
                            simpleClosedCurve.erase(simpleClosedCurve.begin(), next);
                        }
                    }
                    found = true;
                    break;
                }

                // increment for next iteration
                if ( next != simpleClosedCurve.end() ) {
                    ++next;
                }
            } // for(it)
            if (found) {
                break;
            }
        } // for(n)

        if (!found) {
            BezierCPs subdivisedCurve;
            //Subdivise the curve at the midpoint of each segment
            BezierCPs::iterator next = simpleClosedCurve.begin();
            if ( next != simpleClosedCurve.end() ) {
                ++next;
            }
            for (BezierCPs::iterator it = simpleClosedCurve.begin(); it != simpleClosedCurve.end(); ++it) {
                if ( next == simpleClosedCurve.end() ) {
                    next = simpleClosedCurve.begin();
                }
                Point p0, p1, p2, p3, p0p1, p1p2, p2p3, p0p1_p1p2, p1p2_p2p3, dest;
                (*it)->getPositionAtTime(false, time, ViewIdx(0), &p0.x, &p0.y);
                (*it)->getRightBezierPointAtTime(false, time, ViewIdx(0), &p1.x, &p1.y);
                (*next)->getLeftBezierPointAtTime(false, time, ViewIdx(0), &p2.x, &p2.y);
                (*next)->getPositionAtTime(false, time, ViewIdx(0), &p3.x, &p3.y);
                Bezier::bezierFullPoint(p0, p1, p2, p3, 0.5, &p0p1, &p1p2, &p2p3, &p0p1_p1p2, &p1p2_p2p3, &dest);
                BezierCPPtr controlPoint = std::make_shared<BezierCP>();
                controlPoint->setStaticPosition(false, dest.x, dest.y);
                controlPoint->setLeftBezierStaticPosition(false, p0p1_p1p2.x, p0p1_p1p2.y);
                controlPoint->setRightBezierStaticPosition(false, p1p2_p2p3.x, p1p2_p2p3.y);
                subdivisedCurve.push_back(*it);
                subdivisedCurve.push_back(controlPoint);

                // increment for next iteration
                if ( next != simpleClosedCurve.end() ) {
                    ++next;
                }
            } // for()
            simpleClosedCurve = subdivisedCurve;
        }
    }
    if ( !simpleClosedCurve.empty() ) {
        assert(simpleClosedCurve.size() >= 2);
        patches->push_back(simpleClosedCurve);
    }
} // RotoContextPrivate::bezulate

void
RotoContextPrivate::applyAndDestroyMask(cairo_t* cr,
                                        cairo_pattern_t* mesh)
{
    assert(cairo_pattern_status(mesh) == CAIRO_STATUS_SUCCESS);
    cairo_set_source(cr, mesh);

    ///paint with the feather with the pattern as a mask
    cairo_mask(cr, mesh);

    cairo_pattern_destroy(mesh);
}

// The Python attribute of the item whose fully qualified name is fullyQualifiedName ("Layer1.Bezier1") in roto, the
// Python object of the Roto context: the object that has it, roto.Layer1, and its name, Bezier1. An item, a layer
// included, may be named with a keyword, as in Natron 2.5 (makeNameScriptFriendly()): roto.Layer1.if is a SyntaxError.
static std::pair<std::string, std::string>
rotoItemPythonAttr(const std::string& roto,
                   const std::string& fullyQualifiedName)
{
    std::string object = roto;
    std::size_t start = 0;
    for (std::size_t dot = fullyQualifiedName.find('.'); dot != std::string::npos; dot = fullyQualifiedName.find('.', start)) {
        object = NATRON_PYTHON_NAMESPACE::pythonGetAttr( object, fullyQualifiedName.substr(start, dot - start) );
        start = dot + 1;
    }

    return std::make_pair( object, fullyQualifiedName.substr(start) );
}

void
RotoContext::changeItemScriptName(const std::string& oldFullyQualifiedName,
                                  const std::string& newFullyQUalifiedName)
{
    if  (oldFullyQualifiedName == newFullyQUalifiedName) {
        return;
    }
    std::string appID = getNode()->getApp()->getAppIDString();
    std::string nodeName = getNode()->getFullyQualifiedName();
    std::string nodeFullName = appID + "." + nodeName;
    std::string err;
    const std::pair<std::string, std::string> oldAttr = rotoItemPythonAttr(nodeFullName + ".roto", oldFullyQualifiedName);
    const std::pair<std::string, std::string> newAttr = rotoItemPythonAttr(nodeFullName + ".roto", newFullyQUalifiedName);
    std::string declStr = NATRON_PYTHON_NAMESPACE::pythonSetAttr( newAttr.first, newAttr.second,
                                                                  NATRON_PYTHON_NAMESPACE::pythonGetAttr(oldAttr.first, oldAttr.second) ) + "\n";
    std::string delStr = NATRON_PYTHON_NAMESPACE::pythonDelAttr(oldAttr.first, oldAttr.second) + "\n";
    std::string script = declStr + delStr;

    if ( !appPTR->isBackground() ) {
        getNode()->getApp()->printAutoDeclaredVariable(script);
    }
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
        getNode()->getApp()->appendPlainTextToScriptEditor(err);
    }
}

void
RotoContext::removeItemAsPythonField(const RotoItemPtr& item)
{
    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( item.get() );

    if (isStroke) {
        ///Strokes are unsupported in Python currently
        return;
    }
    std::string appID = getNode()->getApp()->getAppIDString();
    std::string nodeName = getNode()->getFullyQualifiedName();
    std::string nodeFullName = appID + "." + nodeName;
    std::string err;
    const std::pair<std::string, std::string> attr = rotoItemPythonAttr( nodeFullName + ".roto", item->getFullyQualifiedName() );
    std::string script = NATRON_PYTHON_NAMESPACE::pythonDelAttr(attr.first, attr.second) + "\n";
    if ( !appPTR->isBackground() && !_imp->isCurrentlyLoading ) {
        getNode()->getApp()->printAutoDeclaredVariable(script);
    }
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
        getNode()->getApp()->appendPlainTextToScriptEditor(err);
    }
}

NodePtr
RotoContext::getOrCreateGlobalMergeNode(int *availableInputIndex)
{
    {
        QMutexLocker k(&_imp->rotoContextMutex);
        for (NodesList::iterator it = _imp->globalMergeNodes.begin(); it != _imp->globalMergeNodes.end(); ++it) {
            const std::vector<NodeWPtr> &inputs = (*it)->getInputs();

            //Merge node goes like this: B, A, Mask, A2, A3, A4 ...
            assert( inputs.size() >= 3 && (*it)->getEffectInstance()->isInputMask(2) );
            if ( !inputs[1].lock() ) {
                *availableInputIndex = 1;

                return *it;
            }

            //Leave the B empty to connect the next merge node
            for (std::size_t i = 3; i < inputs.size(); ++i) {
                if ( !inputs[i].lock() ) {
                    *availableInputIndex = (int)i;

                    return *it;
                }
            }
        }
    }

    NodePtr node = getNode();
    //We must create a new merge node
    QString fixedNamePrefix = QString::fromUtf8( node->getScriptName_mt_safe().c_str() );

    fixedNamePrefix.append( QLatin1Char('_') );
    fixedNamePrefix.append( QString::fromUtf8("globalMerge") );
    fixedNamePrefix.append( QLatin1Char('_') );


    CreateNodeArgs args( PLUGINID_OFX_MERGE,  NodeCollectionPtr() );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, kRotoPaintMergeMajorVersion, 0);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, fixedNamePrefix.toStdString());
    
    NodePtr mergeNode = node->getApp()->createNode(args);
    if (!mergeNode) {
        return mergeNode;
    }
    mergeNode->setUseAlpha0ToConvertFromRGBToRGBA(true);
    if ( getNode()->isDuringPaintStrokeCreation() ) {
        mergeNode->setWhileCreatingPaintStroke(true);
    }
    *availableInputIndex = 1;

    QMutexLocker k(&_imp->rotoContextMutex);
    _imp->globalMergeNodes.push_back(mergeNode);

    return mergeNode;
} // RotoContext::getOrCreateGlobalMergeNode

void
RotoContext::refreshBackgroundHold()
{
    // checks, makes and stores the hold in three steps: on the main thread only, as refreshRotoPaintTree()
    assert( QThread::currentThread() == qApp->thread() );
    NodePtr input = getNode()->getInput(0);
    NodePtr hold = getBackgroundHoldNode();

    if ( !input || (getMotionBlurMode() != eRotoMotionBlurModeGlobal) ) {
        // the tree reads the Bg directly (getTreeBackgroundNode())
        if ( hold && hold->getInput(0) ) {
            hold->disconnectInput(0);
        }

        return;
    }
    if (!hold) {
        NodePtr node = getNode();
        QString name = QString::fromUtf8( node->getScriptName_mt_safe().c_str() );
        name.append( QString::fromUtf8("_backgroundHold") );
        CreateNodeArgs args( PLUGINID_NATRON_RENDERTIMEHOLD, NodeCollectionPtr() );
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty<std::string>( kCreateNodeArgsPropNodeInitialName, name.toStdString() );
        hold = node->getApp()->createNode(args);
        if (!hold) {
            return;
        }
        QMutexLocker k(&_imp->rotoContextMutex);
        _imp->backgroundHoldNode = hold;
    }
    if (hold->getInput(0) != input) {
        hold->disconnectInput(0);
        hold->connectInput(input, 0);
    }
}

void
RotoContext::refreshRotoPaintTree()
{
    if (_imp->isCurrentlyLoading) {
        return;
    }

    // Do not use only activated items when defining the shape of the RotoPaint tree otherwise we would have to adjust the tree at each frame.
    std::list<RotoDrawableItemPtr> items = getCurvesByRenderOrder(false /*onlyActivatedItems*/);
    int blendingOperator;
    bool canConcatenate = isRotoPaintTreeConcatenatableInternal(items, &blendingOperator);
    NodePtr globalMerge;
    int globalMergeIndex = -1;
    NodesList mergeNodes;
    {
        QMutexLocker k(&_imp->rotoContextMutex);
        mergeNodes = _imp->globalMergeNodes;
    }
    //ensure that all global merge nodes are disconnected
    for (NodesList::iterator it = mergeNodes.begin(); it != mergeNodes.end(); ++it) {
        int maxInputs = (*it)->getNInputs();
        for (int i = 0; i < maxInputs; ++i) {
            (*it)->disconnectInput(i);
        }
    }
    if (canConcatenate) {
        globalMerge = getOrCreateGlobalMergeNode(&globalMergeIndex);
    }
    refreshBackgroundHold();
    if (globalMerge) {
        NodePtr rotopaintNodeInput = getTreeBackgroundNode();
        //Connect the rotopaint node input (through the hold of the Global mode) to the B input of the Merge
        if (rotopaintNodeInput) {
            globalMerge->connectInput(rotopaintNodeInput, 0);
        }
    }

    for (std::list<RotoDrawableItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        (*it)->refreshNodesConnections();

        if (globalMerge) {
            {
                KnobIPtr mergeOperatorKnob = globalMerge->getKnobByName(kMergeOFXParamOperation);
                KnobChoice* mergeOp = dynamic_cast<KnobChoice*>( mergeOperatorKnob.get() );
                if (mergeOp) {
                    mergeOp->setValue(blendingOperator);
                }
            }

            // the effect node, or in the Global motion-blur mode a paint stroke's hold at the frame
            NodePtr effectNode = (*it)->getEffectOutputNode();
            assert(effectNode);
            //qDebug() << "Connecting" << (*it)->getScriptName().c_str() << "to input" << globalMergeIndex <<
            //"(" << globalMerge->getInputLabel(globalMergeIndex).c_str() << ")" << "of" << globalMerge->getScriptName().c_str();
            globalMerge->connectInput(effectNode, globalMergeIndex);

            ///Refresh for next node
            NodePtr nextMerge = getOrCreateGlobalMergeNode(&globalMergeIndex);
            if (nextMerge != globalMerge) {
                assert( !nextMerge->getInput(0) );
                nextMerge->connectInput(globalMerge, 0);
                globalMerge = nextMerge;
            }
        }
    }
    // the shapes and strokes that the node renders changed (one was added or removed...): the hash of the node does
    // not depend on its tree, so that the next render is not the cached image of the previous one
    NodePtr node = getNode();
    if ( node && !node->getApp()->getProject()->isLoadingProject() ) {
        node->incrementKnobsAge();
    }
} // RotoContext::refreshRotoPaintTree

void
RotoContext::onRotoPaintInputChanged(const NodePtr& node)
{
    if (node) {
    }
    refreshRotoPaintTree();
}

void
RotoContext::declareItemAsPythonField(const RotoItemPtr& item)
{
    std::string appID = getNode()->getApp()->getAppIDString();
    std::string nodeName = getNode()->getFullyQualifiedName();
    std::string nodeFullName = appID + "." + nodeName;
    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( item.get() );

    if (isStroke) {
        ///Strokes are unsupported in Python currently
        return;
    }
    RotoLayer* isLayer = dynamic_cast<RotoLayer*>( item.get() );
    std::string err;
    const std::pair<std::string, std::string> attr = rotoItemPythonAttr( nodeFullName + ".roto", item->getFullyQualifiedName() );
    std::string script = NATRON_PYTHON_NAMESPACE::pythonSetAttr(attr.first, attr.second,
                                                                nodeFullName + ".roto.getItemByName(\"" + item->getScriptName() + "\")") + "\n";
    if ( !appPTR->isBackground() && !_imp->isCurrentlyLoading ) {
        getNode()->getApp()->printAutoDeclaredVariable(script);
    }
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
        getNode()->getApp()->appendPlainTextToScriptEditor(err);
    }

    if (isLayer) {
        const RotoItems& items = isLayer->getItems();
        for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
            declareItemAsPythonField(*it);
        }
    }
}

namespace {
// The Beziers that the load of Natron 2.5 selected for the saved selected item: a Bezier, or every Bezier of a layer
// and of its layers (its linkItemsKnobsRecursively()); not a stroke. Once each.
void
appendNatron25Followers(const RotoItemPtr& item,
                        std::list<BezierPtr>* followers)
{
    if ( const RotoLayerPtr layer = std::dynamic_pointer_cast<RotoLayer>(item) ) {
        const RotoItems items = layer->getItems(); // a copy
        for (RotoItems::const_iterator it = items.begin(); it != items.end(); ++it) {
            appendNatron25Followers(*it, followers);
        }
    } else if ( const BezierPtr bezier = std::dynamic_pointer_cast<Bezier>(item) ) {
        if ( std::find(followers->begin(), followers->end(), bezier) == followers->end() ) {
            followers->push_back(bezier);
        }
    }
}
} // anonymous namespace

void
RotoContext::restoreItemsExpressions(const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                                     bool savedBefore26)
{
    // every item, also those of the deactivated layers
    const std::list<RotoDrawableItemPtr> items = getAllDrawableItems();

    for (std::list<RotoDrawableItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        (*it)->restoreSavedExpressions(oldNewScriptNamesMapping);
    }
    std::list<BezierPtr> natron25Followers;
    if (savedBefore26) {
        const std::list<RotoItemPtr> selected = getSelectedItems(); // a copy
        for (std::list<RotoItemPtr>::const_iterator it = selected.begin(); it != selected.end(); ++it) {
            appendNatron25Followers(*it, &natron25Followers);
        }
    }
    const ChangingLinks changingLinks(&_imp->changingLinks);
    for (std::list<KnobIWPtr>::const_iterator k = _imp->knobs.begin(); k != _imp->knobs.end(); ++k) {
        const KnobIPtr nodeKnob = k->lock();
        if ( !nodeKnob || !nodeKnob->areExpressionsShownOnly() ) {
            continue;
        }
        if (savedBefore26) {
            // Natron 2.5 saved the expression of the node's parameter, and none of the items' that it rendered with:
            // its load selected the saved selection's Beziers, and every Bezier of its selected layers, whose
            // parameters then followed the node's (a stroke wasn't selected again, and kept its own values), linked
            // or not now (selectInternal() links only those of the node's state): each of them gets it
            for (int i = 0; i < nodeKnob->getDimension(); ++i) {
                const std::string expression = nodeKnob->getExpression(i);
                if ( expression.empty() ) {
                    continue;
                }
                bool given = false;
                for (std::list<BezierPtr>::const_iterator it = natron25Followers.begin(); it != natron25Followers.end(); ++it) {
                    const KnobIPtr itemKnob = itemKnobNamed(**it, *nodeKnob);
                    if (!itemKnob) {
                        continue;
                    }
                    copyExpressions(*itemKnob, *nodeKnob, i);
                    if ( !itemKnob->getExpression(i).empty() ) {
                        (*it)->refreshInternalNodesExpressions();
                        given = true;
                    }
                }
                if (!given) {
                    // no item renders with it, as in Natron 2.5, but only the items' expressions are saved now: say
                    // that the next save doesn't keep it
                    const QString message = tr("The expression %1 of the parameter %2, which no shape follows (none "
                                               "was selected when Natron 2.5 saved the project), is not kept: the "
                                               "shapes and strokes have their own expressions, which the node's "
                                               "parameters show for the selected shape.")
                                            .arg( QString::fromUtf8( expression.c_str() ), QString::fromUtf8( nodeKnob->getName().c_str() ) );
                    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getNode()->getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(), message );
                }
            }
        }
        // the node's parameters show the expressions of the selected item that they show the values of
        // (selectInternal())
        for (std::list<RotoDrawableItemWPtr>::const_iterator it = _imp->panelItems.begin(); it != _imp->panelItems.end(); ++it) {
            const RotoDrawableItemPtr item = it->lock();
            const KnobIPtr itemKnob = item ? itemKnobNamed(*item, *nodeKnob) : KnobIPtr();
            if ( itemKnob && (itemKnob->getMaster(0).second == nodeKnob) ) {
                copyExpressions(*nodeKnob, *itemKnob, -1);
                break;
            }
        }
    }
}

RotoContext::RestoringExpressions::RestoringExpressions(const RotoContextPtr& context)
    : _context(context)
{
    if (_context) {
        ++_context->_imp->restoringExpressions;
    }
}

RotoContext::RestoringExpressions::~RestoringExpressions()
{
    if (_context) {
        --_context->_imp->restoringExpressions;
    }
}

void
RotoContext::declarePythonFields()
{
    for (std::list<RotoLayerPtr>::iterator it = _imp->layers.begin(); it != _imp->layers.end(); ++it) {
        declareItemAsPythonField(*it);
    }
}

void
BezierShapeStates::record(const BezierPtr& curve)
{
    if (!curve) {
        return;
    }
    for (std::list<Record>::const_iterator it = _records.begin(); it != _records.end(); ++it) {
        if (it->curve == curve) {
            return;
        }
    }
    Record r;
    r.curve = curve;
    const std::list<BezierCPPtr>& points = curve->getControlPoints();
    for (std::list<BezierCPPtr>::const_iterator it = points.begin(); it != points.end(); ++it) {
        r.points.push_back( std::make_shared<BezierCP>(**it) );
    }
    const std::list<BezierCPPtr>& featherPoints = curve->getFeatherPoints();
    for (std::list<BezierCPPtr>::const_iterator it = featherPoints.begin(); it != featherPoints.end(); ++it) {
        BezierCPPtr fp = std::make_shared<FeatherPoint>(curve);
        fp->clone(**it);
        r.featherPoints.push_back(fp);
    }
    curve->getKeyframeTimes(&r.keyframes);
    for (const std::list<BezierCPPtr>* list : { &points, &featherPoints }) {
        for (std::list<BezierCPPtr>::const_iterator it = list->begin(); it != list->end(); ++it) {
            r.pointKeyframes.push_back( std::set<double>() );
            (*it)->getKeyframeTimes(false, &r.pointKeyframes.back());
        }
    }
    _records.push_back(r);
}

void
BezierShapeStates::restore() const
{
    for (std::list<Record>::const_iterator it = _records.begin(); it != _records.end(); ++it) {
        const BezierPtr& curve = it->curve;
        const std::list<BezierCPPtr>& points = curve->getControlPoints();
        const std::list<BezierCPPtr>& featherPoints = curve->getFeatherPoints();
        if ( ( points.size() != it->points.size() ) || ( featherPoints.size() != it->featherPoints.size() ) ) {
            // the shape has other points: not the state recorded (the undo stack keeps the order of the edits)
            continue;
        }
        // the keyframes added and removed first, which tells the panels, the timeline and the editors; then the
        // points as they were, at each keyframe
        std::set<double> keyframes;
        curve->getKeyframeTimes(&keyframes);
        for (std::set<double>::const_iterator itK = keyframes.begin(); itK != keyframes.end(); ++itK) {
            if ( !it->keyframes.count(*itK) ) {
                curve->removeKeyframe(*itK);
            }
        }
        for (std::set<double>::const_iterator itK = it->keyframes.begin(); itK != it->keyframes.end(); ++itK) {
            if ( !keyframes.count(*itK) ) {
                curve->setKeyframe(*itK);
            }
        }
        std::list<BezierCPPtr>::const_iterator itSaved = it->points.begin();
        for (std::list<BezierCPPtr>::const_iterator itP = points.begin(); itP != points.end(); ++itP, ++itSaved) {
            (*itP)->clone(**itSaved);
        }
        itSaved = it->featherPoints.begin();
        for (std::list<BezierCPPtr>::const_iterator itF = featherPoints.begin(); itF != featherPoints.end(); ++itF, ++itSaved) {
            (*itF)->clone(**itSaved);
        }
        // the orientation of the polygon at each keyframe, which gives the direction of the feather (the clones
        // restored the internal and the gui curves: both orientations)
        curve->refreshPolygonOrientation(false);
        curve->refreshPolygonOrientation(true);
        curve->incrementNodesAge();
    }
}

void
BezierShapeStates::evaluate() const
{
    std::set<RotoContextPtr> contexts;

    for (std::list<Record>::const_iterator it = _records.begin(); it != _records.end(); ++it) {
        RotoContextPtr context = it->curve->getContext();
        if ( context && contexts.insert(context).second ) {
            context->evaluateChange();
        }
    }
}

void
BezierShapeStates::keepChangedKeyframes(BezierShapeStates* before,
                                        BezierShapeStates* after)
{
    std::set<BezierPtr> changed;

    for (std::list<Record>::const_iterator itB = before->_records.begin(); itB != before->_records.end(); ++itB) {
        bool same = false;
        for (std::list<Record>::const_iterator itA = after->_records.begin(); itA != after->_records.end(); ++itA) {
            if (itA->curve == itB->curve) {
                same = (itA->keyframes == itB->keyframes) && (itA->pointKeyframes == itB->pointKeyframes);
                break;
            }
        }
        if (!same) {
            changed.insert(itB->curve);
        }
    }
    BezierShapeStates* states[2] = {before, after};
    for (int i = 0; i < 2; ++i) {
        std::list<Record>& records = states[i]->_records;
        for (std::list<Record>::iterator it = records.begin(); it != records.end(); ) {
            if ( changed.count(it->curve) ) {
                ++it;
            } else {
                it = records.erase(it);
            }
        }
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_RotoContext.cpp"
