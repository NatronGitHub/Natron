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

#include "DopeSheetEditorUndoRedo.h"

#include <algorithm>
#include <cassert>
#include <list>
#include <set>
#include <stdexcept>
#include <vector>

#include <QDebug>

#include "Engine/Bezier.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/Knob.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoLayer.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Global/GlobalDefines.h"

#include "Gui/DockablePanel.h"
#include "Gui/KnobGui.h"
#include "Gui/NodeGui.h"
#include "Gui/DopeSheetEditor.h"
#include "Gui/DopeSheet.h"
#include "Gui/DopeSheetView.h"
#include "Gui/KnobGuiContainerHelper.h"

NATRON_NAMESPACE_ENTER

typedef std::map<KnobIWPtr, KnobGui *> KnobsAndGuis;


////////////////////////// Helpers //////////////////////////


NATRON_NAMESPACE_ANONYMOUS_ENTER

// Whether the row of a parameter is one of node's, or one whose parameter or its GUI is gone (NodeUndoCommandI)
bool
isKnobRowOf(const DSKnobPtr& knobRow,
            const Node* node)
{
    if (!knobRow) {
        return false; // the commands skip a row that is gone
    }
    const KnobIPtr knob = knobRow->getInternalKnob();
    if ( !knob || !knobRow->getKnobGui() ) {
        return true;
    }
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( knob->getHolder() );

    return effect && (effect->getNode().get() == node);
}

// Whether the row of a node is node's, or one whose node GUI is gone (NodeUndoCommandI)
bool
isNodeRowOf(const DSNodePtr& nodeRow,
            const Node* node)
{
    if (!nodeRow) {
        return false; // the commands skip a row that is gone
    }
    const NodePtr internalNode = nodeRow->getInternalNode();

    return !internalNode || (internalNode.get() == node);
}

/**
 * @brief Move the node 'reader' on project timeline, by offsetting its
 * starting time by 'dt'.
 */
void
moveReader(const NodePtr &reader,
           double dt)
{
    if (!reader) {
        return; // a node whose GUI is gone (DopeSheetEditor::forgetUndoHistoryOf())
    }
    KnobIntBase *startingTimeKnob = dynamic_cast<KnobIntBase *>( reader->getKnobByName(kReaderParamNameStartingTime).get() );
    assert(startingTimeKnob);
    KnobHelper::ValueChangedReturnCodeEnum s = startingTimeKnob->setValue(startingTimeKnob->getValue() + dt, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0);
    Q_UNUSED(s);
}

// The offset of a TimeOffset node is a double parameter in the TimeOffset plug-in of openfx-misc (version 2), an integer
// one before: the cast to an integer parameter failed an assertion
void
moveTimeOffset(const NodePtr& node,
               double dt)
{
    if (!node) {
        return; // see moveReader()
    }
    KnobIPtr knob = node->getKnobByName(kTimeOffsetParamNameTimeOffset);
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( knob.get() );
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( knob.get() );
    assert(isInt || isDouble);
    if (isInt) {
        ignore_result( isInt->setValue(isInt->getValue() + dt, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0) );
    } else if (isDouble) {
        ignore_result( isDouble->setValue(isDouble->getValue() + dt, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0) );
    }
}

void
moveFrameRange(const NodePtr& node,
               double dt)
{
    if (!node) {
        return; // see moveReader()
    }
    KnobIntBase* frameRangeKnob = dynamic_cast<KnobIntBase*>( node->getKnobByName(kFrameRangeParamNameFrameRange).get() );
    assert(frameRangeKnob);
    frameRangeKnob->setValues(frameRangeKnob->getValue() + dt, frameRangeKnob->getValue(1)  + dt, ViewSpec::all(), eValueChangedReasonNatronGuiEdited);
}

// Moves the keyframes of each dimension of the own curve of knob (not its master's) by dt, in an order where none
// lands on a keyframe that has not moved yet: from the last one when they move later, from the first one when they
// move earlier. In the order of the times, a move by the gap between two keyframes put the first one onto the second,
// which replaced it (the redo of a drag moves them by its whole distance at once).
void
moveKnobKeyFrames(const KnobIPtr& knob,
                  double dt)
{
    for (int dim = 0; dim < knob->getDimension(); ++dim) {
        const CurvePtr curve = knob->getCurve(ViewIdx(0), dim, true);
        if ( !curve || !curve->isAnimated() ) {
            continue;
        }
        const KeyFrameSet keyframes = curve->getKeyFrames_mt_safe();
        std::vector<double> times;
        for (KeyFrameSet::const_iterator kfIt = keyframes.begin(); kfIt != keyframes.end(); ++kfIt) {
            times.push_back( kfIt->getTime() );
        }
        if (dt > 0) {
            std::reverse( times.begin(), times.end() );
        }
        for (std::size_t i = 0; i < times.size(); ++i) {
            KeyFrame moved;
            knob->moveValueAtTime(eCurveChangeReasonDopeSheet, times[i], ViewSpec::all(), dim, dt, 0, &moved);
        }
    }
}

void
appendDrawableItems(const RotoLayerPtr& layer,
                    std::list<RotoDrawableItemWPtr>* items)
{
    const std::list<RotoItemPtr> children = layer->getItems_mt_safe();

    for (std::list<RotoItemPtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
        const RotoDrawableItemPtr drawable = std::dynamic_pointer_cast<RotoDrawableItem>(*it);
        const RotoLayerPtr childLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
        if (drawable) {
            items->push_back(drawable);
        } else if (childLayer) {
            appendDrawableItems(childLayer, items);
        }
    }
}

// Every shape and stroke of a Roto or RotoPaint node, in all its layers
std::list<RotoDrawableItemWPtr>
getAllDrawableItems(const RotoContext& context)
{
    std::list<RotoDrawableItemWPtr> items;
    const std::list<RotoLayerPtr>& layers = context.getLayers();

    if ( !layers.empty() ) {
        appendDrawableItems(layers.front(), &items); // the base layer
    }

    return items;
}

