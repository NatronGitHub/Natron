# The message dialogs of natron (informationDialog(), warningDialog(), errorDialog(), questionDialog()) called from a
# Python thread, as from a render callback: the main thread shows the dialog, and may run Python before or while it
# shows it (here the test's dialog handler; in a session, a PyPanel, a param changed callback, the Script Editor). The
# calling thread kept the GIL while it waited for the dialog, and Natron hung; it now releases it, and the dialog is
# answered.
import threading

import NatronEngine
import NatronGuiTest

from natrontest import *

replies = {}


def ask(name, function):
    replies[name] = function(name, "Shown from a Python thread, answered by the test.")


CALLS = [
    ("informationDialog", natron.informationDialog, "ok"),
    ("warningDialog", natron.warningDialog, "ok"),
    ("errorDialog", natron.errorDialog, "ok"),
    ("questionDialog", natron.questionDialog, "no"),
]

for name, function, answer in CALLS:
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([answer])
    t = threading.Thread(target=ask, args=(name, function))
    t.start()
    # waitIdle() releases the GIL and processes the events, so that the main thread shows the dialog
    check(wait_until(lambda: not t.is_alive(), 30.0), "%s from a Python thread: no answer after 30 s" % name)
    t.join()
    log = list(NatronGuiTest.getDialogLog())
    print("%s: reply %r, dialogs %r" % (name, replies.get(name), log))
    check([d["answer"] for d in log] == [answer], "%s: dialogs %r" % (name, log))

check(replies["questionDialog"] == NatronEngine.Natron.StandardButtonEnum.eStandardButtonNo,
      "questionDialog: reply %r" % (replies["questionDialog"],))

NatronGuiTest.setDialogAnswers([])
