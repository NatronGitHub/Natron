# The right-click menus show the keys of their items, also where Qt hides them by default (on macOS, it sets the attribute
# that this test sets): the menu of the Curve Editor, and that of the shapes of a Roto panel. The menu of the Node Graph
# is in test_graph_read_from_write.py.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()
ROTO = "fr.inria.built-in.Roto"
require_plugin(GENERATOR, "net.sf.openfx.RotoPlugin")
QtCore.QCoreApplication.setAttribute(QtCore.Qt.AA_DontShowShortcutsInContextMenus, True)


def keys_shown(target, x, y):
    """The items with a key of the right-click menu of target at x, y, submenus included: {text: (key, whether it is shown)}."""
    items = {}

    def read(menu):
        for a in menu.actions():
            if a.menu() is not None:
                read(a.menu())
            elif not a.shortcut().isEmpty():
                items[a.text().replace("&", "")] = (a.shortcut().toString(QtGui.QKeySequence.PortableText),
                                                    a.isShortcutVisibleInContextMenu())

    def handler(title, text, class_name):
        del title, text, class_name  # unused
        menu = QtWidgets.QApplication.activePopupWidget()
        read(menu)
        menu.close()

    NatronGuiTest.setDialogAnswers([handler])
    click(target, x, y, button="right")
    NatronGuiTest.setDialogAnswers([])
    print("%s: %r" % (target, items))
    return items


# the shapes of a Roto panel
roto = app.createNode(ROTO)
open_settings_panel(roto)
shape = roto.getRotoContext().createEllipse(50, 50, 40, True, 1)
wait_idle()
tree = roto_shapes_tree(roto)
y = NatronGuiTest.getTreeItemPosition(tree.objectName(), roto_item_path(shape))[1]
got = keys_shown(tree.objectName(), tree.columnViewportPosition(0) + tree.columnWidth(0) // 2, y)  # on its name
check(got == {"Delete": ("Backspace", True), "Cut": ("Ctrl+X", True), "Copy": ("Ctrl+C", True), "Paste": ("Ctrl+V", True),
              "Duplicate": ("Alt+C", True)}, "the keys of the menu of a shape: %r" % got)

# the Curve Editor
show_tab("CurveEditor")
CURVE_KEYS = {"Delete Keyframes": "Backspace", "Copy Keyframes": "Ctrl+C", "Paste Keyframes": "Ctrl+V",
              "Select All Keyframes": "Ctrl+A", "Constant Interpolation": "K", "Linear Interpolation": "L",
              "Smooth Interpolation": "Z", "Catmull-Rom Interpolation": "R", "Cubic Interpolation": "C",
              "Horizontal Interpolation": "H", "Break": "X", "Frame All Curves": "A", "Center on Curve": "F"}
got = keys_shown("curveEditor", 0, 0)
check(got == {text: (key, True) for text, key in CURVE_KEYS.items()}, "the keys of the menu of the Curve Editor: %r" % got)

# with a key changed in the Preferences, the menu shows the new one (it showed the default key)
NatronGuiTest.sendKey("NodeGraph", QtGui.QKeySequence(QtGui.QKeySequence.Preferences).toString(
    QtGui.QKeySequence.PortableText) or "Shift+S")
wait_idle()
recorder, = find_widgets(lambda w: isinstance(w, QtWidgets.QLineEdit) and w.placeholderText() == "Type to set shortcut")
window = recorder.window()


def press_button(text):
    button, = [w for w in window.findChildren(QtWidgets.QAbstractButton) if w.text().replace("&", "") == text
               and (text == "Discard" or w.parent() is recorder.parent() or w.parent().isAncestorOf(recorder))]
    button.click()
    wait_idle()


# the rows are read through the model, with no QTreeWidgetItem wrapper (see tree_rows())
rows = [(t, index) for t in window.findChildren(QtWidgets.QTreeWidget) for text, index in tree_rows(t)
        if text == "Linear Interpolation" and index.parent().data() == "CurveEditor"]
check(len(rows) == 1, "Linear Interpolation of the Curve Editor in the shortcuts of the Preferences: %d" % len(rows))
rows[0][0].setCurrentIndex(rows[0][1])
wait_idle()
recorder.clear()
for event_type in (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease):
    QtWidgets.QApplication.sendEvent(recorder, QtGui.QKeyEvent(event_type, QtCore.Qt.Key_J, QtCore.Qt.NoModifier, "j"))
wait_idle()
press_button("Validate")
changed = keys_shown("curveEditor", 0, 0)
press_button("Reset")  # the test mode saves no shortcut
press_button("Discard")
CURVE_KEYS["Linear Interpolation"] = "J"
check(changed == {text: (key, True) for text, key in CURVE_KEYS.items()},
      "the keys of the menu of the Curve Editor, with J for Linear Interpolation: %r" % changed)
