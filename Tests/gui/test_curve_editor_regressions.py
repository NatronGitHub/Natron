# Regression tests of the Curve Editor bugs fixed by https://github.com/NatronGitHub/Natron/pull/2326 and by the later
# pull requests of https://github.com/NatronGitHub/Natron/issues/2316 (the GUI test suite). Each check names the bug
# it guards; the functional tests of the Curve Editor are test_curve_editor_*.py.
# NatronGuiTest: timeout 300 (95 to 100 s on a 4-core Linux host under Xvfb, Debug -O1: 17 checks)
import NatronEngine
import NatronGuiTest
from natrontest import *

CE = "curveEditor"  # the curves, in curve coordinates (time, value)
TREE = "CurveEditorTree"

require_plugin(GENERATOR)


def show(gen, param, frame=True):
    """Opens the settings panel of gen and shows the curve of param alone, framed (A)."""
    open_settings_panel(gen)
    show_tab("CurveEditor")
    click_tree_item(TREE, "%s/%s" % (gen.getLabel(), param.getLabel()))
    if frame:
        NatronGuiTest.sendKey(CE, "A")
    wait_idle()


def generator(par_keys=(), fps_keys=()):
    gen = app.createNode(GENERATOR)
    for name, keys in (("par", par_keys), ("fps", fps_keys)):
        for t, v in keys:
            gen.getParam(name).setValueAtTime(v, t)
    return gen


def curve_name():
    return find_widget("CurveEditorCurveName").text()


def check_add_key_on_a_frame():
    """A double click on a parameter's curve added a keyframe between frames (15.0063), replaced a keyframe on the
    nearest frame (and its undo deleted it), and added 0 on the curve of an expression without keyframes."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    keys = key_frames(par)
    # between frames: on the nearest frame, with the value of the curve there
    v15 = par.getValueAtTime(15)
    double_click(CE, 15.3, par.getValueAtTime(15.3))
    wait_idle()
    got = key_frames(par)
    check([t for t, _ in got] == [10.0, 15.0, 20.0, 30.0] and abs(got[1][1] - v15) < 1e-9,
          "a double click near frame 15 added %r" % (got,))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == keys, "the undo of the added keyframe left %r" % (key_frames(par),))
    gen.destroy()

    # 0.4 frame from a keyframe, outside its handle (5 pixels): with only keyframes at 20 and 22 framed, a frame is
    # wide (more than 12 pixels on any display), so 0.4 frame from 20 is outside it; nothing added, nothing replaced
    gen = generator(par_keys=((20, 3.0), (22, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    keys = key_frames(par)
    fpp = frames_per_pixel(CE)
    check(fpp < 1.0 / 12, "with keyframes at 20 and 22 framed, a frame is only %g pixels wide" % (1.0 / fpp))
    n = undo_index(CE)
    double_click(CE, 20.4, par.getValueAtTime(20.4))
    wait_idle()
    check(key_frames(par) == keys and par.getInterpolationAtTime(20) == NatronEngine.Natron.KeyframeTypeEnum.eKeyframeTypeSmooth,
          "a double click 0.4 frame from the keyframe at 20 changed the keyframes: %r" % (key_frames(par),))
    check(undo_index(CE) == n, "a double click on an existing keyframe's frame made an undo command")
    gen.destroy()

    # the curve of an expression without keyframes: the keyframe gets the expression's value at that frame
    gen = generator()
    fps = gen.getParam("fps")
    fps.setExpression("frame / 2. + 5", False, 0)
    show(gen, fps, frame=False)
    NatronGuiTest.sendKey(CE, "F")
    wait_idle()
    double_click(CE, 20, 15.0)
    wait_idle()
    check(fps.getNumKeys(0) == 1 and fps.getKeyTime(0, 0)[1] == 20.0, "the double click added %r" % (key_frames(fps),))
    fps.setExpression("", False, 0)
    check(abs(fps.getValueAtTime(20) - 15.0) < 1e-9, "the keyframe added on the expression's curve has the value %r, not 15"
          % fps.getValueAtTime(20))
    gen.destroy()


def check_exact_undo_of_a_box_transform():
    """The undo of a scale with the box of the selected keyframes applied the inverse transform: 10 came back as
    10.000000000000002."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    keys = key_frames(par)
    NatronGuiTest.drag(CE, 5, 0.2, 22, 3.6, steps=10)  # select 10 and 20
    n = undo_index(CE)
    NatronGuiTest.drag(CE, 20, 2.0, 25, 2.0, steps=10)  # the middle-right handle of the box
    wait_idle()
    scaled = key_frames(par)
    check(scaled != keys, "the drag did not scale the keyframes")
    check(undo_index(CE) == n + 1, "the scale is not one undo command: %r" % NatronGuiTest.getUndoStack(CE))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == keys, "the undo of the scale left %r, not exactly %r" % (key_frames(par), keys))
    redo(CE)
    check(key_frames(par) == scaled, "the redo of the scale left %r, not %r" % (key_frames(par), scaled))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == keys, "the second undo of the scale left %r" % (key_frames(par),))
    gen.destroy()


