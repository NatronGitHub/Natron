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

#ifndef Engine_RemovedViewChoices_h
#define Engine_RemovedViewChoices_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

NATRON_NAMESPACE_ENTER

// The memory of a choice of view (a OneView node's, a dimension of an OpenFX view param) across the changes of the
// project's views, so that the undo of the removal of the chosen view chooses it again, after several removals too:
// the chosen views that were removed, the last one at the back, each with the view that replaced it. A removed view
// is chosen again when the views grow and a view of its name, absent before, is added (the undo of its removal; a
// rename keeps the number of views and is not one), if the view that replaced it is still chosen. A view that is
// removed while another one is chosen is remembered too if a removed view of the same name is (a view renamed to that
// name, then removed): its undo keeps the choice, and the older removal stays for its own undo. Not saved.
class RemovedViewChoices
{
public:
    // The views change from oldViews to views, with current chosen among oldViews: returns the removed view to choose
    // again, or an empty string. Forgets the removed views if another view was chosen since, and follows a rename of
    // the view that replaced one (a renamed view keeps its index).
    std::string onViewsChanged(const std::vector<std::string>& oldViews,
                               const std::vector<std::string>& views,
                               const std::string& current);

    // The chosen view removed was replaced by replacedBy.
    void push(const std::string& removed,
              const std::string& replacedBy)
    {
        _removed.push_back( Removal(removed, replacedBy, true) );
    }

    void clear()
    {
        _removed.clear();
    }

private:
    struct Removal
    {
        std::string view;
        // the view chosen after the removal
        std::string replacedBy;
        // whether view was the chosen one, chosen again by the undo of its removal
        bool chosen;

        Removal(const std::string& view_,
                const std::string& replacedBy_,
                bool chosen_)
            : view(view_)
            , replacedBy(replacedBy_)
            , chosen(chosen_)
        {
        }
    };

    std::vector<Removal> _removed;
};

// The views change from oldViews to views: the new index of the view that index chose, or -1 if it stays (an index
// that is not a view). With as many views as before, the views that are gone were renamed to the new names, in their
// order. A chosen view that is removed gives the main view, 0, and its name in
// *removed; memory remembers it, so that the undo of the removal chooses it again. Shared by the OpenFX view params
// (OfxParamToKnob::onProjectViewsChanged()) and the OneView node, for their values and each of their keyframes.
int remapChosenView(int index,
                    const std::vector<std::string>& oldViews,
                    const std::vector<std::string>& views,
                    RemovedViewChoices* memory,
                    std::string* removed);

NATRON_NAMESPACE_EXIT

#endif // Engine_RemovedViewChoices_h
