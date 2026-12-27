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

#ifndef Gui_NodeUndoHistory_h
#define Gui_NodeUndoHistory_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QUndoCommand> // QtWidgets (Qt5), QtGui (Qt6)
#include <QUndoStack>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

// An undo command that edits a node. The commands of the Curve Editor and of the Dope Sheet hold what they edit (the
// curves, the rows of the nodes and parameters), which goes away with the node or with the GUI of its parameters:
// forgetUndoHistoryOfNode() then drops the history of the editor.
class NodeUndoCommandI
{
public:
    virtual ~NodeUndoCommandI() {}

    // whether the command edits that node (or something whose node or parameter GUI is gone)
    virtual bool editsNode(const Node* node) const = 0;
};

inline bool
undoCommandEditsNode(const QUndoCommand* command,
                     const Node* node)
{
    const NodeUndoCommandI* isNodeCommand = dynamic_cast<const NodeUndoCommandI*>(command);

    if ( isNodeCommand && isNodeCommand->editsNode(node) ) {
        return true;
    }
    for (int i = 0; i < command->childCount(); ++i) {
        if ( undoCommandEditsNode(command->child(i), node) ) {
            return true;
        }
    }

    return false;
}

// Clears the stack when one of its commands edits the node (QUndoStack can't remove one command). A history without
// edits of that node is kept.
// (A node destroyed by a Python callback during an undo of the stack would clear it inside QUndoStack::undo(); no
// callback of a parameter destroys its node, and a clear queued for later would leave the commands of the destroyed
// node on the stack meanwhile.)
inline void
forgetUndoHistoryOfNode(QUndoStack* stack,
                        const Node* node)
{
    if (!stack) {
        return;
    }
    for (int i = 0; i < stack->count(); ++i) {
        if ( undoCommandEditsNode(stack->command(i), node) ) {
            stack->clear();

            return;
        }
    }
}

NATRON_NAMESPACE_EXIT

#endif // Gui_NodeUndoHistory_h
