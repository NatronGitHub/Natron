# Regression tests of the Dope Sheet bugs fixed by https://github.com/NatronGitHub/Natron/pull/2326 (part of
# https://github.com/NatronGitHub/Natron/issues/2316, the GUI test suite). Each check names the bug it guards;
# the functional tests of the Dope Sheet are test_dope_sheet_*.py.
# NatronGuiTest: timeout 300 (80 to 90 s on a 4-core Linux host under Xvfb, Debug -O1: 11 checks)
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

import natronrunner

DS = "dopeSheetEditor"  # the keyframes: x is a time, y the y of a row (getTreeItemPosition)
TREE = "DopeSheetHierarchy"

require_plugin(GENERATOR)
_tmp = tempfile.mkdtemp(prefix="natron-dope-sheet-regressions-")


def image_sequence():
    """img.0001.png ... img.0010.png (frames 1 to 10)."""
    path = os.path.join(_tmp, "img.####.png")
    if not os.path.exists(path.replace("####", "0001")):
        for f in range(1, 11):
            natronrunner.write_png(os.path.join(_tmp, "img.%04d.png" % f), 16, 16)
    return path


def require_reader():
    if "fr.inria.openfx.ReadPNG" not in natron.getPluginIDs():
        NatronGuiTest.skip("no PNG reader (openfx-io)")
    require_ocio()


def show(*nodes):
    for n in nodes:
        open_settings_panel(n)
    show_tab("DopeSheetEditor")
    # the frame range of the timeline (the sync button), which shows the first frames
    click("viewerTripleSync", 5, 5)
    click("viewerTripleSync", 5, 5)
    wait_idle()


def row_y(path):
    return NatronGuiTest.getTreeItemPosition(TREE, path)[1]


def scale_selection(y, keys_of):
    """Drags the right edge of the box of the selected keyframes by 4 frames (at the row at y): one "Scale keyframes"
    undo command (the scales of one drag are merged), undone exactly, redone exactly. keys_of() gives the keyframes to
    compare. Returns them after the scale."""
    before = keys_of()
    edge = 30 + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + DOPE_SHEET_HANDLE_WIDTH / 2.0) * frames_per_pixel(DS, y)
    n = undo_index(DS)
    NatronGuiTest.drag(DS, edge, y, edge + 4, y, steps=8)
    wait_idle()
    scaled = keys_of()
    check(scaled != before, "the drag did not scale the keyframes")
    stack = NatronGuiTest.getUndoStack(DS)
    check(undo_index(DS) == n + 1 and stack["commands"][-1] == "Scale keyframes",
          "the drag is not one \"Scale keyframes\" undo command: %r" % (stack,))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(keys_of() == before, "the undo of the scale left %r, not %r" % (keys_of(), before))
    redo(DS)
    check(keys_of() == scaled, "the redo of the scale left %r, not %r" % (keys_of(), scaled))
    return scaled


def check_scale_keeps_the_fixed_end():
    """A scale with the right (left) edge of the box of the selected keyframes was about the edge of the box, drawn
    half a keyframe outside the first (last) keyframe: that keyframe moved too (10 to 10.127). Its undo left the
    selected keys at their scaled times (the selection box stayed scaled, and the next drag at its edge was a move
    of the keyframe at 10 only), and its redo gave the state after the first step of the drag (the merged command
    kept the curves of the first step)."""
    gen = app.createNode(GENERATOR)
    par = gen.getParam("par")
    for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
        par.setValueAtTime(v, t)
    show(gen)
    row = "%s/%s" % (gen.getLabel(), par.getLabel())
    y = row_y(row)
    click_tree_item(TREE, row)  # selects its keyframes
    n = undo_index(DS)
    edge = 30 + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + DOPE_SHEET_HANDLE_WIDTH / 2.0) * frames_per_pixel(DS, y)
    NatronGuiTest.drag(DS, edge, y, edge + 4, y, steps=8)
    wait_idle()
    times = [t for t, _ in key_frames(par)]
    check(abs(times[0] - 10.0) < 1e-9 and times[2] > 31, "the scale from the right edge moved the first keyframe: %r" % times)
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(undo_index(DS) == n, "the scale is not one undo command: %r" % NatronGuiTest.getUndoStack(DS))
    scale_selection(y, lambda: key_frames(par))  # the same selection, after the undo
    gen.destroy()


