# The settings panel creates the widgets of a secret parameter that has its own row only when the parameter is first
# shown: most of the parameters of a plug-in with thousands of them (a grid of points) are secret, and creating their
# widgets made its panel slow to open. The row of the parameter is reserved, so the parameter appears where it would
# have been, and its widgets show its current state.
# net.natron.test.ManyParams1000 (Tests/OfxTestPlugin/NatronTestPluginManyParams.cpp) has 1000 secret Double2D
# parameters p<k> in the closed groups grid0 (p0 to p499) and grid1, a secret Double2D pageHidden in the page,
# between grid1 and after, a secret Integer intHidden after after, and a tab "tabs" that holds a secret Double inTab
# before a visible Double tabShown. The test edits secret parameters while they have no widgets (a value, a keyframe,
# an expression, a link, Restore Defaults and its undo), then shows them, in the page, in a group and in a tab, and
# checks their place and what their fields show.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

PLUGIN = "net.natron.test.ManyParams1000"
require_plugin(PLUGIN)

node = app.createNode(PLUGIN)
check(node is not None, "createNode(%s) failed" % PLUGIN)
open_settings_panel(node)
panel = settings_panel(node)


def widgets_of(name):
    """All the widgets of the parameter in the panel, shown or not."""
    return [w for w in panel.findChildren(QtWidgets.QWidget) if w.property("paramName") == name]


def secret_widgets():
    """The names of the secret parameters that have widgets in the panel."""
    names = set(w.property("paramName") for w in panel.findChildren(QtWidgets.QWidget))
    return sorted(n for n in names
                  if n and (n in ("pageHidden", "intHidden", "inTab") or (n[0] == "p" and n[1:].isdigit())))


def panel_button(tooltip):
    """The button of the panel whose tooltip has that text (Natron::Button has no Q_OBJECT: its metaObject() is the one
    of QPushButton)."""
    buttons = [b for b in panel.findChildren(QtWidgets.QPushButton) if tooltip in b.toolTip()]
    check(len(buttons) == 1, "%d buttons \"%s\" in the settings panel" % (len(buttons), tooltip))
    return buttons[0]


def fields(name, count=2):
    """The visible spin boxes of the parameter, from left to right: count of them."""
    boxes = param_widgets(name, "SpinBox")
    check(len(boxes) == count, "%s: %d visible spin boxes, expected %d" % (name, len(boxes), count))
    return boxes


def height(widget):
    """The height of widget in the page of the parameters."""
    return widget.mapTo(widgets_of("amount")[0].window(), QtCore.QPoint(0, 0)).y()


def shows(name, values, what):
    """The fields of the parameter show values."""
    shown = [float(b.text()) for b in fields(name, len(values))]
    check(all(abs(a - b) < 1e-9 for a, b in zip(shown, values)), "%s: %s shows %r, expected %r"
          % (what, name, shown, values))


check(secret_widgets() == [], "the secret parameters have widgets when the panel opens: %r" % secret_widgets()[:10])

# edits of secret parameters, which have no widgets
amount = node.getParam("amount")
p10, p11, p12, p13 = [node.getParam("p%d" % k) for k in (10, 11, 12, 13)]
page_hidden = node.getParam("pageHidden")
int_hidden = node.getParam("intHidden")
in_tab = node.getParam("inTab")
p10.setValue(1.5, 0)
int_hidden.setValue(7)
in_tab.setValue(2.5)
page_hidden.setValue(3.0, 1)
p11.setValueAtTime(2.0, 5, 0)
check(p11.getIsAnimated(0), "p11: no keyframe")

# Restore Defaults, and its undo, set the secret parameters too (an undo command on parameters without widgets)
panel_button("Restore default values").click()
wait_idle()
check(p10.getValue(0) == 0 and page_hidden.getValue(1) == 0,
      "Restore Defaults left p10 at %r and pageHidden at %r" % (p10.getValue(0), page_hidden.getValue(1)))
panel_button("Undo the last change").click()
wait_idle()
check(p10.getValue(0) == 1.5 and page_hidden.getValue(1) == 3.0,
      "the undo of Restore Defaults left p10 at %r and pageHidden at %r" % (p10.getValue(0), page_hidden.getValue(1)))
