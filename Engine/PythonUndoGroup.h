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

#ifndef Engine_PythonUndoGroup_h
#define Engine_PythonUndoGroup_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Engine/EngineFwd.h"
#include "Engine/RotoContext.h"
#include "Engine/UndoCommand.h"

NATRON_NAMESPACE_ENTER

class PythonUndoGroupCommand;
typedef std::list<std::shared_ptr<PythonUndoGroupCommand> > PythonUndoGroupCommands;

/**
 * @brief The undo command of an undo group (App.beginUndoGroup()/endUndoGroup(), "with app.undoGroup(text):"):
 * the edits made from Python while the group is open, which are otherwise not undoable. The Python API records
 * each change before making it (AppInstance::recordKnobForUndoGroup() and the others): the state of the knobs,
 * the inputs of the nodes, and the nodes created or deleted. When the group ends, the command records the new
 * state, and the GUI pushes it on the undo stack of the node graph: one undo step for the whole group.
 *
 * The edits are already made when the command is pushed: the first redo() does nothing.
 * A node deleted in the group is only deactivated, so that undo() can restore it; it is destroyed with the
 * command, if it is still deleted then. Likewise, a node created in the group and undone is destroyed with the
 * command.
 **/
class PythonUndoGroupCommand
    : public UndoCommand
{
public:

    PythonUndoGroupCommand(const std::string& text);

    virtual ~PythonUndoGroupCommand();

    /**
     * @brief Before a change of knob in the group: records its state, the first time. later: the commands that will
     * be pushed right after this one (see finish()). Those that recorded knob changed it before this change: this
     * command takes their records of it, and its state before them, so that undoing all gives back that state and
     * redoing all the state after this group. recordInputs() and deleteNode() do the same, except that the later
     * commands keep their input records, marked taken (see InputsRecord::taken).
     **/
    void recordKnob( const KnobIPtr& knob, const PythonUndoGroupCommands& later = PythonUndoGroupCommands() );

    /// before a change of the input inputNumber of node in the group (-1: of any of its inputs): records the inputs of
    /// node, the first time, and that the group changes that input, which undo() and redo() restore (#2551)
    void recordInputs( const NodePtr& node, const PythonUndoGroupCommands& later = PythonUndoGroupCommands(),
                       int inputNumber = -1 );

    /// node was created in the group
    void recordNodeCreated(const NodePtr& node);

    /// node is deleted in the group: it is deactivated, so that undo() can restore it, and the inputs that the
    /// deletion changes (its outputs', its own) are recorded. A later command that created it, or a node inside it,
    /// gives its record to this one: this command then creates and deletes it, which undo() undoes.
    void deleteNode( const NodePtr& node, bool autoReconnect,
                     const PythonUndoGroupCommands& later = PythonUndoGroupCommands() );

    /// whether the group changed something
    bool isEmpty() const;

    /**
     * @brief At the end of the group: records the new state of the knobs and inputs. later: the commands that are
     * pushed right after this one, already finished (the groups of the callbacks that a queued edit ran while this
     * group was set aside, AppInstance::UndoGroupsSuspender). They are undone first: the state after this group is
     * the one that undoing them gives, from the last to the first.
     **/
    void finish( const PythonUndoGroupCommands& later = PythonUndoGroupCommands() );

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

private:

    // the state of a knob: its values and animation (a copy made with createKnobCopy(), which has no
    // holder, so no links), and, per dimension, its expression and its master (link)
    struct KnobState
    {
        KnobIPtr copy;
        std::vector<std::string> expressions;
        std::vector<bool> expressionsHaveRet;
        std::vector<std::pair<int, KnobIWPtr> > masters;
    };

    struct KnobRecord
    {
        KnobIWPtr knob;
        KnobState before, after;
        RotoItemKnobStates items; // the selected Roto items that kept their own value of knob before the group (#2533)
    };

    static bool getKnobState(const KnobIPtr& knob, KnobState* state);
    static bool sameKnobState(const KnobState& a, const KnobState& b);
    static bool knobHasState(const KnobIPtr& knob, const KnobState& state);
    static void setKnobState(const KnobIPtr& knob, const KnobState& state);

    struct InputsRecord
    {
        NodeWPtr node;
        std::vector<NodeWPtr> before, after;
        // the inputs that the group changes: undo() and redo() restore only those, so that a connection made outside
        // the group (by a queued edit, or after the group) is kept (#2551)
        std::set<int> changed;
        // a record of a later command that the script's command took over (recordInputs()): its redo() sets the
        // inputs after the script, its undo() leaves them to the script's command
        bool taken = false;
    };

    struct NodeRecord
    {
        NodeWPtr node;
        bool created; // else deleted
        bool autoReconnect; // of the deletion
    };

    void restoreKnobs(bool after);
    void restoreInputs(bool after);
    void setNodesActivated(bool done);

    std::list<KnobRecord> _knobs;
    std::set<KnobI*> _recordedKnobs; // the knobs of _knobs (only compared, never dereferenced)
    std::list<InputsRecord> _inputs;
    std::set<Node*> _recordedInputs; // the nodes of _inputs (only compared, never dereferenced)
    std::list<NodeRecord> _nodes; // in the order of the changes
    bool _done; // the state after the group (initially, and after redo())
    bool _firstRedo;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_PythonUndoGroup_h