// Whether a and b have the same nodes, each with the same items in the same order
bool
sameRotoItems(const DSMoveKeysAndNodesCommand::RotoItemsByNode& a,
              const DSMoveKeysAndNodesCommand::RotoItemsByNode& b)
{
    if ( a.size() != b.size() ) {
        return false;
    }
    DSMoveKeysAndNodesCommand::RotoItemsByNode::const_iterator itB = b.begin();
    for (DSMoveKeysAndNodesCommand::RotoItemsByNode::const_iterator itA = a.begin(); itA != a.end(); ++itA, ++itB) {
        if ( (itA->first.lock() != itB->first.lock()) || (itA->second.size() != itB->second.size()) ) {
            return false;
        }
        std::list<RotoDrawableItemWPtr>::const_iterator iB = itB->second.begin();
        for (std::list<RotoDrawableItemWPtr>::const_iterator iA = itA->second.begin(); iA != itA->second.end(); ++iA, ++iB) {
            if ( iA->lock() != iB->lock() ) {
                return false;
            }
        }
    }

    return true;
}

// Moves the keyframes of a Roto or RotoPaint node by dt: those of its items (each parameter of each item, and the
// keyframes of the points of each shape), and those of its own parameters, except the parameters that show the
// selected items' values. A move of these gave their keyframes to every selected item, also to those that kept their
// own values, and left the other items' keyframes where they were.
// An item that follows such a parameter of the node gives it its moved keyframes when it is the only one that follows
// it; when several follow it, each one that moves stops following it and keeps its moved keyframes, until the last
// one, which gives them to the node's parameter (RotoContext::routeSelectedItemKnobChange()). The values are the same:
// the next edit of the node's parameter links the selected items again.
void
moveRotoNode(const NodePtr& node,
             const std::list<RotoDrawableItemWPtr>& items,
             double dt)
{
    const RotoContextPtr context = node->getRotoContext();

    assert(context);
    std::set<std::string> itemKnobNames;
    const std::list<RotoDrawableItemWPtr> allItems = getAllDrawableItems(*context);
    for (std::list<RotoDrawableItemWPtr>::const_iterator it = allItems.begin(); it != allItems.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        if (!item) {
            continue;
        }
        const std::list<KnobIPtr>& knobs = item->getKnobs();
        for (std::list<KnobIPtr>::const_iterator knobIt = knobs.begin(); knobIt != knobs.end(); ++knobIt) {
            itemKnobNames.insert( (*knobIt)->getName() );
        }
    }
    const KnobsVec& nodeKnobs = node->getKnobs();
    for (KnobsVec::const_iterator it = nodeKnobs.begin(); it != nodeKnobs.end(); ++it) {
        if ( (*it)->hasAnimation() && !itemKnobNames.count( (*it)->getName() ) ) {
            moveKnobKeyFrames(*it, dt);
        }
    }

    for (std::list<RotoDrawableItemWPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        const RotoDrawableItemPtr item = it->lock();
        if (!item) {
            continue;
        }
        const std::list<KnobIPtr>& knobs = item->getKnobs();
        for (std::list<KnobIPtr>::const_iterator knobIt = knobs.begin(); knobIt != knobs.end(); ++knobIt) {
            moveKnobKeyFrames(*knobIt, dt);
        }
        const BezierPtr bezier = std::dynamic_pointer_cast<Bezier>(item);
        if (bezier) {
            std::set<double> times;
            bezier->getKeyframeTimes(&times);
            std::list<std::pair<double, double> > moves;
            for (std::set<double>::const_iterator t = times.begin(); t != times.end(); ++t) {
                moves.push_back( std::make_pair(*t, *t + dt) );
            }
            bezier->moveKeyframes(moves);
        }
    }
} // moveRotoNode

void
moveGroupNode(DopeSheetEditor* model,
              const NodePtr& node,
              const DSMoveKeysAndNodesCommand::RotoItemsByNode& rotoItems,
              double dt)
{
    if (!node) {
        return; // see moveReader()
    }
    NodeGroup *group = node->isEffectGroup();

    assert(group);
    // the nodes directly inside the group: a group inside it moves its own (the recursive call below), once
    const NodesList nodes = group->getNodes();

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( !(*it)->isActivated() ) {
            continue;
        }
        NodeGuiPtr nodeGui = std::dynamic_pointer_cast<NodeGui>( (*it)->getNodeGui() );
        assert(nodeGui);
        std::string pluginID = (*it)->getPluginID();
        NodeGroup* isChildGroup = (*it)->isEffectGroup();

        // Move readers
        if (pluginID == PLUGINID_NATRON_READ) {
            moveReader(*it, dt);
        } else if (pluginID == PLUGINID_OFX_TIMEOFFSET) {
            moveTimeOffset(*it, dt);
        } else if (pluginID == PLUGINID_OFX_FRAMERANGE) {
            moveFrameRange(*it, dt);
        } else if (isChildGroup) {
            moveGroupNode(model, *it, rotoItems, dt);
        }

        // Move keyframes
        if ( (*it)->getRotoContext() ) {
            const DSMoveKeysAndNodesCommand::RotoItemsByNode::const_iterator found = rotoItems.find(*it);
            moveRotoNode( *it, found != rotoItems.end() ? found->second : std::list<RotoDrawableItemWPtr>(), dt );
            continue;
        }
        const KnobsVec &knobs = (*it)->getKnobs();

        for (KnobsVec::const_iterator knobIt = knobs.begin(); knobIt != knobs.end(); ++knobIt) {
            if ( (*knobIt)->hasAnimation() ) {
                moveKnobKeyFrames(*knobIt, dt);
            }
        }
    }
} // moveGroupNode

NATRON_NAMESPACE_ANONYMOUS_EXIT


////////////////////////// DSMoveKeysCommand //////////////////////////

bool
DSMoveKeysAndNodesCommand::editsNode(const Node* node) const
{
    for (NodesWList::const_iterator it = _allDifferentNodes.begin(); it != _allDifferentNodes.end(); ++it) {
        const NodePtr moved = it->lock();
        if ( !moved || (moved.get() == node) ) {
            return true;
        }
    }
    for (std::vector<DSNodePtr>::const_iterator it = _nodes.begin(); it != _nodes.end(); ++it) {
        if ( isNodeRowOf(*it, node) ) {
            return true;
        }
    }
    for (DopeSheetKeyPtrList::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isKnobRowOf( (*it)->context.lock(), node ) ) {
            return true;
        }
    }

    return false;
}