def check_keyframe_fields_one_undo_step_per_session():
    """Two uses of the fields of a keyframe (a double click on its "x: ..., y: ..." text): the move made in the
    second merged into the move of the first, so that Ctrl+Z undid both."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    click(CE, 28, 2.6)  # clears the selection that an earlier check left: a click in its box would move it
    click(CE, 20, 3.0)
    wait_idle()
    n = undo_index(CE)
    open_keyframe_fields(CE, 20, 3.0, keyframe_fields_answer([(1, "2.5")], "Return")[0])
    open_keyframe_fields(CE, 20, 2.5, keyframe_fields_answer([(0, "24")], "Return")[0])
    check(key_frames(par)[1] == (24.0, 2.5), "the fields moved the keyframe to %r" % (key_frames(par)[1],))
    check(undo_index(CE) == n + 2, "two uses of the fields are not two undo steps: %r" % NatronGuiTest.getUndoStack(CE))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par)[1] == (20.0, 2.5), "Ctrl+Z after two uses of the fields left %r" % (key_frames(par)[1],))
    gen.destroy()


def check_keyframe_fields_escape():
    """Escape in the fields of a keyframe, or of a derivative, after changes there: the changes stayed on the undo
    stack with their revert, so that Ctrl+Z after Escape made the cancelled change again; the keyframe, its
    derivative and its interpolation are as they were when the fields opened."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    keys = key_frames(par)
    click(CE, 28, 2.6)  # clears the selection that an earlier check left
    click(CE, 20, 3.0)
    wait_idle()
    before = NatronGuiTest.getUndoStack(CE)
    open_keyframe_fields(CE, 20, 3.0, keyframe_fields_answer([(0, None), (1, None)], "Escape")[0])
    check(key_frames(par) == keys, "after changes in the fields, then Escape, the keyframes are %r" % (key_frames(par),))
    after = NatronGuiTest.getUndoStack(CE)
    check(after["index"] == before["index"],
          "Escape in the keyframe fields changed the undo stack: %r, before %r" % (after, before))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par)[1] == (20.0, 3.0), "Ctrl+Z after Escape moved the keyframe at 20: %r" % (key_frames(par),))
    redo(CE)
    check(key_frames(par)[1] == (20.0, 3.0), "%s after Escape moved the keyframe at 20: %r" % (redo_shortcut(), key_frames(par)))

    # the right derivative: a change there makes the interpolation Free, which Escape puts back too
    click(CE, 20, 3.0)
    wait_idle()
    sel = NatronGuiTest.getCurveEditorSelection()
    check(len(sel) == 1, "the selection is %r" % (sel,))
    rx, ry = sel[0]["rightTangent"]
    derivative = par.getDerivativeAtTime(20.0001)
    interpolation = par.getInterpolationAtTime(20)
    before = NatronGuiTest.getUndoStack(CE)
    open_keyframe_fields(CE, rx, ry, keyframe_fields_answer([(0, None)], "Escape")[0])
    check(abs(par.getDerivativeAtTime(20.0001) - derivative) < 1e-9 and par.getInterpolationAtTime(20) == interpolation,
          "after a change in the derivative field, then Escape, the derivative is %r (was %r), the interpolation %r (was %r)"
          % (par.getDerivativeAtTime(20.0001), derivative, par.getInterpolationAtTime(20), interpolation))
    check(NatronGuiTest.getUndoStack(CE)["index"] == before["index"], "Escape in the derivative field changed the undo stack")
    gen.destroy()


