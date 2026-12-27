# GuiApp.renderBlocking() and App.render() render only a writer or a DiskCache node, in the GUI too, where a Viewer
# exists (NatronRenderer has none, see headless_render_non_writer.py). For a node that renders to no file, a filter
# (here the test Generator), the Viewer and the Output node of a group, each form prints "Invalid write node" and
# starts no render: the Progress panel gets no task for the node (renderTaskMessage() raises ValueError). The single
# form used to render the frames of any of them, and the list form those of the Viewer and the group's Output, each
# with a task in the Progress panel, and wrote nothing.
import NatronGuiTest
from natrontest import *

require_plugin(GENERATOR)


def has_task(name):
    """Whether the Progress panel has a render task for the node of that fully qualified name."""
    try:
        NatronGuiTest.renderTaskMessage(name)
    except ValueError:
        return False
    return True


generator = app.createNode(GENERATOR)
check(generator is not None, "createNode(%s) failed" % GENERATOR)
viewer = app.getNode("Viewer1") or app.createNode("fr.inria.built-in.Viewer")
check(viewer is not None, "no Viewer")
viewer.connectInput(0, generator)
group = app.createNode("fr.inria.built-in.Group")
check(group is not None, "createNode(Group) failed")
output = app.getNode(group.getScriptName() + ".Output1")
check(output is not None, "the group has no Output1")
for node, name in ((generator, generator.getScriptName()), (viewer, viewer.getScriptName()),
                   (output, group.getScriptName() + ".Output1")):
    for what, render in (("renderBlocking(%s, 1, 1)" % name, lambda: app.renderBlocking(node, 1, 1)),
                         ("renderBlocking([(%s, 1, 1)])" % name, lambda: app.renderBlocking([(node, 1, 1)])),
                         ("render(%s, 1, 1)" % name, lambda: app.render(node, 1, 1))):
        check(render() is None, "%s returned a value" % what)
        check(app.waitForRenders(10.), "%s: a render is still running" % what)
        check(not has_task(name), "%s started a render (a task in the Progress panel)" % what)
print("renderBlocking() and render() refuse a filter, the Viewer and a group's Output node")
