# Creates WriteWithFile-2.6.ntp, a project with a Write node that has a file, for the round trip of the Python projects
# (Tests/gui/run_ntp_python_roundtrip_test.py, which loads every project of this directory): the encoder of a Write
# handles its file once the script of a Python project has run, and its parameters keep what the script set in them
# (#2433), its output layer menu included, whose saved option (Natron 2.0's "Color.RGB") the menu doesn't have. It is
# ObsoleteParams-2.0.ntp, a project of Natron 2.0.5 whose WriteOIIO1 has no file, with a file given to WriteOIIO1.
# Needs openfx-io (WriteOIIO) in OFX_PLUGIN_PATH. Run it from this directory:
#   NatronRenderer --no-settings -t WriteWithFile.py
import os
import sys

import NatronEngine

here = os.getcwd()
loaded = app1.loadProject(os.path.join(here, "ObsoleteParams-2.0.ntp"))
write = loaded.getNode("WriteOIIO1")
write.getParam("filename").setValue("[Project]/WriteWithFile_####.exr")
path = os.path.join(here, "WriteWithFile-2.6.ntp")
print("saved:", loaded.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText))
sys.stdout.flush()
os._exit(0)