DSMoveKeysAndNodesCommand::DSMoveKeysAndNodesCommand(const DopeSheetKeyPtrList &keys,
                                                     const std::vector<DSNodePtr>& nodes,
                                                     double dt,
                                                     DopeSheetEditor *model,
                                                     QUndoCommand *parent)
    : QUndoCommand(parent),
    _keys(keys),
    _nodes(),
    _dt(dt),
    _model(model)
{
    setText( tr("Move selected keys") );
    std::set<NodePtr> nodesSet;
    for (std::vector<DSNodePtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        DopeSheetItemType type = (*it)->getItemType();
        if ( (type != eDopeSheetItemTypeReader) &&
             ( type != eDopeSheetItemTypeGroup) &&
             ( type != eDopeSheetItemTypeTimeOffset) &&
             ( type != eDopeSheetItemTypeFrameRange) ) {
            //Note that Retime nodes cannot be moved
            continue;
        }
        _nodes.push_back(*it);
        nodesSet.insert( (*it)->getInternalNode() );
        NodeGroup* isGroup = (*it)->getInternalNode()->isEffectGroup();
        if (isGroup) {
            NodesList recurseNodes;
            isGroup->getNodes_recursive(recurseNodes, true);
            for (NodesList::iterator it = recurseNodes.begin(); it != recurseNodes.end(); ++it) {
                nodesSet.insert(*it);
            }
        }
    }

    for (DopeSheetKeyPtrList::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobHolder* holder = (*it)->getContext()->getInternalKnob()->getHolder();
        assert(holder);
        EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
        if (isEffect) {
            nodesSet.insert( isEffect->getNode() );
        }
    }

    for (std::set<NodePtr>::iterator it = nodesSet.begin(); it != nodesSet.end(); ++it) {
        _allDifferentNodes.push_back(*it);
        // A moved group moves the keyframes of the Roto nodes inside it (moveRotoNode()): those of their selected
        // items, or of all their items when none is selected, as the Dope Sheet of the reference host shows and moves
        // the selected items of a Roto node, or all of them. The items are those of the first move, also for its undo
        // and redo after a change of the selection. (Roto nodes have no rows, so a Roto node in nodesSet is inside a
        // moved group.)
        const RotoContextPtr context = (*it)->getRotoContext();
        if (!context) {
            continue;
        }
        std::list<RotoDrawableItemWPtr>& items = _rotoItems[*it];
        const std::list<RotoDrawableItemPtr> selected = context->getSelectedCurves();
        if ( selected.empty() ) {
            items = getAllDrawableItems(*context);
        } else {
            // A selected layer is selected with its items, so getSelectedCurves() lists them twice: keep each once
            std::set<const RotoDrawableItem*> seen;
            for (std::list<RotoDrawableItemPtr>::const_iterator itItem = selected.begin(); itItem != selected.end(); ++itItem) {
                if ( seen.insert( itItem->get() ).second ) {
                    items.push_back(*itItem);
                }
            }
        }
    }
}

void
DSMoveKeysAndNodesCommand::undo()
{
    const UndoCommandRunning_RAII running;
    moveSelection(-_dt);
}

void
DSMoveKeysAndNodesCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    moveSelection(_dt);
}

void
DSMoveKeysAndNodesCommand::moveSelection(double dt)
{
    /*
       The view is going to get MANY update() calls since every knob change will trigger a computeNodeRange() in DopeSheetView
       We explicitly disable update on the dopesheet view and re-enable it afterwards.
     */
    DopeSheetView* view = _model->getDopesheetView();

    view->setUpdatesEnabled(false);

    // a block for each node, ended in this order below (or on an exception); the effects outlive their blocks
    std::list<EffectInstancePtr> effects;
    std::list<KnobChanges_RAII> changes;
    for (NodesWList::iterator khIt = _allDifferentNodes.begin(); khIt != _allDifferentNodes.end(); ++khIt) {
        NodePtr node = khIt->lock();
        if (!node) {
            continue;
        }
        effects.push_back( node->getEffectInstance() );
        changes.emplace_back( effects.back().get() );
    }


    //////////Handle selected keyframes
    for (DopeSheetKeyPtrList::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        const DopeSheetKeyPtr& selectedKey = (*it);
        DSKnobPtr knobContext = selectedKey->context.lock();
        KnobGuiPtr knobGui = knobContext ? knobContext->getKnobGui() : KnobGuiPtr();
        if (!knobGui) {
            continue;
        }

        KnobIPtr knob = knobGui->getKnob();

        knob->moveValueAtTime(eCurveChangeReasonDopeSheet, selectedKey->key.getTime(), ViewIdx(0),
                              knobContext->getDimension(),
                              dt, 0, &selectedKey->key);
    }
    ////////////Handle selected nodes
    for (std::vector<DSNodePtr>::iterator it = _nodes.begin(); it != _nodes.end(); ++it) {
        DopeSheetItemType type = (*it)->getItemType();
        if (type == eDopeSheetItemTypeReader) {
            moveReader( (*it)->getInternalNode(), dt );
        } else if (type == eDopeSheetItemTypeFrameRange) {
            moveFrameRange( (*it)->getInternalNode(), dt );
        } else if (type == eDopeSheetItemTypeTimeOffset) {
            moveTimeOffset( (*it)->getInternalNode(), dt );
        } else if (type == eDopeSheetItemTypeGroup) {
            moveGroupNode(_model, (*it)->getInternalNode(), _rotoItems, dt);
        }
    }


    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    view->setUpdatesEnabled(true);


    _model->refreshSelectionBboxAndRedrawView();
} // DSMoveKeysAndNodesCommand::moveSelection

int
DSMoveKeysAndNodesCommand::id() const
{
    return kDopeSheetEditorMoveKeysCommandCompressionID;
}

