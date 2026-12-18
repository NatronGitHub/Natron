# Regression test for #2777: the project setting "Natron 2.5 Alpha to Color" (natron25AlphaToColor) is hidden from
# the Project Settings panel of a new project, also when a script turns it on, and the panel's Restore Defaults button
# keeps it: it tells where the project comes from (on in a project saved by Natron 2.5), and a reset that turned it off
# would change the renders without showing why. The other settings get their defaults (here the Frame Rate), and the
# panel's Undo gives them back. Restore Defaults keeps a copy of every setting it resets: the Default Layers had none,
# which aborted a Debug build (#2787).
# #2792: a project that opens with the setting on (saved by Natron 2.5) shows it in the panel, so that the user can
# uncheck it and compare the renders; it stays shown when unchecked (the click is undone and redone with the panel's
# buttons), after Reset to default in its right-click menu and after Restore Defaults, which keeps its value, and is
# hidden again in a new project. #2812: there the panel's Undo no longer gives the closed project's values back.
import os
import shutil
import tempfile

import NatronEngine
from natrontest import *

TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText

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


def panel_button(tooltip):
    """The button of the Project Settings panel with tooltip (Natron::Button has no Q_OBJECT: its metaObject() is
    the one of QPushButton)."""
    buttons = project_panel_widgets(lambda w: w.metaObject().className() == "QPushButton" and tooltip in w.toolTip())
    check(len(buttons) == 1, "%d buttons \"%s\" in the Project Settings panel" % (len(buttons), tooltip))
    return buttons[0]


def setting_shown():
    """Whether the panel shows natron25AlphaToColor (on its Settings page, with the Frame Rate)."""
    check(any(w.isVisible() for w in project_panel_widgets(lambda w: w.property("paramName") == "frameRate")),
          "the Project Settings panel doesn't show the Frame Rate")
    return any(w.isVisible()
               for w in project_panel_widgets(lambda w: w.property("paramName") == "natron25AlphaToColor"))


def restore_defaults():
    """Click the Restore Defaults button of the Project Settings panel."""
    panel_button("Restore default values").click()
    wait_idle()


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
check(not setting_shown(), "the Project Settings panel shows natron25AlphaToColor")

restore_defaults()

check_close(frame_rate.getValue(), 24., 1e-9, "the Frame Rate after Restore Defaults")
check(alpha_to_color.getValue(), "Restore Defaults turned natron25AlphaToColor off")

# the panel's Undo button (Restore Defaults is on the undo stack of the panel)
undo_button = panel_button("Undo the last change")
check(undo_button.isEnabled(), "the Undo button of the Project Settings panel is disabled after Restore Defaults")
undo_button.click()
wait_idle()

check_close(frame_rate.getValue(), 30., 1e-9, "the Frame Rate after the undo of Restore Defaults")
check(alpha_to_color.getValue(), "the undo of Restore Defaults turned natron25AlphaToColor off")
check(not setting_shown(), "the Project Settings panel shows natron25AlphaToColor after the undo of Restore Defaults")

