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

#ifndef NATRON_ENGINE_NODEUPGRADE_H
#define NATRON_ENGINE_NODEUPGRADE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <QString>

#include "Engine/EngineFwd.h"

// Upgrading a node to the latest major version of its plug-in (#3219). A project keeps the major version that each
// node was created with (an OpenFX plug-in changes its major when it breaks the compatibility of its renders or of
// its parameters, see kOfxPropVersion in ofxCore.h), and the load report lists the nodes of an older major
// (Project::getNodesWithNewerMajors()). Upgrading such a node replaces it with a node of the latest major, as if the
// project had been saved with that version: the new node gets the script name, label, position, colour, inputs and
// outputs of the old one, the values, animation, expressions and links of the parameters that both versions have
// (with the same dimensions, and the same type or one that their values convert to, see
// NodeUpgradeResult::paramsConverted) and that the old node didn't have at their defaults, and its user parameters.
// A parameter that the old node had at a default that the new version changed gets the old default, so that the new
// node renders as the old one did; the other parameters get the defaults of the new version. The links and
// expressions of other nodes that read the old node's parameters read the new node's. The old node is then destroyed.
// The new node and the nodes downstream of it are connected as a paste connects them: their plug-ins are told of
// their inputs once the upgrade is done, as after a project load, so that a plug-in that sets parameters from an
// input that the user connects doesn't replace the values carried over (upgradeAsNodeTree()). An upgrade can be undone
// only with a NodeUpgradeUndo, which keeps the old node (the GUI's command, #2994); a node is not upgraded while an
// undo group is open.
// A PyPlug node (#2994) is made by the installed script of the new version, with the nodes inside it of that version,
// and gets the values, expressions and links of the user parameters of the old one; the new version's
// upgradeInstance(app, group, fromVersion, old), if its module defines it, then reads the old node to set the new
// one (e.g. a renamed or split parameter).

NATRON_NAMESPACE_ENTER

/**
 * @brief What upgradeNodeToLatestMajor() did to a node, or why it didn't upgrade it.
 **/
struct NodeUpgradeResult
{
    std::string nodeName; // the fully qualified script name of the node, which the new node has too
    std::string pluginID; // that of the decoder (encoder) of a Read (Write) node
    int oldMajor = -1; // the node's major version
    int newMajor = -1; // the latest installed major (activated and not deprecated, AppManager::getPluginMajorVersions())
    bool upgraded = false;
    QString reason; // why the node wasn't upgraded (empty if it was, or if it already has the latest major)
    // The parameters of the old version that the new one lacks or declares with other dimensions, or with another
    // type that their values can't be converted to, with why ("not in version 2", ...); the new node has their
    // defaults
    std::vector<std::string> paramsNotCarriedOver;
    // The parameters that the new version declares with another type, whose values, animation, expressions and links
    // were converted, with both types ("size (Int in version 1, Double in version 2)", ", rounded" when a value was
    // rounded to an integer): integers and doubles of the same dimensions, and a checkbox and a menu of two options
    // (off is the first option)
    std::vector<std::string> paramsConverted;
    // The parameters of the new version that the old one lacks: the new node has their defaults
    std::vector<std::string> newParams;
    // The parameters that the old node had at their defaults, whose defaults differ between the two versions, with
    // both ("size (1 in version 1, 2 in version 2)"): the new node has the default of the old version as its value (a
    // PyPlug node: what the new version makes, see upgradePyPlug())
    std::vector<std::string> defaultsChanged;
    // The links and expressions that the upgrade could not restore, with why ("Blur1.size: ..."): those of other nodes
    // that read a parameter of the old node, and those of the node itself
    std::vector<std::string> linksNotRestored;
    // The inputs of the old node that the new one lacks, with their nodes ("Extra (Blur1)"), and the inputs of the other
    // nodes that refuse the new one, for its size, with the name of the node ("Merge1.B (Blur1)")
    std::vector<std::string> inputsNotReconnected;
    // The latter: the node and its input, for the undo
    std::vector<std::pair<NodeWPtr, int> > refusedReaders;
    bool isPyPlug = false; // the node of a PyPlug: the nodes inside the new node are those of the new version
    // the error of upgradeInstance(app, group, fromVersion, old), which a PyPlug's new version may define (empty: none)
    std::string upgradeInstanceError;
    // a PyPlug whose old version is installed but couldn't make a node to compare with (its error is printed): the
    // parameters that its script set keep their values
    bool oldVersionNotCompared = false;
    NodeWPtr node; // the node now: the new one if it was upgraded, else the node itself
};

