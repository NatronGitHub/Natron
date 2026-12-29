# Regression test: during a render, the values that the main thread sets are queued, and a keyframe edit changes the
# curve that the GUI shows (#1955). A value set at the time of a keyframe whose interpolation was changed during the
# render keeps that interpolation: the new keyframe is made from the GUI curve, as Knob::setValue() makes it, not from
# the curve of the render, which still has the old interpolation. The node is net.natron.test.OverlayDrag, whose
# render takes "delay" milliseconds.
import time

import NatronEngine
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

DRAG = "net.natron.test.OverlayDrag"
K = NatronEngine.Natron.KeyframeTypeEnum
require_plugin(GENERATOR)
require_plugin(DRAG)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
node = app.createNode(DRAG)
check(node is not None, "createNode(%s) failed" % DRAG)
node.connectInput(0, gen)
viewer.connectInput(0, node)
open_settings_panel(node)

x = node.getParam("x")
delay = node.getParam("delay")
x.setValueAtTime(1.0, 1)
x.setValueAtTime(5.0, 5)
check(x.getInterpolationAtTime(1) == K.eKeyframeTypeSmooth, "the keyframe at 1 is %r" % (x.getInterpolationAtTime(1),))
delay.setValue(5000)  # a long render, so that the edits below are made during it, even on a slow runner
wait_idle()

delay.setValue(5001)
check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents), "no render after the delay change")
time.sleep(0.2)
check(NatronGuiTest.isRendering(), "the render has ended, increase the delay")
check(x.setInterpolationAtTime(1, K.eKeyframeTypeConstant), "setInterpolationAtTime() failed during the render")
x.setValueAtTime(2.0, 1)
check(NatronGuiTest.isRendering(), "the render has ended before the checks, increase the delay")
# (Python reads the curve of the render, getInterpolationAtTime(): the keyframes are checked once the render ends and
# the values queued during it are set)

wait_idle()
got = x.getInterpolationAtTime(1)
check(got == K.eKeyframeTypeConstant, "after the render, the keyframe at 1 is %r, expected Constant" % (got,))
check(x.getValueAtTime(1) == 2.0, "after the render, the value at 1 is %r, expected 2" % (x.getValueAtTime(1),))
