# Creates PyPlugNotInstalled-2.6.ntp, a project with a node of a PyPlug that is not installed, whose script is a path
# of another computer (/nonexistent/NatronTestNotInstalled.py), for the round trip of the Python projects
# (Tests/gui/run_ntp_python_roundtrip_test.py, which loads every project of this directory): the node keeps that path,
# which a Python project writes as the .ntp file saves it (#3036). Built-in nodes only. Run it from this directory:
#   NatronRenderer --no-settings -t PyPlugNotInstalled.py
import os
import sys

import NatronEngine

a = app1
group = a.createNode("fr.inria.built-in.Group")
group.setScriptName("NotInstalled1")
output = a.createNode("fr.inria.built-in.Output", 1, group)
dot = a.createNode("fr.inria.built-in.Dot", 1, group)
output.connectInput(0, dot)
group.setSavedGroupPyPlug("fr.natron.test.NotInstalled", 1, "/nonexistent/NatronTestNotInstalled.py")
path = os.path.join(os.getcwd(), "PyPlugNotInstalled-2.6.ntp")
print("saved:", a.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText))
sys.stdout.flush()
os._exit(0)
