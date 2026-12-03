# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2026 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""Creating a long chain of nodes takes a time proportional to its length (a regression test).

It was quadratic: each new node read the list of the nodes of its group three times (default name, check of
the name, lookup of the node by name when it is declared to Python), and each connection walked the whole
chain upstream to look for a cycle. This test fails if the last quarter of an 8000-node chain takes much
longer to create than the first one, through the Python API, as a script that builds a graph does (the unit
tests OperationCost.CreatingNodesIsLinear and NodeInputs.CycleCheckOfAConnectionAtTheEndOfAChainVisitsNoNode
count the same costs). It also checks what the two shortcuts must not change: a node is found by its name,
also inside a Group, the name of a destroyed node is free, and a connection that would make a cycle is refused.
A rename is checked by the unit test NodeScriptName.DefaultNameIsTheSmallestFreeNumber (the node is found by
its new name and not by the old one) and by headless_node_naming.py (the default name is freed).

https://github.com/NatronGitHub/Natron/pull/2329
"""

import time

import natronheadless


def main(app):
    count = 8000
    quarter = count // 4
    times = []
    previous = None
    nodes = []
    start = time.monotonic()
    for i in range(count):
        node = app.createNode("fr.inria.built-in.Dot")
        if previous is not None:
            connected = node.connectInput(0, previous)
            assert connected, i
        previous = node
        nodes.append(node)
        if (i + 1) % quarter == 0:
            now = time.monotonic()
            times.append(now - start)
            start = now
    print("chain of %d Dot nodes, time of each quarter: %s" % (count, ", ".join("%.2f s" % t for t in times)))
    # quadratic: the last quarter takes 7 times the first one. The 0.5 s is for a busy machine.
    assert times[3] < 3 * times[0] + 0.5, times

    # the nodes are found by name, also inside a Group
    assert app.getNode("Dot%d" % count).getScriptName() == "Dot%d" % count
    group = app.createNode("fr.inria.built-in.Group")
    inside = app.createNode("fr.inria.built-in.Dot", -1, group)
    assert inside.getScriptName() == "Dot1", inside.getScriptName()
    found = app.getNode(group.getScriptName() + ".Dot1")
    assert found is not None and found.getScriptName() == "Dot1"
    # the first node of the chain, not the one of the Group (which has no output)
    outputs = [n.getScriptName() for n in app.getNode("Dot1").getOutputs()]
    assert outputs == ["Dot2"], outputs

    # the name of a destroyed node is free: the next default name is the smallest free one
    free_name = "Dot%d" % (count + 1)
    leaf = app.createNode("fr.inria.built-in.Dot")
    assert leaf.getScriptName() == free_name, leaf.getScriptName()
    leaf.destroy()
    assert app.getNode(free_name) is None
    again = app.createNode("fr.inria.built-in.Dot")
    assert again.getScriptName() == free_name, again.getScriptName()

    # a cycle is still refused: the first node of the chain cannot read the last one, nor itself
    assert not nodes[0].canConnectInput(0, nodes[-1])
    assert not nodes[0].canConnectInput(0, nodes[0])
    # a node that nothing reads can read any other node
    assert again.canConnectInput(0, nodes[-1])
    connected = again.connectInput(0, nodes[-1])
    assert connected
    assert not nodes[0].canConnectInput(0, again)


natronheadless.run(main)
