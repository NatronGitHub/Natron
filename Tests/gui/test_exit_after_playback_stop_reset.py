# Regression test for #2491: Natron exits cleanly when it quits right after a playback was stopped, with the timer
# that K arms in the viewer firing after the project was closed: Natron processes the remaining events there, and the
# timer's slot read the destroyed viewer node. Without the fix, the test caught that in 2 of 15 runs (the same with
# freed memory scribbled), so it catches a regression only sometimes. holdQuitAfterGuiClosing(0.5, True) makes the
# quit last 0.5 s there.
# test_exit_after_playback_stop.py holds the quit before the project is closed.
import NatronGuiTest
from natrontest import *

play_and_stop_before_quit(app)
NatronGuiTest.holdQuitAfterGuiClosing(0.5, True)
