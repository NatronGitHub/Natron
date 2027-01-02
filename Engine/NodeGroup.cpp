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

#include "NodeGroup.h"

#include <iostream>
#include <atomic>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>
#include <locale>
#include <limits>
#include <algorithm> // min, max
#include <cassert>
#include <cmath> // fabs, isinf, isnan
#include <stdexcept>
#include <sstream> // stringstream

#include <QCoreApplication>
#include <QHash>
#include <QPointF>
#include <QRegularExpression>
#include <QStringList>
#include <QTextStream>

#include <ofxImageEffect.h> // kOfxImageEffectFileParamName
#include <ofxNatron.h> // kNatronOfxParamStringSublabelName

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // pythonGetAttr
#include "Engine/Bezier.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/BezierCP.h"
#include "Engine/Curve.h"
#include "Engine/GroupInput.h"
#include "Engine/GroupOutput.h"
#include "Engine/Hash64.h"
#include "Engine/Image.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGraphI.h"
#include "Engine/NodeGuiI.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/NodeGuiSerialization.h"
#include "Engine/NodeMetadata.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/PixelAspectReformat.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/SavedPaths.h"
#include "Engine/PrecompNode.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Engine/WriteNode.h"

#define NATRON_PYPLUG_EXPORTER_VERSION 11
// The version of the Python project files written by Project::exportToPython()
#define NATRON_PROJECT_PYTHON_EXPORTER_VERSION 1

NATRON_NAMESPACE_ENTER

namespace {
// the nodes whose script-names the lookups of a name read (see NodeCollection::getNameReadsCount())
std::atomic<unsigned long long> gNameReads(0);
}

struct NodeCollectionPrivate
{
    AppInstanceWPtr app;
    NodeGraphI* graph;
    mutable QMutex nodesMutex;
    NodesList nodes;
    // see NodeCollection::addViewerWithoutGui(), protected by nodesMutex
    struct ViewerWithoutGui
    {
        NodeSerializationPtr serialization;
        // by input name: the input node, set by connectViewersWithoutGui() (an input whose node it didn't find is
        // dropped, see getViewersWithoutGui())
        std::map<std::string, NodeWPtr> inputs;
        bool connected = false;
    };
    std::list<ViewerWithoutGui> viewersWithoutGui;
    std::map<std::string, NodeGuiSerializationPtr> viewersWithoutGuiData; // by script name

    // The nodes of the collection by script-name, activated or not, to look a name up without reading the name of
    // every node: that made the creation of a node, which looks its name up several times, linear in the number of
    // nodes, so that creating n nodes was quadratic (#2215). Kept with nodes, protected by nodesMutex.
    struct IndexedNode
    {
        std::string name;
        NodesList::iterator it; // in nodes
    };
    std::map<const Node*, IndexedNode> indexed;
    std::unordered_map<std::string, std::vector<const Node*> > nodesByName;
    // For a base name, a number such that the base name followed by any smaller number from 1 is the name of an
    // activated node (initNodeName() looks for the smallest free number from there). Forgotten when a name may have
    // become free: a node renamed, removed or deactivated.
    std::map<std::string, int> firstNumberMaybeFree;

    NodeCollectionPrivate(const AppInstancePtr& app)
        : app(app)
        , graph(0)
        , nodesMutex()
        , nodes()
    {
    }

    NodePtr findNodeInternal(const std::string& name, const std::string& recurseName) const;

    // (nodesMutex locked)
    void unindex(const Node* node)
    {
        std::map<const Node*, IndexedNode>::iterator found = indexed.find(node);
        if ( found == indexed.end() ) {
            return;
        }
        std::unordered_map<std::string, std::vector<const Node*> >::iterator byName = nodesByName.find(found->second.name);
        if ( byName != nodesByName.end() ) {
            byName->second.erase( std::remove(byName->second.begin(), byName->second.end(), node), byName->second.end() );
            if ( byName->second.empty() ) {
                nodesByName.erase(byName);
            }
        }
        indexed.erase(found);
    }

    // (nodesMutex locked) node is in nodes, at it
    void index(const Node* node,
               NodesList::iterator it)
    {
        unindex(node);
        IndexedNode& n = indexed[node];
        n.name = node->getScriptName_mt_safe();
        n.it = it;
        nodesByName[n.name].push_back(node);
    }

    // (nodesMutex locked)
    bool isUsed(const std::string& name,
                const Node* except) const
    {
        std::unordered_map<std::string, std::vector<const Node*> >::const_iterator found = nodesByName.find(name);
        if ( found == nodesByName.end() ) {
            return false;
        }
        for (const Node * node : found->second) {
            gNameReads.fetch_add(1, std::memory_order_relaxed);
            if ( (node != except) && node->isActivated() ) {
                return true;
            }
        }

        return false;
    }
};

NodeCollection::NodeCollection(const AppInstancePtr& app)
    : _imp( new NodeCollectionPrivate(app) )
{
}

NodeCollection::~NodeCollection()
{
}

AppInstancePtr
NodeCollection::getApplication() const
{
    return _imp->app.lock();
}

void
NodeCollection::setNodeGraphPointer(NodeGraphI* graph)
{
    _imp->graph = graph;
}

void
NodeCollection::discardNodeGraphPointer()
{
    _imp->graph = 0;
}

NodeGraphI*
NodeCollection::getNodeGraph() const
{
    return _imp->graph;
}

NodesList
NodeCollection::getNodes() const
{
    QMutexLocker k(&_imp->nodesMutex);

    return _imp->nodes;
}

void
NodeCollection::getNodes_recursive(NodesList& nodes,
                                   bool onlyActive) const
{
    std::list<NodeGroup*> groupToRecurse;

    {
        QMutexLocker k(&_imp->nodesMutex);
        for (NodesList::const_iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
            if ( onlyActive && !(*it)->isActivated() ) {
                continue;
            }
            nodes.push_back(*it);
            NodeGroup* isGrp = (*it)->isEffectGroup();
            if (isGrp) {
                groupToRecurse.push_back(isGrp);
            }
        }
    }

    for (std::list<NodeGroup * >::const_iterator it = groupToRecurse.begin(); it != groupToRecurse.end(); ++it) {
        (*it)->getNodes_recursive(nodes, onlyActive);
    }
}

void
NodeCollection::addNode(const NodePtr& node)
{
    {
        QMutexLocker k(&_imp->nodesMutex);
        _imp->nodes.push_back(node);
        _imp->index( node.get(), std::prev( _imp->nodes.end() ) );
    }
}

void
NodeCollection::removeNode(const Node* node)
{
    QMutexLocker k(&_imp->nodesMutex);
    std::map<const Node*, NodeCollectionPrivate::IndexedNode>::iterator found = _imp->indexed.find(node);
    if ( found == _imp->indexed.end() ) {
        return;
    }
    const NodesList::iterator it = found->second.it;
    _imp->unindex(node);
    _imp->firstNumberMaybeFree.clear();
    _imp->nodes.erase(it); // last: may destroy the node
}

// static
unsigned long long
NodeCollection::getNameReadsCount()
{
    return gNameReads.load(std::memory_order_relaxed);
}

bool
NodeCollection::isScriptNameUsed(const std::string& name,
                                 const Node* except) const
{
    QMutexLocker k(&_imp->nodesMutex);

    return _imp->isUsed(name, except);
}

void
NodeCollection::onNodeScriptNameChanged(const Node* node)
{
    QMutexLocker k(&_imp->nodesMutex);
    std::map<const Node*, NodeCollectionPrivate::IndexedNode>::iterator found = _imp->indexed.find(node);

    if ( found != _imp->indexed.end() ) {
        const bool hadName = !found->second.name.empty();
        const NodesList::iterator it = found->second.it;
        _imp->index(node, it);
        if (hadName) {
            _imp->firstNumberMaybeFree.clear(); // the old name is free
        }
    }
}

void
NodeCollection::onNodeNameFreed()
{
    QMutexLocker k(&_imp->nodesMutex);

    _imp->firstNumberMaybeFree.clear();
}

NodePtr
NodeCollection::getLastNode(const std::string& pluginID) const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::reverse_iterator it = _imp->nodes.rbegin(); it != _imp->nodes.rend(); ++it) {
        if ( (*it)->getPluginID() == pluginID ) {
            return *it;
        }
    }

    return NodePtr();
}

bool
NodeCollection::hasNodes() const
{
    QMutexLocker k(&_imp->nodesMutex);

    return _imp->nodes.size() > 0;
}

void
NodeCollection::getActiveNodes(NodesList* nodes) const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
        if ( (*it)->isActivated() ) {
            nodes->push_back(*it);
        }
    }
}

void
NodeCollection::getActiveNodesExpandGroups(NodesList* nodes) const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
        if ( (*it)->isActivated() ) {
            nodes->push_back(*it);
            NodeGroup* isGrp = (*it)->isEffectGroup();
            if (isGrp) {
                isGrp->getActiveNodesExpandGroups(nodes);
            }
        }
    }
}

void
NodeCollection::getViewers(std::list<ViewerInstance*>* viewers) const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
        ViewerInstance* isViewer = (*it)->isEffectViewer();
        if (isViewer) {
            viewers->push_back(isViewer);
        }
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->getViewers(viewers);
        }
    }
}

void
NodeCollection::getWriters(std::list<OutputEffectInstance*>* writers) const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
        if ( (*it)->getGroup() && (*it)->isActivated() && (*it)->getEffectInstance()->isWriter() && (*it)->isPartOfProject() ) {
            OutputEffectInstance* out = dynamic_cast<OutputEffectInstance*>( (*it)->getEffectInstance().get() );
            assert(out);
            writers->push_back(out);
        }
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->getWriters(writers);
        }
    }
}

void
NodeCollection::quitAnyProcessingInternal(bool blocking)
{
    NodesList nodes = getNodes();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if (blocking) {
            // The only blocking caller is clearNodesBlocking(): the nodes are deleted next, so no task may start their
            // threads again. A quit that allowed restarts let a render that a task started while a Write's thread stopped
            // (the next queued render, launched as the previous one ends) run on, and the wait returned while it ran.
            (*it)->quitAnyProcessing_blocking(false);
        } else {
            (*it)->quitAnyProcessing_non_blocking();
        }
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->quitAnyProcessingInternal(blocking);
        }
        PrecompNode* isPrecomp = dynamic_cast<PrecompNode*>( (*it)->getEffectInstance().get() );
        if (isPrecomp) {
            isPrecomp->getPrecompApp()->getProject()->quitAnyProcessingInternal(blocking);
        }
    }
}

void
NodeCollection::quitAnyProcessingForAllNodes_non_blocking()
{
    quitAnyProcessingInternal(false);
}

bool
NodeCollection::hasNodeRendering() const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
        if ( (*it)->isOutputNode() ) {
            NodeGroup* isGrp = (*it)->isEffectGroup();
            PrecompNode* isPrecomp = dynamic_cast<PrecompNode*>( (*it)->getEffectInstance().get() );
            if (isGrp) {
                if ( isGrp->hasNodeRendering() ) {
                    return true;
                }
            } else if (isPrecomp) {
                if ( isPrecomp->getPrecompApp()->getProject()->hasNodeRendering() ) {
                    return true;
                }
            } else {
                OutputEffectInstance* effect = dynamic_cast<OutputEffectInstance*>( (*it)->getEffectInstance().get() );
                if ( effect && effect->getRenderEngine()->hasThreadsWorking() ) {
                    return true;
                }
            }
        }
    }

    return false;
}

void
NodeCollection::refreshViewersAndPreviews()
{
    assert( QThread::currentThread() == qApp->thread() );

    AppInstancePtr appInst = getApplication();
    if (!appInst) {
        return;
    }
    if ( !appInst->isBackground() ) {
        NodesList nodes = getNodes();
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            assert(*it);
            (*it)->refreshPreviewsAfterProjectLoad();
            NodeGroup* isGrp = (*it)->isEffectGroup();
            if (isGrp) {
                isGrp->refreshViewersAndPreviews();
            } else {
                ViewerInstance* n = (*it)->isEffectViewer();
                if (n) {
                    n->renderCurrentFrame(true);
                }
            }
        }
    }
}

void
NodeCollection::refreshPreviews()
{
    AppInstancePtr appInst = getApplication();
    if (!appInst) {
        return;
    }
    if ( appInst->isBackground() ) {
        return;
    }
    double time = appInst->getTimeLine()->currentFrame();
    NodesList nodes;
    getActiveNodes(&nodes);
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isPreviewEnabled() ) {
            (*it)->refreshPreviewImage(time);
        }
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->refreshPreviews();
        }
    }
}

void
NodeCollection::forceRefreshPreviews()
{
    AppInstancePtr appInst = getApplication();
    if (!appInst) {
        return;
    }
    if ( appInst->isBackground() ) {
        return;
    }
    double time = appInst->getTimeLine()->currentFrame();
    NodesList nodes;
    getActiveNodes(&nodes);
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isPreviewEnabled() ) {
            (*it)->computePreviewImage(time);
        }
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->forceRefreshPreviews();
        }
    }
}

void
NodeCollection::clearNodesInternal(bool blocking)
{
    NodesList nodesToDelete;
    {
        QMutexLocker l(&_imp->nodesMutex);
        nodesToDelete = _imp->nodes;
    }

    ///Clear recursively containers inside this group
    for (NodesList::iterator it = nodesToDelete.begin(); it != nodesToDelete.end(); ++it) {
        // You should have called quitAnyProcessing before!
        assert( !(*it)->isNodeRendering() );

        if (blocking) {
            // the watcher of a deferred destruction of a group quits the nodes in it: stop it before they go
            (*it)->stopDeferredDestruction_blocking();
        }
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->clearNodesInternal(blocking);
        }
        PrecompNode* isPrecomp = dynamic_cast<PrecompNode*>( (*it)->getEffectInstance().get() );
        if (isPrecomp) {
            isPrecomp->getPrecompApp()->getProject()->clearNodesInternal(blocking);
        }
    }

    ///Kill effects

    for (NodesList::iterator it = nodesToDelete.begin(); it != nodesToDelete.end(); ++it) {
        (*it)->destroyNode(blocking, false);
    }


    if (_imp->graph) {
        _imp->graph->onNodesCleared();
    }


    {
        QMutexLocker l(&_imp->nodesMutex);
        _imp->indexed.clear();
        _imp->nodesByName.clear();
        _imp->firstNumberMaybeFree.clear();
        _imp->nodes.clear();
        _imp->viewersWithoutGui.clear();
        _imp->viewersWithoutGuiData.clear();
    }

    nodesToDelete.clear();
}

void
NodeCollection::addViewerWithoutGui(const NodeSerializationPtr& viewer)
{
    // Its connected inputs, by label, as a Viewer node saves them (Node::getInputNames()), so that the project and
    // its Python script save the same inputs: the files of Natron 1 have them by index (getOldInputs(), lost when
    // the project is saved again, #2560), and those of older 2.x versions have the unconnected ones too, without a
    // node.
    std::map<std::string, std::string> inputs;
    const std::vector<std::string>& oldInputs = viewer->getOldInputs();
    for (std::size_t i = 0; i < oldInputs.size(); ++i) {
        if ( !oldInputs[i].empty() ) {
            // the number of the input from 1 (ViewerInstance::getInputLabel(), see setViewerWithoutGui())
            inputs[std::to_string(i + 1)] = oldInputs[i];
        }
    }
    const std::map<std::string, std::string>& savedInputs = viewer->getInputs();
    for (std::map<std::string, std::string>::const_iterator it = savedInputs.begin(); it != savedInputs.end(); ++it) {
        if ( !it->second.empty() ) {
            inputs.insert(*it);
        }
    }
    // a copy: the serialization of a project file may be shared
    NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(*viewer);
    serialization->setInputs(inputs);
    serialization->clearOldInputs();
    // A Viewer node has no parameters (ViewerInstance::getMakeSettingsPanel()): those of a file of Natron 1, which
    // saved its node parameters, are dropped when the GUI loads it (Node::loadKnobs() loads the knobs that the node
    // has), and the GUI saves none. Without them, the project saves the Viewer as the GUI does, and as its Python
    // script writes it (#2730).
    serialization->clearKnobsValues();

    NodeCollectionPrivate::ViewerWithoutGui v;
    v.serialization = serialization;
    QMutexLocker l(&_imp->nodesMutex);
    _imp->viewersWithoutGui.push_back(v);
}

void
NodeCollection::connectViewersWithoutGui()
{
    {
        // with a GUI, there are none
        QMutexLocker l(&_imp->nodesMutex);
        if ( _imp->viewersWithoutGui.empty() ) {
            return;
        }
    }
    // the names of the nodes are read without the nodesMutex (Node::setScriptName() reads the nodes of the group)
    const NodesList nodes = getNodes();
    std::map<std::string, NodePtr> nodesByName;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        nodesByName[(*it)->getScriptName_mt_safe()] = *it;
    }
    QMutexLocker l(&_imp->nodesMutex);
    for (std::list<NodeCollectionPrivate::ViewerWithoutGui>::iterator it = _imp->viewersWithoutGui.begin(); it != _imp->viewersWithoutGui.end(); ++it) {
        if (it->connected) {
            continue;
        }
        const std::map<std::string, std::string>& inputs = it->serialization->getInputs();
        for (std::map<std::string, std::string>::const_iterator input = inputs.begin(); input != inputs.end(); ++input) {
            std::map<std::string, NodePtr>::const_iterator found = nodesByName.find(input->second);
            if ( found != nodesByName.end() ) {
                it->inputs[input->first] = found->second;
            }
        }
        it->connected = true;
    }
}

std::list<NodeSerializationPtr>
NodeCollection::getViewersWithoutGui() const
{
    std::list<NodeCollectionPrivate::ViewerWithoutGui> viewers;
    {
        QMutexLocker l(&_imp->nodesMutex);
        viewers = _imp->viewersWithoutGui;
    }
    std::list<NodeSerializationPtr> ret;
    for (std::list<NodeCollectionPrivate::ViewerWithoutGui>::const_iterator it = viewers.begin(); it != viewers.end(); ++it) {
        std::map<std::string, std::string> inputs;
        const std::map<std::string, std::string>& savedInputs = it->serialization->getInputs();
        for (std::map<std::string, std::string>::const_iterator input = savedInputs.begin(); input != savedInputs.end(); ++input) {
            std::map<std::string, NodeWPtr>::const_iterator found = it->inputs.find(input->first);
            if ( found == it->inputs.end() ) {
                // no such node when the nodes of the collection were created: lost, as when a Viewer node is
                // connected to it (NodeCollectionSerialization::restoreFromSerialization()), so that the project
                // and its Python script save the same inputs; before, as in the file (e.g. a save during the load)
                if (!it->connected) {
                    inputs.insert(*input);
                }
            } else if ( NodePtr node = found->second.lock() ) {
                // renamed, or deleted
                if ( node->isActivated() ) {
                    inputs[input->first] = node->getScriptName_mt_safe();
                }
            }
        }
        NodeSerializationPtr copy = std::make_shared<NodeSerialization>(*it->serialization);
        copy->setInputs(inputs);
        ret.push_back(copy);
    }

    return ret;
}

bool
NodeCollection::setViewerWithoutGuiData(const std::string& scriptName,
                                        const NodeGuiSerialization& data)
{
    QMutexLocker l(&_imp->nodesMutex);

    for (std::list<NodeCollectionPrivate::ViewerWithoutGui>::const_iterator it = _imp->viewersWithoutGui.begin(); it != _imp->viewersWithoutGui.end(); ++it) {
        if ( it->serialization->getNodeScriptName() == scriptName ) {
            _imp->viewersWithoutGuiData[scriptName] = std::make_shared<NodeGuiSerialization>(data);

            return true;
        }
    }

    return false;
}

std::list<NodeGuiSerializationPtr>
NodeCollection::getViewersWithoutGuiData() const
{
    // the prefix of the fully qualified names of the nodes of this collection
    std::string prefix;
    if ( const NodeGroup * isGroup = dynamic_cast<const NodeGroup * >(this) ) {
        prefix = isGroup->getNode()->getFullyQualifiedName() + '.';
    }
    std::list<NodeGuiSerializationPtr> ret;
    QMutexLocker l(&_imp->nodesMutex);
    for (std::list<NodeCollectionPrivate::ViewerWithoutGui>::const_iterator it = _imp->viewersWithoutGui.begin(); it != _imp->viewersWithoutGui.end(); ++it) {
        const std::string& scriptName = it->serialization->getNodeScriptName();
        std::map<std::string, NodeGuiSerializationPtr>::const_iterator found = _imp->viewersWithoutGuiData.find(scriptName);
        if ( found != _imp->viewersWithoutGuiData.end() ) {
            NodeGuiSerializationPtr data = std::make_shared<NodeGuiSerialization>(*found->second);
            data->setFullySpecifiedName(prefix + scriptName);
            ret.push_back(data);
        }
    }

    return ret;
}

std::string
NodeCollection::createViewerWithoutGui(const std::string& name)
{
    const std::string friendlyName = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(name);
    QMutexLocker l(&_imp->nodesMutex);
    const auto isUsed = [this](const std::string & candidate) {
        if ( _imp->isUsed(candidate, nullptr) ) {
            return true;
        }
        for (const NodeCollectionPrivate::ViewerWithoutGui& viewer : _imp->viewersWithoutGui) {
            if (viewer.serialization->getNodeScriptName() == candidate) {
                return true;
            }
        }

        return false;
    };
    std::string scriptName;
    if ( !friendlyName.empty() ) {
        // as Node::initNodeScriptName() names a node created with a name
        scriptName = availableScriptName(friendlyName, isUsed);
    } else {
        // as NodeCollection::initNodeName() names a Viewer created without a name
        for (int no = 1;; ++no) {
            scriptName = "Viewer" + std::to_string(no);
            if ( !isUsed(scriptName) ) {
                break;
            }
        }
    }
    NodeCollectionPrivate::ViewerWithoutGui v;
    v.serialization = std::make_shared<NodeSerialization>(PLUGINID_NATRON_VIEWER, ViewerInstance::kMajorVersion, ViewerInstance::kMinorVersion,
                                                          scriptName);
    // no inputs to look for (see setViewerWithoutGui())
    v.connected = true;
    _imp->viewersWithoutGui.push_back(v);

    return scriptName;
}

bool
NodeCollection::setViewerWithoutGui(const std::string& scriptName,
                                    const std::map<int, std::string>& inputs,
                                    bool hasPosition,
                                    double x,
                                    double y)
{
    {
        QMutexLocker l(&_imp->nodesMutex);
        std::list<NodeCollectionPrivate::ViewerWithoutGui>::iterator found = _imp->viewersWithoutGui.begin();
        while ( ( found != _imp->viewersWithoutGui.end() ) && (found->serialization->getNodeScriptName() != scriptName) ) {
            ++found;
        }
        if ( found == _imp->viewersWithoutGui.end() ) {
            return false;
        }
        // by input label: the number of the input from 1 (ViewerInstance::getInputLabel())
        std::map<std::string, std::string> inputsByLabel;
        for (std::map<int, std::string>::const_iterator it = inputs.begin(); it != inputs.end(); ++it) {
            // the connected inputs only, as addViewerWithoutGui() keeps them
            if ( !it->second.empty() ) {
                inputsByLabel[std::to_string(it->first + 1)] = it->second;
            }
        }
        // a copy: the serialization of a project file may be shared
        NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(*found->serialization);
        serialization->setInputs(inputsByLabel);
        serialization->clearOldInputs();
        found->serialization = serialization;
        found->inputs.clear();
        found->connected = false;
        if (hasPosition) {
            std::map<std::string, NodeGuiSerializationPtr>::const_iterator data = _imp->viewersWithoutGuiData.find(scriptName);
            NodeGuiSerializationPtr newData;
            if ( data != _imp->viewersWithoutGuiData.end() ) {
                newData = std::make_shared<NodeGuiSerialization>(*data->second);
            } else {
                newData = std::make_shared<NodeGuiSerialization>();
                // the GUI sets the colour of the file (see getNodesGuiDataWithoutGui() in Project.cpp): the default
                // one of a Viewer (Node::getDefaultColor())
                float r, g, b;
                appPTR->getCurrentSettings()->getDefaultNodeColor(&r, &g, &b);
                newData->setColor(r, g, b);
            }
            newData->setPosition(x, y);
            _imp->viewersWithoutGuiData[scriptName] = newData;
        }
    }
    // the Viewer follows its input nodes, renamed or deleted later
    connectViewersWithoutGui();

    return true;
}

void
NodeCollection::clearNodesBlocking()
{
    {
        // The renders run Python on their threads (render callbacks, expressions): release the Python GIL while waiting
        // for them if this thread holds it, e.g. Effect.destroy() of a group called from a script, as in
        // Project::quitAnyProcessingForAllNodes_blocking(). Nothing in the quit touches Python state.
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
        quitAnyProcessingInternal(true);
    }
    clearNodesInternal(true);
}

void
NodeCollection::clearNodesNonBlocking()
{
    clearNodesInternal(false);
}

void
NodeCollection::checkNodeName(const Node* node,
                              const std::string& baseName,
                              bool appendDigit,
                              bool errorIfExists,
                              std::string* nodeName)
{
    if ( baseName.empty() ) {
        throw std::runtime_error( tr("Invalid script-name.").toStdString() );

        return;
    }
    ///Remove any non alpha-numeric characters from the baseName
    std::string cpy = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(baseName);
    if ( cpy.empty() ) {
        throw std::runtime_error( tr("Invalid script-name.").toStdString() );

        return;
    }

    ///If this is a group and one of its parameter has the same script-name as the script-name of one of the node inside
    ///the python attribute will be overwritten. Try to prevent this situation.
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>(this);
    if (isGroup) {
        const KnobsVec&  knobs = isGroup->getKnobs();
        for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
            if ( (*it)->getName() == cpy ) {
                throw std::runtime_error( tr("A node within a group cannot have the same script-name (%1) as a parameter on the group for scripting purposes.").arg( QString::fromUtf8( cpy.c_str() ) ).toStdString() );

                return;
            }
        }
    }
    int no = 1;
    {
        std::stringstream ss;
        ss << cpy;
        if (appendDigit) {
            ss << no;
        }
        *nodeName = ss.str();
    }
    if (errorIfExists || !appendDigit) {
        // only this name is checked
        if ( isScriptNameUsed(*nodeName, node) ) {
            throw std::runtime_error( tr("A node with the script-name %1 already exists.").arg( QString::fromUtf8( nodeName->c_str() ) ).toStdString() );
        }

        return;
    }

    // The smallest free number, from the one after the numbers known to be used: trying every number from 1 made the
    // default naming quadratic per node, cubic for a script creating thousands of nodes (#1565), then quadratic (#2215)
    QMutexLocker l(&_imp->nodesMutex);
    std::map<std::string, int>::iterator hint = _imp->firstNumberMaybeFree.find(cpy);
    if ( hint != _imp->firstNumberMaybeFree.end() ) {
        no = hint->second;
        *nodeName = cpy + std::to_string(no);
    }
    while ( _imp->isUsed(*nodeName, node) ) {
        ++no;
        *nodeName = cpy + std::to_string(no);
    }
    // the numbers below no are used; no itself is not yet (the caller may not give that name)
    _imp->firstNumberMaybeFree[cpy] = no;
} // NodeCollection::checkNodeName

