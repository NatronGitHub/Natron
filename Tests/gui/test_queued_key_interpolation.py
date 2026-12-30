# Regression test: during a render, the values that the main thread sets are queued, and a keyframe edit changes the
# curve that the GUI shows (#1955). A value set at the time of a keyframe whose interpolation was changed during the
# render keeps that interpolation: the new keyframe is made from the GUI curve, as Knob::setValue() makes it, not from
# the curve of the render, which still has the old interpolation. Set key on all parameters (the menu of the panel's
# settings button), during a render, does the same, and its undo gives back the keyframe of the GUI curve. The node is
# net.natron.test.OverlayDrag, whose render takes "delay" milliseconds.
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
check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents),
      "no render after the delay change")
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

# Set key on all parameters, during a render, at the time of a keyframe made Linear during it: the keyframe that it sets
# keeps Linear (the command reads the GUI curve, which setKeyFrame() edits during a render)
app.timelineSetTime(5)
wait_idle()
delay.setValue(5002)
check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents),
      "no render after the delay change")
time.sleep(0.2)
check(NatronGuiTest.isRendering(), "the render has ended, increase the delay")
check(x.setInterpolationAtTime(5, K.eKeyframeTypeLinear), "setInterpolationAtTime() failed during the render")
# the slot of the settings button's menu item
check(QtCore.QMetaObject.invokeMethod(settings_panel(node), "setKeyOnAllParameters"), "setKeyOnAllParameters() failed")
check(NatronGuiTest.isRendering(), "the render has ended before Set key on all parameters, increase the delay")
wait_idle()
got = x.getInterpolationAtTime(5)
check(got == K.eKeyframeTypeLinear,
      "after the render, Set key on all parameters left a %r keyframe at 5, expected Linear" % (got,))
check(x.getValueAtTime(5) == 5.0, "after the render, the value at 5 is %r, expected 5" % (x.getValueAtTime(5),))
y = node.getParam("y")
check(y.getNumKeys(0) == 1, "Set key on all parameters gave y %d keys" % y.getNumKeys(0))

# its undo, during another render: x gets back the keyframe that was at 5, Linear, which the command recorded on the GUI
# curve during the first render (the curve of that render still had it Smooth), and y loses its keyframe
delay.setValue(5003)
check(wait_until(NatronGuiTest.isRendering, 2.0, step=QtCore.QCoreApplication.processEvents),
      "no render after the delay change")
time.sleep(0.2)
NatronGuiTest.sendKey(node.getScriptName(), "Ctrl+Z")  # the undo stack of the panel (not undo(): it waits)
check(NatronGuiTest.isRendering(), "the render has ended before the undo, increase the delay")
delay.setValue(0)  # the re-render that the undo starts takes no time
wait_idle()
got = x.getInterpolationAtTime(5)
check(got == K.eKeyframeTypeLinear, "after the undo of Set key on all parameters, the keyframe at 5 is %r, expected "
      "Linear" % (got,))
check(x.getValueAtTime(5) == 5.0, "after the undo, the value at 5 is %r, expected 5" % (x.getValueAtTime(5),))
check(y.getNumKeys(0) == 0, "after the undo, y has %d keys" % y.getNumKeys(0))
