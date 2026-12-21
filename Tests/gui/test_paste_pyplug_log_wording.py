# A paste of a copied PyPlug node whose copy has a node that the PyPlug's script doesn't make (#3029,
# https://github.com/NatronGitHub/Natron/issues/3029): the error log says that the values of that node are not
# restored, in words that fit a paste as well as a project load, under the name of the PyPlug's node, which the text
# doesn't repeat. It said "the values that the project saved", under "Project". The PyPlug is
# Tests/data/pyplugs/NatronTestInnerValues.py (NATRON_PLUGIN_PATH, set by Tests/CMakeLists.txt), whose script makes
# a node named Other.
from natrontest import *

PYPLUG = "fr.natron.test.InnerValues"

require_plugin("net.sf.openfx.RotoPlugin")
require_plugin("net.sf.openfx.MergePlugin")
check(PYPLUG in natron.getPluginIDs(), "%s not found: is Tests/data/pyplugs in NATRON_PLUGIN_PATH?" % PYPLUG)
QtCore, QtGui, QtWidgets = qt_modules()


def log_texts():
    """The texts of the visible Project Errors Log windows (Natron::LogWindow)."""
    return [b.toPlainText() for w in top_level_widgets()
            if w.metaObject().className().endswith("LogWindow") and w.isVisible()
            for b in w.findChildren(QtWidgets.QTextBrowser)]


node = app.createNode(PYPLUG, 1)
check(node is not None, "createNode(%s) failed" % PYPLUG)
wait_idle()
app.clearSelection()
app.selectNode(node, True)
app.copySelectedNodes()
clipboard = QtWidgets.QApplication.clipboard()
text = clipboard.text()
old_name = "<Plugin_script_name>Other</Plugin_script_name>"
check(text.count(old_name) == 1, "the copy names the node Other %d times" % text.count(old_name))
# the copy now has a node Gone, which the script doesn't make
clipboard.setText(text.replace(old_name, "<Plugin_script_name>Gone</Plugin_script_name>"))
QtCore.QCoreApplication.processEvents()
for w in top_level_widgets():
    if w.metaObject().className().endswith("LogWindow"):
        w.hide()
before = set(n.getScriptName() for n in app.getChildren())
app.pasteNodes()
wait_idle()
copies = [n for n in app.getChildren() if n.getScriptName() not in before and n.getPluginID() == PYPLUG]
check(len(copies) == 1, "the paste made %d nodes of %s" % (len(copies), PYPLUG))
copy = copies[0].getScriptName()
lines = [line for t in log_texts() for line in t.splitlines() if "makes no node named Gone" in line]
check(len(lines) == 1, "the error log has %d lines about the node Gone: %r" % (len(lines), log_texts()))
line = lines[0]
print("error log: %s" % line)
check("This PyPlug's script makes no node named Gone: its saved values are not restored." in line,
      "the line says: %r" % line)
check(("] %s: " % copy) in line and line.count(copy) == 1, "the line is not under %s alone: %r" % (copy, line))
check("project" not in line.lower(), "the line about a paste names the project: %r" % line)