def check_scale_on_two_rows():
    """A scale of keyframes on two rows was one undo command per mouse motion: the merge of the commands of a drag
    compared every row with the first row of the newer command."""
    gen = app.createNode(GENERATOR)
    par = gen.getParam("par")
    fps = gen.getParam("fps")
    for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
        par.setValueAtTime(v, t)
    for t, v in ((10, 5.0), (30, 6.0)):
        fps.setValueAtTime(v, t)
    show(gen)
    click_tree_item(TREE, gen.getLabel())  # the node row: the keyframes of both rows
    y = row_y("%s/%s" % (gen.getLabel(), par.getLabel()))
    scale_selection(y, lambda: (key_frames(par), key_frames(fps)))
    gen.destroy()


def check_drags_one_undo_step_each():
    """Two drags of the same keyframe, two scales of the same selection or two moves of the same selection, one after
    the other: the second merged into the first, so that Ctrl+Z undid both."""
    gen = app.createNode(GENERATOR)
    par = gen.getParam("par")
    for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
        par.setValueAtTime(v, t)
    show(gen)
    row = "%s/%s" % (gen.getLabel(), par.getLabel())
    y = row_y(row)
    click(DS, 50, y)  # clears the selection
    wait_idle()
    NatronGuiTest.drag(DS, 20, y, 23, y, steps=6)
    wait_idle()
    first = key_frames(par)
    check(first[1][0] == 23.0, "the first drag moved the keyframe at 20 to %r" % (first[1],))
    NatronGuiTest.drag(DS, 23, y, 25, y, steps=6)
    wait_idle()
    check(key_frames(par)[1][0] == 25.0, "the second drag moved the keyframe to %r" % (key_frames(par)[1],))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == first, "Ctrl+Z after two drags of a keyframe left %r, not %r" % (key_frames(par), first))

    click_tree_item(TREE, row)  # selects its keyframes
    edge = 30 + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + DOPE_SHEET_HANDLE_WIDTH / 2.0) * frames_per_pixel(DS, y)
    NatronGuiTest.drag(DS, edge, y, edge + 4, y, steps=8)
    wait_idle()
    scaled = key_frames(par)
    check(scaled != first, "the first scale did not scale the keyframes")
    edge = scaled[-1][0] + (DOPE_SHEET_KEYFRAME_HALF_WIDTH + DOPE_SHEET_HANDLE_WIDTH / 2.0) * frames_per_pixel(DS, y)
    NatronGuiTest.drag(DS, edge, y, edge + 4, y, steps=8)
    wait_idle()
    check(key_frames(par) != scaled, "the second scale did not scale the keyframes")
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == scaled, "Ctrl+Z after two scales left %r, not %r" % (key_frames(par), scaled))

    # the selection (the keyframes of the row) moved twice by a drag of one of its keyframes
    def moved_by(keys, dt):
        return [(t + dt, v) for t, v in keys]

    def close(a, b):
        return len(a) == len(b) and all(abs(x[0] - y[0]) < 1e-9 and abs(x[1] - y[1]) < 1e-9 for x, y in zip(a, b))

    x = scaled[1][0]
    NatronGuiTest.drag(DS, x, y, x + 2, y, steps=4)
    wait_idle()
    moved = key_frames(par)
    check(close(moved, moved_by(scaled, 2)),
          "the first move of the selection left %r, not %r" % (moved, moved_by(scaled, 2)))
    NatronGuiTest.drag(DS, x + 2, y, x + 4, y, steps=4)
    wait_idle()
    check(close(key_frames(par), moved_by(scaled, 4)), "the second move of the selection left %r" % (key_frames(par),))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == moved,
          "Ctrl+Z after two moves of the selection left %r, not %r" % (key_frames(par), moved))
    gen.destroy()


