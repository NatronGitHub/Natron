# Regression test: deleting the last selected viewer of a group's node graph, the one that the player shortcuts of
# that graph (Next Frame and the others) go to, makes another viewer of the group the last selected one. Gui::
# removeViewerTab() only looked at the main node graph, because the deleted tab has no viewer node any more there,
# so the group's graph kept a pointer to the deleted tab, and its player shortcuts used freed memory. The same case
# at the top level: test_overlay_deleted_viewer.py.
import NatronGuiTest
from natrontest import *
from natronpanes import process_deferred_deletes

VIEWER = "fr.inria.built-in.Viewer"
require_plugin(GENERATOR)

group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "no Group")
wait_idle()
gname = group.getScriptName()
gen = app.createNode(GENERATOR, -1, group)
check(gen is not None, "createNode(%s) in the group failed" % GENERATOR)
# two viewers in the group: the second one, created last, is the last selected one of the group's node graph
viewers = []
for _ in range(2):
    v = app.createNode(VIEWER, -1, group)
    check(v is not None, "no viewer in the group")
    v.disconnectInput(0)
    check(v.connectInput(0, gen), "could not connect %s" % v.getScriptName())
    viewers.append(v)
wait_idle()
name1 = "%s.%s" % (gname, viewers[0].getScriptName())
name2 = "%s.%s" % (gname, viewers[1].getScriptName())
check(app.getViewer(name1) is not None and app.getViewer(name2) is not None, "the viewers of the group have no Gui")

viewers[1].destroy()
wait_idle()
check(app.getViewer(name2) is None, "%s was not deleted" % name2)
process_deferred_deletes()  # its tab, which goes with deleteLater()

# frames 1 to 10 in the other viewer's timeline, so that Next Frame has a frame to go to
app.getViewer(name1).setFrameRange(1, 10)
app.getViewer(name1).seek(1)
wait_idle()
# the node graph of the group is named after it; its player shortcuts go to its last selected viewer
NatronGuiTest.sendKey(gname, "Right")
wait_idle()
check(app.getViewer(name1).getCurrentFrame() == 2, "Right in the group's node graph: at frame %d, expected 2 (the "
      "deleted viewer was its last selected one, and no viewer took its place)" % app.getViewer(name1).getCurrentFrame())
print("a viewer of a group deleted: another viewer of the group is the last selected one")
