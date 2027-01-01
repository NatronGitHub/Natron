# A group parameter shown as a dialog, the Tracker's Track Range dialog (its "Track Range" button): its Cancel button
# sets the group to false while the dialog is open, which closes it from a nested call of
# NodeGui::showGroupKnobAsDialog(); the outer call then deleted a null dialog ("QCoreApplication::postEvent: Unexpected
# null receiver"), also when the dialog was closed by Escape (rejected), as the outer call notifies the group that the
# dialog closed, which closes it again from a nested call. The dialog opens again with the button.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

tracker = app.createNode("fr.inria.built-in.Tracker")
check(tracker is not None, "createNode(Tracker) failed")
wait_idle()
group = tracker.getParam("trackRangeDialog")
open_button = tracker.getParam("trackRange")
cancel_button = tracker.getParam("cancelButton")
check(group is not None and open_button is not None and cancel_button is not None,
      "the Tracker's trackRangeDialog, trackRange or cancelButton parameter is missing")


def run(what, by_cancel_button):
    shown = []

    def answer(title, text, class_name):
        shown.append(class_name)
        if by_cancel_button:
            cancel_button.trigger()  # sets the group to false: closes the dialog from a nested call
        else:
            QtWidgets.QApplication.activeModalWidget().reject()  # as Escape does
        return None
    NatronGuiTest.clearMessageLog()
    NatronGuiTest.setDialogAnswers([answer])
    open_button.trigger()
    NatronGuiTest.setDialogAnswers([])
    wait_idle()
    messages = [m for m in NatronGuiTest.getMessageLog() if "null receiver" in m]
    print("%s: dialogs %r, null receiver messages %r" % (what, shown, messages))
    check(len(shown) == 1, "%s: %d dialogs shown, not 1" % (what, len(shown)))
    check(QtWidgets.QApplication.activeModalWidget() is None,
          "%s: a modal window is still open: %r" % (what, QtWidgets.QApplication.activeModalWidget()))
    check(not messages, "%s: %r" % (what, messages))


run("closed by Escape", by_cancel_button=False)
run("closed by its Cancel button", by_cancel_button=True)
run("closed by Escape again", by_cancel_button=False)