def check_clip_drags_one_undo_step_each():
    """Two drags of the same Read clip, two trims of the same end or two slips of the clip, one after the other: the
    second merged into the first, so that Ctrl+Z undid both."""
    require_reader()
    read = app.createNode("fr.inria.built-in.Read")
    read.getParam("filename").set(image_sequence())
    wait_idle()
    show(read)
    y = row_y(read.getLabel())
    name = read.getScriptName()
    check(NatronGuiTest.getDopeSheetClip(name) == (1.0, 11.0),
          "the clip of frames 1 to 10 is %r, not drawn from 1 to 11" % (NatronGuiTest.getDopeSheetClip(name),))
    NatronGuiTest.drag(DS, 5, y, 7, y, steps=4)
    wait_idle()
    check(NatronGuiTest.getDopeSheetClip(name) == (3.0, 13.0), "the first drag of the clip left it at %r"
          % (NatronGuiTest.getDopeSheetClip(name),))
    NatronGuiTest.drag(DS, 7, y, 9, y, steps=4)
    wait_idle()
    check(NatronGuiTest.getDopeSheetClip(name) == (5.0, 15.0), "the second drag of the clip left it at %r"
          % (NatronGuiTest.getDopeSheetClip(name),))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(NatronGuiTest.getDopeSheetClip(name) == (3.0, 13.0), "Ctrl+Z after two drags of the clip left it at %r, not "
          "(3, 13)" % (NatronGuiTest.getDopeSheetClip(name),))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(NatronGuiTest.getDopeSheetClip(name) == (1.0, 11.0), "the clip is at %r after the undo of its drags"
          % (NatronGuiTest.getDopeSheetClip(name),))

    # the left end dragged by 2 frames, twice
    first = read.getParam("firstFrame")
    handle = DOPE_SHEET_HANDLE_WIDTH / 2.0 * frames_per_pixel(DS, y)  # the middle of the handle, outside the drawn end
    NatronGuiTest.drag(DS, 1 - handle, y, 3 - handle, y, steps=4)
    wait_idle()
    check(first.get() == 3, "the first trim left First Frame at %d" % first.get())
    NatronGuiTest.drag(DS, 3 - handle, y, 5 - handle, y, steps=4)
    wait_idle()
    check(first.get() == 5, "the second trim left First Frame at %d" % first.get())
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(first.get() == 3, "Ctrl+Z after two trims left First Frame at %d, not 3" % first.get())

    # the right end dragged by 2 frames to the left, twice (the clip is drawn to Last Frame + 1)
    last = read.getParam("lastFrame")
    NatronGuiTest.drag(DS, 11 + handle, y, 9 + handle, y, steps=4)
    wait_idle()
    check(last.get() == 8, "the first right trim left Last Frame at %d" % last.get())
    NatronGuiTest.drag(DS, 9 + handle, y, 7 + handle, y, steps=4)
    wait_idle()
    check(last.get() == 6, "the second right trim left Last Frame at %d" % last.get())
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(last.get() == 8, "Ctrl+Z after two right trims left Last Frame at %d, not 8" % last.get())

    # two slips by 1 frame of the trimmed clip (frames 3 to 8 of 1 to 10), with a press just below the clip (the
    # handle of the slip): the y of the bottom of the row is found by drags down from its middle, each undone
    # (a move of the clip in the clip, a slip below it)
    def frames():
        return first.get(), last.get()

    clip = NatronGuiTest.getDopeSheetClip(name)
    slip_y = None
    for dy in range(2, 40, 2):
        NatronGuiTest.drag(DS, 6, y + dy, 7, y + dy, steps=2)
        wait_idle()
        moved, slipped = NatronGuiTest.getDopeSheetClip(name) != clip, frames() != (3, 8)
        if moved or slipped:
            NatronGuiTest.sendKey(DS, "Ctrl+Z")
            wait_idle()
            check(frames() == (3, 8) and NatronGuiTest.getDopeSheetClip(name) == clip,
                  "the undo of a drag at y + %d left the frames %r and the clip %r" % (dy, frames(), clip))
        if slipped:
            slip_y = y + dy
            break
    check(slip_y is not None, "no press below the clip slips it")
    NatronGuiTest.drag(DS, 6, slip_y, 7, slip_y, steps=2)
    wait_idle()
    check(frames() == (2, 7), "the first slip left the frames %r" % (frames(),))
    NatronGuiTest.drag(DS, 7, slip_y, 8, slip_y, steps=2)
    wait_idle()
    check(frames() == (1, 6), "the second slip left the frames %r" % (frames(),))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(frames() == (2, 7), "Ctrl+Z after two slips left the frames %r, not (2, 7)" % (frames(),))
    read.destroy()


