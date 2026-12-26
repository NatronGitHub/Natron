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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "PythonUndoGroup.h"

#include <algorithm>
#include <list>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include <QDebug>
#include <QPointer>

#include "Engine/AppInstance.h"
#include "Engine/EffectInstance.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Curve.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

PythonUndoGroupCommand::PythonUndoGroupCommand(const std::string& text)
    : UndoCommand(text)
    , _knobs()
    , _inputs()
    , _nodes()
    , _done(true)
    , _firstRedo(true)
{
}

PythonUndoGroupCommand::~PythonUndoGroupCommand()
{
    // The nodes that the current state does not have were only deactivated: destroy them, as
    // RemoveMultipleNodesCommand and AddMultipleNodesCommand do.
    for (std::list<NodeRecord>::const_iterator it = _nodes.begin(); it != _nodes.end(); ++it) {
        NodePtr node = it->node.lock();
        if ( node && !node->isActivated() && (it->created != _done) ) {
            node->destroyNode(false, false);
        }
    }
}

namespace {
// The link of the dimension of knob, unless the selection makes it (the undo group neither records nor restores those)
std::pair<int, KnobIPtr>
linkOf(const KnobIPtr& knob,
       int dimension)
{
    const std::pair<int, KnobIPtr> master = knob->getMaster(dimension);

    return RotoContext::isSelectionLink(knob, master.second) ? std::make_pair( -1, KnobIPtr() ) : master;
}
}

namespace {
// KnobString::isCallbackNameOnly() of from, given to to, if both are string knobs; with onlyIfStricter, only if it is
// the stricter rule (true), which is set before the text changes, the looser one only after
void
copyCallbackNameOnly(const KnobI& from,
                     KnobI* to,
                     bool onlyIfStricter = false)
{
    const KnobString* fromString = dynamic_cast<const KnobString*>(&from);
    KnobString* toString = dynamic_cast<KnobString*>(to);
    if ( fromString && toString && ( !onlyIfStricter || fromString->isCallbackNameOnly() ) ) {
        toString->setCallbackNameOnly( fromString->isCallbackNameOnly() );
    }
}
}

bool
PythonUndoGroupCommand::getKnobState(const KnobIPtr& knob,
                                     KnobState* state)
{
    state->copy = createKnobCopy(knob);
    if (!state->copy) {
        return false;
    }
    // how a callback text runs (KnobString::isCallbackNameOnly()), which the copy doesn't take
    copyCallbackNameOnly(*knob, state->copy.get());
    const int nDims = knob->getDimension();
    state->expressions.resize(nDims);
    state->expressionsHaveRet.resize(nDims);
    state->masters.resize(nDims);
    for (int i = 0; i < nDims; ++i) {
        state->expressions[i] = knob->getExpression(i);
        state->expressionsHaveRet[i] = knob->isExpressionUsingRetVariable(i);
        const std::pair<int, KnobIPtr> master = linkOf(knob, i);
        state->masters[i] = std::make_pair( master.first, KnobIWPtr(master.second) );
        // The copy keeps the values and the animation; the expressions are recorded above, and set back on the
        // knob itself (setKnobState()). The copy has no holder, so no expression (KnobHelper::setExpressionInternal()):
        // a getValue() of the copy (knobHasState()) reads its values.
    }

    return true;
}

namespace {
// whether the values and the animation of a and b are the same (a and b have the same type)
template <typename T>
bool
sameValues(const KnobIPtr& a,
           const KnobIPtr& b)
{
    Knob<T>* ka = dynamic_cast<Knob<T>*>( a.get() );
    Knob<T>* kb = dynamic_cast<Knob<T>*>( b.get() );
    if (!ka || !kb) {
        return true; // not this type
    }
    for (int i = 0; i < a->getDimension(); ++i) {
        CurvePtr ca = a->getCurve(ViewIdx(0), i);
        CurvePtr cb = b->getCurve(ViewIdx(0), i);
        const KeyFrameSet ka_ = ca ? ca->getKeyFrames_mt_safe() : KeyFrameSet();
        const KeyFrameSet kb_ = cb ? cb->getKeyFrames_mt_safe() : KeyFrameSet();
        if ( (ka_.size() != kb_.size()) || !std::equal( ka_.begin(), ka_.end(), kb_.begin() ) ) {
            return false;
        }
        if ( ka_.empty() && ( ka->getValue(i) != kb->getValue(i) ) ) {
            return false;
        }
    }

    return true;
}
}