/**
 * @brief The undo and the redo of upgrades (upgradeNodeToLatestMajor() and upgradeNodesToLatestMajors(), given it):
 * the old node of each upgrade is kept out of the graph, as a deleted node is kept for its undo, instead of being
 * destroyed. undo() puts the old nodes back in the place of the new ones (their outputs, and the links and expressions
 * of the other nodes that read them, as they are then: those made, edited or removed since count), which leave the
 * graph; redo() puts the new ones back. Each node keeps its parameters and inputs as they were when it left the graph,
 * and both nodes of an upgrade have the same name (not those of a replacement, replaceNode(): the expressions that name
 * the node that leaves become invalid, and those recorded are compiled again when it is back). An upgrade whose node an
 * edit outside the record took out of the graph or put back (deleted in the graph of its Group) is left as it is. The
 * nodes that the record took out of the graph are destroyed with it. On the main thread, after the upgrades.
 **/
class NodeUpgradeUndo
{
public:
    NodeUpgradeUndo();
    ~NodeUpgradeUndo();
    NodeUpgradeUndo(const NodeUpgradeUndo&) = delete;
    NodeUpgradeUndo& operator=(const NodeUpgradeUndo&) = delete;

    // no node was upgraded
    bool empty() const;
    // undo() was called last
    bool isUndone() const;
    void undo();
    void redo();

private:
    friend NodeUpgradeResult upgradeNodeToLatestMajor(const NodePtr& node, NodeUpgradeUndo* undo);
    friend std::list<NodeUpgradeResult> upgradeNodesToLatestMajors(const NodeCollectionPtr& group, NodeUpgradeUndo* undo);
    friend NodePtr replaceNode(const NodePtr& node, const std::string& pluginID, int major, NodeUpgradeUndo* undo, QString* reason);

    struct Implementation;
    std::unique_ptr<Implementation> _imp;
};

/**
 * @brief Upgrades node to the latest major version of its plug-in (see the top of this file), on the main thread.
 * Nothing changes if node already has the latest major, or if it can't be upgraded: a node inside a PyPlug or inside
 * a node whose graph the user doesn't edit (they belong to it), a Read (Write) node, whose decoder (encoder) the
 * Decoder (Encoder) menu chooses, a multi-instance tracker of Natron 2.0, a node out of the project, a node whose
 * latest major isn't installed or can't be created here (Plugin::isOffered()), or any node while an undo group is
 * open. The report says which.
 **/
NodeUpgradeResult upgradeNodeToLatestMajor(const NodePtr& node, NodeUpgradeUndo* undo = nullptr);

/**
 * @brief Upgrades the nodes of group, and of the Groups in it, whose plug-in has a later major installed, in the order
 * of the nodes (upgradeNodeToLatestMajor()), the PyPlugs included; the Read (Write) nodes whose decoder (encoder) has
 * a later version are reported as not upgraded, and the nodes inside a PyPlug are not listed. One report per such
 * node; empty if there are none.
 **/
std::list<NodeUpgradeResult> upgradeNodesToLatestMajors(const NodeCollectionPtr& group, NodeUpgradeUndo* undo = nullptr);

/**
 * @brief Whether upgradeNodeToLatestMajor() would upgrade node, as far as it is known before the new version is
 * created: a later major is installed, can be created here, and none of the reasons not to upgrade node applies.
 **/
bool isNodeUpgradable(const NodePtr& node);

/**
 * @brief Whether upgradeNodesToLatestMajors() would upgrade a node of group (isNodeUpgradable()).
 **/
bool hasUpgradableNodes(const NodeCollectionPtr& group);

/**
 * @brief Replaces node with a new node of the major version major (-1: the latest) of the plug-in pluginID, on the main
 * thread (#784): the new node gets the place of node in the graph, its inputs and its outputs, but neither its name nor
 * its parameters. The inputs go to those of the same label, then, in their order, to the others that are still free, a
 * mask to a mask only: those that the new node has no input for are not connected. The links of the other nodes to the
 * parameters of node go to those of the same name and type, except those of its clones, which become independent, as when
 * node is deleted, until an undo. node is kept out of the graph for undo, as an upgraded node.
 * The new node is told of its inputs as of inputs that the user connects; the nodes that read it, as by an upgrade: they
 * keep their parameters, so that an undo gives back the graph as it was.
 * Returns the new node, or a null pointer if nothing changed: with *reason (isNodeReplaceable(), or a plug-in that can't
 * take the place of a node: those that can't be replaced, and the toolsets, which make several nodes), or without if the
 * creation failed (it shows its own error) or if the user cancelled it (the file dialog of a Read or a Write).
 **/
NodePtr replaceNode(const NodePtr& node, const std::string& pluginID, int major, NodeUpgradeUndo* undo, QString* reason);

/**
 * @brief Whether replaceNode() can replace node: not a Viewer, a Backdrop, the Input or the Output of a Group, a node
 * inside a PyPlug or inside a node whose graph the user doesn't edit, nor any node while an undo group is open.
 **/
bool isNodeReplaceable(const NodePtr& node);

/**
 * @brief The report for the user, one line, then one indented line per list of the report that isn't empty.
 **/
QString describeNodeUpgrade(const NodeUpgradeResult& report);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_NODEUPGRADE_H
