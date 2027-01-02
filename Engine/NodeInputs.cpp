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

#include "NodePrivate.h"

#include <atomic>
#include <set>
#include <unordered_set>
#include <utility>
#include <vector>

#include <QDebug>
#include <QThread>

#include "Engine/NodeGroup.h"
#include "Engine/PrecompNode.h"
#include "Engine/GroupInput.h"
#include "Engine/GroupOutput.h"
#include "Engine/AppInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/Project.h"
#include "Engine/ViewerInstance.h"
#include "Engine/AbortableRenderInfo.h"
#include "Engine/ThreadPool.h"
#include "Engine/OpenGLViewerI.h"
#include "Engine/PixelAspectReformat.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief Resolves links of the graph in the case of containers (that do not do any rendering but only contain nodes inside)
 * so that algorithms that cycle the tree from bottom to top
 * properly visit all nodes in the correct order
 **/
static NodePtr
applyNodeRedirectionsUpstream(const NodePtr& node,
                              bool useGuiInput)
{
    if (!node) {
        return node;
    }
    NodeGroup* isGrp = node->isEffectGroup();
    if (isGrp) {
        //The node is a group, instead jump directly to the output node input of the  group
        return applyNodeRedirectionsUpstream(isGrp->getOutputNodeInput(useGuiInput), useGuiInput);
    }

    PrecompNode* isPrecomp = dynamic_cast<PrecompNode*>( node->getEffectInstance().get() );
    if (isPrecomp) {
        //The node is a precomp, instead jump directly to the output node of the precomp
        return applyNodeRedirectionsUpstream(isPrecomp->getOutputNode(), useGuiInput);
    }

    GroupInput* isInput = dynamic_cast<GroupInput*>( node->getEffectInstance().get() );
    if (isInput) {
        //The node is a group input,  jump to the corresponding input of the group
        NodeCollectionPtr collection = node->getGroup();
        assert(collection);
        isGrp = dynamic_cast<NodeGroup*>( collection.get() );
        if (isGrp) {
            return applyNodeRedirectionsUpstream(isGrp->getRealInputForInput(useGuiInput, node), useGuiInput);
        }
    }

    return node;
}

/**
 * @brief Resolves links of the graph in the case of containers (that do not do any rendering but only contain nodes inside)
 * so that algorithms that cycle the tree from top to bottom
 * properly visit all nodes in the correct order. Note that one node may translate to several nodes since multiple nodes
 * may be connected to the same node.
 **/
static void
applyNodeRedirectionsDownstream(int recurseCounter,
                                const NodePtr& node,
                                bool useGuiOutputs,
                                NodesList& translated)
{
    NodeGroup* isGrp = node->isEffectGroup();

    if (isGrp) {
        //The node is a group, meaning it should not be taken into account, instead jump directly to the input nodes output of the group
        NodesList inputNodes;
        isGrp->getInputsOutputs(&inputNodes, useGuiOutputs);
        for (NodesList::iterator it2 = inputNodes.begin(); it2 != inputNodes.end(); ++it2) {
            //Call recursively on them
            applyNodeRedirectionsDownstream(recurseCounter + 1, *it2, useGuiOutputs, translated);
        }

        return;
    }

    GroupOutput* isOutput = dynamic_cast<GroupOutput*>( node->getEffectInstance().get() );
    if (isOutput) {
        //The node is the output of a group, its outputs are the outputs of the group
        NodeCollectionPtr collection = isOutput->getNode()->getGroup();
        if (!collection) {
            return;
        }
        isGrp = dynamic_cast<NodeGroup*>( collection.get() );
        if (isGrp) {
            NodesWList groupOutputs;
            if (useGuiOutputs) {
                groupOutputs = isGrp->getNode()->getGuiOutputs();
            } else {
                NodePtr grpNode = isGrp->getNode();
                if (grpNode) {
                    grpNode->getOutputs_mt_safe(groupOutputs);
                }
            }
            for (NodesWList::iterator it2 = groupOutputs.begin(); it2 != groupOutputs.end(); ++it2) {
                //Call recursively on them
                NodePtr output = it2->lock();
                if (output) {
                    applyNodeRedirectionsDownstream(recurseCounter + 1, output, useGuiOutputs, translated);
                }
            }
        }

        return;
    }

    PrecompNodePtr isInPrecomp = node->isPartOfPrecomp();
    if ( isInPrecomp && (isInPrecomp->getOutputNode() == node) ) {
        //This node is the output of the precomp, its outputs are the outputs of the precomp node
        NodesWList groupOutputs;
        if (useGuiOutputs) {
            groupOutputs = isInPrecomp->getNode()->getGuiOutputs();
        } else {
            isInPrecomp->getNode()->getOutputs_mt_safe(groupOutputs);
        }
        for (NodesWList::iterator it2 = groupOutputs.begin(); it2 != groupOutputs.end(); ++it2) {
            //Call recursively on them
            NodePtr output = it2->lock();
            if (output) {
                applyNodeRedirectionsDownstream(recurseCounter + 1, output, useGuiOutputs, translated);
            }
        }

        return;
    }

    //Base case: return this node
    if (recurseCounter > 0) {
        translated.push_back(node);
    }
} // applyNodeRedirectionsDownstream

void
Node::getOutputsWithGroupRedirection(NodesList& outputs) const
{
    NodesList redirections;
    NodePtr thisShared = std::const_pointer_cast<Node>( shared_from_this() );

    applyNodeRedirectionsDownstream(0, thisShared, false, redirections);
    if ( !redirections.empty() ) {
        outputs.insert( outputs.begin(), redirections.begin(), redirections.end() );
    } else {
        QMutexLocker l(&_imp->outputsMutex);
        for (NodesWList::const_iterator it = _imp->outputs.begin(); it != _imp->outputs.end(); ++it) {
            NodePtr output = it->lock();
            if (output) {
                outputs.push_back(output);
            }
        }
    }
}

void
Node::getInputRelatedDataOutputs(NodesList& outputs) const
{
    // The cases of applyNodeRedirectionsDownstream(), one hop at a time: the walks visit the Group, Input and Output
    // nodes that it jumps over (#2100).
    NodeGroup* isGrp = isEffectGroup();
    if (isGrp) {
        std::vector<NodePtr> inputs;
        isGrp->getInputs(&inputs, false);
        outputs.insert( outputs.end(), inputs.begin(), inputs.end() );

        return;
    }
    NodePtr container; // the node whose outputs are the outputs of this one
    if ( dynamic_cast<GroupOutput*>( getEffectInstance().get() ) ) {
        NodeCollectionPtr collection = getGroup();
        NodeGroup* group = dynamic_cast<NodeGroup*>( collection.get() );
        if (group) {
            container = group->getNode();
            if (!container) {
                return;
            }
        }
    } else {
        PrecompNodePtr isInPrecomp = isPartOfPrecomp();
        if ( isInPrecomp && (isInPrecomp->getOutputNode().get() == this) ) {
            container = isInPrecomp->getNode();
        }
    }
    NodesWList containerOutputs;
    if (container) {
        container->getOutputs_mt_safe(containerOutputs);
    } else {
        getOutputs_mt_safe(containerOutputs);
    }
    for (NodesWList::const_iterator it = containerOutputs.begin(); it != containerOutputs.end(); ++it) {
        NodePtr output = it->lock();
        if (output) {
            outputs.push_back(output);
        }
    }
}

NodePtr
Node::getInput(int index) const
{
    return getInputInternal(false, true, index);
}

NodePtr
Node::getInputInternal(bool useGuiInput,
                       bool useGroupRedirections,
                       int index) const
{
    NodePtr parent = _imp->multiInstanceParent.lock();

    if (parent) {
        return parent->getInput(index);
    }
    if (!_imp->inputsInitialized) {
        qDebug() << "Node::getInput(): inputs not initialized";
    }
    NodePtr ret;
    {
        QMutexLocker l(&_imp->inputsMutex);
        if ( ( index >= (int)_imp->inputs.size() ) || (index < 0) ) {
            return NodePtr();
        }

        ret = useGuiInput ? _imp->guiInputs[index].lock() : _imp->inputs[index].lock();
    }
    // Apply the redirections without holding inputsMutex: they take the locks of other nodes and groups
    // (e.g. NodeGroup::getRealInputForInput() takes the group's nodesLock), and the main thread may hold
    // these while taking this node's inputsMutex (see #814).
    if (ret && useGroupRedirections) {
        ret = applyNodeRedirectionsUpstream(ret, useGuiInput);
    }

    return ret;
}

NodePtr
Node::getGuiInput(int index) const
{
    return getInputInternal(true, true, index);
}

NodePtr
Node::getRealInput(int index) const
{
    return getInputInternal(false, false, index);
}

NodePtr
Node::getRealGuiInput(int index) const
{
    return getInputInternal(true, false, index);
}

int
Node::getInputIndex(const Node* node) const
{
    QMutexLocker l(&_imp->inputsMutex);

    for (U32 i = 0; i < _imp->inputs.size(); ++i) {
        if (_imp->inputs[i].lock().get() == node) {
            return i;
        }
    }

    return -1;
}

const std::vector<NodeWPtr> &
Node::getInputs() const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->inputsInitialized);

    NodePtr parent = _imp->multiInstanceParent.lock();
    if (parent) {
        return parent->getInputs();
    }

    return _imp->inputs;
}

const std::vector<NodeWPtr> &
Node::getGuiInputs() const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->inputsInitialized);

    NodePtr parent = _imp->multiInstanceParent.lock();
    if (parent) {
        return parent->getGuiInputs();
    }

    return _imp->guiInputs;
}

std::vector<NodeWPtr>
Node::getInputs_copy() const
{
    assert(_imp->inputsInitialized);

    NodePtr parent = _imp->multiInstanceParent.lock();
    if (parent) {
        return parent->getInputs();
    }

    QMutexLocker l(&_imp->inputsMutex);

    return _imp->inputs;
}

std::string
Node::getInputLabel(int inputNb) const
{
    assert(_imp->inputsInitialized);

    QMutexLocker l(&_imp->inputsLabelsMutex);
    if ( (inputNb < 0) || ( inputNb >= (int)_imp->inputLabels.size() ) ) {
        throw std::invalid_argument("Index out of range");
    }

    return _imp->inputLabels[inputNb];
}