check(p11.getIsAnimated(0), "the undo of Restore Defaults left p11 without its keyframe")
check(p12.setExpression("thisNode.amount.get() * 2", False, 0), "p12: setExpression() failed")
check(p13.slaveTo(amount, 0, 0), "p13: slaveTo(amount) failed")
amount.setValue(0.25)
wait_idle()
check(abs(p12.getValue(0) - 0.5) < 1e-9 and abs(p13.getValue(0) - 0.25) < 1e-9,
      "the expression and the link: p12 %r, p13 %r" % (p12.getValue(0), p13.getValue(0)))
check_no_traceback("an expression and a link on secret parameters")
check(secret_widgets() == [], "edits of secret parameters gave them widgets: %r" % secret_widgets())

# a secret parameter of the page, shown: in its row, between grid1 and after, with its value
page_hidden.setVisible(True)
wait_idle()
shows("pageHidden", [0.0, 3.0], "shown in the page")
heights = [height(widgets_of("grid1")[0]), height(fields("pageHidden")[0]), height(fields("after")[0])]
check(heights == sorted(heights) and len(set(heights)) == 3,
      "grid1, pageHidden and after are at the heights %r" % heights)
check(secret_widgets() == ["pageHidden"], "showing pageHidden gave widgets to %r" % secret_widgets())

# a secret Integer parameter of the page, shown
int_hidden.setVisible(True)
wait_idle()
shows("intHidden", [7.0], "an Integer shown in the page")
heights = [height(fields("after")[0]), height(fields("intHidden", 1)[0])]
check(heights == sorted(heights) and len(set(heights)) == 2, "after and intHidden are at the heights %r" % heights)

# a secret parameter of a tab, shown: in its row of the tab, before tabShown
in_tab.setVisible(True)
wait_idle()
shows("inTab", [2.5], "shown in the tab tabs")
heights = [height(fields("inTab", 1)[0]), height(fields("tabShown", 1)[0])]
check(heights == sorted(heights) and len(set(heights)) == 2, "inTab and tabShown are at the heights %r" % heights)
check(secret_widgets() == ["inTab", "intHidden", "pageHidden"], "showing three parameters gave widgets to %r"
      % secret_widgets())

# a secret parameter of a closed group, shown: it gets its widgets when the group opens
p10.setVisible(True)
wait_idle()
check(param_widgets("p10") == [], "p10 is shown in the closed group grid0")
node.getParam("grid0").setOpened(True)
wait_idle()
shows("p10", [1.5, 0.0], "shown in the group grid0, opened")
heights = [height(widgets_of("grid0")[0]), height(fields("p10")[0]), height(widgets_of("grid1")[0])]
check(heights == sorted(heights) and len(set(heights)) == 3, "grid0, p10 and grid1 are at the heights %r" % heights)

# the parameters edited while they had no widgets: a keyframe, an expression, a link
for p in (p11, p12, p13):
    p.setVisible(True)
wait_idle()
check(fields("p11")[0].property("animation") in (1, 2), "p11 (a keyframe): its field has the animation state %r"
      % fields("p11")[0].property("animation"))
check(fields("p12")[0].property("animation") == 3, "p12 (an expression): its field has the animation state %r"
      % fields("p12")[0].property("animation"))
shows("p12", [0.5, 0.0], "an expression")
shows("p13", [0.25, 0.0], "a link")
check(fields("p13")[0].isReadOnly() and not fields("p13")[1].isReadOnly(),
      "p13 (dimension 0 linked): the read-only states of its fields are %r"
      % [b.isReadOnly() for b in fields("p13")])
# the widgets follow the edits made after they are created
set_field(param_field("amount", count=1), "0.4")
shows("p12", [0.8, 0.0], "an expression, after an edit of amount in the panel")
shows("p13", [0.4, 0.0], "a link, after an edit of amount in the panel")

# hidden and shown again: the same widgets, not new ones
count = len(widgets_of("p10"))
p10.setVisible(False)
wait_idle()
check(param_widgets("p10") == [], "p10 is still shown after setVisible(False)")
p10.setVisible(True)
wait_idle()
shows("p10", [1.5, 0.0], "shown again")
check(len(widgets_of("p10")) == count, "p10 has %d widgets after it is shown again, %d before"
      % (len(widgets_of("p10")), count))
check_no_traceback("showing the secret parameters")
print("the secret parameters get their widgets, in their rows, when they are first shown")
