# A drag of the clip of a group in the Dope Sheet moves the keyframes of the nodes inside it, those of the shapes and
# strokes of a Roto or RotoPaint node too (#3144): the keyframes of the selected ones, or of all of them when none is
# selected, as the Dope Sheet of the reference host moves the keyframes of the shapes that it lists under a Roto node.
# Each moved item keeps its own keyframes, moved: those of its parameters (here the opacity) and those of its points.
# A selected shape that kept its own value keeps it, and an unselected one keeps its keyframes where they are when
# others are selected. The drag used to move the keyframes of the Roto node's parameters, which show the selected
# shapes' values: only the selected shapes' keyframes moved, a selected shape that kept its own value got the first
# one's moved animation, and the points' keyframes stayed.
# The node's Opacity shows the moved keyframes of the shape that follows it. When the selected shapes all follow it
# (after an edit of the node's Opacity), each one gets its keyframes moved.
# A selected layer moves the items under it, once each (the Roto panel selects the layer and its items, so the
# selection lists them twice).
# The selection stays when the Roto panel is closed: the drag then moves the selected shapes. It is cleared when the
# panel opens again, so a drag then moves every shape. Both as in the reference host, whose Dope Sheet moves the
# selected shapes of a Roto node whose panel is closed (listed through its "dope sheet" box) and lists every shape
# once the panel is opened again.
# Two drags with different selections are two undo steps (they were merged into one, whose undo moved the first
# drag's shapes by the sum of the two moves).
# Each drag is undone (the items get their keyframes and values back, B its own 0.7), redone and undone again.
import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

ROTOPAINT = "fr.inria.built-in.RotoPaint"
DS = "dopeSheetEditor"  # the keyframe view of the Dope Sheet: x is a time, y the row y (getTreeItemPosition)
DS_TREE = "DopeSheetHierarchy"
FRAMES = (1, 3, 6, 8, 10, 11, 13, 15, 20)
DT = 5

require_plugin(GENERATOR)


def opacity(item):
    return item.getParam("opacity")


def state(item):
    """The opacity of item at each of FRAMES, the times of its opacity's keyframes and those of its points (none for a
    stroke)."""
    p = opacity(item)
    points = sorted(item.getKeyframes()) if hasattr(item, "getKeyframes") else []
    return ([p.getValueAtTime(t) for t in FRAMES], [t for t, _ in key_frames(p)], points)


def shifted(s, dt):
    """state() of an item whose keyframes moved by dt: the values of an animated opacity are checked apart (None)."""
    values, opacity_keys, point_keys = s
    return (None if opacity_keys else values, [t + dt for t in opacity_keys], [t + dt for t in point_keys])


def matches(actual, expected):
    """Whether actual equals expected, the opacity values excepted when expected has None for them."""
    return actual[1:] == expected[1:] and (expected[0] is None or actual[0] == expected[0])


group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "createNode(Group) failed")
roto = app.createNode(ROTOPAINT, -1, group)
check(roto is not None, "createNode(%s) in the group failed" % ROTOPAINT)
roto.setScriptName("InnerRoto")  # settings_panel() finds a panel by the end of its name
gen = app.createNode(GENERATOR, -1, group)
check(gen is not None, "createNode(%s) in the group failed" % GENERATOR)
par = gen.getParam("par")
for t, v in ((1, 1.0), (6, 2.0), (10, 3.0)):
    par.setValueAtTime(v, t)

context = roto.getRotoContext()
a = context.createRectangle(100., 100., 50., 1)
b = context.createRectangle(200., 100., 50., 1)
check(a is not None and b is not None, "createRectangle() failed")
# the points of each shape have keyframes at 1 (the shape's frame) and 6
for shape in (a, b):
    shape.movePointByIndex(0, 6, 10., 0.)
    check(sorted(shape.getKeyframes()) == [1.0, 6.0], "the keyframes of %s: %r"
          % (shape.getLabel(), sorted(shape.getKeyframes())))
# A's opacity: keyframes at 1, 6 and 10; B's: 0.7
for t, v in ((1, 0.3), (6, 0.4), (10, 0.5)):
    opacity(a).setValueAtTime(v, t)
opacity(b).set(0.7)
# a paint stroke, its opacity animated (0.2 at 2, 0.9 at 8)
stroke = context.createStroke(NatronEngine.Natron.RotoStrokeType.eRotoStrokeTypeSolid)
check(stroke is not None, "createStroke() failed")
context.getBaseLayer().addItem(stroke)
stroke.addStroke([(100., 300., 1., 0.), (150., 320., 0.75, 0.04), (200., 300., 0.5, 0.09)])
opacity(stroke).setValueAtTime(0.2, 2)
opacity(stroke).setValueAtTime(0.9, 8)
# a layer L1 holding a shape C: point keyframes at 1 and 6, opacity keyframes 0.1 at 2 and 0.8 at 8
c = context.createRectangle(300., 100., 50., 1)
check(c is not None, "createRectangle() failed")
c.setLabel("C")
c.movePointByIndex(0, 6, 10., 0.)
for t, v in ((2, 0.1), (8, 0.8)):
    opacity(c).setValueAtTime(v, t)
layer = context.createLayer()
check(layer is not None, "createLayer() failed")
layer.setLabel("L1")
context.getBaseLayer().removeItem(c)
layer.addItem(c)
check(c.getParentLayer() is not None and c.getParentLayer().getLabel() == "L1", "C is not in the layer L1")
ITEMS = (a, b, stroke, c)

open_settings_panel(group)
for member in (gen, roto):
    open_panel_in_group(group.getScriptName(), member)