void
NodeCollection::initNodeName(const std::string& pluginLabel,
                             std::string* nodeName)
{
    std::string baseName(pluginLabel);

    if ( (baseName.size() > 3) &&
         ( baseName[baseName.size() - 1] == 'X') &&
         ( baseName[baseName.size() - 2] == 'F') &&
         ( baseName[baseName.size() - 3] == 'O') ) {
        baseName = baseName.substr(0, baseName.size() - 3);
    }

    checkNodeName(0, baseName, true, false, nodeName);
}

bool
NodeCollection::connectNodes(int inputNumber,
                             const NodePtr& input,
                             const NodePtr& output,
                             bool force)
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    NodePtr existingInput = output->getRealGuiInput(inputNumber);
    if (force && existingInput) {
        bool ok = disconnectNodes(existingInput, output);
        if (!ok) {
            return false;
        }
        if ( input && (input->getNInputs() > 0) ) {
            ok = connectNodes(input->getPreferredInputForConnection(), existingInput, input);
            if (!ok) {
                return false;
            }
        }
    }

    if (!input) {
        return true;
    }

    Node::CanConnectInputReturnValue ret = output->canConnectInput(input, inputNumber);
    bool connectionOk = ret == Node::eCanConnectInput_ok ||
                        ret == Node::eCanConnectInput_differentFPS ||
                        ret == Node::eCanConnectInput_differentPars ||
                        ret == Node::eCanConnectInput_multiResNotSupported;

    if (ret == Node::eCanConnectInput_multiResNotSupported) {
        LogEntry::LogEntryColor c;
        if (output->getColor(&c.r, &c.g, &c.b)) {
            c.colorSet = true;
        }

        QString err = tr("Warning: %1 does not support inputs of different sizes but its inputs produce different output size. Please check this.").arg( QString::fromUtf8( output->getScriptName().c_str() ) );
        appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( output->getScriptName().c_str() ), QDateTime::currentDateTime(), err, false, c);

    }
    // the connections made by code connect inputs with different pixel aspect ratios anyway, with a warning (the Node
    // Graph proposes a Reformat, also for its automatic connections, and Python raises). Not while a node tree is created (a project load, a paste):
    // the PARs are those of the nodes' creation until the tree is refreshed, and the node's own PAR warning
    // (Node::eStreamWarningPixelAspectRatio) is set then.
    const AppInstancePtr app = output->getApp();
    double inputPAR, targetPAR;
    const bool parMismatch = connectionOk && !( app && app->isCreatingNodeTree() ) &&
                             PixelAspectReformat::getMismatch(*output, input, inputNumber, &inputPAR, &targetPAR);

    if ( !connectionOk || !output->connectInput(input, inputNumber) ) {
        return false;
    }
    if (parMismatch) {
        PixelAspectReformat::logMismatch(*output, *input, inputPAR, targetPAR);
    }

    return true;
}

bool
NodeCollection::connectNodes(int inputNumber,
                             const std::string & inputName,
                             const NodePtr& output)
{
    NodesList nodes = getNodes();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        assert(*it);
        if ( (*it)->getScriptName() == inputName ) {
            return connectNodes(inputNumber, *it, output);
        }
    }

    return false;
}

bool
NodeCollection::disconnectNodes(const NodePtr& input,
                                const NodePtr& output,
                                bool autoReconnect)
{
    NodePtr inputToReconnectTo;
    int indexOfInput = output->inputIndex( input );

    if (indexOfInput == -1) {
        return false;
    }

    int inputsCount = input->getNInputs();
    if (inputsCount == 1) {
        inputToReconnectTo = input->getGuiInput(0);
    }


    if (output->disconnectInput( input.get() ) < 0) {
        return false;
    }

    if (autoReconnect && inputToReconnectTo) {
        connectNodes(indexOfInput, inputToReconnectTo, output);
    }

    return true;
}

bool
NodeCollection::autoConnectNodes(const NodePtr& selected,
                                 const NodePtr& created)
{
    ///We follow this rule:
    //        1) selected is output
    //          a) created is output --> fail
    //          b) created is input --> connect input
    //          c) created is regular --> connect input
    //        2) selected is input
    //          a) created is output --> connect output
    //          b) created is input --> fail
    //          c) created is regular --> connect output
    //        3) selected is regular
    //          a) created is output--> connect output
    //          b) created is input --> connect input
    //          c) created is regular --> connect output

    ///if true if will connect 'created' as input of 'selected',
    ///otherwise as output.
    bool connectAsInput = false;

    ///cannot connect 2 input nodes together: case 2-b)
    if ( (selected->getNInputs() == 0) && (created->getNInputs() == 0) ) {
        return false;
    }
    ///cannot connect 2 output nodes together: case 1-a)
    if ( selected->isOutputNode() && created->isOutputNode() ) {
        return false;
    }

    ///1)
    if ( selected->isOutputNode() ) {
        ///assert we're not in 1-a)
        assert( !created->isOutputNode() );

        ///for either cases 1-b) or 1-c) we just connect the created node as input of the selected node.
        connectAsInput = true;
    }
    ///2) and 3) are similar exceptfor case b)
    else {
        ///case 2 or 3- a): connect the created node as output of the selected node.
        if ( created->isOutputNode() ) {
            connectAsInput = false;
        }
        ///case b)
        else if (created->getNInputs() == 0) {
            assert(selected->getNInputs() != 0);
            ///case 3-b): connect the created node as input of the selected node
            connectAsInput = true;
        }
        ///case c) connect created as output of the selected node
        else {
            connectAsInput = false;
        }
    }

    bool ret = false;
    if (connectAsInput) {
        ///connect it to the first input
        int selectedInput = selected->getPreferredInputForConnection();
        if (selectedInput != -1) {
            bool ok = connectNodes(selectedInput, created, selected, true);
            assert(ok);
            Q_UNUSED(ok);
            ret = true;
        } else {
            ret = false;
        }
    } else {
        if ( !created->isOutputNode() ) {
            ///we find all the nodes that were previously connected to the selected node,
            ///and connect them to the created node instead.
            std::list<std::pair<NodePtr, int> > outputsConnectedToSelectedNode;
            selected->getOutputsConnectedToThisNode(&outputsConnectedToSelectedNode);
            for (std::list<std::pair<NodePtr, int> >::iterator it = outputsConnectedToSelectedNode.begin();
                 it != outputsConnectedToSelectedNode.end(); ++it) {
                if ( it->first->getParentMultiInstanceName().empty() ) {
                    bool ok = disconnectNodes(selected, it->first);
                    assert(ok);
                    ok = connectNodes(it->second, created, it->first);
                    Q_UNUSED(ok);
                    //assert(ok); Might not be ok if the disconnectNodes() action above was queued
                }
            }
        }
        ///finally we connect the created node to the selected node
        int createdInput = created->getPreferredInputForConnection();
        if (createdInput != -1) {
            bool ok = connectNodes(createdInput, selected, created);
            assert(ok);
            Q_UNUSED(ok);
            ret = true;
        } else {
            ret = false;
        }
    }

    ///update the render trees
    std::list<ViewerInstance* > viewers = created->getConnectedViewers();
    for (std::list<ViewerInstance * >::iterator it = viewers.begin(); it != viewers.end(); ++it) {
        (*it)->renderCurrentFrame(true);
    }

    return ret;
} // autoConnectNodes

NodePtr
NodeCollectionPrivate::findNodeInternal(const std::string& name,
                                        const std::string& recurseName) const
{
    QMutexLocker k(&nodesMutex);
    std::unordered_map<std::string, std::vector<const Node*> >::const_iterator byName = nodesByName.find(name);

    if ( byName == nodesByName.end() ) {
        return NodePtr();
    }
    for (const Node * node : byName->second) {
        gNameReads.fetch_add(1, std::memory_order_relaxed);
        const NodesList::const_iterator it = indexed.at(node).it;
        if ( (*it)->isActivated() && (*it)->getScriptName_mt_safe() == name ) {
            if ( !recurseName.empty() ) {
                NodeGroup* isGrp = (*it)->isEffectGroup();
                if (isGrp) {
                    return isGrp->getNodeByFullySpecifiedName(recurseName);
                } else {
                    NodesList children;
                    (*it)->getChildrenMultiInstance(&children);
                    for (NodesList::iterator it2 = children.begin(); it2 != children.end(); ++it2) {
                        if ( (*it2)->isActivated() && (*it2)->getScriptName_mt_safe() == recurseName ) {
                            return *it2;
                        }
                    }
                }
            } else {
                return *it;
            }
        }
    }

    return NodePtr();
}

NodePtr
NodeCollection::getNodeByName(const std::string & name) const
{
    return _imp->findNodeInternal( name, std::string() );
}

void
NodeCollection::getNodeNameAndRemainder_LeftToRight(const std::string& fullySpecifiedName,
                                                    std::string& name,
                                                    std::string& remainder)
{
    std::size_t foundDot = fullySpecifiedName.find_first_of('.');

    if (foundDot != std::string::npos) {
        name = fullySpecifiedName.substr(0, foundDot);
        if ( foundDot + 1 < fullySpecifiedName.size() ) {
            remainder = fullySpecifiedName.substr(foundDot + 1, std::string::npos);
        }
    } else {
        name = fullySpecifiedName;
    }
}

void
NodeCollection::getNodeNameAndRemainder_RightToLeft(const std::string& fullySpecifiedName,
                                                    std::string& name,
                                                    std::string& remainder)
{
    std::size_t foundDot = fullySpecifiedName.find_last_of('.');

    if (foundDot != std::string::npos) {
        name = fullySpecifiedName.substr(foundDot + 1, std::string::npos);
        if (foundDot > 0) {
            remainder = fullySpecifiedName.substr(0, foundDot - 1);
        }
    } else {
        name = fullySpecifiedName;
    }
}

NodePtr
NodeCollection::getNodeByFullySpecifiedName(const std::string& fullySpecifiedName) const
{
    std::string toFind;
    std::string recurseName;

    getNodeNameAndRemainder_LeftToRight(fullySpecifiedName, toFind, recurseName);

    return _imp->findNodeInternal(toFind, recurseName);
}

// The file paths of the nodes of collection, and of the Groups in it, that use projectPathName, relative to
// newProjectPath (Project::fixFilePath()), each computed from the value before any is set: a knob may be in the knobs
// of two holders (the file of a Read node is also that of its decoder), and fixing a path already fixed rebases it
// again ([Project]/../a/b/x.exr became [Project]/../a/a/b/x.exr). nodes gets the nodes visited and copies of their
// knobs, which keep the knobs alive.
static void
fixedFilePaths(const NodeCollection& collection,
               Project& project,
               const std::string& projectPathName,
               const std::string& newProjectPath,
               std::vector<std::pair<KnobStringBase*, std::string> >* fixed,
               std::vector<std::pair<EffectInstancePtr, KnobsVec> >* nodes)
{
    const NodesList children = collection.getNodes();
    for (NodesList::const_iterator it = children.begin(); it != children.end(); ++it) {
        if ( !(*it)->isActivated() ) {
            continue;
        }
        const EffectInstancePtr effect = (*it)->getEffectInstance();
        // a copy, under its lock: a save may run on another thread (Project::saveProject(), which updates the
        // project's directory; the values changed here are handled on the main thread, at endChanges()) (#3084)
        nodes->push_back( std::make_pair( effect, effect->getKnobs_mt_safe() ) );
        const KnobsVec& knobs = nodes->back().second;
        for (U32 j = 0; j < knobs.size(); ++j) {
            KnobStringBase* isString = dynamic_cast< KnobStringBase* >( knobs[j].get() );
            KnobString* isStringKnob = dynamic_cast<KnobString*>(isString);
            // (a KnobBytes holds binary data, not a file path)
            if ( !isString || isStringKnob || dynamic_cast<KnobBytes * >(isString) || ( knobs[j] == project.getEnvVarKnob() ) ) {
                continue;
            }

            // with the value queued while the node renders (a path that an earlier save fixed during the render),
            // which it gets when the render ends: the fixed value, queued too, is set after it (#3143)
            std::string filepath = isString->getValueWithQueuedSets(0);

            if ( !filepath.empty() ) {
                if ( project.fixFilePath(projectPathName, newProjectPath, filepath) ) {
                    fixed->push_back( std::make_pair(isString, filepath) );
                }
            }
        }

        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            fixedFilePaths(*isGrp, project, projectPathName, newProjectPath, fixed, nodes);
        }
    }
}

void
NodeCollection::fixRelativeFilePaths(const std::string& projectPathName,
                                     const std::string& newProjectPath,
                                     bool blockEval)
{
    AppInstancePtr appInst = getApplication();
    if (!appInst) {
        return;
    }
    ProjectPtr project = appInst->getProject();

    std::vector<std::pair<KnobStringBase*, std::string> > fixed;
    std::vector<std::pair<EffectInstancePtr, KnobsVec> > nodes;
    fixedFilePaths(*this, *project, projectPathName, newProjectPath, &fixed, &nodes);

    // Every node is in its change block while the paths are set, so that no handler runs before all the paths are
    // fixed. The blocks of a Group and of its nodes are those of distinct holders, which don't depend on one another:
    // they may be open together. They end, and the handlers run, in the order of the visit, a Group before its nodes,
    // as when each block ended before the nodes of its Group were visited; if a setValue() throws, the rest end
    // anyway. A list: the blocks can be neither copied nor moved.
    std::list<KnobChanges_RAII> changes;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        changes.emplace_back(nodes[i].first.get(), blockEval);
    }
    for (std::size_t i = 0; i < fixed.size(); ++i) {
        // the same file: not a change of the project
        const KnobHolder::UnchangedValuesScope unchanged(fixed[i].first);
        fixed[i].first->setValue(fixed[i].second);
    }
    for (KnobChanges_RAII& block : changes) {
        block.end();
    }
}

void
NodeCollection::fixPathName(const std::string& oldName,
                            const std::string& newName)
{
    NodesList nodes = getNodes();
    AppInstancePtr appInst = getApplication();
    if (!appInst) {
        return;
    }
    ProjectPtr project = appInst->getProject();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isActivated() ) {
            const KnobsVec& knobs = (*it)->getKnobs();
            for (U32 j = 0; j < knobs.size(); ++j) {
                KnobStringBase* isString = dynamic_cast< KnobStringBase* >( knobs[j].get() );
                KnobString* isStringKnob = dynamic_cast<KnobString*>(isString);
                // (a KnobBytes holds binary data, not a file path)
                if ( !isString || isStringKnob || dynamic_cast<KnobBytes * >(isString) || ( knobs[j] == project->getEnvVarKnob() ) ) {
                    continue;
                }

                // with the sets queued during a render, as fixedFilePaths() reads it (#3143)
                std::string filepath = isString->getValueWithQueuedSets(0);

                if ( ( filepath.size() >= (oldName.size() + 2) ) &&
                     ( filepath[0] == '[') &&
                     ( filepath[oldName.size() + 1] == ']') &&
                     ( filepath.substr( 1, oldName.size() ) == oldName) ) {
                    filepath.replace(1, oldName.size(), newName);
                    isString->setValue(filepath);
                }
            }

            NodeGroup* isGrp = (*it)->isEffectGroup();
            if (isGrp) {
                isGrp->fixPathName(oldName, newName);
            }
        }
    }
}

bool
NodeCollection::checkIfNodeLabelExists(const std::string & n,
                                       const Node* caller) const
{
    QMutexLocker k(&_imp->nodesMutex);

    for (NodesList::const_iterator it = _imp->nodes.begin(); it != _imp->nodes.end(); ++it) {
        if ( (it->get() != caller) && (*it)->isActivated() && ( (*it)->getLabel_mt_safe() == n ) ) {
            return true;
        }
    }

    return false;
}

static void
recomputeFrameRangeForAllReadersInternal(NodeCollection* group,
                                         int* firstFrame,
                                         int* lastFrame,
                                         bool setFrameRange)
{
    NodesList nodes = group->getNodes();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isActivated() ) {
            if ( (*it)->getEffectInstance()->isReader() ) {
                double thisFirst, thislast;
                (*it)->getEffectInstance()->getFrameRange_public( (*it)->getHashValue(), &thisFirst, &thislast );
                if (thisFirst != std::numeric_limits<int>::min()) {
                    *firstFrame = setFrameRange ? thisFirst : std::min(*firstFrame, (int)thisFirst);
                }
                if (thislast != std::numeric_limits<int>::max()) {
                    *lastFrame = setFrameRange ? thislast : std::max(*lastFrame, (int)thislast);
                }
            } else {
                NodeGroup* isGrp = (*it)->isEffectGroup();
                if (isGrp) {
                    recomputeFrameRangeForAllReadersInternal(isGrp, firstFrame, lastFrame, false);
                }
            }
        }
    }
}

void
NodeCollection::recomputeFrameRangeForAllReaders(int* firstFrame,
                                                 int* lastFrame)
{
    recomputeFrameRangeForAllReadersInternal(this, firstFrame, lastFrame, true);
}

void
NodeCollection::forceComputeInputDependentDataOnAllTrees()
{
    NodesList nodes;

    getNodes_recursive(nodes, true);
    std::list<Project::NodesTree> trees;
    Project::extractTreesFromNodes(nodes, trees);

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        (*it)->markAllInputRelatedDataDirty();
    }

    for (std::list<Project::NodesTree>::iterator it = trees.begin(); it != trees.end(); ++it) {
        it->output.node->forceRefreshAllInputRelatedData();
    }

    // the clip preferences are computed: the effects connected while a node tree was created can see them (#1100)
    AppInstancePtr app = getApplication();
    if (app) {
        app->notifyInputsConnectedInNodeTree();
    }
}

struct NodeGroupPrivate
{
    mutable QRecursiveMutex nodesLock;

    std::vector<NodeWPtr> inputs, guiInputs;
    NodesWList outputs, guiOutputs;
    bool isDeactivatingGroup;
    bool isActivatingGroup;
    std::atomic<bool> isEditable; // setSubGraphEditable() (main thread), read by the project saves too
    KnobButtonPtr exportAsTemplate, convertToGroup;

    NodeGroupPrivate()
        : nodesLock()
        , inputs()
        , guiInputs()
        , outputs()
        , guiOutputs()
        , isDeactivatingGroup(false)
        , isActivatingGroup(false)
        , isEditable(true)
        , exportAsTemplate()
        , convertToGroup()
    {
    }
};

NodeGroup::NodeGroup(const NodePtr &node)
    : OutputEffectInstance(node)
    , NodeCollection( node ? node->getApp() : AppInstancePtr() )
    , _imp( new NodeGroupPrivate() )
{
    setSupportsRenderScaleMaybe(EffectInstance::eSupportsYes);
}

bool
NodeGroup::getIsDeactivatingGroup() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->isDeactivatingGroup;
}

void
NodeGroup::setIsDeactivatingGroup(bool b)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->isDeactivatingGroup = b;
}

bool
NodeGroup::getIsActivatingGroup() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->isActivatingGroup;
}

void
NodeGroup::setIsActivatingGroup(bool b)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->isActivatingGroup = b;
}

NodeGroup::~NodeGroup()
{
}

std::string
NodeGroup::getPluginDescription() const
{
    return "Use this to nest multiple nodes into a single node. The original nodes will be replaced by the Group node and its "
           "content is available in a separate NodeGraph tab. You can add user parameters to the Group node which can drive "
           "parameters of nodes nested within the Group. To specify the outputs and inputs of the Group node, you may add multiple "
           "Input node within the group and exactly 1 Output node.";
}

void
NodeGroup::addAcceptedComponents(int /*inputNb*/,
                                 std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    comps->push_back( ImagePlaneDesc::getRGBComponents() );
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
}

void
NodeGroup::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthByte);
    depths->push_back(eImageBitDepthShort);
    depths->push_back(eImageBitDepthFloat);
}

int
NodeGroup::getNInputs() const
{
    return (int)_imp->inputs.size();
}

std::string
NodeGroup::getInputLabel(int inputNb) const
{
    NodePtr input;
    {
        QMutexLocker k(&_imp->nodesLock);
        if ( ( inputNb >= (int)_imp->inputs.size() ) || (inputNb < 0) ) {
            return std::string();
        }

        ///If the input name starts with "input" remove it, otherwise keep the full name

        input = _imp->inputs[inputNb].lock();
        if (!input || !input->isActivated()) {
            return std::string();
        }
    }
    QString inputName = QString::fromUtf8( input->getLabel_mt_safe().c_str() );

    if ( inputName.startsWith(QString::fromUtf8("input"), Qt::CaseInsensitive) ) {
        inputName.remove(0, 5);
    }

    return inputName.toStdString();
}

KnobButtonPtr
NodeGroup::getExportAsPyPlugButton() const
{
    return _imp->exportAsTemplate;
}

KnobButtonPtr
NodeGroup::getConvertToGroupButton() const
{
    return _imp->convertToGroup;
}

double
NodeGroup::getCurrentTime() const
{
    NodePtr node = getOutputNodeInput(false);
    // null if the node was destroyed during a render (Node::destroyNode() on the main thread)
    EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();

    if (effect) {
        return effect->getCurrentTime();
    }

    return EffectInstance::getCurrentTime();
}

ViewIdx
NodeGroup::getCurrentView() const
{
    NodePtr node = getOutputNodeInput(false);
    // null if the node was destroyed during a render (Node::destroyNode() on the main thread)
    EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();

    if (effect) {
        return effect->getCurrentView();
    }

    return EffectInstance::getCurrentView();
}

bool
NodeGroup::isInputOptional(int inputNb) const
{
    NodePtr n;

    {
        QMutexLocker k(&_imp->nodesLock);

        if ( ( inputNb >= (int)_imp->inputs.size() ) || (inputNb < 0) ) {
            return false;
        }


        n = _imp->inputs[inputNb].lock();
        if (!n) {
            return false;
        }
    }
    EffectInstancePtr effect = n->getEffectInstance();
    if (!effect) {
        return false;
    }
    GroupInput* input = dynamic_cast<GroupInput*>( effect.get() );

    assert(input);
    if (!input) {
        return false;
    }
    KnobIPtr knob = input->getKnobByName(kNatronGroupInputIsOptionalParamName);
    assert(knob);
    if (!knob) {
        return false;
    }
    KnobBool* isBool = dynamic_cast<KnobBool*>( knob.get() );
    assert(isBool);

    return isBool ? isBool->getValue() : false;
}

bool
NodeGroup::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                          bool* /*defaultG*/,
                                          bool* /*defaultB*/,
                                          bool* /*defaultA*/) const
{
    return false;
}

StatusEnum
NodeGroup::getPreferredMetadata(NodeMetadata& metadata)
{
    // The Group renders the image of its Output node's input (applyNodeRedirectionsUpstream()): it has its metadata,
    // not its first input's (getDefaultMetadata()), e.g. the PAR of a Reformat inside it, which Effect.getPixelAspectRatio()
    // gives, and which the PAR check of the connections of the Group reads (#2765). The inputs then get the output's
    // PAR and depth (checkMetadata(): a Group supports neither several PARs nor several depths). Without an Output node
    // or its input, the default.
    const NodePtr input = getOutputNodeInput(false); // through the Input nodes and the Groups inside it
    const EffectInstancePtr effect = input ? input->getEffectInstance() : EffectInstancePtr();
    if (!effect) {
        return eStatusOK;
    }
    metadata.setPixelAspectRatio( -1, effect->getAspectRatio(-1) );
    metadata.setNComps( -1, effect->getMetadataNComps(-1) );
    metadata.setBitDepth( -1, effect->getBitDepth(-1) );
    metadata.setOutputPremult( effect->getPremult() );
    metadata.setOutputFrameRate( effect->getFrameRate() );
    metadata.setOutputFielding( effect->getFieldingOrder() );
    metadata.setOutputFormat( effect->getOutputFormat() );
    metadata.setIsFrameVarying( effect->isFrameVarying() );
    metadata.setIsContinuous( effect->canRenderContinuously() );

    return eStatusOK;
}

bool
NodeGroup::isInputMask(int inputNb) const
{
    NodePtr n;

    {
        QMutexLocker k(&_imp->nodesLock);

        if ( ( inputNb >= (int)_imp->inputs.size() ) || (inputNb < 0) ) {
            return false;
        }


        n = _imp->inputs[inputNb].lock();
        if (!n) {
            return false;
        }
    }
    GroupInput* input = dynamic_cast<GroupInput*>( n->getEffectInstance().get() );

    if (!input) {
        return false;
    }
    KnobIPtr knob = input->getKnobByName(kNatronGroupInputIsMaskParamName);
    assert(knob);
    if (!knob) {
        return false;
    }
    KnobBool* isBool = dynamic_cast<KnobBool*>( knob.get() );
    assert(isBool);

    return isBool ? isBool->getValue() : false;
}

void
NodeGroup::initializeKnobs()
{
    KnobIPtr nodePage = getKnobByName(NATRON_PARAMETER_PAGE_NAME_EXTRA);

    assert(nodePage);
    KnobPage* isPage = dynamic_cast<KnobPage*>( nodePage.get() );
    assert(isPage);
    _imp->exportAsTemplate = AppManager::createKnob<KnobButton>( this, tr("Export as PyPlug") );
    _imp->exportAsTemplate->setName("exportAsPyPlug");
    _imp->exportAsTemplate->setHintToolTip( tr("Export this group as a Python group script (PyPlug) that can be shared and/or later "
                                               "on re-used as a plug-in.") );
    if (isPage) {
        isPage->addKnob(_imp->exportAsTemplate);
    }

    _imp->convertToGroup = AppManager::createKnob<KnobButton>( this, tr("Convert to Group") );
    _imp->convertToGroup->setName("convertToGroup");
    _imp->convertToGroup->setHintToolTip( tr("Converts this node to a Group: the internal node-graph and the user parameters will become editable") );
    if (isPage) {
        isPage->addKnob(_imp->convertToGroup);
    }
    _imp->convertToGroup->setSecret(true);

}

// Call onInputChanged() on every input of every output node that is connected to groupNode.
// An output node appears once per link in getOutputs(), and may be connected to groupNode
// through several of its inputs.
static void
notifyGroupOutputsInputChanged(const NodePtr& groupNode)
{
    std::set<NodePtr> outputs;
    {
        const NodesWList& outputsList = groupNode->getOutputs();
        for (NodesWList::const_iterator it = outputsList.begin(); it != outputsList.end(); ++it) {
            NodePtr output = it->lock();
            if (output) {
                outputs.insert(output);
            }
        }
    }
    for (std::set<NodePtr>::const_iterator it = outputs.begin(); it != outputs.end(); ++it) {
        int nInputs = (*it)->getNInputs();
        for (int idx = 0; idx < nInputs; ++idx) {
            if ( (*it)->getRealInput(idx) == groupNode ) {
                (*it)->onInputChanged(idx);
            }
        }
    }
}

