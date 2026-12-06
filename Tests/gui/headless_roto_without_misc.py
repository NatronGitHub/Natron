"""A Roto or RotoPaint node needs openfx-misc's Roto, Merge and Constant plug-ins (#1828).

They render the shapes of the node. Without them, app.createNode() of these nodes returns None. Before, the
Roto node was created, and its first shape (Roto.createBezier()) threw a C++ exception through Python:
"SystemError: unknown opcode", then NatronRenderer hung or crashed.

ctest runs it without any OpenFX plug-in (Tests/CMakeLists.txt), and sets NATRON_TEST_EXPECT_NO_OFX: an
openfx-misc plug-in found anyway fails the test, so that it can't stop running unnoticed. Run by hand, it is
skipped when openfx-misc is installed.
"""
import os

from NatronEngine import natron

import natronheadless


def main(app):
    ids = natron.getPluginIDs()
    if os.environ.get("NATRON_TEST_EXPECT_NO_OFX"):
        misc = [i for i in ids if i.startswith("net.sf.openfx.")]
        natronheadless.check(not misc, f"openfx-misc plug-ins were loaded although none should be: {misc[:5]}")
    if "net.sf.openfx.RotoPlugin" in ids and "net.sf.openfx.MergePlugin" in ids:
        raise natronheadless.Skipped("openfx-misc is installed")
    for pluginID in ("fr.inria.built-in.Roto", "fr.inria.built-in.RotoPaint"):
        node = app.createNode(pluginID)
        assert node is None, f"createNode({pluginID}) returned {node!r}"
    # the app still works
    assert app.createNode("fr.inria.built-in.Dot") is not None, "createNode(Dot) failed"


natronheadless.run(main)
