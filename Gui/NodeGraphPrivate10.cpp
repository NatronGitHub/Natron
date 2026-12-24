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

#include "NodeGraphPrivate.h"
#include "NodeGraph.h"

#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <sstream> // stringstream
#include <vector>

#include "Engine/CreateNodeArgs.h"
#include "Engine/ExpressionNodeNames.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/RotoLayer.h"

#include "Gui/BackdropGui.h"
#include "Gui/DotGui.h"
#include "Gui/Edge.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h" // appPTR
#include "Gui/NodeClipBoard.h"
#include "Gui/NodeGui.h"
#include "Engine/NodeGuiSerialization.h"


NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Restores the expressions saved in knobs (the user parameters inside their pages too) on the parameters of node that
// have the same names. In them, the names of the top-level nodes that topLevelNames maps (the copies of the pasted
// nodes) are renamed where an expression names them as app.<name> (app<N>., thisApp.): inside a Group, a bare name or
// thisGroup.<name> is a node of that Group, which keeps its name.
void
restoreKnobExpressions(const std::list<KnobSerializationBasePtr>& knobs,
                       const NodePtr& node,
                       const std::map<std::string, std::string>& topLevelNames)
{
    for (std::list<KnobSerializationBasePtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( GroupKnobSerialization * isGrp = dynamic_cast<GroupKnobSerialization * >( it->get() ) ) {
            restoreKnobExpressions(isGrp->getChildren(), node, topLevelNames);
        } else if ( KnobSerialization * isRegular = dynamic_cast<KnobSerialization * >( it->get() ) ) {
            KnobIPtr knob = node->getKnobByName( isRegular->getName() );
            if (!knob) {
                continue;
            }
            // as saved, then renamed
            isRegular->restoreExpressions( knob, std::map<std::string, std::string>() );
            for (int i = 0; i < knob->getDimension(); ++i) {
                const std::string expr = knob->getExpression(i);
                const std::string renamed = renameNodesInExpression(expr, topLevelNames, eExpressionNodeNamesQualified);
                if (renamed != expr) {
                    knob->restoreExpression( i, renamed, knob->isExpressionUsingRetVariable(i) );
                }
            }
        }
    }
}