def check_export_end_value_tooltip():
    """The X end value field of Export curve to ASCII file had no tooltip of its own: it was set on the X increment
    field instead."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    seen = []
    NatronGuiTest.clearDialogLog()
    read_fields = curve_file_dialog_answer({}, seen)

    def answer(title, text, class_name):
        read_fields(title, text, class_name)
        return "cancel"
    NatronGuiTest.setDialogAnswers(["File/Export curve to ASCII file", answer])
    click(CE, 35, 0.0, button="right")
    wait_idle()
    check(len(seen) == 1, "the export dialog was not shown: %r" % NatronGuiTest.getDialogLog())
    tips = seen[0]
    check("last" in tips["X end value:"][1] and "increment" in tips["X increment:"][1],
          "the tooltips of the export dialog: end %r, increment %r" % (tips["X end value:"][1], tips["X increment:"][1]))
    gen.destroy()


def check_drags_one_undo_step_each():
    """Two drags of the same keyframe, or of the same derivative handle, one after the other: the second merged into
    the move of the first, so that Ctrl+Z undid both."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    click(CE, 20, 3.0)
    wait_idle()
    NatronGuiTest.drag(CE, 20, 3.0, 20, 3.4, steps=5)
    wait_idle()
    first = key_frames(par)[1]
    check(first[0] == 20.0 and first[1] > 3.1, "the first drag moved the keyframe at 20 to %r" % (first,))
    NatronGuiTest.drag(CE, 20, first[1], 20, first[1] + 0.4, steps=5)
    wait_idle()
    check(key_frames(par)[1][1] > first[1] + 0.1, "the second drag moved the keyframe at 20 to %r" % (key_frames(par)[1],))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(abs(key_frames(par)[1][1] - first[1]) < 1e-9,
          "Ctrl+Z after two drags left the keyframe at %r, not at %r, where the first drag left it" % (key_frames(par)[1], first))

    # the right derivative handle of the keyframe at 20
    sel = NatronGuiTest.getCurveEditorSelection()
    check(len(sel) == 1, "the selection is %r" % (sel,))
    rx, ry = sel[0]["rightTangent"]
    NatronGuiTest.drag(CE, rx, ry, rx, ry + 0.3, steps=5)
    wait_idle()
    once = par.getDerivativeAtTime(20.0001)
    rx, ry = NatronGuiTest.getCurveEditorSelection()[0]["rightTangent"]
    NatronGuiTest.drag(CE, rx, ry, rx, ry + 0.3, steps=5)
    wait_idle()
    check(abs(par.getDerivativeAtTime(20.0001) - once) > 1e-3, "the second drag of the derivative handle changed nothing")
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(abs(par.getDerivativeAtTime(20.0001) - once) < 1e-6,
          "Ctrl+Z after two drags of the derivative handle left the derivative %r, not %r" % (par.getDerivativeAtTime(20.0001), once))
    gen.destroy()


def drag_key_at_20(gen, par):
    """Drags the keyframe of par at 20 (value 3) up in the Curve Editor."""
    show(gen, par)
    click(CE, 28, 2.6)  # clears the selection that an earlier check left
    click(CE, 20, 3.0)
    wait_idle()
    NatronGuiTest.drag(CE, 20, 3.0, 20, 3.4, steps=5)
    wait_idle()
    check(key_frames(par)[1][1] > 3.1, "the drag did not move the keyframe at 20: %r" % (key_frames(par),))