# #2792: the new project, saved without the setting (off), as Natron 2.5 saves a project
tmpdir = tempfile.mkdtemp(prefix="natron-test-2792-")
try:
    alpha_to_color.setValue(False)
    saved = os.path.join(tmpdir, "saved.ntp")
    check(app.saveProjectAs(saved, TEXT), "saveProjectAs(%s) failed" % saved)
    with open(saved, "rb") as f:
        data = f.read()
    check(b"natron25AlphaToColor" not in data, "a new project saved natron25AlphaToColor")
    minor = b"<VersionMinor>%d</VersionMinor>" % natron.getNatronVersionMinor()
    check(minor in data, "no %r in the saved project" % minor)
    saved25 = os.path.join(tmpdir, "saved-2.5.ntp")
    with open(saved25, "wb") as f:
        f.write(data.replace(minor, b"<VersionMinor>5</VersionMinor>"))

    check(app.resetProject(), "resetProject() failed")
    wait_idle()
    loaded = app.loadProject(saved25)
    wait_idle()
    check(loaded is not None, "loadProject(%s) failed" % saved25)
    alpha_to_color = loaded.getProjectParam("natron25AlphaToColor")
    frame_rate = loaded.getProjectParam("frameRate")
    check(alpha_to_color.getValue(), "natron25AlphaToColor is off in a project saved by Natron 2.5")
    NatronGuiTest.sendKey("NodeGraph", "S")
    wait_idle()
    check(setting_shown(),
          "the Project Settings panel doesn't show natron25AlphaToColor in a project saved by Natron 2.5")

    # unchecked by the user: still shown; the panel's Undo checks it again, its Redo unchecks it
    boxes = [w for w in param_widgets("natron25AlphaToColor", "AnimatedCheckBox") if in_project_panel(w)]
    check(len(boxes) == 1, "%d natron25AlphaToColor checkboxes in the Project Settings panel" % len(boxes))
    mouse_click(boxes[0])
    wait_idle()
    check(not alpha_to_color.getValue(), "the click on the checkbox left natron25AlphaToColor on")
    check(setting_shown(), "the Project Settings panel hides natron25AlphaToColor once unchecked")
    panel_button("Undo the last change").click()
    wait_idle()
    check(alpha_to_color.getValue(), "the undo of the click left natron25AlphaToColor off")
    panel_button("Redo the last change").click()
    wait_idle()
    check(not alpha_to_color.getValue(), "the redo of the click left natron25AlphaToColor on")
    check(setting_shown(), "the Project Settings panel hides natron25AlphaToColor after the undo and redo")

    # Reset to default in its right-click menu: unchecked, still shown; the panel's Undo checks it again
    alpha_to_color.setValue(True)
    NatronGuiTest.clearDialogLog()
    context_menu(boxes[0], "Reset to default")
    log = NatronGuiTest.getDialogLog()
    check(len(log) == 1 and log[0]["type"] == "menu" and log[0]["answer"] == "Reset to default",
          "the right-click menu of natron25AlphaToColor did not run Reset to default: %r" % (log,))
    check(not alpha_to_color.getValue(), "Reset to default left natron25AlphaToColor on")
    check(setting_shown(), "the Project Settings panel hides natron25AlphaToColor after Reset to default")
    panel_button("Undo the last change").click()
    wait_idle()
    check(alpha_to_color.getValue(), "the undo of Reset to default left natron25AlphaToColor off")
    check(setting_shown(), "the Project Settings panel hides natron25AlphaToColor after the undo of Reset to default")

    # Restore Defaults keeps the setting, and its visible state, unchecked or checked
    for value in (False, True):
        alpha_to_color.setValue(value)
        frame_rate.setValue(30.)
        restore_defaults()
        check_close(frame_rate.getValue(), 24., 1e-9, "the Frame Rate after Restore Defaults")
        check(alpha_to_color.getValue() == value, "Restore Defaults changed natron25AlphaToColor (%r)" % value)
        check(setting_shown(),
              "the Project Settings panel hides natron25AlphaToColor after Restore Defaults (%r)" % value)

    # a new project hides it again (the edited project is not saved)
    NatronGuiTest.setDialogAnswers(["discard"])
    check(loaded.resetProject(), "resetProject() failed")
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    NatronGuiTest.sendKey("NodeGraph", "S")
    wait_idle()
    check(not alpha_to_color.getValue(), "natron25AlphaToColor is on in a new project")
    check(not setting_shown(), "the Project Settings panel shows natron25AlphaToColor in a new project")
    # the panel's Undo would set the closed project's values in the new one, where the setting is hidden (#2812)
    check(not panel_button("Undo the last change").isEnabled(),
          "the Undo button of the Project Settings panel is enabled in a new project")
    check(not panel_button("Redo the last change").isEnabled(),
          "the Redo button of the Project Settings panel is enabled in a new project")
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
