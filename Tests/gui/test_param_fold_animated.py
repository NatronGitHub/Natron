# Properties panel (#204, https://github.com/NatronGitHub/Natron/issues/204): a parameter of several dimensions folded
# to one value with its dimension switch button stays folded while it is animated, as the user animates it: Set Key on
# the folded field, another frame, a value typed or set with the slider there (which keys all the dimensions), frames
# between and on the keys, and a fold after an unfold.
# - A 3D double, which is never folded automatically, is the regression check of #204: the refresh of its panel at
#   each frame change unfolded it (KnobGuiValue::updateGUI() until a53e69ca48).
# - An RGBA color, the parameter of the report (Multiply's Value), checks the same steps on a parameter that is folded
#   automatically when its channels are equal (every color since 2.3.0, KnobGuiColor::isAutoFoldDimensionsEnabled()).
# Both are user parameters of a Group, so the test needs no plug-in.
import NatronGuiTest
from natrontest import *

SET_KEY = "Set Key (all dimensions)"  # the item of the menu of a folded field


def check_fold_while_animating(node, name):
    """Fold a parameter of node, animate it from its settings panel and check that it stays folded.

    Args:
      node: the node whose settings panel is open and shows the parameter.
      name: the script name of a parameter of several equal dimensions, without keys, with a slider.
    """
    param = node.getParam(name)
    ndims = param.getNumDimensions()
    what0 = "%s.%s" % (node.getScriptName(), name)
    print("%s: %d dimensions" % (what0, ndims))

    def fields():
        return param_widgets(name, "SpinBox")

    def switch_button():
        # the checkable button labelled with the number of dimensions; Natron::Button has no Q_OBJECT, so its class
        # name is QPushButton's
        buttons = [w for w in param_widgets(name, "QPushButton") if w.isCheckable()]
        check(len(buttons) == 1, "%s: %d dimension switch buttons" % (what0, len(buttons)))
        return buttons[0]

    def check_folded(what):
        boxes, button = fields(), switch_button()
        check(len(boxes) == 1 and not button.isChecked(),
              "%s %s: %d fields, switch checked %r (expected the folded field)" % (what0, what, len(boxes),
                                                                                  button.isChecked()))
        return boxes[0]

    def keys():
        return [param.getNumKeys(i) for i in range(ndims)]

    def values(frame):
        return [param.getValueAtTime(frame, i) for i in range(ndims)]

    def go_to(frame):
        app.timelineSetTime(frame)
        wait_idle()

    def fold():
        if len(fields()) > 1:  # the dimensions are equal: no question
            mouse_click(switch_button())
            wait_idle()

    go_to(1)
    fold()
    field = check_folded("after the fold")

    # Set Key on the folded field keys every dimension at frame 1, and the parameter stays folded
    NatronGuiTest.clearDialogLog()
    context_menu(field, SET_KEY)
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["answer"] == SET_KEY, "%s: the menu did not run Set Key: %r" % (what0, log))
    check(keys() == [1] * ndims, "%s: Set Key on the folded field: keys %r" % (what0, keys()))
    check_folded("after Set Key")

    # another frame: still folded; a value typed there keys every dimension, and the parameter stays folded
    go_to(10)
    field = check_folded("at frame 10")
    set_field(field, "0.5")
    check(keys() == [2] * ndims and values(10) == [0.5] * ndims,
          "%s: a value typed at frame 10: keys %r, %r" % (what0, keys(), values(10)))
    check_folded("after a value typed at frame 10")

    # the slider at another frame keys every dimension too
    go_to(20)
    check_folded("at frame 20")
    sliders = param_widgets(name, "ScaleSliderQWidget")
    check(len(sliders) == 1, "%s: %d sliders" % (what0, len(sliders)))
    mouse_click(sliders[0], sliders[0].width() / 4, sliders[0].height() / 2)
    wait_idle()
    v20 = values(20)
    check(keys() == [3] * ndims and len(set(v20)) == 1 and v20[0] != 0.5,
          "%s: the slider at frame 20: keys %r, %r" % (what0, keys(), v20))
    check_folded("after the slider at frame 20")

    # frames between and on the keys
    for frame in (5, 1, 15, 10, 20, 30):
        go_to(frame)
        check_folded("at frame %d" % frame)

    # unfold, then fold again, and type in the folded field once more (at frame 30)
    mouse_click(switch_button())
    wait_idle()
    check(len(fields()) == ndims and switch_button().isChecked(), "%s: unfold: %d fields" % (what0, len(fields())))
    fold()
    field = check_folded("folded again")
    set_field(field, "0.25")
    check(keys() == [4] * ndims and values(30) == [0.25] * ndims,
          "%s: a value typed at frame 30 after a new fold: keys %r, %r" % (what0, keys(), values(30)))
    go_to(10)
    check_folded("at frame 10 after a new fold")


group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "createNode(Group) failed")
p3d = group.createDouble3DParam("t3D", "Double 3D")
rgba = group.createColorParam("tRGBA", "RGBA", True)
for p in (p3d, rgba):
    for i in range(p.getNumDimensions()):  # a display range makes the slider visible, and with it the switch button
        p.setDisplayMinimum(0.0, i)
        p.setDisplayMaximum(1.0, i)
group.refreshUserParamsGUI()
open_settings_panel(group)
click_page(group, "User")
check_fold_while_animating(group, "t3D")
check_fold_while_animating(group, "tRGBA")
