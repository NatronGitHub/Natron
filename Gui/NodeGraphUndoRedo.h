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

#ifndef NODEGRAPHUNDOREDO_H
#define NODEGRAPHUNDOREDO_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <list>
#include <memory>
#include <vector>
#include <map>

#include <QPointF>
#include <QCoreApplication>
#include <QUndoCommand>

#include "Global/GlobalDefines.h"

#include "Engine/EngineFwd.h"

#include "Gui/GuiFwd.h"
#include "Gui/NodeUndoHistory.h"

NATRON_NAMESPACE_ENTER

/**
 * This file gathers undo/redo command associated to the node graph. Each of them triggers an autosave when redone/undone
 * except the move command.
 **/


/**
 * @brief The base of the commands of this file. Their undo and redo run Python callbacks (e.g. onInputChanged), which may
 * begin an undo group (app.undoGroup()): its step would be pushed onto the undo stack that is undoing or redoing, which
 * would drop the steps to redo, and count the callback's edits as undone. The groups record nothing meanwhile, as in the
 * undo and the redo of a group (PythonUndoGroupCommand). The first redo is the user's edit itself, which is done when the
 * command is pushed (or before, for the commands of NodeGraph15.cpp): the groups are recorded then.
 **/
class NodeGraphUndoCommand
    : public QUndoCommand
{
public:

    explicit NodeGraphUndoCommand(QUndoCommand* parent = 0);

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

protected:

    virtual void undoEdit() = 0;
    virtual void redoEdit() = 0;

private:

    bool _done; // redo() was called once
};

class MoveMultipleNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(MoveMultipleNodesCommand)

public:

    MoveMultipleNodesCommand(const NodesGuiList & nodes,
                             double dx,
                             double dy,
                             QUndoCommand *parent = 0);

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    void move(double dx, double dy);

    bool _firstRedoCalled;
    NodesGuiList _nodes;
    double _dx, _dy;
};


/**
 * @class The first redo() call will do nothing, it assumes the node has already been added.
 * undo() just call deactivate() on all nodes, and following calls to redo() call activate()
 *
 * This class is used for many similar action such as add/duplicate/paste,etc...
 **/
class AddMultipleNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(AddMultipleNodesCommand)

public:

    AddMultipleNodesCommand(NodeGraph* graph,
                            const NodesGuiList & nodes,
                            QUndoCommand *parent = 0);

    AddMultipleNodesCommand(NodeGraph* graph,
                            const NodeGuiPtr & node,
                            QUndoCommand* parent = 0);


    virtual ~AddMultipleNodesCommand();

    // a node created after the command was done (e.g. a Reformat inserted by an automatic connection), which it
    // removes and restores with the others; a redo doesn't select it
    void addNode(const NodeGuiPtr& node)
    {
        _nodes.push_back(node);
    }

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    std::list<NodeGuiWPtr> _nodes; // the nodes of the command, then those of addNode()
    std::size_t _selectedCount; // the nodes of the command, which a redo selects: the first ones of _nodes
    NodeGraph* _graph;
    bool _firstRedoCalled;
    bool _isUndone;
};


class RemoveMultipleNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(RemoveMultipleNodesCommand)

public:

    RemoveMultipleNodesCommand(NodeGraph* graph,
                               const NodesGuiList & nodes,
                               QUndoCommand *parent = 0);

    virtual ~RemoveMultipleNodesCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:
    struct NodeToRemove
    {
        ///This contains the output nodes whose input should be reconnected to this node afterwards.
        ///This list contains only nodes that are not part of the selection: we restore only the
        ///inputs of the outputs nodes of the graph that were not removed
        NodesWList outputsToRestore;
        NodeGuiWPtr node;
    };

    std::list<NodeToRemove> _nodes;
    NodeGraph* _graph;
    bool _isRedone;
};

class ConnectCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(ConnectCommand)

