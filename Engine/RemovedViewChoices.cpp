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

#include "RemovedViewChoices.h"

#include <algorithm> // find

NATRON_NAMESPACE_ENTER

static bool
contains(const std::vector<std::string>& views,
         const std::string& name)
{
    return std::find(views.begin(), views.end(), name) != views.end();
}

std::string
RemovedViewChoices::onViewsChanged(const std::vector<std::string>& oldViews,
                                   const std::vector<std::string>& views,
                                   const std::string& current)
{
    if ( _removed.empty() ) {
        return std::string();
    }
    if (current != _removed.back().replacedBy) {
        // another view chosen since: the removals are no longer undone
        _removed.clear();

        return std::string();
    }
    if ( views.size() > oldViews.size() ) {
        // the views that come back, each one taken back once
        std::vector<std::string> added;
        for (std::size_t i = 0; i < views.size(); ++i) {
            if ( !contains(oldViews, views[i]) ) {
                added.push_back(views[i]);
            }
        }
        // the last removed view that comes back, and the removals just under it that come back too (one edit that
        // removed several views); the removals after them are forgotten
        std::size_t end = _removed.size();
        while ( (end > 0) && !contains(added, _removed[end - 1].view) ) {
            --end;
        }
        if (end == 0) {
            return std::string();
        }
        std::size_t begin = end;
        std::string restored;
        while (begin > 0) {
            const std::vector<std::string>::iterator found =
                std::find(added.begin(), added.end(), _removed[begin - 1].view);
            if ( found == added.end() ) {
                break;
            }
            added.erase(found);
            --begin;
            if (_removed[begin].chosen) {
                restored = _removed[begin].view;
            }
        }
        _removed.erase( _removed.begin() + begin, _removed.end() );

        return restored;
    } else if ( views.size() == oldViews.size() ) {
        // a rename: the view that replaced a removed one keeps its index
        for (std::size_t i = 0; i < _removed.size(); ++i) {
            if ( !contains(views, _removed[i].replacedBy) ) {
                const std::size_t index =
                    std::find(oldViews.begin(), oldViews.end(), _removed[i].replacedBy) - oldViews.begin();
                if ( index < views.size() ) {
                    _removed[i].replacedBy = views[index];
                }
            }
        }
    } else {
        // a removed view, not the chosen one, of the name of a removed view: its undo is not the undo of the older
        // removal
        for (std::size_t j = 0; j < oldViews.size(); ++j) {
            if ( (oldViews[j] == current) || contains(views, oldViews[j]) ) {
                continue;
            }
            for (std::size_t i = 0; i < _removed.size(); ++i) {
                if (_removed[i].view == oldViews[j]) {
                    _removed.push_back( Removal(oldViews[j], current, false) );
                    break;
                }
            }
        }
    }

    return std::string();
}

int
remapChosenView(int index,
                const std::vector<std::string>& oldViews,
                const std::vector<std::string>& views,
                RemovedViewChoices* memory,
                std::string* removed)
{
    if ( (index < 0) || ( index >= (int)oldViews.size() ) ) {
        // not a view (read as the main view): it may become one
        memory->clear();

        return -1;
    }
    // a removed view that comes back (the undo of its removal) is chosen again
    const std::string restored = memory->onViewsChanged(oldViews, views, oldViews[index]);
    const std::vector<std::string>::const_iterator found =
        std::find( views.begin(), views.end(), restored.empty() ? oldViews[index] : restored );
    if ( found != views.end() ) {
        // the same view, wherever it is now
        return (int)( found - views.begin() );
    }
    if ( views.size() == oldViews.size() ) {
        // renamed: the views that are gone are renamed to the new names, in their order (a view renamed in place
        // keeps its index; renamed and moved, it takes the place of its new name)
        int gone = 0;
        for (int i = 0; i < index; ++i) {
            if ( std::find(views.begin(), views.end(), oldViews[i]) == views.end() ) {
                ++gone;
            }
        }
        for (std::size_t i = 0; i < views.size(); ++i) {
            if ( std::find(oldViews.begin(), oldViews.end(), views[i]) == oldViews.end() ) {
                if (gone == 0) {
                    return (int)i;
                }
                --gone;
            }
        }

        return -1;
    }
    // removed: the main view
    *removed = oldViews[index];
    if ( !views.empty() ) {
        memory->push(oldViews[index], views[0]);
    }

    return 0;
}

NATRON_NAMESPACE_EXIT
