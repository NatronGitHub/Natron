# Creates RotoExtraMatrix-2.6.ntp, a project with a Roto shape whose Extra Matrix is not the identity, for the round
# trip of the Python projects (Tests/gui/run_ntp_python_roundtrip_test.py, which loads every project of this
# directory): a Python project sets the 9 values of the matrix, a Double parameter of 9 dimensions, which Python
# reaches by dimension (#2456). Built-in nodes only. Run it from this directory:
#   NatronRenderer --no-settings -t RotoExtraMatrix.py
import os
import sys

import NatronEngine

a = app1
roto = a.createNode("fr.inria.built-in.Roto")
roto.setScriptName("Roto1")
ellipse = roto.getRotoContext().createEllipse(500., 500., 200., True, 1)
matrix = ellipse.getParam("extraMatrix")
# a rotation by 30 degrees about (500, 500), then a translation by (20, -10)
c, s = 0.8660254037844386, 0.5
for i, v in enumerate((c, -s, 500. - 500. * c + 500. * s + 20.,
                       s, c, 500. - 500. * s - 500. * c - 10.,
                       0., 0., 1.)):
    matrix.setValue(v, i)
path = os.path.join(os.getcwd(), "RotoExtraMatrix-2.6.ntp")
print("saved:", a.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText))
sys.stdout.flush()
os._exit(0)
