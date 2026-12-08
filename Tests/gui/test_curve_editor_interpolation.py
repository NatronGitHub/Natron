# Functional test of the Curve Editor interpolations and tangents (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316): the interpolation of the selected keyframes is set
# with the keys of the Curve Editor (K constant, L linear, Z smooth, R Catmull-Rom, C cubic, H horizontal,
# X break) and with the Interpolation menu of the right-click menu; dragging the handle of a derivative of a
# selected keyframe changes both derivatives (Free), and after Break only one. Each edit is undone and redone.
import NatronEngine
import NatronGuiTest
from natrontest import *

CE = "curveEditor"
TREE = "CurveEditorTree"
K = NatronEngine.Natron.KeyframeTypeEnum

require_plugin(GENERATOR)
gen = app.createNode(GENERATOR)
par = gen.getParam("par")
for t, v in ((10, 1.0), (20, 3.0), (30, 1.0), (40, 2.0)):
    par.setValueAtTime(v, t)

open_settings_panel(gen)
show_tab("CurveEditor")
click_tree_item(TREE, "%s/%s" % (gen.getLabel(), par.getLabel()))
NatronGuiTest.sendKey(CE, "A")  # frame all
wait_idle()


def interp(t):
    return par.getInterpolationAtTime(t)


def check_interp(expected, what):
    got = [interp(t) for t in (10, 20, 30, 40)]
    check(got == expected, "%s: the interpolations are %r, expected %r" % (what, got, expected))


def undo_redo(before, after, what):
    n = undo_index(CE)
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(undo_index(CE) == n - 1, "%s: Ctrl+Z undid no command" % what)
    check_interp(before, "after undoing " + what)
    redo(CE)
    check_interp(after, "after redoing " + what)


SMOOTH4 = [K.eKeyframeTypeSmooth] * 4
check_interp(SMOOTH4, "initial")

# select the keyframe at 20 (a click), then each key sets its interpolation
click(CE, 20, 3.0)
sel = NatronGuiTest.getCurveEditorSelection()
check([k["time"] for k in sel] == [20.0], "a click on the keyframe at 20 selected %r" % (sel,))
before = SMOOTH4
for key, kind in (("L", K.eKeyframeTypeLinear), ("K", K.eKeyframeTypeConstant), ("C", K.eKeyframeTypeCubic),
                  ("H", K.eKeyframeTypeHorizontal), ("R", K.eKeyframeTypeCatmullRom), ("X", K.eKeyframeTypeBroken),
                  ("Z", K.eKeyframeTypeSmooth)):
    NatronGuiTest.sendKey(CE, key)
    wait_idle()
    after = [K.eKeyframeTypeSmooth, kind, K.eKeyframeTypeSmooth, K.eKeyframeTypeSmooth]
    check_interp(after, "after the key %s" % key)
    undo_redo(before, after, "the key %s" % key)
    before = after

# the Interpolation menu of the right-click menu, with the keyframes at 30 and 40 selected (Ctrl+click adds)
click(CE, 30, 1.0)
click(CE, 40, 2.0, modifiers="Ctrl")
sel = NatronGuiTest.getCurveEditorSelection()
check(sorted(k["time"] for k in sel) == [30.0, 40.0], "the selection is %r, expected the keyframes at 30 and 40" % (sel,))
NatronGuiTest.setDialogAnswers(["Interpolation/Linear Interpolation"])
click(CE, 35, 3.0, button="right")
wait_idle()
check(NatronGuiTest.getDialogLog()[-1]["answer"] == "Interpolation/Linear Interpolation", "the right-click menu was not shown")
linear2 = [K.eKeyframeTypeSmooth, K.eKeyframeTypeSmooth, K.eKeyframeTypeLinear, K.eKeyframeTypeLinear]
check_interp(linear2, "after Interpolation > Linear in the right-click menu")
undo_redo(SMOOTH4, linear2, "Interpolation > Linear")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check_interp(SMOOTH4, "after undoing Interpolation > Linear")

# the derivatives of the smooth keyframe at 20, the top of the curve, are 0: drag its right handle up
click(CE, 20, 3.0)
sel = NatronGuiTest.getCurveEditorSelection()
check(len(sel) == 1, "the selection is %r" % (sel,))
check(abs(par.getDerivativeAtTime(20)) < 1e-9, "the derivative at the top of a smooth curve is %r" % par.getDerivativeAtTime(20))
rx, ry = sel[0]["rightTangent"]
check(rx > 20 and abs(ry - 3.0) < 1e-6, "the right handle of a horizontal derivative is at %r" % ((rx, ry),))
n = undo_index(CE)
NatronGuiTest.drag(CE, rx, ry, rx, ry + 1.0, steps=10)
wait_idle()
check(undo_index(CE) == n + 1, "the drag of a derivative is one undo command: %r" % NatronGuiTest.getUndoStack(CE))
check(interp(20) == K.eKeyframeTypeFree, "dragging a derivative makes it Free: %r" % interp(20))
d = par.getDerivativeAtTime(20)
check(d > 0.01, "the drag of the right handle up made the derivative %r" % d)
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(interp(20) == K.eKeyframeTypeSmooth and abs(par.getDerivativeAtTime(20)) < 1e-9,
      "the undo of the derivative drag left %r, %r" % (interp(20), par.getDerivativeAtTime(20)))
redo(CE)
check(interp(20) == K.eKeyframeTypeFree and abs(par.getDerivativeAtTime(20) - d) < 1e-9,
      "the redo of the derivative drag left %r, %r" % (interp(20), par.getDerivativeAtTime(20)))

# Break (X): the handles move separately; dragging the left one down leaves the right derivative
NatronGuiTest.sendKey(CE, "X")
wait_idle()
check(interp(20) == K.eKeyframeTypeBroken, "X did not break the derivatives: %r" % interp(20))
sel = NatronGuiTest.getCurveEditorSelection()
lx, ly = sel[0]["leftTangent"]
NatronGuiTest.drag(CE, lx, ly, lx, ly - 1.0, steps=10)
wait_idle()
# the curve is evaluated from the left of 20 with the left derivative, from the right with the right one
eps = 1e-3
right = (par.getValueAtTime(20 + eps) - par.getValueAtTime(20)) / eps
check(abs(right - d) < 0.05 * max(1.0, abs(d)), "the drag of the left handle of a broken keyframe changed the right "
      "derivative from %r to %r" % (d, right))
broken = [par.getValueAtTime(20 + t) for t in (-2, -1, 1, 2)]
n = undo_index(CE)
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(undo_index(CE) == n - 1 and interp(20) == K.eKeyframeTypeBroken, "undoing the drag of the left handle left %r" % interp(20))
redo(CE)
check([par.getValueAtTime(20 + t) for t in (-2, -1, 1, 2)] == broken, "redoing the drag of the left handle did not "
      "give back the curve")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
NatronGuiTest.sendKey(CE, "Ctrl+Z")
wait_idle()
check(interp(20) == K.eKeyframeTypeFree, "undoing the drag and Break left %r" % interp(20))