void
NodeGroup::notifyNodeDeactivated(const NodePtr& node)
{
    if ( getIsDeactivatingGroup() ) {
        return;
    }
    NodePtr thisNode = getNode();

    GroupInput* isInput = dynamic_cast<GroupInput*>( node->getEffectInstance().get() );
    if (isInput) {
        // Disconnect the real input and re-initialize the inputs of the group without holding nodesLock:
        // they take the inputsMutex of the group node and of the nodes inside the group, and render threads
        // take nodesLock while holding these (see #814). _imp->inputs is only modified by the main thread.
        int inputNb = -1;
        {
            QMutexLocker k(&_imp->nodesLock);
            for (U32 i = 0; i < _imp->inputs.size(); ++i) {
                if (_imp->inputs[i].lock() == node) {
                    inputNb = (int)i;
                    break;
                }
            }
        }
        ///The input must have been tracked before
        assert(inputNb != -1);
        if (inputNb != -1) {
            ///Also disconnect the real input
            thisNode->disconnectInput(inputNb);

            // disconnectInput() runs the Python inputChanged callback and emits signals: look for the
            // GroupInput again instead of reusing inputNb.
            {
                QMutexLocker k(&_imp->nodesLock);
                for (std::vector<NodeWPtr>::iterator it = _imp->inputs.begin(); it != _imp->inputs.end(); ++it) {
                    if (it->lock() == node) {
                        _imp->inputs.erase(it);
                        break;
                    }
                }
                ///Sync gui inputs
                _imp->guiInputs = _imp->inputs;
            }
            thisNode->initializeInputs();
        }
        // Fall through: sync the gui inputs/outputs and notify the outputs of the group.
    }

    GroupOutput* isOutput = dynamic_cast<GroupOutput*>( node->getEffectInstance().get() );
    {
        QMutexLocker k(&_imp->nodesLock);
        if (isOutput) {
            for (NodesWList::iterator it = _imp->outputs.begin(); it != _imp->outputs.end(); ++it) {
                if (it->lock()->getEffectInstance().get() == isOutput) {
                    _imp->outputs.erase(it);
                    break;
                }
            }
        }

        ///Sync gui inputs/outputs
        _imp->guiInputs = _imp->inputs;
        _imp->guiOutputs = _imp->outputs;
    }
    if (isOutput) {
        // Without its Output node, the Group has the default metadata again (getPreferredMetadata()), before its outputs
        // refresh theirs (#2765)
        refreshMetadataOfGroup();
    }

    ///Notify outputs of the group nodes that their inputs may have changed
    notifyGroupOutputsInputChanged(thisNode);
} // NodeGroup::notifyNodeDeactivated

void
NodeGroup::notifyNodeActivated(const NodePtr& node)
{
    if ( getIsActivatingGroup() ) {
        return;
    }

    NodePtr thisNode = getNode();

    GroupInput* isInput = dynamic_cast<GroupInput*>( node->getEffectInstance().get() );
    GroupOutput* isOutput = dynamic_cast<GroupOutput*>( node->getEffectInstance().get() );
    {
        QMutexLocker k(&_imp->nodesLock);
        if (isInput) {
            _imp->inputs.push_back(node);
            _imp->guiInputs.push_back(node);
        }
        if (isOutput) {
            _imp->outputs.push_back(node);
            _imp->guiOutputs.push_back(node);
        }
    }
    if (isInput) {
        // Without holding nodesLock (see notifyNodeDeactivated() and #814)
        thisNode->initializeInputs();
    }
    if (isOutput) {
        // The Group has the metadata of its Output node's input again (e.g. the undo of the deletion of the Output node)
        refreshMetadataOfGroup();
    }
    ///Notify outputs of the group nodes that their inputs may have changed
    notifyGroupOutputsInputChanged(thisNode);
}

void
NodeGroup::refreshMetadataOfGroup()
{
    assert( QThread::currentThread() == qApp->thread() );
    // Not while the Group is being created: its creation, or the refresh of the node trees, refreshes it (see
    // EffectInstance::refreshMetadata_internal())
    if ( getNode()->isNodeCreated() ) {
        refreshMetadata_internal();
    }
}

void
NodeGroup::notifyInputOptionalStateChanged(const NodePtr& /*node*/)
{
    getNode()->initializeInputs();
}

void
NodeGroup::notifyInputMaskStateChanged(const NodePtr& /*node*/)
{
    getNode()->initializeInputs();
}

void
NodeGroup::notifyNodeNameChanged(const NodePtr& node)
{
    GroupInput* isInput = dynamic_cast<GroupInput*>( node->getEffectInstance().get() );

    if (isInput) {
        getNode()->initializeInputs();
    }
}

void
NodeGroup::dequeueConnexions()
{
    QMutexLocker k(&_imp->nodesLock);

    _imp->inputs = _imp->guiInputs;
    _imp->outputs = _imp->guiOutputs;
}

NodePtr
NodeGroup::getOutputNode(bool useGuiConnexions) const
{
    QMutexLocker k(&_imp->nodesLock);

    ///A group can only have a single output.
    if ( ( !useGuiConnexions && _imp->outputs.empty() ) || ( useGuiConnexions && _imp->guiOutputs.empty() ) ) {
        return NodePtr();
    }

    return useGuiConnexions ? _imp->guiOutputs.front().lock() : _imp->outputs.front().lock();
}

NodePtr
NodeGroup::getOutputNodeInput(bool useGuiConnexions) const
{
    NodePtr output = getOutputNode(useGuiConnexions);

    if (output) {
        return useGuiConnexions ? output->getGuiInput(0) : output->getInput(0);
    }

    return NodePtr();
}

NodePtr
NodeGroup::getRealInputForInput(bool useGuiConnexions,
                                const NodePtr& input) const
{
    int inputNb = -1;
    {
        QMutexLocker k(&_imp->nodesLock);
        const std::vector<NodeWPtr>& inputs = useGuiConnexions ? _imp->guiInputs : _imp->inputs;
        for (U32 i = 0; i < inputs.size(); ++i) {
            if (inputs[i].lock() == input) {
                inputNb = (int)i;
                break;
            }
        }
    }
    if (inputNb == -1) {
        return NodePtr();
    }

    // Call getInput() without holding nodesLock: it takes the group node's inputsMutex, and the main thread
    // takes nodesLock while holding it (see #814).
    return useGuiConnexions ? getNode()->getGuiInput(inputNb) : getNode()->getInput(inputNb);
}

void
NodeGroup::getInputsOutputs(NodesList* nodes,
                            bool useGuiConnexions) const
{
    QMutexLocker k(&_imp->nodesLock);

    if (!useGuiConnexions) {
        for (U32 i = 0; i < _imp->inputs.size(); ++i) {
            NodesWList outputs;
            NodePtr input = _imp->inputs[i].lock();
            if (!input) {
                continue;
            }
            input->getOutputs_mt_safe(outputs);
            for (NodesWList::iterator it = outputs.begin(); it != outputs.end(); ++it) {
                NodePtr node = it->lock();
                if (node) {
                    nodes->push_back(node);
                }
            }
        }
    } else {
        for (U32 i = 0; i < _imp->guiInputs.size(); ++i) {
            NodesWList outputs;
            NodePtr input = _imp->guiInputs[i].lock();
            if (!input) {
                continue;
            }
            input->getOutputs_mt_safe(outputs);
            for (NodesWList::iterator it = outputs.begin(); it != outputs.end(); ++it) {
                NodePtr node = it->lock();
                if (node) {
                    nodes->push_back(node);
                }
            }
        }
    }
}

void
NodeGroup::getInputs(std::vector<NodePtr>* inputs,
                     bool useGuiConnexions) const
{
    QMutexLocker k(&_imp->nodesLock);

    if (!useGuiConnexions) {
        for (U32 i = 0; i < _imp->inputs.size(); ++i) {
            NodePtr input = _imp->inputs[i].lock();
            if (!input) {
                continue;
            }
            inputs->push_back(input);
        }
    } else {
        for (U32 i = 0; i < _imp->guiInputs.size(); ++i) {
            NodePtr input = _imp->guiInputs[i].lock();
            if (!input) {
                continue;
            }
            inputs->push_back(input);
        }
    }
}

void
NodeGroup::purgeCaches()
{
    NodesList nodes = getNodes();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        (*it)->getEffectInstance()->purgeCaches();
    }
}

bool
NodeGroup::knobChanged(KnobI* k,
                       ValueChangedReasonEnum /*reason*/,
                       ViewSpec /*view*/,
                       double /*time*/,
                       bool /*originatedFromMainThread*/)
{
    bool ret = true;

    if ( k == _imp->exportAsTemplate.get() ) {
        NodeGuiIPtr gui_i = getNode()->getNodeGui();
        if (gui_i) {
            gui_i->exportGroupAsPythonScript();
        }
    } else if (k == _imp->convertToGroup.get() ) {
        getNode()->setPyPlugEdited(true);
    } else {
        ret = false;
    }

    return ret;
}

void
NodeGroup::setSubGraphEditable(bool editable)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->isEditable = editable;
    Q_EMIT graphEditableChanged(editable);
}

bool
NodeGroup::isSubGraphEditable() const
{
    return _imp->isEditable;
}

static QString
escapeString(const QString& str)
{
    return NATRON_PYTHON_NAMESPACE::pythonStringLiteral(str);
}

static QString
escapeString(const std::string& str)
{
    return NATRON_PYTHON_NAMESPACE::pythonStringLiteral( QString::fromUtf8( str.c_str() ) );
}

#define ESC(s) escapeString(s)


/* *INDENT-OFF* */

#define WRITE_STATIC_LINE(line) ts << line "\n"
#define WRITE_INDENT(x)                                 \
    for (int _i = 0; _i < (x); ++_i) { ts << "    "; }
#define WRITE_STRING(str) ts << str << "\n"
#define NUM_INT(n) QString::number(n, 10)
#define NUM_VALUE(n) doubleToPython(n)
#define NUM_TIME(n) doubleToPython(n)
#define NUM_COLOR(n) shortestText( static_cast<float>(n) )

/* *INDENT-ON* */

// The shortest text that Python reads as a number that is value again as a T (a double or a float): the shortest
// of digits10 to max_digits10 significant digits. For a double, 16 digits, which the exporter wrote before, change
// some values in their last bit (e.g. 0.1 + 0.2), and 17 digits always give the same value, as the .ntp files have
// it; node colours are floats (NodeGuiSerialization, Node::setColor() without a GUI), so 0.8f is "0.8", not
// "0.800000011920929" (#2008).
template <typename T>
static QString
shortestText(T value)
{
    for (int precision = std::numeric_limits<T>::digits10; precision < std::numeric_limits<T>::max_digits10; ++precision) {
        const QString text = QString::number(static_cast<double>(value), 'g', precision);
        if (static_cast<T>( text.toDouble() ) == value) {
            return text;
        }
    }

    return QString::number(static_cast<double>(value), 'g', std::numeric_limits<T>::max_digits10);
}

// A double, exactly (see shortestText()). A whole number is written as a float literal when it is outside the range
// of int: Python would read an int, which shiboken can't convert where a 32-bit C long is involved (Windows, #2029).
// An infinity or a NaN (e.g. the range of an unbounded user parameter) is float("inf") or float("nan"): the "inf" and
// "nan" of QString::number() are names, which a Python project finds in __main__ (from math import *, see
// AppManager.cpp), but a PyPlug, a module of its own, doesn't (NameError when it is loaded).
static QString
doubleToPython(double value)
{
    if ( std::isnan(value) ) {
        return QString::fromUtf8("float(\"nan\")");
    }
    if ( std::isinf(value) ) {
        return QString::fromUtf8(value < 0 ? "-float(\"inf\")" : "float(\"inf\")");
    }
    QString text = shortestText(value);
    const bool isWholeNumber = !text.contains( QLatin1Char('.') ) && !text.contains( QLatin1Char('e') );
    if ( isWholeNumber && (std::fabs(value) > std::numeric_limits<int>::max()) ) {
        text += QString::fromUtf8(".0");
    }

    return text;
}

// The Python name of an interpolation, e.g. "NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeSmooth"
static QString
keyframeTypeToPython(KeyframeTypeEnum type)
{
    const char* name = "eKeyframeTypeNone";
    switch (type) {
    case eKeyframeTypeNone:
        break;
    case eKeyframeTypeSmooth:
        name = "eKeyframeTypeSmooth";
        break;
    case eKeyframeTypeBroken:
        name = "eKeyframeTypeBroken";
        break;
    case eKeyframeTypeCatmullRom:
        name = "eKeyframeTypeCatmullRom";
        break;
    case eKeyframeTypeConstant:
        name = "eKeyframeTypeConstant";
        break;
    case eKeyframeTypeCubic:
        name = "eKeyframeTypeCubic";
        break;
    case eKeyframeTypeFree:
        name = "eKeyframeTypeFree";
        break;
    case eKeyframeTypeHorizontal:
        name = "eKeyframeTypeHorizontal";
        break;
    case eKeyframeTypeLinear:
        name = "eKeyframeTypeLinear";
        break;
    }

    return QString::fromUtf8(NATRON_ENGINE_PYTHON_MODULE_NAME ".Natron.KeyframeTypeEnum.") + QString::fromUtf8(name);
}

// A free or broken keyframe keeps its derivatives (Curve::refreshAutomaticDerivatives() doesn't compute them)
static bool
keepsOwnDerivatives(KeyframeTypeEnum type)
{
    return (type == eKeyframeTypeFree) || (type == eKeyframeTypeBroken);
}

// The keyframes of curve with the derivatives that Natron computes for them (Curve::refreshAutomaticDerivatives()),
// which a script that only sets the keyframes gets, in any order (#2009): a keyframe whose derivatives differ (free or
// broken, or computed by an older Natron) must get its own.
static KeyFrameSet
keyFramesWithComputedDerivatives(const Curve& curve)
{
    Curve computed(curve);

    computed.refreshAutomaticDerivatives();

    return computed.getKeyFrames_mt_safe();
}

static bool
hasOwnDerivatives(const KeyFrame& key,
                  const KeyFrame& computed)
{
    return keepsOwnDerivatives( key.getInterpolation() ) ||
           ( key.getLeftDerivative() != computed.getLeftDerivative() ) || ( key.getRightDerivative() != computed.getRightDerivative() );
}

// The bytes of the KnobBytes values written by the current exportGroupToPython() (main thread): their total must
// stay below KnobBytes::maxExportLength(), for the script to fit in a QString.
static std::size_t gExportedBytes = 0;

// The functions of a script being exported (main thread), one per PyPlug, version and graph, which create the Group of
// a node of that PyPlug whose graph is not edited: its user parameters, its nodes and their links (see
// pyPlugFunction()). Each node of the PyPlug calls the function of its graph, then sets its own values: the script has
// each graph of each saved version of a PyPlug once.
struct PyPlugFunctions
{
    typedef std::pair<std::string, int> Key; // PyPlug ID, version
    struct Function
    {
        Key key;
        QString name;
        QString body;
    };

    // the functions, in the order the script first calls them
    std::vector<Function> functions;
    // the index in functions of the function of each body of each PyPlug and version
    std::map<Key, QHash<QString, std::size_t> > byBody;
    std::set<QString> usedNames;
    // the PyPlug nodes whose function bodies are being written, and whether a link of the last one names a node
    // outside it, which its function can't
    std::vector<NodePtr> roots;
    bool escapes;

    PyPlugFunctions()
        : escapes(false)
    {
    }
};

static PyPlugFunctions* gPyPlugFunctions = 0;
// While Project::exportToPython() writes the project: its project paths, through which the values of the file
// parameters are written (filePathToSave(), as the .ntp file saves them, #3097)
static const SavedPathFolders* gSavedPathFolders = 0;
// While Project::exportToPython() writes the project with SOURCE_DATE_EPOCH set: the cache ID tag that the script
// saves, made from the script (as a .ntp file saves one made from what it saves, ProjectSerialization), which the
// script writes with its cache IDs, else null
static const quint32* gSavedCacheIDTag = 0;
// While Node::getCacheKeysValuesDigest() writes the values of a node: what makes its images only, at the save of a
// project as at its load (outside the writing of a script, where gSavedPathFolders is null)
static bool gWritingValuesDigest = false;

// Which values exportKnobValues() writes when a dimension is not animated
enum ExportedValuesEnum
{
    eExportedValuesModified, // only the ones that differ from the default value
    eExportedValuesAll, // also the others (the parameter of a PyPlug instance: its PyPlug may have another default)
};

// True if a node label (the label of the Node page, a Backdrop's) is empty, or has only the text that the node writes
// in it, its automatic part (e.g. "<Natron>(over)</Natron>" for a Merge, see Node::replaceCustomDataInlabel())
static bool
labelHasOnlyNodeText(const std::string& label)
{
    const std::string start(NATRON_CUSTOM_HTML_TAG_START);
    const std::string end(NATRON_CUSTOM_HTML_TAG_END);

    return label.empty() ||
           ( ( label.size() >= start.size() + end.size() ) && ( label.compare(0, start.size(), start) == 0 ) &&
             ( label.find(end) == label.size() - end.size() ) );
}


// A choice param written to Python by its index and its option, in each dimension (param.setValue(v, dim), then
// param.set(option, dim)), as the .ntp file saves it: a view param of an OpenFX plug-in
// (KnobChoice::eOptionRestorationIndex), and a choice of two dimensions (a copy of a view pair on a group, which a
// loaded project doesn't create in that mode). param.set() chooses the option that matches the saved one, as the .ntp
// loader does (KnobChoice::restoreIndices()), and leaves the index if none does.
static bool
exportedByIndex(const KnobChoice* isChoice)
{
    return isChoice && ( (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationIndex) || (isChoice->getDimension() > 1) );
}

// True if an expression, a link or an alias gives the value of knob in dimension
static bool
isValueFromLink(const KnobI& knob,
                int dimension)
{
    const KnobIPtr master = knob.getMaster(dimension).second;

    return ( !knob.getExpression(dimension).empty() && !knob.areExpressionsShownOnly() ) ||
           ( master && !isKnobOfDeletedNode(*master) ) || isAliasOfAKnobInTheProject(knob);
}