bool
DSMoveKeysAndNodesCommand::mergeWith(const QUndoCommand *other)
{
    const DSMoveKeysAndNodesCommand *cmd = dynamic_cast<const DSMoveKeysAndNodesCommand *>(other);

    assert(cmd);
    if ( !cmd || ( cmd->id() != id() ) || !sameMergeGroup(*cmd) ) {
        return false;
    }

    if ( cmd->_keys.size() != _keys.size() ) {
        return false;
    }

    if ( cmd->_nodes.size() != _nodes.size() ) {
        return false;
    }

    {
        DopeSheetKeyPtrList::const_iterator itOther = cmd->_keys.begin();

        for (DopeSheetKeyPtrList::const_iterator it = _keys.begin(); it != _keys.end(); ++it, ++itOther) {
            if (*itOther != *it) {
                return false;
            }
        }
    }

    std::vector<DSNodePtr>::const_iterator itOther = cmd->_nodes.begin();
    for (std::vector<DSNodePtr>::const_iterator it = _nodes.begin(); it != _nodes.end(); ++it, ++itOther) {
        if (*itOther != *it) {
            return false;
        }
    }

    // Another drag of the same group after a change of the Roto selection moves other items: it is another undo step
    if ( !sameRotoItems(_rotoItems, cmd->_rotoItems) ) {
        return false;
    }

    _dt += cmd->_dt;

    return true;
}

//////////////////////////DSTransformKeysCommand //////////////////////////

bool
DSTransformKeysCommand::editsNode(const Node* node) const
{
    for (TransformKeys::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isKnobRowOf(it->first, node) ) {
            return true;
        }
    }

    return false;
}

// The KeyFrames of the selected keys
static std::vector<KeyFrame>
getKeys(const DopeSheetKeyPtrList& keys)
{
    std::vector<KeyFrame> ret;

    for (DopeSheetKeyPtrList::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        ret.push_back( (*it)->key );
    }

    return ret;
}

// Gives the selected keys the KeyFrames of getKeys()
static void
setKeys(const DopeSheetKeyPtrList& keys,
        const std::vector<KeyFrame>& keyFrames)
{
    std::vector<KeyFrame>::const_iterator k = keyFrames.begin();

    for (DopeSheetKeyPtrList::const_iterator it = keys.begin(); it != keys.end() && k != keyFrames.end(); ++it, ++k) {
        (*it)->key = *k;
    }
}

DSTransformKeysCommand::DSTransformKeysCommand(const DopeSheetKeyPtrList &keys,
                                               const Transform::Matrix3x3& transform,
                                               DopeSheetEditor *model,
                                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , _firstRedoCalled(false)
    , _transform(transform)
    , _model(model)
{
    for (DopeSheetKeyPtrList::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        DSKnobPtr knobContext = (*it)->context.lock();
        if (!knobContext) {
            continue;
        }

        TransformKeyData& data = _keys[knobContext];
        data.keys.push_back(*it);
    }

    setText( tr("Scale keyframes") );
}

void
DSTransformKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    /*
       The view is going to get MANY update() calls since every knob change will trigger a computeNodeRange() in DopeSheetView
       We explicitly disable update on the dopesheet view and re-enable it afterwards.
     */
    DopeSheetView* view = _model->getDopesheetView();

    view->setUpdatesEnabled(false);

    // a block for each holder, ended in this order below (or on an exception)
    std::list<KnobHolder*> differentKnobs;
    std::list<KnobChanges_RAII> changes;
    for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobHolder* holder = it->first->getInternalKnob()->getHolder();
        if (holder) {
            if ( std::find(differentKnobs.begin(), differentKnobs.end(), holder) == differentKnobs.end() ) {
                differentKnobs.push_back(holder);
                changes.emplace_back(holder);
            }
        }
    }

    for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        it->first->getInternalKnob()->cloneCurve(ViewSpec::all(), it->first->getDimension(), *it->second.oldCurve);
        setKeys(it->second.keys, it->second.oldKeys);
    }
    // the keyframes get back the missing options that they kept (cloneCurve() keeps only those of the same keyframes)
    _oldOptions.restore();
    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    view->setUpdatesEnabled(true);


    _model->refreshSelectionBboxAndRedrawView();
}

void
DSTransformKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_firstRedoCalled);
    /*
       The view is going to get MANY update() calls since every knob change will trigger a computeNodeRange() in DopeSheetView
       We explicitly disable update on the dopesheet view and re-enable it afterwards.
     */
    DopeSheetView* view = _model->getDopesheetView();

    view->setUpdatesEnabled(false);

    // a block for each holder, ended in this order below (or on an exception)
    std::list<KnobHolder*> differentKnobs;
    std::list<KnobChanges_RAII> changes;
    for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobHolder* holder = it->first->getInternalKnob()->getHolder();
        if (holder) {
            if ( std::find(differentKnobs.begin(), differentKnobs.end(), holder) == differentKnobs.end() ) {
                differentKnobs.push_back(holder);
                changes.emplace_back(holder);
            }
        }
    }

    if (!_firstRedoCalled) {
        for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
            it->second.oldCurve.reset( new Curve( *it->first->getInternalKnob()->getCurve( ViewIdx(0), it->first->getDimension() ) ) );
            it->second.oldKeys = getKeys(it->second.keys);
            _oldOptions.record( it->first->getInternalKnob() );
        }
        for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
            for (DopeSheetKeyPtrList::iterator it2 = it->second.keys.begin(); it2 != it->second.keys.end(); ++it2) {
                transformKey(*it2);
            }
        }

        for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
            it->second.newCurve.reset( new Curve( *it->first->getInternalKnob()->getCurve( ViewIdx(0), it->first->getDimension() ) ) );
            it->second.newKeys = getKeys(it->second.keys);
            _newOptions.record( it->first->getInternalKnob() );
        }
        _firstRedoCalled = true;
    } else {
        for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
            it->first->getInternalKnob()->cloneCurve(ViewIdx(0), it->first->getDimension(), *it->second.newCurve);
            setKeys(it->second.keys, it->second.newKeys);
        }
        _newOptions.restore();
    }

    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    view->setUpdatesEnabled(true);


    _model->refreshSelectionBboxAndRedrawView();
}

