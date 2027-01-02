# The GPU API order, edited in the Preferences (the GPU Rendering page for all the plug-ins, the Plug-ins page for one),
# and in the Node tab of a node. The Up and Down buttons, and Ctrl+Up and Ctrl+Down in the list, move an entry. The three
# lists have the same five entries on every computer (test_gpu_api_order_no_gpu.py runs this test without a GPU), in two
# states: the GPU APIs below CPU are struck out; what the plug-in can't render with on this computer is grey and in
# italics, and can be moved too. For a plug-in that can't render on the CPU, CPU is grey, and nothing below it is struck
# out. A plug-in and a node have the order of the level above until their checkbox is unchecked, and show it. An edit of a
# node is undone with Undo, one of the Preferences with Discard. The editors fit the window: their buttons and lists are
# not cut.
# A software OpenGL renderer will do, for the nodes that can't render on the CPU: Natron offers them only if it can render
# with one of their APIs.
# NatronGuiTest: env NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1
import sys

import NatronGuiTest
from natroncontrast import contrast
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

GPU = "net.natron.test.GPUApis"  # supports all the GPU APIs
NO_CPU = "net.natron.test.GPUApisNoCPU"  # the same, but it can't render on the CPU
OPENGL_ONLY = "net.natron.test.GLAttachFailedNeeded"  # needs OpenGL, and supports no other GPU API
THIS_OS = "net.natron.test.GPUApisNoCPUNoGL"  # can't render on the CPU, and supports the buffer APIs of this OS only
NO_GPU = "net.natron.test.Obsolete"
require_plugin(GPU, NO_GPU)

DEFAULT = ["Metal", "CUDA", "OpenCL", "OpenGL", "CPU"]


def has_device(api):
    """Whether this computer can render with api: one of its devices can be enabled in the Preferences."""
    name = {"Metal": "metalDevice", "CUDA": "cudaDevice", "OpenCL": "openCLDevice", "OpenGL": "openGLDevice"}[api]
    i = 0
    while natron.getSettings().getParam("%s%d" % (name, i)) is not None:
        if natron.getSettings().getParam("%s%d" % (name, i)).getIsEnabled(0):
            return True
        i += 1
    return False


MISSING = [api for api in DEFAULT[:-1] if not has_device(api)]


