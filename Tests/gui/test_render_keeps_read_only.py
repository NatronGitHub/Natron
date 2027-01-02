# Regression test: a render of a node to files makes its parameters read-only while it runs
# (KnobHolder::setKnobsFrozen()), and its end made those controlled by an expression editable: the menus, the text
# fields, the file and path fields with their buttons and tables, and the slider of a number. An edit there is lost,
# since the expression gives the value. Here, for each of these widgets: editable, read-only during a render of the node,
# read-only with an expression or a link, also after a render, and editable again without them, also if the panel was
# opened with the expression. The number fields stay editable with an expression, on purpose: they edit it.
# Other widgets ignored the expression as soon as it was set, or the render: the buttons that open a file dialog, the
# path tables, the font bar of a rich text, and the wheel and the picker of a colour, which an expression set before the
# panel was opened left disabled for good.
import NatronEngine
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
GATED = "net.natron.test.GatedRender"  # its render waits for the counter GatedRender.go
require_plugin(GENERATOR, GATED)


def slider_moves(name):
    """Whether a click on the slider of a number moves it."""
    sliders = param_widgets(name, "ScaleSliderQWidget")
    check(len(sliders) == 1, "%d sliders for %s" % (len(sliders), name))
    slider, moves = sliders[0], []
    QtCore.QObject.connect(slider, QtCore.SIGNAL("positionChanged(double)"), moves.append)
    for x in (slider.width() // 3, slider.width() // 2):
        mouse_click(slider, x, slider.height() // 2)
    QtCore.QObject.disconnect(slider, QtCore.SIGNAL("positionChanged(double)"), moves.append)
    return bool(moves)


def states(name, class_name, prop, editable_value, buttons):
    """Whether the field of a parameter, then each of its first buttons, is editable. (A file has a second one, which
    reads the file again: it doesn't edit.)"""
    fields = param_widgets(name, class_name)
    check(len(fields) == 1, "%d %s for %s" % (len(fields), class_name, name))
    result = [fields[0].property(prop) == editable_value]
    found = param_widgets(name, "QPushButton")
    check(len(found) >= buttons, "%d buttons for %s instead of %d" % (len(found), name, buttons))
    return result + [b.isEnabled() for b in found[:buttons]]


def line(name):
    return states(name, "LineEdit", "readOnly", False, 0)


def line_and_button(name):
    return states(name, "LineEdit", "readOnly", False, 1)


def rich_text(name):
    bar = param_widgets(name, "QFontComboBox")
    check(len(bar) == 1, "%d font menus for %s" % (len(bar), name))
    return states(name, "AnimatingTextEdit", "readOnlyNatron", False, 3) + [bar[0].isEnabled()]


def color(name):
    """Whether the picker and the wheel of a colour are enabled."""
    widgets = param_widgets(name, "ColorPickerLabel") + param_widgets(name, "QToolButton")
    check(len(widgets) == 2, "%d widgets for %s" % (len(widgets), name))
    return [w.isEnabled() for w in widgets]


def choice(node, name):
    param = node.createChoiceParam(name, name)
    param.setOptions([("a", ""), ("b", ""), ("c", "")])
    return param


def multi_line(node, name):
    param = node.createStringParam(name, name)
    param.setType(NatronEngine.StringParam.TypeEnum.eStringTypeMultiLine)
    return param


def create_rich_text(node, name):
    param = node.createStringParam(name, name)
    param.setType(NatronEngine.StringParam.TypeEnum.eStringTypeRichTextMultiLine)
    return param


def multi_path(node, name):
    param = node.createPathParam(name, name)
    param.setAsMultiPathTable()
    return param


def number(create):
    def make(node, name):
        param = getattr(node, create)(name, name)
        param.setDisplayMinimum(0)
        param.setDisplayMaximum(10)
        return param
    return make


# the name of each parameter: how to create it, an expression, and whether its widgets are editable
CASES = {
    "menu": (choice, "1", lambda n: states(n, "ComboBox", "enabledNatron", True, 0)),
    "text": (lambda node, n: node.createStringParam(n, n), "'driven'", line),
    "multiLine": (multi_line, "'driven'", lambda n: states(n, "AnimatingTextEdit", "readOnlyNatron", False, 0)),
    "richText": (create_rich_text, "'driven'", rich_text),
    "file": (lambda node, n: node.createFileParam(n, n), "'/tmp/driven.png'", line_and_button),
    "outputFile": (lambda node, n: node.createOutputFileParam(n, n), "'/tmp/driven.png'", line_and_button),
    "path": (lambda node, n: node.createPathParam(n, n), "'/tmp'", line_and_button),
    "pathTable": (multi_path, "''", lambda n: states(n, "TableView", "enabled", True, 3)),
    "integer": (number("createIntParam"), "3", lambda n: [slider_moves(n)]),
    "double": (number("createDoubleParam"), "3.5", lambda n: [slider_moves(n)]),
    "color": (lambda node, n: node.createColorParam(n, n, True), "0.5", color),
}


def render():
    app.render(cache, 1, 1)
    check(app.waitForRenders(30.), "the DiskCache still renders")
    wait_idle()


errors = []


def expect(editable, when):
    for name, (_, _, state) in CASES.items():
        found = state(name)
        if found != [editable] * len(found):
            errors.append("%s %s: editable %s" % (name, when, found))


cache = app.createNode("fr.inria.built-in.DiskCache")
gated = app.createNode(GATED)
gated.connectInput(0, app.createNode(GENERATOR))
cache.connectInput(0, gated)
params = {name: create(cache, name) for name, (create, _, _) in CASES.items()}
# the parameters that the links read, on a node that doesn't render
other = app.createNode("fr.inria.built-in.Group")
sources = {name: create(other, name) for name, (create, _, _) in CASES.items()}
for node in (other, cache):
    node.refreshUserParamsGUI()
open_settings_panel(cache)
click_page(cache, "User")
wait_idle()

expect(True, "at first")
for counter in ("go", "inRender", "waitTimeout"):
    set_test_plugin_counter("GatedRender." + counter, 0)
app.render(cache, 1, 1)
check(wait_until(lambda: test_plugin_counter("GatedRender.inRender") == 1, 10., lambda: process(0.05)),
      "the render didn't start")
process(0.2)
expect(False, "during a render")
check(test_plugin_counter("GatedRender.waitTimeout") == 0, "the render didn't wait for the end of the checks")
set_test_plugin_counter("GatedRender.go", 1)
check(app.waitForRenders(30.), "the DiskCache still renders")
wait_idle()
expect(True, "after a render")
for name, (_, expression, _) in CASES.items():
    check(params[name].setExpression(expression, False), "no expression for %s" % name)
wait_idle()
expect(False, "with an expression")
render()
expect(False, "with an expression, after a render")
for name in ("integer", "double"):
    fields = param_widgets(name, "SpinBox")
    if [f.property("readOnly") for f in fields] != [False]:
        errors.append("the field of %s doesn't edit its expression" % name)
for name in CASES:
    params[name].setExpression("", False)
wait_idle()
expect(True, "without its expression")

# the wheel and the picker set every channel: the expression of one is enough
params["color"].setExpression("0.5", False, 1)
wait_idle()
if color("color") != [False, False]:
    errors.append("an expression on the second channel: %s" % color("color"))
params["color"].setExpression("", False, 1)
wait_idle()
if color("color") != [True, True]:
    errors.append("without the expression of the second channel: %s" % color("color"))

for name in CASES:
    check(params[name].slaveTo(sources[name], 0, 0), "no link for %s" % name)
wait_idle()
expect(False, "linked")
render()
expect(False, "linked, after a render")
for name in CASES:
    params[name].unslave(0)
wait_idle()
expect(True, "without its link")

# a panel opened while the parameters have their expression
close_settings_panel(cache)
late = app.createNode("fr.inria.built-in.DiskCache")
params = {name: create(late, name) for name, (create, _, _) in CASES.items()}
for name, (_, expression, _) in CASES.items():
    check(params[name].setExpression(expression, False), "no expression for %s" % name)
late.refreshUserParamsGUI()
open_settings_panel(late)
click_page(late, "User")
wait_idle()
expect(False, "in a panel opened with the expression")
for name in CASES:
    params[name].setExpression("", False)
wait_idle()
expect(True, "without the expression that the panel was opened with")

check(not errors, "\n".join(errors))
