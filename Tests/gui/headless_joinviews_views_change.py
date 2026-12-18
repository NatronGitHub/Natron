# -*- coding: utf-8 -*-
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""Headless test (#3077): a JoinViews node keeps each upstream node on the input of its view when the project's
views change. JoinViews has one input per view, labelled with the view's name. It reconnected its inputs by input
number: after the views were reordered, or after a view other than the last one was removed, the nodes were on the
inputs of other views. It now reconnects them by view name. A renamed view keeps its node, and a new view gets a
disconnected input.
"""

import natronheadless


def set_views(app, names):
    app.getProjectParam("viewsList").setValue("".join("<Name>%s</Name>" % name for name in names))


def connections(join):
    """{input label: the script name of the node connected to it, or None}."""
    result = {}
    for i in range(join.getMaxInputCount()):
        node = join.getInput(i)
        result[join.getInputLabel(i)] = None if node is None else node.getScriptName()
    return result


def main(app):
    set_views(app, ["Left", "Center", "Right"])
    join = app.createNode("fr.inria.built-in.JoinViews")
    natronheadless.check(join is not None, "no JoinViews node")
    natronheadless.check(join.getMaxInputCount() == 3, "%d inputs for 3 views" % join.getMaxInputCount())
    for i in range(join.getMaxInputCount()):
        dot = app.createNode("fr.inria.built-in.Dot")
        dot.setScriptName("Dot" + join.getInputLabel(i))
        natronheadless.check(join.connectInput(i, dot), "cannot connect %s" % join.getInputLabel(i))
    expected = {"Left": "DotLeft", "Center": "DotCenter", "Right": "DotRight"}
    natronheadless.check(connections(join) == expected, connections(join))

    # reordered: each node stays on its view
    set_views(app, ["Right", "Left", "Center"])
    natronheadless.check(connections(join) == expected, "after the reorder: %r" % connections(join))

    # a middle view removed: the others keep their nodes
    set_views(app, ["Right", "Center"])
    expected = {"Right": "DotRight", "Center": "DotCenter"}
    natronheadless.check(connections(join) == expected, "after Left was removed: %r" % connections(join))

    # a view renamed: it keeps its node; a view added: no node
    set_views(app, ["Right", "Middle"])
    expected = {"Right": "DotRight", "Middle": "DotCenter"}
    natronheadless.check(connections(join) == expected, "after Center was renamed: %r" % connections(join))
    set_views(app, ["Right", "Middle", "Left"])
    expected = {"Right": "DotRight", "Middle": "DotCenter", "Left": None}
    natronheadless.check(connections(join) == expected, "after Left was added: %r" % connections(join))


natronheadless.run(main)
