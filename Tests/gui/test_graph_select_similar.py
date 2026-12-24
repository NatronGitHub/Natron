# Node Graph: Edit > Select Similar Nodes in the right-click menu (#103,
# https://github.com/NatronGitHub/Natron/issues/103) adds to the selection the nodes of the same plug-ins as the
# selected nodes: with a Dot selected, all the Dots; with a Dot and a generator, all the Dots and generators. Its
# shortcut is unassigned by default (the Shortcut Editor of the Preferences sets one).
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)

dots = [dot("Dot%d" % i, 150 * i, 0) for i in range(3)]
gens = []
for i in range(2):
    g = app.createNode(GENERATOR)
    g.setPosition(150 * i, 300)
    gens.append(g)
wait_idle()


def select_similar(selected):
    app.clearSelection()
    for n in selected:
        app.selectNode(n, True)
    wait_idle()
    NatronGuiTest.setDialogAnswers(["Edit/Select Similar Nodes"])
    click("NodeGraph", *node_center(selected[0]), button="right")
    wait_idle()
    return set(selected_names())


got = select_similar([dots[1]])
want = set(d.getScriptName() for d in dots)
check(got == want, "Select Similar from a Dot: %r, not %r" % (sorted(got), sorted(want)))
got = select_similar([dots[0], gens[1]])
want |= set(g.getScriptName() for g in gens)
check(got == want, "Select Similar from a Dot and a generator: %r, not %r" % (sorted(got), sorted(want)))
