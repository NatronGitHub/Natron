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

#ifndef Gui_EditorUndoStep_h
#define Gui_EditorUndoStep_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QUndoCommand> // QtWidgets (Qt5), QtGui (Qt6)
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Gui/GuiFwd.h"
#include "Gui/NodeUndoHistory.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief One undo step of a node's panel, of the Curve Editor, of the Dope Sheet, or of the curve view of a parametric
 * parameter in its panel (KnobGuiParametric, a CurveWidget): an edit, and what its first redo made the panels push,
 * such as a plug-in's edit block in kOfxActionInstanceChanged; the undo group of a Python callback is a step of the
 * node graph instead (GuiAppInstance::pushUndoGroupCommand). Those edits are applied and kept in this step instead of
 * being steps of their own, where they could be undone without the edit that they answer (as a node graph's step does
 * with a macro, NodeGraph::UndoStep_RAII): e.g. a preset picked in a menu and the values that the plug-in sets for it,
 * or a key set in a panel and the plug-in's answer to it, are one step. A macro doesn't merge, and a drag pushes a
 * command per mouse move that merges with the previous one (QUndoCommand::id()): this step merges as its edit does,
 * and keeps the edits of both. Its undo undoes the edit, then those edits in the reverse order; its redo redoes them,
 * then the edit, as a macro's children. The main thread only.
 **/
class EditorUndoStepCommand
    : public QUndoCommand
    , public NodeUndoCommandI
{
public:
    // takes command, an edit of the editor of gui
    EditorUndoStepCommand(QUndoCommand* command, Gui* gui);
    virtual ~EditorUndoStepCommand();

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;
    virtual int id() const OVERRIDE FINAL;
    virtual bool mergeWith(const QUndoCommand* other) OVERRIDE FINAL;
    virtual bool editsNode(const Node* node) const OVERRIDE FINAL;

    // The step whose first redo runs on an editor of gui, NULL if none
    static EditorUndoStepCommand* getPushing(const Gui* gui);

    // Applies command (its first redo) and keeps it in this step, merged with the last edit kept as
    // QUndoStack::push() merges
    void addEdit(QUndoCommand* command);

    EditorUndoStepCommand(const EditorUndoStepCommand&) = delete;
    EditorUndoStepCommand& operator=(const EditorUndoStepCommand&) = delete;

private:
    // makes this step obsolete when its edit is and it keeps no other edit
    void takeObsolete();

    const std::unique_ptr<QUndoCommand> _command;
    Gui* const _gui;
    // the edits that the first redos of _command made, in their order
    std::vector<std::unique_ptr<QUndoCommand>> _edits;
    bool _redone = false;
};

NATRON_NAMESPACE_EXIT

#endif // Gui_EditorUndoStep_h
