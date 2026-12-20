# A parameter or a Python panel named with a Python keyword, in the Python code that the GUI writes (#3182):
# - a parameter dropped onto the Script Editor (Ctrl+drag from its field) writes the code that reads it:
#   "Group1.if.get()" was a SyntaxError, it is now 'getattr(Group1, "if").get()', which an expression runs;
# - a Python panel named "if" (PyPanel(), which allows keywords) gets its attribute on its pane,
#   getattr(app1.pane1, "if"): "app1.pane1.if = ..." was refused with an error, and closing the panel printed a
#   SyntaxError ("del app1.pane1.if").
import __main__  # app1, whose attributes Natron declares (natron.getGuiInstance(0) is another App object)

import NatronGui
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def editor_widget(class_name):
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::" + class_name)
    check(len(found) == 1, "%s widgets: %d" % (class_name, len(found)))
    return found[0]


inp = editor_widget("InputScriptTextEdit")
out = editor_widget("OutputScriptTextEdit")


def check_no_error(what):
    """The Script Editor shows no Python error."""
    text = out.toPlainText()
    for error in ("SyntaxError", "keyword", "Traceback"):
        check(error not in text, "%s: the Script Editor shows an error: %r" % (what, text))


# --- a keyword parameter dropped onto the Script Editor
group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "createNode(Group) failed")
group.setScriptName("Group1")
keyword = group.createIntParam("if", "If")
keyword.set(5)
reader = group.createIntParam("reader", "Reader")
group.refreshUserParamsGUI()
open_settings_panel(group)
click_page(group, "User")
wait_idle()
field = param_field("if")
field.setObjectName("KeywordParamField")
inp.viewport().setObjectName("ScriptInputViewport")
inp.clear()
out.clear()
FW, FH = field.width() / 2.0, field.height() / 2.0
start = QtWidgets.QApplication.startDragDistance() + 5
NatronGuiTest.penEvent("KeywordParamField", "move", FW, FH, "none", "ctrl")
NatronGuiTest.penEvent("KeywordParamField", "press", FW, FH, "left", "ctrl")
NatronGuiTest.penEvent("KeywordParamField", "move", FW + start, FH, "none", "ctrl")  # the drag starts
wait_idle()
NatronGuiTest.penEvent("ScriptInputViewport", "move", 10, 10, "none", "ctrl")
NatronGuiTest.penEvent("ScriptInputViewport", "move", 12, 10, "none", "ctrl")
NatronGuiTest.penEvent("ScriptInputViewport", "release", 12, 10, "left", "ctrl")
wait_idle()
text = inp.toPlainText().strip()
check(text, "nothing was dropped onto the Script Editor")
try:
    compile(text, "<dropped>", "eval")
except SyntaxError as e:
    raise AssertionError("the dropped text %r is not Python: %s" % (text, e))
# the text is what an expression of the group's other parameter, in the scope of Group1, runs
reader.setExpression(text, False)
check(reader.get() == 5, "the expression %r of reader gives %r, expected 5" % (text, reader.get()))
inp.clear()

# --- a Python panel named with a keyword
panel = NatronGui.PyPanel("if", "If", False, app)
check(panel.getPanelScriptName() == "if", "the panel is named %r" % panel.getPanelScriptName())
panes = [p for p in (app.getTabWidget("pane%d" % i) for i in range(1, 12)) if p is not None]
check(panes, "no pane")
pane = panes[-1]
pane_name = pane.getScriptName()
out.clear()
check(pane.appendTab(panel), "appendTab() failed")
wait_idle()
check_no_error("adding the panel if")
pane_attribute = getattr(__main__.app1, pane_name)
check(hasattr(pane_attribute, "if"), "app1.%s has no attribute 'if'" % pane_name)
# closed: its attribute on the pane is deleted, with delattr()
labels = [pane.getTabLabel(i) for i in range(pane.count())]
check("If" in labels, "the panel If is not in its pane: %r" % labels)
pane.closeTab(labels.index("If"))
wait_idle()
check_no_error("closing the panel if")
check(not hasattr(pane_attribute, "if"), "the attribute of the closed panel if is still there")