void
DSTransformKeysCommand::transformKey(const DopeSheetKeyPtr& key)
{
    DSKnobPtr knobContext = key->context.lock();
    KnobGuiPtr knobGui = knobContext ? knobContext->getKnobGui() : KnobGuiPtr();

    if (!knobGui) {
        return; // a row whose parameter GUI is gone (DopeSheetEditor::forgetUndoHistoryOf())
    }

    KnobIPtr knob = knobGui->getKnob();
    knob->transformValueAtTime(eCurveChangeReasonDopeSheet, key->key.getTime(), ViewSpec::all(), knobContext->getDimension(), _transform, &key->key);
}

int
DSTransformKeysCommand::id() const
{
    return kDopeSheetEditorTransformKeysCommandCompressionID;
}

bool
DSTransformKeysCommand::mergeWith(const QUndoCommand *other)
{
    const DSTransformKeysCommand *cmd = dynamic_cast<const DSTransformKeysCommand *>(other);

    assert(cmd);
    if ( !cmd || ( cmd->id() != id() ) || !sameMergeGroup(*cmd) ) {
        return false;
    }

    if ( cmd->_keys.size() != _keys.size() ) {
        return false;
    }
    {
        TransformKeys::const_iterator itOther = cmd->_keys.begin();

        for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it, ++itOther) {
            // the same rows (both maps hold the same rows, in the same order), with the same keys
            if ( (it->first != itOther->first) || ( itOther->second.keys.size() != it->second.keys.size() ) ) {
                return false;
            }

            DopeSheetKeyPtrList::const_iterator kItOther = itOther->second.keys.begin();
            for (DopeSheetKeyPtrList::const_iterator it2 = it->second.keys.begin(); it2 != it->second.keys.end(); ++it2, ++kItOther) {
                if (*it2 != *kItOther) {
                    return false;
                }
            }
        }
    }

    _transform = Transform::matMul(_transform, cmd->_transform);
    // the redo gives the curves after the newer step (the older command keeps its curves before the first step)
    {
        TransformKeys::const_iterator itOther = cmd->_keys.begin();
        for (TransformKeys::iterator it = _keys.begin(); it != _keys.end(); ++it, ++itOther) {
            it->second.newCurve = itOther->second.newCurve;
            it->second.newKeys = itOther->second.newKeys;
        }
    }

    return true;
}

////////////////////////// DSLeftTrimReaderCommand //////////////////////////

bool
DSLeftTrimReaderCommand::editsNode(const Node* node) const
{
    return isNodeRowOf(_readerContext.lock(), node);
}

DSLeftTrimReaderCommand::DSLeftTrimReaderCommand(const DSNodePtr &reader,
                                                 double oldTime,
                                                 double newTime,
                                                 QUndoCommand *parent)
    : QUndoCommand(parent),
    _readerContext(reader),
    _oldTime(oldTime),
    _newTime(newTime)
{
    setText( tr("Trim left") );
}

void
DSLeftTrimReaderCommand::undo()
{
    const UndoCommandRunning_RAII running;
    trimLeft(_oldTime);
}

void
DSLeftTrimReaderCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    trimLeft(_newTime);
}

void
DSLeftTrimReaderCommand::trimLeft(double firstFrame)
{
    DSNodePtr nodeContext = _readerContext.lock();

    if (!nodeContext) {
        return;
    }

    NodePtr node = nodeContext->getInternalNode();
    if (!node) {
        return; // see moveReader()
    }

    KnobIntBase *firstFrameKnob = dynamic_cast<KnobIntBase *>( node->getKnobByName(kReaderParamNameFirstFrame).get() );
    assert(firstFrameKnob);
    if (!firstFrameKnob) {
        return;
    }
    KnobHolder *holder = firstFrameKnob->getHolder();
    EffectInstance *effectInstance = dynamic_cast<EffectInstance *>(holder);
    assert(effectInstance);
    if (!effectInstance) {
        return;
    }
    {
        const KnobChanges_RAII changes(effectInstance);
        KnobHelper::ValueChangedReturnCodeEnum r = firstFrameKnob->setValue(firstFrame, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0);
        Q_UNUSED(r);
    }
}

int
DSLeftTrimReaderCommand::id() const
{
    return kDopeSheetEditorLeftTrimCommandCompressionID;
}

bool
DSLeftTrimReaderCommand::mergeWith(const QUndoCommand *other)
{
    const DSLeftTrimReaderCommand *cmd = dynamic_cast<const DSLeftTrimReaderCommand *>(other);

    assert(cmd);
    if ( !cmd || ( cmd->id() != id() ) || !sameMergeGroup(*cmd) ) {
        return false;
    }

    DSNodePtr node = _readerContext.lock();
    DSNodePtr otherNode = cmd->_readerContext.lock();
    if (!node || !otherNode) {
        return false;
    }

    if (node != otherNode) {
        return false;
    }

    _newTime = cmd->_newTime; // the merged command ends where the newer one does

    return true;
}

////////////////////////// DSRightTrimReaderCommand //////////////////////////

bool
DSRightTrimReaderCommand::editsNode(const Node* node) const
{
    return isNodeRowOf(_readerContext.lock(), node);
}

DSRightTrimReaderCommand::DSRightTrimReaderCommand(const DSNodePtr &reader,
                                                   double oldTime,
                                                   double newTime,
                                                   DopeSheetEditor * /*model*/,
                                                   QUndoCommand *parent)
    : QUndoCommand(parent),
    _readerContext(reader),
    _oldTime(oldTime),
    _newTime(newTime)
{
    setText( tr("Trim right") );
}

void
DSRightTrimReaderCommand::undo()
{
    const UndoCommandRunning_RAII running;
    trimRight(_oldTime);
}

void
DSRightTrimReaderCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    trimRight(_newTime);
}

void
DSRightTrimReaderCommand::trimRight(double lastFrame)
{
    DSNodePtr nodeContext = _readerContext.lock();

    if (!nodeContext) {
        return;
    }

    NodePtr node = nodeContext->getInternalNode();
    if (!node) {
        return; // see moveReader()
    }

    KnobIntBase *lastFrameKnob = dynamic_cast<KnobIntBase *>( node->getKnobByName(kReaderParamNameLastFrame).get() );
    assert(lastFrameKnob);
    if (!lastFrameKnob) {
        return;
    }
    KnobHolder *holder = lastFrameKnob->getHolder();
    EffectInstance *effectInstance = dynamic_cast<EffectInstance *>(holder);
    assert(effectInstance);
    if (!effectInstance) {
        return;
    }
    {
        const KnobChanges_RAII changes(effectInstance);
        KnobHelper::ValueChangedReturnCodeEnum r = lastFrameKnob->setValue(lastFrame, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0);
        Q_UNUSED(r);
    }
}

