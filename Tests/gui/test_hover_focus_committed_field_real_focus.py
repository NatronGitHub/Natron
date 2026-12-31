# NatronGuiTest: interactive
# test_hover_focus_committed_field.py with the real focus (ctest runs the interactive tests with
# NATRON_TEST_NO_FOCUS=0): a window deactivated and activated again by a dialog that the window system activates,
# which takes the focus from the field and gives it back with Qt's own focus events (#2851).
# On macOS it still fails after Return and a dialog: the field did not get the focus back with its window (#2852).
import os
import runpy

import NatronGuiTest
import natrontest

NatronGuiTest.requireInteractive("the focus events of a window activation need the real focus")
natrontest.check(not natrontest.synthetic_focus(), "NATRON_TEST_NO_FOCUS=0 is not set")
runpy.run_path(os.path.join(os.path.dirname(natrontest.__file__), "test_hover_focus_committed_field.py"),
               init_globals=globals(), run_name="__main__")
