# NatronGuiTest: interactive
# Regression test for #2850, as test_exit_typed_value.py, with a size typed in the font size field of a rich text
# parameter: the field's focus out at quit sets the font size of the deleted parameter (a crash).
import NatronGuiTest
from natrontest import *

NatronGuiTest.requireInteractive("the focus out of a field when the window hides needs the real focus")
type_uncommitted_and_quit("12", "font size")
