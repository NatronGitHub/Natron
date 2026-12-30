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

#include "EditorUndoStep.h"

#include <cassert>
#include <utility> // std::move

#include <QCoreApplication>
#include <QThread>

NATRON_NAMESPACE_ENTER

namespace {
// the step whose first redo runs, NULL if none (the main thread only)
EditorUndoStepCommand* gStepPushing = 0;
} // anonymous namespace

EditorUndoStepCommand::EditorUndoStepCommand(QUndoCommand* command,
                                             Gui* gui)
    : QUndoCommand( command->text() )
    , _command(command)
    , _gui(gui)
{
}

EditorUndoStepCommand::~EditorUndoStepCommand()
{
}

void
EditorUndoStepCommand::undo()
{
    _command->undo();
    for (std::vector<std::unique_ptr<QUndoCommand>>::reverse_iterator it = _edits.rbegin(); it != _edits.rend(); ++it) {
        (*it)->undo();
    }
    setText( _command->text() ); // some commands set their text in their undo() and redo()
    takeObsolete();
}

void
EditorUndoStepCommand::redo()
{
    assert( QThread::currentThread() == qApp->thread() );
    if (_redone) {
        for (std::vector<std::unique_ptr<QUndoCommand>>::iterator it = _edits.begin(); it != _edits.end(); ++it) {
            (*it)->redo();
        }
        _command->redo();
        setText( _command->text() );
        takeObsolete();

        return;
    }
    _redone = true;
    // the edit, which QUndoStack::push() redoes before it appends or merges this step: what it makes the panels push
    // is added to this step (addEdit()). A step pushed during it (an edit that makes the other editor push) adds its
    // own, and this one gets them back after it.
    EditorUndoStepCommand* const previous = gStepPushing;
    struct Restore
    {
        EditorUndoStepCommand* const previous;
        ~Restore() { gStepPushing = previous; }
    } const restore = {previous};
    gStepPushing = this;
    _command->redo();
    setText( _command->text() );
    takeObsolete();
}

int
EditorUndoStepCommand::id() const
{
    return _command->id();
}

bool
EditorUndoStepCommand::mergeWith(const QUndoCommand* other)
{
    // QUndoStack::push() deletes other after a merge: its edits are moved into this step
    EditorUndoStepCommand* const step = const_cast<EditorUndoStepCommand*>( dynamic_cast<const EditorUndoStepCommand*>(other) );

    if ( !step || !_command->mergeWith( step->_command.get() ) ) {
        return false;
    }
    for (std::vector<std::unique_ptr<QUndoCommand>>::iterator it = step->_edits.begin(); it != step->_edits.end(); ++it) {
        _edits.push_back( std::move(*it) );
    }
    step->_edits.clear();
    setText( _command->text() );
    takeObsolete();

    return true;
}

void
EditorUndoStepCommand::takeObsolete()
{
    // QUndoStack deletes a command that is obsolete after its redo, its undo or a merge, and it asks this step, not
    // its edit: e.g. a rename that Natron refused (RenameNodeUndoRedoCommand) would leave a step that does nothing.
    // Only set, never cleared: EditKeyFrameDialog::cancelEdits() makes this step obsolete itself. A step that keeps
    // other edits made them, and stays.
    if ( _command->isObsolete() && _edits.empty() ) {
        setObsolete(true);
    }
}

bool
EditorUndoStepCommand::editsNode(const Node* node) const
{
    if ( undoCommandEditsNode(_command.get(), node) ) {
        return true;
    }
    for (std::vector<std::unique_ptr<QUndoCommand>>::const_iterator it = _edits.begin(); it != _edits.end(); ++it) {
        if ( undoCommandEditsNode(it->get(), node) ) {
            return true;
        }
    }

    return false;
}

EditorUndoStepCommand*
EditorUndoStepCommand::getPushing(const Gui* gui)
{
    assert( QThread::currentThread() == qApp->thread() );

    return ( gStepPushing && (gStepPushing->_gui == gui) ) ? gStepPushing : 0;
}

void
EditorUndoStepCommand::addEdit(QUndoCommand* command)
{
    std::unique_ptr<QUndoCommand> edit(command);

    edit->redo();
    QUndoCommand* const last = _edits.empty() ? 0 : _edits.back().get();
    if ( last && (last->id() != -1) && ( last->id() == edit->id() ) && last->mergeWith( edit.get() ) ) {
        return;
    }
    _edits.push_back( std::move(edit) );
}

NATRON_NAMESPACE_EXIT
