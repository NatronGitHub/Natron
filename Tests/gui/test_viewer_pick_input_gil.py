# Ctrl+Alt+click in a Viewer, from a Python script, while a render of the picked node evaluates a Python expression: the
# pick, which renders this node in the main thread, waits for that render, which waits for the GIL of the script. The
# pick must release it, or neither ends (the test then times out).
# The input is net.natron.test.GILWaitSource (Tests/OfxTestPlugin): one render at a time; when GILWait.holdRender is set,
# the next render waits for GILWait.go before it reads its parameter "value", which has an expression here.
import NatronGuiTest
from natrontest import *

SOURCE = "net.natron.test.GILWaitSource"
GRADE = "net.sf.openfx.GradePlugin"
for plugin in (SOURCE, GRADE):
    require_plugin(plugin)

source = app.createNode(SOURCE)
check(source.getParam("value").setExpression("frame * 2.0", False, 0), "the expression is not valid")
grade = app.createNode(GRADE)
grade.connectInput(0, source)
viewer_node(app).connectInput(0, grade)
fit_viewer()
x, y = rod_center(source)
NatronGuiTest.penEvent("Viewer1", "move", x, y, "none")
wait_idle()

# a render of another frame, by a render thread, stops in the source, with its render lock
set_test_plugin_counter("GILWait.go", 0)
set_test_plugin_counter("GILWait.inRender", 0)
set_test_plugin_counter("GILWait.holdRender", 1)
viewer = app.getViewer("Viewer1")
frame = viewer.getCurrentFrame()
viewer.setFrameRange(frame, frame + 1)
viewer.seek(frame + 1)
check(wait_until(lambda: test_plugin_counter("GILWait.inRender") == 1, 10.0, lambda: process(0.05)),
      "the source did not render the next frame")
renders = test_plugin_counter("GILWait.sourceRender")

set_test_plugin_counter("GILWait.go", 1)  # that render now needs the GIL, which this script holds
NatronGuiTest.penEvent("Viewer1", "press", x, y, "left", "Ctrl+Alt")
NatronGuiTest.penEvent("Viewer1", "release", x, y, "left", "Ctrl+Alt")
wait_idle()
renders = test_plugin_counter("GILWait.sourceRender") - renders
print("renders of the source: %d" % renders)
check(renders >= 2, "%d renders of the source: that of the next frame, and the pick's" % renders)