def check_undo_after_destroy():
    """Ctrl+Z in the Curve Editor after Effect.destroy() of a node whose keyframe it had moved: the undo command
    moved the keyframes of the destroyed parameter (an assertion, and a crash without assertions). The history is now
    forgotten when it holds an edit of the destroyed node, and kept when it holds none."""
    keys = ((10, 1.0), (20, 3.0), (30, 1.0))
    kept = generator(par_keys=keys)
    kept_par = kept.getParam("par")
    before = key_frames(kept_par)
    drag_key_at_20(kept, kept_par)
    moved = key_frames(kept_par)
    n = undo_index(CE)

    # a node with curves in the Curve Editor that it never edited: its destruction keeps the history
    other = generator(par_keys=keys)
    open_settings_panel(other)
    wait_idle()
    other.destroy()
    wait_idle()
    check(undo_index(CE) == n, "the destruction of a node never edited in the Curve Editor changed its history: %r"
          % NatronGuiTest.getUndoStack(CE))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(kept_par) == before, "the undo after the destruction of another node left %r, not %r"
          % (key_frames(kept_par), before))
    redo(CE)
    check(key_frames(kept_par) == moved, "the redo left %r, not %r" % (key_frames(kept_par), moved))

    # a node whose keyframe the Curve Editor moved: after its destruction, Ctrl+Z there runs nothing
    gone = generator(par_keys=keys)
    drag_key_at_20(gone, gone.getParam("par"))
    gone.destroy()
    wait_idle()
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(kept_par) == moved, "Ctrl+Z after the destruction of an edited node changed another node's "
          "keyframes: %r, not %r" % (key_frames(kept_par), moved))
    kept.destroy()


def check_undo_after_remove_param():
    """Ctrl+Z in the Curve Editor after Effect.removeParam() of a user parameter whose keyframe it had moved: the
    undo command moved the keyframes of the removed parameter, whose GUI was gone (an assertion, and a crash without
    assertions). The history is now forgotten when it holds an edit of the node whose parameter's GUI goes. The row
    of the removed parameter goes too, and a click on the node's row shows its other curves, as in the Dope Sheet
    (test_dope_sheet_regressions.py: check_remove_param_with_selected_keys)."""
    keys = ((10, 1.0), (20, 3.0), (30, 1.0))
    kept = generator(par_keys=keys)
    kept_par = kept.getParam("par")
    drag_key_at_20(kept, kept_par)
    moved = key_frames(kept_par)
    gen = generator(par_keys=((10, 1.0),))  # an animated parameter that stays: the node keeps its row
    user = gen.createDoubleParam("userValue", "User Value")
    for t, v in keys:
        user.setValueAtTime(v, t)
    gen.refreshUserParamsGUI()
    wait_idle()
    drag_key_at_20(gen, user)
    check(gen.removeParam(user), "removeParam() failed")
    wait_idle()
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(kept_par) == moved, "Ctrl+Z after removeParam() of an edited parameter changed another node's "
          "keyframes: %r, not %r" % (key_frames(kept_par), moved))
    try:
        NatronGuiTest.getTreeItemPosition(TREE, "%s/%s" % (gen.getLabel(), "User Value"))
        check(False, "the row of the removed parameter is still shown")
    except ValueError:
        pass
    click_tree_item(TREE, gen.getLabel())  # shows the curves of the node
    wait_idle()
    gen.destroy()
    kept.destroy()