std::string
Node::getInputHint(int inputNb) const
{
    assert(_imp->inputsInitialized);

    QMutexLocker l(&_imp->inputsLabelsMutex);
    if ( (inputNb < 0) || ( inputNb >= (int)_imp->inputHints.size() ) ) {
        throw std::invalid_argument("Index out of range");
    }

    return _imp->inputHints[inputNb];
}

void
Node::setInputLabel(int inputNb, const std::string& label)
{
    {
        QMutexLocker l(&_imp->inputsLabelsMutex);
        if ( (inputNb < 0) || ( inputNb >= (int)_imp->inputLabels.size() ) ) {
            throw std::invalid_argument("Index out of range");
        }
        _imp->inputLabels[inputNb] = label;
    }
    std::map<int, MaskSelector>::iterator foundMask = _imp->maskSelectors.find(inputNb);
    if (foundMask != _imp->maskSelectors.end()) {
        foundMask->second.channel.lock()->setLabel(label);
    }

    std::map<int, ChannelSelector>::iterator foundChannel = _imp->channelsSelectors.find(inputNb);
    if (foundChannel != _imp->channelsSelectors.end()) {
        foundChannel->second.layer.lock()->setLabel(label + std::string(" Layer"));
    }

    Q_EMIT inputEdgeLabelChanged(inputNb, QString::fromUtf8(label.c_str()));
}

void
Node::setInputHint(int inputNb, const std::string& hint)
{
    {
        QMutexLocker l(&_imp->inputsLabelsMutex);
        if ( (inputNb < 0) || ( inputNb >= (int)_imp->inputHints.size() ) ) {
            throw std::invalid_argument("Index out of range");
        }
        _imp->inputHints[inputNb] = hint;
    }
}

bool
Node::isInputVisible(int inputNb) const
{
    QMutexLocker k(&_imp->inputsMutex);
    if (inputNb >= 0 && inputNb < (int)_imp->inputsVisibility.size()) {
        return _imp->inputsVisibility[inputNb];
    } else {
        throw std::invalid_argument("Index out of range");
    }
    return false;
}

void
Node::setInputVisible(int inputNb, bool visible)
{
    {
        QMutexLocker k(&_imp->inputsMutex);
        if (inputNb >= 0 && inputNb < (int)_imp->inputsVisibility.size()) {
            _imp->inputsVisibility[inputNb] = visible;
        } else {
            throw std::invalid_argument("Index out of range");
        }
    }
    Q_EMIT inputVisibilityChanged(inputNb);
}


int
Node::getInputNumberFromLabel(const std::string& inputLabel) const
{
    assert(_imp->inputsInitialized);
    QMutexLocker l(&_imp->inputsLabelsMutex);
    for (U32 i = 0; i < _imp->inputLabels.size(); ++i) {
        if (_imp->inputLabels[i] == inputLabel) {
            return i;
        }
    }

    return -1;
}

bool
Node::isInputOnlyAlpha(int inputNb) const
{
    assert(_imp->inputsInitialized);

    // Called by render threads, while the main thread may change inputsComponents (initializeInputs()).
    // While a GroupInput is being activated, getNInputs() may be larger than inputsComponents.size().
    QMutexLocker l(&_imp->inputsMutex);
    if ( (inputNb < 0) || ( inputNb >= (int)_imp->inputsComponents.size() ) ) {
        return false;
    }
    const std::list<ImagePlaneDesc>& inputSupportedComps = _imp->inputsComponents[inputNb];

    return (inputSupportedComps.size() == 1 && inputSupportedComps.front().getNumComponents() == 1);
}

bool
Node::areInputsInitialized() const
{
    // a multi-instance child (a track of an old Tracker) has its parent's inputs, as in getInputInternal()
    NodePtr parent = _imp->multiInstanceParent.lock();

    return parent ? parent->areInputsInitialized() : _imp->inputsInitialized.load();
}

int
Node::getNInputs() const
{
    // a render thread may ask while the main thread destroys the node (Node::destroyNode())
    EffectInstancePtr effect = getEffectInstance();

    return effect ? effect->getNInputs() : 0;
}

// Removes one entry of node from outputs (the outputs of a node list a node once per input it is connected to)
static void
removeOneOutput(NodesWList* outputs,
                const Node* node)
{
    for (NodesWList::iterator it = outputs->begin(); it != outputs->end(); ++it) {
        if (it->lock().get() == node) {
            outputs->erase(it);

            return;
        }
    }
}

void
Node::initializeInputs()
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    const int inputCount = getNInputs();
    InputsV oldInputs;

    // Query the effect (input labels and hints, accepted components) before taking this node's mutexes:
    // for a group, NodeGroup::getInputLabel() and NodeGroup::isInputMask() take the group's nodesLock, and
    // render threads take nodesLock then inputsMutex (NodeGroup::getRealInputForInput() calls
    // Node::getInput()). Calling them with inputsMutex held could deadlock (see #814).
    std::vector<std::string> inputLabels(inputCount);
    std::vector<std::string> inputHints(inputCount);
    for (int i = 0; i < inputCount; ++i) {
        inputLabels[i] = _imp->effect->getInputLabel(i);
        inputHints[i] = _imp->effect->getInputHint(i);
    }
    {
        QMutexLocker k(&_imp->inputsLabelsMutex);
        _imp->inputLabels.swap(inputLabels);
        _imp->inputHints.swap(inputHints);
    }
    {
        QMutexLocker l(&_imp->lastRenderStartedMutex);
        _imp->inputIsRenderingCounter.resize(inputCount);
    }

    std::vector<std::list<ImagePlaneDesc> > inputsComponents(inputCount);
    for (int i = 0; i < inputCount; ++i) {
        if ( _imp->effect->isInputMask(i) ) {
            //Force alpha for masks
            inputsComponents[i].push_back( ImagePlaneDesc::getAlphaComponents() );
        } else {
            _imp->effect->addAcceptedComponents(i, &inputsComponents[i]);
        }
    }
    std::list<ImagePlaneDesc> outputComponents;
    _imp->effect->addAcceptedComponents(-1, &outputComponents);

    InputsV oldGuiInputs;
    {
        QMutexLocker l(&_imp->inputsMutex);
        oldInputs = _imp->inputs;
        oldGuiInputs = _imp->guiInputs;

        std::vector<bool> oldInputsVisibility = _imp->inputsVisibility;
        _imp->inputIsRenderingCounter.resize(inputCount);
        _imp->inputs.resize(inputCount);
        _imp->guiInputs.resize(inputCount);
        _imp->inputsVisibility.resize(inputCount);
        ///if we added inputs, just set to NULL the new inputs, and add their label to the labels map
        for (int i = 0; i < inputCount; ++i) {
            if ( i < (int)oldInputs.size() ) {
                _imp->inputs[i] = oldInputs[i];
                // a connection made during a render stays pending (it was replaced by the render input)
                _imp->guiInputs[i] = oldGuiInputs[i];
            } else {
                _imp->inputs[i].reset();
                _imp->guiInputs[i].reset();
            }
            if (i < (int) oldInputsVisibility.size()) {
                _imp->inputsVisibility[i] = oldInputsVisibility[i];
            } else {
                _imp->inputsVisibility[i] = true;
            }
        }


        ///Set the components the plug-in accepts
        _imp->inputsComponents.swap(inputsComponents);
        _imp->outputComponents.swap(outputComponents);
    }
    _imp->inputsInitialized = true;

    // The inputs past the new count are gone: this node is no longer one of their outputs, in the graph of the render
    // inputs and in that of the GUI inputs (they stayed listed for good, and the cycle check, Node::isUpstreamOf(),
    // reads them)
    for (std::size_t i = inputCount; i < oldInputs.size(); ++i) {
        removeFromOutputsOf( oldInputs[i].lock(), NodePtr() );
    }
    for (std::size_t i = inputCount; i < oldGuiInputs.size(); ++i) {
        removeFromOutputsOf( NodePtr(), oldGuiInputs[i].lock() );
    }

    Q_EMIT inputsInitialized();
} // Node::initializeInputs


bool
Node::isInputConnected(int inputNb) const
{
    assert(_imp->inputsInitialized);

    return getInput(inputNb) != NULL;
}

bool
Node::hasInputConnected() const
{
    assert(_imp->inputsInitialized);

    NodePtr parent = _imp->multiInstanceParent.lock();
    if (parent) {
        return parent->hasInputConnected();
    }
    QMutexLocker l(&_imp->inputsMutex);
    for (U32 i = 0; i < _imp->inputs.size(); ++i) {
        if ( _imp->inputs[i].lock() ) {
            return true;
        }
    }


    return false;
}


bool
Node::hasMandatoryInputDisconnected() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    InputsV inputs;
    {
        QMutexLocker l(&_imp->inputsMutex);
        inputs = _imp->inputs;
    }
    // Call isInputOptional() without holding inputsMutex: for a group, it takes the group's nodesLock (see #814).
    for (U32 i = 0; i < inputs.size(); ++i) {
        if ( !inputs[i].lock() && !effect->isInputOptional(i) ) {
            return true;
        }
    }

    return false;
}

bool
Node::hasAllInputsConnected() const
{
    QMutexLocker l(&_imp->inputsMutex);

    for (U32 i = 0; i < _imp->inputs.size(); ++i) {
        if ( !_imp->inputs[i].lock() ) {
            return false;
        }
    }

    return true;
}

bool
Node::hasOutputConnected() const
{
    ////Only called by the main-thread
    NodePtr parent = _imp->multiInstanceParent.lock();

    if (parent) {
        return parent->hasOutputConnected();
    }
    if ( isOutputNode() ) {
        return true;
    }
    if ( QThread::currentThread() == qApp->thread() ) {
        if (_imp->outputs.size() == 1) {
            NodePtr output = _imp->outputs.front().lock();

            return !( output->isTrackerNodePlugin() && output->isMultiInstance() );
        } else if (_imp->outputs.size() > 1) {
            return true;
        }
    } else {
        QMutexLocker l(&_imp->outputsMutex);
        if (_imp->outputs.size() == 1) {
            NodePtr output = _imp->outputs.front().lock();

            return !( output->isTrackerNodePlugin() && output->isMultiInstance() );
        } else if (_imp->outputs.size() > 1) {
            return true;
        }
    }

    return false;
}

