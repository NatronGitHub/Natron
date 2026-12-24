# NatronGuiTest: interactive
# Regression test for #2850, as test_exit_typed_value.py, with the name of another font typed in the font menu of a
# rich text parameter: the menu's focus out at quit selects that font, which sets the font of the deleted parameter
# (a crash).
import NatronGuiTest
from natrontest import *

NatronGuiTest.requireInteractive("the focus out of a field when the window hides needs the real focus")
type_uncommitted_and_quit(None, "font")