def check_ctrl_double_click_on_its_row():
    """A Ctrl+double click on a parameter row added the keyframe to the rows selected in the tree (or showed "You
    must select at least one parameter dimension" when none was), not to the row clicked."""
    gen = app.createNode(GENERATOR)
    par = gen.getParam("par")
    fps = gen.getParam("fps")
    par.setValueAtTime(1.0, 10)
    fps.setValueAtTime(5.0, 10)
    show(gen)
    par_row = "%s/%s" % (gen.getLabel(), par.getLabel())
    fps_row = "%s/%s" % (gen.getLabel(), fps.getLabel())
    par_y = row_y(par_row)
    # nothing selected in the tree
    click(DS, 25, par_y)  # clears the selection
    double_click(DS, 12, par_y, modifiers="Ctrl")
    wait_idle()
    check([t for t, _ in key_frames(par)] == [10.0, 12.0], "a Ctrl+double click on the row of par at 12 gave %r"
          % (key_frames(par),))
    # another row selected in the tree
    click_tree_item(TREE, fps_row)
    double_click(DS, 14, par_y, modifiers="Ctrl")
    wait_idle()
    check([t for t, _ in key_frames(par)] == [10.0, 12.0, 14.0], "a Ctrl+double click on the row of par at 14, with fps "
          "selected in the tree, gave par %r" % (key_frames(par),))
    check(key_frames(fps) == [(10.0, 5.0)], "a Ctrl+double click on the row of par changed fps: %r" % (key_frames(fps),))
    gen.destroy()


def check_trim_follows_the_mouse():
    """A trim of a Read clip moved its end to the frame under the mouse only when the motion since the press, rounded,
    changed, so it stopped one frame short (the start dragged to 4 went to 3); its redo stopped one step short; and
    the end must move by the motion since the press (a 1-pixel drag trims nothing)."""
    require_reader()
    read = app.createNode("fr.inria.built-in.Read")
    read.getParam("filename").set(image_sequence())
    wait_idle()
    show(read)
    y = row_y(read.getLabel())
    first, last = read.getParam("firstFrame"), read.getParam("lastFrame")
    check((first.get(), last.get()) == (1, 10), "the Read reads frames %r" % ((first.get(), last.get()),))
    check(NatronGuiTest.getDopeSheetClip(read.getScriptName()) == (1.0, 11.0),
          "the clip of frames 1 to 10 is %r, not drawn from 1 to 11" % (NatronGuiTest.getDopeSheetClip(read.getScriptName()),))
    fpp = frames_per_pixel(DS, y)
    handle = DOPE_SHEET_HANDLE_WIDTH / 2.0 * fpp  # the middle of the handle, outside the drawn end

    def trim(x0, x1, what, expected):
        n = undo_index(DS)
        NatronGuiTest.drag(DS, x0, y, x1, y, steps=max(1, int(abs(x1 - x0) / fpp)))
        wait_idle()
        got = (first.get(), last.get())
        check(got == expected, "%s: the frames are %r, expected %r" % (what, got, expected))
        check(undo_index(DS) == n + (0 if expected == (1, 10) else 1), "%s: %d undo commands" % (what, undo_index(DS) - n))

    # a 1-pixel drag of an end trims nothing
    trim(11 + handle, 11 + handle + fpp, "a 1-pixel drag of the right end", (1, 10))
    trim(1 - handle, 1 - handle + fpp, "a 1-pixel drag of the left end", (1, 10))
    # the drawn end follows the mouse: the right end dragged by 3 frames to 8 (from 11), Last Frame 7
    trim(11 + handle, 8 + handle, "the right end dragged from 11 to 8", (1, 7))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check((first.get(), last.get()) == (1, 10), "the undo of the trim left %r" % ((first.get(), last.get()),))
    redo(DS)
    check((first.get(), last.get()) == (1, 7), "the redo of the trim left %r, not the end of the drag" % ((first.get(), last.get()),))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    # the left end dragged by 3 frames, to 4: First Frame 4
    trim(1 - handle, 4 - handle, "the left end dragged from 1 to 4", (4, 10))
    read.destroy()