bool
PythonUndoGroupCommand::sameKnobState(const KnobState& a,
                                      const KnobState& b)
{
    for (std::size_t i = 0; i < a.expressions.size() && i < b.expressions.size(); ++i) {
        const KnobIPtr masterA = a.masters[i].second.lock();
        if ( (a.expressions[i] != b.expressions[i]) || ( masterA != b.masters[i].second.lock() ) ||
             ( masterA && (a.masters[i].first != b.masters[i].first) ) ) {
            return false;
        }
    }
    // the parametric and bytes knobs are not compared
    return sameValues<int>(a.copy, b.copy) && sameValues<bool>(a.copy, b.copy) &&
           sameValues<double>(a.copy, b.copy) && sameValues<std::string>(a.copy, b.copy);
}

bool
PythonUndoGroupCommand::knobHasState(const KnobIPtr& knob,
                                     const KnobState& state)
{
    KnobState current;

    if ( !getKnobState(knob, &current) ) {
        return true;
    }

    return sameKnobState(current, state);
}

void
PythonUndoGroupCommand::setKnobState(const KnobIPtr& knob,
                                     const KnobState& state)
{
    // the links first: a slave gets its master's values
    const int nDims = std::min( knob->getDimension(), (int)state.masters.size() );
    for (int i = 0; i < nDims; ++i) {
        const std::pair<int, KnobIPtr> current = linkOf(knob, i);
        KnobIPtr master = state.masters[i].second.lock();
        if ( (current.second == master) && ( !master || (current.first == state.masters[i].first) ) ) {
            continue;
        }
        if (current.second) {
            knob->unSlave(i, false);
        }
        if (master) {
            knob->slaveTo(i, master, state.masters[i].first);
        }
    }
    // values and animation (cloneAndUpdateGui() does not clear an expression: they are set below)
    copyCallbackNameOnly(*state.copy, knob.get(), true);
    knob->cloneAndUpdateGui( state.copy.get() );
    copyCallbackNameOnly(*state.copy, knob.get());
    for (int i = 0; i < nDims; ++i) {
        if ( state.expressions[i].empty() ) {
            if ( !knob->getExpression(i).empty() ) {
                knob->clearExpression(i, true);
            }
        } else if ( (knob->getExpression(i) != state.expressions[i]) ||
                    (knob->isExpressionUsingRetVariable(i) != state.expressionsHaveRet[i]) ) {
            try {
                knob->setExpression(i, state.expressions[i], state.expressionsHaveRet[i], false);
            } catch (const std::exception& e) {
                qDebug() << "Undo group: could not restore an expression:" << e.what();
            }
        }
    }
}

void
PythonUndoGroupCommand::recordKnob(const KnobIPtr& knob,
                                   const PythonUndoGroupCommands& later)
{
    if (!knob) {
        return;
    }
    // the later commands that changed the knob, before this change: this one takes their records, and the state
    // before the first of them
    std::optional<KnobState> before;
    RotoItemKnobStates items;
    for (const std::shared_ptr<PythonUndoGroupCommand>& command : later) {
        for (auto it = command->_knobs.begin(); it != command->_knobs.end(); ++it) {
            if (it->knob.lock() == knob) {
                if (!before) {
                    before = it->before;
                    items = it->items;
                }
                command->_knobs.erase(it);
                command->_recordedKnobs.erase( knob.get() );
                break;
            }
        }
    }
    if ( !_recordedKnobs.insert( knob.get() ).second ) {
        return; // the state before the group is already recorded
    }
    KnobRecord r;
    r.knob = knob;
    if (before) {
        r.before = *before;
        r.items = items;
        _knobs.push_back(r);

        return;
    }
    r.items.record(knob);
    if ( !getKnobState(knob, &r.before) ) {
        // a knob without values (button, separator, page...), or a type that cannot be copied
        qDebug() << "Undo group: the changes of" << knob->getName().c_str() << "(" << knob->typeName().c_str() << ") are not recorded";

        return;
    }
    _knobs.push_back(r);
}