namespace {
// the nodes visited by the cycle checks of the connections (see Node::getCycleCheckVisitsCount())
std::atomic<unsigned long long> gCycleCheckVisits(0);

// One of the two walks of Node::isUpstreamOf(): from a node, through its neighbours (inputs or outputs) in both graphs,
// each node once, looking for target. The nodes for which inGraph() is false are neither visited nor walked through.
template <typename InGraph>
struct CycleCheckWalk
{
    InGraph inGraph;
    const Node* target;
    std::unordered_set<const Node*> visited;
    std::vector<NodePtr> toVisit; // kept alive until they are visited
    bool found;

    CycleCheckWalk(InGraph inGraph_,
                   const Node* target_)
        : inGraph(inGraph_)
        , target(target_)
        , visited()
        , toVisit()
        , found(false)
    {
    }

    bool done() const
    {
        return found || toVisit.empty();
    }

    // neighbours: the neighbours of the node that was just visited
    template <typename Neighbours>
    void add(const Neighbours& neighbours)
    {
        for (const auto& weak : neighbours) {
            NodePtr node = weak.lock();
            if (!node) {
                continue;
            }
            if (node.get() == target) {
                found = true;

                return;
            }
            if ( inGraph(*node) && visited.insert( node.get() ).second ) {
                toVisit.push_back( std::move(node) );
            }
        }
    }

    // the next node to visit (toVisit is not empty)
    NodePtr next()
    {
        NodePtr node = std::move( toVisit.back() );

        toVisit.pop_back();
        gCycleCheckVisits.fetch_add(1, std::memory_order_relaxed);

        return node;
    }
};
} // anon namespace

// static
unsigned long long
Node::getCycleCheckVisitsCount()
{
    return gCycleCheckVisits.load(std::memory_order_relaxed);
}

bool
Node::checkIfConnectingInputIsOk(Node* input) const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    if (!input || input == this) {
        return false;
    }

    // input -> this closes a cycle if this is upstream of input
    return !isUpstreamOf(input);
}

bool
Node::isUpstreamOf(const Node* output) const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    // No lock: the inputs and outputs are only written by the main thread, which this runs on.

    // Two walks, one node each in turn: upstream of output (through the inputs), looking for this node, and downstream
    // of this node (through the outputs), looking for output. The first that ends without finding its node shows that
    // there is no path, so that the cost is that of the shorter walk: connecting a new node at the end of a chain
    // visits no node (this node has no outputs), where the walk upstream alone visited the whole chain (#2186).
    //
    // The inputs of both graphs: the GUI inputs, which a connection made during a render of their node goes to (it
    // reaches the render inputs when the render ends, #2233), and the render inputs, which may still differ from them
    // when another node connects (a connection to a node that doesn't render goes to both). A path that mixes them
    // counts as well (it may not be a path once the renders end: a cautious refusal). The outputs and GUI outputs of a
    // node list the nodes that have it in their render and GUI inputs, once per input (addToOutputsOf(),
    // removeFromOutputsOf()), so that the walk downstream sees the same paths, except
    // those through a node that deactivate() removed from the outputs of its inputs (a deleted node, kept for undo; not
    // a multi-instance node deactivated without hiding its GUI, which stays in the graph): such a path doesn't count in
    // either walk, and activate() checks the inputs it restores. If the walk downstream finds output, the walk upstream
    // decides alone (a cautious rule, should an output be listed that no longer reads the node).
    // Each node is visited once (a recursion without the set visits a node once per path to it, which is exponential
    // on chains of diamonds).
    // the nodes that deactivate() took out of the graph: see above
    const auto inGraph = [](const Node& node) {
        return !node._imp->removedFromInputsOutputs;
    };
    CycleCheckWalk<decltype(inGraph)> upstream(inGraph, this);
    CycleCheckWalk<decltype(inGraph)> downstream(inGraph, output);
    upstream.add(output->_imp->guiInputs);
    upstream.add(output->_imp->inputs);
    downstream.add(_imp->guiOutputs);
    downstream.add(_imp->outputs);
    for (;;) {
        if (upstream.found) {
            return true;
        }
        if ( upstream.done() || ( downstream.toVisit.empty() && !downstream.found ) ) {
            return false;
        }
        {
            const NodePtr node = upstream.next();
            upstream.add(node->_imp->guiInputs);
            upstream.add(node->_imp->inputs);
        }
        if ( !downstream.done() ) {
            const NodePtr node = downstream.next();
            downstream.add(node->_imp->guiOutputs);
            downstream.add(node->_imp->outputs);
        }
    }
}

NodesList
Node::getNodesOnPathsUpstreamTo(const Node* target) const
{
    // An iterative depth-first search, which visits the inputs in order, each node once: the pre-order of its visits
    // is the order in which the recursion first reaches the nodes. A node leads to target if one of its inputs does,
    // which is known once its inputs are visited (in a graph without cycles, an input that was already visited has
    // been visited completely).
    NodesList visitOrder; // every node visited, in pre-order
    std::unordered_set<const Node*> visited;
    std::unordered_set<const Node*> leading; // the visited nodes that lead to target
    struct Visit
    {
        NodePtr node;
        int nInputs;
        int nextInput;
        bool leads;
    };
    std::vector<Visit> toVisit; // the nodes being visited: the path from this node to the current one

    NodePtr thisShared = std::const_pointer_cast<Node>( shared_from_this() );
    visited.insert(this);
    visitOrder.push_back(thisShared);
    if (this == target) {
        return visitOrder;
    }
    toVisit.push_back( Visit{thisShared, getNInputs(), 0, false} );
    while ( !toVisit.empty() ) {
        Visit& current = toVisit.back();
        if (current.nextInput < current.nInputs) {
            NodePtr input = current.node->getInput(current.nextInput++);
            if (!input) {
                continue;
            }
            if ( !visited.insert( input.get() ).second ) {
                if ( leading.count( input.get() ) ) {
                    current.leads = true;
                }
                continue;
            }
            visitOrder.push_back(input);
            if (input.get() == target) {
                leading.insert(target);
                current.leads = true;
                continue;
            }
            const int nInputs = input->getNInputs();
            toVisit.push_back( Visit{std::move(input), nInputs, 0, false} ); // invalidates current
        } else {
            const bool leads = current.leads;
            if (leads) {
                leading.insert( current.node.get() );
            }
            toVisit.pop_back(); // invalidates current
            if ( leads && !toVisit.empty() ) {
                toVisit.back().leads = true;
            }
        }
    }

    NodesList nodes;
    for (NodesList::iterator it = visitOrder.begin(); it != visitOrder.end(); ++it) {
        if ( leading.count( it->get() ) ) {
            nodes.push_back( std::move(*it) );
        }
    }

    return nodes;
} // Node::getNodesOnPathsUpstreamTo



// Whether input can be connected to the input inputNumber of output, which doesn't support multi-resolution. The node
// that input replaces there, if any, is left out of the comparison.
static Node::CanConnectInputReturnValue
checkCanConnectNoMultiRes(const Node* output,
                          const NodePtr& input,
                          int inputNumber)
{
    //http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxImageEffectPropSupportsMultiResolution
    //Check that the input has the same RoD that another input and that its rod is set to 0,0
    RectD rod;
    bool isProjectFormat;
    StatusEnum stat = input->getEffectInstance()->getRegionOfDefinition_public(input->getHashValue(),
                                                                               output->getApp()->getTimeLine()->currentFrame(),
                                                                               RenderScale::identity,
                                                                               ViewIdx(0),
                                                                               &rod, &isProjectFormat);

    if ( (stat == eStatusFailed) && !rod.isNull() ) {
        return Node::eCanConnectInput_givenNodeNotConnectable;
    }
    if ( (rod.x1 != 0) || (rod.y1 != 0) ) {
        return Node::eCanConnectInput_multiResNotSupported;
    }

    // Commented-out: Some Furnace plug-ins from The Foundry (e.g F_Steadiness) are not supporting multi-resolution but actually produce an output
    // with a RoD different from the input

    /*RectD outputRod;
       stat = output->getEffectInstance()->getRegionOfDefinition_public(output->getHashValue(), output->getApp()->getTimeLine()->currentFrame(), scale, ViewIdx(0), &outputRod, &isProjectFormat);
       Q_UNUSED(stat);

       if ( !outputRod.isNull() && (rod != outputRod) ) {
        return Node::eCanConnectInput_multiResNotSupported;
       }*/

    for (int i = 0; i < output->getNInputs(); ++i) {
        const NodePtr inputNode = (i == inputNumber) ? NodePtr() : output->getGuiInput(i);
        if (inputNode) {
            RectD inputRod;
            stat = inputNode->getEffectInstance()->getRegionOfDefinition_public(inputNode->getHashValue(),
                                                                                output->getApp()->getTimeLine()->currentFrame(),
                                                                                RenderScale::identity,
                                                                                ViewIdx(0),
                                                                                &inputRod, &isProjectFormat);
            if ( (stat == eStatusFailed) && !inputRod.isNull() ) {
                return Node::eCanConnectInput_givenNodeNotConnectable;
            }
            if (inputRod != rod) {
                return Node::eCanConnectInput_multiResNotSupported;
            }
        }
    }

    return Node::eCanConnectInput_ok;
}