// Restores the expressions of the nodes inside node, a pasted Group or PyPlug, once all the pasted nodes have their
// names: an expression copied inside it that names a pasted top-level node uses the name of its copy, whatever the
// order of the paste, also when the script of a PyPlug made those nodes (#3029), which restored them without the new
// names. The inner nodes of a PyPlug copied by Natron 2.5, which its script made, keep the script's, and so does a
// node that the script makes with another plug-in or major version than the copied one (as its values,
// NodeCollectionSerialization::restoreFromSerialization()). madeByScript: the script of a PyPlug made node.
void
restoreInnerExpressions(const NodeSerialization& serialization,
                        const NodePtr& node,
                        const std::map<std::string, std::string>& topLevelNames,
                        bool madeByScript)
{
    NodeGroup* isGrp = node->isEffectGroup();
    if ( !isGrp || ( node->isPyPlug() && !node->isPyPlugFromSavedGroup() && !serialization.isSavedByNatron26OrLater() ) ) {
        return;
    }
    // the nodes inside a PyPlug, and inside a Group or a PyPlug in it, are made by its script
    madeByScript = madeByScript || ( node->isPyPlug() && !node->isPyPlugFromSavedGroup() );
    const std::list<NodeSerializationPtr>& children = serialization.getNodesCollection();
    for (std::list<NodeSerializationPtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
        NodePtr inner = isGrp->getNodeByName( (*it)->getNodeScriptName() );
        if (!inner) {
            continue;
        }
        if (madeByScript) {
            bool copyMadeByScript;
            const std::string savedPluginID = NodeCollectionSerialization::getPluginIDForCopy(**it, &copyMadeByScript);
            if ( !NodeCollectionSerialization::isScriptNodeOfSavedPlugin(*inner, **it, savedPluginID) ) {
                continue;
            }
        }
        const NodeSerialization::KnobValues& values = (*it)->getKnobsValues();
        restoreKnobExpressions(std::list<KnobSerializationBasePtr>( values.begin(), values.end() ), inner, topLevelNames);
        const std::list<GroupKnobSerializationPtr>& userPages = (*it)->getUserPages();
        restoreKnobExpressions(std::list<KnobSerializationBasePtr>( userPages.begin(), userPages.end() ), inner, topLevelNames);
        restoreInnerExpressions(**it, inner, topLevelNames, madeByScript);
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
NodeGraphPrivate::addPastedInnerNames(const NodeSerialization& serialization,
                                      const NodePtr& node,
                                      std::map<std::string, std::string>* oldNewScriptNamesMapping)
{
    NodeGroup* isGrp = node->isEffectGroup();
    if (!isGrp) {
        return;
    }
    // A link saved inside a Group or a PyPlug names its node by its full name, the copied Group's: the copy's own node
    // is the one with the same name in the copy (#3029). The copied Group's full name is taken as the copy's with the
    // copied name, i.e. the copy is in the copied Group's Group, or at the top level.
    const std::string newFull = node->getFullyQualifiedName();
    const std::string& oldName = serialization.getNodeScriptName();
    const std::string& newName = node->getScriptName_mt_safe();
    std::vector<std::string> oldFulls;
    if ( newFull.size() >= newName.size() ) {
        const std::string sameGroup = newFull.substr(0, newFull.size() - newName.size()) + oldName;
        if (sameGroup != newFull) {
            oldFulls.push_back(sameGroup);
        }
    }
    if ( (oldName != newFull) && ( oldFulls.empty() || (oldFulls.front() != oldName) ) ) {
        oldFulls.push_back(oldName);
    }
    if ( oldFulls.empty() ) {
        return;
    }
    NodesList innerNodes;
    isGrp->getNodes_recursive(innerNodes, true);
    for (NodesList::const_iterator it = innerNodes.begin(); it != innerNodes.end(); ++it) {
        const std::string innerFull = (*it)->getFullyQualifiedName();
        if ( innerFull.compare(0, newFull.size(), newFull) != 0 ) {
            continue;
        }
        const std::string rel = innerFull.substr( newFull.size() ); // ".Inner", ".Group.Inner"
        for (std::vector<std::string>::const_iterator o = oldFulls.begin(); o != oldFulls.end(); ++o) {
            // a name of the paste is not replaced
            oldNewScriptNamesMapping->insert( std::make_pair(*o + rel, innerFull) );
        }
    }
}

void
NodeGraphPrivate::restorePastedLinksAndExpressions(const NodeSerialization& serialization,
                                                   const NodePtr& node,
                                                   const NodesList& allNodes,
                                                   const std::map<std::string, std::string>& linkNames,
                                                   const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                                                   bool atTopLevel)
{
    NodeGroup* isGrp = node->isEffectGroup();
    if (!isGrp) {
        node->restoreKnobsLinks(allNodes, linkNames, false); // may fail
        // the tracks of a multi-instance node, which pasteNode() stored
        NodesList children;
        node->getChildrenMultiInstance(&children);
        for (NodesList::const_iterator it = children.begin(); it != children.end(); ++it) {
            (*it)->restoreKnobsLinks(allNodes, linkNames, false); // may fail
        }

        return;
    }
    // A Group or a PyPlug: its links and those of the nodes inside it, which pasteNode() stored, now that every pasted
    // node has its name (#3029). A link to a node inside a pasted Group goes to the copy's (linkNames has their full
    // names, addPastedInnerNames()).
    NodesList innerNodes;
    isGrp->getNodes_recursive(innerNodes, true);
    node->restoreKnobsLinks(allNodes, linkNames, false); // may fail
    for (NodesList::const_iterator it = innerNodes.begin(); it != innerNodes.end(); ++it) {
        (*it)->restoreKnobsLinks(allNodes, linkNames, false); // may fail
    }
    // app.<name>, in an expression inside it, is a top-level node: a pasted one only when the paste is at the top level
    restoreInnerExpressions( serialization, node, atTopLevel ? oldNewScriptNamesMapping : std::map<std::string, std::string>(), false );
}



void
NodeGraphPrivate::pasteNodesInternal(const NodeClipBoard & clipboard,
                                     const QPointF& scenePos,
                                     bool useUndoCommand,
                                     std::list<std::pair<std::string, NodeGuiPtr> > *newNodes,
                                     bool* allCreated,
                                     const NodeGuiPtr& insertAfter)
{
    if (allCreated) {
        *allCreated = true;
    }
    if ( !clipboard.isEmpty() ) {
        double xmax = std::numeric_limits<int>::min();
        double xmin = std::numeric_limits<int>::max();
        double ymin = std::numeric_limits<int>::max();
        double ymax = std::numeric_limits<int>::min();

        for (std::list<NodeGuiSerializationPtr>::const_iterator it = clipboard.nodesUI.begin();
             it != clipboard.nodesUI.end(); ++it) {
            double x = (*it)->getX();
            double y = (*it)->getY();
            double w, h;
            (*it)->getSize(&w, &h);
            if ( (x + w) > xmax ) {
                xmax = x + w;
            }
            if (x < xmin) {
                xmin = x;
            }
            if ( (y + h) > ymax ) {
                ymax = y + h;
            }
            if (y < ymin) {
                ymin = y;
            }
        }


        QPointF offset( scenePos.x() - ( (xmin + xmax) / 2. ), scenePos.y() - ( (ymin + ymax) / 2. ) );

        assert( clipboard.nodes.size() == clipboard.nodesUI.size() );

        NodesGuiList newNodesList;
        std::list<std::pair<NodeSerializationPtr, NodePtr> > newNodesMap;

        // Previews are not computed while the node tree is created: compute those of the pasted nodes
        // when this function returns, including on error. Declared before createNodeTree.
        RefreshPreviewsOfCreatedNodes_RAII refreshPreviews( _publicInterface->getGui()->getApp(), group.lock() );

        std::set<std::string> missingNodePlugins;
        const std::size_t newNodesSizeBefore = newNodes->size();
        // the serializations of the pasted nodes, in the order of newNodes
        std::list<NodeSerializationPtr> createdSerializations;

        ///The script-name of the copy node is different than the one of the original one
        ///We store the mapping so we can restore node links correctly
        std::map<std::string, std::string> oldNewScriptNamesMapping;
        // the nodes inside the pasted nodes (a group's) that could not be created (#2822)
        std::list<NodeSerializationPtr> failedChildren;
        {
            // a paste that fails tells no one, as any node tree creation that fails: the queued nodes (e.g. the inner nodes
            // of a pasted PyPlug, which are connected) are discarded (#1100)
            InputsConnectedInNodeTree_RAII inputsConnected( _publicInterface->getGui()->getApp().get() );
            CreatingNodeTreeFlag_RAII createNodeTree( _publicInterface->getGui()->getApp() );
            const std::list<NodeSerializationPtr>& internalNodesClipBoard = clipboard.nodes;
            std::list<NodeSerializationPtr>::const_iterator itOther = internalNodesClipBoard.begin();
            for (std::list<NodeGuiSerializationPtr>::const_iterator it = clipboard.nodesUI.begin();
                 it != clipboard.nodesUI.end(); ++it, ++itOther) {
                const std::string& oldScriptName = (*itOther)->getNodeScriptName();
                NodeGuiPtr node = pasteNode( *itOther, *it, offset, group.lock(), std::string(), false, &oldNewScriptNamesMapping, &failedChildren);

                if (!node) {
                    if (allCreated) {
                        *allCreated = false;
                    }
                    // createNode() said why. The plug-in may exist and refuse the node (a second instance of a
                    // single-instance OpenFX plug-in): only a plug-in that is not found is missing (#2795).
                    if ( !appPTR->getPluginsList().count( (*itOther)->getPluginID() ) ) {
                        missingNodePlugins.insert( (*itOther)->getPluginID() );
                    }
                    continue;
                }
                newNodes->push_back( std::make_pair(oldScriptName, node) );
                newNodesList.push_back(node);
                newNodesMap.push_back( std::make_pair( *itOther, node->getNode() ) );
                createdSerializations.push_back(*itOther);

                const std::string& newScriptName = node->getNode()->getScriptName();
                oldNewScriptNamesMapping[oldScriptName] = newScriptName;
            }
            // a node inside a pasted group whose plug-in is missing cancels the paste too, as a pasted node's does; one
            // that its plug-in refused or that failed is left out of its group, as a pasted node is left out (#2822)
            for (std::list<NodeSerializationPtr>::const_iterator it = failedChildren.begin(); it != failedChildren.end(); ++it) {
                if ( !appPTR->getPluginsList().count( (*it)->getPluginID() ) ) {
                    missingNodePlugins.insert( (*it)->getPluginID() );
                }
            }
            if ( allCreated && !failedChildren.empty() ) {
                *allCreated = false;
            }
            if ( !missingNodePlugins.empty() ) {
                // the paste is cancelled: the nodes pasted before are removed, and it adds no undo step (#2294)
                for (NodesGuiList::const_iterator it = newNodesList.begin(); it != newNodesList.end(); ++it) {
                    (*it)->getNode()->destroyNode(false, false);
                }
                newNodes->resize(newNodesSizeBefore);
                std::ostringstream message;
                message << QObject::tr("Following plugins are missing:").toStdString() << std::endl << std::endl << "<ul>";
                for (std::set<std::string>::const_iterator it = missingNodePlugins.begin(); it != missingNodePlugins.end(); ++it) {
                    message << "<li>" << *it << "</li>";
                }
                message << "</ul>";
                _publicInterface->getGui()->informationDialog(QObject::tr("Paste error").toStdString(), message.str(), true);

                return;
            }
            // as a clone, the paste keeps the nodes that were created (a node that createNode() refused, e.g. a second
            // instance of a single-instance plug-in, is left out), connected, in an undo step
            if ( newNodesList.empty() ) {
                return;
            }

            // told after the refresh below
            inputsConnected.keep();

            ///Now that all nodes have been duplicated, try to restore nodes connections
            restoreConnections(createdSerializations, *newNodes, oldNewScriptNamesMapping);

            NodesList allNodes;
            _publicInterface->getGui()->getApp()->getProject()->getActiveNodesExpandGroups(&allNodes);

            //Restore links once all children are created for alias knobs/expressions
            const bool atTopLevel = !dynamic_cast<NodeGroup*>( group.lock().get() );
            // the links get the full names of the nodes inside the pasted Groups (the expressions keep the script names)
            std::map<std::string, std::string> linkNames = oldNewScriptNamesMapping;
            for (std::list<std::pair<NodeSerializationPtr, NodePtr> > ::iterator it = newNodesMap.begin(); it != newNodesMap.end(); ++it) {
                addPastedInnerNames(*(it->first), it->second, &linkNames);
            }
            // a link that can't be restored writes to the error log, which is shown then, as after a project load
            std::list<LogEntry> log;
            appPTR->getErrorLog_mt_safe(&log);
            const std::size_t logSize = log.size();
            for (std::list<std::pair<NodeSerializationPtr, NodePtr> > ::iterator it = newNodesMap.begin(); it != newNodesMap.end(); ++it) {
                it->second->storeKnobsLinks(*(it->first), oldNewScriptNamesMapping);
                restorePastedLinksAndExpressions(*(it->first), it->second, allNodes, linkNames, oldNewScriptNamesMapping, atTopLevel);
            }
            log.clear();
            appPTR->getErrorLog_mt_safe(&log);
            if (log.size() > logSize) {
                appPTR->showErrorLog();
            }
        }

        AddMultipleNodesCommand* command = useUndoCommand ? new AddMultipleNodesCommand(_publicInterface, newNodesList) : NULL;
        if ( insertAfter && (newNodesList.size() == 1) && !dynamic_cast<BackdropGui * >( newNodesList.front().get() ) ) {
            // A single node pasted with one node selected is placed and connected after it, as a node created then
            // (#819), and the Reformats that its connections insert go into the paste's undo command. When it is not
            // connected (it can't be, e.g. a Read pasted after a Read), it stays where it was pasted; as for a created
            // node, the nodes that moveNodesForIdealPosition() moved to make room for it (the inputs of a selected
            // output node) stay where they were moved.
            const NodeGuiPtr pasted = newNodesList.front();
            const QPointF pastedPos = pasted->getPos_mt_safe();
            _creationCommand = command;
            _createdNode = pasted;
            _publicInterface->moveNodesForIdealPosition(pasted, insertAfter, true);
            _publicInterface->endNodeCreation(pasted);
            const NodePtr pastedNode = pasted->getNode();
            bool connected = !pastedNode->getGuiOutputs().empty();
            const std::vector<NodeWPtr>& inputs = pastedNode->getGuiInputs();
            for (std::size_t i = 0; i < inputs.size() && !connected; ++i) {
                connected = (bool)inputs[i].lock();
            }
            if (!connected) {
                pasted->setPosition( pastedPos.x(), pastedPos.y() );
            }
        }

        if (newNodesList.size() > 1) {
            ///Only compute datas if we're pasting more than 1 node
            _publicInterface->getGui()->getApp()->getProject()->forceComputeInputDependentDataOnAllTrees();
        } else if (newNodesList.size() == 1) {
            const NodePtr pasted = newNodesList.front()->getNode();
            pasted->getEffectInstance()->refreshMetadata_public(true);
            // A PyPlug, whose nodes were connected inside it: refresh the trees inside it, which tells their effects
            // (#1100). refreshMetadata_public() only refreshes downstream.
            NodeGroup* isGroup = pasted->isEffectGroup();
            if (isGroup) {
                isGroup->forceComputeInputDependentDataOnAllTrees();
            } else {
                _publicInterface->getGui()->getApp()->notifyInputsConnectedInNodeTree();
            }
        }

        // The previews are computed by refreshPreviews when this function returns, now that meta-datas are refreshed

        if (command) {
            _publicInterface->pushUndoCommand(command);
        }
    }
} // pasteNodesInternal

// Trim underscore followed by digits at the end of baseName (see #732).
static
void trimNumber(std::string &baseName)
{
    std::size_t found_underscore = baseName.rfind('_');
    if (found_underscore != std::string::npos && found_underscore != (baseName.size() - 1)) {
        std::size_t found_nondigit = baseName.find_last_not_of("0123456789");
        if (found_nondigit == found_underscore) {
            baseName.erase(found_underscore);
        }
    }
}

NodeGuiPtr
NodeGraphPrivate::pasteNode(const NodeSerializationPtr & internalSerialization,
                            const NodeGuiSerializationPtr & guiSerialization,
                            const QPointF & offset,
                            const NodeCollectionPtr& grp,
                            const std::string& parentName,
                            bool clone,
                            std::map<std::string, std::string>* oldNewScriptNamesMapping,
                            std::list<NodeSerializationPtr>* failedChildren)
{
    // a PyPlug whose installed script doesn't make it with the copied version is a Group with the copied nodes, which
    // keeps its PyPlug ID and version, as in a project load (#2950)
    bool madeByScript = false;
    const std::string pluginID = NodeCollectionSerialization::getPluginIDForCopy(*internalSerialization, &madeByScript);
    CreateNodeArgs args(pluginID, grp);
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, internalSerialization);
    if (!parentName.empty()) {
        args.setProperty<std::string>(kCreateNodeArgsPropMultiInstanceParentName, parentName);
    }
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, internalSerialization->getPluginMajorVersion(), 0);
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, internalSerialization->getPluginMinorVersion(), 1);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    
    NodePtr n = _publicInterface->getGui()->getApp()->createNode(args);

    if (!n) {
        return NodeGuiPtr();
    }
    NodeGuiIPtr gui_i = n->getNodeGui();
    NodeGuiPtr gui = std::dynamic_pointer_cast<NodeGui>(gui_i);
    assert(gui);

    if ( ( grp == group.lock() ) && ( !internalSerialization->getNode() || ( internalSerialization->getNode()->getGroup() == group.lock() ) ) ) {
        // We pasted the node in the same group, give it another label.
        // If the label is available, use it as is.
        // Else look for a similar name by adding a (different) number suffix.
        std::string name = internalSerialization->getNodeLabel();
        if ( grp->checkIfNodeLabelExists( name, n.get() ) ) {
            std::string baseName = name;
            trimNumber(baseName);
            int no = 1;
            do {
                name = baseName;
                if (no > 1) {
                    name += '_';
                    std::stringstream ss;
                    ss << no;
                    name += ss.str();
                }
                ++no;
            } while ( grp->checkIfNodeLabelExists( name, n.get() ) );
        }
        n->setLabel(name);
    } else {
        //If we paste the node in a different graph, it can keep its scriptname/label
    }


    const std::string & masterNodeName = internalSerialization->getMasterNodeName();
    if ( !masterNodeName.empty() ) {
        NodePtr masterNode = _publicInterface->getGui()->getApp()->getProject()->getNodeByName(masterNodeName);

        ///the node could not exist any longer if the user deleted it in the meantime
        if ( masterNode && masterNode->isActivated() ) {
            n->getEffectInstance()->slaveAllKnobs( masterNode->getEffectInstance().get(), true );
        }
    }

    //We don't want the clone to have the same hash as the original
    n->incrementKnobsAge();
    if (guiSerialization) {
        // The preview is restored at the end, once the node is complete (see below).
        gui->copyFrom(*guiSerialization, false);
    }
    QPointF newPos = gui->getPos_mt_safe() + offset;
    gui->setPosition( newPos.x(), newPos.y() );

    if (clone) {
        assert( internalSerialization->getNode() );
        DotGui* isDot = dynamic_cast<DotGui*>( gui.get() );
        ///Dots cannot be cloned, just copy them
        if (!isDot) {
            n->getEffectInstance()->slaveAllKnobs( internalSerialization->getNode()->getEffectInstance().get(), false );
        }
    }

    ///Recurse if this is a group or multi-instance
    NodeGroupPtr isGrp =
        std::dynamic_pointer_cast<NodeGroup>( n->getEffectInstance()->shared_from_this() );
    const std::list<NodeSerializationPtr>& nodes = internalSerialization->getNodesCollection();
    std::list<NodeGuiSerializationPtr>  nodesUi;
    if (guiSerialization) {
        nodesUi = guiSerialization->getChildren();
    }
    assert( nodes.size() == nodesUi.size() || nodesUi.empty() );

    if ( internalSerialization->getNodeScriptName() != n->getScriptName() ) {
        (*oldNewScriptNamesMapping)[internalSerialization->getNodeScriptName()] = n->getScriptName();
    }

    // For PyPlugs made by their script, don't recurse otherwise we would recreate all nodes on top of the ones created by
    // the python script. A copy made by Natron 2.6 or later, which has the whole state of the nodes inside it (the
    // script's version is the copied one, getPluginIDForCopy()), gives them that state, edits included, as a project
    // load does: the copied values replace the script's, then the links (#2541). (Natron 2.5 copied only the PyPlug's own
    // parameters.)
    if ( !nodes.empty() && madeByScript && isGrp && internalSerialization->isSavedByNatron26OrLater() ) {
        // the error log is shown when the restore wrote to it (e.g. a copied node that the script doesn't make), as
        // after a project load (Project::loadProject())
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        const std::size_t logSize = log.size();
        // (the links that it stores are restored once every pasted node exists, restorePastedLinksAndExpressions())
        const NodesRestoreStatus status = NodeCollectionSerialization::restoreFromSerialization(nodes, isGrp, false);
        log.clear();
        appPTR->getErrorLog_mt_safe(&log);
        if ( status.showErrorLog || (log.size() > logSize) ) {
            appPTR->showErrorLog();
        }
    }
    if ( !nodes.empty() && !madeByScript ) {
        std::string parentName;
        NodeCollectionPtr collection;
        if (isGrp) {
            collection = isGrp;
        } else {
            assert( n->isMultiInstance() );
            collection = n->getGroup();
            parentName = n->getScriptName_mt_safe();
        }
        std::list<std::pair<NodeSerializationPtr, NodePtr> > newNodesMap;
        std::list<std::pair<std::string, NodeGuiPtr> > newNodes;
        // the serializations of newNodes, in the same order: a child that createNode() refused (a single-instance
        // OpenFX plug-in) has no node (#2702)
        std::list<NodeSerializationPtr> newNodesSerializations;
        std::list<NodeGuiSerializationPtr>::const_iterator itUi = nodesUi.begin();
        for (std::list<NodeSerializationPtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            NodeGuiSerializationPtr guiS = nodesUi.empty() ?  NodeGuiSerializationPtr() : *itUi;
            NodeGuiPtr newChild = pasteNode(*it, guiS, QPointF(0, 0), collection, parentName, clone, oldNewScriptNamesMapping, failedChildren);
            if (!newChild && failedChildren) {
                failedChildren->push_back(*it);
            }
            if (newChild) {
                newNodes.push_back( std::make_pair( (*it)->getNodeScriptName(), newChild ) );
                newNodesSerializations.push_back(*it);
                if ( (*it)->getNodeScriptName() != newChild->getNode()->getScriptName() ) {
                    (*oldNewScriptNamesMapping)[(*it)->getNodeScriptName()] = newChild->getNode()->getScriptName();
                }
                newNodesMap.push_back(std::make_pair(*it,newChild->getNode()));
            }
            if ( !nodesUi.empty() ) {
                ++itUi;
            }
        }
        restoreConnections(newNodesSerializations, newNodes, *oldNewScriptNamesMapping);

        // The links and expressions of the children of a Group, as saved: once every pasted node exists, the links are
        // restored and the expressions get the new names of the pasted nodes (restorePastedLinksAndExpressions()). The
        // tracks of a multi-instance node get the new names as before; their links are restored with the node's.
        for (std::list<std::pair<NodeSerializationPtr, NodePtr> > ::iterator it = newNodesMap.begin(); it != newNodesMap.end(); ++it) {
            it->second->storeKnobsLinks( *(it->first), isGrp ? std::map<std::string, std::string>() : *oldNewScriptNamesMapping );
        }
    }

    // Restore the preview state only once the node is complete, including the sub-graph of a group:
    // enabling the preview renders it on the preview thread, which must not run while the main thread
    // is still creating and connecting the nodes inside the group (see #814).
    if (guiSerialization) {
        gui->restorePreviewFrom(*guiSerialization);
    }

    return gui;
} // NodeGraphPrivate::pasteNode