def drag():
    """Drag the group's clip by DT in the Dope Sheet: one more undo step."""
    show_tab("DopeSheetEditor")
    NatronGuiTest.sendKey(DS, "Ctrl+A")
    NatronGuiTest.sendKey(DS, "F")  # frame the keyframes
    wait_idle()
    clip = NatronGuiTest.getDopeSheetClip(group.getScriptName())
    check(clip is not None and clip[1] > clip[0], "the clip of the group in the Dope Sheet is %r" % (clip,))
    y = NatronGuiTest.getTreeItemPosition(DS_TREE, group.getLabel())[1]
    middle = (clip[0] + clip[1]) / 2.0
    click(DS, clip[1] + 20, y)  # no keyframe selected
    n = undo_index(DS)
    NatronGuiTest.drag(DS, middle, y, middle + DT, y, steps=10)
    wait_idle()
    check(undo_index(DS) == n + 1, "the drag is not one undo step")
    show_tab("nodeGraph")


def states():
    return {item.getLabel(): state(item) for item in ITEMS}


def check_states(expected, what):
    for item in ITEMS:
        name = item.getLabel()
        check(matches(state(item), expected[name]), "%s: %s is %r, not %r" % (what, name, state(item), expected[name]))


def node_keys():
    return [t for t, _ in key_frames(opacity(roto))]


def drag_group(selection, moved, what, follower=None, close_panel=False):
    """With selection selected in the Roto panel (None: the current selection), drag the group's clip by DT: the
    items of moved get their keyframes moved, the others keep theirs and their values; then the undo, redo and second
    undo. follower: the shape whose opacity the node's Opacity shows; close_panel: the Roto panel is closed during the
    drag."""
    if selection is not None:
        select_roto_shapes(roto, selection)
    before = states()
    node_before = node_keys()
    gen_before = [t for t, _ in key_frames(par)]
    if close_panel:
        close_settings_panel(roto)
    drag()
    gen_after = [t for t, _ in key_frames(par)]
    check(gen_after == [t + DT for t in gen_before], "%s: the generator's keyframes moved from %r to %r"
          % (what, gen_before, gen_after))
    after = states()
    expected = {item.getLabel(): (shifted(before[item.getLabel()], DT) if item in moved else before[item.getLabel()])
                for item in ITEMS}
    check_states(expected, what)
    # a moved animated opacity has its former values DT later
    for item in moved:
        old, new = before[item.getLabel()][0], after[item.getLabel()][0]
        for i, t in enumerate(FRAMES):
            if t + DT in FRAMES:
                check(new[FRAMES.index(t + DT)] == old[i], "%s: the opacity of %s at %d is %r, not %r"
                      % (what, item.getLabel(), t + DT, new[FRAMES.index(t + DT)], old[i]))
    if follower is not None:
        check(node_keys() == after[follower.getLabel()][1], "%s: the node's Opacity has keyframes at %r, not at %r as "
              "%s" % (what, node_keys(), after[follower.getLabel()][1], follower.getLabel()))
    undo(DS)
    check_states(before, "the undo of " + what)
    check([t for t, _ in key_frames(par)] == gen_before, "the undo of %s: the generator's keyframes are %r"
          % (what, key_frames(par)))
    if follower is not None:
        check(node_keys() == node_before, "the undo of %s: the node's Opacity has keyframes at %r, not at %r"
              % (what, node_keys(), node_before))
    redo(DS)
    check_states(after, "the redo of " + what)
    if follower is not None:
        check(node_keys() == after[follower.getLabel()][1], "the redo of %s: the node's Opacity has keyframes at %r"
              % (what, node_keys()))
    undo(DS)
    check_states(before, "the second undo of " + what)
    if close_panel:
        open_panel_in_group(group.getScriptName(), roto)


drag_group([], ITEMS, "the drag with nothing selected")
drag_group([a], (a,), "the drag with A selected", follower=a)
drag_group([a, b], (a, b), "the drag with A and B selected")
drag_group([stroke], (stroke,), "the drag with the stroke selected")
drag_group([layer], (c,), "the drag with the layer L1 selected")
drag_group([b], (b,), "the drag with B selected and the Roto panel closed", close_panel=True)
selected = [i.getScriptName() for i in context.getSelectedItems()]
check(selected == [], "after the Roto panel opened again, the selected items are %r, not none" % selected)
drag_group(None, ITEMS, "the drag after the Roto panel opened again")

# A and B both follow the node's Opacity: an edit of it (0.6 at 3, a keyframe) gives its animation to both
select_roto_shapes(roto, [a, b])
opacity(roto).setValueAtTime(0.6, 3)
wait_idle()
check(state(a) == state(b), "after the edit of the node's Opacity, A is %r and B %r" % (state(a), state(b)))
drag_group(None, (a, b), "the drag with A and B following the node's Opacity")

# a drag with A selected, then one with B selected: two undo steps; the first undo moves B back, the second A
select_roto_shapes(roto, [a])
before = states()
drag()
select_roto_shapes(roto, [b])
drag()
expected = dict(before)
expected[a.getLabel()] = shifted(before[a.getLabel()], DT)
expected[b.getLabel()] = shifted(before[b.getLabel()], DT)
check_states(expected, "the drags with A, then B selected")
undo(DS)
expected[b.getLabel()] = before[b.getLabel()]
check_states(expected, "the undo of the drag with B selected")
undo(DS)
check_states(before, "the undo of the drag with A selected")
redo(DS)
expected[a.getLabel()] = shifted(before[a.getLabel()], DT)
check_states(expected, "the redo of the drag with A selected")
redo(DS)
expected[b.getLabel()] = shifted(before[b.getLabel()], DT)
check_states(expected, "the redo of the drag with B selected")
undo(DS)
undo(DS)
check_states(before, "the second undo of the drags with A, then B selected")