Node::CanConnectInputReturnValue
Node::canConnectInput(const NodePtr& input,
                      int inputNumber) const
{
    ///No-one is allowed to connect to the other node
    if ( !input || !input->canOthersConnectToThisNode() ) {
        return eCanConnectInput_givenNodeNotConnectable;
    }

    ///Check for invalid index
    bool alreadyConnected;
    {
        QMutexLocker l(&_imp->inputsMutex);
        if ( (inputNumber < 0) || ( inputNumber >= (int)_imp->guiInputs.size() ) ) {
            return eCanConnectInput_indexOutOfRange;
        }
        alreadyConnected = (bool)_imp->guiInputs[inputNumber].lock();
    }
    if (alreadyConnected) {
        // a reconnection (the Node Graph replaces the input) must not close a cycle either: replaceInput() would
        // refuse it without saying why
        if ( !checkIfConnectingInputIsOk( input.get() ) ) {
            return eCanConnectInput_graphCycles;
        }

        return eCanConnectInput_inputAlreadyConnected;
    }

    NodeGroup* isGrp = input->isEffectGroup();
    if ( isGrp && !isGrp->getOutputNode(true) ) {
        return eCanConnectInput_groupHasNoOutput;
    }

    if ( getParentMultiInstance() || input->getParentMultiInstance() ) {
        return eCanConnectInput_inputAlreadyConnected;
    }

    ///Applying this connection would create cycles in the graph
    if ( !checkIfConnectingInputIsOk( input.get() ) ) {
        return eCanConnectInput_graphCycles;
    }

    if ( _imp->effect->isInputRotoBrush(inputNumber) ) {
        qDebug() << "Debug: Attempt to connect " << input->getScriptName_mt_safe().c_str() << " to Roto brush";

        return eCanConnectInput_indexOutOfRange;
    }

    if ( !_imp->effect->supportsMultiResolution() ) {
        CanConnectInputReturnValue ret = checkCanConnectNoMultiRes(this, input, inputNumber);
        if (ret != eCanConnectInput_ok) {
            return ret;
        }
    }

    // An input with another pixel aspect ratio than the others, if the node doesn't support multiple clip PARs
    // (the Node Graph then proposes a Reformat, see PixelAspectReformat)
    if ( PixelAspectReformat::getMismatch(*this, input, inputNumber, NULL, NULL) ) {
        return eCanConnectInput_differentPars;
    }

    {
        double inputFPS = input->getEffectInstance()->getFrameRate();
        QMutexLocker l(&_imp->inputsMutex);

        for (InputsV::const_iterator it = _imp->guiInputs.begin(); it != _imp->guiInputs.end(); ++it) {
            NodePtr node = it->lock();
            if (node) {
                if (std::abs(node->getEffectInstance()->getFrameRate() - inputFPS) > 0.01) {
                    return eCanConnectInput_differentFPS;
                }
            }
        }
    }

    return eCanConnectInput_ok;
} // Node::canConnectInput

bool
Node::connectInput(const NodePtr & input,
                   int inputNumber)
{
    assert(_imp->inputsInitialized);
    assert(input);

    if ( refuseChangeIfDeleted( input.get() ) ) {
        return false;
    }
    ///Check for cycles: they are forbidden in the graph
    if ( !checkIfConnectingInputIsOk( input.get() ) ) {
        return false;
    }
    if ( _imp->effect->isInputRotoBrush(inputNumber) ) {
        qDebug() << "Debug: Attempt to connect " << input->getScriptName_mt_safe().c_str() << " to Roto brush";

        return false;
    }

    ///For effects that do not support multi-resolution, make sure the input effect is correct
    ///otherwise the rendering might crash
    if ( !_imp->effect->supportsMultiResolution() && !getApp()->getProject()->isLoadingProject() ) {
        CanConnectInputReturnValue ret = checkCanConnectNoMultiRes(this, input, inputNumber);
        if (ret != eCanConnectInput_ok) {
            return false;
        }
    }

    bool useGuiInputs = isNodeRendering();
    _imp->effect->abortAnyEvaluation();

    {
        ///Check for invalid index
        QMutexLocker l(&_imp->inputsMutex);
        if ( (inputNumber < 0) ||
             ( inputNumber >= (int)_imp->inputs.size() ) ||
             ( !useGuiInputs && _imp->inputs[inputNumber].lock() ) ||
             ( useGuiInputs && _imp->guiInputs[inputNumber].lock() ) ) {
            return false;
        }
    }

    _imp->recordInputChange(inputNumber, useGuiInputs);

    {
        QMutexLocker l(&_imp->inputsMutex);
        ///Set the input
        NodePtr oldGuiInput;
        if (!useGuiInputs) {
            // the GUI input that a connection made during a render that ended set, not yet dequeued, is replaced too
            oldGuiInput = _imp->guiInputs[inputNumber].lock();
            _imp->inputs[inputNumber] = input;
            _imp->guiInputs[inputNumber] = input;
        } else {
            _imp->guiInputs[inputNumber] = input;
        }
        removeFromOutputsOf(NodePtr(), oldGuiInput);
        // a node that deactivate() took out of the graph is not in the outputs of its inputs: activate() adds it
        if (!_imp->removedFromInputsOutputs) {
            addToOutputsOf(useGuiInputs ? NodePtr() : input, input);
        }
    }

    getApp()->recheckInvalidExpressions();

    ///Get notified when the input name has changed
    followInputLabel(input);

    ///Notify the GUI
    Q_EMIT inputChanged(inputNumber);
    bool mustCallEnd = false;

    if (!useGuiInputs) {
        ///Call the instance changed action with a reason clip changed
        beginInputEdition();
        mustCallEnd = true;
        onInputChanged(inputNumber);
    }

    computeHashAfterInputChange();

    std::string inputChangedCB = getInputChangedCallback();
    if ( !inputChangedCB.empty() ) {
        _imp->runInputChangedCallback(inputNumber, inputChangedCB);
    }

    if (mustCallEnd) {
        endInputEdition(true);
    }

    return true;
} // Node::connectInput



void
Node::Implementation::ifGroupForceHashChangeOfInputs()
{
    ///If the node is a group, force a change of the outputs of the GroupInput nodes so the hash of the tree changes downstream
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( effect.get() );

    if ( isGrp && !isGrp->getApp()->isCreatingNodeTree() ) {
        NodesList inputsOutputs;
        isGrp->getInputsOutputs(&inputsOutputs, false);
        for (NodesList::iterator it = inputsOutputs.begin(); it != inputsOutputs.end(); ++it) {
            (*it)->incrementKnobsAge_internal();
            (*it)->computeHash();
        }
    }
}

void
Node::Implementation::recordInputChange(int inputNumber,
                                        bool queued)
{
    const AppInstancePtr app = _publicInterface->getApp();
    if ( !queued || !app || !app->isCreatingNodeTree() ) {
        inputsQueuedInNodeTree.erase(inputNumber);

        return;
    }
    QMutexLocker l(&inputsMutex);
    // (not a change of the user that waits already: the effect is told of the input as of the user's)
    if ( inputs[inputNumber].lock() == guiInputs[inputNumber].lock() ) {
        inputsQueuedInNodeTree.insert(inputNumber);
    }
}

bool
Node::replaceInputInternal(const NodePtr& input, int inputNumber, bool useGuiInputs, bool checkSize)
{
    assert(_imp->inputsInitialized);
    assert(input);
    ///Check for cycles: they are forbidden in the graph
    if ( !checkIfConnectingInputIsOk( input.get() ) ) {
        return false;
    }
    if ( _imp->effect->isInputRotoBrush(inputNumber) ) {
        qDebug() << "Debug: Attempt to connect " << input->getScriptName_mt_safe().c_str() << " to Roto brush";

        return false;
    }

    ///For effects that do not support multi-resolution, make sure the input effect is correct
    ///otherwise the rendering might crash
    if ( checkSize && !_imp->effect->supportsMultiResolution() ) {
        CanConnectInputReturnValue ret = checkCanConnectNoMultiRes(this, input, inputNumber);
        if (ret != eCanConnectInput_ok) {
            return false;
        }
    }

    {
        ///Check for invalid index
        QMutexLocker l(&_imp->inputsMutex);
        if ( (inputNumber < 0) || ( inputNumber >= (int)_imp->inputs.size() ) ) {
            return false;
        }
    }

    _imp->recordInputChange(inputNumber, useGuiInputs);

    NodePtr replacedInput, replacedGuiInput;
    {
        QMutexLocker l(&_imp->inputsMutex);
        ///Set the input

        if (!useGuiInputs) {
            replacedInput = _imp->inputs[inputNumber].lock();
            replacedGuiInput = _imp->guiInputs[inputNumber].lock();
            // (and the GUI input, which may differ from it: see connectInput())
            removeFromOutputsOf(replacedInput, replacedGuiInput);
            _imp->inputs[inputNumber] = input;
            _imp->guiInputs[inputNumber] = input;
        } else {
            replacedGuiInput = _imp->guiInputs[inputNumber].lock();
            removeFromOutputsOf(NodePtr(), replacedGuiInput);
            _imp->guiInputs[inputNumber] = input;
        }
        // as in connectInput()
        if (!_imp->removedFromInputsOutputs) {
            addToOutputsOf(useGuiInputs ? NodePtr() : input, input);
        }
    }

    ///Get notified when the input name has changed
    stopFollowingInputLabelUnlessInput(replacedInput);
    stopFollowingInputLabelUnlessInput(replacedGuiInput);
    followInputLabel(input);

    ///Notify the GUI
    Q_EMIT inputChanged(inputNumber);
    bool mustCallEnd = false;
    if (!useGuiInputs) {
        beginInputEdition();
        mustCallEnd = true;
        ///Call the instance changed action with a reason clip changed
        onInputChanged(inputNumber);
    }

    computeHashAfterInputChange();

    std::string inputChangedCB = getInputChangedCallback();
    if ( !inputChangedCB.empty() ) {
        _imp->runInputChangedCallback(inputNumber, inputChangedCB);
    }

    if (mustCallEnd) {
        endInputEdition(true);
    }

    return true;
}

bool
Node::replaceInput(const NodePtr& input,
                   int inputNumber)
{
    if ( refuseChangeIfDeleted( input.get() ) ) {
        return false;
    }


    bool useGuiInputs = isNodeRendering();
    _imp->effect->abortAnyEvaluation();
    return replaceInputInternal(input, inputNumber, useGuiInputs);
} // Node::replaceInput

bool
Node::restoreInput(const NodePtr& input,
                   int inputNumber)
{
    if ( refuseChangeIfDeleted( input.get() ) ) {
        return false;
    }
    _imp->effect->abortAnyEvaluation();

    return replaceInputInternal(input, inputNumber, isNodeRendering(), false);
}

