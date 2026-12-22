# Functional test of the keyboard focus (RB-2.6 already behaves so; it guards the OFX interact gate of
# test_overlay_focus.py, which must not change it): Natron gets keys only when the system gives one of its windows the
# focus. Another application's window takes the focus (an X11 window of another client), the real mouse moves over the
# viewer and the node graph (inside Natron the focus follows the mouse, which must not activate Natron's window), and
# real keys are typed (XTest): the player keys, D, a modifier, Ctrl+Z. No Natron widget gets a key event (an application
# event filter counts them), the frame, the nodes and the undo history don't change, and the other window gets the keys.
# Then Natron's window is active again, and the same keys reach it (the real focus, which ctest gives the interactive
# tests: NatronGuiTest's synthetic focus never activates the window). X11 only (XTest through ctypes): skipped on other
# platforms.
# NatronGuiTest: interactive
import ctypes
import ctypes.util
import time

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

NatronGuiTest.requireInteractive("the real X input focus, pointer and keyboard (XTest)")
if QtGui.QGuiApplication.platformName() != "xcb":
    NatronGuiTest.skip("needs X11 (XTest); the platform is %s" % QtGui.QGuiApplication.platformName())

require_plugin(GENERATOR)

x11 = ctypes.cdll.LoadLibrary(ctypes.util.find_library("X11") or "libX11.so.6")
xtst = ctypes.cdll.LoadLibrary(ctypes.util.find_library("Xtst") or "libXtst.so.6")
x11.XOpenDisplay.restype = ctypes.c_void_p
x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
x11.XDefaultRootWindow.restype = ctypes.c_ulong
x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
x11.XCreateSimpleWindow.restype = ctypes.c_ulong
x11.XCreateSimpleWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint,
                                    ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_ulong]
for name, args in (("XSelectInput", [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_long]),
                   ("XMapRaised", [ctypes.c_void_p, ctypes.c_ulong]),
                   ("XSetInputFocus", [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]),
                   ("XGetInputFocus", [ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int)]),
                   ("XSync", [ctypes.c_void_p, ctypes.c_int]),
                   ("XPending", [ctypes.c_void_p]),
                   ("XNextEvent", [ctypes.c_void_p, ctypes.c_void_p]),
                   ("XDestroyWindow", [ctypes.c_void_p, ctypes.c_ulong]),
                   ("XCloseDisplay", [ctypes.c_void_p]),
                   ("XKeysymToKeycode", [ctypes.c_void_p, ctypes.c_ulong])):
    getattr(x11, name).argtypes = args
x11.XQueryPointer.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong),
                              ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int),
                              ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_uint)]
x11.XStringToKeysym.restype = ctypes.c_ulong
x11.XStringToKeysym.argtypes = [ctypes.c_char_p]
xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
xtst.XTestFakeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
ERROR_HANDLER = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)(lambda d, e: 0)
x11.XSetErrorHandler(ERROR_HANDLER)  # a refused XSetInputFocus (window not viewable yet) is retried below

display = x11.XOpenDisplay(None)
check(display, "XOpenDisplay failed")


class KeyCounter(QtCore.QObject):
    """Counts the key events that any Natron object gets."""

    TYPES = (QtCore.QEvent.KeyPress, QtCore.QEvent.KeyRelease, QtCore.QEvent.ShortcutOverride, QtCore.QEvent.Shortcut)

    def __init__(self):
        QtCore.QObject.__init__(self)
        self.events = []

    def eventFilter(self, obj, event):
        if event.type() in self.TYPES:
            self.events.append((int(event.type()), obj.metaObject().className()))
        return False