void
NodeGraphPrivate::restoreConnections(const std::list<NodeSerializationPtr> & serializations,
                                     const std::list<std::pair<std::string, NodeGuiPtr> > & newNodes,
                                     const std::map<std::string, std::string> &oldNewScriptNamesMap)
{
    ///For all nodes restore its connections
    std::list<NodeSerializationPtr>::const_iterator itSer = serializations.begin();

    assert( serializations.size() == newNodes.size() );
    for (std::list<std::pair<std::string, NodeGuiPtr> >::const_iterator it = newNodes.begin();
         it != newNodes.end(); ++it, ++itSer) {
        const std::map<std::string, std::string> & inputNames = (*itSer)->getInputs();
        ///Restore each input
        for (std::map<std::string, std::string>::const_iterator it2 = inputNames.begin(); it2 != inputNames.end(); ++it2) {
            std::string inputScriptName = it2->second;
            std::map<std::string, std::string>::const_iterator foundMapping = oldNewScriptNamesMap.find(it2->second);
            if ( foundMapping != oldNewScriptNamesMap.end() ) {
                inputScriptName = foundMapping->second;
            }

            if ( inputScriptName.empty() ) {
                continue;
            }

            int index = it->second->getNode()->getInputNumberFromLabel(it2->first);
            if (index == -1) {
                qDebug() << "Could not find an input named " << it2->first.c_str();
                continue;
            }


            ///find a node  containing the same name. It should not match exactly because there's already
            /// the "-copy" that was added to its name
            for (std::list<std::pair<std::string, NodeGuiPtr> >::const_iterator it3 = newNodes.begin();
                 it3 != newNodes.end(); ++it3) {
                if (it3->second->getNode()->getScriptName() == inputScriptName) {
                    NodeCollection::connectNodes( index, it3->second->getNode(), it->second->getNode() );
                    break;
                }
            }
        }
    }
}

