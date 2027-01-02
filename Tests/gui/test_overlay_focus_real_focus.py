# NatronGuiTest: interactive
# test_overlay_focus.py with the real focus (ctest runs the interactive tests with NATRON_TEST_NO_FOCUS=0): the
# focus events that Qt itself sends when a dialog takes the focus and gives it back, which the synthetic focus
# doesn't give (#2851). Its window-switch cases need the synthetic focus and are not run.
# On macOS it failed at the two-viewer step ("click in the first viewer: 30 GainFocus, not 18"), as it did under X11 at
# 1024x768 when the second viewer appeared under the real pointer; it now parks the pointer first (park_pointer()),
# not yet checked on macOS (#2852).
import os
import runpy

import NatronGuiTest
import natrontest

NatronGuiTest.requireInteractive("the focus events of a dialog need the real focus")
natrontest.check(not natrontest.synthetic_focus(), "NATRON_TEST_NO_FOCUS=0 is not set")
runpy.run_path(os.path.join(os.path.dirname(natrontest.__file__), "test_overlay_focus.py"),
               init_globals=globals(), run_name="__main__")
