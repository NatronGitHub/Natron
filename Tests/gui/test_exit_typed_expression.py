# NatronGuiTest: interactive
# Regression test for #2850, as test_exit_typed_value.py, with an expression typed in the field ("1+1"): the field's
# focus out at quit validates it as an expression of the deleted parameter, before it commits it (a crash).
import NatronGuiTest
from natrontest import *

NatronGuiTest.requireInteractive("the focus out of a field when the window hides needs the real focus")
type_uncommitted_and_quit("1+1")