// inProject: false for a PyPlug written by Export as PyPlug, a template for other inputs, which doesn't get the index of a
// menu whose options come from the inputs (see below)
static bool
exportKnobValues(int indentLevel,
                 const KnobIPtr knob,
                 const QString& paramFullName,
                 bool mustDefineParam,
                 QTextStream& ts,
                 ExportedValuesEnum exportedValues = eExportedValuesModified,
                 bool inProject = true)
{
    bool hasExportedValue = false;

    KnobStringBase* isStr = dynamic_cast<KnobStringBase*>( knob.get() );
    AnimatingKnobStringHelper* isAnimatedStr = dynamic_cast<AnimatingKnobStringHelper*>( knob.get() );
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( knob.get() );
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( knob.get() );
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( knob.get() );
    KnobParametric* isParametric = dynamic_cast<KnobParametric*>( knob.get() );
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
    KnobGroup* isGrp = dynamic_cast<KnobGroup*>( knob.get() );
    KnobString* isStringKnob = dynamic_cast<KnobString*>( knob.get() );

    // A rich-text label that only has what the node writes in it (labelHasOnlyNodeText()) is not written here
    // (exportSublabel() writes it); any other, such as the font of the labels of Natron 2.0 to 2.3, is written as the
    // .ntp saves it (#2011)
    if ( isStringKnob &&
         isStringKnob->isMultiLine() &&
         isStringKnob->usesRichText() &&
         labelHasOnlyNodeText( isStringKnob->getValueWithQueuedSets(0) ) &&
         !isStringKnob->isAnimationEnabled() &&
         isStringKnob->getExpression(0).empty() ) {
        return false;
    }

    // No value to restore (Python's ButtonParam and SeparatorParam have no setValue()): only their visibility and enabled state
    const bool hasValue = !dynamic_cast<KnobButton*>( knob.get() ) && !dynamic_cast<KnobSeparator*>( knob.get() );
    // (all the other callers pass indentLevel 1)
    const int paramIdent = mustDefineParam ? indentLevel + 1 : indentLevel; // the lines inside "if param is not None:"
    int innerIdent = paramIdent;
    const KnobHelper* knobHelper = dynamic_cast<const KnobHelper*>( knob.get() );
    // The values that an .ntp file saves: every dimension of a parameter with hasModificationsForSerialization()
    // (NodeSerialization), which also counts a default that an .ntp file restored (e.g. the center of a Roto node,
    // set from the project format when it was created) and the visible and enabled state: a value equal to the
    // default, set by the plug-in with that state, is saved too, as is the channel of a mask that is not
    // connected (#2017)
    // The enabled state of a project parameter comes from Natron (e.g. GPU Rendering from the preferences, #2005): its
    // value is written only if it or its default changed.
    const bool isProjectKnob = dynamic_cast<Project*>( knob->getHolder() ) != 0;
    bool projectKnobChanged = false;
    if (isProjectKnob) {
        const KnobHelper* helper = dynamic_cast<const KnobHelper*>( knob.get() );
        for (int i = 0; i < knob->getDimension(); ++i) {
            projectKnobChanged |= knob->hasModifications(i) || ( helper && helper->hasDefaultValueChanged(i) );
        }
        // or set during a render, which it waits for, as the .ntp file's gate has it
        // (KnobHelper::hasModificationsForSerialization())
        projectKnobChanged |= knob->hasQueuedValues();
    }
    // ParamExistingInstance of GenericReader and GenericWriter (openfx-io), whether the decoder (encoder) of a Read
    // (Write) set its parameters from its file: always written, which tells the Python project loader that the node is
    // one of a saved project, whose decoder (encoder) is created again with the saved values and doesn't guess again
    // from its file (AppInstance::runPythonProjectScript())
    const ReadNode* isReadNode = dynamic_cast<const ReadNode*>( knob->getHolder() );
    const WriteNode* isWriteNode = dynamic_cast<const WriteNode*>( knob->getHolder() );
    const NodePtr embedded = isReadNode ? isReadNode->getEmbeddedReader() :
                             ( isWriteNode ? isWriteNode->getEmbeddedWriter() : NodePtr() );
    const bool isGuessMarker = embedded && (knob->getName() == kOfxIOParamExistingInstance) &&
                               (embedded->getKnobByName( knob->getName() ) == knob);
    // A menu with a saved option that it doesn't have yet is saved whatever its value (NodeSerialization). (An .ntp
    // also keeps a menu with the saved option of a load, KnobChoice::getSavedOptionID(), for the copies that a load
    // takes: an export runs after the load, which clears it, so no menu has one here.)
    const std::string pendingOption = isChoice ? isChoice->getPendingOptionID() : std::string();
    const bool savedInNtp = (exportedValues == eExportedValuesAll) || isGuessMarker || !pendingOption.empty() ||
                            ( isProjectKnob ? projectKnobChanged : knob->hasModificationsForSerialization() );
    // The interpolation of the new keyframes of a numeric param of a node or a track, when it has one (a plug-in's
    // kOfxParamInterpType, or a script's setDefaultInterpolation(), also one that sets Natron's default back on a param
    // whose plug-in chose another), before its values: the param made again gives it to the keyframes set by the lines
    // below and to those set later. (exportUserKnob() writes that of a user param.)
    const bool isNumeric = !isParametric && ( dynamic_cast<KnobInt*>( knob.get() ) || dynamic_cast<KnobDouble*>( knob.get() ) ||
                                              dynamic_cast<KnobColor*>( knob.get() ) );
    KeyframeTypeEnum ownNewKeyInterpolation = eKeyframeTypeNone;
    const bool writeNewKeyInterpolation = isNumeric && !knob->isUserKnob() &&
                                          knob->getDefaultKeyFrameInterpolation(&ownNewKeyInterpolation);
    // Before the first line of the parameter: defines param
    auto defineParam = [&]() {
        if (!hasExportedValue) {
            hasExportedValue = true;
            if (mustDefineParam) {
                WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("param = ") + paramFullName);
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("if param is not None:") );
            }
            if (writeNewKeyInterpolation) {
                WRITE_INDENT(paramIdent);
                WRITE_STRING( QString::fromUtf8("param.setDefaultInterpolation(") + keyframeTypeToPython(ownNewKeyInterpolation) +
                              QLatin1Char(')') );
            }
        }
    };
    // A line of the parameter
    auto writeParamLine = [&](const QString & line) {
        defineParam();
        WRITE_INDENT(innerIdent); WRITE_STRING(line);
    };

    // the keyframes (or control points) of all the curves of the param in one "with param.curvesChanges():" block:
    // their derivatives are computed once, after the last one (a run of Cubic keyframes would be solved again at each
    // of them), the param has one change (see beginCurvesChanges()), and the bracket ends even if a line raises. The
    // block is never empty: each keyframe, and each dimension of a parametric param, writes a line.
    bool curvesBracket = false;
    for (int i = 0; i < knob->getDimension() && !curvesBracket; ++i) {
        CurvePtr curve = isParametric ? isParametric->getParametricCurve(i) : ( isAnimatedStr ? knob->getCurve(ViewIdx(0), i, true) : knob->getCurveWithQueuedKeys(i) );
        curvesBracket = curve && (curve->getKeyFramesCount() > 0);
    }
    if (curvesBracket) {
        writeParamLine( QString::fromUtf8("with param.curvesChanges():") );
        ++innerIdent;
    }
    for (int i = 0; i < knob->getDimension(); ++i) {
        if (isParametric) {
            defineParam();
            CurvePtr curve = isParametric->getParametricCurve(i);
            double r, g, b;
            isParametric->getCurveColor(i, &r, &g, &b);
            WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setCurveColor(") + NUM_INT(i) + QString::fromUtf8(", ") +
                                                    NUM_VALUE(r) + QString::fromUtf8(", ") + NUM_VALUE(g) + QString::fromUtf8(", ") + NUM_VALUE(b) + QString::fromUtf8(")") );
            if (curve) {
                KeyFrameSet keys = curve->getKeyFrames_mt_safe();
                if ( !keys.empty() ) {
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.deleteAllControlPoints(") + NUM_INT(i) + QString::fromUtf8(")") );
                }
                // a control point added with its derivatives gets the computed ones, unless it is free or broken
                const KeyFrameSet computedKeys = keyFramesWithComputedDerivatives(*curve);
                KeyFrameSet::const_iterator computedKey = computedKeys.begin();
                for (KeyFrameSet::iterator it3 = keys.begin(); it3 != keys.end(); ++it3, ++computedKey) {
                    const bool ownDerivatives = ( computedKey != computedKeys.end() ) && hasOwnDerivatives(*it3, *computedKey) &&
                                                (it3->getInterpolation() != eKeyframeTypeBroken);
                    const QString interpStr = keyframeTypeToPython(ownDerivatives ? eKeyframeTypeFree : it3->getInterpolation() );

                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.addControlPoint(") + NUM_INT(i) + QString::fromUtf8(", ") +
                                                            NUM_TIME( it3->getTime() ) + QString::fromUtf8(", ") +
                                                            NUM_VALUE( it3->getValue() ) + QString::fromUtf8(", ") + NUM_VALUE( it3->getLeftDerivative() )
                                                            + QString::fromUtf8(", ") + NUM_VALUE( it3->getRightDerivative() ) + QString::fromUtf8(", ") + interpStr + QString::fromUtf8(")") );
                }
            }
        } else { // !isParametric
            // with the keys queued during a render, as the .ntp file saves them (Knob::getCurveWithQueuedKeys()); an
            // animated string by its internal curve, whose strings it writes by time
            CurvePtr curve = isAnimatedStr ? knob->getCurve(ViewIdx(0), i, true) : knob->getCurveWithQueuedKeys(i);
            if (curve) {
                KeyFrameSet keys = curve->getKeyFrames_mt_safe();

                if ( !keys.empty() ) {
                    defineParam();
                }

                // the keyframes whose derivatives differ from the computed ones get theirs explicitly
                KeyFrameSet computedKeys;
                if (isDouble) {
                    computedKeys = keyFramesWithComputedDerivatives(*curve);
                }
                KeyFrameSet::const_iterator computedKey = computedKeys.begin();
                std::list<KeyFrame> derivatives;
                // the interpolation that setValueAtTime() gives a new keyframe (KnobI::getKeyFrameInterpolationForNewKey()):
                // the param's (kOfxParamInterpType, or setDefaultInterpolation(), which is written before the values),
                // else Natron's (Constant on an int param, Smooth on the others)
                const KeyframeTypeEnum baseInterpolation = knob->getBaseKeyFrameInterpolation();
                KeyframeTypeEnum newKeyInterpolation = eKeyframeTypeNone;
                if ( !knob->getDefaultKeyFrameInterpolation(&newKeyInterpolation) ) {
                    newKeyInterpolation = baseInterpolation;
                }
                // the option ID of each keyframe, as the .ntp file saves it (KnobChoice::getKeyframeOptionIDs()), also
                // one that the plug-in removed from a StrChoice param, which the keyframe keeps: a newer version of the
                // plug-in may have it at another index (ChoiceParam.setValueAtTime() takes it). For the menus whose
                // options are known when the script runs: a StrChoice param (its value), and a menu with option IDs and
                // fixed options, as its static value (param.set()). The keyframes of a menu whose options may come later
                // (from the inputs) keep their indices, as those of a menu without option IDs (KnobChoice::hasKnownOptions()).
                std::map<double, std::string> keyOptionIDs;
                if ( isChoice && !exportedByIndex(isChoice) && isChoice->hasKnownOptions() ) {
                    const KnobChoice::KeyframeOptionIDs ids = isChoice->getKeyframeOptionIDs();
                    if ( i < (int)ids.size() ) {
                        keyOptionIDs = ids[i];
                    }
                }

                for (KeyFrameSet::iterator it3 = keys.begin(); it3 != keys.end(); ++it3) {
                    if (isAnimatedStr) {
                        std::string value = isAnimatedStr->getValueAtTime(it3->getTime(), i, ViewIdx(0), true);
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValueAtTime(") + ESC(value) + QString::fromUtf8(", ")
                                                                + NUM_TIME( it3->getTime() ) + QChar::fromLatin1(')') );
                    } else if (isBool) {
                        int v = std::min( 1., std::max( 0., std::floor(it3->getValue() + 0.5) ) );
                        QString vStr = v ? QString::fromUtf8("True") : QString::fromUtf8("False");
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValueAtTime(") + vStr + QString::fromUtf8(", ")
                                                                + NUM_TIME( it3->getTime() )  + QLatin1Char(')') );
                    } else if ( exportedByIndex(isChoice) ) {
                        // a view param: the view index, in each dimension of a view pair
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValueAtTime(") + NUM_INT( (int)it3->getValue() ) + QString::fromUtf8(", ")
                                                                + NUM_TIME( it3->getTime() ) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                    } else if (isChoice) {
                        const std::map<double, std::string>::const_iterator keyOptionID = keyOptionIDs.find( it3->getTime() );
                        std::string optionID = ( keyOptionID != keyOptionIDs.end() ) ? keyOptionID->second : std::string();
                        if ( !optionID.empty() && (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationMatch) &&
                             isChoice->hasFixedOptions() && !isChoice->hasOption_mt_safe(optionID) ) {
                            // a keyframe of a menu with option IDs and fixed options whose option the menu doesn't
                            // have (the plug-in removed it, or a layer menu has the options of its describe while its
                            // input is not connected): by its index, the index that the .ntp load keeps
                            // (restoreKeyframeOptions()), as Natron 2.5 wrote every keyframe of a menu; a keyframe of a
                            // StrChoice param keeps its option ID
                            optionID.clear();
                        }
                        const QString value = optionID.empty() ? NUM_INT( (int)it3->getValue() ) : ESC(optionID);
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValueAtTime(") + value + QString::fromUtf8(", ")
                                                                + NUM_TIME( it3->getTime() ) + QLatin1Char(')') );
                    } else {
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValueAtTime(") + NUM_VALUE( it3->getValue() ) + QString::fromUtf8(", ")
                                                                + NUM_TIME( it3->getTime() ) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                        bool ownDerivatives = false;
                        if ( computedKey != computedKeys.end() ) {
                            ownDerivatives = hasOwnDerivatives(*it3, *computedKey);
                            ++computedKey;
                        }
                        if (ownDerivatives) {
                            // after all the keyframes are set, which change the derivatives of their neighbours
                            derivatives.push_back(*it3);
                        } else if ( (isDouble || isInt) && ( (it3->getInterpolation() != newKeyInterpolation) ||
                                                             (it3->getInterpolation() != baseInterpolation) ) ) {
                            // a keyframe whose interpolation differs from the one that setValueAtTime() gives it, or
                            // from Natron's: the param made again may not have this one (a param of a node whose
                            // plug-in sets kOfxParamInterpType in another version, a PyPlug of Natron 2.5 being made)
                            WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setInterpolationAtTime(") + NUM_TIME( it3->getTime() ) + QString::fromUtf8(", ") +
                                                                    keyframeTypeToPython( it3->getInterpolation() ) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                        }
                    }
                }
                // The keyframe becomes free: a smooth one whose derivatives an older Natron computed stays free. A
                // broken one is broken again, which keeps its derivatives.
                for (std::list<KeyFrame>::const_iterator k = derivatives.begin(); k != derivatives.end(); ++k) {
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setDerivativesAtTime(") + NUM_TIME( k->getTime() ) + QString::fromUtf8(", ") +
                                                            NUM_VALUE( k->getLeftDerivative() ) + QString::fromUtf8(", ") + NUM_VALUE( k->getRightDerivative() ) +
                                                            QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                    if (k->getInterpolation() == eKeyframeTypeBroken) {
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setInterpolationAtTime(") + NUM_TIME( k->getTime() ) + QString::fromUtf8(", ") +
                                                                keyframeTypeToPython(eKeyframeTypeBroken) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                    }
                }
            }

            // A default that the plug-in set, e.g. the first frame of a Read, set from its file, or that an .ntp file
            // restored, which the .ntp loader restores (Node::loadKnob()), but not the default option of a menu
            // whose options may change (eOptionRestorationExactIDOrDefault) (#2010). A user parameter is created with
            // its default (exportUserKnob()).
            if ( hasValue && !knob->isUserKnob() && knobHelper && knobHelper->hasDefaultValueChanged(i) && !isGrp && !dynamic_cast<KnobBytes * >(isStr) ) {
                if ( exportedByIndex(isChoice) ) {
                    // a view param: the view index, as the .ntp file saves it
                    writeParamLine( QString::fromUtf8("param.setDefaultValue(") + NUM_INT( isChoice->getDefaultValue(i) ) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                } else if (isChoice) {
                    const int defaultIndex = isChoice->getDefaultValue(0);
                    if ( !isProjectKnob && (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationMatch) &&
                         !isChoice->hasFixedOptions() ) {
                        // A menu of a node whose options may come later (a layer menu, from its inputs, or a
                        // menu of a built-in node): by its index, as the .ntp file saves and restores it, and as its
                        // keyframes (see above). Its option
                        // at that index may not be there yet when the script runs, and ChoiceParam.setDefaultValue()
                        // with an option that the menu doesn't have leaves the default as it was (#2538).
                        writeParamLine( QString::fromUtf8("param.setDefaultValue(") + NUM_INT(defaultIndex) + QString::fromUtf8(", 0)") );
                    } else if (isChoice->getOptionRestoration() != KnobChoice::eOptionRestorationExactIDOrDefault) {
                        // by the ID of its option, which doesn't depend on the order of the options (e.g. the formats
                        // of the project), as the value (param.set())
                        // (nothing for an index out of range, which the .ntp loader rejects)
                        const std::vector<ChoiceOption> options = isChoice->getEntries_mt_safe();
                        if ( (defaultIndex >= 0) && ( defaultIndex < (int)options.size() ) ) {
                            writeParamLine( QString::fromUtf8("param.setDefaultValue(") + ESC(options[defaultIndex].id) + QLatin1Char(')') );
                        }
                    }
                } else if (isStr) {
                    writeParamLine( QString::fromUtf8("param.setDefaultValue(") + ESC( isStr->getDefaultValue(i) ) + QLatin1Char(')') );
                } else if (isDouble) {
                    writeParamLine( QString::fromUtf8("param.setDefaultValue(") + NUM_VALUE( isDouble->getDefaultValue(i) ) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                } else if (isInt) {
                    writeParamLine( QString::fromUtf8("param.setDefaultValue(") + NUM_INT( isInt->getDefaultValue(i) ) + QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')') );
                } else if (isBool) {
                    writeParamLine( QString::fromUtf8(isBool->getDefaultValue(i) ? "param.setDefaultValue(True)" : "param.setDefaultValue(False)") );
                }
            }

            // In the function of a PyPlug (see pyPlugFunction()), the value of a parameter of a node (whose links the
            // function writes, unlike those of a track or a shape) that an expression, a link or an alias gives, e.g.
            // from a parameter of the PyPlug node, which each node sets: the function is the same for all its nodes.
            // (A link to a node outside the PyPlug node writes the node without its function, with its values.)
            const bool valueFromLink = gPyPlugFunctions && !gPyPlugFunctions->roots.empty() &&
                                       dynamic_cast<const EffectInstance*>( knob->getHolder() ) && isValueFromLink(*knob, i);
            if ( hasValue && ( !curve || (curve->getKeyFramesCount() == 0) ) && savedInNtp && !valueFromLink ) {
                defineParam();
                // the values as they are once the sets queued during a render are set, as the .ntp file saves them
                // (Knob::getValueWithQueuedSets(), #3143)

                if (isGrp) {
                    int v = std::min( 1., std::max( 0., std::floor(isGrp->getValueWithQueuedSets(i) + 0.5) ) );
                    QString vStr = v ? QString::fromUtf8("True") : QString::fromUtf8("False");
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setOpened(") + vStr + QString::fromUtf8(")") );
                } else if ( dynamic_cast<KnobBytes * >(isStr) ) {
                    // binary data (Python bytes), which a string literal can't hold: hexadecimal
                    std::string v = isStr->getValueWithQueuedSets(i);
                    if ( v.size() > KnobBytes::maxExportLength() - std::min(gExportedBytes, KnobBytes::maxExportLength()) ) {
                        // the script is a QString: 2 characters per byte, 2 bytes per character
                        std::cerr << knob->getName() << ": Warning: the value (" << v.size() << " bytes) is too large for the Python script (all the Bytes values of a script: "
                                  << KnobBytes::maxExportLength() << " bytes at most), it is not exported" << std::endl;
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("# the value of this Bytes parameter is too large to be exported (%1 bytes)").arg( (qulonglong)v.size() ) );
                    } else {
                        gExportedBytes += v.size();
                        const QByteArray hex = QByteArray::fromRawData( v.data(), (int)v.size() ).toHex();
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(bytes.fromhex(\"") + QString::fromLatin1(hex) + QString::fromUtf8("\"))") );
                    }
                } else if (isStr) {
                    std::string v = isStr->getValueWithQueuedSets(i);
                    // the file parameters of the nodes, as the .ntp file saves them (ProjectSerialization::initialize())
                    if ( gSavedPathFolders && dynamic_cast<const EffectInstance * >( knob->getHolder() ) &&
                         ( dynamic_cast<KnobFile * >(isStr) || dynamic_cast<KnobOutputFile * >(isStr) ) ) {
                        v = filePathToSave(*gSavedPathFolders, v);
                    }
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + ESC(v)  + QString::fromUtf8(")") );
                } else if (isDouble) {
                    double v = isDouble->getValueWithQueuedSets(i);
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + NUM_VALUE(v) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                } else if ( exportedByIndex(isChoice) ) {
                    // a view param: the view index (KnobChoice::eOptionRestorationIndex) and the view name, in each
                    // dimension of a view pair
                    const int v = isChoice->getValueWithQueuedSets(i);
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + NUM_INT(v) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                    const std::string option = isChoice->getEntryID_mt_safe(v);
                    if ( !option.empty() ) {
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.set(") + ESC(option) + ( (i == 0) ? QString() : QString::fromUtf8(", ") + NUM_INT(i) ) + QLatin1Char(')') );
                    }
                } else if ( isChoice && (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationSavedIndex) &&
                            isChoice->isActiveEntryPresentInEntries() ) {
                    // a menu without option IDs with fixed options: by its index, as the .ntp file restores it (#1876)
                    const int v = isChoice->getValueWithQueuedSets(i);
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + NUM_INT(v) + QLatin1Char(')') );
                } else if (isChoice) {
                    // The option that the .ntp file restores: the active entry. If it is not one of the options (a
                    // project saved with an option that the plug-in no longer has, e.g. a stale label, #2159, or a
                    // layer menu that has the options of its describe while its input is not connected), the .ntp
                    // loader keeps the saved index and the option: a menu with option IDs is written by both, as a
                    // menu whose options come from the inputs (layer menus, Shuffle) is, which finds the saved option
                    // again once the inputs are there (#2013). A StrChoice param, whose instance no longer has the
                    // selected enum, is written by the enum of its value, which the .ntp file stores, and so is a
                    // menu without option IDs with fixed options. A PyPlug (Export as PyPlug), which writes no index,
                    // writes a menu with option IDs and fixed options by the option at its index too (#2159).
                    std::string option = isChoice->getActiveEntry().id;
                    if ( pendingOption.empty() && isChoice->hasQueuedValues() ) {
                        // a set queued during a render doesn't change the active entry until the render ends
                        // (KnobChoice::onInternalValueChanged()): the option at the value that the .ntp file saves
                        const std::string queued = isChoice->getEntryID_mt_safe( isChoice->getValueWithQueuedSets(i) );
                        if ( !queued.empty() ) {
                            option = queued;
                        }
                    }
                    const bool match = (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationMatch);
                    if ( !pendingOption.empty() ||
                         ( inProject && match && ( !isChoice->hasFixedOptions() || !isChoice->isActiveEntryPresentInEntries() ) ) ) {
                        // the index too, which the .ntp file keeps until the options have the saved one: also when
                        // the menu of a project has the option now, if its options can change (a layer menu, whose
                        // options come from the inputs, doesn't have them yet when the script sets it, #3019); not for
                        // a StrChoice param, which is stored by its option ID only, nor in a PyPlug, whose nodes get
                        // other inputs, where the index would be another layer
                        WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + NUM_INT( isChoice->getValueWithQueuedSets(i) ) + QLatin1Char(')') );
                    }
                    if ( ( ( isChoice->hasFixedOptions() && ( !match || !inProject ) ) ||
                           (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationExactIDOrDefault) ) &&
                         !isChoice->isActiveEntryPresentInEntries() ) {
                        const std::string atIndex = isChoice->getEntryID_mt_safe( isChoice->getValueWithQueuedSets(i) );
                        if ( !atIndex.empty() ) {
                            option = atIndex;
                        }
                    }
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.set(") + ESC(option) + QString::fromUtf8(")") );
                } else if (isInt) {
                    int v = isInt->getValueWithQueuedSets(i);
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + NUM_INT(v) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                } else if (isBool) {
                    int v = std::min( 1., std::max( 0., std::floor(isBool->getValueWithQueuedSets(i) + 0.5) ) );
                    QString vStr = v ? QString::fromUtf8("True") : QString::fromUtf8("False");
                    WRITE_INDENT(innerIdent); WRITE_STRING( QString::fromUtf8("param.setValue(") + vStr + QString::fromUtf8(")") );
                }
            } // if (hasValue && (!curve || curve->getKeyFramesCount() == 0) && savedInNtp)
        } // if (isParametric) {
    } // for (int i = 0; i < (*it2)->getDimension(); ++i)
    if (curvesBracket) {
        --innerIdent;
    }

    // The visible and enabled state, as an .ntp file saves and restores it (KnobSerialization, Node::loadKnob()): for
    // every parameter that it saves, also a state equal to the default. A plug-in sets the state of its parameters from
    // their values (in its instanceChanged action), which it doesn't do for the values that the script sets while the
    // project loads (#2006). (The decoder of a Read and the encoder of a Write handle their file once the script has
    // run, and set the state of their parameters for it, which they keep, as after an .ntp load: see
    // AppInstance::runPythonProjectScript(), #2408, #2433.) Not the project parameters, whose state comes from Natron
    // (see above). A user parameter gets its default state, which its creation by the script doesn't set, and the state
    // that differs from it.
    const bool isSecretByDefault = knob->getDefaultIsSecret();
    const bool isSecret = knob->getIsSecret();
    const bool hasState = knob->isUserKnob() || !isProjectKnob;
    // Also the state that the plug-in set (KnobHelper::isStateSetByPlugin()), the default one too: a plug-in may set
    // it from the values of its parameters when its instance is created (from an .ntp file: with the saved values),
    // which the script sets after creating the node (e.g. ColorLookup shows its Display for its hidden parameter
    // hasBackgroundInteract)
    // And always the state that Natron derives from the mask and layer menus (Node::getStateDerivedFromSelectors()):
    // after a script, Natron derives it from the final values where the script didn't set it (for a PyPlug that Natron
    // 2.5 exported, or a hand-written script), which an .ntp load doesn't do (e.g. All hides the R, G, B, A checkboxes
    // that an .ntp without them keeps shown, #3026)
    const EffectInstance* holderEffect = dynamic_cast<const EffectInstance*>( knob->getHolder() );
    const NodePtr holderNode = holderEffect ? holderEffect->getNode() : NodePtr();
    const Node::DerivedStateEnum derivedState = holderNode ? holderNode->getStateDerivedFromSelectors( knob.get() ) : Node::eDerivedStateNone;
    const bool writeAllState = !knob->isUserKnob() && !isProjectKnob &&
                               ( knob->hasModificationsForSerialization() || !pendingOption.empty() ||
                                 ( knobHelper && knobHelper->isStateSetByPlugin() ) );
    if (knob->isUserKnob() && isSecretByDefault) {
        writeParamLine( QString::fromUtf8("param.setVisibleByDefault(False)") );
    }
    // The cache-key digests (digestOfValuesScript()) leave out the lines that start with "param.setVisible(" and
    // "param.setEnabled(": keep them in step with these two
    if ( hasState && ( writeAllState || (derivedState == Node::eDerivedStateVisible) || (isSecret != isSecretByDefault) ) ) {
        writeParamLine( QString::fromUtf8(isSecret ? "param.setVisible(False)" : "param.setVisible(True)") );
    }
    if ( knob->isUserKnob() && !knob->isDefaultEnabled(0) ) {
        writeParamLine( QString::fromUtf8("param.setEnabledByDefault(False)") );
    }
    for (int i = 0; i < knob->getDimension(); ++i) {
        const bool isEnabled = knob->isEnabled(i);
        if ( hasState && ( writeAllState || (derivedState == Node::eDerivedStateEnabled) || ( isEnabled != knob->isDefaultEnabled(i) ) ) ) {
            writeParamLine( QString::fromUtf8(isEnabled ? "param.setEnabled(True, " : "param.setEnabled(False, ") + NUM_INT(i) + QLatin1Char(')') );
        }
    }

    if (mustDefineParam && hasExportedValue) {
        WRITE_INDENT(innerIdent); WRITE_STRING("del param");
    }

    return hasExportedValue;
} // exportKnobValues

// The definition lines of a dimension of a user parameter (its default, its range...)
static void
writeDimensionLines(QTextStream& ts,
                    int indentLevel,
                    const QStringList& lines)
{
    for (const QString& line : lines) {
        WRITE_INDENT(indentLevel); WRITE_STRING(line);
    }
}

// The creation of a user parameter, with its values unless withValues is false (the function of a PyPlug, see
// pyPlugFunction(), creates them with their defaults; each of its nodes sets its values)
static void
exportUserKnob(int indentLevel,
               const KnobIPtr& knob,
               const QString& fullyQualifiedNodeName,
               KnobGroup* group,
               KnobPage* page,
               QTextStream& ts,
               bool withValues = true)
{
    KnobInt* isInt = dynamic_cast<KnobInt*>( knob.get() );
    KnobDouble* isDouble = dynamic_cast<KnobDouble*>( knob.get() );
    KnobBool* isBool = dynamic_cast<KnobBool*>( knob.get() );
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
    KnobColor* isColor = dynamic_cast<KnobColor*>( knob.get() );
    KnobString* isStr = dynamic_cast<KnobString*>( knob.get() );
    KnobFile* isFile = dynamic_cast<KnobFile*>( knob.get() );
    KnobOutputFile* isOutFile = dynamic_cast<KnobOutputFile*>( knob.get() );
    KnobPath* isPath = dynamic_cast<KnobPath*>( knob.get() );
    KnobGroup* isGrp = dynamic_cast<KnobGroup*>( knob.get() );
    KnobButton* isButton = dynamic_cast<KnobButton*>( knob.get() );
    KnobSeparator* isSep = dynamic_cast<KnobSeparator*>( knob.get() );
    KnobParametric* isParametric = dynamic_cast<KnobParametric*>( knob.get() );
    // the parameter that knob is an alias of (not the first of the knobs that read it, an expression in some sessions)
    const KnobIPtr aliasedParam = knob->getAliasedKnob();

    if (isInt) {
        QString createToken;
        switch ( isInt->getDimension() ) {
        case 1:
            createToken = QString::fromUtf8(".createIntParam(");
            break;
        case 2:
            createToken = QString::fromUtf8(".createInt2DParam(");
            break;
        case 3:
            createToken = QString::fromUtf8(".createInt3DParam(");
            break;
        default:
            break;
        }
        const QString nameAndLabel = ESC( isInt->getName() ) + QString::fromUtf8(", ") + ESC( isInt->getLabel() );
        if ( createToken.isEmpty() ) {
            // e.g. a rectangle (4 values, #3048), by its dimension (Natron 2.6 or later, as the rest of the file)
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createIntParam(") + nameAndLabel +
                                                     QString::fromUtf8(", ") + NUM_INT( isInt->getDimension() ) + QString::fromUtf8(")") );
        } else {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + createToken + nameAndLabel + QString::fromUtf8(")") );
        }


        std::vector<int> defaultValues = isInt->getDefaultValues_mt_safe();


        assert( (int)defaultValues.size() == isInt->getDimension() );
        for (int i = 0; i < isInt->getDimension(); ++i) {
            int min = isInt->getMinimum(i);
            int max = isInt->getMaximum(i);
            int dMin = isInt->getDisplayMinimum(i);
            int dMax = isInt->getDisplayMaximum(i);
            QStringList lines;
            if (min != std::numeric_limits<int>::min()) {
                lines << QString::fromUtf8("param.setMinimum(") + NUM_INT(min) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (max != std::numeric_limits<int>::max()) {
                lines << QString::fromUtf8("param.setMaximum(") + NUM_INT(max) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (dMin != std::numeric_limits<int>::min()) {
                lines << QString::fromUtf8("param.setDisplayMinimum(") + NUM_INT(dMin) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (dMax != std::numeric_limits<int>::max()) {
                lines << QString::fromUtf8("param.setDisplayMaximum(") + NUM_INT(dMax) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            lines << QString::fromUtf8("param.setDefaultValue(") + NUM_INT(defaultValues[i]) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            lines << QString::fromUtf8("param.restoreDefaultValue(") + NUM_INT(i) + QString::fromUtf8(")");
            writeDimensionLines(ts, indentLevel, lines);
        }
    } else if (isDouble) {
        QString createToken;
        switch ( isDouble->getDimension() ) {
        case 1:
            createToken = QString::fromUtf8(".createDoubleParam(");
            break;
        case 2:
            createToken = QString::fromUtf8(".createDouble2DParam(");
            break;
        case 3:
            createToken = QString::fromUtf8(".createDouble3DParam(");
            break;
        default:
            break;
        }
        const QString nameAndLabel = ESC( isDouble->getName() ) + QString::fromUtf8(", ") + ESC( isDouble->getLabel() );
        if ( createToken.isEmpty() ) {
            // e.g. a rectangle (4 values, #3048), by its dimension (Natron 2.6 or later, as the rest of the file)
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createDoubleParam(") + nameAndLabel +
                                                     QString::fromUtf8(", ") + NUM_INT( isDouble->getDimension() ) + QString::fromUtf8(")") );
        } else {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + createToken + nameAndLabel + QString::fromUtf8(")") );
        }
        // "Use Point Interact" of a 2D parameter (#1526)
        if ( (isDouble->getDimension() == 2) && isDouble->getHasHostOverlayHandle() ) {
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("param.setUsePointInteract(True)");
        }

        std::vector<double> defaultValues = isDouble->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isDouble->getDimension() );
        for (int i = 0; i < isDouble->getDimension(); ++i) {
            double min = isDouble->getMinimum(i);
            double max = isDouble->getMaximum(i);
            double dMin = isDouble->getDisplayMinimum(i);
            double dMax = isDouble->getDisplayMaximum(i);
            QStringList lines;
            // a copy of a param of a deprecated OpenFX Normalised type (an alias, Pick...), as the .ntp file saves it
            // (#3043): the normalisation of the value, then of the default value, before setDefaultValue() and
            // restoreDefaultValue(), which reads it
            const auto writeNormalization = [&lines, i](const char* setter, ValueIsNormalizedEnum axis) {
                if ( (axis == eValueIsNormalizedX) || (axis == eValueIsNormalizedY) ) {
                    lines << QString::fromUtf8("param.") + QString::fromUtf8(setter) +
                          QString::fromUtf8("(" NATRON_ENGINE_PYTHON_MODULE_NAME ".Natron.ValueIsNormalizedEnum.") +
                          QString::fromUtf8( (axis == eValueIsNormalizedX) ? "eValueIsNormalizedX" : "eValueIsNormalizedY" ) +
                          QString::fromUtf8(", ") + NUM_INT(i) + QLatin1Char(')');
                }
            };
            writeNormalization( "setValueIsNormalized", isDouble->getValueIsNormalized(i) );
            writeNormalization( "setDefaultValueIsNormalized", isDouble->getDefaultValueIsNormalized(i) );
            if (min != std::numeric_limits<double>::lowest()) {
                lines << QString::fromUtf8("param.setMinimum(") + NUM_VALUE(min) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (max != std::numeric_limits<double>::max()) {
                lines << QString::fromUtf8("param.setMaximum(") + NUM_VALUE(max) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (dMin != std::numeric_limits<double>::lowest()) {
                lines << QString::fromUtf8("param.setDisplayMinimum(") + NUM_VALUE(dMin) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (dMax != std::numeric_limits<double>::max()) {
                lines << QString::fromUtf8("param.setDisplayMaximum(") + NUM_VALUE(dMax) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
            }
            if (defaultValues[i] != 0.) {
                lines << QString::fromUtf8("param.setDefaultValue(") + NUM_VALUE(defaultValues[i]) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")");
                lines << QString::fromUtf8("param.restoreDefaultValue(") + NUM_INT(i) + QString::fromUtf8(")");
            }
            writeDimensionLines(ts, indentLevel, lines);
        }
    } else if (isBool) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createBooleanParam(") + ESC( isBool->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isBool->getLabel() ) + QString::fromUtf8(")") );

        std::vector<bool> defaultValues = isBool->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isBool->getDimension() );

        if (defaultValues[0]) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(True)") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()") );
        }
    } else if (isChoice) {
        // a view pair: one menu per dimension
        const QString dimensionStr = (isChoice->getDimension() > 1) ? QString::fromUtf8(", ") + NUM_INT( isChoice->getDimension() ) : QString();
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createChoiceParam(") +
                                                 ESC( isChoice->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isChoice->getLabel() ) + dimensionStr + QString::fromUtf8(")") );

        KnobChoice* aliasedIsChoice = dynamic_cast<KnobChoice*>( aliasedParam.get() );

        // The options of an alias come from the param it is an alias of (setAsAlias()), except for the copy of a view
        // param: its options are the views that its values (setValue(), then set(view)) are an index of, so that
        // setAsAlias() finds each view by name among the views of the project (KnobChoice::onKnobAboutToAlias()).
        if ( !aliasedIsChoice || exportedByIndex(isChoice) ) {
            std::vector<ChoiceOption> entries = isChoice->getEntries_mt_safe();

            if (entries.size() > 0) {

                WRITE_INDENT(indentLevel); ts << "entries = [ (" << ESC(entries[0].id) << ", " << ESC(entries[0].tooltip) << "),\n";
                for (U32 i = 1; i < entries.size(); ++i) {
                    QString endToken = (i == entries.size() - 1) ? QString::fromUtf8(")]") : QString::fromUtf8("),");
                    WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("(") + ESC(entries[i].id) + QString::fromUtf8(", ") + ESC(entries[i].tooltip) + endToken);
                }
                WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("param.setOptions(entries)");
                WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del entries");
            }
            std::vector<int> defaultValues = isChoice->getDefaultValues_mt_safe();
            assert( (int)defaultValues.size() == isChoice->getDimension() );
            if ( exportedByIndex(isChoice) ) {
                // a copy of a view param: the default of each menu, by index (it may not be a view of the project)
                for (int i = 0; i < (int)defaultValues.size(); ++i) {
                    if (defaultValues[i] != 0) {
                        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + NUM_INT(defaultValues[i]) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue(") + NUM_INT(i) + QString::fromUtf8(")") );
                    }
                }
            } else if ( (defaultValues[0] != 0) && ( defaultValues[0] < (int)entries.size() ) ) {
                // by the ID of the option (nothing for a default that is not an option, which getEntry() would refuse)
                const std::string& entryStr = entries[defaultValues[0]].id;
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + ESC(entryStr) + QString::fromUtf8(")") );
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()") );
            }
        } else {
            std::vector<int> defaultValues = isChoice->getDefaultValues_mt_safe();
            assert( (int)defaultValues.size() == isChoice->getDimension() );
            if ( (isChoice->getDimension() == 1) && (defaultValues[0] != 0) ) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + NUM_INT(defaultValues[0]) + QString::fromUtf8(")") );
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()"));
            }
            for (int i = 0; (isChoice->getDimension() > 1) && ( i < (int)defaultValues.size() ); ++i) {
                // a view pair: the default of each menu
                if (defaultValues[i] != 0) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + NUM_INT(defaultValues[i]) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue(") + NUM_INT(i) + QString::fromUtf8(")") );
                }
            }
        }
    } else if (isColor) {
        QString hasAlphaStr = (isColor->getDimension() == 4) ? QString::fromUtf8("True") : QString::fromUtf8("False");
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createColorParam(") + ESC( isColor->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isColor->getLabel() ) + QString::fromUtf8(", ") + hasAlphaStr +  QString::fromUtf8(")") );


        std::vector<double> defaultValues = isColor->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isColor->getDimension() );

        for (int i = 0; i < isColor->getDimension(); ++i) {
            double min = isColor->getMinimum(i);
            double max = isColor->getMaximum(i);
            double dMin = isColor->getDisplayMinimum(i);
            double dMax = isColor->getDisplayMaximum(i);
            if (min != std::numeric_limits<double>::lowest()) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setMinimum(") + NUM_VALUE(min) + QString::fromUtf8(", ") +
                                                         NUM_INT(i) + QString::fromUtf8(")") );
            }
            if (max != std::numeric_limits<double>::max()) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setMaximum(") + NUM_VALUE(max) + QString::fromUtf8(", ") +
                                                         NUM_INT(i) + QString::fromUtf8(")") );
            }
            if (dMin != std::numeric_limits<double>::lowest()) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDisplayMinimum(") + NUM_VALUE(dMin) + QString::fromUtf8(", ") +
                                                         NUM_INT(i) + QString::fromUtf8(")") );
            }
            if (dMax != std::numeric_limits<double>::max()) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDisplayMaximum(") + NUM_VALUE(dMax) + QString::fromUtf8(", ") +
                                                         NUM_INT(i) + QString::fromUtf8(")") );
            }
            if (defaultValues[i] != 0.) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + NUM_VALUE(defaultValues[i]) + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue(") + NUM_INT(i) + QString::fromUtf8(")") );
            }
        }
    } else if (isButton) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createButtonParam(") +
                                                 ESC( isButton->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isButton->getLabel() ) + QString::fromUtf8(")") );
    } else if (isSep) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createSeparatorParam(") +
                                                 ESC( isSep->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isSep->getLabel() ) + QString::fromUtf8(")") );
    } else if (isStr) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createStringParam(") +
                                                 ESC( isStr->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isStr->getLabel() ) + QString::fromUtf8(")") );
        QString typeStr;
        if ( isStr->isLabel() ) {
            typeStr = QString::fromUtf8("eStringTypeLabel");
        } else if ( isStr->isMultiLine() ) {
            if ( isStr->usesRichText() ) {
                typeStr = QString::fromUtf8("eStringTypeRichTextMultiLine");
            } else {
                typeStr = QString::fromUtf8("eStringTypeMultiLine");
            }
        } else if ( isStr->isCustomKnob() ) {
            typeStr = QString::fromUtf8("eStringTypeCustom");
        } else {
            typeStr = QString::fromUtf8("eStringTypeDefault");
        }
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setType(NatronEngine.StringParam.TypeEnum.") + typeStr + QString::fromUtf8(")") );

        std::vector<std::string> defaultValues = isStr->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isStr->getDimension() );
        QString def = QString::fromUtf8( defaultValues[0].c_str() );
        if ( !def.isEmpty() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + ESC(def) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()") );
        }
    } else if (isFile) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createFileParam(") + ESC( isFile->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isFile->getLabel() ) + QString::fromUtf8(")") );
        QString seqStr = isFile->isInputImageFile() ? QString::fromUtf8("True") : QString::fromUtf8("False");
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setSequenceEnabled(") + seqStr + QString::fromUtf8(")") );

        std::vector<std::string> defaultValues = isFile->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isFile->getDimension() );
        QString def = QString::fromUtf8( defaultValues[0].c_str() );
        if ( !def.isEmpty() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + ESC(def) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()") );
        }
    } else if (isOutFile) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createOutputFileParam(") +
                                                 ESC( isOutFile->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isOutFile->getLabel() ) + QString::fromUtf8(")") );
        assert(isOutFile);
        QString seqStr = isOutFile->isOutputImageFile() ? QString::fromUtf8("True") : QString::fromUtf8("False");
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setSequenceEnabled(") + seqStr + QString::fromUtf8(")") );

        std::vector<std::string> defaultValues = isOutFile->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isOutFile->getDimension() );
        QString def = QString::fromUtf8( defaultValues[0].c_str() );
        if ( !def.isEmpty() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + ESC(def) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()") );
        }
    } else if (isPath) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createPathParam(") +
                                                 ESC( isPath->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isPath->getLabel() ) + QString::fromUtf8(")") );
        if ( isPath->isMultiPath() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING("param.setAsMultiPathTable()");
        }

        std::vector<std::string> defaultValues = isPath->getDefaultValues_mt_safe();
        assert( (int)defaultValues.size() == isPath->getDimension() );
        QString def = QString::fromUtf8( defaultValues[0].c_str() );
        if ( !def.isEmpty() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultValue(") + ESC(def) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.restoreDefaultValue()") );
        }
    } else if (isGrp) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createGroupParam(") +
                                                 ESC( isGrp->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isGrp->getLabel() ) + QString::fromUtf8(")") );
        if ( isGrp->isTab() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setAsTab()") );
        }
    } else if (isParametric) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + fullyQualifiedNodeName + QString::fromUtf8(".createParametricParam(") +
                                                 ESC( isParametric->getName() ) +
                                                 QString::fromUtf8(", ") + ESC( isParametric->getLabel() ) +  QString::fromUtf8(", ") +
                                                 NUM_INT( isParametric->getDimension() ) + QString::fromUtf8(")") );
    }

    WRITE_STATIC_LINE("");

    if (group) {
        // a user parameter, page or group may be named with a keyword, as in Natron 2.5 (Node::declarePythonFields())
        QString grpFullName = QString::fromUtf8( NATRON_PYTHON_NAMESPACE::pythonGetAttr( fullyQualifiedNodeName.toStdString(), group->getName() ).c_str() );
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Add the param to the group, no need to add it to the page");
        WRITE_INDENT(indentLevel); WRITE_STRING( grpFullName + QString::fromUtf8(".addParam(param)") );
    } else {
        assert(page);
        QString pageFullName = QString::fromUtf8( NATRON_PYTHON_NAMESPACE::pythonGetAttr( fullyQualifiedNodeName.toStdString(), page->getName() ).c_str() );
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Add the param to the page");
        WRITE_INDENT(indentLevel); WRITE_STRING( pageFullName + QString::fromUtf8(".addParam(param)") );
    }

    WRITE_STATIC_LINE("");
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Set param properties");

    QString help = QString::fromUtf8( knob->getHintToolTip().c_str() );
    if ( !aliasedParam || ( aliasedParam->getHintToolTip() != knob->getHintToolTip() ) ) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setHelp(") + ESC(help) + QString::fromUtf8(")") );
    }


    bool previousHasNewLineActivated = true;
    KnobsVec children;
    if (group) {
        children = group->getChildren();
    } else if (page) {
        children = page->getChildren();
    }
    for (U32 i = 0; i < children.size(); ++i) {
        if (children[i] == knob) {
            if (i > 0) {
                previousHasNewLineActivated = children[i - 1]->isNewLineActivated();
            }
            break;
        }
    }

    if (previousHasNewLineActivated) {
        WRITE_INDENT(indentLevel); WRITE_STRING("param.setAddNewLine(True)");
    } else {
        WRITE_INDENT(indentLevel); WRITE_STRING("param.setAddNewLine(False)");
    }

    if ( !knob->getIsPersistent() ) {
        WRITE_INDENT(indentLevel); WRITE_STRING("param.setPersistent(False)");
    }

    if ( !knob->getEvaluateOnChange() ) {
        WRITE_INDENT(indentLevel); WRITE_STRING("param.setEvaluateOnChange(False)");
    }

    if ( knob->canAnimate() ) {
        QString animStr = knob->isAnimationEnabled() ? QString::fromUtf8("True") : QString::fromUtf8("False");
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setAnimationEnabled(") + animStr + QString::fromUtf8(")") );
    }

    // the interpolation of the new keyframes, which the plug-in of an exposed param may have chosen
    // (kOfxParamInterpType), or a script (setDefaultInterpolation()); before the values, whose keyframes keep their own
    KeyframeTypeEnum newKeysInterpolation = eKeyframeTypeNone;
    if ( knob->getDefaultKeyFrameInterpolation(&newKeysInterpolation) ) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setDefaultInterpolation(") + keyframeTypeToPython(newKeysInterpolation) +
                                                 QString::fromUtf8(")") );
    }

    if (withValues) {
        exportKnobValues(indentLevel, knob, QString(), false, ts);
    }
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8( NATRON_PYTHON_NAMESPACE::pythonSetAttr(fullyQualifiedNodeName.toStdString(), knob->getName(), "param").c_str() ) );
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del param");

    WRITE_STATIC_LINE("");

    if (isGrp) {
        KnobsVec children =  isGrp->getChildren();
        for (KnobsVec::const_iterator it3 = children.begin(); it3 != children.end(); ++it3) {
            exportUserKnob(indentLevel, *it3, fullyQualifiedNodeName, isGrp, page, ts, withValues);
        }
    }
} // exportUserKnob

