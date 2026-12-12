# Properties panel: what leaving a numeric field commits. A value typed in a field is never lost when the focus
# leaves it, whatever keys came after it (a cursor key after the typed value made the focus out commit nothing).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

node = app.createNode("fr.inria.built-in.Group")
check(node is not None, "createNode(Group) failed")
panel = node.getScriptName()
plain = node.createDoubleParam("tPlain", "Plain")
other = node.createDoubleParam("tOther", "Other")
node.refreshUserParamsGUI()
open_settings_panel(node)
click_page(node, "User")

def field(param_name, dimension=0):
    """The field of dimension of a parameter, named f_<param>_<dimension> for the harness."""
    boxes = param_widgets(param_name, "SpinBox")
    check(len(boxes) > dimension, "%s: %d spin boxes" % (param_name, len(boxes)))
    boxes[dimension].setObjectName("f_%s_%d" % (param_name, dimension))
    return boxes[dimension]


def click_in(param_name, dimension=0):
    """A click in the field, as the user does: it gets the focus."""
    w = field(param_name, dimension)
    click(w.objectName(), w.width() / 2.0, w.height() / 2.0)
    return w


def keys(param_name, sequence, dimension=0):
    """Keys typed in the field (a comma-separated QKeySequence, see NatronGuiTest.sendKey())."""
    NatronGuiTest.sendKey(field(param_name, dimension).objectName(), sequence)
    wait_idle()


def number(text):
    try:
        return float(text)
    except ValueError:
        return None


def check_shows(param_name, value, what, dimension=0):
    shown = field(param_name, dimension).text()
    check(number(shown) is not None and abs(number(shown) - value) < 1e-6,
          "%s: the field of %s shows %r, the value is %r" % (what, param_name, shown, value))


# A typed value is committed when the focus leaves the field, without Return, also after keys that don't change it
for i, after in enumerate(("", "Left", "Home", "End,Left,Right", "Shift+Home")):
    value = 4.0 + i
    click_in("tPlain")
    keys("tPlain", "Ctrl+A")
    keys("tPlain", str(int(value)))
    if after:
        keys("tPlain", after)
    click_in("tOther")
    check_close(plain.get(), value, 1e-9, "%s typed, then %r, then a click in another field" % (value, after))
    check(undo_action_text() == "Undo Set value of %s.Plain" % panel,
          "the undo step of the typed value: %r" % undo_action_text())
    check_shows("tPlain", value, "after the click elsewhere")
undo(panel)
check_close(plain.get(), 7.0, 1e-9, "undo of the last typed value")
redo(panel)
check_close(plain.get(), 8.0, 1e-9, "redo of the last typed value")

# A value typed, Return, then the focus out: one undo step, the value kept
click_in("tPlain")
keys("tPlain", "Ctrl+A,2,Return")
check_close(plain.get(), 2.0, 1e-9, "2 typed and Return")
click_in("tOther")
check_close(plain.get(), 2.0, 1e-9, "the focus out after Return")
undo(panel)
check_close(plain.get(), 8.0, 1e-9, "one undo after Return and the focus out")
redo(panel)
