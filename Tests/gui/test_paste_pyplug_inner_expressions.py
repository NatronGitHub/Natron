# A paste of a PyPlug or Group node together with other nodes (#3029, https://github.com/NatronGitHub/Natron/issues/3029):
# an expression or a link inside it that names a pasted top-level node names its copy, whatever the order of the copied
# nodes, and one that names a node inside it names the node of the copy, not the original's, nor the copy of a pasted
# top-level node of the same name. The script of a PyPlug makes its nodes, then the copied state of each replaces the
# script's (#2541); the expressions were restored without the new names, so that a copied expression named the
# original node. Inside the PyPlug, an expression names a top-level node as app.<name>, and a node of the PyPlug by its
# bare name or as thisGroup.<name>: only the first are renamed, where the name is a whole name (RefNode, not in
# RefNode10), and only in a paste at the top level. The links of the tracks of a multi-instance node (TrackerPM) are
# restored as the node's, and a link that the paste can't restore is in the error log, which the paste shows. The
# PyPlug is Tests/data/pyplugs/NatronTestInnerValues.py (NATRON_PLUGIN_PATH, set by Tests/CMakeLists.txt), with an
# inner Merge node named Other and a Roto node named Roto, whose opacity follows the PyPlug's "amount" parameter.
import NatronEngine

from natrontest import *

PYPLUG = "fr.natron.test.InnerValues"
MERGE = "net.sf.openfx.MergePlugin"
TRACKER_PM = "net.sf.openfx.TrackerPM"

require_plugin("net.sf.openfx.RotoPlugin")
require_plugin(MERGE)
require_plugin(TRACKER_PM)
check(PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)


def merge(name):
    node = app.createNode(MERGE)
    node.setScriptName(name)
    return node


def paste(nodes):
    """Copies nodes, in that order, and pastes them: returns the copy of each, by the name of its node."""
    app.clearSelection()
    for n in nodes:
        app.selectNode(n, False)
    app.copySelectedNodes()
    before = set(n.getScriptName() for n in app.getChildren())
    app.pasteNodes()
    wait_idle()
    # (app.getChildren() also lists the nodes inside the pasted PyPlug, which are not top-level nodes)
    new = [n for n in app.getChildren() if n.getScriptName() not in before and "." not in n.getScriptName()
           and app.getNode(n.getScriptName()) is not None]
    copies = {}
    for n in nodes:
        found = [c for c in new if c.getPluginID() == n.getPluginID()
                 and c.getScriptName().rstrip("0123456789_") == n.getScriptName().rstrip("0123456789_")]
        check(len(found) == 1, "the paste of %s made %r" % (n.getScriptName(), [c.getScriptName() for c in new]))
        copies[n.getScriptName()] = found[0]
    return copies


def destroy(nodes):
    for n in nodes:
        n.destroy()
    wait_idle()


def inner(node, name):
    found = app.getNode(node.getScriptName() + "." + name)
    check(found is not None, "%s has no node %s" % (node.getScriptName(), name))
    return found


def expression_case(expr, others, expected):
    """Other.mix of a new PyPlug node has the expression expr, which may name the top-level Merge nodes others; the
    PyPlug is pasted with others[0], before it and after it; expected(copy of others[0]) is the pasted expression."""
    tops = [merge(name) for name in others]
    node = app.createNode(PYPLUG, 1)
    check(node is not None, "createNode(%s) failed" % PYPLUG)
    wait_idle()
    inner(node, "Other").getParam("mix").setExpression(expr, False)
    wait_idle()
    for order in ((node, tops[0]), (tops[0], node)):
        copies = paste(order)
        ref_copy = copies[tops[0].getScriptName()].getScriptName()
        check(ref_copy != tops[0].getScriptName(), "the copy of %s kept its name" % ref_copy)
        got = inner(copies[node.getScriptName()], "Other").getParam("mix").getExpression(0)[0]
        check(got == expected(ref_copy), "%r, pasted with %s first: the copied expression is %r, not %r"
              % (expr, order[0].getScriptName(), got, expected(ref_copy)))
        destroy(copies.values())
    destroy(tops + [node])


# a top-level node, as app.<name>: the copy of RefNode
expression_case("app.RefNode.mix.get()", ["RefNode"], lambda ref: "app.%s.mix.get()" % ref)
# a node inside the PyPlug, Roto, which a pasted top-level node is named too: not renamed
expression_case("Roto.opacity.get() + thisGroup.Roto.opacity.get()", ["Roto"],
                lambda ref: "Roto.opacity.get() + thisGroup.Roto.opacity.get()")
# RefNode10, which is not pasted, while RefNode is: only the whole name RefNode is renamed
expression_case("app.RefNode10.mix.get() + app.RefNode.mix.get()", ["RefNode", "RefNode10"],
                lambda ref: "app.RefNode10.mix.get() + app.%s.mix.get()" % ref)