int
DSRightTrimReaderCommand::id() const
{
    return kDopeSheetEditorRightTrimCommandCompressionID;
}

bool
DSRightTrimReaderCommand::mergeWith(const QUndoCommand *other)
{
    const DSRightTrimReaderCommand *cmd = dynamic_cast<const DSRightTrimReaderCommand *>(other);

    assert(cmd);
    if ( !cmd || ( cmd->id() != id() ) || !sameMergeGroup(*cmd) ) {
        return false;
    }

    DSNodePtr node = _readerContext.lock();
    DSNodePtr otherNode = cmd->_readerContext.lock();
    if (!node || !otherNode) {
        return false;
    }

    if (node != otherNode) {
        return false;
    }

    _newTime = cmd->_newTime; // the merged command ends where the newer one does

    return true;
}

////////////////////////// DSSlipReaderCommand //////////////////////////

bool
DSSlipReaderCommand::editsNode(const Node* node) const
{
    return isNodeRowOf(_readerContext.lock(), node);
}

DSSlipReaderCommand::DSSlipReaderCommand(const DSNodePtr &dsNodeReader,
                                         double dt,
                                         DopeSheetEditor *model,
                                         QUndoCommand *parent)
    : QUndoCommand(parent),
    _readerContext(dsNodeReader),
    _dt(dt),
    _model(model)
{
    setText( tr("Slip reader") );
}

void
DSSlipReaderCommand::undo()
{
    const UndoCommandRunning_RAII running;
    slipReader(-_dt);
}

void
DSSlipReaderCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    slipReader(_dt);
}

int
DSSlipReaderCommand::id() const
{
    return kDopeSheetEditorSlipReaderCommandCompressionID;
}

bool
DSSlipReaderCommand::mergeWith(const QUndoCommand *other)
{
    const DSSlipReaderCommand *cmd = dynamic_cast<const DSSlipReaderCommand *>(other);

    assert(cmd);
    if ( !cmd || ( cmd->id() != id() ) || !sameMergeGroup(*cmd) ) {
        return false;
    }

    DSNodePtr node = _readerContext.lock();
    DSNodePtr otherNode = cmd->_readerContext.lock();
    if (!node || !otherNode) {
        return false;
    }

    if (node != otherNode) {
        return false;
    }

    _dt += cmd->_dt;

    return true;
}

void
DSSlipReaderCommand::slipReader(double dt)
{
    DSNodePtr nodeContext = _readerContext.lock();

    if (!nodeContext) {
        return;
    }

    NodePtr node = nodeContext->getInternalNode();
    if (!node) {
        return; // see moveReader()
    }

    KnobIntBase *firstFrameKnob = dynamic_cast<KnobIntBase *>( node->getKnobByName(kReaderParamNameFirstFrame).get() );
    assert(firstFrameKnob);
    KnobIntBase *lastFrameKnob = dynamic_cast<KnobIntBase *>( node->getKnobByName(kReaderParamNameLastFrame).get() );
    assert(lastFrameKnob);
    KnobIntBase *timeOffsetKnob = dynamic_cast<KnobIntBase *>( node->getKnobByName(kReaderParamNameTimeOffset).get() );
    assert(timeOffsetKnob);
    KnobIntBase *startingTimeKnob = dynamic_cast<KnobIntBase *>( node->getKnobByName(kReaderParamNameStartingTime).get() );
    assert(startingTimeKnob);
    if (!firstFrameKnob || !lastFrameKnob || !timeOffsetKnob || !startingTimeKnob) {
        return;
    }


    /*
       Since the lastFrameKnob and startingTimeKnob have their signal connected to the computeNodeRange function in DopeSheetview
       We disconnect them beforehand and reconnect them afterwards, otherwise the dopesheet view is going to get many redraw() calls
       for nothing.
     */
    DopeSheetView* view = _model->getDopesheetView();
    QObject::disconnect( lastFrameKnob->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)),
                         view, SLOT(onRangeNodeChanged(ViewSpec,int,int)) );
    QObject::disconnect( startingTimeKnob->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)),
                         view, SLOT(onRangeNodeChanged(ViewSpec,int,int)) );
    KnobHolder *holder = lastFrameKnob->getHolder();
    EffectInstance *effectInstance = dynamic_cast<EffectInstance *>(holder);
    assert(effectInstance);
    if (!effectInstance) {
        return;
    }
    {
        const KnobChanges_RAII changes(effectInstance);
        KnobHelper::ValueChangedReturnCodeEnum r;

        r = firstFrameKnob->setValue(firstFrameKnob->getValue() - dt, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0);
        Q_UNUSED(r);
        r = lastFrameKnob->setValue(lastFrameKnob->getValue() - dt, ViewSpec::all(),  0, eValueChangedReasonNatronGuiEdited, 0);
        Q_UNUSED(r);
        r = timeOffsetKnob->setValue(timeOffsetKnob->getValue() + dt, ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited, 0);
        Q_UNUSED(r);
    }


    QObject::connect( lastFrameKnob->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)),
                      view, SLOT(onRangeNodeChanged(ViewSpec,int,int)) );
    QObject::connect( startingTimeKnob->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)),
                      view, SLOT(onRangeNodeChanged(ViewSpec,int,int)) );

    view->update();
} // DSSlipReaderCommand::slipReader

////////////////////////// DSRemoveKeysCommand //////////////////////////

bool
DSRemoveKeysCommand::editsNode(const Node* node) const
{
    for (std::vector<DopeSheetKey>::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isKnobRowOf(it->context.lock(), node) ) {
            return true;
        }
    }

    return false;
}

DSRemoveKeysCommand::DSRemoveKeysCommand(const std::vector<DopeSheetKey> &keys,
                                         DopeSheetEditor *model,
                                         QUndoCommand *parent)
    : QUndoCommand(parent),
    _keys(keys),
    _model(model)
{
    setText( tr("Delete selected keyframes") );
}

