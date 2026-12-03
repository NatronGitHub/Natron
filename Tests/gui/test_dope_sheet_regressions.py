# Regression tests of the Dope Sheet bugs fixed by https://github.com/NatronGitHub/Natron/pull/2326 (part of
# https://github.com/NatronGitHub/Natron/issues/2316, the GUI test suite). Each check names the bug it guards;
# the functional tests of the Dope Sheet are test_dope_sheet_*.py.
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




try:
    run_checks([check_scale_keeps_the_fixed_end, check_scale_on_two_rows, check_ctrl_double_click_on_its_row])
finally:
    shutil.rmtree(_tmp, ignore_errors=True)
