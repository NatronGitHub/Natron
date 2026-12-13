# NatronGuiTest: interactive
# Regression test for #2850: natron.quit() while a value is typed in a numeric field and not committed. Quitting
# closes the project (its parameters are deleted), then hides the window, which takes the focus from the field: the
# field's focus out commits its text, and the commit used to read the deleted parameter (a crash). The test passes
# only if Natron then exits cleanly. It needs the real focus (Tests/CMakeLists.txt sets NATRON_TEST_NO_FOCUS=0): the
# synthetic focus gives the field no focus out when the window hides.
import NatronGuiTest
from natrontest import *

NatronGuiTest.requireInteractive("the focus out of a field when the window hides needs the real focus")
type_uncommitted_and_quit("5")