void
DSRemoveKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    addOrRemoveKeyframe(true);
    // the keyframes get back the missing options that they kept
    _options.restore();
}

void
DSRemoveKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    for (std::vector<DopeSheetKey>::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        const DSKnobPtr knobContext = it->context.lock();
        if (knobContext) {
            _options.record( knobContext->getInternalKnob() );
        }
    }
    addOrRemoveKeyframe(false);
}

void
DSRemoveKeysCommand::addOrRemoveKeyframe(bool add)
{
    std::set<KnobGuiPtr> knobsSet;
    // a block of the holder of each knob (KnobI::beginChanges()), ended in this order below (or on an exception)
    std::list<KnobChanges_RAII> changes;
    for (std::vector<DopeSheetKey>::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        DopeSheetKey selected = (*it);
        DSKnobPtr knobContext = selected.context.lock();
        KnobGuiPtr knobGui = knobContext ? knobContext->getKnobGui() : KnobGuiPtr();
        if (!knobGui) {
            continue; // see DSTransformKeysCommand::transformKey()
        }

        std::pair<std::set<KnobGuiPtr>::iterator, bool> ok = knobsSet.insert(knobGui);
        if (ok.second) {
            changes.emplace_back( knobGui->getKnob()->getHolder() );
        }
        if (add) {
            knobGui->setKeyframe( selected.key.getTime(), selected.key, knobContext->getDimension(), ViewIdx(0) );
        } else {
            knobGui->removeKeyFrame( selected.key.getTime(), knobContext->getDimension(), ViewIdx(0) );
            knobContext->getTreeItem()->setSelected(false);
        }
    }

    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    _model->refreshSelectionBboxAndRedrawView();
}

////////////////////////// DSSetSelectedKeysInterpolationCommand //////////////////////////

bool
DSSetSelectedKeysInterpolationCommand::editsNode(const Node* node) const
{
    for (std::list<DSKeyInterpolationChange>::const_iterator it = _changes.begin(); it != _changes.end(); ++it) {
        if ( isKnobRowOf(it->_key->context.lock(), node) ) {
            return true;
        }
    }

    return false;
}

DSSetSelectedKeysInterpolationCommand::DSSetSelectedKeysInterpolationCommand(const std::list<DSKeyInterpolationChange> &changes,
                                                                             DopeSheetEditor *model,
                                                                             QUndoCommand *parent)
    : QUndoCommand(parent),
    _changes(changes),
    _model(model)
{
    setText( tr("Set selected keys interpolation") );
}

void
DSSetSelectedKeysInterpolationCommand::undo()
{
    const UndoCommandRunning_RAII running;
    setInterpolation(true);
}

void
DSSetSelectedKeysInterpolationCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    setInterpolation(false);
}

void
DSSetSelectedKeysInterpolationCommand::setInterpolation(bool undo)
{
    // the derivatives of the keyframes of each knob are refreshed once, and each knob has one change
    std::vector<KnobIPtr> knobs;
    for (std::list<DSKeyInterpolationChange>::iterator it = _changes.begin(); it != _changes.end(); ++it) {
        DSKnobPtr knobContext = it->_key->context.lock();
        KnobGuiPtr knobGui = knobContext ? knobContext->getKnobGui() : KnobGuiPtr();
        if (!knobGui) {
            continue; // see DSTransformKeysCommand::transformKey()
        }
        KnobIPtr knob = knobGui->getKnob();
        if ( std::find(knobs.begin(), knobs.end(), knob) == knobs.end() ) {
            knobs.push_back(knob);
            knob->beginCurvesChanges();
        }
    }
    for (std::list<DSKeyInterpolationChange>::iterator it = _changes.begin(); it != _changes.end(); ++it) {
        KeyframeTypeEnum interp = undo ? it->_oldInterpType : it->_newInterpType;
        DSKnobPtr knobContext = it->_key->context.lock();
        KnobGuiPtr knobGui = knobContext ? knobContext->getKnobGui() : KnobGuiPtr();
        if (!knobGui) {
            continue;
        }

        knobGui->getKnob()->setInterpolationAtTime(eCurveChangeReasonDopeSheet,
                                                   ViewSpec::all(),
                                                   knobContext->getDimension(),
                                                   it->_key->key.getTime(),
                                                   interp,
                                                   &it->_key->key);
    }
    for (const KnobIPtr& knob : knobs) {
        ignore_result( knob->endCurvesChanges() );
    }
    // the keyframes returned in the brackets may have had the derivatives from before their refresh: read them again
    for (std::list<DSKeyInterpolationChange>::iterator it = _changes.begin(); it != _changes.end(); ++it) {
        DSKnobPtr knobContext = it->_key->context.lock();
        KnobGuiPtr knobGui = knobContext ? knobContext->getKnobGui() : KnobGuiPtr();
        if (!knobGui) {
            continue;
        }
        CurvePtr curve = knobGui->getKnob()->getCurve( ViewIdx(0), knobContext->getDimension() );
        KeyFrame k;
        if ( curve && curve->getKeyFrameWithTime(it->_key->key.getTime(), &k) ) {
            it->_key->key = k;
        }
    }

    _model->refreshSelectionBboxAndRedrawView();
}

////////////////////////// DSAddKeysCommand //////////////////////////

bool
DSPasteKeysCommand::editsNode(const Node* node) const
{
    for (std::list<DSKnobWPtr>::const_iterator it = _dstKnobs.begin(); it != _dstKnobs.end(); ++it) {
        if ( isKnobRowOf(it->lock(), node) ) {
            return true;
        }
    }

    return false;
}

DSPasteKeysCommand::DSPasteKeysCommand(const std::vector<DopeSheetKey> &keys,
                                       const std::list<DSKnobPtr>& dstKnobs,
                                       bool pasteRelativeToRefTime,
                                       DopeSheetEditor *model,
                                       bool setValuesFromDestination,
                                       QUndoCommand *parent)
    : QUndoCommand(parent),
    _refTime(0),
    _refKeyindex(-1),
    _pasteRelativeToRefTime(pasteRelativeToRefTime),
    _setValuesFromDestination(setValuesFromDestination),
    _keys(),
    _model(model)
{

    for (std::list<DSKnobPtr>::const_iterator it = dstKnobs.begin(); it != dstKnobs.end(); ++it) {
        _dstKnobs.push_back(*it);
    }

    _refTime = _model->getTimelineCurrentTime();
    setText( tr("Paste keyframes") );
    for (std::size_t i = 0; i < keys.size(); ++i) {
        _keys.push_back(keys[i]);
        if (_refKeyindex == -1) {
            _refKeyindex = i;
        } else {
            if ( keys[i].key.getTime() < _keys[_refKeyindex].key.getTime() ) {
                _refKeyindex = i;
            }
        }
    }
}

