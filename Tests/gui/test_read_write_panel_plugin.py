# The settings panel of a Read or Write node describes its decoder or encoder: the help button shows that plug-in's
# ID, version and help. When a new file extension makes the node switch to another plug-in, the panel shows the new
# one (#191, https://github.com/NatronGitHub/Natron/issues/191): it kept the first one. When no plug-in reads or writes
# the new file, the panel already describes the Read or Write node itself; #2616
# (https://github.com/NatronGitHub/Natron/issues/2616) reported that it kept the previous plug-in.
import os
import tempfile

from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

require_ocio()
require_plugin("fr.inria.openfx.WritePNG")
require_plugin("fr.inria.openfx.WriteOIIO")
require_plugin("fr.inria.openfx.ReadPNG")


def help_tooltip(node):
    """The tooltip of the help button of the settings panel of node (it starts with "<plug-in ID> version")."""
    panel = settings_panel(node)
    found = [w for w in panel.findChildren(QtWidgets.QAbstractButton) if " version " in w.toolTip()]
    check(len(found) == 1, "the help button of the panel of %s: %d" % (node.getScriptName(), len(found)))
    return found[0].toolTip()


def encoder(write):
    return write.getParam("encodingPluginID").get()


outDir = tempfile.mkdtemp(prefix="natron-read-write-panel-")
write = app.createNode("fr.inria.built-in.Write")
write.getParam("filename").set(os.path.join(outDir, "out_###.png"))
wait_idle()
check(encoder(write) == "fr.inria.openfx.WritePNG", "the encoder of a .png file: %r" % encoder(write))
open_settings_panel(write)
check("fr.inria.openfx.WritePNG version" in help_tooltip(write), "the help of WritePNG: %r" % help_tooltip(write))

# a .tif file is written by another plug-in, which the panel describes now
write.getParam("filename").set(os.path.join(outDir, "out_###.tif"))
wait_idle()
check(encoder(write) != "fr.inria.openfx.WritePNG", "the encoder of a .tif file: %r" % encoder(write))
tooltip = help_tooltip(write)
check(encoder(write) + " version" in tooltip and "WritePNG" not in tooltip,
      "the help of %s: %r" % (encoder(write), tooltip))

# no plug-in writes a .xyz file: the panel describes the Write node, not the previous encoder
previous = encoder(write)
write.getParam("filename").set(os.path.join(outDir, "out_###.xyz"))
wait_idle()
tooltip = help_tooltip(write)
check("fr.inria.built-in.Write version" in tooltip and previous not in tooltip,
      "the help of a Write node with no encoder for its file: %r" % tooltip)

# the same for a Read node, from a .png file to a .xyz file
read = app.createNode("fr.inria.built-in.Read")
read.getParam("filename").set(os.path.join(outDir, "in.png"))
wait_idle()
open_settings_panel(read)
check("fr.inria.openfx.ReadPNG version" in help_tooltip(read), "the help of ReadPNG: %r" % help_tooltip(read))
read.getParam("filename").set(os.path.join(outDir, "in.xyz"))
wait_idle()
tooltip = help_tooltip(read)
check("fr.inria.built-in.Read version" in tooltip and "ReadPNG" not in tooltip,
      "the help of a Read node with no decoder for its file: %r" % tooltip)
os.rmdir(outDir)