static void
exportBezierPointAtTime(int indentLevel,
                        const BezierCPPtr& point,
                        bool isFeather,
                        double time,
                        int idx,
                        QTextStream& ts)
{
    QString token = isFeather ? QString::fromUtf8("bezier.setFeatherPointAtIndex(") : QString::fromUtf8("bezier.setPointAtIndex(");
    double x, y, lx, ly, rx, ry;

    point->getPositionAtTime(false, time, ViewIdx(0), &x, &y);
    // the tangents as the point keeps them, as the .ntp saves them (BezierCP::save()): not realigned with the point,
    // which the getters do for a point whose tangents are not broken, and setPointAtIndex() would keep
    point->getLeftBezierPointAtTime(false, time, ViewIdx(0), &lx, &ly, false);
    point->getRightBezierPointAtTime(false, time, ViewIdx(0), &rx, &ry, false);

    WRITE_INDENT(indentLevel); WRITE_STRING( token + NUM_INT(idx) + QString::fromUtf8(", ") +
                                             NUM_TIME(time) + QString::fromUtf8(", ") + NUM_VALUE(x) + QString::fromUtf8(", ") +
                                             NUM_VALUE(y) + QString::fromUtf8(", ") + NUM_VALUE(lx) + QString::fromUtf8(", ") +
                                             NUM_VALUE(ly) + QString::fromUtf8(", ") + NUM_VALUE(rx) + QString::fromUtf8(", ") +
                                             NUM_VALUE(ry) + QString::fromUtf8(")") );
}

// All the parameters of a shape or a stroke (also its lifetime, its transform, its motion blur...), after its points.
// Finishing it (setCurveFinished(), StrokeItem.addStroke()) set its center to its center: always write the center
// that it has.
static void
exportDrawableItemKnobs(int indentLevel,
                        const RotoDrawableItemPtr& item,
                        const QString& itemName,
                        QTextStream& ts)
{
    const std::list<KnobIPtr>& knobs = item->getKnobs();
    const KnobDoublePtr center = item->getCenterKnob();
    const QString getParam = itemName + QString::fromUtf8(".getParam(");
    const RotoStrokeItem* isStroke = dynamic_cast<const RotoStrokeItem*>( item.get() );

    for (std::list<KnobIPtr>::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
        if ( !(*k)->getIsPersistent() ) {
            continue;
        }
        if ( (*k == center) && !center->isAnimated(0) && !center->isAnimated(1) ) {
            for (int i = 0; i < 2; ++i) {
                WRITE_INDENT(indentLevel); WRITE_STRING( getParam + ESC( center->getName() ) + QString::fromUtf8(").setValue(") + NUM_VALUE( center->getValue(i) ) +
                                                         QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
            }
            continue;
        }
        // the Black Outside, the clone Center and the Source of a Clone or Reveal stroke, also at their defaults: a new
        // one (the stroke that the script makes) has Black Outside off when the Transform plug-in has Extend Edges
        // (#2417), its clone Center at the centre of the format (#2492), and a new Clone stroke the foreground as its
        // Source (#2485, RotoStrokeItem::setNewStrokeDefaults())
        const bool isCloneStroke = isStroke && ( (isStroke->getBrushType() == eRotoStrokeTypeClone) ||
                                                 (isStroke->getBrushType() == eRotoStrokeTypeReveal) );
        const bool isNewStrokeDefault = isCloneStroke && ( ( (*k)->getName() == "blackOutside" ) || // kRotoBrushBlackOutsideParam
                                                           ( (*k)->getName() == "cloneCenter" ) || // kRotoBrushCenterParam
                                                           ( (*k)->getName() == "sourceType" ) ); // kRotoBrushSourceColor
        exportKnobValues(indentLevel, *k, getParam + ESC( (*k)->getName() ) + QString::fromUtf8(")"), true, ts,
                         isNewStrokeDefault ? eExportedValuesAll : eExportedValuesModified);
    }
}

// The Python name of a brush type, e.g. "NatronEngine.Natron.RotoStrokeType.eRotoStrokeTypeSolid"
static QString
strokeTypeToPython(RotoStrokeType type)
{
    const char* name = "eRotoStrokeTypeSolid";
    switch (type) {
    case eRotoStrokeTypeSolid:
        break;
    case eRotoStrokeTypeEraser:
        name = "eRotoStrokeTypeEraser";
        break;
    case eRotoStrokeTypeClone:
        name = "eRotoStrokeTypeClone";
        break;
    case eRotoStrokeTypeReveal:
        name = "eRotoStrokeTypeReveal";
        break;
    case eRotoStrokeTypeBlur:
        name = "eRotoStrokeTypeBlur";
        break;
    case eRotoStrokeTypeSharpen:
        name = "eRotoStrokeTypeSharpen";
        break;
    case eRotoStrokeTypeSmear:
        name = "eRotoStrokeTypeSmear";
        break;
    case eRotoStrokeTypeDodge:
        name = "eRotoStrokeTypeDodge";
        break;
    case eRotoStrokeTypeBurn:
        name = "eRotoStrokeTypeBurn";
        break;
    }

    return QString::fromUtf8(NATRON_ENGINE_PYTHON_MODULE_NAME ".Natron.RotoStrokeType.") + QString::fromUtf8(name);
}

// A paint stroke: its lines (the points of each), then its parameters
static void
exportStroke(int indentLevel,
             const RotoStrokeItemPtr& stroke,
             const QString& parentLayerName,
             QTextStream& ts)
{
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("stroke = roto.createStroke(") + strokeTypeToPython( stroke->getBrushType() ) + QString::fromUtf8(")") );
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("stroke.setScriptName(") + ESC( stroke->getScriptName() ) + QString::fromUtf8(")") );
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("stroke.setLabel(") + ESC( stroke->getLabel() ) + QString::fromUtf8(")") );
    QString visibleStr = stroke->isGloballyActivated() ? QString::fromUtf8("True") : QString::fromUtf8("False");
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("stroke.setVisible(") + visibleStr + QString::fromUtf8(")") );
    WRITE_INDENT(indentLevel); WRITE_STRING( parentLayerName + QString::fromUtf8(".addItem(stroke)") );

    // the points (x, y, pressure, timestamp) of each line
    const std::vector<std::vector<RotoPoint> > lines = stroke->getStrokesPoints();
    for (std::vector<std::vector<RotoPoint> >::const_iterator line = lines.begin(); line != lines.end(); ++line) {
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("stroke.addStroke([");
        for (std::vector<RotoPoint>::const_iterator p = line->begin(); p != line->end(); ++p) {
            WRITE_INDENT(indentLevel + 1); WRITE_STRING( QString::fromUtf8("(") + NUM_VALUE( p->pos().x ) + QString::fromUtf8(", ") + NUM_VALUE( p->pos().y ) +
                                                         QString::fromUtf8(", ") + NUM_VALUE( p->pressure() ) + QString::fromUtf8(", ") +
                                                         NUM_TIME( p->timestamp() ) + QString::fromUtf8("),") );
        }
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("])");
    }
    exportDrawableItemKnobs(indentLevel, stroke, QString::fromUtf8("stroke"), ts);
    // Last, as for the shapes (see exportRotoLayer())
    if ( stroke->getLocked() ) {
        WRITE_INDENT(indentLevel); WRITE_STRING("stroke.setLocked(True)");
    }
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del stroke");
}

static void
exportRotoLayer(int indentLevel,
                const std::list<RotoItemPtr>& items,
                const RotoLayerPtr& layer,
                QTextStream& ts)
{
    QString parentLayerName = QString::fromUtf8( layer->getScriptName().c_str() ) + QString::fromUtf8("_layer");

    for (std::list<RotoItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
        RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        RotoStrokeItemPtr isStroke = std::dynamic_pointer_cast<RotoStrokeItem>(*it);

        if (isStroke) {
            exportStroke(indentLevel, isStroke, parentLayerName, ts);
        } else if (isBezier) {
            double time;
            const std::list<BezierCPPtr>& cps = isBezier->getControlPoints();
            const std::list<BezierCPPtr>& fps = isBezier->getFeatherPoints();

            if ( cps.empty() ) {
                continue;
            }

            time = cps.front()->getKeyframeTime(false, 0);

            const QString createFunction = QString::fromUtf8(isBezier->isOpenBezier() ? "createOpenBezier" : "createBezier");
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier = roto.") + createFunction + QString::fromUtf8("(0, 0, ") + NUM_TIME(time) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setScriptName(") + ESC( isBezier->getScriptName() ) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setLabel(") + ESC( isBezier->getLabel() ) + QString::fromUtf8(")") );
            QString visibleStr = isBezier->isGloballyActivated() ? QString::fromUtf8("True") : QString::fromUtf8("False");
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setVisible(") + visibleStr + QString::fromUtf8(")") );

            WRITE_INDENT(indentLevel); WRITE_STRING( parentLayerName + QString::fromUtf8(".addItem(bezier)") );
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("");

            assert( cps.size() == fps.size() );

            std::set<double> kf;
            isBezier->getKeyframeTimes(&kf);

            //the last python call already registered the first control point
            int nbPts = cps.size() - 1;
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("for i in range(0, ") + NUM_INT(nbPts) + QString::fromUtf8("):") );
            WRITE_INDENT(2); WRITE_STATIC_LINE("bezier.addControlPoint(0,0)");

            ///Now that all points are created position them
            int idx = 0;
            std::list<BezierCPPtr>::const_iterator fpIt = fps.begin();
            for (std::list<BezierCPPtr>::const_iterator it2 = cps.begin(); it2 != cps.end(); ++it2, ++fpIt, ++idx) {
                for (std::set<double>::iterator it3 = kf.begin(); it3 != kf.end(); ++it3) {
                    exportBezierPointAtTime(indentLevel, *it2, false, *it3, idx, ts);
                    exportBezierPointAtTime(indentLevel, *fpIt, true, *it3, idx, ts);
                }
                if ( kf.empty() ) {
                    exportBezierPointAtTime(indentLevel, *it2, false, time, idx, ts);
                    exportBezierPointAtTime(indentLevel, *fpIt, true, time, idx, ts);
                }
                // broken tangents, which are not realigned with their point (a new point's are not broken), as the .ntp
                // saves them
                if ( (*it2)->getBroken() ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setPointBroken(") + NUM_INT(idx) + QString::fromUtf8(", True)") );
                }
                if ( (*fpIt)->getBroken() ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setFeatherPointBroken(") + NUM_INT(idx) + QString::fromUtf8(", True)") );
                }
                // the width and feather of the ribbon of an open shape at the point, when not the defaults, as the .ntp
                // saves them
                if ( (*it2)->getOpenSplineWidth() != 1. ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setPointOpenSplineWidth(") + NUM_INT(idx) + QString::fromUtf8(", ") + NUM_VALUE( (*it2)->getOpenSplineWidth() ) + QString::fromUtf8(")") );
                }
                if ( (*it2)->getOpenSplineFeather() != 0. ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setPointOpenSplineFeather(") + NUM_INT(idx) + QString::fromUtf8(", ") + NUM_VALUE( (*it2)->getOpenSplineFeather() ) + QString::fromUtf8(")") );
                }
            }
            // the keyframes that are not smooth, as a new shape's (e.g. linear, as Natron 2.3.15 and earlier made them)
            {
                std::list<std::pair<double, KeyframeTypeEnum> > keyInterpolations;
                cps.front()->getKeyFrames(false, &keyInterpolations);
                for (std::list<std::pair<double, KeyframeTypeEnum> >::const_iterator k = keyInterpolations.begin(); k != keyInterpolations.end(); ++k) {
                    if (k->second != eKeyframeTypeSmooth) {
                        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("bezier.setKeyframeInterpolation(") + NUM_TIME(k->first) + QString::fromUtf8(", ") +
                                                                 keyframeTypeToPython(k->second) + QString::fromUtf8(")") );
                    }
                }
            }
            if ( isBezier->isCurveFinished() ) {
                WRITE_INDENT(indentLevel); WRITE_STRING("bezier.setCurveFinished(True)");
            }
            exportDrawableItemKnobs(indentLevel, isBezier, QString::fromUtf8("bezier"), ts);
            // Last: locking (or unlocking) a shape stops the changes of its parameters (RotoContext::onItemLockedChanged())
            if ( isBezier->getLocked() ) {
                WRITE_INDENT(indentLevel); WRITE_STRING("bezier.setLocked(True)");
            }

            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del bezier");
        } else if (isLayer) {
            QString name =  QString::fromUtf8( isLayer->getScriptName().c_str() );
            QString layerName = name + QString::fromUtf8("_layer");
            WRITE_INDENT(indentLevel); WRITE_STRING( layerName + QString::fromUtf8(" = roto.createLayer()") );
            WRITE_INDENT(indentLevel); WRITE_STRING( layerName +  QString::fromUtf8(".setScriptName(") + ESC(name) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( layerName + QString::fromUtf8(".setLabel(") + ESC( isLayer->getLabel() ) + QString::fromUtf8(")") );
            QString visibleStr = isLayer->isGloballyActivated() ? QString::fromUtf8("True") : QString::fromUtf8("False");
            WRITE_INDENT(indentLevel); WRITE_STRING( layerName + QString::fromUtf8(".setVisible(") + visibleStr + QString::fromUtf8(")") );

            WRITE_INDENT(indentLevel); WRITE_STRING( parentLayerName + QString::fromUtf8(".addItem(") + layerName + QString::fromUtf8(")") );

            const std::list<RotoItemPtr>& items = isLayer->getItems();
            exportRotoLayer(indentLevel, items, isLayer, ts);
            // after its items (see the shapes above)
            if ( isLayer->getLocked() ) {
                WRITE_INDENT(indentLevel); WRITE_STRING( layerName + QString::fromUtf8(".setLocked(True)") );
            }
            WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("del ") + layerName);
        }
        WRITE_STATIC_LINE("");
    }
} // exportRotoLayer

// The order of the pages, which the .ntp saves for every node (NodeSerialization): also without user pages, since
// a node's pages may be in another order than a new node's, e.g. reordered, or saved by an older version of the
// plug-in, or a PyPlug instance, whose installed PyPlug creates its pages in its own order (#2018)
static void
exportPagesOrder(int indentLevel,
                 const NodePtr& node,
                 QTextStream& ts)
{
    const std::list<std::string> pagesOrdering = node->getPagesOrder();
    if (pagesOrdering.size() > 1) {
        QString line = QString::fromUtf8("lastNode.setPagesOrder([");
        for (std::list<std::string>::const_iterator it = pagesOrdering.begin(); it != pagesOrdering.end(); ++it) {
            if ( it != pagesOrdering.begin() ) {
                line += QString::fromUtf8(", ");
            }
            line += ESC(*it);
        }
        line += QString::fromUtf8("])");
        WRITE_INDENT(indentLevel); WRITE_STRING(line);
    }
}

// Which parameters exportAllNodeKnobs() writes
enum ExportedNodeKnobsEnum
{
    eExportedNodeKnobsAll,
    eExportedNodeKnobsPluginValues, // the values of the parameters of the plug-in, not the user parameters
    eExportedNodeKnobsUserDefinitions, // the user parameters with their defaults (the function of a PyPlug)
};

// The values of the user parameters of node, and the order of its pages: those of a PyPlug node whose function (see
// pyPlugFunction()) created them with their defaults
static void
exportUserKnobValues(int indentLevel,
                     const NodePtr& node,
                     QTextStream& ts)
{
    const KnobsVec& knobs = node->getKnobs();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->isUserKnob() && !dynamic_cast<KnobPage * >( it->get() ) &&
             exportKnobValues(indentLevel, *it, QString::fromUtf8("lastNode.getParam(") + ESC( (*it)->getName() ) + QLatin1Char(')'), true, ts) ) {
            WRITE_STATIC_LINE("");
        }
    }
    exportPagesOrder(indentLevel, node, ts);
}