void
DSPasteKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    addOrRemoveKeyframe(false);
    // the keyframes that were at the times of the pasted ones come back, with their values and interpolations
    restoreReplacedKeys();
}

void
DSPasteKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    recordReplacedKeys();
    addOrRemoveKeyframe(true);
}

bool
DSPasteKeysCommand::pastesTo(const KnobIPtr& knob,
                             std::size_t i) const
{
    // The value of a string keyframe references a string (see StringAnimationManager): string keyframes
    // can only be pasted to string parameters, and other keyframes cannot be pasted to string parameters.
    // (DopeSheet::pasteKeys() warns about them)
    return _setValuesFromDestination ||
           ( _keys[i].isString == ( dynamic_cast<AnimatingKnobStringHelper*>( knob.get() ) != NULL ) );
}

double
DSPasteKeysCommand::pasteTime(std::size_t i) const
{
    const double keyTime = _keys[i].key.getTime();

    return _pasteRelativeToRefTime ? keyTime - _keys[_refKeyindex].key.getTime() + _refTime : keyTime;
}

void
DSPasteKeysCommand::recordReplacedKeys()
{
    _replaced.clear();
    _replacedOptions = ChoiceKeyframeOptionStates();
    for (std::list<DSKnobWPtr>::const_iterator it = _dstKnobs.begin(); it != _dstKnobs.end(); ++it) {
        const DSKnobPtr knobContext = it->lock();
        if (!knobContext) {
            continue;
        }
        const int dim = knobContext->getDimension();
        const KnobIPtr knob = knobContext->getInternalKnob();
        _replacedOptions.record(knob);
        for (std::size_t i = 0; i < _keys.size(); ++i) {
            if ( !pastesTo(knob, i) ) {
                continue;
            }
            const double setTime = pasteTime(i);
            for (int j = 0; j < knob->getDimension(); ++j) {
                if ( (dim != -1) && (j != dim) ) {
                    continue;
                }
                // the curve that the keyframes are set on: during a render, the GUI curve, which has the edits made
                // during it
                const CurvePtr curve = knob->getCurveForKeyFrameSet(ViewIdx(0), j);
                ReplacedKey r;
                if ( !curve || !curve->getKeyFrameWithTime(setTime, &r.key) ) {
                    continue;
                }
                bool recorded = false; // two pasted keyframes at the same time replace one keyframe
                for (std::size_t k = 0; k < _replaced.size() && !recorded; ++k) {
                    recorded = (_replaced[k].knob.lock() == knob) && (_replaced[k].dimension == j) &&
                               (_replaced[k].key.getTime() == setTime);
                }
                if (!recorded) {
                    r.knob = knob;
                    r.dimension = j;
                    _replaced.push_back(r);
                }
            }
        }
    }
}

void
DSPasteKeysCommand::restoreReplacedKeys()
{
    for (std::size_t i = 0; i < _replaced.size(); ++i) {
        const KnobIPtr knob = _replaced[i].knob.lock();
        if (knob) {
            const KnobChanges_RAII changes( knob->getHolder() );
            knob->setKeyFrame(_replaced[i].key, ViewSpec::all(), _replaced[i].dimension, eValueChangedReasonNatronGuiEdited);
        }
    }
    _replacedOptions.restore();
    _model->refreshSelectionBboxAndRedrawView();
}

void
DSPasteKeysCommand::addOrRemoveKeyframe(bool add)
{
    for (std::list<DSKnobWPtr>::const_iterator it = _dstKnobs.begin(); it != _dstKnobs.end(); ++it) {
        DSKnobPtr knobContext = it->lock();
        if (!knobContext) {
            continue;
        }
        // the options that the keyframes pasted to a choice param get, by dimension and time
        std::map<int, KnobChoice::KeyframeOptions> options;
        for (std::size_t i = 0; i < _keys.size(); ++i) {

            int dim = knobContext->getDimension();
            KnobIPtr knob = knobContext->getInternalKnob();
            const KnobChanges_RAII changes( knob->getHolder() );

            if ( !pastesTo(knob, i) ) {
                continue;
            }
            const double setTime = pasteTime(i);

            if (add) {

                for (int j = 0; j < knob->getDimension(); ++j) {
                    if ( (dim == -1) || (j == dim) ) {
                        if (_setValuesFromDestination) {
                            // the value of dimension j at that time
                            knob->onKeyFrameSet(setTime, ViewIdx(0), j);
                        } else {
                            KeyFrame k = _keys[i].key;
                            k.setTime(setTime);

                            knob->setKeyFrame(k, ViewSpec::all(), j, eValueChangedReasonNatronGuiEdited);
                            if ( !_keys[i].option.id.empty() ) {
                                options[j][setTime] = _keys[i].option;
                            }
                        }
                    }
                }
            } else {
                for (int j = 0; j < knob->getDimension(); ++j) {
                    if ( (dim == -1) || (j == dim) ) {
                        knob->deleteValueAtTime(eCurveChangeReasonDopeSheet, setTime, ViewSpec::all(), j, i == 0);
                    }
                }
            }
        }
        // the pasted keyframes get the options of the copied ones: the param changes once more, with the final options
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knobContext->getInternalKnob().get() );
        for (std::map<int, KnobChoice::KeyframeOptions>::const_iterator it2 = options.begin(); isChoice && it2 != options.end(); ++it2) {
            isChoice->pasteKeyframeOptions(it2->second, it2->first);
        }
    }


    _model->refreshSelectionBboxAndRedrawView();
} // DSPasteKeysCommand::addOrRemoveKeyframe

NATRON_NAMESPACE_EXIT
