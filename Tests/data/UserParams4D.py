# Creates UserParams4D-2.6.ntp, a project with user parameters of four dimensions (a rectangle: x, y, width and
# height), Double and Int, one of them animated, for the round trip of the Python projects
# (Tests/gui/run_ntp_python_roundtrip_test.py, which loads every project of this directory): a Python project creates
# them with their four values (#3048). Built-in nodes only. Run it from this directory:
#   NatronRenderer --no-settings -t UserParams4D.py
import os
import sys

import NatronEngine

a = app1
group = a.createNode("fr.inria.built-in.Group")
group.setScriptName("Group1")
rect = group.createDoubleParam("rectangle", "Rectangle", 4)
rect.setDefaultValue(10., 2)
rect.setDefaultValue(20., 3)
rect.restoreDefaultValue(2)
rect.restoreDefaultValue(3)
rect.setMinimum(-5., 1)
rect.setDisplayMaximum(500., 3)
for i, v in enumerate((1.5, 2.5, 100., 50.)):
    rect.setValueAtTime(v, 1, i)
    rect.setValueAtTime(v * 2., 10, i)
irect = group.createIntParam("intRectangle", "Int Rectangle", 4)
irect.setDefaultValue(7, 3)
irect.restoreDefaultValue(3)
irect.setMaximum(1000, 2)
for i, v in enumerate((3, 4, 640, 480)):
    irect.setValue(v, i)
group.refreshUserParamsGUI()
path = os.path.join(os.getcwd(), "UserParams4D-2.6.ntp")
print("saved:", a.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText))
sys.stdout.flush()
os._exit(0)
