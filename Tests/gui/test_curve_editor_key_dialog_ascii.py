# Functional test of the Curve Editor's fields and files (#2316, https://github.com/NatronGitHub/Natron/issues/2316),
# next to test_curve_editor_keys.py (the regression tests of these fields and of the export dialog are in
# test_curve_editor_regressions.py):
# - a double click on the "x: ..., y: ..." text of the selected keyframe opens its fields: a time or a value typed
#   there, then Return, moves it, in one undo step;
# - a double click on the "r: ..." text of a selected keyframe's right derivative edits that derivative;
# - the texts are drawn 4 pixels under the keyframe, one text high, and each double click lands on the far, lower
#   part of its text: on a HiDPI screen, the texts took the double clicks only on their first and upper half
#   (measured in the unscaled font, then divided by the pixel ratio), and were drawn one more text height lower (a
#   height in device pixels added to widget coordinates);
# - File > Export curve to ASCII file writes the values of the shown curve at each frame of the range typed in the
#   dialog, and File > Import curve from ASCII file replaces the keyframes of the curve with one per line of the file
#   (one undo step).
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *
from natroncontrast import Pixels

CE = "curveEditor"  # the curve view of the Curve Editor, in curve coordinates (time, value)
TREE = "CurveEditorTree"

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
KEYS = [(10.0, 1.0), (20.0, 3.0), (30.0, 1.0)]
for t, v in KEYS:
    par.setValueAtTime(v, t)
open_settings_panel(gen)
show_tab("CurveEditor")
# room for the keyframe texts on a small screen: in a short or narrow view, the derivative handles are short, and the
# "x: ..., y: ..." text of the keyframe, whose fields a double click opens, is drawn over the "r: ..." text of its
# right derivative
give_room(find_widget("CurveEditorCurves"), width_share=0.8)
click_tree_item(TREE, "%s/%s" % (gen.getLabel(), par.getLabel()))
NatronGuiTest.sendKey(CE, "A")
wait_idle()


def check_keys(expected, what, tol=1e-6):
    got = key_frames(par)
    ok = len(got) == len(expected) and all(gt == et and abs(gv - ev) <= tol for (gt, gv), (et, ev) in zip(got, expected))
    check(ok, "%s: the keyframes are %r, expected %r" % (what, got, expected))


# the widths of the texts of the keyframe at 20 and of its right derivative, as drawn (in widget pixels, the
# application font)
QtCore, QtGui, QtWidgets = qt_modules()
metrics = QtGui.QFontMetrics(QtWidgets.QApplication.font())
KEY_TEXT = metrics.horizontalAdvance("x: 20, y: 3")
RIGHT_TEXT = metrics.horizontalAdvance("r: 0")
TEXT_HEIGHT = metrics.height()
KEY_DX = int(0.8 * KEY_TEXT)  # on the far part of the "x: 20, y: 3" text
TEXT_DY = int(4 + 0.8 * TEXT_HEIGHT)  # on its lower part (the texts are drawn 4 pixels under the keyframe)


def grab_curves():
    """The pixels of the curve view (QOpenGLWidget::grabFramebuffer(), which renders it)."""
    views = [w for w in all_widgets() if w.metaObject().className() == "Natron::CurveWidget" and w.isVisible()]
    check(len(views) == 1, "%d curve views shown" % len(views))
    return Pixels(views[0].grabFramebuffer())


# where the texts of the keyframe at 20 are drawn: the rows under it, right of its point, that change when it is
# selected rather than the keyframe at 10 (the curve, the grid and the other texts stay)
click(CE, 10, 1.0)
wait_idle()
unselected = grab_curves()
click(CE, 20, 3.0)
wait_idle()
selected = grab_curves()
kx, ky = (int(round(c)) for c in NatronGuiTest.getWidgetPosition(CE, 20, 3.0)[:2])
text_rows = [r for r in range(ky + 6, ky + 4 + 3 * TEXT_HEIGHT)
             if selected.colors(QtCore.QRect(kx + 8, r, KEY_TEXT - 8, 1))
             != unselected.colors(QtCore.QRect(kx + 8, r, KEY_TEXT - 8, 1))]
check(text_rows and text_rows[-1] <= ky + 4 + TEXT_HEIGHT + 2,
      "the text of the selected keyframe is drawn in the rows %r under it, not within %d pixels"
      % ((text_rows[0] - ky, text_rows[-1] - ky) if text_rows else None, 4 + TEXT_HEIGHT))


