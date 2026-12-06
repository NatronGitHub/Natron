# Regression test for #2491: Natron exits cleanly when it quits right after a playback was stopped. K arms a 200 ms
# timer of the viewer (the player buttons): once the window was closing (Gui::notifyGuiClosing()), its slot ran with a
# null Gui and crashed. The quit lasts a few milliseconds: holdQuitAfterGuiClosing() makes it last 0.5 s before the
# project is closed, so that the timer fires there. (If the test took more than 200 ms from K to its end, the timer
# would fire before the quit, and the test would pass without checking anything.)
# test_exit_after_playback_stop_reset.py holds the quit after the project is closed.
import NatronGuiTest
from natrontest import *

play_and_stop_before_quit(app)
NatronGuiTest.holdQuitAfterGuiClosing(0.5)