def check_box_transforms_one_undo_step_each():
    """Two drags of a handle of the box of the selected keyframes, one after the other: the second transform merged
    into the first, so that Ctrl+Z undid both."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    keys = key_frames(par)
    click(CE, 28, 2.6)  # clears the selection that an earlier check left
    NatronGuiTest.drag(CE, 5, 0.2, 22, 3.6, steps=10)  # select 10 and 20
    wait_idle()
    NatronGuiTest.drag(CE, 20, 2.0, 24, 2.0, steps=10)  # the middle-right handle of the box
    wait_idle()
    first = key_frames(par)
    check(first != keys, "the first drag did not scale the keyframes")
    right = first[1][0]
    NatronGuiTest.drag(CE, right, 2.0, right + 3, 2.0, steps=10)
    wait_idle()
    second = key_frames(par)
    check(second != first, "the second drag did not scale the keyframes: %r" % (second,))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(key_frames(par) == first, "Ctrl+Z after two drags of the box left %r, not %r (the keyframes after the first)"
          % (key_frames(par), first))
    gen.destroy()


def check_click_on_an_expression_curve():
    """A click on the curve of the expression of a parameter with keyframes selected nothing: only the curve of the
    keyframes was hit-tested."""
    gen = generator(par_keys=((10, 1.0), (20, 3.0), (30, 1.0)), fps_keys=((50, 5.0),))
    par = gen.getParam("par")
    open_settings_panel(gen)
    show_tab("CurveEditor")
    click_tree_item(TREE, gen.getLabel())  # both curves
    NatronGuiTest.sendKey(CE, "A")
    wait_idle()
    par.setExpression("frame / 10 + 1", False, 0)
    wait_idle()
    click(CE, 45, 5.0)  # fps
    check(curve_name().endswith(".fps"), "a click on fps selected %r" % curve_name())
    click(CE, 35, 4.5)  # the expression of par, far from its keyframes' curve (1 there)
    check(curve_name().endswith(".par"), "a click on the expression curve of par selected %r" % curve_name())
    gen.destroy()


def check_expression_field_one_undo_step():
    """The expression field set the expression again when it lost the focus after Return: two "Set expression"
    commands for one edit, and the first Ctrl+Z did nothing."""
    gen = generator(par_keys=((10, 1.0), (30, 1.0)))
    par = gen.getParam("par")
    show(gen, par)
    click(CE, 20, 1.0)  # select the curve
    field = find_widget("CurveEditorExpression")
    n = undo_index(CE)
    field.setText("frame / 10 + 1")
    NatronGuiTest.sendKey("CurveEditorExpression", "Return")
    click(CE, 20, 3.0)  # the field loses the focus
    wait_idle()
    check(undo_index(CE) == n + 1, "one edit of the expression field made %d undo commands: %r"
          % (undo_index(CE) - n, NatronGuiTest.getUndoStack(CE)))
    NatronGuiTest.sendKey(CE, "Ctrl+Z")
    wait_idle()
    check(par.getExpression(0)[0] == "", "the undo of the expression left %r" % (par.getExpression(0),))
    gen.destroy()


def check_removed_animation_hides_the_row():
    """After Param.removeAnimation(), the Curve Editor kept the row and the curve of the parameter: the curve shown
    by the GUI was not cleared, and a row shown when the node was added could not be hidden."""
    gen = generator(par_keys=((10, 1.0),), fps_keys=((50, 5.0),))
    fps = gen.getParam("fps")
    show(gen, gen.getParam("par"))
    row = "%s/%s" % (gen.getLabel(), fps.getLabel())
    NatronGuiTest.getTreeItemPosition(TREE, row)  # shown
    fps.removeAnimation(0)
    wait_idle()
    try:
        NatronGuiTest.getTreeItemPosition(TREE, row)
        raise AssertionError("after removeAnimation(), fps still has a row in the Curve Editor")
    except ValueError:
        pass
    gen.destroy()


def check_new_key_shown_after_hidden_selection():
    """A new key of a parameter of another node was not shown when the only selected rows were hidden (those of a
    parameter that lost its keys): the Curve Editor took them for a selection, and selected neither the new row nor
    its curve."""
    a = generator(par_keys=((10, 1.0),))
    show(a, a.getParam("par"))
    a.getParam("par").deleteValueAtTime(10, 0)  # its rows are hidden, and stay selected
    wait_idle()
    b = generator()
    open_settings_panel(b)
    show_tab("CurveEditor")
    b.getParam("par").setValueAtTime(2.0, 20, 0)
    wait_idle()
    NatronGuiTest.sendKey(CE, "Ctrl+A")
    wait_idle()
    sel = NatronGuiTest.getCurveEditorSelection()
    check([(k["curve"], k["time"]) for k in sel] == [("par", 20.0)],
          "after a key of %s, Select All selects %r: its curve is not shown" % (b.getLabel(), sel))
    a.destroy()
    b.destroy()


def check_frame_expression_curves():
    """F and A framed the keyframes only: the curve of an expression stayed out of view (without keyframes, or with
    keyframes elsewhere), and a value of the expression that is not finite must not break the framing."""
    gen = generator()
    fps = gen.getParam("fps")
    fps.setExpression("frame + 2", False, 0)  # a row, without keyframes
    show(gen, fps, frame=False)
    NatronGuiTest.sendKey(CE, "F")
    wait_idle()
    check(is_visible_in(CE, 20, 22.0) and is_visible_in(CE, 200, 202.0), "F did not frame the expression curve of fps")
    gen.destroy()

    gen = generator(par_keys=((10, 1.0), (20, 3.0)))
    par = gen.getParam("par")
    par.setExpression("frame / 10 + 1", False, 0)  # 21 at frame 200
    show(gen, par)  # A
    check(is_visible_in(CE, 200, 21.0) and is_visible_in(CE, 10, 1.0),
          "A did not frame both the keyframes and the expression of par")
    par.setExpression("float('inf') if 120 < frame < 130 else 3", False, 0)  # not finite from 121 to 129
    NatronGuiTest.sendKey(CE, "A")
    wait_idle()
    check(is_visible_in(CE, 50, 3.0), "with non-finite values of the expression, A did not frame it")
    gen.destroy()


def check_frame_far_from_the_origin():
    """Frame All (A) framed the bounding box of the curves and the origin: the box started at (0, 0), so curves far
    from it were framed with it (keyframes at 100-110 with values 500-510 showed 0-110 x 0-510)."""
    gen = generator(par_keys=((100, 500.0), (110, 510.0)))
    par = gen.getParam("par")
    show(gen, par)  # A
    check(is_visible_in(CE, 100, 500.0) and is_visible_in(CE, 110, 510.0), "A did not show the keyframes")
    check(not is_visible_in(CE, 50, 250.0), "A framed the curve with the origin: (50, 250) is in the view")
    gen.destroy()


CONSTANT = "net.sf.openfx.ConstantPlugin"
COLORLOOKUP = "net.sf.openfx.ColorLookupPlugin"


def lookup_chain():
    """A grey Constant into a ColorLookup into Viewer1, whose master curve maps 1 to 0.5 (the viewer shows about
    0.4): the Constant, the ColorLookup, its lookupTable parameter, and the canvas position of the centre of the
    image."""
    require_plugin(CONSTANT)
    require_plugin(COLORLOOKUP)
    constant = app.createNode(CONSTANT)
    constant.getParam("color").set(0.8, 0.8, 0.8, 1.)
    lookup = app.createNode(COLORLOOKUP)
    lookup.connectInput(0, constant)
    curves = lookup.getParam("lookupTable")
    curves.deleteAllControlPoints(0)
    curves.addControlPoint(0, 0.0, 0.0)
    curves.addControlPoint(0, 1.0, 0.5)
    viewer_node(app).connectInput(0, lookup)
    wait_idle()
    fit_viewer()
    return constant, lookup, curves, rod_center(constant)


def check_renders(curves, centre, what):
    """A change of the master curve of curves re-renders its node: the node's changes are not left in a block
    (KnobHolder::beginChanges()), in which the node doesn't render."""
    shown = []
    for value in (1.0, 0.5):
        curves.setNthControlPoint(0, 1, 1.0, value, value, value)
        wait_idle()
        shown.append(displayed_red(centre[0], centre[1]))
    check(abs(shown[0] - shown[1]) > 20,
          "after %s, a change of the lookup curve doesn't re-render the node (the viewer shows %r): its changes stay "
          "blocked" % (what, shown))