// The checkboxes of the masks of node, whose script name is nodeName, after its connections (exportAllNodeKnobs()
// doesn't write them): connecting a mask checks its checkbox (Node::refreshMaskEnabledNess()), so that a checkbox
// written before, e.g. unchecked with the channel None, would be checked again, and the node would not render as it
// did. The checkbox of a connected mask is written also at its default (unchecked), with its enabled state, which
// exportKnobValues() always writes for it (Node::getStateDerivedFromSelectors()).
static void
exportMaskCheckboxes(int indentLevel,
                     const NodePtr& node,
                     const QString& nodeName,
                     QTextStream& ts)
{
    for (int i = 0; i < node->getNInputs(); ++i) {
        const KnobBoolPtr checkbox = node->getMaskEnabledKnob(i);
        if (!checkbox) {
            continue;
        }
        const QString param = nodeName + QString::fromUtf8(".getParam(") + ESC( checkbox->getName() ) + QLatin1Char(')');
        exportKnobValues(indentLevel, checkbox, param, true, ts, node->getRealGuiInput(i) ? eExportedValuesAll : eExportedValuesModified);
    }
}

// The sublabel that a plug-in gives its node (kNatronOfxParamStringSublabelName, e.g. the operation of a Merge), and the
// label of the Node page that shows it, when it has nothing else. nodeName: the node in the script. The plug-in makes the
// sublabel from its parameters, when it is created or when one changes, and mostly doesn't save it: an .ntp load creates
// the plug-in with its saved values, but a script sets them after creating it, without telling it, and the node would
// keep the sublabel of its defaults (Merge: "over", also as the icon of the operation). The label too, as a project load,
// in which the script of a PyPlug may run, handles no change of the sublabel (KnobHolder::endChanges()).
// Not for a Read: its decoder, created with its file, makes it from the file of the current frame, not of the frame at the
// export. inProject: see exportKnobValues(). Not for a Write in a project, which makes its own from its file once the script
// has run (AppInstance::runPythonProjectScript()); in an exported PyPlug, it is told of its file when the script ends
// (notifyKnobsSetByPythonGroupScript()), but not in a project load.
static void
exportSublabel(int indentLevel,
               const NodePtr& node,
               const QString& nodeName,
               QTextStream& ts,
               bool inProject)
{
    const KnobStringBasePtr sublabel = std::dynamic_pointer_cast<KnobStringBase>( node->getKnobByName(kNatronOfxParamStringSublabelName) );
    const EffectInstancePtr effect = node->getEffectInstance();

    if ( !sublabel || dynamic_cast<ReadNode * >( effect.get() ) || ( inProject && dynamic_cast<WriteNode * >( effect.get() ) ) ) {
        return;
    }
    auto writeValue = [&](const std::string& name, const std::string& value) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + nodeName + QString::fromUtf8(".getParam(") + ESC(name) + QLatin1Char(')') );
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("if param is not None:");
        WRITE_INDENT(indentLevel + 1); WRITE_STRING( QString::fromUtf8("param.setValue(") + ESC(value) + QLatin1Char(')') );
        WRITE_INDENT(indentLevel + 1); WRITE_STATIC_LINE("del param");
        WRITE_STATIC_LINE("");
    };
    // (exportKnobValues() writes a persistent one, e.g. a Precomp's)
    if ( !sublabel->getIsPersistent() ) {
        writeValue( sublabel->getName(), sublabel->getValueWithQueuedSets(0) );
    }
    // (and any other label)
    const KnobStringBasePtr label = std::dynamic_pointer_cast<KnobStringBase>( node->getKnobByName(kUserLabelKnobName) );
    const std::string text = label ? label->getValueWithQueuedSets(0) : std::string();
    if ( !text.empty() && labelHasOnlyNodeText(text) ) {
        writeValue(kUserLabelKnobName, text);
    }
}

// Whether an expression, a link or an alias gives a parameter of the plug-in of node, and so maybe its sublabel (e.g. the
// operation of the Merge in a Fill). A PyPlug function, which doesn't write such values (isValueFromLink()), leaves the
// sublabel to exportSublabelsFromLinks().
static bool
hasPluginValueFromLink(const NodePtr& node)
{
    for (const KnobIPtr& knob : node->getKnobs()) {
        for (int i = 0; knob->isDeclaredByPlugin() && i < knob->getDimension(); ++i) {
            if ( isValueFromLink(*knob, i) ) {
                return true;
            }
        }
    }

    return false;
}

// The sublabels that the function of a PyPlug node, lastNode in the script, and the functions that it calls didn't write
// (hasPluginValueFromLink()): those of the nodes of group, which is the PyPlug node's (path is empty) or one inside it
// (path is its path, with a dot at the end). inProject: see exportSublabel().
static void
exportSublabelsFromLinks(int indentLevel,
                         const NodeGroup& group,
                         const std::string& path,
                         QTextStream& ts,
                         bool inProject)
{
    for (const NodePtr& node : group.getNodes()) {
        if ( !node->isActivated() || !node->isPartOfProject() ) {
            continue;
        }
        const std::string nodePath = path + node->getScriptName_mt_safe();
        if ( hasPluginValueFromLink(node) ) {
            exportSublabel(indentLevel, node, QString::fromUtf8("lastNode.getNode(") + ESC(nodePath) + QLatin1Char(')'), ts, inProject);
        }
        if ( const NodeGroup * const inner = node->isEffectGroup() ) {
            exportSublabelsFromLinks(indentLevel, *inner, nodePath + '.', ts, inProject);
        }
    }
}

// inProject: see exportKnobValues(). values: the values of the parameters of the node (not of its user parameters,
// which exportUserKnob() writes, or of its tracks): only the modified ones, as the scripts have them, or all of them
// (Node::getCacheKeysValuesDigest(), which doesn't depend on which values a load marks modified)
static void
exportAllNodeKnobs(int indentLevel,
                   const NodePtr& node,
                   QTextStream& ts,
                   ExportedNodeKnobsEnum exported = eExportedNodeKnobsAll,
                   bool inProject = true,
                   ExportedValuesEnum values = eExportedValuesModified)
{
    const KnobsVec& knobs = node->getKnobs();
    std::list<KnobPage*> userPages;
    // The script creates the user planes of the node before it sets its parameters (lastNode.addUserPlane()), which
    // selects each of them in the output plane menu (Node::addUserComponents()): the menu's value is written also
    // when it is the default
    KnobChoicePtr outputPlaneMenu;
    {
        std::list<ImagePlaneDesc> userPlanes;
        node->getUserCreatedComponents(&userPlanes);
        if ( !userPlanes.empty() ) {
            outputPlaneMenu = node->getOutputPlaneMenu();
        }
    }

    // the checkboxes of the masks are written after the connections (exportMaskCheckboxes()), except for the children
    // of a multi-instance node, which are not connected
    std::set<const KnobI*> maskCheckboxes;
    if ( !node->getParentMultiInstance() ) {
        for (int i = 0; i < node->getNInputs(); ++i) {
            const KnobBoolPtr checkbox = node->getMaskEnabledKnob(i);
            if (checkbox) {
                maskCheckboxes.insert( checkbox.get() );
            }
        }
    }

    // (the sublabel doesn't make the images)
    const bool inPyPlugFunction = gPyPlugFunctions && !gPyPlugFunctions->roots.empty();
    if ( (exported != eExportedNodeKnobsUserDefinitions) && !gWritingValuesDigest && !( inPyPlugFunction && hasPluginValueFromLink(node) ) ) {
        exportSublabel(indentLevel, node, QString::fromUtf8("lastNode"), ts, inProject);
    }
    for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
        if ( (exported != eExportedNodeKnobsUserDefinitions) && (*it2)->getIsPersistent() && !(*it2)->isUserKnob() &&
             !maskCheckboxes.count( it2->get() ) ) {
            QString getParamStr  = QString::fromUtf8("lastNode.getParam(\"");
            const std::string& paramName =  (*it2)->getName();
            if ( paramName.empty() ) {
                continue;
            }
            getParamStr += QString::fromUtf8( paramName.c_str() );
            getParamStr += QString::fromUtf8("\")");
            const ExportedValuesEnum exportedValues = (*it2 == outputPlaneMenu) ? eExportedValuesAll : values;
            if ( exportKnobValues(indentLevel, *it2, getParamStr, true, ts, exportedValues, inProject) ) {
                WRITE_STATIC_LINE("");
            }
        }

        if ( (exported != eExportedNodeKnobsPluginValues) && (*it2)->isUserKnob() ) {
            KnobPage* isPage = dynamic_cast<KnobPage*>( it2->get() );
            if (isPage) {
                userPages.push_back(isPage);
            }
        }
    } // for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2)
    if ( !userPages.empty() ) {
        WRITE_STATIC_LINE("");
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Create the user parameters");
    }
    for (std::list<KnobPage * >::iterator it2 = userPages.begin(); it2 != userPages.end(); ++it2) {
        const QString createPage = QString::fromUtf8("lastNode.createPageParam(") + ESC( (*it2)->getName() ) + QString::fromUtf8(", ") +
                                   ESC( (*it2)->getLabel() ) + QString::fromUtf8(")");
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8( NATRON_PYTHON_NAMESPACE::pythonSetAttr( "lastNode", (*it2)->getName(), createPage.toStdString() ).c_str() ) );
        KnobsVec children =  (*it2)->getChildren();
        for (KnobsVec::const_iterator it3 = children.begin(); it3 != children.end(); ++it3) {
            exportUserKnob(indentLevel, *it3, QString::fromUtf8("lastNode"), 0, *it2, ts, exported == eExportedNodeKnobsAll);
        }
    }

    if (exported == eExportedNodeKnobsAll) {
        exportPagesOrder(indentLevel, node, ts);
    }
    if ( !userPages.empty() ) {
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Refresh the GUI with the newly created parameters");
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("lastNode.refreshUserParamsGUI()");
    }

    RotoContextPtr roto = node->getRotoContext();
    if (roto) {
        const std::list<RotoLayerPtr> layers = roto->getLayers();

        if ( !layers.empty() ) {
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# For the roto node, create all layers and beziers");
            WRITE_INDENT(indentLevel); WRITE_STRING("roto = lastNode.getRotoContext()");
            RotoLayerPtr baseLayer = layers.front();
            QString baseLayerName = QString::fromUtf8( baseLayer->getScriptName().c_str() );
            QString baseLayerToken = baseLayerName + QString::fromUtf8("_layer");
            WRITE_INDENT(indentLevel); WRITE_STRING( baseLayerToken + QString::fromUtf8(" = roto.getBaseLayer()") );

            WRITE_INDENT(indentLevel); WRITE_STRING( baseLayerToken + QString::fromUtf8(".setScriptName(") + ESC(baseLayerName) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( baseLayerToken + QString::fromUtf8(".setLabel(") + ESC( baseLayer->getLabel() ) + QString::fromUtf8(")") );
            QString visibleStr = baseLayer->isGloballyActivated() ? QString::fromUtf8("True") : QString::fromUtf8("False");
            WRITE_INDENT(indentLevel); WRITE_STRING( baseLayerToken + QString::fromUtf8(".setVisible(") + visibleStr + QString::fromUtf8(")") );
            exportRotoLayer(indentLevel, baseLayer->getItems(), baseLayer,  ts);
            // after its items (see exportRotoLayer())
            if ( baseLayer->getLocked() ) {
                WRITE_INDENT(indentLevel); WRITE_STRING( baseLayerToken + QString::fromUtf8(".setLocked(True)") );
            }
            WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("del ") + baseLayerToken);
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("del roto") );
        }
    }

    // The tracks, after the parameters of the node: with no track, they don't compute the transform
    // (TrackerContext::solveTransformParams())
    TrackerContextPtr tracker = node->getTrackerContext();
    std::vector<TrackMarkerPtr> markers;
    if (tracker) {
        tracker->getAllMarkers(&markers);
    }
    if ( !markers.empty() ) {
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# For the tracker node, create all tracks");
        WRITE_INDENT(indentLevel); WRITE_STRING("tracker = lastNode.getTrackerContext()");
        for (std::vector<TrackMarkerPtr>::const_iterator it = markers.begin(); it != markers.end(); ++it) {
            // a track uses pattern matching or not, whatever the node's parameter now says (TrackerContext::load())
            const bool isPM = dynamic_cast<const TrackMarkerPM*>( it->get() ) != 0;
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("track = tracker.createTrack(") + QString::fromUtf8(isPM ? "True" : "False") + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("track.setScriptName(") + ESC( (*it)->getScriptName_mt_safe() ) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("track.setLabel(") + ESC( (*it)->getLabel() ) + QString::fromUtf8(")") );
            // all its parameters, as TrackMarker::save()
            const KnobsVec trackKnobs = (*it)->getKnobs_mt_safe();
            for (KnobsVec::const_iterator k = trackKnobs.begin(); k != trackKnobs.end(); ++k) {
                exportKnobValues(indentLevel, *k, QString::fromUtf8("track.getParam(") + ESC( (*k)->getName() ) + QString::fromUtf8(")"), true, ts);
            }
            std::set<int> userKeyframes;
            (*it)->getUserKeyframes(&userKeyframes);
            for (std::set<int>::const_iterator key = userKeyframes.begin(); key != userKeyframes.end(); ++key) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("track.setUserKeyframe(") + NUM_INT(*key) + QString::fromUtf8(")") );
            }
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del track");
        }
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del tracker");
    }
} // exportAllNodeKnobs

// The name of node in the links of a script (see exportGroupInternal()), which come after all the nodes of top, the
// group that the script (or the PyPlug function, see pyPlugFunction()) creates: "group" for the Group node of top (the
// argument of the function), and group.getNode("<path>") for a node of top or inside a Group of top, by its path from
// top, which no variable of the script can hide. A node outside top, the target of a link out of the exported Group
// of Export as PyPlug, is named by its path in the application, app.getNode("<path>"); in a PyPlug function, the
// PyPlug node is then written without its function.
static QString
linkNodeName(const NodeCollection* top,
             const NodePtr& node)
{
    const NodeGroup* topGroup = dynamic_cast<const NodeGroup*>(top);
    if ( topGroup && (topGroup->getNode() == node) ) {
        return QString::fromUtf8("group");
    }
    QString path = QString::fromUtf8( node->getScriptName_mt_safe().c_str() );
    NodeCollectionPtr collection = node->getGroup();
    while ( collection && (collection.get() != top) ) {
        const NodeGroup* group = dynamic_cast<const NodeGroup*>( collection.get() );
        if (!group) {
            collection.reset();
            break;
        }
        path = QString::fromUtf8( group->getNode()->getScriptName_mt_safe().c_str() ) + QLatin1Char('.') + path;
        collection = group->getNode()->getGroup();
    }
    if (!collection) {
        if ( gPyPlugFunctions && !gPyPlugFunctions->roots.empty() ) {
            gPyPlugFunctions->escapes = true;
        }

        return QString::fromUtf8("app.getNode(") + ESC( node->getFullyQualifiedName() ) + QLatin1Char(')');
    }

    return QString::fromUtf8("group.getNode(") + ESC(path) + QLatin1Char(')');
}

// The links of the parameters of node. cloneOriginal: the node of which the script makes node a clone
// (Effect.setCloneOf(), written before), which links each parameter to the original's with the same name, as
// KnobHolder::slaveAllKnobs(): only the links that differ from those are written.
static bool
exportKnobLinks(int indentLevel,
                const NodeCollection* top,
                const NodePtr& node,
                QTextStream& ts,
                const NodePtr& cloneOriginal = NodePtr())
{
    bool hasExportedLink = false;
    const QString nodeName = linkNodeName(top, node);
    const KnobsVec& knobs = node->getKnobs();

    for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
        QString paramName = nodeName + QString::fromUtf8(".getParam(\"") + QString::fromUtf8( (*it2)->getName().c_str() ) + QString::fromUtf8("\")");
        bool hasDefined = false;

        // the parameter of the original that setCloneOf() linked this one to: a parameter with values (not a page, a
        // group, a separator or a button, which have no links)
        KnobIPtr cloneLink = cloneOriginal ? cloneOriginal->getKnobByName( (*it2)->getName() ) : KnobIPtr();
        if ( cloneLink && ( ( !cloneLink->isDeclaredByPlugin() && !cloneLink->isUserKnob() ) || !(*it2)->getIsPersistent() ||
                            dynamic_cast<KnobPage * >( it2->get() ) || dynamic_cast<KnobGroup * >( it2->get() ) ||
                            dynamic_cast<KnobSeparator * >( it2->get() ) || dynamic_cast<KnobButton * >( it2->get() ) ) ) {
            cloneLink.reset();
        }
        // a dimension that the user unlinked from the original: unlinked again, with its own values, which the link
        // replaced with the original's
        bool unlinked = false;
        for (int i = 0; cloneLink && i < (*it2)->getDimension(); ++i) {
            const std::pair<int, KnobIPtr> master = (*it2)->getMaster(i);
            if ( (master.second != cloneLink) || (master.first != i) ) {
                WRITE_INDENT(indentLevel); WRITE_STRING( paramName + QString::fromUtf8(".unslave(") + NUM_INT(i) + QString::fromUtf8(")") );
                unlinked = true;
            }
        }
        if (unlinked) {
            hasExportedLink = true;
            exportKnobValues(indentLevel, *it2, paramName, true, ts, eExportedValuesAll);
        }

        //Check for alias link (not to a node deleted but kept for undo, which the script doesn't create, as the .ntp
        //file saves it, #2450)
        KnobIPtr alias = (*it2)->getAliasMaster();
        if ( alias && isKnobOfDeletedNode(*alias) ) {
            alias.reset();
        }
        if (alias) {
            if (!hasDefined) {
                WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("param = ") + paramName);
                hasDefined = true;
            }
            hasExportedLink = true;

            EffectInstance* aliasHolder = dynamic_cast<EffectInstance*>( alias->getHolder() );
            assert(aliasHolder);
            if (!aliasHolder) {
                throw std::logic_error("exportKnobLinks");
            }
            QString aliasName = linkNodeName( top, aliasHolder->getNode() );
            aliasName += QString::fromUtf8(".getParam(");
            aliasName += ESC(QString::fromUtf8( alias->getName().c_str() ));
            aliasName += QString::fromUtf8(")");

            WRITE_INDENT(indentLevel); WRITE_STRING( aliasName + QString::fromUtf8(".setAsAlias(param)") );
        } else {
            // an expression that is only shown is not saved (KnobI::areExpressionsShownOnly())
            for (int i = 0; !(*it2)->areExpressionsShownOnly() && i < (*it2)->getDimension(); ++i) {
                std::string expr = (*it2)->getExpression(i);
                QString hasRetVar = (*it2)->isExpressionUsingRetVariable(i) ? QString::fromUtf8("True") : QString::fromUtf8("False");
                if ( !expr.empty() ) {
                    if (!hasDefined) {
                        WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("param = ") + paramName);
                        hasDefined = true;
                    }
                    hasExportedLink = true;
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setExpression(") + ESC(expr) + QString::fromUtf8(", ") +
                                                             hasRetVar + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                }

                // not a link that setCloneOf() makes (KnobHolder::slaveAllKnobs()): also those of the parameters
                // without values (pages, groups), which a .ntp doesn't keep, so that a .py saved from a .py session
                // doesn't write them (#2004)
                std::pair<int, KnobIPtr> master = (*it2)->getMaster(i);
                const KnobIPtr cloneTarget = cloneOriginal ? cloneOriginal->getKnobByName( (*it2)->getName() ) : KnobIPtr();
                const bool linkOfClone = cloneTarget && ( cloneTarget->isDeclaredByPlugin() || cloneTarget->isUserKnob() ) &&
                                         (master.second == cloneTarget) && (master.first == i);
                if ( master.second && !linkOfClone && !isKnobOfDeletedNode(*master.second) ) {
                    if (!hasDefined) {
                        WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("param = ") + paramName);
                        hasDefined = true;
                    }
                    hasExportedLink = true;

                    EffectInstance* masterHolder = dynamic_cast<EffectInstance*>( master.second->getHolder() );
                    assert(masterHolder);
                    if (!masterHolder) {
                        throw std::logic_error("exportKnobLinks");
                    }
                    QString masterName = linkNodeName( top, masterHolder->getNode() );
                    masterName += QLatin1String(".getParam(");
                    masterName += ESC(QString::fromUtf8( master.second->getName().c_str() ));
                    masterName += QLatin1String(")");


                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.slaveTo(") +  masterName + QString::fromUtf8(", ") +
                                                             NUM_INT(i) + QString::fromUtf8(", ") + NUM_INT(master.first) + QString::fromUtf8(")") );
                }
            }
        }
        if (hasDefined) {
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del param");
        }
    }

    // The expressions of the shapes and strokes of a Roto node, which may read other nodes too (#3156). A selected
    // item's parameter has the expressions of the node's that it follows (RotoContext::linkItemKnob()).
    if ( const RotoContextPtr roto = node->getRotoContext() ) {
        // every item, also those of the deactivated layers
        const std::list<RotoDrawableItemPtr> items = roto->getAllDrawableItems();
        for (std::list<RotoDrawableItemPtr>::const_iterator item = items.begin(); item != items.end(); ++item) {
            const std::list<KnobIPtr>& itemKnobs = (*item)->getKnobs();
            for (std::list<KnobIPtr>::const_iterator k = itemKnobs.begin(); k != itemKnobs.end(); ++k) {
                if ( !(*k)->getIsPersistent() ) {
                    continue;
                }
                bool hasDefinedItemParam = false;
                for (int i = 0; i < (*k)->getDimension(); ++i) {
                    const std::string expr = (*k)->getExpression(i);
                    if ( expr.empty() ) {
                        continue;
                    }
                    if (!hasDefinedItemParam) {
                        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = ") + nodeName + QString::fromUtf8(".getRotoContext().getItemByName(") +
                                                                 ESC( (*item)->getScriptName() ) + QString::fromUtf8(").getParam(") + ESC( (*k)->getName() ) +
                                                                 QString::fromUtf8(")") );
                        hasDefinedItemParam = true;
                    }
                    hasExportedLink = true;
                    const QString hasRetVar = (*k)->isExpressionUsingRetVariable(i) ? QString::fromUtf8("True") : QString::fromUtf8("False");
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setExpression(") + ESC(expr) + QString::fromUtf8(", ") +
                                                             hasRetVar + QString::fromUtf8(", ") + NUM_INT(i) + QString::fromUtf8(")") );
                }
                if (hasDefinedItemParam) {
                    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del param");
                }
            }
        }
        // The selection, last: a selected item's parameters follow the node's, which get its values and expressions
        // (RotoContext::selectInternal()), and the .ntp saves it (#2455). Only in a Python project
        // (Project::exportToPython(), gSavedPathFolders): an exported PyPlug's nodes are made with nothing selected,
        // as a script makes them. It is the one saved, exactly: Roto.createLayer() selected the last layer made above.
        // Not in the digest of the node's values (gWritingValuesDigest), which the load computes outside a script: the
        // selection doesn't make the images.
        const bool writeSelection = gSavedPathFolders && !gWritingValuesDigest;
        const std::list<RotoItemPtr> selected = writeSelection ? roto->getSelectedItems() : std::list<RotoItemPtr>(); // a copy
        if (writeSelection) {
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("roto = ") + nodeName + QString::fromUtf8(".getRotoContext()") );
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("roto.clearSelection()");
            for (std::list<RotoItemPtr>::const_iterator item = selected.begin(); item != selected.end(); ++item) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("roto.selectItem(roto.getItemByName(") + ESC( (*item)->getScriptName() ) +
                                                         QString::fromUtf8("))") );
            }
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del roto");
            hasExportedLink = true;
        }
    }

    return hasExportedLink;
} // exportKnobLinks

// The creation of a Viewer: its name and its position (if position isn't null), not its settings, which are GUI data;
// its inputs are connected with those of the other nodes. NatronRenderer has no Viewers (app.createNode() returns
// None): the lines that use it are under "if <viewer> is not None:".
static void
exportViewerCreation(int indentLevel,
                     const QString& groupName,
                     const std::string& scriptName,
                     const std::string& pluginID,
                     int majorVersion,
                     QTextStream& ts)
{
    // named when it is created: without a GUI, App.createNode() keeps it and returns None (#2241)
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("# Viewer ") + ESC(scriptName) );
    WRITE_INDENT(indentLevel); WRITE_STRING( groupName + QString::fromUtf8( scriptName.c_str() ) + QString::fromUtf8(" = app.createNode(") + ESC(pluginID) +
                                             QString::fromUtf8(", ") + NUM_INT(majorVersion) + QString::fromUtf8(", ") + groupName +
                                             QString::fromUtf8(", {\"" kCreateNodeArgsPropNodeInitialName "\": " NATRON_ENGINE_PYTHON_MODULE_NAME ".StringNodeCreationProperty(") +
                                             ESC(scriptName) + QString::fromUtf8(")})") );
    WRITE_STATIC_LINE("");
}

// The position and the inputs (by index: the script-names of nodes of the group) of a Viewer created by
// exportViewerCreation(), once the nodes of its group are created: set on the Viewer, or without a GUI, on the
// Viewer that its group keeps (Group.setViewerWithoutGui(), #2241). Returns whether it wrote them.
static bool
exportViewerSettings(int indentLevel,
                     const QString& groupName,
                     const std::string& scriptName,
                     const std::map<int, std::string>& inputs,
                     const QPointF* position,
                     QTextStream& ts)
{
    if ( inputs.empty() && !position ) {
        return false;
    }
    const QString viewerName = groupName + QString::fromUtf8( scriptName.c_str() );
    QString positionArgs;
    if (position) {
        positionArgs = QString::fromUtf8(", ") + NUM_VALUE( position->x() ) + QString::fromUtf8(", ") + NUM_VALUE( position->y() );
    }
    QString inputsDict = QString::fromUtf8("{");
    for (std::map<int, std::string>::const_iterator it = inputs.begin(); it != inputs.end(); ++it) {
        if ( it != inputs.begin() ) {
            inputsDict += QString::fromUtf8(", ");
        }
        inputsDict += NUM_INT(it->first) + QString::fromUtf8(": ") + ESC(it->second);
    }
    inputsDict += QLatin1Char('}');
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("if ") + viewerName + QString::fromUtf8(" is not None:") );
    if (position) {
        WRITE_INDENT(indentLevel + 1); WRITE_STRING( viewerName + QString::fromUtf8(".setPosition(") + NUM_VALUE( position->x() ) + QString::fromUtf8(", ") +
                                                     NUM_VALUE( position->y() ) + QString::fromUtf8(")") );
    }
    for (std::map<int, std::string>::const_iterator it = inputs.begin(); it != inputs.end(); ++it) {
        WRITE_INDENT(indentLevel + 1); WRITE_STRING( viewerName + QString::fromUtf8(".connectInput(") + NUM_INT(it->first) + QString::fromUtf8(", ") +
                                                     groupName + QString::fromUtf8( it->second.c_str() ) + QString::fromUtf8(")") );
    }
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("else:");
    WRITE_INDENT(indentLevel + 1); WRITE_STRING( groupName + QString::fromUtf8(".setViewerWithoutGui(") + ESC(scriptName) + QString::fromUtf8(", ") + inputsDict +
                                                 positionArgs + QString::fromUtf8(")") );

    return true;
}