# select the keyframe at 20, then type its value in its fields: one undo step
click(CE, 20, 3.0)
wait_idle()
n0 = undo_index(CE)
answer, shown = keyframe_fields_answer([(1, "2.5")], "Return")
open_keyframe_fields(CE, 20, 3.0, answer, KEY_DX, TEXT_DY)
check(len(shown[0]) == 2 and float(shown[0][0]) == 20 and float(shown[0][1]) == 3,
      "the fields of the keyframe at 20 show %r" % shown)
check_keys([(10.0, 1.0), (20.0, 2.5), (30.0, 1.0)], "after typing 2.5 in the value field")
check(undo_index(CE) == n0 + 1, "the value typed in the field is not one undo step: %r" % NatronGuiTest.getUndoStack(CE))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_keys(KEYS, "after undoing the value typed in the field")
# its time
answer, shown = keyframe_fields_answer([(0, "24")], "Return")
open_keyframe_fields(CE, 20, 3.0, answer, KEY_DX, TEXT_DY)
check_keys([(10.0, 1.0), (24.0, 3.0), (30.0, 1.0)], "after typing 24 in the time field")
check(undo_index(CE) == n0 + 1, "the time typed in the field is not one undo step: %r" % NatronGuiTest.getUndoStack(CE))
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_keys(KEYS, "after undoing the time typed in the field")
check(undo_index(CE) == n0, "the undos left the undo index at %d, not %d" % (undo_index(CE), n0))

# the right derivative of the keyframe at 20, through its "r: ..." text
click(CE, 20, 3.0)
wait_idle()
sel = NatronGuiTest.getCurveEditorSelection()
check(len(sel) == 1, "the selection is %r" % (sel,))
rx, ry = sel[0]["rightTangent"]
# the "r: 0" text starts at the end of the handle, under the "x: 20, y: 3" text (drawn over it, which takes the
# double clicks there, 5 pixels past its end) when the handle is short: its visible part
handle = NatronGuiTest.getWidgetPosition(CE, rx, ry)[0] - NatronGuiTest.getWidgetPosition(CE, 20, 3.0)[0]
dx = max(12, KEY_TEXT + 5 + 3 - handle)
check(dx < RIGHT_TEXT - 2, "the \"r: 0\" text (%d pixels wide), %d pixels right of its keyframe, is under the "
      "\"x: 20, y: 3\" text (%d pixels wide)" % (RIGHT_TEXT, handle, KEY_TEXT))
answer, shown = keyframe_fields_answer([(0, "0.5")], "Return")
open_keyframe_fields(CE, rx, ry, answer, dx)
check(abs(par.getDerivativeAtTime(20.0001) - 0.5) < 1e-2,
      "after typing 0.5 in the right derivative field, the derivative is %r" % par.getDerivativeAtTime(20.0001))
check_keys(KEYS, "after typing the right derivative")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(abs(par.getDerivativeAtTime(20.0001)) < 1e-3,
      "after undoing the right derivative, the derivative is %r" % par.getDerivativeAtTime(20.0001))

# File > Export curve to ASCII file, then Import
root = os.path.realpath(tempfile.mkdtemp(prefix="natron-test-curve-ascii-"))
try:
    for t, v in KEYS:
        par.setValueAtTime(v, t)
    exported = os.path.join(root, "curve.txt")
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["File/Export curve to ASCII file",
                                    curve_file_dialog_answer({"File:": exported, "X start value:": "10",
                                                              "X increment:": "5", "X end value:": "30"}, [])])
    click(CE, 35, 0.0, button="right")
    wait_idle()
    check(os.path.isfile(exported), "Export did not write %s: %r" % (exported, NatronGuiTest.getDialogLog()))
    with open(exported) as f:
        rows = [line.split() for line in f.read().splitlines() if line.strip()]
    expected = [par.getValueAtTime(t) for t in (10, 15, 20, 25, 30)]
    check(len(rows) == 5 and all(len(row) == 1 for row in rows)
          and all(abs(float(row[0]) - e) < 1e-6 for row, e in zip(rows, expected)),
          "the exported file is %r, expected one column %r" % (rows, expected))

    imported = os.path.join(root, "import.txt")
    with open(imported, "w") as f:
        f.write("# a comment\n2\n4\n\n6\n")
    n = undo_index(CE)
    NatronGuiTest.setDialogAnswers(["File/Import curve from ASCII file",
                                    curve_file_dialog_answer({"File:": imported, "X start value:": "5", "X increment:": "10"}, [])])
    click(CE, 35, 0.0, button="right")
    wait_idle()
    check_keys([(5.0, 2.0), (15.0, 4.0), (25.0, 6.0)], "after importing %s" % imported)
    check(undo_index(CE) == n + 1, "the import is not one undo step: %r" % NatronGuiTest.getUndoStack(CE))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check_keys(KEYS, "after undoing the import")
finally:
    shutil.rmtree(root, ignore_errors=True)
