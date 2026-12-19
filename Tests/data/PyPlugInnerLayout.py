# Creates PyPlugInnerLayout-2.6.ntp, a project with a node of the PyPlug Tests/data/pyplugs/NatronTestInnerLayout.py, for
# the round trip of the Python projects (Tests/gui/run_ntp_python_roundtrip_test.py, which loads every project of this
# directory, with that PyPlug installed): the installed script makes the node when the .ntp loads, and a Python project
# makes it from its saved Group; the project saved by NatronRenderer keeps the positions of its nodes in both cases
# (#3036). Built-in nodes only. The saved module path of the node, the path of the script on the computer that ran
# this, is replaced by /nonexistent/pyplugs/NatronTestInnerLayout.py, which the load finds by its file name in the
# PyPlug search paths, as a project from another computer. Run it from this directory:
#   NATRON_PLUGIN_PATH=$PWD/pyplugs NatronRenderer --no-settings -t PyPlugInnerLayout.py
import os
import sys

import NatronEngine

a = app1
node = a.createNode("fr.natron.test.InnerLayout")
node.setScriptName("InnerLayout1")
node.setPosition(100., 50.)
path = os.path.join(os.getcwd(), "PyPlugInnerLayout-2.6.ntp")
print("saved:", a.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText))
with open(path) as f:
    saved = f.read()
module = "<PythonModule>%s</PythonModule>" % os.path.join(os.getcwd(), "pyplugs", "NatronTestInnerLayout.py")
if module not in saved:
    # e.g. another spelling of the directory (/private/tmp for /tmp): don't write a path of this computer
    raise RuntimeError("%s not found in %s" % (module, path))
with open(path, "w") as f:
    f.write(saved.replace(module, "<PythonModule>/nonexistent/pyplugs/NatronTestInnerLayout.py</PythonModule>"))
sys.stdout.flush()
os._exit(0)