class Editor(object):
    """The visible GPU API order editor in the window or panel for which accept(widget) is true."""

    def __init__(self, accept, what):
        lists = find_widgets(lambda w: w.objectName() == "GPUApiOrderList" and w.isVisible() and accept(w))
        check(len(lists) == 1, "%s: %d editors" % (what, len(lists)))
        self.what = what
        self.list = lists[0]
        self.widget = self.list.parentWidget()

    def child(self, name):
        found = [w for w in self.widget.findChildren(QtWidgets.QAbstractButton) if w.objectName() == name]
        check(len(found) == 1, "%s: %d %s" % (self.what, len(found), name))
        return found[0]

    def index(self, row):
        # not self.list.item(row): PySide keeps the Python object of an item that Natron deletes (when it refills the
        # list), and may give it for another object made later at the same address
        return self.list.model().index(row, 0)

    def entries(self):
        return [self.index(i).data(QtCore.Qt.UserRole) for i in range(self.list.count())]

    def check_shown(self, expected, grey=(), struck=None):
        """The entries are expected, in the states expected, with a tooltip that says why, and nothing is cut.

        grey: the entries that the plug-in can't render with on this computer. struck: the ones that are not used, by
        default those after CPU, if it isn't grey.
        """
        check(self.entries() == expected, "%s shows %r, expected %r" % (self.what, self.entries(), expected))
        if struck is None:
            struck = [] if "CPU" in grey else expected[expected.index("CPU") + 1:]
        for i, entry in enumerate(expected):
            index = self.index(i)
            check(index.data() == entry, "%s: %r for %s" % (self.what, index.data(), entry))
            font = index.data(QtCore.Qt.FontRole)
            check(font.strikeOut() == (entry in struck), "%s: %s is struck out: %r" % (self.what, entry, font.strikeOut()))
            check(font.italic() == (entry in grey), "%s: %s is in italics: %r" % (self.what, entry, font.italic()))
            check(bool(index.flags() & QtCore.Qt.ItemIsSelectable), "%s: %s can't be selected" % (self.what, entry))
            tip = index.data(QtCore.Qt.ToolTipRole) or ""
            check(("is not used" in tip) == (entry in struck), "%s: the tooltip of %s: %r" % (self.what, entry, tip))
            check(any(t in tip for t in ("is not available on this", "doesn't support", "can't render on the CPU\n")) or
                  tip.endswith("plug-in can't render on the CPU") if entry in grey else "is not available" not in tip,
                  "%s: the tooltip of %s: %r" % (self.what, entry, tip))
            color = index.data(QtCore.Qt.ForegroundRole)
            check((color is not None) == (entry in grey), "%s: the colour of %s: %r" % (self.what, entry, color))
            if entry in grey:  # legible on the background of the list (palette(light)), and not like the other entries
                grey_text = color.color().getRgb()[:3]
                text, background = [self.list.palette().color(QtGui.QPalette.Active, role).getRgb()[:3]
                                    for role in (QtGui.QPalette.Text, QtGui.QPalette.Light)]
                check(contrast(grey_text, background) >= 3 and contrast(grey_text, text) >= 1.5,
                      "%s: %s, %r on %r, the others %r" % (self.what, entry, grey_text, background, text))
        self.scroll_to()
        for box in self.widget.findChildren(QtWidgets.QCheckBox):  # none in the GPU Rendering page
            check(box.width() >= box.sizeHint().width(), "%s: \"%s\" is cut" % (self.what, box.text()))
        for w in (self.list, self.child("GPUApiOrderUp"), self.child("GPUApiOrderDown")):
            shown = w.visibleRegion().boundingRect()
            check(shown == w.rect(), "%s: %s is cut: %r of %r" % (self.what, w.objectName(), shown, w.rect()))
        last = self.list.visualRect(self.index(self.list.count() - 1))
        check(self.list.viewport().rect().contains(last), "%s: the last entry %r is cut" % (self.what, last))

    def scroll_to(self):
        """Scrolls the page that holds the editor so that all of it is shown."""
        parent = self.widget.parentWidget()
        while parent is not None:
            if isinstance(parent, QtWidgets.QScrollArea):
                parent.ensureWidgetVisible(self.widget)
            parent = parent.parentWidget()
        wait_idle()

    def select(self, entry):
        self.scroll_to()
        center = self.list.visualRect(self.index(self.entries().index(entry))).center()
        mouse_click(self.list.viewport(), center.x(), center.y())
        wait_idle()
        check(self.list.currentIndex().data(QtCore.Qt.UserRole) == entry,
              "%s: the click did not select %s" % (self.what, entry))

    def click(self, name):
        self.scroll_to()
        button = self.child(name)
        check(button.isEnabled(), "%s: %s is disabled" % (self.what, name))
        if isinstance(button, QtWidgets.QCheckBox):
            mouse_click(button, 8, button.height() // 2)
        else:
            mouse_click(button, button.width() // 2, button.height() // 2)
        wait_idle()

    def check_buttons(self, up, down):
        states = (self.child("GPUApiOrderUp").isEnabled(), self.child("GPUApiOrderDown").isEnabled())
        check(states == (up, down), "%s: Up, Down enabled: %r, expected %r" % (self.what, states, (up, down)))

    def check_inherits(self, inherits):
        box = self.child("GPUApiOrderInherit")
        check(box.isChecked() == inherits, "%s: \"%s\" is %s" % (self.what, box.text(), box.isChecked()))
        check(self.list.isEnabled() == (not inherits), "%s: the list is enabled: %r" % (self.what, self.list.isEnabled()))


def in_preferences(w):
    return w.window().metaObject().className() == "Natron::PreferencesPanel"


def setting(name):
    return natron.getSettings().getParam(name).getValue()


def check_setting(name, expected):
    check(setting(name) == expected, "%s is %r, expected %r" % (name, setting(name), expected))


def select_plugin(plugin_id):
    """Selects the row of plugin_id in the Plug-ins page; returns its GPU APIs cell."""
    views = find_widgets(lambda w: w.objectName() == "PreferencesPluginsView" and w.isVisible())
    check(len(views) == 1, "the list of plug-ins of the Preferences: %d" % len(views))
    view = views[0]
    model = view.model()
    columns = dict((model.headerData(c, QtCore.Qt.Horizontal), c) for c in range(model.columnCount()))
    rows = [index for _, index in tree_rows(view) if index.sibling(index.row(), 1).data() == plugin_id]
    check(len(rows) == 1, "%s is listed %d times" % (plugin_id, len(rows)))
    cell = rows[0].sibling(rows[0].row(), columns["ID"])
    view.scrollTo(cell, QtWidgets.QAbstractItemView.PositionAtCenter)
    wait_idle()
    center = view.visualRect(cell).center()
    mouse_click(view.viewport(), min(center.x(), view.viewport().width() - 5), center.y())
    wait_idle()
    check(view.currentIndex().row() == cell.row(), "the click did not select %s" % plugin_id)
    return rows[0].sibling(rows[0].row(), columns["GPU APIs"])


app = natron.getGuiInstance(0)
check_setting("gpuAPIOrder", ",".join(DEFAULT))
open_preferences()
show_preferences_page("GPU Rendering")
editor = Editor(in_preferences, "GPU Rendering")
editor.check_shown(DEFAULT)  # of no plug-in: nothing is grey
editor.select("CPU")
editor.check_buttons(True, False)
# OpenGL below CPU, with the button
editor.click("GPUApiOrderUp")
off = ["Metal", "CUDA", "OpenCL", "CPU", "OpenGL"]
editor.check_shown(off)
check_setting("gpuAPIOrder", ",".join(off))
# and above it again, with the keyboard: the moved entry stays the current one
press_key(editor.list, "Down", QtCore.Qt.ControlModifier)
wait_idle()
editor.check_shown(DEFAULT)
check_setting("gpuAPIOrder", ",".join(DEFAULT))
press_key(editor.list, "Up", QtCore.Qt.ControlModifier)
wait_idle()
editor.check_shown(off)


def check_plugin_order(plugin_id, expected):
    order = NatronGuiTest.getPluginFlags(plugin_id)["gpuAPIOrder"]
    check(order == ",".join(expected), "the order of %s: %s, expected %s" % (plugin_id, order, expected))


def check_cell(cell, used, unused=()):
    """The cell of the table: the entries that the plug-in can render with on this computer."""
    expected = ", ".join(e for e in used if e not in MISSING) or "None on this computer"
    unused = ", ".join(e for e in unused if e not in MISSING)
    expected += " (not used: %s)" % unused if unused else ""
    check(cell.data() == expected, "the cell: %r, expected %r" % (cell.data(), expected))


# a plug-in: the order of the GPU Rendering page, then its own
show_preferences_page("Plug-ins")
cell = select_plugin(NO_GPU)
plugin_editor = Editor(in_preferences, "Plug-ins")
check(not plugin_editor.widget.isEnabled() and not cell.data(), "the editor of %s: %r" % (NO_GPU, cell.data()))
cell = select_plugin(GPU)
plugin_editor.check_inherits(True)
plugin_editor.check_shown(off, MISSING)
check(cell.data() == "Same as GPU Rendering", "the cell: %r" % cell.data())
plugin_editor.click("GPUApiOrderInherit")
plugin_editor.check_inherits(False)
plugin_editor.check_shown(off, MISSING)
check_plugin_order(GPU, off)
check_cell(cell, off[:-1], off[-1:])
plugin_editor.select("OpenGL")
plugin_editor.click("GPUApiOrderUp")
plugin_editor.check_shown(DEFAULT, MISSING)
for _ in DEFAULT:
    press_key(plugin_editor.list, "Up", QtCore.Qt.ControlModifier)
wait_idle()
first = ["OpenGL", "Metal", "CUDA", "OpenCL", "CPU"]
plugin_editor.check_shown(first, MISSING)
plugin_editor.check_buttons(False, True)
check_cell(cell, first)
check_plugin_order(GPU, first)
check_setting("pluginGPUAPIOrder", "%s=%s\n" % (GPU, ",".join(first)))
# an entry in grey moves too: Metal or CUDA, of another OS
other = "CUDA" if sys.platform == "darwin" else "Metal"
check(other in MISSING, "%s has a device" % other)
plugin_editor.select(other)
plugin_editor.click("GPUApiOrderDown")
moved = list(first)
at = moved.index(other)
moved[at], moved[at + 1] = moved[at + 1], moved[at]
plugin_editor.check_shown(moved, MISSING)
check_plugin_order(GPU, moved)
select_plugin(NO_GPU)
check(not plugin_editor.widget.isEnabled(), "the editor of %s is enabled" % NO_GPU)
select_plugin(GPU)
plugin_editor.check_shown(moved, MISSING)

# a plug-in that can't render on the CPU: CPU is grey, and the API below it isn't struck out
cell = select_plugin(NO_CPU)
plugin_editor.check_shown(off, MISSING + ["CPU"])
plugin_editor.click("GPUApiOrderInherit")
plugin_editor.select("CPU")
plugin_editor.click("GPUApiOrderUp")
cpu_third = ["Metal", "CUDA", "CPU", "OpenCL", "OpenGL"]
plugin_editor.check_shown(cpu_third, MISSING + ["CPU"])
check_plugin_order(NO_CPU, cpu_third)
check_cell(cell, DEFAULT[:-1])
# plug-ins that support some of the APIs only
for plugin_id, apis in ((THIS_OS, ["Metal", "OpenCL"] if sys.platform == "darwin" else ["CUDA", "OpenCL"]), (OPENGL_ONLY, ["OpenGL"])):
    cell = select_plugin(plugin_id)
    plugin_editor.check_shown(off, [e for e in DEFAULT if e not in apis or e in MISSING])
    plugin_editor.click("GPUApiOrderInherit")
    check_plugin_order(plugin_id, off)
    check_cell(cell, apis)

# Discard: both orders are those of when the window opened
preferences_button("Discard").click()
wait_idle()
check_setting("gpuAPIOrder", ",".join(DEFAULT))
check_setting("pluginGPUAPIOrder", "")


def open_node_editor(plugin_id):
    """The editor of a new node, and its parameter."""
    node = app.createNode(plugin_id)
    wait_idle()
    open_settings_panel(node)
    click_page(node, "Node")
    return node, Editor(settings_panel(node).isAncestorOf, "Node, %s" % plugin_id), node.getParam("gpuAPIOrder")


# a node
node, node_editor, param = open_node_editor(GPU)
node_editor.check_inherits(True)
node_editor.check_shown(DEFAULT, MISSING)
# the inherited order follows the Preferences; the APIs that the list of a script doesn't name are last, not used
natron.getSettings().getParam("gpuAPIOrder").setValue("OpenGL,CPU")
wait_idle()
partial = ["OpenGL", "CPU", "Metal", "CUDA", "OpenCL"]
node_editor.check_shown(partial, MISSING)
# its own list names them all
node_editor.click("GPUApiOrderInherit")
check(param.getValue() == ",".join(partial), "the order of the node: %r" % param.getValue())
node_editor.click("GPUApiOrderInherit")
natron.getSettings().getParam("gpuAPIOrder").setValue(",".join(DEFAULT))
wait_idle()
node_editor.click("GPUApiOrderInherit")
node_editor.check_inherits(False)
check(param.getValue() == ",".join(DEFAULT), "the order of the node: %r" % param.getValue())
node_editor.select("CPU")
node_editor.click("GPUApiOrderUp")
node_editor.check_shown(off, MISSING)
check(param.getValue() == ",".join(off), "the order of the node: %r" % param.getValue())
undo(node.getScriptName())  # the move only, not the click of the checkbox before it
node_editor.check_inherits(False)
node_editor.check_shown(DEFAULT, MISSING)
node_editor.click("GPUApiOrderInherit")
node_editor.check_inherits(True)
check(param.getValue() == "", "the order of the node: %r" % param.getValue())
# under an expression, the editor is disabled
param.setExpression("'OpenCL,CPU'", False)
wait_idle()
check(not node_editor.widget.isEnabled(), "the editor is enabled under an expression")
param.setExpression("", False)
wait_idle()
check(node_editor.widget.isEnabled(), "the editor is disabled without an expression")

# a node that can't render on the CPU: not offered for a new node when this computer can render with no GPU API
if len(MISSING) < 4:
    node, node_editor, param = open_node_editor(NO_CPU)
    node_editor.check_shown(DEFAULT, MISSING + ["CPU"])
    # what is below CPU is used, but not the APIs that the list of a script doesn't name, until the user edits it
    param.setValue("CPU,OpenGL")
    wait_idle()
    node_editor.check_shown(["CPU", "OpenGL", "Metal", "CUDA", "OpenCL"], MISSING + ["CPU"], struck=["Metal", "CUDA", "OpenCL"])
    check(param.getValue() == "CPU,OpenGL", "the order of the node: %r" % param.getValue())
    node_editor.select("CPU")
    node_editor.click("GPUApiOrderDown")
    node_editor.check_shown(["OpenGL", "CPU", "Metal", "CUDA", "OpenCL"], MISSING + ["CPU"])
    check(param.getValue() == ",".join(partial), "the order of the node: %r" % param.getValue())
check_no_traceback("the editors")