QtCore, _, QtWidgets = qt_modules()


def hide_logs():
    for w in top_level_widgets():
        if w.metaObject().className().endswith("LogWindow"):
            w.hide()
    QtCore.QCoreApplication.processEvents()


def log_lines(text):
    """The lines of the visible Project Errors Log windows (Natron::LogWindow) that have text."""
    return [line for w in top_level_widgets()
            if w.metaObject().className().endswith("LogWindow") and w.isVisible()
            for b in w.findChildren(QtWidgets.QTextBrowser)
            for line in b.toPlainText().splitlines() if text in line]


def link_case(what, follower, master, nodes, check_copy):
    """The parameter follower follows master; nodes are pasted in both orders, and check_copy(copies, the name of the
    first node) sets the values and checks the copied follower. No link of the paste fails."""
    check(follower.slaveTo(master, 0, 0), "%s: slaveTo() failed" % what)
    wait_idle()
    for order in (nodes, list(reversed(nodes))):
        hide_logs()
        copies = paste(order)
        failed = log_lines("Could not restore")
        check(not failed, "%s, pasted with %s first: %r" % (what, order[0].getScriptName(), failed))
        check_copy(copies, order[0].getScriptName())
        destroy(copies.values())


# The links. Other.mix of the PyPlug follows the mix of the top-level RefNode: its copy follows the copy of RefNode.
ref = merge("RefNode")
roto_named = merge("Roto")
to_ref = app.createNode(PYPLUG, 1)
to_roto = app.createNode(PYPLUG, 1)
wait_idle()
for n in (to_ref, to_roto):
    inner(n, "Other").getParam("mix").setExpression("", False)  # the script's
ref.getParam("mix").set(0.75)


def check_ref(copies, first):
    copies["RefNode"].getParam("mix").set(0.25)
    wait_idle()
    got = inner(copies[to_ref.getScriptName()], "Other").getParam("mix").getValue()
    check(abs(got - 0.25) < 1e-6, "pasted with %s first: the copied link gives %g, not the copy of RefNode's 0.25"
          % (first, got))


link_case("a link to RefNode", inner(to_ref, "Other").getParam("mix"), ref.getParam("mix"),
          [to_ref, ref], check_ref)

# Other.mix of a second PyPlug node follows the opacity of its own Roto node (a constant), while a pasted top-level node
# is named Roto too: the copy follows the copy's Roto, not the original's, nor the copy of the top-level Roto.
roto_opacity = inner(to_roto, "Roto").getParam("opacity")
roto_opacity.setExpression("", False)  # the script's: thisGroup.amount
roto_opacity.set(0.3)
roto_named.getParam("mix").set(0.9)


def check_sibling(copies, first):
    inner(copies[to_roto.getScriptName()], "Roto").getParam("opacity").set(0.35)
    roto_opacity.set(0.65)
    copies["Roto"].getParam("mix").set(0.15)
    wait_idle()
    got = inner(copies[to_roto.getScriptName()], "Other").getParam("mix").getValue()
    roto_opacity.set(0.3)
    check(abs(got - 0.35) < 1e-6, "pasted with %s first: the copied link gives %g, not the opacity of the copy's"
          " Roto, 0.35 (0.65: the original's; 0.15: the copy of the top-level Roto)" % (first, got))


link_case("a link to the PyPlug's Roto", inner(to_roto, "Other").getParam("mix"), roto_opacity,
          [to_roto, roto_named], check_sibling)
destroy([to_ref, to_roto])

# The same in a Group, which the paste makes as it was copied: Other.mix has an expression that names the top-level
# RefNode and the Group's Roto, pasted with RefNode and a top-level node named Roto too (the bare name Roto stays the
# Group's), and a second Group's Other.mix follows its Roto.mix.
GROUP = "fr.inria.built-in.Group"


def group_with_merges(name, parent=None):
    group = app.createNode(GROUP, -1, parent) if parent else app.createNode(GROUP)
    group.setScriptName(name)
    for inner_name in ("Other", "Roto"):
        merge_node = app.createNode(MERGE, -1, group)
        merge_node.setScriptName(inner_name)
    wait_idle()
    return group


group = group_with_merges("Grp")
inner(group, "Other").getParam("mix").setExpression("app.RefNode.mix.get() * Roto.mix.get()", False)
wait_idle()
for order in ((group, ref, roto_named), (roto_named, ref, group)):
    copies = paste(order)
    ref_copy = copies["RefNode"].getScriptName()
    got = inner(copies["Grp"], "Other").getParam("mix").getExpression(0)[0]
    expected = "app.%s.mix.get() * Roto.mix.get()" % ref_copy
    check(got == expected, "a Group pasted with %s first: the copied expression is %r, not %r"
          % (order[0].getScriptName(), got, expected))
    destroy(copies.values())