def check_parametric_panel_forgets_its_undo_stack():
    """A keyframe added to a parametric curve in the curve view of its settings panel (a double click) makes the
    undo stack of the curve view the active one; the node is then destroyed with its settings panel. That stack
    stayed registered, and its deleted undo and redo actions stayed those of the Edit menu, which crashed Natron when
    the project was closed (when the test quits)."""
    constant, lookup, curves, centre = lookup_chain()
    open_settings_panel(lookup)
    pc = "ParametricCurves.lookupTable"
    check(is_visible_in(pc, 0.5, curves.getValue(0, 0.5)), "the master curve is not in its view")
    double_click(pc, 0.5, curves.getValue(0, 0.5))
    wait_idle()
    check(curves.getNControlPoints(0) == 3, "the double click left %d control points" % curves.getNControlPoints(0))
    lookup.destroy()
    constant.destroy()
    wait_idle()


def check_pen_up_drags_end_their_blocks():
    """With "Refresh viewer only when editing is finished" (renderOnEditingFinished), a drag of a keyframe, or of the
    box of the selected keyframes, began a block of the node's changes at each step and never ended them: the node
    never rendered again."""
    pen_up = natron.getSettings().getParam("renderOnEditingFinished")
    pen_up_before = pen_up.get()
    pen_up.set(True)
    try:
        constant, lookup, curves, centre = lookup_chain()
        mix = lookup.getParam("mix")
        for t, v in ((10, 1.0), (20, 0.5), (30, 1.0)):
            mix.setValueAtTime(v, t)
        check_renders(curves, centre, "the setup")
        show(lookup, mix)
        click(CE, 28, 0.6)  # clears the selection that an earlier check left
        NatronGuiTest.drag(CE, 20, 0.5, 25, 0.5, steps=10)
        wait_idle()
        check([t for t, _ in key_frames(mix)] == [10.0, 25.0, 30.0],
              "the drag did not move the keyframe at 20 to 25: %r" % key_frames(mix))
        check_renders(curves, centre, "a drag of a keyframe")
        # a box selection of the keyframes at 10 and 25, then a drag of the centre of its box by 3 frames
        NatronGuiTest.drag(CE, 5, 0.4, 27, 1.05, steps=10)
        wait_idle()
        NatronGuiTest.drag(CE, 17.5, 0.75, 20.5, 0.75, steps=6)
        wait_idle()
        check([t for t, _ in key_frames(mix)] == [13.0, 28.0, 30.0],
              "the drag of the selection box did not move the keyframes by 3: %r" % key_frames(mix))
        check_renders(curves, centre, "a drag of the box of the selected keyframes")
        lookup.destroy()
        constant.destroy()
    finally:
        pen_up.set(pen_up_before)


