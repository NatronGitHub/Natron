# Functional test of the clips of the Dope Sheet (#2316, https://github.com/NatronGitHub/Natron/issues/2316):
# a Read node, a TimeOffset, a FrameRange and a Retime node have a row with their frame range (a clip) even
# without keyframes; the clip of a Retime is its output range, which follows its speed. Dragging the clip of a
# Read node moves it (its Starting Time), dragging its left or right end trims it (First and Last Frame);
# dragging the clip of a TimeOffset changes its offset, and the clip of a FrameRange its range. Each edit is
# undone and redone. N renames the node of the selected clip, as in the node graph: a click elsewhere keeps the typed
# name, with one undo step; a name that Natron refuses renames nothing and adds no undo step.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

import natronrunner

DS = "dopeSheetEditor"
TREE = "DopeSheetHierarchy"

require_ocio()
require_plugin("fr.inria.openfx.ReadPNG")
for p in ("net.sf.openfx.timeOffset", "net.sf.openfx.FrameRange", "net.sf.openfx.Retime"):
    require_plugin(p)

tmp = tempfile.mkdtemp(prefix="natron-dope-sheet-clips-")
try:
    for f in range(1, 11):  # img.0001.png ... img.0010.png: frames 1 to 10
        natronrunner.write_png(os.path.join(tmp, "img.%04d.png" % f), 16, 16)
    read = app.createNode("fr.inria.built-in.Read")
    read.getParam("filename").set(os.path.join(tmp, "img.####.png"))
    offset = app.createNode("net.sf.openfx.timeOffset")
    offset.connectInput(0, read)
    retime = app.createNode("net.sf.openfx.Retime")
    retime.connectInput(0, read)
    frame_range = app.createNode("net.sf.openfx.FrameRange")
    frame_range.getParam("frameRange").set(12, 14)
    wait_idle()
    params = {"first": read.getParam("firstFrame"), "last": read.getParam("lastFrame"),
              "start": read.getParam("startingTime"), "offset": offset.getParam("timeOffset"),
              "range": frame_range.getParam("frameRange")}

    def state():
        """The parameters that the clips edit: First and Last Frame and Starting Time of the Read node, the
        offset of the TimeOffset (an integer, or a double with openfx-misc's TimeOffset 2) and the range of the
        FrameRange."""
        return {"first": params["first"].get(), "last": params["last"].get(), "start": params["start"].get(),
                "offset": params["offset"].get(), "range": tuple(params["range"].get())}

    initial = state()
    print("initial: %r" % (initial,))
    check(initial == {"first": 1, "last": 10, "start": 1, "offset": 0, "range": (12, 14)},
          "the initial state is %r" % (initial,))

    for n in (read, offset, retime, frame_range):
        open_settings_panel(n)
    show_tab("DopeSheetEditor")
    def row_y(n):
        """The row of node n: a node whose output is a time node (TimeOffset, Retime) is under it."""
        paths = [n.getLabel()] + ["%s/%s" % (o.getLabel(), n.getLabel()) for o in (offset, retime)]
        for path in paths:
            try:
                return NatronGuiTest.getTreeItemPosition(TREE, path)[1]
            except ValueError:
                pass
        raise AssertionError("no row for %s in the Dope Sheet (tried %r)" % (n.getLabel(), paths))

    rows = {}
    for n in (read, offset, retime, frame_range):
        rows[n.getScriptName()] = row_y(n)
    print("rows: %r" % rows)
    read_y = rows[read.getScriptName()]
    offset_y = rows[offset.getScriptName()]
    range_y = rows[frame_range.getScriptName()]

    # the sync button of the viewer shows the frame range of the timeline (the project's) in the Dope Sheet
    click("viewerTripleSync", 5, 5)
    click("viewerTripleSync", 5, 5)
    wait_idle()
    for t in (1, 14):
        check(is_visible_in(DS, t, read_y), "frame %d is not in the Dope Sheet view" % t)
    handle = DOPE_SHEET_HANDLE_WIDTH / 2.0 * frames_per_pixel(DS, read_y)  # the middle of the handle of an end

    # the clips: the Read's of frames 1 to 10 is drawn from 1 to 11; the Retime's depends on its speed
    check(NatronGuiTest.getDopeSheetClip(read.getScriptName()) == (1.0, 11.0),
          "the clip of the Read is %r" % (NatronGuiTest.getDopeSheetClip(read.getScriptName()),))
    check(NatronGuiTest.getDopeSheetClip(frame_range.getScriptName()) == (12.0, 14.0),
          "the clip of the FrameRange is %r" % (NatronGuiTest.getDopeSheetClip(frame_range.getScriptName()),))

    # The clip of a Retime is its output range (https://github.com/NatronGitHub/Natron/issues/502), not the input
    # frames that it reads: its time domain (kOfxImageEffectActionGetTimeDomain, the first and last frames it
    # produces), drawn from the first frame to the end of the last one, as the Read's. For the Read's frames 1 to
    # 10, the reference host gives 1-10 at speed 1, 1-5 at speed 2 and 1-20 at speed 0.5; openfx-misc's Retime 2
    # gives 1-19 at speed 0.5 (its range ends one frame short below speed 1).
    speed = retime.getParam("speed")

    def retime_clip(what):
        clip = NatronGuiTest.getDopeSheetClip(retime.getScriptName())
        first, last = retime.getFrameRange()
        check(clip == (first, last + 1), "%s, the clip of the Retime is %r, its frame range %r" %
              (what, clip, (first, last)))
        return clip

    clips = {}
    for s in (1.0, 2.0, 0.5):
        speed.set(s)
        wait_idle()
        clips[s] = retime_clip("at speed %g" % s)
    # at speed 0.5, (1, 20) is openfx-misc's Retime 2 before the fix of its range: drop it once
    # https://github.com/NatronGitHub/openfx-misc/issues/524 is fixed
    check(clips[1.0] == (1.0, 11.0) and clips[2.0] == (1.0, 6.0) and clips[0.5] in ((1.0, 20.0), (1.0, 21.0)),
          "the clips of the Retime are %r" % (clips,))
    # an animated speed, from 1 at frame 1 to 0.5 at frame 10: between the clips at speeds 1 and 0.5
    speed.setValueAtTime(1.0, 1)
    speed.setValueAtTime(0.5, 10)
    wait_idle()
    animated = retime_clip("with an animated speed")
    print("the clips of the Retime: %r, with an animated speed: %r" % (clips, animated))
    check(clips[1.0][1] < animated[1] < clips[0.5][1], "with an animated speed, the clip of the Retime is %r" %
          (animated,))
    speed.removeAnimation()
    speed.set(1.0)
    wait_idle()

    def edit(what, x0_, y_, x1_, expected):
        """A drag in the row at y_ from x0_ to x1_ (times): one undo command, undone and redone."""
        n = undo_index(DS)
        NatronGuiTest.drag(DS, x0_, y_, x1_, y_, steps=10)
        wait_idle()
        expected = dict(initial, **expected)  # expected: the changed parameters
        got = state()
        check(got == expected, "%s: the state is %r, expected %r" % (what, got, expected))
        check(undo_index(DS) == n + 1, "%s is not one undo command: %r" % (what, NatronGuiTest.getUndoStack(DS)))
        NatronGuiTest.sendKey(DS, "Ctrl+Z")
        wait_idle()
        check(state() == initial, "undoing %s left %r" % (what, state()))
        redo(DS)
        check(state() == expected, "redoing %s left %r" % (what, state()))
        NatronGuiTest.sendKey(DS, "Ctrl+Z")
        wait_idle()
        check(state() == initial, "undoing %s again left %r" % (what, state()))

    # the Read clip, 1 to 10: a drag moves it (its Starting Time); the TimeOffset clip follows its input
    edit("moving the Read clip", 5, read_y, 10, {"start": 6})
    # its ends trim it: the drawn start dragged from 1 to 4 (First Frame 4), the drawn end from 11 to 8 (Last Frame 7)
    edit("trimming the start of the Read clip", 1 - handle, read_y, 4 - handle, {"first": 4, "start": 4})
    edit("trimming the end of the Read clip", 11 + handle, read_y, 8 + handle, {"last": 7})
    # the TimeOffset clip changes its offset, the FrameRange clip its range
    edit("moving the TimeOffset clip", 5, offset_y, 8, {"offset": 3})
    edit("moving the FrameRange clip", 13, range_y, 11, {"range": (10, 12)})

    # N with the FrameRange clip selected (a click on it) opens the rename dialog, a popup; a click elsewhere, which
    # closes it, renames the node, with one undo step on the Dope Sheet's undo stack
    QtCore, QtGui, QtWidgets = qt_modules()

    label = frame_range.getLabel()
    click(DS, 13, range_y)
    dialog = open_rename_dialog(DS)
    field = dialog.findChild(QtWidgets.QLineEdit)
    check(field.selectedText() == label,
          "the rename field opens with %r selected, not %r" % (field.selectedText(), label))
    type_text(field, "RangeRenamed")
    n = undo_index(DS)
    click_outside(dialog)
    wait_until(lambda: not rename_dialogs(), 5.0)
    check(not rename_dialogs(), "a click elsewhere left the rename dialog open")
    check(frame_range.getLabel() == "RangeRenamed", "a click elsewhere did not rename the FrameRange: %r"
          % frame_range.getLabel())
    check(undo_index(DS) == n + 1, "the rename in the Dope Sheet is not one undo command: %r"
          % NatronGuiTest.getUndoStack(DS))
    NatronGuiTest.sendKey(DS, "Ctrl+Z")
    wait_idle()
    check(frame_range.getLabel() == label, "undo of the rename in the Dope Sheet: %r" % frame_range.getLabel())
    redo(DS)
    check(frame_range.getLabel() == "RangeRenamed", "redo of the rename in the Dope Sheet: %r" % frame_range.getLabel())

    # a name that Natron refuses (the script name of another node) shows why, renames nothing and adds no undo step
    # (the Dope Sheet's step passes on the obsolete flag of the refused rename)
    click(DS, 13, range_y)
    dialog = open_rename_dialog(DS)
    field = dialog.findChild(QtWidgets.QLineEdit)
    field.selectAll()
    type_text(field, read.getScriptName())
    stack0 = NatronGuiTest.getUndoStack(DS)
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])
    press_key(field, "Return")
    wait_until(lambda: not rename_dialogs(), 5.0)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["type"] == "dialog", "the name of the Read: the dialogs shown %r" % (log,))
    check(frame_range.getLabel() == "RangeRenamed", "the name of the Read renamed the FrameRange: %r"
          % frame_range.getLabel())
    check(NatronGuiTest.getUndoStack(DS) == stack0, "the name of the Read, refused: the undo stack of the Dope Sheet "
          "went from %r to %r" % (stack0, NatronGuiTest.getUndoStack(DS)))
finally:
    shutil.rmtree(tmp, ignore_errors=True)