void
NodeGraphPrivate::getNodeSet(const NodesGuiList& nodeList, std::set<NodeGuiPtr>& nodeSet)
{
    for (NodesGuiList::const_iterator it = nodeList.begin(); it != nodeList.end(); ++it) {
        if (nodeSet.find(*it) == nodeSet.end()) {
            nodeSet.insert(*it);
            BackdropGui* isBd = dynamic_cast<BackdropGui*>( it->get() );
            if (isBd) {
                NodesGuiList nodesWithin = _publicInterface->getNodesWithinBackdrop(*it);
                getNodeSet(nodesWithin, nodeSet);
            }
        }
    }
}

void
NodeGraphPrivate::toggleSelectedNodesEnabled()
{
    std::set<NodeGuiPtr> nodeSet;

    // first, put all selected nodes, including those within backdrop, in nodeSet
    getNodeSet(_selection, nodeSet);

    NodesGuiList disabledNodes;
    NodesGuiList allNodes;
    for (std::set<NodeGuiPtr>::const_iterator it = nodeSet.begin(); it != nodeSet.end(); ++it) {
        KnobBoolPtr k = (*it)->getNode()->getDisabledKnob();
        if (!k) {
            continue;
        }
        allNodes.push_back(*it);
        if ( k->getValue() ) {
            disabledNodes.push_back(*it);
        }
    }
    ///if some nodes are disabled , enable them before

    if ( disabledNodes.size() == allNodes.size() ) {
        _publicInterface->pushUndoCommand( new EnableNodesCommand(allNodes) );
    } else if (disabledNodes.size() > 0) {
        _publicInterface->pushUndoCommand( new EnableNodesCommand(disabledNodes) );
    } else {
        _publicInterface->pushUndoCommand( new DisableNodesCommand(allNodes) );
    }
}

NATRON_NAMESPACE_EXIT