destroy([group])

linked = group_with_merges("Linked")
linked_roto = inner(linked, "Roto").getParam("mix")
linked_roto.set(0.3)


def check_group_sibling(copies, first):
    inner(copies["Linked"], "Roto").getParam("mix").set(0.35)
    linked_roto.set(0.65)
    copies["Roto"].getParam("mix").set(0.15)
    wait_idle()
    got = inner(copies["Linked"], "Other").getParam("mix").getValue()
    linked_roto.set(0.3)
    check(abs(got - 0.35) < 1e-6, "a Group pasted with %s first: the copied link gives %g, not the mix of the copy's"
          " Roto, 0.35 (0.65: the original's; 0.15: the copy of the top-level Roto)" % (first, got))


link_case("a link to the Group's Roto", inner(linked, "Other").getParam("mix"), linked_roto,
          [linked, roto_named], check_group_sibling)
destroy([linked])

# A paste into a Group: app.<name> names a top-level node, which the paste doesn't make, even when a node of the same
# name is pasted in the Group (RefNode in Box): it stays app.RefNode.
box = app.createNode(GROUP)
box.setScriptName("Box")
box_ref = app.createNode(MERGE, -1, box)
box_ref.setScriptName("RefNode")
nested = group_with_merges("Nested", box)
app.getNode("Box.Nested.Other").getParam("mix").setExpression("app.RefNode.mix.get()", False)
wait_idle()
for order in ((nested, box_ref), (box_ref, nested)):
    app.clearSelection(box)
    for n in order:
        app.selectNode(n, False)
    app.copySelectedNodes(box)
    before = set(n.getScriptName() for n in box.getChildren())
    app.pasteNodes(box)
    wait_idle()
    new = [n for n in box.getChildren() if n.getScriptName() not in before]
    pasted = [n for n in new if n.getPluginID() == GROUP]
    check(len(pasted) == 1 and len(new) == 2, "the paste in Box made %r" % [n.getScriptName() for n in new])
    got = app.getNode("Box.%s.Other" % pasted[0].getScriptName()).getParam("mix").getExpression(0)[0]
    check(got == "app.RefNode.mix.get()", "pasted in Box with %s first: the copied expression is %r"
          % (order[0].getScriptName(), got))
    destroy(new)
destroy([box])

# The tracks of a multi-instance node (an OpenFX tracker, e.g. TrackerPM, which is created only so): a link of a
# track to the top-level RefNode follows the copy of RefNode.
tracker = app.createNode(TRACKER_PM)
tracker.setScriptName("Tracks")
track = app.createNode(TRACKER_PM, -1, None, {"CreateNodeArgsPropMultiInstanceParentName":
                                              NatronEngine.StringNodeCreationProperty("Tracks")})
check(track is not None, "no track made")
track_name = track.getScriptName()
wait_idle()
params = [p for p in track.getParams() if isinstance(p, NatronEngine.DoubleParam) and p.getNumDimensions() == 1]
check(params, "the track has no one-dimension DoubleParam")
param_name = params[0].getScriptName()


def check_track(copies, first):
    copies["RefNode"].getParam("mix").set(0.25)
    wait_idle()
    # (app.getChildren() doesn't list the tracks of a multi-instance node, which are named after it)
    tops = set(c.getScriptName() for c in app.getChildren())
    tracks = [t for t in (app.getNode("Tracks_%d" % i) for i in range(1, 20))
              if t is not None and t.getScriptName() not in tops and t.getScriptName() != track_name]
    check(len(tracks) == 1, "pasted with %s first: the copied tracks are %r"
          % (first, [n.getScriptName() for n in tracks]))
    got = tracks[0].getParam(param_name).getValue()
    check(abs(got - 0.25) < 1e-6, "pasted with %s first: the link of the copied track gives %g, not the copy of"
          " RefNode's 0.25" % (first, got))


link_case("a link of a track", track.getParam(param_name), ref.getParam("mix"),
          [tracker, ref], check_track)

# A link that can't be restored (its node is gone) is in the error log, which the paste shows.
gone = merge("Gone")
follower = merge("Follower")
check(follower.getParam("mix").slaveTo(gone.getParam("mix"), 0, 0), "slaveTo(Gone.mix)")
wait_idle()
app.clearSelection()
app.selectNode(follower, True)
app.copySelectedNodes()
destroy([gone])
hide_logs()
before = set(n.getScriptName() for n in app.getChildren())
app.pasteNodes()
wait_idle()
check(log_lines("Could not restore the link of"), "the paste shows no error log about the link to Gone")
destroy([n for n in app.getChildren() if n.getScriptName() not in before] + [follower])
print("the expressions and links inside a pasted PyPlug or Group name the copies of the pasted nodes")
