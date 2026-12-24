# NatronGuiTest: interactive
# test_param_field_focus_away_regressions.py with the real focus (ctest runs the interactive tests with
# NATRON_TEST_NO_FOCUS=0): the focus events that Qt itself sends when the field's right-click menu opens and closes,
# and, on X11, the activation of the closing menu's window, which the synthetic focus doesn't give. Its window-switch
# cases need the synthetic focus and are not run.
import os
import runpy

import NatronGuiTest
import natrontest

NatronGuiTest.requireInteractive("the focus events of a popup need the real focus")
natrontest.check(not natrontest.synthetic_focus(), "NATRON_TEST_NO_FOCUS=0 is not set")
runpy.run_path(os.path.join(os.path.dirname(natrontest.__file__), "test_param_field_focus_away_regressions.py"),
               init_globals=globals(), run_name="__main__")