def check_parametric_paste_ends_its_block():
    """A paste of keyframes to a parametric curve, in the curve view of its settings panel, began a block of the
    node's changes per keyframe and ended one: after a paste of two, the node never rendered again."""
    constant, lookup, curves, centre = lookup_chain()
    open_settings_panel(lookup)
    pc = "ParametricCurves.lookupTable"
    mid = curves.getValue(0, 0.5)
    check(is_visible_in(pc, 0.5, mid), "the master curve is not in its view")
    check_renders(curves, centre, "the setup")
    # a click on the master curve selects it (where the keyframes are pasted); Ctrl+A selects the keyframes
    click(pc, 0.5, mid)
    wait_idle()
    NatronGuiTest.sendKey(pc, "Ctrl+A")
    NatronGuiTest.sendKey(pc, "Ctrl+C")
    NatronGuiTest.sendKey(pc, "Ctrl+V")
    wait_idle()
    check(curves.getNControlPoints(0) == 2, "the paste left %d control points" % curves.getNControlPoints(0))
    check_renders(curves, centre, "a paste of keyframes to a parametric curve")
    lookup.destroy()
    constant.destroy()


run_checks([check_add_key_on_a_frame, check_exact_undo_of_a_box_transform, check_undo_after_destroy,
            check_undo_after_remove_param,
            check_keyframe_fields_one_undo_step_per_session, check_keyframe_fields_escape, check_export_end_value_tooltip,
            check_drags_one_undo_step_each, check_box_transforms_one_undo_step_each,
            check_click_on_an_expression_curve, check_expression_field_one_undo_step,
            check_removed_animation_hides_the_row, check_new_key_shown_after_hidden_selection,
            check_frame_expression_curves, check_frame_far_from_the_origin,
            check_parametric_panel_forgets_its_undo_stack,
            check_pen_up_drags_end_their_blocks, check_parametric_paste_ends_its_block])
