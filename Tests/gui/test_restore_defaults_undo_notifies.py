# Regression test for https://github.com/NatronGitHub/Natron/issues/2788: the undo of Restore Defaults in a node's
# settings panel put the old values back without telling the node, so an OpenFX plug-in got no
# kOfxActionInstanceChanged for the parameters that came back, and kept the state of the defaults. The undo is a user
# edit: one kOfxActionBeginInstanceChanged/kOfxActionEndInstanceChanged pair with kOfxChangeUserEdited ("this
# includes undo/redos", OFX 1.5.1 ofxCore.h, kOfxActionBeginInstanceChanged), and a kOfxActionInstanceChanged for
# each parameter in it. The test plug-in net.natron.test.Params (Tests/OfxTestPlugin) counts these actions and the
# bracketing errors.
import NatronGuiTest
from natrontest import *

PARAMS = "net.natron.test.Params"
require_plugin(PARAMS)

ERRORS = ["Params.error.instanceChangedOutsideBracket", "Params.error.instanceChangedReasonMismatch",
          "Params.error.unmatchedEnd", "Params.error.endReasonMismatch", "Params.error.noReason",
          "Params.error.offMainThread"]

node = app.createNode(PARAMS)
check(node is not None, "createNode(%s) failed" % PARAMS)
param = node.getParam("intFrom")
param.setValue(3)
open_settings_panel(node)
wait_idle()
panel = settings_panel(node)


def panel_button(tooltip):
    """The button of the node's settings panel whose tooltip has that text (Natron::Button has no Q_OBJECT: its
    metaObject() is the one of QPushButton)."""
    QtCore, QtGui, QtWidgets = qt_modules()
    buttons = [b for b in panel.findChildren(QtWidgets.QPushButton) if tooltip in b.toolTip()]
    check(len(buttons) == 1, "%d buttons \"%s\" in the settings panel of %s" % (len(buttons), tooltip, node.getLabel()))
    return buttons[0]


panel_button("Restore default values").click()
wait_idle()
check(param.getValue() == 0, "Restore Defaults left intFrom at %d" % param.getValue())

counters = ["Params.instanceChanged.intFrom", "Params.begin", "Params.end", "Params.begin.OfxChangeUserEdited",
            "Params.openBrackets"] + ERRORS
before = dict((c, test_plugin_counter(c)) for c in counters)
panel_button("Undo the last change").click()
wait_idle()
check(param.getValue() == 3, "the undo of Restore Defaults left intFrom at %d" % param.getValue())
delta = dict((c, test_plugin_counter(c) - before[c]) for c in counters)
print("the counters changed by the undo: %r" % (delta,))
check(delta["Params.instanceChanged.intFrom"] == 1,
      "the undo of Restore Defaults sent %d kOfxActionInstanceChanged for intFrom" % delta["Params.instanceChanged.intFrom"])
# (the plug-in's own writes in kOfxActionInstanceChanged, chainSource's, make brackets of kOfxChangePluginEdited)
check(delta["Params.begin.OfxChangeUserEdited"] == 1 and delta["Params.begin"] == delta["Params.end"],
      "the undo of Restore Defaults is not one bracket with kOfxChangeUserEdited: %r" % (delta,))
for e in ERRORS + ["Params.openBrackets"]:
    check(delta[e] == 0, "the undo of Restore Defaults: %s changed by %d" % (e, delta[e]))
