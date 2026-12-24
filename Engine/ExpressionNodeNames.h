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

#ifndef Engine_ExpressionNodeNames_h
#define Engine_ExpressionNodeNames_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <string>

NATRON_NAMESPACE_ENTER

// Which names of nodes renameNodesInExpression() renames
enum ExpressionNodeNamesEnum
{
    // every whole name (a node renamed: any reference to it, also through its group, e.g. Group1.Blur1). A node of
    // the same name in another Group is renamed too (Grp.Ref, when the top-level Ref is renamed), as before whole
    // names were matched.
    eExpressionNodeNamesAll,
    // the names of top-level nodes, in an expression of a top-level node: a whole name that no other name or "."
    // precedes, or that app., app<N>., thisApp. or thisGroup. precedes (a paste of top-level nodes). A paste into a
    // Group renames app.<name> too, although it names a node of the top level, not one of the pasted nodes, as
    // before whole names were matched.
    eExpressionNodeNamesTopLevel,
    // the names of top-level nodes, in an expression of a node inside a Group: only after app., app<N>. or thisApp.
    // (a bare name, or thisGroup.<name>, is a node of the same Group)
    eExpressionNodeNamesQualified
};

/**
 * @brief expr with the node names that oldNewNames maps renamed, in a single pass (a new name is not renamed again).
 * A name is renamed only where it is a whole name: Merge1 is not renamed in Merge10 or SubMerge1.
 **/
std::string renameNodesInExpression(const std::string& expr,
                                    const std::map<std::string, std::string>& oldNewNames,
                                    ExpressionNodeNamesEnum which);

NATRON_NAMESPACE_EXIT

#endif // Engine_ExpressionNodeNames_h