void
Node::switchInput0And1()
{
    assert(_imp->inputsInitialized);
    int maxInputs = getNInputs();
    if (maxInputs < 2) {
        return;
    }
    ///get the first input number to switch
    int inputAIndex = -1;
    for (int i = 0; i < maxInputs; ++i) {
        if ( !_imp->effect->isInputMask(i) ) {
            inputAIndex = i;
            break;
        }
    }

    ///There's only a mask ??
    if (inputAIndex == -1) {
        return;
    }

    ///get the second input number to switch
    int inputBIndex = -1;
    int firstMaskInput = -1;
    for (int j = 0; j < maxInputs; ++j) {
        if (j == inputAIndex) {
            continue;
        }
        if ( !_imp->effect->isInputMask(j) ) {
            inputBIndex = j;
            break;
        } else {
            firstMaskInput = j;
        }
    }
    if (inputBIndex == -1) {
        ///if there's a mask use it as input B for the switch
        if (firstMaskInput != -1) {
            inputBIndex = firstMaskInput;
        }
    }

    bool useGuiInputs = isNodeRendering();
    _imp->effect->abortAnyEvaluation();
    _imp->recordInputChange(inputAIndex, useGuiInputs);
    _imp->recordInputChange(inputBIndex, useGuiInputs);

    {
        QMutexLocker l(&_imp->inputsMutex);
        assert( inputAIndex < (int)_imp->inputs.size() && inputBIndex < (int)_imp->inputs.size() );
        NodePtr input0;

        if (!useGuiInputs) {
            input0 = _imp->inputs[inputAIndex].lock();
            _imp->inputs[inputAIndex] = _imp->inputs[inputBIndex];
            _imp->inputs[inputBIndex] = input0;
            _imp->guiInputs[inputAIndex] = _imp->inputs[inputAIndex];
            _imp->guiInputs[inputBIndex] = _imp->inputs[inputBIndex];
        } else {
            input0 = _imp->guiInputs[inputAIndex].lock();
            _imp->guiInputs[inputAIndex] = _imp->guiInputs[inputBIndex];
            _imp->guiInputs[inputBIndex] = input0;
        }
    }
    Q_EMIT inputChanged(inputAIndex);
    Q_EMIT inputChanged(inputBIndex);
    bool mustCallEnd = false;
    if (!useGuiInputs) {
        beginInputEdition();
        mustCallEnd = true;
        onInputChanged(inputAIndex);
        onInputChanged(inputBIndex);
    }
    computeHashAfterInputChange();

    std::string inputChangedCB = getInputChangedCallback();
    if ( !inputChangedCB.empty() ) {
        _imp->runInputChangedCallback(inputAIndex, inputChangedCB);
        _imp->runInputChangedCallback(inputBIndex, inputChangedCB);
    }

    if (mustCallEnd) {
        endInputEdition(true);
    }
} // switchInput0And1



void
Node::followInputLabel(const NodePtr& input)
{
    if (input) {
        QObject::connect( input.get(), SIGNAL(labelChanged(QString)), this, SLOT(onInputLabelChanged(QString)),
                          Qt::UniqueConnection );
    }
}

void
Node::stopFollowingInputLabelUnlessInput(const NodePtr& input)
{
    if (!input) {
        return;
    }
    {
        QMutexLocker l(&_imp->inputsMutex);
        for (const NodeWPtr& guiInput : _imp->guiInputs) {
            if (guiInput.lock() == input) {
                return;
            }
        }
    }
    QObject::disconnect( input.get(), SIGNAL(labelChanged(QString)), this, SLOT(onInputLabelChanged(QString)) );
}

void
Node::onInputLabelChanged(const QString & name)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->inputsInitialized);
    Node* inp = dynamic_cast<Node*>( sender() );
    assert(inp);
    if (!inp) {
        // coverity[dead_error_line]
        return;
    }
    int inputNb = -1;
    ///No need to lock, inputs is only written to by the mainthread

    for (U32 i = 0; i < _imp->guiInputs.size(); ++i) {
        if (_imp->guiInputs[i].lock().get() == inp) {
            inputNb = i;
            break;
        }
    }

    if (inputNb != -1) {
        Q_EMIT inputLabelChanged(inputNb, name);
    }
}

void
Node::addToOutputsOf(const NodePtr& renderInput,
                     const NodePtr& guiInput)
{
    const NodePtr thisShared = shared_from_this();

    if (renderInput) {
        QMutexLocker l(&renderInput->_imp->outputsMutex);
        renderInput->_imp->outputs.push_back(thisShared);
    }
    if (guiInput) {
        {
            QMutexLocker l(&guiInput->_imp->outputsMutex);
            guiInput->_imp->guiOutputs.push_back(thisShared);
        }
        // (the GUI draws the GUI outputs)
        Q_EMIT guiInput->outputsChanged();
    }
}

void
Node::removeFromOutputsOf(const NodePtr& renderInput,
                          const NodePtr& guiInput)
{
    if (renderInput) {
        QMutexLocker l(&renderInput->_imp->outputsMutex);
        removeOneOutput(&renderInput->_imp->outputs, this);
    }
    if (guiInput) {
        {
            QMutexLocker l(&guiInput->_imp->outputsMutex);
            removeOneOutput(&guiInput->_imp->guiOutputs, this);
        }
        Q_EMIT guiInput->outputsChanged();
    }
}

int
Node::disconnectInput(int inputNumber)
{
    assert(_imp->inputsInitialized);
    if ( refuseChangeIfDeleted() ) {
        return -1;
    }

    NodePtr inputShared;
    NodePtr guiInputShared;
    bool useGuiValues = isNodeRendering();
    bool destroyed;
    {
        QMutexLocker k(&_imp->isBeingDestroyedMutex);
        destroyed = _imp->isBeingDestroyed;
    }
    if (!destroyed) {
        _imp->effect->abortAnyEvaluation();
    }

    {
        QMutexLocker l(&_imp->inputsMutex);
        if ( (inputNumber < 0) ||
             ( inputNumber >= (int)_imp->inputs.size() ) ||
             ( !useGuiValues && !_imp->inputs[inputNumber].lock() ) ||
             ( useGuiValues && !_imp->guiInputs[inputNumber].lock() ) ) {
            return -1;
        }
        inputShared = useGuiValues ? _imp->guiInputs[inputNumber].lock() : _imp->inputs[inputNumber].lock();
        // both inputs are reset below: the GUI input may still differ from the render input (a connection made during
        // a render that ended, not yet dequeued)
        guiInputShared = _imp->guiInputs[inputNumber].lock();
    }

    _imp->recordInputChange(inputNumber, useGuiValues);
    removeFromOutputsOf(useGuiValues ? NodePtr() : inputShared, guiInputShared);

    {
        QMutexLocker l(&_imp->inputsMutex);
        if (!useGuiValues) {
            _imp->inputs[inputNumber].reset();
            _imp->guiInputs[inputNumber].reset();
        } else {
            _imp->guiInputs[inputNumber].reset();
        }
    }
    stopFollowingInputLabelUnlessInput(inputShared);
    stopFollowingInputLabelUnlessInput(guiInputShared);

    {
        QMutexLocker k(&_imp->isBeingDestroyedMutex);
        if (_imp->isBeingDestroyed) {
            return -1;
        }
    }

    Q_EMIT inputChanged(inputNumber);
    bool mustCallEnd = false;
    if (!useGuiValues) {
        beginInputEdition();
        mustCallEnd = true;
        onInputChanged(inputNumber);
    }
    computeHashAfterInputChange();

    std::string inputChangedCB = getInputChangedCallback();
    if ( !inputChangedCB.empty() ) {
        _imp->runInputChangedCallback(inputNumber, inputChangedCB);
    }
    if (mustCallEnd) {
        endInputEdition(true);
    }

    return inputNumber;
} // Node::disconnectInput

int
Node::disconnectInputInternal(Node* input, bool useGuiValues)
{
    assert(_imp->inputsInitialized);
    assert(input);
    if (!input) {
        throw std::logic_error(__func__);
    }
    int found = -1;
    {
        QMutexLocker l(&_imp->inputsMutex);
        if (!useGuiValues) {
            for (std::size_t i = 0; i < _imp->inputs.size(); ++i) {
                NodePtr curInput = _imp->inputs[i].lock();
                if (curInput.get() == input) {
                    found = (int)i;
                    break;
                }
            }
        } else {
            for (std::size_t i = 0; i < _imp->guiInputs.size(); ++i) {
                NodePtr curInput = _imp->guiInputs[i].lock();
                if (curInput.get() == input) {
                    found = (int)i;
                    break;
                }
            }
        }
    }
    if (found != -1) {
        disconnectInputInternal(found, useGuiValues);
    }

    return found;
}

void
Node::disconnectInputInternal(int inputNumber,
                              bool useGuiValues)
{
    _imp->recordInputChange(inputNumber, useGuiValues);
    NodePtr inputShared, guiInputShared;
    {
        QMutexLocker l(&_imp->inputsMutex);
        inputShared = useGuiValues ? _imp->guiInputs[inputNumber].lock() : _imp->inputs[inputNumber].lock();
        // (the GUI input of a render input may differ from it, see disconnectInput())
        guiInputShared = _imp->guiInputs[inputNumber].lock();
        if (!useGuiValues) {
            _imp->inputs[inputNumber].reset();
            _imp->guiInputs[inputNumber].reset();
        } else {
            _imp->guiInputs[inputNumber].reset();
        }
    }
    removeFromOutputsOf(useGuiValues ? NodePtr() : inputShared, guiInputShared);
    stopFollowingInputLabelUnlessInput(inputShared);
    stopFollowingInputLabelUnlessInput(guiInputShared);
    Q_EMIT inputChanged(inputNumber);
    bool mustCallEnd = false;
    if (!useGuiValues) {
        beginInputEdition();
        mustCallEnd = true;
        onInputChanged(inputNumber);
    }
    AppInstancePtr app = getApp();
    if ( app && !app->getProject()->isProjectClosing() ) {
        computeHashAfterInputChange();
    }

    std::string inputChangedCB = getInputChangedCallback();
    if ( !inputChangedCB.empty() ) {
        _imp->runInputChangedCallback(inputNumber, inputChangedCB);
    }

    if (mustCallEnd) {
        endInputEdition(true);
    }
}

