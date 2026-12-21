# Node Graph, Ctrl+V of a file name (#3140, https://github.com/NatronGitHub/Natron/issues/3140): the Read node goes
# under the pointer, as a file dropped on the node graph does (both go through Gui::handleOpenFilesFromUrls()). It
# landed one pixel down and to the right of it, by the frame of the node graph: the pointer was mapped from the screen
# to the coordinates of the view, not those of its viewport, where the scene is mapped.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

import natronrunner

QtCore, QtGui, QtWidgets = qt_modules()

require_plugin("fr.inria.openfx.ReadPNG")

tmp = tempfile.mkdtemp(prefix="natron-graph-paste-file-")
clipboard = QtWidgets.QApplication.clipboard()
try:
    path = os.path.join(tmp, "image.png")
    natronrunner.write_png(path, 16, 16)
    before = set(n.getScriptName() for n in app.getChildren())
    click("NodeGraph", 300, 300)  # the pointer, and the focus, in the node graph
    x, y = NatronGuiTest.getWidgetPosition("NodeGraph", 300, 300)[:2]
    clipboard.setText(path)
    wait_idle()
    NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
    wait_idle()
    new = [n for n in app.getChildren() if n.getScriptName() not in before]
    check(len(new) == 1 and new[0].getParam("filename") is not None,
          "Ctrl+V of a PNG file name created %r" % [n.getPluginID() for n in new])
    nx, ny = new[0].getPosition()
    px, py = NatronGuiTest.getWidgetPosition("NodeGraph", nx, ny)[:2]
    check(abs(px - x) < 0.5 and abs(py - y) < 0.5,
          "Ctrl+V of a file name with the pointer at (300, 300) created the Read node at (%g, %g), (%g, %g) pixels "
          "from the pointer" % (nx, ny, px - x, py - y))
finally:
    clipboard.clear()
    shutil.rmtree(tmp, ignore_errors=True)
