# The sync of the Dope Sheet, the Curve Editor and the timeline (#2316,
# https://github.com/NatronGitHub/Natron/issues/2316) with the Curve Editor never shown: with the sync button of the
# viewer on, a drag of the tree of the Dope Sheet widens the tree of the Curve Editor; when the Curve Editor is then
# shown for the first time, its tree has that width and its curves the rest (never shown, it got no width: its curves
# stayed collapsed). The other order: test_dope_sheet_sync_hidden_dope_sheet.py.
from natrontest import *

require_plugin(GENERATOR)
viewer_node(app)
check_tree_sync_on_first_show("Dope Sheet", "Curve Editor")
