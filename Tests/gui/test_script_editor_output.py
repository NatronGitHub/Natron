# Functional test of the output area and the buttons of the Script Editor (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316), next to test_script_editor.py:
# - the script that ran and what it printed are shown as written: text that looks like HTML (here "<b>") is shown
#   as such, and the spaces, tabs and line breaks are kept, also in the error of a failed script, and in the output
#   and the error of Python pasted in the Node Graph (a regression test: a script whose first line had a tag was
#   shown as rich text, without its tags and its line breaks, the spaces of an error, its traceback included, were
#   collapsed, and so were those of the pasted Python's output and error), and the last line of the failed script
#   ends before the error that follows it (a script typed without a final line break ran on into "Python error:");
# - what a script wrote to sys.stderr without failing, and what a failed script printed before its error, are shown;
# - the Previous and Next Script buttons are enabled when there is a script to go to, and Clear History empties the
#   history and the input area;
# - Show/Hide Output hides and shows the output area;
# - "auto-declared variables": while the button is checked, the Python variables that Natron declares for a new node
#   are printed in the output area, as written, their indentation included, and the button sets the preference.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


inp = script_editor_widget("InputScriptTextEdit")
out = script_editor_widget("OutputScriptTextEdit")
button = script_editor_button


def run(script):
    """Type script in the input area and run it with the Execute button; return the text added to the output."""
    out.clear()
    inp.selectAll()
    type_text(inp, script)
    check(inp.toPlainText() == script, "typed script: %r" % inp.toPlainText())
    with ScriptEditorOutput():
        button("Execute the current script").click()
        wait_idle()
    return out.toPlainText()


# text that looks like HTML is shown as written, with its line breaks
script = 'print("<b>bold</b> and <i>it</i>")\nprint("a  b")'
shown = run(script)
expected = script + "\n#Result:\n<b>bold</b> and <i>it</i>\na  b"
check(shown.strip() == expected, "the output of a script with HTML-like text is %r, expected %r" % (shown, expected))

# a failed script: what it printed, then the error, with the script and its spaces as written
shown = run('print("before  the error")\nx = 1 /  0')
check("before  the error" in shown, "the output printed before the error is not shown: %r" % shown)
check("x = 1 /  0" in shown, "the failed script is not shown as written: %r" % shown)
# the last line of a script typed without a final line break ends before the error (it ran on: "x = 1 /  0Python error:")
check("x = 1 /  0\nPython error:" in shown, "the failed script's last line runs on into the error: %r" % shown)
check(shown.index("before  the error") < shown.index("ZeroDivisionError"),
      "the output printed before the error is shown after it: %r" % shown)

# tabs are kept as tabs (a copy of the output has them)
shown = run('print("a\\tb")')
check("a\tb" in shown, "the tab printed by a script is shown as %r" % shown)

# Python pasted in the Node Graph, run once confirmed: its output and its error, as written
clipboard = QtWidgets.QApplication.clipboard()
for pasted, expected in (('print("<b>pasted</b>  out")', "<b>pasted</b>  out"),
                         ('raise ValueError("<i>pasted</i>  error")', "<i>pasted</i>  error")):
    out.clear()
    clipboard.setText(pasted)
    wait_idle()
    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers(["ok"])
    with ScriptEditorOutput():
        NatronGuiTest.sendKey("NodeGraph", "Ctrl+V")
        wait_idle()
    log = [d.get("answer") for d in NatronGuiTest.getDialogLog()]
    check(log == ["ok"], "Ctrl+V of Python in the Node Graph: dialogs %r" % log)
    check(expected in out.toPlainText(), "the pasted Python shows %r, not %r" % (out.toPlainText(), expected))

# what a successful script wrote to sys.stderr
shown = run('import sys\nsys.stderr.write("a warning <i>\\n")')
check("a warning <i>" in shown, "what the script wrote to sys.stderr is not shown: %r" % shown)

# the history buttons: Previous Script is enabled once a script ran, Next once Previous went back
prev_b = button("Previous Script")
next_b = button("Next Script")
check(prev_b.isEnabled(), "Previous Script is disabled after scripts ran")
check(not next_b.isEnabled(), "Next Script is enabled at the end of the history")
prev_b.click()
wait_idle()
check(inp.toPlainText() == 'import sys\nsys.stderr.write("a warning <i>\\n")',
      "Previous Script shows %r" % inp.toPlainText())
check(next_b.isEnabled(), "Next Script is disabled after Previous Script")
# Clear History: no history and an empty input area
button("Clear History").click()
wait_idle()
check(inp.toPlainText() == "", "Clear History left %r in the input area" % inp.toPlainText())
check(not prev_b.isEnabled() and not next_b.isEnabled(), "the history buttons are enabled after Clear History")

# Show/Hide Output
show_b = button("Show/Hide the output area")
check(not out.isHidden(), "the output area is hidden")
show_b.click()
wait_idle()
check(out.isHidden(), "Show/Hide Output did not hide the output area")
show_b.click()
wait_idle()
check(not out.isHidden(), "Show/Hide Output did not show the output area again")

# auto-declared variables: printed while the button is checked, and it sets the preference
auto_b = button("auto-declared")
pref = natron.getSettings().getParam("printAutoDeclaredVars")
check(pref is not None, "no preference printAutoDeclaredVars")
initial = pref.getValue()
try:
    for checked in (True, False):
        if auto_b.isChecked() != checked:
            auto_b.click()
            wait_idle()
        check(pref.getValue() == checked, "the auto-declared variables button checked=%r: the preference is %r" % (checked, pref.getValue()))
        out.clear()
        node = app.createNode(DOT)
        wait_idle()
        shown = out.toPlainText()
        check((node.getScriptName() in shown) == checked,
              "auto-declared variables %s: the output is %r" % ("on" if checked else "off", shown))
        if checked:
            # the declaration as written (a format check: its quotes are not escaped twice), on its own line
            declared = 'app1.%s = app1.getNode("%s")' % (node.getScriptName(), node.getScriptName())
            check(declared in shown.splitlines(), "the auto-declared variable is shown as %r, not %r" % (shown, declared))
            # a script with an indented line, the rename of a Viewer, which declares its tab again: its indentation
            # is kept (it was collapsed), and its last line break adds no empty line (it did)
            viewer = app.createNode("fr.inria.built-in.Viewer")
            wait_idle()
            old = viewer.getScriptName()
            out.clear()
            viewer.setScriptName(old + "Renamed")
            wait_idle()
            lines = out.toPlainText().splitlines()
            check(any(line.startswith("    del app1.") and line.endswith("." + old) for line in lines),
                  "the rename of a Viewer shows its script without the indented del line: %r" % lines)
            check("" not in lines, "the auto-declared variables are shown with empty lines: %r" % lines)
            viewer.destroy()
            wait_idle()
finally:
    pref.setValue(initial)