int
Node::disconnectInput(Node* input)
{
    if ( refuseChangeIfDeleted() ) {
        return -1;
    }

    bool useGuiValues = isNodeRendering();
    _imp->effect->abortAnyEvaluation();
    return disconnectInputInternal(input, useGuiValues);
} // Node::disconnectInput

int
Node::inputIndex(const NodePtr& n) const
{
    if (!n) {
        return -1;
    }

    ///Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->inputsInitialized);

    NodePtr parent = _imp->multiInstanceParent.lock();
    if (parent) {
        return parent->inputIndex(n);
    }

    ///No need to lock this is only called by the main-thread
    for (std::size_t i = 0; i < _imp->guiInputs.size(); ++i) {
        if (_imp->guiInputs[i].lock() == n) {
            return i;
        }
    }


    return -1;
}

const std::vector<std::string> &
Node::getInputLabels() const
{
    assert(_imp->inputsInitialized);
    ///MT-safe as it never changes.
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->inputLabels;
}


void
Node::getOutputsConnectedToThisNode(std::list<std::pair<NodePtr, int> >* outputs)
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    NodePtr thisShared = shared_from_this();
    // An output node appears once per link in _imp->outputs: visit each one once,
    // and list every input through which it is connected to this node.
    std::set<NodePtr> visited;
    for (NodesWList::iterator it = _imp->outputs.begin(); it != _imp->outputs.end(); ++it) {
        NodePtr output = it->lock();
        if ( !output || !visited.insert(output).second ) {
            continue;
        }

        const int nInputs = output->getNInputs();
        for (int i = 0; i < nInputs; ++i) {
            if (output->getRealInput(i) == thisShared) {
                outputs->push_back( std::make_pair(output, i) );
            }
        }
    }
}


std::vector<std::pair<NodePtr, int> >
Node::getGuiOutputLinks() const
{
    std::vector<std::pair<NodePtr, int> > links;
    std::set<NodePtr> visited; // as in getOutputsConnectedToThisNode()
    for ( const NodeWPtr& weakOutput : getGuiOutputs() ) {
        const NodePtr output = weakOutput.lock();
        if ( !output || !visited.insert(output).second ) {
            continue;
        }
        const int nInputs = output->getNInputs();
        for (int i = 0; i < nInputs; ++i) {
            if (output->getRealGuiInput(i).get() == this) {
                links.push_back( std::make_pair(output, i) );
            }
        }
    }

    return links;
}

const NodesWList &
Node::getOutputs() const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->outputs;
}

const NodesWList &
Node::getGuiOutputs() const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->guiOutputs;
}

void
Node::getOutputs_mt_safe(NodesWList& outputs) const
{
    QMutexLocker l(&_imp->outputsMutex);

    outputs =  _imp->outputs;
}

void
Node::getInputNames(std::map<std::string, std::string> & inputNames) const
{
    ///This is called by the serialization thread.
    ///We use the guiInputs because we want to serialize exactly how the tree was to the user

    NodePtr parent = _imp->multiInstanceParent.lock();

    if (parent) {
        parent->getInputNames(inputNames);

        return;
    }

    // one lock after the other: the main thread may change the inputs meanwhile
    InputsV inputs;
    {
        QMutexLocker l(&_imp->inputsMutex);
        inputs = _imp->guiInputs;
    }
    QMutexLocker l(&_imp->inputsLabelsMutex);
    for (std::size_t i = 0; i < std::min( inputs.size(), _imp->inputLabels.size() ); ++i) {
        const NodePtr input = inputs[i].lock();
        if (input) {
            inputNames.insert( std::make_pair( _imp->inputLabels[i], input->getScriptName_mt_safe() ) );
        }
    }
}

int
Node::getPreferredInputInternal(bool connected) const
{
    // a render thread may ask while the main thread destroys the node (Node::destroyNode())
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return -1;
    }
    int nInputs = effect->getNInputs();

    if (nInputs == 0) {
        return -1;
    }
    std::vector<NodePtr> inputs(nInputs);
    std::vector<std::string> inputLabels(nInputs);
    int inputA = -1;
    int inputB = -1;
    {
        // fill input labels, and if one is called "Source", return it
        // if it's "A" or "B", keep the index.
        for (int i = 0; i < nInputs; ++i) {
            std::string inputLabel = getInputLabel(i);
            //printf("%d->%s\n", i, inputLabel.c_str());
            if (inputLabel == kOfxImageEffectSimpleSourceClipName) {
                inputs[i] = (connected ? getInput(i) : getGuiInput(i));
                if ( (connected && inputs[i]) || (!connected && !inputs[i]) ) {
                    return i;
                }
            } else if (inputLabel == "A") {
                inputA = i;
            } else if (inputLabel == "B") {
                inputB = i;
            }
        }
    }
    bool useInputA = false;
    if (getPluginID() == PLUGINID_OFX_SHUFFLE) {
        // Shuffle outputs B by default since version 3, A before: connect that input, whatever the
        // preference, which is meant for merging (#818)
        useInputA = getMajorVersion() < 3;
    } else if (!connected) {
        // For the merge node, use the preference (only when not connected)
        useInputA = appPTR->getCurrentSettings()->useInputAForMergeAutoConnect();
    }

    ///Find an input named A
    int inputToFind = -1, foundOther = -1;
    if (useInputA) {
        inputToFind = inputA;
        foundOther = inputB;
    } else {
        inputToFind = inputB;
        foundOther = inputA;
    }
    if (inputToFind != -1) {
        inputs[inputToFind] = (connected ? getInput(inputToFind) : getGuiInput(inputToFind));
        if ( (connected && inputs[inputToFind]) || (!connected && !inputs[inputToFind]) ) {
            return inputToFind;
        }
    }
    if (foundOther != -1) {
        inputs[foundOther] = (connected ? getInput(foundOther) : getGuiInput(foundOther));
        if ( (connected && inputs[foundOther]) || (!connected && !inputs[foundOther]) ) {
            return foundOther;
        }
    }


    for (int i = 0; i < nInputs; ++i) {
        if (!inputs[i]) {
            inputs[i] = (connected ? getInput(i) : getGuiInput(i));
        }
    }


    ///we return the first non-optional empty input
    int firstNonOptionalEmptyInput = -1;
    std::list<int> optionalEmptyInputs;
    std::list<int> optionalEmptyMasks;

    for (int i = 0; i < nInputs; ++i) {
        if ( effect->isInputRotoBrush(i) ) {
            continue;
        }
        if ( (connected && inputs[i]) || (!connected && !inputs[i]) ) {
            if ( !effect->isInputOptional(i) ) {
                if (firstNonOptionalEmptyInput == -1) {
                    firstNonOptionalEmptyInput = i;
                    break;
                }
            } else {
                if ( effect->isInputMask(i) ) {
                    optionalEmptyMasks.push_back(i);
                } else {
                    optionalEmptyInputs.push_back(i);
                }
            }
        }
    }


    ///Default to the first non optional empty input
    if (firstNonOptionalEmptyInput != -1) {
        return firstNonOptionalEmptyInput;
    }  else {
        if ( !optionalEmptyInputs.empty() ) {
            //We return the first optional empty input
            std::list<int>::iterator first = optionalEmptyInputs.begin();
            while ( first != optionalEmptyInputs.end() && effect->isInputRotoBrush(*first) ) {
                ++first;
            }
            if ( first == optionalEmptyInputs.end() ) {
                return -1;
            } else {
                return *first;
            }
        } else if ( !optionalEmptyMasks.empty() && !(connected && _imp->pluginUnavailable) ) {
            // (a node whose plug-in is unavailable, which passes its preferred input through, never passes a mask)
            return optionalEmptyMasks.front();
        } else {
            return -1;
        }
    }
} // Node::getPreferredInputInternal

int
Node::getPreferredInput() const
{
    return getPreferredInputInternal(true);
}

int
Node::getPreferredInputForConnection() const
{
    return getPreferredInputInternal(false);
}

NodePtr
Node::getPreferredInputNode() const
{
    EffectInstancePtr effect = getEffectInstance();
    GroupInput* isInput = dynamic_cast<GroupInput*>( effect.get() );
    PrecompNode* isPrecomp = dynamic_cast<PrecompNode*>( effect.get() );

    if (isInput) {
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( getGroup().get() );
        assert(isGroup);
        if (!isGroup) {
            return NodePtr();
        }
        int inputNb = -1;
        std::vector<NodePtr> groupInputs;
        isGroup->getInputs(&groupInputs, false);
        for (std::size_t i = 0; i < groupInputs.size(); ++i) {
            if (groupInputs[i].get() == this) {
                inputNb = i;
                break;
            }
        }
        if (inputNb != -1) {
            NodePtr input = isGroup->getNode()->getInput(inputNb);

            return input;
        }
    } else if (isPrecomp) {
        return isPrecomp->getOutputNode();
    } else {
        int idx = getPreferredInput();
        if (idx != -1) {
            return getInput(idx);
        }
    }

    return NodePtr();
}


void
Node::beginInputEdition()
{
    assert( QThread::currentThread() == qApp->thread() );
    ++_imp->inputModifiedRecursion;
}

void
Node::endInputEdition(bool triggerRender)
{
    assert( QThread::currentThread() == qApp->thread() );
    if (_imp->inputModifiedRecursion > 0) {
        --_imp->inputModifiedRecursion;
    }

    if (!_imp->inputModifiedRecursion) {
        bool hasChanged = !_imp->inputsModified.empty();
        _imp->inputsModified.clear();

        if (hasChanged) {
            if ( !getApp()->isCreatingNodeTree() ) {
                forceRefreshAllInputRelatedData();
            }
            refreshDynamicProperties();
        }

        triggerRender = triggerRender && hasChanged;

        if (triggerRender) {
            std::list<ViewerInstance* > viewers = getConnectedViewers();
            for (std::list<ViewerInstance* >::iterator it2 = viewers.begin(); it2 != viewers.end(); ++it2) {
                (*it2)->renderCurrentFrame(true);
            }
        }
    }
}