void
PythonUndoGroupCommand::recordInputs(const NodePtr& node,
                                     const PythonUndoGroupCommands& later,
                                     int inputNumber)
{
    if (!node) {
        return;
    }
    // as recordKnob(), but the later command keeps the record, marked taken: its redo() sets the inputs after the
    // script (finish()), which the redo of a node change of its own may have changed (Node::activate() and
    // deactivate() change the inputs of the outputs). This command then restores the inputs that the later one
    // changed too.
    std::optional<std::vector<NodeWPtr> > before;
    std::set<int> changed;
    for (const std::shared_ptr<PythonUndoGroupCommand>& command : later) {
        for (InputsRecord& r : command->_inputs) {
            if ( !r.taken && (r.node.lock() == node) ) {
                if (!before) {
                    before = r.before;
                }
                changed.insert( r.changed.begin(), r.changed.end() );
                r.taken = true;
                break;
            }
        }
    }
    InputsRecord* record = NULL;
    if ( _recordedInputs.insert( node.get() ).second ) {
        InputsRecord r;
        r.node = node;
        r.before = before ? *before : node->getInputs_copy();
        _inputs.push_back(r);
        record = &_inputs.back();
    } else {
        for (InputsRecord& r : _inputs) {
            if (r.node.lock() == node) {
                record = &r;
                break;
            }
        }
    }
    if (!record) {
        return;
    }
    record->changed.insert( changed.begin(), changed.end() );
    if (inputNumber >= 0) {
        record->changed.insert(inputNumber);
    } else {
        const int nInputs = std::max( (int)record->before.size(), node->getNInputs() );
        for (int i = 0; i < nInputs; ++i) {
            record->changed.insert(i);
        }
    }
}

void
PythonUndoGroupCommand::recordNodeCreated(const NodePtr& node)
{
    if (!node) {
        return;
    }
    NodeRecord r;
    r.node = node;
    r.created = true;
    r.autoReconnect = false;
    _nodes.push_back(r);
}

// whether n is node, or a node inside it (a Group), at any depth
static bool
isInNode(const NodePtr& n,
         const NodePtr& node)
{
    for (NodePtr current = n; current; ) {
        if (current == node) {
            return true;
        }
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( current->getGroup() );
        current = group ? group->getNode() : NodePtr();
    }

    return false;
}

void
PythonUndoGroupCommand::deleteNode(const NodePtr& node,
                                   bool autoReconnect,
                                   const PythonUndoGroupCommands& later)
{
    if (!node) {
        return;
    }
    // The connections that the deletion changes (Node::deactivate() disconnects the outputs, or reconnects them to
    // the input), as the inputs that the Python API changes: so they compose with the later commands too. Those of
    // the outputs are their inputs connected to the node.
    NodesWList outputs;
    node->getOutputs_mt_safe(outputs);
    for (const NodeWPtr& o : outputs) {
        const NodePtr output = o.lock();
        if (!output) {
            continue;
        }
        const int nInputs = output->getNInputs();
        for (int i = 0; i < nInputs; ++i) {
            if (output->getInput(i) == node) {
                recordInputs(output, later, i);
            }
        }
    }
    recordInputs(node, later);
    // A later command that created the node, or a node inside it (a Group) at any depth, gives its record: this
    // command then creates and deletes it
    for (const std::shared_ptr<PythonUndoGroupCommand>& command : later) {
        for (auto it = command->_nodes.begin(); it != command->_nodes.end(); ) {
            if ( isInNode(it->node.lock(), node) ) {
                _nodes.push_back(*it);
                it = command->_nodes.erase(it);
            } else {
                ++it;
            }
        }
    }
    NodeRecord r;
    r.node = node;
    r.created = false;
    r.autoReconnect = autoReconnect;
    _nodes.push_back(r);
    // as the node graph deletes a node (RemoveMultipleNodesCommand::redo()): kept for undo
    node->deactivate(std::list<NodePtr>(), // outputs to disconnect
                     true, // disconnect all nodes
                     autoReconnect, // reconnect the outputs to the input of this node
                     true, // hide the node GUI
                     true); // trigger a render
}