public:
    ConnectCommand(NodeGraph* graph,
                   Edge* edge,
                   const NodeGuiPtr &oldSrc,
                   const NodeGuiPtr & newSrc,
                   QUndoCommand *parent = 0);

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

    static void doConnect(const NodeGuiPtr &oldSrc,
                          const NodeGuiPtr & newSrc,
                          const NodeGuiPtr& dst,
                          int inputNb);
    NodeGuiWPtr _oldSrc, _newSrc;
    NodeGuiWPtr _dst;
    NodeGraph* _graph;
    int _inputNb;
};

/*
 * @brief Inserts an existing node in a stream
 */
class InsertNodeCommand
    : public ConnectCommand
{
    Q_DECLARE_TR_FUNCTIONS(InsertNodeCommand)

public:

    InsertNodeCommand(NodeGraph* graph,
                      Edge* edge,
                      const NodeGuiPtr & newSrc,
                      QUndoCommand *parent = 0);

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    Edge* _inputEdge;
};


class ResizeBackdropCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(ResizeBackdropCommand)

public:

    /// drag: the resize drag of the command, whose commands merge into one
    ResizeBackdropCommand(const NodeGuiPtr& bd,
                          int w,
                          int h,
                          int drag,
                          QUndoCommand *parent = 0);
    virtual ~ResizeBackdropCommand();

    int id() const OVERRIDE
    {
        return kNodeGraphResizeNodeBackdropCommandCompressionID;
    }

    bool mergeWith(const QUndoCommand *command) OVERRIDE;

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    NodeGuiPtr _bd;
    int _w, _h;
    int _oldW, _oldH;
    int _drag;
};


class DecloneMultipleNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(DecloneMultipleNodesCommand)

public:

    DecloneMultipleNodesCommand(NodeGraph* graph,
                                const NodesGuiList & nodes,
                                QUndoCommand *parent = 0);


    virtual ~DecloneMultipleNodesCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    struct NodeToDeclone
    {
        NodeGuiWPtr node;
        NodeWPtr master;
    };

    std::list<NodeToDeclone> _nodes;
    NodeGraph* _graph;
};


class RearrangeNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(RearrangeNodesCommand)

public:

    struct NodeToRearrange
    {
        NodeGuiPtr node;
        QPointF oldPos, newPos;
    };

    RearrangeNodesCommand(const NodesGuiList & nodes,
                          QUndoCommand *parent = 0);

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    std::list<NodeToRearrange> _nodes;
};

class DisableNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(DisableNodesCommand)

public:

    DisableNodesCommand(const NodesGuiList & nodes,
                        QUndoCommand *parent = 0);

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    std::list<NodeGuiWPtr>_nodes;
};

class EnableNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(EnableNodesCommand)

public:

    EnableNodesCommand(const NodesGuiList & nodes,
                       QUndoCommand *parent = 0);

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    std::list<NodeGuiWPtr>_nodes;
};


class LoadNodePresetsCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(LoadNodePresetsCommand)

public:

    LoadNodePresetsCommand(const NodeGuiPtr & node,
                           const std::list<NodeSerializationPtr>& serialization,
                           QUndoCommand *parent = 0);

    virtual ~LoadNodePresetsCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    void getListAsShared(const std::list<NodeWPtr>& original,
                         std::list<NodePtr>& shared) const;

    bool _firstRedoCalled;
    bool _isUndone;
    NodeGuiWPtr _node;
    std::list<NodeWPtr> _oldChildren, _newChildren; //< children if multi-instance
    std::list<NodeSerializationPtr> _newSerializations;
    NodeSerializationPtr _oldSerialization; //< the state before the preset (makeDetachedNodeSerialization())
};

class RenameNodeUndoRedoCommand
    : public NodeGraphUndoCommand
    , public NodeUndoCommandI
{
    Q_DECLARE_TR_FUNCTIONS(RenameNodeUndoRedoCommand)

public:
    // (the Dope Sheet's N pushes it onto the Dope Sheet's stack: DopeSheetEditor::forgetUndoHistoryOf())
    virtual bool editsNode(const Node* node) const OVERRIDE FINAL;

    RenameNodeUndoRedoCommand(const NodeGuiPtr & node,
                              const QString& oldName,
                              const QString& newName);

    virtual ~RenameNodeUndoRedoCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    NodeGuiWPtr _node;
    QString _oldName, _newName;
};

