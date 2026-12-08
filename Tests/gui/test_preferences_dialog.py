# Project (#2316, https://github.com/NatronGitHub/Natron/issues/2316): the Preferences window, opened with its
# shortcut: a preference edited in it applies at once, Discard puts back the value it had when the window opened
# (a number, a choice), and Save keeps the new value. The test mode never writes the user's preferences (see
# Test mode in Documentation/source/devel/guitesting.rst).
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

settings = natron.getSettings()
versions = settings.getParam("saveVersions")
check(versions is not None, "no saveVersions setting")
initial = versions.get()


def preferences_window():
    found = find_widgets(lambda w: w.metaObject().className() == "Natron::PreferencesPanel" and w.isVisible())
    return found[0] if found else None


def open_preferences():
    seq = QtGui.QKeySequence(QtGui.QKeySequence.Preferences).toString(QtGui.QKeySequence.PortableText)
    NatronGuiTest.sendKey("NodeGraph", seq or "Shift+S")  # Edit > Preferences...
    wait_idle()
    window = preferences_window()
    check(window is not None, "%s did not open the Preferences window" % (seq or "Shift+S"))
    return window


def window_button(window, text):
    found = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and w.text().replace("&", "") == text
                         and w.isVisible() and w.window().metaObject().className() == "Natron::PreferencesPanel")
    check(len(found) == 1, "the %s button of the Preferences: %d" % (text, len(found)))
    return found[0]


def versions_field():
    boxes = param_widgets("saveVersions", "SpinBox")
    check(len(boxes) == 1, "the Save versions field: %d" % len(boxes))
    return boxes[0]


# the General page is shown first, with "Save versions"
open_preferences()
set_field(versions_field(), str(initial + 3))
check(versions.get() == initial + 3, "the edited preference is %r, not %r" % (versions.get(), initial + 3))
# Discard: the value when the window opened, and the window closes
window_button(preferences_window(), "Discard").click()
wait_idle()
check(preferences_window() is None, "Discard did not close the Preferences window")
check(versions.get() == initial, "Discard did not restore the preference: %r, expected %r" % (versions.get(), initial))


def show_page(label):
    """Click a page in the list of the Preferences window."""
    window = preferences_window()
    for tree in window.findChildren(QtWidgets.QTreeWidget):
        items = tree.findItems(label, QtCore.Qt.MatchExactly | QtCore.Qt.MatchRecursive) if tree.isVisible() else []
        if items:
            tree.scrollToItem(items[0])
            center = tree.visualItemRect(items[0]).center()
            mouse_click(tree.viewport(), center.x(), center.y())
            wait_idle()
            check(tree.currentItem() is items[0], "the click did not show the %s page" % label)
            return
    check(False, "no %s page in the Preferences" % label)


# a choice (Viewer > Auto-proxy level, chosen in its menu): Discard gives it its option back
proxy = settings.getParam("autoProxyLevel")
check(proxy is not None, "no autoProxyLevel setting")
initial_proxy = proxy.get()
open_preferences()
show_page("Viewer")
combos = param_widgets("autoProxyLevel", "ComboBox")
check(len(combos) == 1, "the Auto-proxy level menu: %d" % len(combos))
other = 3 if initial_proxy != 3 else 1
NatronGuiTest.setDialogAnswers([proxy.getOption(other)])
mouse_click(combos[0])  # the menu runs in the press
wait_idle()
NatronGuiTest.setDialogAnswers([])
check(proxy.get() == other, "choosing %r in the menu: %r" % (proxy.getOption(other), proxy.get()))
window_button(preferences_window(), "Discard").click()
wait_idle()
check(proxy.get() == initial_proxy, "Discard did not restore the choice: %r, expected %r"
      % (proxy.get(), initial_proxy))

# Save: the value is kept
open_preferences()
show_page("General")  # the window opens on the page it last showed
set_field(versions_field(), str(initial + 1))
window_button(preferences_window(), "Save").click()
wait_idle()
check(preferences_window() is None, "Save did not close the Preferences window")
check(versions.get() == initial + 1, "Save did not keep the preference: %r" % versions.get())
# opened again, the window shows the saved value
open_preferences()
show_page("General")
check(versions_field().text().strip() == str(initial + 1), "the field shows %r" % versions_field().text())
window_button(preferences_window(), "Discard").click()
wait_idle()
check(versions.get() == initial + 1, "Discard without an edit changed the preference: %r" % versions.get())
versions.set(initial)