bool
PythonUndoGroupCommand::isEmpty() const
{
    // the taken records alone change nothing: the script's command restores them
    const bool noInputs = std::all_of( _inputs.begin(), _inputs.end(), [](const InputsRecord& r) { return r.taken; } );

    return _knobs.empty() && noInputs && _nodes.empty();
}

void
PythonUndoGroupCommand::finish(const PythonUndoGroupCommands& later)
{
    // The later commands are undone first, from the last to the first: the state after this group is the one that
    // their undo gives (restoreKnobs() and restoreInputs() keep a knob or an input changed since a command).
    for (std::list<KnobRecord>::iterator it = _knobs.begin(); it != _knobs.end(); ++it) {
        KnobIPtr knob = it->knob.lock();
        if (!knob) {
            continue;
        }
        getKnobState(knob, &it->after);
        for (auto command = later.rbegin(); command != later.rend(); ++command) {
            for (const KnobRecord& r : (*command)->_knobs) {
                if ( r.before.copy && r.after.copy && (r.knob.lock() == knob) && sameKnobState(it->after, r.after) ) {
                    it->after = r.before;
                }
            }
        }
    }
    for (std::list<InputsRecord>::iterator it = _inputs.begin(); it != _inputs.end(); ++it) {
        NodePtr node = it->node.lock();
        if (!node) {
            continue;
        }
        it->after = node->getInputs_copy();
        for (auto command = later.rbegin(); command != later.rend(); ++command) {
            for (const InputsRecord& r : (*command)->_inputs) {
                if ( !r.taken && (r.node.lock() == node) ) {
                    it->after = r.before;
                }
            }
        }
        // the records taken over: redone after this command, they set the same inputs
        for (const std::shared_ptr<PythonUndoGroupCommand>& command : later) {
            for (InputsRecord& r : command->_inputs) {
                if ( r.taken && (r.node.lock() == node) ) {
                    r.after = it->after;
                }
            }
        }
    }
}

void
PythonUndoGroupCommand::restoreKnobs(bool after)
{
    // the restored knobs of each holder, whose knob changed handlers are called once they all have their values:
    // cloneAndUpdateGui() calls none, so an OpenFX effect didn't get the kOfxActionInstanceChanged of the parameters
    // that an undo or a redo changed, and the project didn't rebuild the layer menus of the nodes for its Default
    // Layers (#2788). An undo or a redo is a user edit (kOfxChangeUserEdited "includes undo/redos", OFX 1.5.1
    // ofxCore.h, kOfxActionBeginInstanceChanged). The holders are told in the order in which they come, not in the
    // order of their addresses, so that it is the same in every run. The handlers run Python callbacks, which may
    // destroy the node of a holder that comes later (Effect.destroy()): it is then skipped.
    typedef std::pair<QPointer<KnobHolder>, std::list<KnobIPtr> > HolderKnobs;
    std::vector<HolderKnobs> holders;

    for (std::list<KnobRecord>::reverse_iterator it = _knobs.rbegin(); it != _knobs.rend(); ++it) {
        KnobIPtr knob = it->knob.lock();
        const KnobState& state = after ? it->after : it->before;
        const KnobState& expected = after ? it->before : it->after;
        if (!knob || !state.copy) {
            continue;
        }
        // A knob changed since (e.g. in its settings panel, whose undo stack is another one) keeps its
        // value: restoring the state of the group would silently lose that change.
        if ( !knobHasState(knob, expected) ) {
            qDebug() << "Undo group" << getText().c_str() << ":" << knob->getName().c_str()
                     << "changed since, it is not restored";
            continue;
        }
        setKnobState(knob, state);
        if (!after) {
            // the selected Roto items that kept their own value get it back
            it->items.restore();
        }
        KnobHolder* holder = knob->getHolder();
        if (holder) {
            std::vector<HolderKnobs>::iterator found = holders.begin();
            while ( found != holders.end() && (found->first != holder) ) {
                ++found;
            }
            if ( found == holders.end() ) {
                found = holders.insert( holders.end(), HolderKnobs( holder, std::list<KnobIPtr>() ) );
            }
            found->second.push_back(knob);
        }
    }
    for (const HolderKnobs& h : holders) {
        if (!h.first) {
            continue;
        }
        h.first->callKnobsChangedHandlers(h.second, eValueChangedReasonUserEdited, h.first->getCurrentTime(), false);
        if (h.first) {
            h.first->incrHashAndEvaluate(true, true);
        }
    }
}