def check_remove_param_with_selected_keys():
    """Effect.removeParam() of a user parameter whose keyframes were selected in the Dope Sheet: its row stayed until
    the next refreshUserParamsGUI(), and a click on the node's row failed an assertion
    (DopeSheetViewPrivate::isNearByKeyframe()). With the row made again, its selected keyframes stayed in the
    selection without their row, and the next walk of the selection failed another one (the removal of a node from
    the Dope Sheet, or its next paint). The row and its selected keyframes now go with the parameter."""
    other = app.createNode(GENERATOR)  # another node in the Dope Sheet, whose removal walks the selection
    other.getParam("par").setValueAtTime(1.0, 10)
    gen = app.createNode(GENERATOR)
    gen.getParam("par").setValueAtTime(1.0, 10)  # an animated parameter that stays: the node keeps its row
    param = gen.createDoubleParam("selectedValue", "Selected Value")
    for t, v in ((10, 1.0), (20, 3.0)):
        param.setValueAtTime(v, t)
    gen.refreshUserParamsGUI()
    wait_idle()
    show(other, gen)
    removed_row = "%s/%s" % (gen.getLabel(), param.getLabel())
    y = row_y(removed_row)
    click(DS, 50, y)  # clears the selection
    wait_idle()
    click(DS, 20, y)  # selects its keyframe at 20
    wait_idle()
    check(NatronGuiTest.getDopeSheetSelectionCount() == 1, "the click selected %d keyframes, not 1"
          % NatronGuiTest.getDopeSheetSelectionCount())
    check(gen.removeParam(param), "removeParam() failed")
    wait_idle()
    try:
        NatronGuiTest.getTreeItemPosition(TREE, removed_row)
        check(False, "the row of the removed parameter is still shown")
    except ValueError:
        pass
    other.destroy()  # its removal from the Dope Sheet walks the selected keyframes (before the click clears them)
    wait_idle()
    click(DS, 50, row_y(gen.getLabel()))  # a click on the node's row, which paints the Dope Sheet again
    wait_idle()
    gen.destroy()


def count_rows_named(tree, text):
    """The number of top-level rows of the tree with that object name whose text is text, hidden ones included: the
    rows of the nodes of that label (a node of a group is nested in the Dope Sheet, under its group's row; none is
    counted here), not the rows of parameters of that label. Read through the model: a topLevelItem() wrapper stays
    with the tree's wrapper, which find_widgets() keeps, and outlives its row; a node made later at its address came
    back from createNode() as that QTreeWidgetItem (see tree_rows())."""
    trees = find_widgets(lambda w: w.objectName() == tree)
    check(len(trees) == 1, "%d trees named %s" % (len(trees), tree))
    model = trees[0].model()
    return sum(1 for row in range(model.rowCount()) if model.index(row, 0).data() == text)


def check_closed_panel_keeps_its_rows_out():
    """Effect.removeParam() of an animated parameter, or refreshUserParamsGUI(), on a node whose settings panel is
    closed: the Dope Sheet (and, through refreshUserParamsGUI(), the Curve Editor) made the rows of the node again,
    although they hold only the nodes whose panel is open, and opening the panel then added a second row for the
    node. A node whose panel is closed now stays out of both."""
    gen = app.createNode(GENERATOR)
    gen.getParam("par").setValueAtTime(1.0, 10)
    removed = gen.createDoubleParam("closedValue", "Closed Value")
    removed.setValueAtTime(1.0, 10)
    removed.setValueAtTime(3.0, 20)
    gen.refreshUserParamsGUI()
    wait_idle()
    show(gen)
    label = gen.getLabel()
    trees = (TREE, "CurveEditorTree")
    for tree in trees:
        check(count_rows_named(tree, label) == 1, "%s has %d rows for the node with its panel open"
              % (tree, count_rows_named(tree, label)))
    close_settings_panel(gen)
    failures = []
    for what, edit in (("removeParam()", lambda: check(gen.removeParam(removed), "removeParam() failed")),
                       ("refreshUserParamsGUI()", gen.refreshUserParamsGUI)):
        edit()
        wait_idle()
        for tree in trees:
            n = count_rows_named(tree, label)
            if n:
                failures.append("after %s with the panel closed, %s has %d rows for the node" % (what, tree, n))
    open_settings_panel(gen)
    for tree in trees:
        n = count_rows_named(tree, label)
        if n != 1:
            failures.append("after the panel was opened again, %s has %d rows for the node, not 1" % (tree, n))
    check(not failures, "; ".join(failures))
    gen.destroy()