// The call that makes the Group of the PyPlug node node its PyPlug again, of its version: with the file name of its
// script, which the load looks for in the PyPlug search paths (NodeCollectionSerialization::findPyPlugScript()), not
// its path on this computer. A script that the load would not find at all from its file name (a PyPlug that is not
// installed here, whose node keeps the module that its project saved) is written as the node has it, as an .ntp file
// saves it (#3036).
static QString
savedGroupPyPlugCall(const NodePtr& node)
{
    const std::string& module = node->getPluginPythonModule();
    QString script = NodeCollectionSerialization::pyPlugFileName( QString::fromUtf8( module.c_str() ) );
    if ( NodeCollectionSerialization::findPyPlugScript( script.toStdString() ).isEmpty() ) {
        script = QString::fromUtf8( module.c_str() );
    }

    return QString::fromUtf8(".setSavedGroupPyPlug(") + ESC( node->getPluginID() ) + QString::fromUtf8(", ") + NUM_INT( node->getMajorVersion() ) +
           QString::fromUtf8(", ") + ESC(script) + QLatin1Char(')');
}

// After savedGroupPyPlugCall(), the call that hides the lock of the graph of the PyPlug node node, as its script did
// (Effect.setSubGraphEditable()), or an empty string if its graph can be edited (#3006)
static QString
subGraphLockCall(const NodePtr& node)
{
    const NodeGroup* group = node->isEffectGroup();

    return ( group && !group->isSubGraphEditable() ) ? QString::fromUtf8(".setSubGraphEditable(False)") : QString();
}

// The links of the nodes of a script, which it writes after all the nodes of top (the group that the script or a
// PyPlug function creates) exist, the nodes named from there (linkNodeName()): a link to a node that the script
// creates later, e.g. a Roto node, which comes after the other nodes, or to a node in another Group, works
struct ExportedLinks
{
    const NodeCollection* top;
    QString text;
    QTextStream ts;

    explicit ExportedLinks(const NodeCollection* topCollection)
        : top(topCollection)
        , ts(&text)
    {
    }
};

// The links of nodes, the nodes of a group (see ExportedLinks): the clones and the links of their parameters
static void
exportNodesLinks(int indentLevel,
                 const NodeCollection* top,
                 const NodesList& nodes,
                 QTextStream& ts)
{
    bool hasExported = false;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isEffectViewer() ) {
            continue; // no settings (see exportGroupInternal())
        }
        // A clone (MasterNode in the .ntp), of a node of the same group, which the script names: a clone of a node
        // elsewhere keeps the links of its parameters only (#2016)
        NodePtr cloneOriginal = (*it)->getMasterNode();
        if ( cloneOriginal &&
             ( ( cloneOriginal->getGroup() != (*it)->getGroup() ) ||
               ( std::find( nodes.begin(), nodes.end(), cloneOriginal ) == nodes.end() ) ) ) {
            cloneOriginal.reset();
        }
        if (cloneOriginal) {
            WRITE_INDENT(indentLevel); WRITE_STRING( linkNodeName(top, *it) + QString::fromUtf8(".setCloneOf(") + linkNodeName(top, cloneOriginal) + QLatin1Char(')') );
            hasExported = true;
        }
        if ( exportKnobLinks(indentLevel, top, *it, ts, cloneOriginal) ) {
            hasExported = true;
        }
    }
    if (hasExported) {
        WRITE_STATIC_LINE("");
    }
}

static void exportGroupInternal(int indentLevel, const NodeCollection* collection, int depth,
                                bool exportViewers, QTextStream& ts, bool functionBody = false, ExportedLinks* links = nullptr);

// The function that creates the Group of the PyPlug node node (see PyPlugFunctions), whose group is group: the one
// of its body (its user parameters, with their defaults, its nodes and their links, as written for the Group of Export
// as PyPlug), which the script defines the first time a node has that body. An empty name if node is written without
// it: a link in it names a node outside it.
static QString
pyPlugFunction(const NodePtr& node,
               const NodeGroup* group,
               bool exportViewers)
{
    PyPlugFunctions& functions = *gPyPlugFunctions;
    const PyPlugFunctions::Key key( node->getPluginID(), static_cast<int>( node->getMajorVersion() ) );
    // what writing the body changes, restored if the script doesn't define it
    const std::size_t exportedBytes = gExportedBytes;
    const std::size_t nFunctions = functions.functions.size();

    QString body;
    bool escapes = false;
    {
        QTextStream bts(&body);
        functions.roots.push_back(node);
        const bool outerEscapes = functions.escapes;
        functions.escapes = false;
        exportGroupInternal(1, group, 0, exportViewers, bts, true);
        bts.flush();
        escapes = functions.escapes;
        functions.escapes = outerEscapes;
        functions.roots.pop_back();
    }
    if (escapes) {
        // written without its function: its graph is written again, with the functions of the PyPlugs in it, which
        // the script defines then
        gExportedBytes = exportedBytes;
        for (std::size_t i = nFunctions; i < functions.functions.size(); ++i) {
            const PyPlugFunctions::Function& f = functions.functions[i];
            functions.byBody[f.key].remove(f.body);
            functions.usedNames.erase(f.name);
        }
        functions.functions.resize(nFunctions);

        return QString();
    }
    QHash<QString, std::size_t>& bodies = functions.byBody[key];
    QHash<QString, std::size_t>::const_iterator found = bodies.constFind(body);
    if ( found != bodies.constEnd() ) {
        // defined once
        gExportedBytes = exportedBytes;

        return functions.functions[found.value()].name;
    }
    // a valid Python name, which depends only on the PyPlug and its version, unless another PyPlug, or another body of
    // the same one, has it
    QString base = QString::fromUtf8("_natronPyPlug_") + QString::fromUtf8( key.first.c_str() ) + QString::fromUtf8("_v") + NUM_INT(key.second);
    for (int i = 0; i < base.size(); ++i) {
        const QChar c = base[i];
        if ( !( ( (c >= QLatin1Char('a')) && (c <= QLatin1Char('z')) ) || ( (c >= QLatin1Char('A')) && (c <= QLatin1Char('Z')) ) ||
                ( (c >= QLatin1Char('0')) && (c <= QLatin1Char('9')) ) ) ) {
            base[i] = QLatin1Char('_');
        }
    }
    QString functionName = base;
    for (int i = 2; functions.usedNames.count(functionName); ++i) {
        functionName = base + QLatin1Char('_') + NUM_INT(i);
    }
    functions.usedNames.insert(functionName);
    bodies.insert( body, functions.functions.size() );
    functions.functions.push_back( PyPlugFunctions::Function { key, functionName, body } );

    return functionName;
} // pyPlugFunction

// exportViewers: false for a PyPlug, true for a project (see Project::exportToPython()). functionBody: the body of the
// function of a PyPlug (see pyPlugFunction()), whose argument group is the Group node of collection: its user
// parameters without their values, and not its own links, which each node sets. links: the links of the script,
// written at its end (see ExportedLinks), or none for the top level, which writes them.
static void
exportGroupInternal(int indentLevel,
                    const NodeCollection* collection,
                    int depth,
                    bool exportViewers,
                    QTextStream& ts,
                    bool functionBody,
                    ExportedLinks* links)
{
    assert(collection);
    if (!collection) {
        throw std::logic_error(__func__);
    }
    ExportedLinks ownLinks(collection);
    if (!links) {
        links = &ownLinks;
    }
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Create all nodes in the group");
    WRITE_STATIC_LINE("");

    const NodeGroup* isGroup = dynamic_cast<const NodeGroup*>(collection);
    NodePtr groupNode;
    if (isGroup) {
        groupNode = isGroup->getNode();
    }

    // The variables of the script: group for the group of the top level (depth 0), group<depth> for a Group inside it,
    // and <that name><script name> for their nodes. A script name never starts with a digit (makeNameScriptFriendly()),
    // so the variable of a node (groupgroup for a node named group, group1T for T inside a Group) is never that of
    // another level, or of a node of another level.
    const QString groupName = (depth == 0) ? QString::fromUtf8("group") : QString::fromUtf8("group") + NUM_INT(depth);

    // The group of a PyPlug (the top level, which the script doesn't create). A Group inside it, or in a project,
    // had its parameters exported with the nodes of its parent group: exporting them again created its user
    // parameters and the tracks of a Tracker (a NodeGroup) twice.
    if (functionBody) {
        // its user parameters, with their defaults: each node sets its values
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Create the user parameters of the group node");
        WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("lastNode = ") + groupName);
        exportAllNodeKnobs(indentLevel, groupNode, ts, eExportedNodeKnobsUserDefinitions, exportViewers);
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del lastNode");
        WRITE_STATIC_LINE("");
    } else if ( isGroup && (depth == 0) ) {
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Create the parameters of the group node the same way we did for all internal nodes");
        WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("lastNode = ") + groupName);
        double r, g, b;
        bool hasColor = groupNode->getColor(&r, &g, &b);
        if (hasColor) {
            // TODO: we could check if the color was actually changed from the default (NodeGui::getColorFromGrouping())

            // as the .ntp keeps it: a float (#2008)
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setColor(") + NUM_COLOR(r) + QString::fromUtf8(", ") + NUM_COLOR(g) + QString::fromUtf8(", ") + NUM_COLOR(b) +  QString::fromUtf8(")") );
        }
        exportAllNodeKnobs(indentLevel, groupNode, ts, eExportedNodeKnobsAll, exportViewers);
        WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del lastNode");
        WRITE_STATIC_LINE("");
    }


    NodesList nodes = collection->getNodes();
    NodesList exportedNodes;

    ///Re-order nodes so we're sure Roto nodes get exported in the end since they may depend on Trackers
    NodesList rotos;
    NodesList newNodes;
    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isRotoPaintingNode() || (*it)->isRotoNode() ) {
            rotos.push_back(*it);
        } else {
            newNodes.push_back(*it);
        }
    }
    newNodes.insert( newNodes.end(), rotos.begin(), rotos.end() );

    for (NodesList::iterator it = newNodes.begin(); it != newNodes.end(); ++it) {
        ///Don't create viewer while exporting a PyPlug
        ViewerInstance* isViewer = (*it)->isEffectViewer();
        if (isViewer && !exportViewers) {
            continue;
        }
        // the internal nodes of other nodes (e.g. the decoder of a Read) are created by them, as for an .ntp file
        // (NodeCollectionSerialization::initialize())
        if ( !(*it)->isActivated() || !(*it)->isPartOfProject() ) {
            continue;
        }
        if ( const PlaceholderNode * placeholder = dynamic_cast<const PlaceholderNode * >( (*it)->getEffectInstance().get() ) ) {
            // its parameters are those of a plug-in that this Natron doesn't have, which a script can't set
            throw std::runtime_error( QCoreApplication::translate("NodeCollection", "%1 is a placeholder for the missing plug-in %2: it can only be saved in a .%3 project, which keeps its parameters.")
                                      .arg( QString::fromUtf8( (*it)->getFullyQualifiedName().c_str() ),
                                            QString::fromUtf8( placeholder->getMissingPluginID().c_str() ),
                                            QString::fromUtf8(NATRON_PROJECT_FILE_EXT) ).toStdString() );
        }

        exportedNodes.push_back(*it);

        ///Let the parent of the multi-instance node create the children
        if ( (*it)->getParentMultiInstance() ) {
            continue;
        }

        if (isViewer) {
            exportViewerCreation(indentLevel, groupName, (*it)->getScriptName_mt_safe(), (*it)->getPluginID(), (*it)->getMajorVersion(), ts);
            continue;
        }

        // A PyPlug node, whether its installed script made it or a project or a copy loaded it from its saved Group,
        // is written as a Group with its parameters and nodes, made that PyPlug once they are created (see below), as
        // an .ntp saves it: the script renders as saved, whatever version of the PyPlug is installed, or none (#2950,
        // #2991). Its Group is made by the function of its PyPlug, version and graph, written once.
        const bool isPyPlugGroup = (*it)->isPyPlug() && (*it)->isEffectGroup();
        NodeGroup* isGrp = (*it)->isEffectGroup();
        // the function that creates its Group, unless a link in it names a node outside it (see pyPlugFunction()):
        // before anything of the node is written, as its body is written apart
        const QString function = (isPyPlugGroup && gPyPlugFunctions) ? pyPlugFunction(*it, isGrp, exportViewers) : QString();
        QString nodeName = QString::fromUtf8( isPyPlugGroup ? PLUGINID_NATRON_GROUP : (*it)->getPluginID().c_str() );
        const int nodeMajor = isPyPlugGroup ? -1 : (*it)->getMajorVersion();

        // A Read (Write) creates its decoder (encoder) when it is created: give it its file and its decoder
        // (encoder), with the version of the decoder (encoder), as the .ntp loader does
        // (ReadNode::onKnobsAboutToBeLoaded()). Set later, while the script runs, they would not create it (no knob
        // changes are handled then, see EffectInstance::onKnobValueChanged()), and the node would render nothing; and
        // the version, which a value set later doesn't change (it follows the decoder), would be the newest one
        // installed instead of the saved one (#1681).
        QString createProperties;
        {
            const char* pluginIDKnobName = 0;
            const char* versionKnobName = 0;
            if ( (*it)->getPluginID() == PLUGINID_NATRON_READ ) {
                pluginIDKnobName = kNatronReadNodeParamDecodingPluginID;
                versionKnobName = kNatronReadNodeParamDecodingPluginVersion;
            } else if ( (*it)->getPluginID() == PLUGINID_NATRON_WRITE ) {
                pluginIDKnobName = kNatronWriteNodeParamEncodingPluginID;
                versionKnobName = kNatronWriteNodeParamEncodingPluginVersion;
            }
            KnobStringBase* pluginIDKnob = pluginIDKnobName ? dynamic_cast<KnobStringBase*>( (*it)->getKnobByName(pluginIDKnobName).get() ) : 0;
            KnobStringBase* fileKnob = pluginIDKnobName ? dynamic_cast<KnobStringBase*>( (*it)->getKnobByName(kOfxImageEffectFileParamName).get() ) : 0;
            KnobInt* versionKnob = versionKnobName ? dynamic_cast<KnobInt*>( (*it)->getKnobByName(versionKnobName).get() ) : 0;
            if (pluginIDKnob && fileKnob) {
                // the file as the script sets it (exportKnobValues())
                std::string file = fileKnob->getValueWithQueuedSets(0);
                if (gSavedPathFolders) {
                    file = filePathToSave(*gSavedPathFolders, file);
                }
                // the version, if it is known (-1: the decoder is the newest, see setPluginVersionKnob())
                const bool hasVersion = versionKnob && (versionKnob->getDimension() == 2) && (versionKnob->getValue(0) >= 0);
                const QString prop = QString::fromUtf8(NATRON_ENGINE_PYTHON_MODULE_NAME ".StringNodeCreationProperty(");
                createProperties = QString::fromUtf8(", {\"" kCreateNodeArgsPropNodeInitialParamValues "\": ") + prop + QString::fromUtf8("[") +
                                   ESC( std::string(pluginIDKnobName) ) + QString::fromUtf8(", ") + ESC( std::string(kOfxImageEffectFileParamName) ) +
                                   ( hasVersion ? QString::fromUtf8(", ") + ESC( std::string(versionKnobName) ) : QString() ) + QString::fromUtf8("]), ") +
                                   ESC( QString::fromUtf8(kCreateNodeArgsPropParamValue "_") + QString::fromUtf8(pluginIDKnobName) ) + QString::fromUtf8(": ") +
                                   prop + ESC( pluginIDKnob->getValue() ) + QString::fromUtf8("), ") +
                                   ESC( QString::fromUtf8(kCreateNodeArgsPropParamValue "_" kOfxImageEffectFileParamName) ) + QString::fromUtf8(": ") +
                                   prop + ESC(file) + QString::fromUtf8(")");
                if (hasVersion) {
                    createProperties += QString::fromUtf8(", ") + ESC( QString::fromUtf8(kCreateNodeArgsPropParamValue "_") + QString::fromUtf8(versionKnobName) ) +
                                        QString::fromUtf8(": " NATRON_ENGINE_PYTHON_MODULE_NAME ".IntNodeCreationProperty([") + NUM_INT( versionKnob->getValue(0) ) +
                                        QString::fromUtf8(", ") + NUM_INT( versionKnob->getValue(1) ) + QString::fromUtf8("])");
                }
                createProperties += QString::fromUtf8("}");
            }
        }

        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("# Start of node ") + ESC( (*it)->getScriptName_mt_safe() ) );
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode = app.createNode(") + ESC(nodeName) + QString::fromUtf8(", ") +
                                                 NUM_INT(nodeMajor) + QString::fromUtf8(", ") + groupName +
                                                 createProperties + QString::fromUtf8(")") );
        if ( !dynamic_cast<GroupOutput * >( (*it)->getEffectInstance().get() ) ) {
            // Do not set script name of Output nodes:
            // it triggers an exception in Node::setScriptName()
            // see https://github.com/MrKepzie/Natron/issues/1452
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setScriptName(") + ESC( (*it)->getScriptName_mt_safe() ) + QString::fromUtf8(")") );
        }
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setLabel(") + ESC( (*it)->getLabel_mt_safe() ) + QString::fromUtf8(")") );
        // Without a GUI (NatronRenderer), a node has a position, size or colour only if its project file or a
        // script gave it one (see Node::getGuiDataWithoutGui()): don't write zeros (black nodes)
        if ( (*it)->hasGuiData() ) {
            double x, y;
            (*it)->getPosition(&x, &y);
            double w, h;
            (*it)->getSize(&w, &h);
            // exactly, as the .ntp keeps them (#2008)
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setPosition(") + NUM_VALUE(x) + QString::fromUtf8(", ") + NUM_VALUE(y) + QString::fromUtf8(")") );
            // without a GUI, a node that was only given a position has no size
            if ( (w > 0) && (h > 0) ) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setSize(") + NUM_VALUE(w) + QString::fromUtf8(", ") + NUM_VALUE(h) + QString::fromUtf8(")") );
            }
        }
        double r, g, b;
        if ( (*it)->getColor(&r, &g, &b) ) {
            // as the .ntp keeps it: a float (#2008)
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setColor(") + NUM_COLOR(r) + QString::fromUtf8(", ") + NUM_COLOR(g) + QString::fromUtf8(", ") + NUM_COLOR(b) +  QString::fromUtf8(")") );
        }

        std::list<ImagePlaneDesc> userComps;
        (*it)->getUserCreatedComponents(&userComps);
        for (std::list<ImagePlaneDesc>::iterator it2 = userComps.begin(); it2 != userComps.end(); ++it2) {
            const std::vector<std::string>& channels = it2->getChannels();
            QString compStr = QString::fromUtf8("[");
            for (std::size_t i = 0; i < channels.size(); ++i) {
                compStr.append( ESC(channels[i]) );
                if ( i < (channels.size() - 1) ) {
                    compStr.push_back( QLatin1Char(',') );
                }
            }
            compStr.push_back( QLatin1Char(']') );
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.addUserPlane(") + ESC( it2->getPlaneLabel() ) + QString::fromUtf8(", ") + compStr +  QString::fromUtf8(")") );
        }

        QString nodeNameInScript = groupName + QString::fromUtf8( (*it)->getScriptName_mt_safe().c_str() );
        WRITE_INDENT(indentLevel); WRITE_STRING( nodeNameInScript + QString::fromUtf8(" = lastNode") );
        WRITE_STATIC_LINE("");
        {
            // a Group converted from a PyPlug: the PyPlug it was, as the .ntp saves it (NodeSerialization); a PyPlug
            // node gets its PyPlug once its nodes are created (see below)
            const std::string pyPlugID = ( (*it)->isEffectGroup() && !isPyPlugGroup ) ? (*it)->getPyPlugID() : std::string();
            if ( !pyPlugID.empty() ) {
                const std::string groupingStr = (*it)->getPyPlugGroupingString();
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setConvertedPyPlugInfo(") + ESC(pyPlugID) + QString::fromUtf8(", ") +
                                                         NUM_INT( (*it)->getPyPlugMajorVersion() ) + QString::fromUtf8(", ") + ESC( (*it)->getPyPlugLabel() ) +
                                                         QString::fromUtf8(", ") + ESC(groupingStr) + QString::fromUtf8(", ") + ESC( (*it)->getPyPlugDescription() ) +
                                                         QString::fromUtf8(", ") + ESC( pyPlugIconToSave( pyPlugID, (*it)->getPyPlugMajorVersion(), (*it)->getPyPlugIconFilePath() ) ) + QLatin1Char(')') );
            }
            if ( function.isEmpty() ) {
                exportAllNodeKnobs(indentLevel, *it, ts, eExportedNodeKnobsAll, exportViewers);
            } else {
                // its Group, by its function, then its own values, and its PyPlug
                exportAllNodeKnobs(indentLevel, *it, ts, eExportedNodeKnobsPluginValues, exportViewers);
                WRITE_INDENT(indentLevel); WRITE_STRING( function + QString::fromUtf8("(app, lastNode)") );
                exportUserKnobValues(indentLevel, *it, ts);
                if ( gPyPlugFunctions->roots.empty() ) {
                    // (in the function of another PyPlug, left to the nodes of that one)
                    exportSublabelsFromLinks(indentLevel, *isGrp, std::string(), ts, exportViewers);
                }
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode") + savedGroupPyPlugCall(*it) );
                const QString lockCall = subGraphLockCall(*it);
                if ( !lockCall.isEmpty() ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode") + lockCall );
                }
            }
        }
        WRITE_INDENT(indentLevel); WRITE_STRING("del lastNode");
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("# End of node ") + ESC( (*it)->getScriptName_mt_safe() ) );
        WRITE_STATIC_LINE("");

        std::list<NodePtr> children;
        (*it)->getChildrenMultiInstance(&children);
        if ( !children.empty() ) {
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Create children if the node is a multi-instance such as a tracker");
            for (std::list<NodePtr> ::iterator it2 = children.begin(); it2 != children.end(); ++it2) {
                if ( (*it2)->isActivated() ) {
                    // as NodeCollectionSerialization::restoreFromSerialization() (there is no Effect.createChild())
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode = app.createNode(") + ESC( (*it2)->getPluginID() ) + QString::fromUtf8(", ") +
                                                             NUM_INT( (*it2)->getMajorVersion() ) + QString::fromUtf8(", ") + groupName +
                                                             QString::fromUtf8(", {\"" kCreateNodeArgsPropMultiInstanceParentName "\": " NATRON_ENGINE_PYTHON_MODULE_NAME ".StringNodeCreationProperty(") +
                                                             ESC( (*it)->getScriptName_mt_safe() ) + QString::fromUtf8(")})") );
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setScriptName(") + ESC( (*it2)->getScriptName_mt_safe() ) + QString::fromUtf8(")") );
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("lastNode.setLabel(") + ESC( (*it2)->getLabel_mt_safe() ) + QString::fromUtf8(")") );
                    exportAllNodeKnobs(indentLevel, *it2, ts, eExportedNodeKnobsAll, exportViewers);
                    // the name that the links below use (exportKnobLinks())
                    WRITE_INDENT(indentLevel); WRITE_STRING( groupName + QString::fromUtf8( (*it2)->getScriptName_mt_safe().c_str() ) + QString::fromUtf8(" = lastNode") );
                    WRITE_INDENT(indentLevel); WRITE_STRING("del lastNode");
                }
            }
            WRITE_STATIC_LINE("");
        }

        if ( isGrp && function.isEmpty() ) {
            WRITE_INDENT(indentLevel); WRITE_STRING(QString::fromUtf8("group") + NUM_INT(depth + 1) + QString::fromUtf8(" = ") + nodeNameInScript);
            exportGroupInternal(indentLevel, isGrp, depth + 1, exportViewers, ts, false, links);
            if (isPyPlugGroup) {
                WRITE_INDENT(indentLevel); WRITE_STRING( nodeNameInScript + savedGroupPyPlugCall(*it) );
                const QString lockCall = subGraphLockCall(*it);
                if ( !lockCall.isEmpty() ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING(nodeNameInScript + lockCall);
                }
            }
            WRITE_STATIC_LINE("");
        }
    }

    // In background mode, the Viewers of the project file that the group keeps without creating them
    // (NodeCollection::addViewerWithoutGui()), written as above, so that the GUI creates them when it opens the
    // script (#2007)
    const std::list<NodeSerializationPtr> viewersWithoutGui = exportViewers ? collection->getViewersWithoutGui() : std::list<NodeSerializationPtr>();
    std::map<std::string, NodeGuiSerializationPtr> viewersWithoutGuiData; // by script name
    if ( !viewersWithoutGui.empty() ) {
        const std::list<NodeGuiSerializationPtr> data = collection->getViewersWithoutGuiData();
        for (std::list<NodeGuiSerializationPtr>::const_iterator it = data.begin(); it != data.end(); ++it) {
            const std::string& name = (*it)->getFullySpecifiedName();
            const std::size_t dot = name.rfind('.');
            viewersWithoutGuiData[(dot == std::string::npos) ? name : name.substr(dot + 1)] = *it;
        }
    }
    for (std::list<NodeSerializationPtr>::const_iterator it = viewersWithoutGui.begin(); it != viewersWithoutGui.end(); ++it) {
        // the ID of the Viewer, whatever the file has (e.g. "Viewer" in the files of Natron 0.9, see
        // NodeCollectionSerialization::restoreFromSerialization())
        exportViewerCreation(indentLevel, groupName, (*it)->getNodeScriptName(), PLUGINID_NATRON_VIEWER, (*it)->getPluginMajorVersion(), ts);
    }


    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Now that all nodes are created we can connect them together, restore expressions");
    bool hasConnected = false;
    for (NodesList::iterator it = exportedNodes.begin(); it != exportedNodes.end(); ++it) {
        QString nodeQualifiedName( groupName + QString::fromUtf8( (*it)->getScriptName_mt_safe().c_str() ) );

        // a Viewer is None in NatronRenderer: see below
        if ( !(*it)->getParentMultiInstance() && !(*it)->isEffectViewer() ) {
            for (int i = 0; i < (*it)->getNInputs(); ++i) {
                NodePtr inputNode = (*it)->getRealGuiInput(i);
                if (inputNode) {
                    hasConnected = true;
                    QString inputQualifiedName( groupName  + QString::fromUtf8( inputNode->getScriptName_mt_safe().c_str() ) );
                    WRITE_INDENT(indentLevel); WRITE_STRING( nodeQualifiedName + QString::fromUtf8(".connectInput(") + NUM_INT(i) +
                                                             QString::fromUtf8(", ") + inputQualifiedName + QString::fromUtf8(")") );
                }
            }
            exportMaskCheckboxes(indentLevel, *it, nodeQualifiedName, ts);
        }
    }
    // The Viewers: their positions, which a node with GUI data has (it has a colour), and their inputs
    for (NodesList::iterator it = exportedNodes.begin(); it != exportedNodes.end(); ++it) {
        if ( !(*it)->isEffectViewer() ) {
            continue;
        }
        double r, g, b;
        QPointF position;
        const bool hasPosition = (*it)->getColor(&r, &g, &b);
        if (hasPosition) {
            double x, y;
            (*it)->getPosition(&x, &y);
            position = QPointF(x, y);
        }
        std::map<int, std::string> inputs;
        for (int i = 0; i < (*it)->getNInputs(); ++i) {
            NodePtr inputNode = (*it)->getRealGuiInput(i);
            if (inputNode) {
                inputs[i] = inputNode->getScriptName_mt_safe();
            }
        }
        if ( exportViewerSettings(indentLevel, groupName, (*it)->getScriptName_mt_safe(), inputs, hasPosition ? &position : nullptr, ts) ) {
            hasConnected = true;
        }
    }
    // The inputs of the Viewers kept without GUI: by input label, the number of the input from 1
    // (ViewerInstance::getInputLabel(), also for the files of Natron 1: see addViewerWithoutGui()), and only the
    // nodes that the script names (not the children of a multi-instance node, which their parent creates)
    std::set<std::string> exportedNames;
    for (NodesList::const_iterator it = exportedNodes.begin(); it != exportedNodes.end(); ++it) {
        if ( !(*it)->getParentMultiInstance() ) {
            exportedNames.insert( (*it)->getScriptName_mt_safe() );
        }
    }
    for (std::list<NodeSerializationPtr>::const_iterator it = viewersWithoutGui.begin(); it != viewersWithoutGui.end(); ++it) {
        std::map<int, std::string> inputs; // by index
        const std::map<std::string, std::string>& namedInputs = (*it)->getInputs();
        for (std::map<std::string, std::string>::const_iterator input = namedInputs.begin(); input != namedInputs.end(); ++input) {
            bool isNumber = false;
            const int inputNumber = QString::fromUtf8( input->first.c_str() ).toInt(&isNumber);
            if ( isNumber && (inputNumber >= 1) ) {
                inputs[inputNumber - 1] = input->second;
            }
        }
        for (std::map<int, std::string>::iterator input = inputs.begin(); input != inputs.end();) {
            if ( exportedNames.count(input->second) ) {
                ++input;
            } else {
                input = inputs.erase(input);
            }
        }
        const std::string& scriptName = (*it)->getNodeScriptName();
        std::map<std::string, NodeGuiSerializationPtr>::const_iterator data = viewersWithoutGuiData.find(scriptName);
        const QPointF position = ( data != viewersWithoutGuiData.end() ) ? QPointF( data->second->getX(), data->second->getY() ) : QPointF();
        if ( exportViewerSettings(indentLevel, groupName, scriptName, inputs, ( data != viewersWithoutGuiData.end() ) ? &position : nullptr, ts) ) {
            hasConnected = true;
        }
    }
    if (hasConnected) {
        WRITE_STATIC_LINE("");
    }

    exportNodesLinks(indentLevel, links->top, exportedNodes, links->ts);
    if (links == &ownLinks) {
        // the links of the exported Group of Export as PyPlug, then all the links, now that all the nodes exist. A
        // function body doesn't write the links of its Group node: the level that creates each node of that PyPlug
        // writes them, with the links of its other nodes (exportNodesLinks() above).
        if (isGroup && !functionBody) {
            exportKnobLinks(indentLevel, links->top, groupNode, links->ts);
        }
        links->ts.flush();
        ts << links->text;
    }
} // exportGroupInternal

