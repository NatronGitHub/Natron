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
disconnected input. A removed view that comes back (the undo of its removal in the Project Settings) gets its node
back. Two views with the same name keep their own nodes.

A OneView node follows its view the same way: by name, its index for a renamed view, the main view for a removed
one, and the removed view again when it comes back. A removed view comes back only when a view of its name, absent
before, is added: a view renamed to the name of a removed one keeps its own node, and OneView stays where it is;
once that rename and the removal are undone, the removed view gets its node and OneView back. OneView remembers
every removal: after a second edit that removes or renames the view that replaced its choice, the undo of both
edits chooses the first removed view again. A view renamed to the name of a removed one and then removed too is
remembered as well: the undo of its removal gives it its own node (or none) and leaves OneView where it is, also
when one edit removed it together with the chosen view.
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

    # a view renamed: it keeps its node; a new view: no node
    set_views(app, ["Right", "Middle"])
    expected = {"Right": "DotRight", "Middle": "DotCenter"}
    natronheadless.check(connections(join) == expected, "after Center was renamed: %r" % connections(join))
    set_views(app, ["Right", "Middle", "Top"])
    expected = {"Right": "DotRight", "Middle": "DotCenter", "Top": None}
    natronheadless.check(connections(join) == expected, "after Top was added: %r" % connections(join))

    # the removed view back (the undo of its removal): its node too
    set_views(app, ["Right", "Left", "Middle", "Top"])
    expected = {"Right": "DotRight", "Left": "DotLeft", "Middle": "DotCenter", "Top": None}
    natronheadless.check(connections(join) == expected, "after Left came back: %r" % connections(join))

    # two views with the same name (an edited cell): each keeps its node
    set_views(app, ["Right", "Right", "Middle", "Top"])
    natronheadless.check([join.getInput(i).getScriptName() if join.getInput(i) else None for i in range(4)]
                         == [None, "DotCenter", "DotLeft", "DotRight"],
                         "after Left was renamed Right: %r" % [join.getInput(i) and join.getInput(i).getScriptName()
                                                               for i in range(4)])

    # OneView
    set_views(app, ["Left", "Center", "Right"])
    one = app.createNode("fr.inria.built-in.OneView")
    natronheadless.check(one is not None, "no OneView node")
    view = one.getParam("view")
    view.setValue(1)  # Center

    def chosen():
        return (view.getValue(), view.getOption(view.getValue()))

    set_views(app, ["Center", "Left", "Right"])
    natronheadless.check(chosen() == (0, "Center"), "OneView after the reorder: %r" % (chosen(),))
    set_views(app, ["Left", "Center", "Right"])
    set_views(app, ["Left", "Middle", "Right"])
    natronheadless.check(chosen() == (1, "Middle"), "OneView after Center was renamed: %r" % (chosen(),))
    view.setValue(2)  # Right
    set_views(app, ["Left", "Middle"])
    natronheadless.check(chosen() == (0, "Left"), "OneView after Right was removed: %r" % (chosen(),))
    set_views(app, ["Left", "Middle", "Right"])
    natronheadless.check(chosen() == (2, "Right"), "OneView after Right came back: %r" % (chosen(),))
    # another view chosen meanwhile: it stays
    set_views(app, ["Left", "Middle"])
    view.setValue(1)  # Middle
    set_views(app, ["Left", "Middle", "Right"])
    natronheadless.check(chosen() == (1, "Middle"), "OneView on Middle after Right came back: %r" % (chosen(),))


    # a view removed, then another one renamed to its name: not the undo of the removal
    set_views(app, ["Left", "Center", "Right"])
    join2 = app.createNode("fr.inria.built-in.JoinViews")
    for i in range(join2.getMaxInputCount()):
        dot = app.createNode("fr.inria.built-in.Dot")
        dot.setScriptName("Dot2" + join2.getInputLabel(i))
        natronheadless.check(join2.connectInput(i, dot), "cannot connect %s" % join2.getInputLabel(i))
    one2 = app.createNode("fr.inria.built-in.OneView")
    view2 = one2.getParam("view")
    view2.setValue(1)  # Center

    def chosen2():
        return (view2.getValue(), view2.getOption(view2.getValue()))

    set_views(app, ["Left", "Right"])
    natronheadless.check(chosen2() == (0, "Left"), "OneView after Center was removed: %r" % (chosen2(),))
    set_views(app, ["Left", "Center"])
    expected = {"Left": "Dot2Left", "Center": "Dot2Right"}
    natronheadless.check(connections(join2) == expected, "after Right was renamed Center: %r" % connections(join2))
    natronheadless.check(chosen2() == (0, "Left"), "OneView after Right was renamed Center: %r" % (chosen2(),))
    set_views(app, ["Left", "Center", "Right"])
    expected = {"Left": "Dot2Left", "Center": "Dot2Right", "Right": None}
    natronheadless.check(connections(join2) == expected, "after Right was added: %r" % connections(join2))
    natronheadless.check(chosen2() == (0, "Left"), "OneView after Right was added: %r" % (chosen2(),))

    # a view removed, another one renamed to its name, then both undone: the removed view gets its node back
    set_views(app, ["Left", "Center", "Right"])
    join3 = app.createNode("fr.inria.built-in.JoinViews")
    for i in range(join3.getMaxInputCount()):
        dot = app.createNode("fr.inria.built-in.Dot")
        dot.setScriptName("Dot3" + join3.getInputLabel(i))
        natronheadless.check(join3.connectInput(i, dot), "cannot connect %s" % join3.getInputLabel(i))
    one3 = app.createNode("fr.inria.built-in.OneView")
    view3 = one3.getParam("view")
    view3.setValue(1)  # Center

    def chosen3():
        return (view3.getValue(), view3.getOption(view3.getValue()))

    set_views(app, ["Left", "Right"])
    set_views(app, ["Left", "Center"])
    expected = {"Left": "Dot3Left", "Center": "Dot3Right"}
    natronheadless.check(connections(join3) == expected, "after Right was renamed Center: %r" % connections(join3))
    set_views(app, ["Left", "Right"])  # the undo of the rename
    expected = {"Left": "Dot3Left", "Right": "Dot3Right"}
    natronheadless.check(connections(join3) == expected, "after the undo of the rename: %r" % connections(join3))
    natronheadless.check(chosen3() == (0, "Left"), "OneView after the undo of the rename: %r" % (chosen3(),))
    set_views(app, ["Left", "Center", "Right"])  # the undo of the removal
    expected = {"Left": "Dot3Left", "Center": "Dot3Center", "Right": "Dot3Right"}
    natronheadless.check(connections(join3) == expected, "after the undo of the removal: %r" % connections(join3))
    natronheadless.check(chosen3() == (1, "Center"), "OneView after the undo of the removal: %r" % (chosen3(),))

    # a view removed, then the view that replaced it on OneView removed or renamed, then both undone: the first
    # removed view gets its node and OneView back
    for n, (second, label) in enumerate(((["Right"], "Left was removed"), (["Top", "Right"], "Left was renamed Top"))):
        set_views(app, ["Left", "Center", "Right"])
        join4 = app.createNode("fr.inria.built-in.JoinViews")
        for i in range(join4.getMaxInputCount()):
            dot = app.createNode("fr.inria.built-in.Dot")
            dot.setScriptName("Dot%d%s" % (4 + n, join4.getInputLabel(i)))
            natronheadless.check(join4.connectInput(i, dot), "cannot connect %s" % join4.getInputLabel(i))
        one4 = app.createNode("fr.inria.built-in.OneView")
        view4 = one4.getParam("view")
        view4.setValue(1)  # Center

        def chosen4():
            return (view4.getValue(), view4.getOption(view4.getValue()))

        set_views(app, ["Left", "Right"])
        natronheadless.check(chosen4() == (0, "Left"), "OneView after Center was removed: %r" % (chosen4(),))
        set_views(app, second)
        natronheadless.check(chosen4() == (0, second[0]), "OneView after %s: %r" % (label, chosen4()))
        set_views(app, ["Left", "Right"])  # the undo of the second edit
        natronheadless.check(chosen4() == (0, "Left"), "OneView after the undo of: %s: %r" % (label, chosen4()))
        set_views(app, ["Left", "Center", "Right"])  # the undo of the removal of Center
        expected = dict((name, "Dot%d%s" % (4 + n, name)) for name in ("Left", "Center", "Right"))
        natronheadless.check(connections(join4) == expected,
                             "after %s, both undone: %r" % (label, connections(join4)))
        natronheadless.check(chosen4() == (1, "Center"), "OneView after %s, both undone: %r" % (label, chosen4()))

    # a view removed, another one renamed to its name and removed too, then the three edits undone: the renamed view
    # gets its node back (or stays disconnected), OneView stays on the main view, then the first removed view gets its
    # node and OneView back
    for n, connect_right in enumerate((True, False)):
        set_views(app, ["Left", "Center", "Right"])
        join6 = app.createNode("fr.inria.built-in.JoinViews")
        for i in range(join6.getMaxInputCount()):
            if join6.getInputLabel(i) == "Right" and not connect_right:
                continue
            dot = app.createNode("fr.inria.built-in.Dot")
            dot.setScriptName("Dot%d%s" % (6 + n, join6.getInputLabel(i)))
            natronheadless.check(join6.connectInput(i, dot), "cannot connect %s" % join6.getInputLabel(i))
        one6 = app.createNode("fr.inria.built-in.OneView")
        view6 = one6.getParam("view")
        view6.setValue(1)  # Center

        def chosen6():
            return (view6.getValue(), view6.getOption(view6.getValue()))

        def dot6(name):
            return "Dot%d%s" % (6 + n, name) if connect_right or name != "Right" else None

        set_views(app, ["Left", "Right"])
        set_views(app, ["Left", "Center"])  # Right renamed Center
        set_views(app, ["Left"])  # the renamed view removed
        natronheadless.check(chosen6() == (0, "Left"),
                             "OneView after the renamed view was removed: %r" % (chosen6(),))
        set_views(app, ["Left", "Center"])  # the undo of the second removal
        expected = {"Left": dot6("Left"), "Center": dot6("Right")}
        natronheadless.check(connections(join6) == expected,
                             "after the undo of the second removal: %r" % connections(join6))
        natronheadless.check(chosen6() == (0, "Left"),
                             "OneView after the undo of the second removal: %r" % (chosen6(),))
        set_views(app, ["Left", "Right"])  # the undo of the rename
        expected = {"Left": dot6("Left"), "Right": dot6("Right")}
        natronheadless.check(connections(join6) == expected, "after the undo of the rename: %r" % connections(join6))
        natronheadless.check(chosen6() == (0, "Left"), "OneView after the undo of the rename: %r" % (chosen6(),))
        set_views(app, ["Left", "Center", "Right"])  # the undo of the first removal
        expected = {"Left": dot6("Left"), "Center": dot6("Center"), "Right": dot6("Right")}
        natronheadless.check(connections(join6) == expected,
                             "after the undo of the first removal: %r" % connections(join6))
        natronheadless.check(chosen6() == (1, "Center"),
                             "OneView after the undo of the first removal: %r" % (chosen6(),))

    # a view removed, another one renamed to its name, then the chosen view and the renamed one removed together (one
    # edit of the table), then the three edits undone: the undo of the edit that removed two views takes both back
    set_views(app, ["Left", "Center", "Right", "Top"])
    join8 = app.createNode("fr.inria.built-in.JoinViews")
    for i in range(join8.getMaxInputCount()):
        dot = app.createNode("fr.inria.built-in.Dot")
        dot.setScriptName("Dot8" + join8.getInputLabel(i))
        natronheadless.check(join8.connectInput(i, dot), "cannot connect %s" % join8.getInputLabel(i))
    one8 = app.createNode("fr.inria.built-in.OneView")
    view8 = one8.getParam("view")
    view8.setValue(1)  # Center

    def chosen8():
        return (view8.getValue(), view8.getOption(view8.getValue()))

    set_views(app, ["Left", "Right", "Top"])
    set_views(app, ["Left", "Center", "Top"])  # Right renamed Center
    natronheadless.check(chosen8() == (0, "Left"), "OneView after Right was renamed Center: %r" % (chosen8(),))
    set_views(app, ["Top"])  # Left and the renamed view removed together
    natronheadless.check(chosen8() == (0, "Top"), "OneView after the removal of two views: %r" % (chosen8(),))
    set_views(app, ["Left", "Center", "Top"])  # the undo of the removal of two views
    expected = {"Left": "Dot8Left", "Center": "Dot8Right", "Top": "Dot8Top"}
    natronheadless.check(connections(join8) == expected,
                         "after the undo of the removal of two views: %r" % connections(join8))
    natronheadless.check(chosen8() == (0, "Left"),
                         "OneView after the undo of the removal of two views: %r" % (chosen8(),))
    set_views(app, ["Left", "Right", "Top"])  # the undo of the rename
    natronheadless.check(chosen8() == (0, "Left"), "OneView after the undo of the rename: %r" % (chosen8(),))
    set_views(app, ["Left", "Center", "Right", "Top"])  # the undo of the first removal
    expected = {"Left": "Dot8Left", "Center": "Dot8Center", "Right": "Dot8Right", "Top": "Dot8Top"}
    natronheadless.check(connections(join8) == expected,
                         "after the undo of the first removal: %r" % connections(join8))
    natronheadless.check(chosen8() == (1, "Center"),
                         "OneView after the undo of the first removal: %r" % (chosen8(),))

natronheadless.run(main)