struct ExtractedOutput
{
    NodeGuiWPtr node;
    std::list<std::pair<int, NodeWPtr> > outputs;
};

struct ExtractedInput
{
    NodeGuiWPtr node;
    std::vector<NodeWPtr> inputs;
};

struct ExtractedTree
{
    ExtractedOutput output;
    std::list<ExtractedInput> inputs;
    std::list<NodeGuiWPtr> inbetweenNodes;
};


class ExtractNodeUndoRedoCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(ExtractNodeUndoRedoCommand)

public:

    ExtractNodeUndoRedoCommand(NodeGraph* graph,
                               const NodesGuiList & nodes);

    virtual ~ExtractNodeUndoRedoCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:


    NodeGraph* _graph;
    std::list<ExtractedTree> _trees;
};

class GroupFromSelectionCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(GroupFromSelectionCommand)

public:

    GroupFromSelectionCommand(NodeGraph* graph,
                              const NodesGuiList & nodes);

    virtual ~GroupFromSelectionCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    NodeGraph* _graph;
    std::list<NodeGuiWPtr> _originalNodes;
    // outputNode had its input inputIdx connected to inputNode.
    // An output node may have several such links, hence a list.
    struct OutputLink
    {
        NodeWPtr outputNode;
        int inputIdx;
        NodeWPtr inputNode;
    };
    typedef std::list<OutputLink> OutputLinks;
    OutputLinks _outputLinks;
    NodeGuiWPtr _group;
    bool _firstRedoCalled;
    bool _isRedone;
};

class InlineGroupCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(InlineGroupCommand)

public:

    InlineGroupCommand(NodeGraph* graph,
                       const NodesGuiList & nodes);

    virtual ~InlineGroupCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    // One (output node, input number) pair per link: an output node may be
    // connected to the same input node through several of its inputs (#1168).
    typedef std::list<std::pair<NodeGuiWPtr, int32_t> > NodeGuiLinks;

    struct NodeToConnect
    {
        NodeGuiWPtr input;
        NodeGuiLinks outputs;
    };

    struct InlinedGroup
    {
        NodeGuiWPtr group;
        std::list<NodeGuiWPtr> inlinedNodes;
        std::map<int, NodeToConnect> connections;
    };

    // Pastes the nodes of _groupsToInline next to their groups and fills _groupNodes; when a node can't be pasted,
    // deletes the nodes it pasted and returns false.
    bool inlineGroups();

    NodeGraph* _graph;
    std::list<NodeGuiWPtr> _groupsToInline; // the groups to expand, in the first redo()
    std::list<InlinedGroup> _groupNodes;
    bool _firstRedoCalled;
};

class NodeUpgradeUndo;

/**
 * @brief The upgrades of nodes to the latest versions of their plug-ins or PyPlugs (Engine/NodeUpgrade.h), done before
 * the push: the node graph menu's "Upgrade to Latest Version" and the "Upgrade All Nodes" button of the report of a
 * project load (#2994); or the replacement of a node with a node of another plug-in (replaceNode(), #784), with its own
 * text. An undo puts the old nodes back, with their connections and the links of the other nodes, and
 * a redo the new ones (NodeUpgradeUndo).
 **/
class UpgradeNodesCommand
    : public NodeGraphUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(UpgradeNodesCommand)

public:

    UpgradeNodesCommand(NodeGraph* graph,
                        std::unique_ptr<NodeUpgradeUndo> upgrades,
                        QUndoCommand* parent = 0);

    virtual ~UpgradeNodesCommand();

protected:

    void undoEdit() OVERRIDE;
    void redoEdit() OVERRIDE;

private:

    void refresh();

    NodeGraph* _graph;
    std::unique_ptr<NodeUpgradeUndo> _upgrades; // its destructor destroys the nodes that are out of the graph
    bool _firstRedoCalled;
};


NATRON_NAMESPACE_EXIT

#endif // NODEGRAPHUNDOREDO_H
