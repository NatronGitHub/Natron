# Regression test for #2210: a project load that wrote a warning to the error log, here a menu option that the plug-in
# no longer has (#2072, the test plug-in's StrChoice parameter), shows the Project Errors Log window, as a load that
# lost something does. A load that wrote nothing doesn't show it.
import os
import shutil
import tempfile

import NatronEngine
from natrontest import *

STRCHOICE = "net.natron.test.StrChoice"
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText

require_plugin(STRCHOICE)
QtCore, QtGui, QtWidgets = qt_modules()


def log_windows():
    """The visible Project Errors Log windows (Natron::LogWindow)."""
    return [w for w in QtWidgets.QApplication.topLevelWidgets()
            if w.metaObject().className().endswith("LogWindow") and w.isVisible()]


tmpdir = tempfile.mkdtemp(prefix="natron-test-2210-")
try:
    node = app.createNode(STRCHOICE)
    check(node is not None, "createNode(%s) failed" % STRCHOICE)
    node.getParam("str").set("green")
    saved = os.path.join(tmpdir, "saved.ntp")
    check(app.saveProjectAs(saved, TEXT), "saveProjectAs(%s) failed" % saved)
    with open(saved, "rb") as f:
        data = f.read()
    check(b">green<" in data, "the saved project has no >green< option")
    removed = os.path.join(tmpdir, "removed.ntp")
    with open(removed, "wb") as f:
        f.write(data.replace(b">green<", b">removedInV2<"))

    for project, shown in ((saved, False), (removed, True)):
        for w in log_windows():
            w.hide()
        check(app.resetProject(), "resetProject() failed")
        wait_idle()
        loaded = app.loadProject(project)
        wait_idle()
        check(loaded is not None, "loadProject(%s) failed" % project)
        check(bool(log_windows()) == shown, "%s: the error log is %s" % (os.path.basename(project), "hidden" if shown else "shown"))
finally:
    shutil.rmtree(tmpdir, ignore_errors=True)