def check_panel_created_closed_has_no_rows():
    """A node whose settings panel is created closed (the Output node of a Group; also the nodes of a PyPlug) was put
    into the Curve Editor and the Dope Sheet when the panel was made (NodeGui::ensurePanelCreated()), and again when it
    opened: two rows. While closed, its rows were not made again when its parameters were, so they could hold deleted
    parameter GUIs. It now gets its rows when its panel opens, once."""
    group = app.createNode("fr.inria.built-in.Group")
    wait_idle()
    output = group.getNode("Output1")
    check(output is not None, "the Group has no Output1")
    output.setLabel("ClosedPanelOutput")  # a label of its own: the Output nodes of other groups are not counted
    label = output.getLabel()
    open_settings_panel(group)
    open_panel_in_group(group.getScriptName(), output)  # makes its panel, closed, then opens it
    # the Dope Sheet leaves Output nodes out (DopeSheet::addNode()); the Curve Editor shows them
    failures = []
    for tree, expected in ((TREE, 0), ("CurveEditorTree", 1)):
        n = count_rows_named(tree, label)
        if n != expected:
            failures.append("with its panel open, %s has %d rows for %s, not %d" % (tree, n, label, expected))
    close_settings_panel(output)
    for tree in (TREE, "CurveEditorTree"):
        n = count_rows_named(tree, label)
        if n:
            failures.append("with its panel closed again, %s has %d rows for %s" % (tree, n, label))
    check(not failures, "; ".join(failures))
    group.destroy()


def check_undo_after_destroy():
    """Ctrl+Z in the Dope Sheet after Effect.destroy() of a Read whose clip it had moved, or that it had renamed (N):
    the undo command moved the clip of a node that was gone, or renamed it (a crash, also with assertions on). The
    history is now forgotten when it holds an edit of the destroyed node, and kept when it holds none."""
    gen = app.createNode(GENERATOR)
    par = gen.getParam("par")
    for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
        par.setValueAtTime(v, t)
    show(gen)
    y = row_y("%s/%s" % (gen.getLabel(), par.getLabel()))
    click(DS, 50, y)  # clears the selection
    wait_idle()
    NatronGuiTest.drag(DS, 20, y, 23, y, steps=6)
    wait_idle()
    moved = key_frames(par)
    check(moved[1][0] == 23.0, "the drag moved the keyframe at 20 to %r" % (moved[1],))
    n = undo_index(DS)

    # a node in the Dope Sheet that it never edited: its destruction keeps the history
    other = app.createNode(GENERATOR)
    other.getParam("par").setValueAtTime(1.0, 10)
    open_settings_panel(other)
    wait_idle()
    other.destroy()
    wait_idle()
    check(undo_index(DS) == n, "the destruction of a node never edited in the Dope Sheet changed its history: %r"
          % NatronGuiTest.getUndoStack(DS))

    # a Read whose clip the Dope Sheet moved: after its destruction, the history is empty and Ctrl+Z runs nothing
    require_reader()
    read = app.createNode("fr.inria.built-in.Read")
    read.getParam("filename").set(image_sequence())
    wait_idle()
    show(read)
    read_y = row_y(read.getLabel())
    name = read.getScriptName()
    NatronGuiTest.drag(DS, 5, read_y, 7, read_y, steps=4)
    wait_idle()
    check(NatronGuiTest.getDopeSheetClip(name) == (3.0, 13.0), "the drag of the clip left it at %r"
          % (NatronGuiTest.getDopeSheetClip(name),))
    read.destroy()
    wait_idle()
    stack = NatronGuiTest.getUndoStack(DS)
    check(not stack["commands"], "the history after the destruction of an edited Read is %r, not empty" % (stack,))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == moved, "Ctrl+Z after the destruction of an edited Read changed another node's keyframes: "
          "%r, not %r" % (key_frames(par), moved))

    # a Read renamed in the Dope Sheet (N on its selected clip, as in test_dope_sheet_clips.py), and not edited
    # otherwise: after its destruction, the history is empty and Ctrl+Z runs nothing
    QtWidgets = qt_modules()[2]
    renamed = app.createNode("fr.inria.built-in.Read")
    renamed.getParam("filename").set(image_sequence())
    wait_idle()
    show(renamed)
    click(DS, 5, row_y(renamed.getLabel()))
    dialog = open_rename_dialog(DS)
    type_text(dialog.findChild(QtWidgets.QLineEdit), "ReadRenamed")
    click_outside(dialog)
    wait_until(lambda: not rename_dialogs(), 5.0)
    check(renamed.getLabel() == "ReadRenamed", "N in the Dope Sheet did not rename the Read: %r" % renamed.getLabel())
    stack = NatronGuiTest.getUndoStack(DS)
    check(stack["commands"][-1:] == ["Rename node"], "the rename is not on the Dope Sheet's undo stack: %r" % (stack,))
    renamed.destroy()
    wait_idle()
    stack = NatronGuiTest.getUndoStack(DS)
    check(not stack["commands"], "the history after the destruction of a renamed Read is %r, not empty" % (stack,))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    gen.destroy()