// Writes a script with write() (main thread), which defines the functions of its PyPlugs (see PyPlugFunctions) with
// the code that it appends to definitions, at the top level of the script.
static void
exportWithPyPlugFunctions(const std::function<void (QTextStream&)>& write,
                          QString& script,
                          QString& definitions)
{
    PyPlugFunctions functions;
    struct Scope
    {
        explicit Scope(PyPlugFunctions* f)
        {
            gPyPlugFunctions = f;
        }

        ~Scope()
        {
            gPyPlugFunctions = 0;
        }
    } scope(&functions);

    gExportedBytes = 0;
    script.clear();
    {
        QTextStream ts(&script);
        write(ts);
    }

    QTextStream ts(&definitions);
    for (const PyPlugFunctions::Function& f : functions.functions) {
        WRITE_STRING( QString::fromUtf8("def ") + f.name + QString::fromUtf8("(app, group):") );
        WRITE_INDENT(1); WRITE_STRING( ESC( QString::fromUtf8("Creates the user parameters and the nodes of a node of the PyPlug %1, version %2, in its Group group.")
                                            .arg( QString::fromUtf8( f.key.first.c_str() ) ).arg(f.key.second) ) );
        ts << f.body;
        WRITE_STATIC_LINE("");
        WRITE_STATIC_LINE("");
    }
} // exportWithPyPlugFunctions

// The script of NodeCollection::exportGroupToPython(), without the functions of its PyPlugs
static void
exportGroupToPythonScript(const NodeCollection* collection,
                          const QString& pluginID,
                          const QString& pluginLabel,
                          const QString& pluginDescription,
                          const QString& pluginIconPath,
                          const QString& pluginGrouping,
                          int version,
                          const QString& moduleName,
                          QTextStream& ts)
{
    // named after the file, so that a version written next to another one has its own (PyPlugExportTarget)
    QString extModule( moduleName.isEmpty() ? pluginLabel : moduleName );

    extModule.append( QString::fromUtf8("Ext") );

    // coding must be set in first or second line, see https://www.python.org/dev/peps/pep-0263/
    WRITE_STATIC_LINE("# -*- coding: utf-8 -*-");
    WRITE_STATIC_LINE("# DO NOT EDIT THIS FILE");
    WRITE_STATIC_LINE(NATRON_PYPLUG_MAGIC);
    QString descline = QString( QString::fromUtf8(NATRON_PYPLUG_GENERATED "%1 PyPlug exporter version %2.") ).arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).arg(NATRON_PYPLUG_EXPORTER_VERSION);
    WRITE_STRING(descline);
    WRITE_STATIC_LINE("");
    QString handWrittenStr = QString::fromUtf8("# Hand-written code should be added in a separate file named %1.py").arg(extModule);
    WRITE_STRING(handWrittenStr);
    // The documentation of this Natron version (#1272), or the one it uses until it has its own
    QString docLine = QString::fromUtf8("# See " NATRON_DOCUMENTATION_ONLINE "/devel/pyplug-writing.html#pyplugwriting-ext");
    WRITE_STRING(docLine);
    WRITE_STATIC_LINE("# Note that Viewers are never exported");
    WRITE_STATIC_LINE("");
    WRITE_STATIC_LINE("import " NATRON_ENGINE_PYTHON_MODULE_NAME);
    WRITE_STATIC_LINE("import sys");
    WRITE_STATIC_LINE("");
    WRITE_STATIC_LINE("# Try to import the extensions file where callbacks and hand-written code should be located.");
    WRITE_STATIC_LINE("try:");


    WRITE_INDENT(1); WRITE_STRING( QString::fromUtf8("from ") + extModule + QString::fromUtf8(" import *") );
    WRITE_STRING("except ImportError:");
    WRITE_INDENT(1); WRITE_STRING("pass");
    WRITE_STATIC_LINE("");

    WRITE_STATIC_LINE("def getPluginID():");
    WRITE_INDENT(1); WRITE_STRING( QString::fromUtf8("return ") + ESC(pluginID) );
    WRITE_STATIC_LINE("");

    WRITE_STATIC_LINE("def getLabel():");
    WRITE_INDENT(1); WRITE_STRING( QString::fromUtf8("return ") + ESC(pluginLabel) );
    WRITE_STATIC_LINE("");

    WRITE_STATIC_LINE("def getVersion():");
    WRITE_INDENT(1); WRITE_STRING(QString::fromUtf8("return ") + NUM_INT(version));
    WRITE_STATIC_LINE("");

    if ( !pluginIconPath.isEmpty() ) {
        WRITE_STATIC_LINE("def getIconPath():");
        WRITE_INDENT(1); WRITE_STRING( QString::fromUtf8("return ") + ESC(pluginIconPath) );
        WRITE_STATIC_LINE("");
    }

    WRITE_STATIC_LINE("def getGrouping():");
    WRITE_INDENT(1); WRITE_STRING( QString::fromUtf8("return ") + ESC(pluginGrouping) );
    WRITE_STATIC_LINE("");

    if ( !pluginDescription.isEmpty() ) {
        WRITE_STATIC_LINE("def getPluginDescription():");
        WRITE_INDENT(1); WRITE_STRING( QString::fromUtf8("return ") + ESC(pluginDescription) );
        WRITE_STATIC_LINE("");
    }


    WRITE_STATIC_LINE("def createInstance(app,group):");

    exportGroupInternal(1, collection, 0, false, ts);

    ///Import user hand-written code
    WRITE_INDENT(1); WRITE_STATIC_LINE("try:");
    WRITE_INDENT(2); WRITE_STRING( QString::fromUtf8("extModule = sys.modules[") + ESC(extModule) + QString::fromUtf8("]") );
    WRITE_INDENT(1); WRITE_STATIC_LINE("except KeyError:");
    WRITE_INDENT(2); WRITE_STATIC_LINE("extModule = None");

    QString testAttr = QString::fromUtf8("if extModule is not None and hasattr(extModule ,\"createInstanceExt\") and hasattr(extModule.createInstanceExt,\"__call__\"):");
    WRITE_INDENT(1); WRITE_STRING(testAttr);
    WRITE_INDENT(2); WRITE_STRING("extModule.createInstanceExt(app,group)");
} // exportGroupToPythonScript

void
NodeCollection::exportGroupToPython(const QString& pluginID,
                                    const QString& pluginLabel,
                                    const QString& pluginDescription,
                                    const QString& pluginIconPath,
                                    const QString& pluginGrouping,
                                    int version,
                                    QString& output,
                                    const QString& moduleName)
{
    QString script;
    QString definitions;

    exportWithPyPlugFunctions([&](QTextStream & ts) {
        exportGroupToPythonScript(this, pluginID, pluginLabel, pluginDescription, pluginIconPath, pluginGrouping, version, moduleName, ts);
    }, script, definitions);
    output.append(script);
    if ( !definitions.isEmpty() ) {
        // the functions of the PyPlugs in the graph, at the end
        output.append( QString::fromUtf8("\n\n") );
        output.append(definitions);
    }
} // NodeCollection::exportGroupToPython

// The project settings, as the .ntp loader restores them (see ProjectPrivate::restoreFromSerialization())
static void
exportProjectSettings(int indentLevel,
                      Project* project,
                      QTextStream& ts)
{
    // the folder of the script (Project::exportToPython())
    const std::string projectFolder = gSavedPathFolders ? gSavedPathFolders->projectFolder : std::string();
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# Project settings");
    // first, before any node: the hashes of the nodes include the creation time and the cache ID tag, and their cache
    // keys (exportCacheKeys()) are those of this time and tag (#2004)
    const quint32 tag = gSavedCacheIDTag ? *gSavedCacheIDTag : project->getCacheIDTag();
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("app.setProjectCreationTime(") + QString::number( project->getProjectCreationTime() ) + QString::fromUtf8(", ") + QString::number(tag) + QLatin1Char(')') );

    // the formats that the project format may be, before it is set
    std::list<Format> formats;
    project->getAdditionalFormats(&formats);
    for (std::list<Format>::const_iterator it = formats.begin(); it != formats.end(); ++it) {
        QString spec;
        if ( !it->getName().empty() ) {
            spec = QString::fromUtf8( it->getName().c_str() ) + QLatin1Char(' ');
        }
        spec += NUM_INT( it->width() ) + QLatin1Char('x') + NUM_INT( it->height() ) + QLatin1Char(' ') + NUM_VALUE( it->getPixelAspectRatio() );
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("app.addFormat(") + ESC(spec) + QString::fromUtf8(")") );
    }

    const KnobPathPtr envVars = project->getEnvVarKnob();
    const KnobsVec& knobs = project->getKnobs();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        // What each save stamps (the loader sets the version, as for an .ntp file): no difference between two saves
        // of the same project
        const std::string& name = (*it)->getName();
        if ( !(*it)->getIsPersistent() || (name == kProjectParamSoftwareVersion) || (name == kProjectParamLastSaveDate) ||
             (name == kProjectParamLastAuthor) || (name == kProjectParamFrameRange) ) { // the frame range: after the nodes (see exportToPython())
            continue;
        }
        if (*it == envVars) {
            // The loader sets [Project] (the folder of the file) and [OCIO] (the OCIO configuration of this
            // computer) before running the script, as the .ntp loader does: add the other project paths to them
            // (projectPathsToSave()). The project's own [OCIO], which a session with a built-in configuration (or
            // none) keeps, replaces the empty [OCIO] that such a session gives, as an .ntp load keeps it.
            std::list<std::vector<std::string> > table = projectPathsToSave(*project, projectFolder);
            std::string ownOCIO;
            bool hasOwnOCIO = false;
            for (std::list<std::vector<std::string> >::iterator row = table.begin(); row != table.end(); ++row) {
                if ( (*row)[0] == NATRON_OCIO_ENV_VAR_NAME ) {
                    ownOCIO = (*row)[1];
                    hasOwnOCIO = true;
                    table.erase(row);
                    break;
                }
            }
            if ( !table.empty() || hasOwnOCIO ) {
                WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = app.getProjectParam(") + ESC( envVars->getName() ) + QString::fromUtf8(")") );
                if ( !table.empty() ) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setValue(param.getValue() + ") + ESC( envVars->encodeToKnobTableFormat(table) ) + QString::fromUtf8(")") );
                }
                if (hasOwnOCIO) {
                    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param.setTable([[row[0], ") + ESC(ownOCIO) +
                                                             QString::fromUtf8("] if row[0] == \"" NATRON_OCIO_ENV_VAR_NAME "\" and not row[1] else row for row in param.getTable()])") );
                }
                WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("del param");
            }
            continue;
        }
        if ( ( *it == project->getOcioConfigKnob() ) && ( project->getOcioConfigToSave(projectFolder) != project->getOcioConfigKnob()->getValue() ) ) {
            // the value that the .ntp file saves (Project::getOcioConfigToSave(), not empty when it differs from the
            // parameter's), written as exportKnobValues() writes the value of a project parameter: its value only, not
            // the state that it would write for a copy of the parameter, which has no holder
            WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("param = app.getProjectParam(") + ESC(name) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("if param is not None:");
            WRITE_INDENT(indentLevel + 1); WRITE_STRING( QString::fromUtf8("param.setValue(") + ESC( project->getOcioConfigToSave(projectFolder) ) + QString::fromUtf8(")") );
            WRITE_INDENT(indentLevel + 1); WRITE_STATIC_LINE("del param");
            continue;
        }
        exportKnobValues(indentLevel, *it, QString::fromUtf8("app.getProjectParam(") + ESC( (*it)->getName() ) + QString::fromUtf8(")"), true, ts);
    }
    // The current frame, before the nodes, as the .ntp loader restores it (ProjectPrivate::restoreFromSerialization()):
    // the value of an animated parameter, which the .ntp also saves, is the one at that frame (#2012)
    WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("app.timelineSetTime(") + NUM_INT( project->currentFrame() ) + QLatin1Char(')') );
    WRITE_STATIC_LINE("");
} // exportProjectSettings

// The keys of the images of the nodes in the caches, which a .ntp saves (NodeSerialization): the cache ID and the knobs
// age of each node, and the digest of its values (Node::getCacheKeysValuesDigest()), with which the load keeps that age
// only if the node has the saved values. Last, once every node is made and set, the links included, which change the
// knobs ages, so that reopening the project reuses its cached images (#2004). A node that the script doesn't make (a
// Viewer in NatronRenderer, the internal nodes of other nodes) keeps the keys that it gets. The project creation time
// and cache ID tag, which every node hash includes, are project settings (exportProjectSettings()).
static void
exportCacheKeys(int indentLevel,
                const Project* project,
                QTextStream& ts)
{
    NodesList nodes;
    project->getNodes_recursive(nodes, true);
    // while SOURCE_DATE_EPOCH is set, the age of a node changed in the session, which is random (#1124), is the digest
    // of its values, as the .ntp saves an age made from its contents (NodeSerialization::setKnobsAgesFromContents()):
    // the same project written twice, in two sessions, gives the same script (#3111)
    qint64 sourceDateEpoch;
    const bool reproducible = Project::getSourceDateEpoch(&sourceDateEpoch);
    // and the cache IDs that the project gave with the tag of exportProjectSettings(), as the .ntp file saves them
    const std::string sessionPrefix = project->getCacheIDPrefix();
    const std::string savedPrefix = gSavedCacheIDTag ? Project::cacheIDPrefix(project->getProjectCreationTime(), *gSavedCacheIDTag) : sessionPrefix;
    QStringList keys;
    for (const NodePtr& node : nodes) {
        std::string cacheID = node->getCacheID();
        if ( cacheID.compare(0, sessionPrefix.size(), sessionPrefix) == 0 ) {
            cacheID = savedPrefix + cacheID.substr( sessionPrefix.size() );
        }
        if ( node->isPartOfProject() && !cacheID.empty() ) {
            bool ageIsUniqueToSession;
            const U64 sessionAge = node->getKnobsAge(&ageIsUniqueToSession);
            const U64 valuesDigest = node->getCacheKeysValuesDigest();
            const U64 knobsAge = (reproducible && ageIsUniqueToSession) ? valuesDigest : sessionAge;
            keys.push_back( QString::fromUtf8("(") + ESC( node->getFullyQualifiedName() ) + QString::fromUtf8(", ") + ESC(cacheID) + QString::fromUtf8(", ") +
                            QString::number( static_cast<qulonglong>(knobsAge) ) + QString::fromUtf8(", ") +
                            QString::number( static_cast<qulonglong>(valuesDigest) ) + QString::fromUtf8("),") );
        }
    }
    if ( keys.isEmpty() ) {
        return;
    }
    // by name, not in the order the nodes were made, which a load of the script changes (it makes some nodes last, such
    // as a Roto node that a link reads): two saves of the same project write the same lines
    keys.sort();
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("# The keys of the cached images: the cache ID, the knobs age and the digest of the values of each node");
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("for name, cacheID, knobsAge, valuesDigest in (");
    for (const QString& key : keys) {
        WRITE_INDENT(indentLevel + 1); WRITE_STRING(key);
    }
    WRITE_INDENT(indentLevel); WRITE_STATIC_LINE("):");
    WRITE_INDENT(indentLevel + 1); WRITE_STATIC_LINE("node = app.getNode(name)");
    WRITE_INDENT(indentLevel + 1); WRITE_STATIC_LINE("if node is not None:");
    WRITE_INDENT(indentLevel + 2); WRITE_STATIC_LINE("node.setCacheKeys(cacheID, knobsAge, valuesDigest)");
    // the project settings that nodes read by expressions or links, which no node hash includes
    if ( !project->getNodesReadingKnobs().empty() ) {
        WRITE_INDENT(indentLevel); WRITE_STRING( QString::fromUtf8("app.setProjectSettingsDigest(") +
                                                 QString::number( static_cast<qulonglong>( project->getCacheKeysSettingsDigest() ) ) + QLatin1Char(')') );
    }
}

// The digest of the values that script sets (Node::getCacheKeysValuesDigest(), Project::getCacheKeysSettingsDigest()),
// without the state of the parameters (visible, enabled), which doesn't change the images, and which the plug-ins
// may set again from other values when the project loads, and without the lines that it leaves empty: the
// definition of a parameter followed by its deletion, and the blank lines. A menu written with its option
// (param.set()) has it without the index before it: the load takes the option (KnobChoice::choiceRestorationId()), and
// its index is the one that the plug-in gives it at that time, e.g. after the options of the layers of its inputs,
// which a load appends to the menu until they come
static U64
digestOfValuesScript(const QString& script)
{
    const QStringList scriptLines = script.split( QLatin1Char('\n') );
    QStringList lines;
    // the index of a menu, which param.set() follows
    static const QRegularExpression index( QString::fromUtf8("^param\\.setValue\\(-?[0-9]+(, [0-9]+)?\\)$") );
    for (const QString& line : scriptLines) {
        const QString code = line.trimmed();
        if ( code.isEmpty() || code.startsWith( QString::fromUtf8("param.setVisible(") ) ||
             code.startsWith( QString::fromUtf8("param.setEnabled(") ) ) {
            continue;
        }
        if ( code.startsWith( QString::fromUtf8("param.set(") ) && !lines.isEmpty() && index.match( lines.back() ).hasMatch() ) {
            lines.pop_back();
        }
        if ( ( code == QString::fromUtf8("del param") ) && !lines.isEmpty() &&
             lines.back().startsWith( QString::fromUtf8("param = ") ) && lines.back().contains( QString::fromUtf8(".getParam(") ) ) {
            lines.pop_back();
            continue;
        }
        lines.push_back(code);
    }
    Hash64 hash;
    Hash64_appendQString( &hash, lines.join( QLatin1Char('\n') ) );
    hash.computeHash();

    return hash.value();
}

// Node's member, defined here to use the exporter above. Main thread only (gExportedBytes, gPyPlugFunctions,
// gWritingValuesDigest).
U64
Node::getCacheKeysValuesDigest()
{
    assert( QThread::currentThread() == qApp->thread() );
    // the values as a project script writes them, all of them (a load doesn't mark modified the values that a script
    // sets to their defaults), outside the script being written, if any
    struct Scope
    {
        PyPlugFunctions* const functions = gPyPlugFunctions;
        const std::size_t exportedBytes = gExportedBytes;
        const bool writingValuesDigest = gWritingValuesDigest;
        Scope()
        {
            gPyPlugFunctions = 0;
            gExportedBytes = 0;
            gWritingValuesDigest = true;
        }

        ~Scope()
        {
            gPyPlugFunctions = functions;
            gExportedBytes = exportedBytes;
            gWritingValuesDigest = writingValuesDigest;
        }
    } scope;
    QString script;
    {
        QTextStream ts(&script);
        exportAllNodeKnobs(0, shared_from_this(), ts, eExportedNodeKnobsAll, true, eExportedValuesAll);
        // and the expressions and the links of its parameters, which make its images too, with the nodes that they
        // read by their paths in the application (no top: app.getNode()); for a clone, the links that differ from
        // those that it makes, as the script writes them: only for a clone of a node of its group, which the script
        // makes a clone again (exportNodesLinks()), else all its links. Not which node it is a clone of: its values
        // are those of its original, which make its images
        NodePtr cloneOriginal = getMasterNode();
        if ( cloneOriginal && ( ( cloneOriginal->getGroup() != getGroup() ) || !cloneOriginal->isActivated() ) ) {
            cloneOriginal.reset();
        }
        exportKnobLinks(0, NULL, shared_from_this(), ts, cloneOriginal);
    }

    return digestOfValuesScript(script);
}

// Project's member, defined here to use the exporter above. Main thread only (gExportedBytes, gPyPlugFunctions).
U64
Project::getCacheKeysSettingsDigest() const
{
    assert( QThread::currentThread() == qApp->thread() );
    struct Scope
    {
        PyPlugFunctions* const functions = gPyPlugFunctions;
        const std::size_t exportedBytes = gExportedBytes;
        Scope()
        {
            gPyPlugFunctions = 0;
            gExportedBytes = 0;
        }

        ~Scope()
        {
            gPyPlugFunctions = functions;
            gExportedBytes = exportedBytes;
        }
    } scope;
    // the values of the settings that nodes read (the readers of getNodesReadingKnobs()), all of them, as the script
    // writes them, by name
    QString script;
    {
        QTextStream ts(&script);
        for (const KnobIPtr& knob : getKnobs()) {
            if ( !Node::getNodesReadingKnobs( KnobsVec(1, knob) ).empty() ) {
                exportKnobValues(0, knob, QString::fromUtf8( knob->getName().c_str() ), true, ts, eExportedValuesAll);
            }
        }
    }

    return digestOfValuesScript(script);
}

// The script of Project::exportToPython(), without the functions of its PyPlugs and the call of createProject()
static void
exportProjectScript(Project* project,
                    QTextStream& ts)
{
    // coding must be set in first or second line, see https://www.python.org/dev/peps/pep-0263/
    WRITE_STATIC_LINE("# -*- coding: utf-8 -*-");
    WRITE_STATIC_LINE(NATRON_PROJECT_PYTHON_MAGIC);
    WRITE_STRING( QString::fromUtf8(NATRON_PROJECT_PYTHON_SAVED_BY "%1 %2" NATRON_PROJECT_PYTHON_FORMAT_VERSION "%3).").arg( QString::fromUtf8(NATRON_APPLICATION_NAME), QString::fromUtf8(NATRON_VERSION_STRING) ).arg(NATRON_PROJECT_PYTHON_EXPORTER_VERSION) );
    WRITE_STRING( QString::fromUtf8("# Open it with File > Open, or with %1Renderer or app.loadProject(), as a .%2 project.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME), QString::fromUtf8(NATRON_PROJECT_FILE_EXT) ) );
    WRITE_STATIC_LINE("");
    WRITE_STATIC_LINE("import " NATRON_ENGINE_PYTHON_MODULE_NAME);
    WRITE_STATIC_LINE("");
    WRITE_STATIC_LINE("");
    WRITE_STATIC_LINE("def createProject(app):");
    WRITE_INDENT(1); WRITE_STATIC_LINE("# the nodes of the project are in app, its top-level group");
    WRITE_INDENT(1); WRITE_STATIC_LINE("group = app");
    WRITE_STATIC_LINE("");
    exportProjectSettings(1, project, ts);
    exportGroupInternal(1, project, 0, true, ts);
    // After the nodes, which extend it when they read their file (Node::onFileNameParameterChanged()); the .ntp
    // loader restores it as saved
    const KnobIPtr frameRange = project->getKnobByName(kProjectParamFrameRange);
    if (frameRange) {
        WRITE_INDENT(1); WRITE_STATIC_LINE("# Project frame range");
        exportKnobValues(1, frameRange, QString::fromUtf8("app.getProjectParam(") + ESC( frameRange->getName() ) + QString::fromUtf8(")"), true, ts, eExportedValuesAll);
    }
    exportCacheKeys(1, project, ts);
    WRITE_STATIC_LINE("");
    WRITE_STATIC_LINE("");
} // exportProjectScript

// Project's member, defined here to use the PyPlug exporter above. Main thread only (gExportedBytes).
QString
Project::exportToPython(const std::string& projectFolder)
{
    QString output;
    QString definitions;
    const SavedPathFolders folders = savedPathFolders(*this, projectFolder);
    // while SOURCE_DATE_EPOCH is set, the cache ID tag that the script saves, instead of the random one of the session:
    // the digest of the script written with the tag 0, so that two projects that differ anywhere get different tags
    // and the same project, written in two sessions or loaded from the script and written again, gets the same one
    // (#3111). (A .ntp file makes its tag from what it saves, ProjectSerialization::setReproducibleCacheKeys(): a
    // project loaded from a script doesn't save the same .ntp file as the project that wrote the script, so the
    // script can't take the tag of the .ntp file.)
    qint64 sourceDateEpoch;
    std::optional<quint32> savedTag;
    if ( getSourceDateEpoch(&sourceDateEpoch) ) {
        savedTag = 0;
    }
    // gSavedPathFolders and gSavedCacheIDTag while the script is written
    struct SavedPathFoldersScope
    {
        SavedPathFoldersScope(const SavedPathFolders* folders,
                              const quint32* tag)
        {
            gSavedPathFolders = folders;
            gSavedCacheIDTag = tag;
        }

        ~SavedPathFoldersScope()
        {
            gSavedPathFolders = 0;
            gSavedCacheIDTag = 0;
        }
    };
    const auto write = [&]() {
        output.clear();
        definitions.clear();
        const SavedPathFoldersScope scope( &folders, savedTag ? &*savedTag : 0 );
        exportWithPyPlugFunctions([this](QTextStream & ts) {
            exportProjectScript(this, ts);
        }, output, definitions);
    };
    write();
    if (savedTag) {
        const U64 digest = digestOfArchiveBytes( ( output + definitions ).toStdString() );
        savedTag = static_cast<quint32>( digest ^ (digest >> 32) );
        write();
    }
    // the functions of the PyPlugs, before they are called
    output.append(definitions);
    // the loader runs the file with "app" set to the project's app (see AppInstance::runPythonProjectScript())
    output.append( QString::fromUtf8("if __name__ == \"__main__\":\n    createProject(app)\n") );

    return output;
} // Project::exportToPython

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_NodeGroup.cpp"
