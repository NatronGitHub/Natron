# Regression test for #2269: Export as PyPlug writes the script in UTF-8, as its first line says
# ("# -*- coding: utf-8 -*-"), whatever the locale: with Qt 5, it was written in the encoding of the locale (on
# Windows, the ANSI code page), so that a non-ASCII text (here, the description) was not UTF-8. With Qt 5, the
# test makes Latin-1 the encoding of the locale, as on Windows; with Qt 6 (which writes UTF-8), it checks the file.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

DESCRIPTION = "Vidéos à traiter"

if hasattr(QtCore, "QTextCodec"):  # Qt 5
    latin1 = QtCore.QTextCodec.codecForName(b"ISO-8859-1")
    check(latin1 is not None, "no ISO-8859-1 codec")
    QtCore.QTextCodec.setCodecForLocale(latin1)

directory = tempfile.mkdtemp(prefix="natron-pyplug-export-utf8-")
try:
    node = app.createNode("fr.inria.built-in.Group")
    check(node is not None, "createNode(Group) failed")
    wait_idle()

    def fill(_title, _text, class_name):
        """Fill the Export as PyPlug dialog, then click OK."""
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(class_name.endswith("ExportGroupTemplateDialog") and dialog is not None,
              "expected the Export as PyPlug dialog: %s" % class_name)
        layout = dialog.layout()
        # the rows of the dialog (Gui/ExportGroupTemplateDialog.cpp): ID, label, ..., description, directory
        layout.itemAtPosition(0, 1).widget().setText("fr.natron.test.ExportUtf8")
        layout.itemAtPosition(1, 1).widget().setText("NatronTestExportUtf8")
        layout.itemAtPosition(5, 1).widget().setPlainText(DESCRIPTION)
        layout.itemAtPosition(6, 1).widget().setText(directory)
        return "ok"

    # then the directory is not in the PyPlugs search path: don't add it
    NatronGuiTest.setDialogAnswers([fill, "no"])
    node.getParam("exportAsPyPlug").trigger()
    wait_idle()
    log = NatronGuiTest.getDialogLog()
    print("dialogs %r" % log)
    path = os.path.join(directory, "NatronTestExportUtf8.py")
    check(os.path.isfile(path), "the PyPlug was not written: %r" % log)
    with open(path, "rb") as f:
        contents = f.read()
    try:
        text = contents.decode("utf-8")
    except UnicodeDecodeError as e:
        check(False, "the PyPlug is not UTF-8: %s" % e)
    check(DESCRIPTION in text, "the description is not in the PyPlug:\n%s" % text)
finally:
    shutil.rmtree(directory, ignore_errors=True)