void
Node::onInputChanged(int inputNb,
                     bool isInputA,
                     bool byUser)
{
    // The app is gone if the node outlived it (see doDestroyNodeInternalEnd()): nothing to refresh.
    AppInstancePtr app = getApp();
    if ( !app || app->getProject()->isProjectClosing() ) {
        return;
    }
    assert( QThread::currentThread() == qApp->thread() );

    bool mustCallEndInputEdition = _imp->inputModifiedRecursion == 0;
    if (mustCallEndInputEdition) {
        beginInputEdition();
    }

    refreshMaskEnabledNess(inputNb);
    refreshLayersChoiceSecretness(inputNb);

    InspectorNode* isInspector = dynamic_cast<InspectorNode*>(this);
    if (isInspector) {
        int a, b;
        isInspector->getActiveInputs(a, b);
        // (a Viewer that shows no input shows this one)
        if ( byUser || (a == -1) || !getRealInput(inputNb) ) {
            isInspector->refreshActiveInputs(inputNb, isInputA);
        }
    }

    bool shouldDoInputChanged = ( !getApp()->getProject()->isProjectClosing() && !getApp()->isCreatingNodeTree() ) ||
                                _imp->effect->isRotoPaintNode();

    if (shouldDoInputChanged) {
        // While a node tree is created (project load, paste, PyPlug instance), the action waits: the input-related
        // data, such as the clip preferences, are refreshed once the tree is complete. Exception: the RotoPaint node,
        // which runs it to set up its internal graph.

        /*
         * The action may fetch an image of the input: "Images may be fetched from an attached clip in the following
         * situations... in the kOfxActionInstanceChanged and kOfxActionEndInstanceChanged actions with a
         * kOfxPropChangeReason of kOfxChangeUserEdited" (ofxImageClip.rst, OFX 1.5.1 and openfx main), which is the
         * reason OfxEffectInstance::onInputChanged() gives. The clip preferences give the components of the image, so
         * they are those of the new input first: "This should be called once after creation of an instance, each time
         * an input clip is changed" (kOfxImageEffectActionGetClipPreferences, ofxImageEffect.h) (#2286). This node and
         * its dirty inputs only: endInputEdition() refreshes this node and the nodes downstream after the action, which
         * may change the parameters they depend on. Not for the RotoPaint node while a node tree is created (see
         * above): the tree is refreshed once complete, as in endInputEdition().
         */
        if ( !getApp()->isCreatingNodeTree() ) {
            clearErrorOfRenderToDisk(false);
            markAllInputRelatedDataDirty();
            InputRelatedDataRefresh refresh;
            refreshInputRelatedDataInternal(refresh);
        }

        /**
         * The plug-in might call getImage, set a valid thread storage on the tree. On the tree upstream of this node
         * only if the action looks upstream: connecting the nodes of a chain one at a time would be quadratic (#1845).
         **/
        double time = getApp()->getTimeLine()->currentFrame();
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
        const bool isRenderUserInteraction = true;
        const bool isSequentialRender = false;
        AbortableThread* isAbortable = dynamic_cast<AbortableThread*>( QThread::currentThread() );
        if (isAbortable) {
            isAbortable->setAbortInfo( isRenderUserInteraction, abortInfo, getEffectInstance() );
        }
        ParallelRenderArgsSetter frameRenderArgs( time,
                                                  ViewIdx(0),
                                                  isRenderUserInteraction,
                                                  isSequentialRender,
                                                  abortInfo,
                                                  shared_from_this(),
                                                  0, //texture index
                                                  getApp()->getTimeLine().get(),
                                                  NodePtr(),
                                                  false,
                                                  false,
                                                  RenderStatsPtr(),
                                                  FrameOrderRenderPtr(),
                                                  false, // isFrameRender
                                                  ParallelRenderArgsSetter::TreeSetupEnum::eTreeSetupWhenUsed );

        // KnobHolder::endChanges() gives no new age for the knobs that the action changes, since this node is changing
        // its input, and its hash changes with the input: the hash of the old input would come back with the new values
        // (#2705). Recorded, a change that affects the render gives the node a new age; the nodes that follow the knob
        // get theirs from their own changes.
        KnobHolder::ValueChanges changesInAction;
        {
            KnobHolder::ValueChangesRecorder recorder(&changesInAction);
            if ( byUser || _imp->effect->isRotoPaintNode() ) {
                _imp->effect->onInputChanged(inputNb);
            } else if ( _imp->effect->wantsInputsRestoredAfterProjectLoad() ) {
                _imp->effect->onInputsRestoredAfterProjectLoad();
            }
        }
        // and for the recording around this call, if any (the recorders nest without forwarding)
        KnobHolder::ValueChanges* const outer = KnobHolder::ValueChangesRecorder::current();
        if (outer) {
            outer->merge(changesInAction);
        }
        if ( changesInAction.significant.count( _imp->effect.get() ) ) {
            incrementKnobsAge();
        }
        _imp->inputsModified.insert(inputNb);

        // If the effect has render clones, kill them as the plug-in might have changed its internal state
        _imp->effect->clearRenderInstances();

        //A knob value might have changed recursively, redraw  any overlay
        if ( !_imp->effect->isDequeueingValuesSet() &&
             ( _imp->effect->getRecursionLevel() == 0) && _imp->effect->checkIfOverlayRedrawNeeded() ) {
            _imp->effect->redrawOverlayInteract();
        }
    }

    /*
       If this is a group, also notify the output nodes of the GroupInput node inside the Group corresponding to
       the this inputNb
     */
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    if (isGroup) {
        std::vector<NodePtr> groupInputs;
        isGroup->getInputs(&groupInputs, false);
        if ( (inputNb >= 0) && ( inputNb < (int)groupInputs.size() ) && groupInputs[inputNb] ) {
            std::list<std::pair<NodePtr, int> > inputOutputs;
            groupInputs[inputNb]->getOutputsConnectedToThisNode(&inputOutputs);
            for (std::list<std::pair<NodePtr, int> >::iterator it = inputOutputs.begin(); it != inputOutputs.end(); ++it) {
                it->first->onInputChanged(it->second, true, byUser);
            }
        }
    }

    /*
       If this is an output node, notify the Group output nodes that their input have changed.
     */
    GroupOutput* isOutput = dynamic_cast<GroupOutput*>( _imp->effect.get() );
    if (isOutput) {
        NodeGroup* containerGroup = dynamic_cast<NodeGroup*>( isOutput->getNode()->getGroup().get() );
        if (containerGroup) {
            std::list<std::pair<NodePtr, int> > groupOutputs;
            containerGroup->getNode()->getOutputsConnectedToThisNode(&groupOutputs);
            for (std::list<std::pair<NodePtr, int> >::iterator it = groupOutputs.begin(); it != groupOutputs.end(); ++it) {
                it->first->onInputChanged(it->second, true, byUser);
            }
        }
    }

    /*
     * If this node is the output of a pre-comp, notify the precomp output nodes that their input have changed
     */
    PrecompNodePtr isInPrecomp = isPartOfPrecomp();
    if ( isInPrecomp && (isInPrecomp->getOutputNode().get() == this) ) {
        std::list<std::pair<NodePtr, int> > inputOutputs;
        isInPrecomp->getNode()->getOutputsConnectedToThisNode(&inputOutputs);
        for (std::list<std::pair<NodePtr, int> >::iterator it = inputOutputs.begin(); it != inputOutputs.end(); ++it) {
            it->first->onInputChanged(it->second, true, byUser);
        }
    }

    if (mustCallEndInputEdition) {
        endInputEdition(true);
    }
} // Node::onInputChanged

ParallelRenderArgsSetterPtr
Node::createRenderArgsForInstanceChanged()
{
    // As in onInputChanged(): the plug-in may call clipGetRegionOfDefinition, set a valid thread storage on the tree.
    double time = getApp()->getTimeLine()->currentFrame();
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    const bool isRenderUserInteraction = true;
    const bool isSequentialRender = false;
    AbortableThread* isAbortable = dynamic_cast<AbortableThread*>( QThread::currentThread() );
    if (isAbortable) {
        isAbortable->setAbortInfo( isRenderUserInteraction, abortInfo, getEffectInstance() );
    }

    return std::make_shared<ParallelRenderArgsSetter>( time,
                                                       ViewIdx(0),
                                                       isRenderUserInteraction,
                                                       isSequentialRender,
                                                       abortInfo,
                                                       shared_from_this(),
                                                       0, //texture index
                                                       getApp()->getTimeLine().get(),
                                                       NodePtr(),
                                                       false,
                                                       false,
                                                       RenderStatsPtr() );
}

void
Node::forgetSavedChoiceOptions()
{
    std::vector<KnobIPtr> changed;
    const KnobsVec& knobs = getKnobs();
    // An instance that isn't rendered because the user disabled it (its Disable parameter, a disabled Group or Read
    // or Write node that contains it) gets no getClipPreferences action
    // (EffectInstance::getPreferredMetadata_public()), where a layer menu sets its options: its menus keep the missing
    // option that the load appended, which the plug-in reads and keeps once it renders it again, as when the input
    // loses the layer
    const bool removeAppendedOptions = !isNodeDisabledIgnoringLifetime();
    {
        // what the load restores (the loaded values, the defaults of missing options) is not reported to the caller's
        // KnobHolder::ValueChangesRecorder, if any (ProjectPrivate::restoreFromSerialization()); what the plug-in then
        // changes is
        KnobHolder::ValueChangesRecorder notRecorded(NULL);
        for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
            KnobChoice* isChoice = dynamic_cast<KnobChoice*>( it->get() );
            if ( isChoice && isChoice->forgetSavedOption(removeAppendedOptions) ) {
                changed.push_back(*it);
            }
        }
    }
    // the menus of a project of Natron 2.5 or older (Node::loadKnob()): the plug-in has
    // set its options from the connected inputs, and a menu whose option is still missing selects the option at its
    // value, as Natron 2.5 rendered it, which a save keeps. A node whose input is not connected keeps the missing
    // option, which an input may bring, and its value until the plug-in has set the options of its connected inputs
    // (OfxEffectInstance::getPreferredMetadata()), as in Natron 2.5.
    for (const KnobChoiceWPtr& weak : _imp->olderProjectChoices) {
        if ( const KnobChoicePtr choice = weak.lock() ) {
            choice->selectOptionAtKeptValue();
        }
    }
    _imp->olderProjectChoices.clear();
    for (std::map<int, MaskSelector>::iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
        it->second.keepRestoredEnabled = false;
    }
    notifyMenusChangedAtLoadEnd(changed);
}

