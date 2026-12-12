# Regression test for #2777: the project setting "Natron 2.5 Alpha to Color" (natron25AlphaToColor) is hidden from
# the Project Settings panel, and the panel's Restore Defaults button keeps it: it tells where the project comes from
# (on in a project saved by Natron 2.5), and a reset that turned it off would change the renders without showing why.
# The other settings get their defaults (here the Frame Rate), and the panel's Undo gives them back. Restore Defaults
# keeps a copy of every setting it resets: the Default Layers had none, which aborted a Debug build (#2787).
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def in_project_panel(w):
    """Whether w is in the Project Settings panel (a Natron::DockablePanel; node panels are NodeSettingsPanels)."""
    while w is not None:
        if w.metaObject().className() == "Natron::DockablePanel":
            return True
        w = w.parentWidget()
    return False


def project_panel_widgets(predicate):
    """The widgets of the Project Settings panel for which predicate(w) is true."""
    return find_widgets(lambda w: predicate(w) and in_project_panel(w))


alpha_to_color = app.getProjectParam("natron25AlphaToColor")
frame_rate = app.getProjectParam("frameRate")
check(alpha_to_color is not None and frame_rate is not None, "no natron25AlphaToColor or frameRate project parameter")
check(not alpha_to_color.getValue(), "natron25AlphaToColor is on in a new project")

# as in a project saved by Natron 2.5, with a setting changed by the user
alpha_to_color.setValue(True)
frame_rate.setValue(30.)

# the panel (S in the Node Graph) shows the Frame Rate, not the hidden setting
NatronGuiTest.sendKey("NodeGraph", "S")
wait_idle()
check(any(w.isVisible() for w in project_panel_widgets(lambda w: w.property("paramName") == "frameRate")),
      "the Project Settings panel doesn't show the Frame Rate")
check(not any(w.isVisible() for w in project_panel_widgets(lambda w: w.property("paramName") == "natron25AlphaToColor")),
      "the Project Settings panel shows natron25AlphaToColor")

# Natron::Button has no Q_OBJECT: its metaObject() is the one of QPushButton
buttons = project_panel_widgets(lambda w: w.metaObject().className() == "QPushButton"
                                and "Restore default values" in w.toolTip())
check(len(buttons) == 1, "%d Restore Defaults buttons in the Project Settings panel" % len(buttons))
buttons[0].click()
wait_idle()

check_close(frame_rate.getValue(), 24., 1e-9, "the Frame Rate after Restore Defaults")
check(alpha_to_color.getValue(), "Restore Defaults turned natron25AlphaToColor off")

# the panel's Undo button (Restore Defaults is on the undo stack of the panel)
undo_buttons = project_panel_widgets(lambda w: w.metaObject().className() == "QPushButton"
                                     and "Undo the last change" in w.toolTip())
check(len(undo_buttons) == 1, "%d Undo buttons in the Project Settings panel" % len(undo_buttons))
check(undo_buttons[0].isEnabled(), "the Undo button of the Project Settings panel is disabled after Restore Defaults")
undo_buttons[0].click()
wait_idle()

check_close(frame_rate.getValue(), 30., 1e-9, "the Frame Rate after the undo of Restore Defaults")
check(alpha_to_color.getValue(), "the undo of Restore Defaults turned natron25AlphaToColor off")
