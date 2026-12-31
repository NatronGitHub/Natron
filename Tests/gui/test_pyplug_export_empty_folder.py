# Regression test (#2852): Export as PyPlug with its folder field left empty: an error asks for a folder, and
# nothing is written. QDir("") is the working folder, which exists, so the PyPlug went there, and the user was asked
# to add that folder to the search path.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

directory = tempfile.mkdtemp(prefix="natron-pyplug-export-empty-folder-")
cwd = os.getcwd()
try:
    os.chdir(directory)  # the working folder, where the PyPlug went
    node = app.createNode("fr.inria.built-in.Group")
    check(node is not None, "createNode(Group) failed")
    wait_idle()
    errors = []

    def error(title, text, class_name):
        errors.append(text)
        return "ok"

    def fill(_title, _text, class_name):
        """Fill the Export as PyPlug dialog with no folder, click OK (its error is answered by error()), then cancel
        the dialog if it is still open."""
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(class_name.endswith("ExportGroupTemplateDialog") and dialog is not None,
              "expected the Export as PyPlug dialog: %s" % class_name)
        layout = dialog.layout()
        # the rows of the dialog (Gui/ExportGroupTemplateDialog.cpp): ID, label, ..., directory, then the buttons
        layout.itemAtPosition(0, 1).widget().setText("fr.natron.test.ExportEmptyFolder")
        layout.itemAtPosition(1, 1).widget().setText("NatronTestExportEmptyFolder")
        layout.itemAtPosition(6, 1).widget().setText("")
        buttons = layout.itemAtPosition(7, 0).widget()
        buttons.button(QtWidgets.QDialogButtonBox.Ok).click()
        if dialog.isVisible():
            dialog.reject()
        return None

    # (without the check, no error dialog shows: the question whether to add the working folder to the search path gets
    # the error answer instead, and the PyPlug is written; with the check, the "no" is left unused)
    NatronGuiTest.setDialogAnswers([fill, error, "no"])
    node.getParam("exportAsPyPlug").trigger()
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    print("dialogs %r" % NatronGuiTest.getDialogLog())
    written = os.listdir(directory)
    check(written == [], "a PyPlug was written into the working folder: %r" % written)
    check(len(errors) == 1 and "directory" in errors[0],
          "no error asked for a folder: %r" % errors)
finally:
    os.chdir(cwd)
    shutil.rmtree(directory, ignore_errors=True)