def check_undo_after_remove_param():
    """Ctrl+Z in the Dope Sheet after Effect.removeParam() of a user parameter whose keyframe it had moved, or after
    the user parameters of its node were made again (refreshUserParamsGUI()): the undo command used the rows of
    parameters whose GUI was gone. The history is now forgotten when it holds an edit of the node whose parameters'
    GUI goes, as the Curve Editor's is (test_curve_editor_regressions.py: check_undo_after_remove_param)."""
    gen = app.createNode(GENERATOR)

    def user_param(name, label):
        """A user parameter with keyframes at 10, 20 and 30, whose keyframe at 20 a drag in the Dope Sheet moves to
        23; returns it and its keyframes after the drag."""
        param = gen.createDoubleParam(name, label)
        for t, v in ((10, 1.0), (20, 3.0), (30, 1.0)):
            param.setValueAtTime(v, t)
        gen.refreshUserParamsGUI()
        wait_idle()
        show(gen)
        y = row_y("%s/%s" % (gen.getLabel(), param.getLabel()))
        click(DS, 50, y)  # clears the selection
        wait_idle()
        NatronGuiTest.drag(DS, 20, y, 23, y, steps=6)
        wait_idle()
        keys = key_frames(param)
        check(keys[1][0] == 23.0, "the drag moved the keyframe at 20 of %s to %r" % (label, keys[1]))
        return param, keys

    removed, _ = user_param("userValue", "User Value")
    check(gen.removeParam(removed), "removeParam() failed")
    wait_idle()
    stack = NatronGuiTest.getUndoStack(DS)
    check(not stack["commands"], "the history after removeParam() of an edited parameter is %r, not empty" % (stack,))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()

    remade, moved = user_param("userValue2", "User Value 2")
    gen.refreshUserParamsGUI()  # the GUI of the user parameters is made again
    wait_idle()
    stack = NatronGuiTest.getUndoStack(DS)
    check(not stack["commands"], "the history after the user parameters were made again is %r, not empty" % (stack,))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(key_frames(remade) == moved, "Ctrl+Z after the user parameters were made again left %r, not %r"
          % (key_frames(remade), moved))
    gen.destroy()


try:
    run_checks([check_scale_keeps_the_fixed_end, check_scale_on_two_rows, check_drags_one_undo_step_each,
                check_clip_drags_one_undo_step_each, check_ctrl_double_click_on_its_row, check_trim_follows_the_mouse,
                check_remove_param_with_selected_keys, check_closed_panel_keeps_its_rows_out,
                check_panel_created_closed_has_no_rows, check_undo_after_destroy,
                check_undo_after_remove_param])
finally:
    shutil.rmtree(_tmp, ignore_errors=True)
