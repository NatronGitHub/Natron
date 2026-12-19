# For ../Callbacks-2.5-gui.py: answers No to the question that the GUI of Natron 2.5 asks at its first launch (whether to
# check for updates), which would block the script. Put this directory in NATRON_PLUGIN_PATH.
try:
    from PySide2 import QtCore, QtWidgets
except ImportError:  # the Linux release of Natron 2.5.0 has PySide 1, for Qt 4
    from PySide import QtCore
    from PySide import QtGui as QtWidgets


def _answer():
    box = QtWidgets.QApplication.activeModalWidget()
    if isinstance(box, QtWidgets.QMessageBox) and box.windowTitle() == "Updates":
        box.button(QtWidgets.QMessageBox.No).click()


_timer = QtCore.QTimer()
_timer.timeout.connect(_answer)
_timer.start(1000)