// the input i of inputs, null if there is none
static NodePtr
inputAt(const std::vector<NodeWPtr>& inputs,
        int i)
{
    return ( i < (int)inputs.size() ) ? inputs[i].lock() : NodePtr();
}

void
PythonUndoGroupCommand::restoreInputs(bool after)
{
    for (std::list<InputsRecord>::reverse_iterator it = _inputs.rbegin(); it != _inputs.rend(); ++it) {
        NodePtr node = it->node.lock();
        if ( !node || (it->taken && !after) ) {
            continue;
        }
        // Only the inputs that the group changed, and only if they are still as the group left them (the state
        // after it, for undo; before it, for redo): an input changed since, outside the group (in the node graph, by
        // a script outside any group, or by a queued edit of a *Later() function), keeps its connection, as a knob
        // changed since keeps its value (restoreKnobs()). They were all set back, which reverted those (#2551).
        const std::vector<NodeWPtr>& inputs = after ? it->after : it->before;
        const std::vector<NodeWPtr>& expected = after ? it->before : it->after;
        for (int i : it->changed) {
            NodePtr input = inputAt(inputs, i);
            NodePtr current = node->getInput(i);
            if (input == current) {
                continue;
            }
            // an expected input that is deleted now (by this command, or by the node changes that it undoes or
            // redoes) was disconnected by that deletion (Node::deactivate()), not changed since
            const NodePtr expectedInput = inputAt(expected, i);
            const bool disconnectedByDeletion = !current && expectedInput && !expectedInput->isActivated();
            if ( (current != expectedInput) && !disconnectedByDeletion ) {
                qDebug() << "Undo group" << getText().c_str() << ":" << node->getScriptName_mt_safe().c_str()
                         << "input" << i << "changed since, it is not restored";
                continue;
            }
            if (input) {
                node->replaceInput(input, i);
            } else {
                node->disconnectInput(i);
            }
        }
    }
}

void
PythonUndoGroupCommand::setNodesActivated(bool done)
{
    if (done) {
        // redo: in the order of the changes
        for (std::list<NodeRecord>::const_iterator it = _nodes.begin(); it != _nodes.end(); ++it) {
            NodePtr node = it->node.lock();
            if (!node) {
                continue;
            }
            if ( it->created && !node->isActivated() ) {
                node->activate();
            } else if ( !it->created && node->isActivated() ) {
                node->deactivate(std::list<NodePtr>(), true, it->autoReconnect, true, true);
            }
        }
    } else {
        // undo: the most recent change first
        for (std::list<NodeRecord>::const_reverse_iterator it = _nodes.rbegin(); it != _nodes.rend(); ++it) {
            NodePtr node = it->node.lock();
            if (!node) {
                continue;
            }
            if ( it->created && node->isActivated() ) {
                node->deactivate(std::list<NodePtr>(), true, true, true, true);
            } else if ( !it->created && !node->isActivated() ) {
                node->activate();
            }
        }
    }
}

void
PythonUndoGroupCommand::undo()
{
    // the nodes that the group deleted (or created) are deleted while their inputs are restored
    const Node::DeletedNodeChangesAllowed_RAII restoring;
    // the Python callbacks that the knob changed handlers run push no undo step while the stack undoes this one
    const AppInstance::UndoGroupsDisabler noUndoGroups;
    // the reverse of the group: the values, the connections, then the nodes
    restoreKnobs(false);
    restoreInputs(false);
    setNodesActivated(false);
    _done = false;
}

void
PythonUndoGroupCommand::redo()
{
    // the nodes that the group deleted (or created) are deleted while their inputs are restored
    const Node::DeletedNodeChangesAllowed_RAII restoring;
    if (_firstRedo) {
        // pushed after the edits were made
        _firstRedo = false;

        return;
    }
    const AppInstance::UndoGroupsDisabler noUndoGroups; // as in undo()
    setNodesActivated(true);
    restoreInputs(true);
    restoreKnobs(true);
    _done = true;
}

NATRON_NAMESPACE_EXIT
