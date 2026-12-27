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

#ifndef Gui_UndoMergeGroup_h
#define Gui_UndoMergeGroup_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cassert>

#include <QCoreApplication>
#include <QThread>

NATRON_NAMESPACE_ENTER

// A merge group that no undo command has yet (main thread only). The undo commands that merge the steps of one edit
// (a drag) merge only with a command of the same group: each edit takes a new group, so that it doesn't merge into
// the previous edit of the same keys.
inline int
newUndoMergeGroup()
{
    assert( QThread::currentThread() == qApp->thread() );
    static int lastMergeGroup = 0;

    return ++lastMergeGroup;
}

// The merge group of an undo command, which its mergeWith() checks with sameMergeGroup(). Only commands of the same
// group merge: each edit (a mouse press: a drag of keyframes, of a tangent, of a handle or the edge of the box of the
// selected keyframes, of a clip or one of its ends; a session of the keyframe fields) sets its own group.
class UndoMergeGroupMember
{
public:
    void setMergeGroup(int group)
    {
        _mergeGroup = group;
    }

protected:
    ~UndoMergeGroupMember() = default; // a base of the undo commands, never deleted through it

    bool sameMergeGroup(const UndoMergeGroupMember& other) const
    {
        return _mergeGroup == other._mergeGroup;
    }

private:
    int _mergeGroup = 0;
};

NATRON_NAMESPACE_EXIT

#endif // Gui_UndoMergeGroup_h