void
Node::notifyMenusChangedAtLoadEnd(const std::vector<KnobIPtr>& knobs)
{
    assert( QThread::currentThread() == qApp->thread() );
    const EffectInstancePtr effect = _imp->effect;
    if ( knobs.empty() || !effect ) {
        return;
    }
    const double time = getApp()->getTimeLine()->currentFrame();
    try {
        {
            // as onInputsRestoredAfterProjectLoad()
            ParallelRenderArgsSetterPtr frameRenderArgs;
            if ( !effect->getParallelRenderArgsTLS() ) {
                frameRenderArgs = createRenderArgsForInstanceChanged();
            }
            notifyKnobsChangedByLoad(knobs, time);
        }
        effect->clearRenderInstances();
        incrementKnobsAge();
        forceRefreshAllInputRelatedData();
    } catch (const std::exception& e) {
        std::cerr << getFullyQualifiedName() << ": instanceChanged at the end of the load failed: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << getFullyQualifiedName() << ": instanceChanged at the end of the load failed" << std::endl;
    }
}

bool
Node::wantsInputsRestoredAfterProjectLoad() const
{
    return !_imp->knobsSeenByCreateInstance.empty() || _imp->effect->wantsInputsRestoredAfterProjectLoad();
}

void
Node::onInputsRestoredAfterProjectLoad()
{
    assert( QThread::currentThread() == qApp->thread() );
    // most effects (Dot, Viewer, Group, GroupInput/Output, effects without an input node) have nothing to do
    const bool effectWants = _imp->effect->wantsInputsRestoredAfterProjectLoad();
    if ( !effectWants && _imp->knobsSeenByCreateInstance.empty() ) {
        return;
    }

    {
        // The caller usually set the render thread storage on a tree that contains this node (see
        // ProjectPrivate::restoreFromSerialization()): setting it up for each node would cost O(n^2) on a chain.
        ParallelRenderArgsSetterPtr frameRenderArgs;
        if ( !_imp->effect->getParallelRenderArgsTLS() ) {
            frameRenderArgs = createRenderArgsForInstanceChanged();
        }
        // the parameters first: the clips' actions then see the plug-in in the state of the loaded values
        notifyKnobsChangedSinceCreateInstance();
        if (effectWants) {
            _imp->effect->onInputsRestoredAfterProjectLoad();
        }
    }

    // As in onInputChanged(): the plug-in might have changed its internal state, kill the render clones, and redraw
    // the overlay if a knob changed
    _imp->effect->clearRenderInstances();
    if ( !_imp->effect->isDequeueingValuesSet() &&
         ( _imp->effect->getRecursionLevel() == 0) && _imp->effect->checkIfOverlayRedrawNeeded() ) {
        _imp->effect->redrawOverlayInteract();
    }
}


bool
Node::duringInputChangedAction() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->inputModifiedRecursion > 0;
}


//////////////////////////////////

InspectorNode::InspectorNode(const AppInstancePtr& app,
                             const NodeCollectionPtr& group,
                             Plugin* plugin)
    : Node(app, group, plugin)
{
    for (int i = 0; i < 2; ++i) {
        _activeInputs[i] = -1;
    }
}

InspectorNode::~InspectorNode()
{
}

bool
InspectorNode::connectInput(const NodePtr& input,
                            int inputNumber)
{
    ///Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    if ( !isEffectViewer() ) {
        return connectInputBase(input, inputNumber);
    }

    ///cannot connect more than _maxInputs inputs.
    assert( inputNumber <= getNInputs() );

    assert(input);

    if ( !checkIfConnectingInputIsOk( input.get() ) ) {
        return false;
    }

    ///For effects that do not support multi-resolution, make sure the input effect is correct
    ///otherwise the rendering might crash
    if ( !getEffectInstance()->supportsMultiResolution() ) {
        CanConnectInputReturnValue ret = checkCanConnectNoMultiRes(this, input, inputNumber);
        if (ret != eCanConnectInput_ok) {
            return false;
        }
    }

    ///If the node 'input' is already to an input of the inspector, find it.
    ///If it has the same input number as what we want just return, otherwise
    ///disconnect it and continue as usual.
    int inputAlreadyConnected = inputIndex(input);
    if (inputAlreadyConnected != -1) {
        if (inputAlreadyConnected == inputNumber) {
            return false;
        } else {
            disconnectInput(inputAlreadyConnected);
        }
    }

    if ( !Node::connectInput(input, inputNumber) ) {
        computeHashAfterInputChange();
    }

    return true;
}

void
InspectorNode::setActiveInputAndRefresh(int inputNb,
                                        bool isASide)
{
    assert( QThread::currentThread() == qApp->thread() );

    int maxInputs = getNInputs();
    if ( ( inputNb > (maxInputs - 1) ) || (inputNb < 0) || ( !getInput(inputNb) ) ) {
        return;
    }

    computeHashAfterInputChange();

    Q_EMIT inputChanged(inputNb);
    onInputChanged(inputNb, isASide);

    runInputChangedCallback(inputNb);


    if ( isOutputNode() ) {
        OutputEffectInstance* oei = dynamic_cast<OutputEffectInstance*>( getEffectInstance().get() );
        assert(oei);
        if (oei) {
            oei->renderCurrentFrame(true);
        }
    }
}

void
InspectorNode::refreshActiveInputs(int inputNbChanged,
                                   bool isASide)
{
    assert( QThread::currentThread() == qApp->thread() );
    NodePtr inputNode = getRealInput(inputNbChanged);
    bool showsInputAsB = false;
    {
        QMutexLocker l(&_activeInputsMutex);
        if (!inputNode) {
            ///check if the input was one of the active ones if so set to -1
            if (_activeInputs[0] == inputNbChanged) {
                _activeInputs[0] = -1;
            } else if (_activeInputs[1] == inputNbChanged) {
                _activeInputs[1] = -1;
            }
        } else {
            if ( !isASide && (_activeInputs[0] != -1) ) {
                _activeInputs[1] = inputNbChanged;
                showsInputAsB = true;
            } else {
                _activeInputs[0] = inputNbChanged;
                if (_activeInputs[1] == -1) {
                    _activeInputs[1] = inputNbChanged;
                }
            }
        }
    }
    if (showsInputAsB) {
        // a B input is shown with a wipe. Not under _activeInputsMutex: setting the operator shows the B info bar,
        // which can resize and repaint the viewer at once, and the repaint reads the active inputs.
        ViewerInstance* isViewer = isEffectViewer();
        OpenGLViewerI* viewerUI = isViewer ? isViewer->getUiContext() : 0;
        if ( viewerUI && (viewerUI->getCompositingOperator() == eViewerCompositingOperatorNone) ) {
            viewerUI->setCompositingOperator(eViewerCompositingOperatorWipeUnder);
        }
    }
    Q_EMIT activeInputsChanged();
    Q_EMIT refreshOptionalState();
}

int
InspectorNode::getPreferredInputInternal(bool connected) const
{
    bool useInputA = false;
    if (getPluginID() == PLUGINID_OFX_SHUFFLE) {
        // as in Node::getPreferredInputInternal()
        useInputA = getMajorVersion() < 3;
    } else if (!connected) {
        // For the merge node, use the preference (only when not connected)
        useInputA = appPTR->getCurrentSettings()->useInputAForMergeAutoConnect();
    }

    ///Find an input named A
    std::string inputNameToFind, otherName;

    if (useInputA) {
        inputNameToFind = "A";
        otherName = "B";
    } else {
        inputNameToFind = "B";
        otherName = "A";
    }
    int foundOther = -1;
    int maxinputs = getNInputs();
    for (int i = 0; i < maxinputs; ++i) {
        std::string inputLabel = getInputLabel(i);
        if (inputLabel == inputNameToFind) {
            NodePtr inp = (connected ? getInput(i) : getGuiInput(i));
            if ( (connected && inp) || (!connected && !inp) ) {
                return i;
            }
        } else if (inputLabel == otherName) {
            foundOther = i;
        }
    }
    if (foundOther != -1) {
        NodePtr inp = (connected ? getInput(foundOther) : getGuiInput(foundOther));
        if ( (connected && inp) || (!connected && !inp) ) {
            return foundOther;
        }
    }

    int maxInputs = getNInputs();
    for (int i = 0; i < maxInputs; ++i) {
        NodePtr inp = (connected ? getInput(i) : getGuiInput(i));
        if ( (!inp && !connected) || (inp && connected) ) {
            return i;
        }
    }

    return -1;
}

int
InspectorNode::getPreferredInput() const
{
    return getPreferredInputInternal(true);
}

int
InspectorNode::getPreferredInputForConnection() const
{
    return getPreferredInputInternal(false);
}

void
InspectorNode::getActiveInputs(int & a,
                               int &b) const
{
    QMutexLocker l(&_activeInputsMutex);

    a = _activeInputs[0];
    b = _activeInputs[1];
}

void
InspectorNode::setActiveInputs(int a,
                               int b)
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker l(&_activeInputsMutex);
        _activeInputs[0] = a;
        _activeInputs[1] = b;
    }
    Q_EMIT activeInputsChanged();
    Q_EMIT refreshOptionalState();
}

void
InspectorNode::setInputA(int inputNb)
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker l(&_activeInputsMutex);
        _activeInputs[0] = inputNb;
    }
    Q_EMIT refreshOptionalState();
}

void
InspectorNode::setInputB(int inputNb)
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker l(&_activeInputsMutex);
        _activeInputs[1] = inputNb;
    }
    Q_EMIT refreshOptionalState();
}

NATRON_NAMESPACE_EXIT