def process(seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        QtCore.QCoreApplication.processEvents(QtCore.QEventLoop.AllEvents, 50)
        time.sleep(0.01)


def other_window_keys():
    """The KeyPress events (type 2) that the other window got since the last call (the only window of this
    connection that selects key events)."""
    count = 0
    event = ctypes.create_string_buffer(192)  # sizeof(XEvent)
    while x11.XPending(display):
        x11.XNextEvent(display, event)
        if ctypes.cast(event, ctypes.POINTER(ctypes.c_int))[0] == 2:
            count += 1
    return count


def type_keys(keys):
    """Real key presses and releases (XTest), as a keyboard types them: each key is "Mod+Key" (X keysym names)."""
    for k in keys:
        codes = [x11.XKeysymToKeycode(display, x11.XStringToKeysym(n.encode())) for n in k.split("+")]
        for c in codes:
            xtst.XTestFakeKeyEvent(display, c, True, 0)
        for c in reversed(codes):
            xtst.XTestFakeKeyEvent(display, c, False, 0)
    x11.XSync(display, 0)
    process(1.0)


def move_pointer(widget):
    """The real pointer over the middle of widget."""
    p = widget.mapToGlobal(QtCore.QPoint(widget.width() // 2, widget.height() // 2))
    xtst.XTestFakeMotionEvent(display, -1, p.x(), p.y(), 0)
    x11.XSync(display, 0)
    process(0.5)


KEYS = ("Right", "Right", "d", "Shift_L", "Control_L+z", "Control_L+Right", "Escape")

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
app.selectNode(gen, True)
wait_idle(60.0)
frame = app.timelineGetTime()
# the mouse over the node graph makes its history the active one, which Edit > Undo shows
x, y = node_center(gen)
NatronGuiTest.penEvent("NodeGraph", "move", x - 1000, y - 1000, "none")
wait_idle()
undo_text = undo_action_text()
main = [w for w in top_level_widgets() if w.metaObject().className() == "Natron::Gui"][0]
gl = [w for w in all_widgets() if w.metaObject().className() == "Natron::ViewerGL" and w.isVisible()][0]
graph = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph" and w.isVisible()][0]
print("focus: %s; active window: %r" % ("synthetic" if synthetic_focus() else "real",
                                        QtWidgets.QApplication.activeWindow()))
# the control below needs the real focus, which ctest gives the interactive tests (NATRON_TEST_NO_FOCUS=0,
# Tests/CMakeLists.txt): without it, "Natron got no key event" would also pass if no key reached Natron at all
check(not synthetic_focus(), "the synthetic focus (NATRON_TEST_NO_FOCUS): this test needs the real one")

# another application's window takes the focus
root = x11.XDefaultRootWindow(display)
# the real pointer, put back where it was at the end: the next tests run in the same X server, where a pointer left
# over Natron's window would send them real Enter events
pointer = [ctypes.c_int(0), ctypes.c_int(0)]
_w = [ctypes.c_ulong(0), ctypes.c_ulong(0)]
_i = [ctypes.c_int(0), ctypes.c_int(0)]
_mask = ctypes.c_uint(0)
x11.XQueryPointer(display, root, ctypes.byref(_w[0]), ctypes.byref(_w[1]), ctypes.byref(pointer[0]),
                  ctypes.byref(pointer[1]), ctypes.byref(_i[0]), ctypes.byref(_i[1]), ctypes.byref(_mask))
other = x11.XCreateSimpleWindow(display, root, 0, 0, 200, 100, 0, 0, 0)
x11.XSelectInput(display, other, 1 | 2)  # KeyPressMask | KeyReleaseMask
x11.XMapRaised(display, other)
x11.XSync(display, 0)
focus = ctypes.c_ulong(0)
revert = ctypes.c_int(0)
deadline = time.monotonic() + 10.0
while time.monotonic() < deadline:
    x11.XSetInputFocus(display, other, 2, 0)  # RevertToParent, CurrentTime
    x11.XSync(display, 0)
    process(0.2)
    x11.XGetInputFocus(display, ctypes.byref(focus), ctypes.byref(revert))
    if focus.value == other and QtWidgets.QApplication.activeWindow() is None:
        break
check(focus.value == other, "the other window did not get the X input focus: %#x" % focus.value)
check(QtWidgets.QApplication.activeWindow() is None,
      "a Natron window is still active: %r" % QtWidgets.QApplication.activeWindow())
other_window_keys()

counter = KeyCounter()
QtWidgets.QApplication.instance().installEventFilter(counter)
try:
    for name, widget in (("viewer", gl), ("node graph", graph)):
        move_pointer(widget)
        check(QtWidgets.QApplication.activeWindow() is None,
              "the mouse over the %s activated %r" % (name, QtWidgets.QApplication.activeWindow()))
        type_keys(KEYS)
        got = other_window_keys()
        print("mouse over the %s, keys typed: the other window got %d key presses, Natron %d key events %r"
              % (name, got, len(counter.events), counter.events[:8]))
        check(got >= len(KEYS), "the other window got %d key presses, not %d: XTest typed nothing" % (got, len(KEYS)))
        check(not counter.events, "Natron got %d key events without the focus, the mouse over the %s: %r"
              % (len(counter.events), name, counter.events[:8]))
    check(app.timelineGetTime() == frame, "the frame went from %r to %r" % (frame, app.timelineGetTime()))
    check(not gen.getParam("disableNode").get(), "D disabled the generator")
    check(undo_action_text() == undo_text, "Edit > Undo went from %r to %r" % (undo_text, undo_action_text()))

    x11.XDestroyWindow(display, other)
    x11.XSync(display, 0)
    process(0.5)
    # the control: with Natron's window active, the same keys reach it
    main.activateWindow()
    wait_until(lambda: QtWidgets.QApplication.activeWindow() is not None, 5.0,
               step=lambda: process(0.1))
    check(QtWidgets.QApplication.activeWindow() is not None, "Natron's window could not be activated again")
    move_pointer(graph)
    type_keys(("Right",))
    print("Natron active again, Right typed: %d key events %r" % (len(counter.events), counter.events[:8]))
    check(counter.events, "with its window active, Natron got no key event: the counter sees nothing")
finally:
    QtWidgets.QApplication.instance().removeEventFilter(counter)
    xtst.XTestFakeMotionEvent(display, -1, pointer[0].value, pointer[1].value, 0)
    x11.XSync(display, 0)
    x11.XCloseDisplay(display)
