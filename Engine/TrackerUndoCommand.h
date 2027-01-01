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

#ifndef TRACKERUNDOCOMMAND_H
#define TRACKERUNDOCOMMAND_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Curve.h"
#include "Engine/EngineFwd.h"
#include "Engine/UndoCommand.h"


NATRON_NAMESPACE_ENTER

class AddTrackCommand
    : public UndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(AddTrackCommand)

public:

    AddTrackCommand(const TrackMarkerPtr &marker,
                    const TrackerContextPtr& context);

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

private:

    //Hold shared_ptrs otherwise no one is holding a shared_ptr while items are removed from the context
    bool _isFirstRedo;
    std::map<int, TrackMarkerPtr> _markers;
    TrackerContextWPtr _context;
};


class RemoveTracksCommand
    : public UndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(RemoveTracksCommand)

public:

    RemoveTracksCommand(const std::list<TrackMarkerPtr> &markers,
                        const TrackerContextPtr& context);

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

private:

    //Hold shared_ptrs otherwise no one is holding a shared_ptr while items are removed from the context
    struct TrackToRemove
    {
        TrackMarkerPtr track;
        TrackMarkerWPtr prevTrack;
    };

    std::list<TrackToRemove> _markers;
    TrackerContextWPtr _context;
};

/**
 * @brief An edit of the parameters and of the user keyframes of tracks that is already made (see TracksEdit). Only the
 * keyframes and the values that it changed are set back, and not at the frames of a track that changed since: a tracking
 * makes no undo step, and the undo and the redo of an edit made before it keep the frames that it tracked.
 **/
class EditTracksCommand
    : public UndoCommand
{
public:

    struct Expression
    {
        std::string text;
        bool hasRet;
    };

    // What an edit changed in a dimension of a parameter of a track: the states before and after it
    struct DimensionChange
    {
        typedef std::pair<std::optional<KeyFrame>, std::optional<KeyFrame> > KeyChange;

        std::map<double, KeyChange> keys; // by time
        std::optional<std::pair<double, double> > value; // without animation
        std::optional<std::pair<Expression, Expression> > expression;
    };

    struct TrackChange
    {
        std::map<std::pair<KnobIPtr, int>, DimensionChange> dimensions;
        std::map<int, std::pair<bool, bool> > userKeyframes; // by time: whether there is one

        bool empty() const { return dimensions.empty() && userKeyframes.empty(); }
    };

    typedef std::map<TrackMarkerPtr, TrackChange> TrackChanges;

    /**
     * @param step The number of the drag of the pen, or of the press of a key held down, that made the edit: its edits are
     * one undo step. 0 for a step of its own
     **/
    EditTracksCommand(const TrackChanges& changes,
                      const TrackerContextPtr& context,
                      const std::string& text,
                      unsigned int step);

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;
    virtual bool mergeWith(const UndoCommandPtr& other) OVERRIDE FINAL;

private:

    void apply(bool isUndo);

    /// The frames of a track whose keyframes are no longer those that this command left: its undo and its redo keep them
    static std::set<double> getFramesChangedSince(const TrackChange& trackChange, bool isUndo);

    TrackChanges _changes;
    // The frames that an undo or a redo kept (getFramesChangedSince()): the next ones keep them too, even if the
    // keyframes are those that they expect. A tracking may give the same keyframes as before the edit.
    std::map<TrackMarkerPtr, std::set<double> > _keptFrames;
    TrackerContextWPtr _context;
    unsigned int _step;
    bool _isFirstRedo;
};

/**
 * @brief Records the state of tracks before an edit, then pushes the undo step of what changed. The parameters of the
 * tracks have no widget (KnobGui), which makes the undo steps of the other parameters. A tracking of these tracks is
 * stopped first: the frames that it writes meanwhile would be recorded as a part of the edit.
 * In an undo group of a script, the group records the parameters instead (it doesn't record the user keyframes), and
 * there is no other step.
 **/
class TracksEdit
{
public:

    TracksEdit(const TrackerContextPtr& context,
               const std::list<TrackMarkerPtr>& tracks);

    /// Pushes the undo step, if something changed (step: see EditTracksCommand)
    void push(const std::string& text, unsigned int step = 0) const;

private:

    struct DimensionState
    {
        KeyFrameSet keys;
        double value;
        EditTracksCommand::Expression expression;
    };

    struct TrackState
    {
        std::map<std::pair<KnobIPtr, int>, DimensionState> dimensions;
        std::set<int> userKeyframes;
    };

    static TrackState getState(const TrackMarkerPtr& track);

    TrackerContextPtr _context;
    std::map<TrackMarkerPtr, TrackState> _before;
    const bool _isInUndoGroup; // then push() has nothing to do
};

NATRON_NAMESPACE_EXIT


#endif // TRACKERUNDOCOMMAND_H
