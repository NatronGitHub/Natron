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

"""Creating a long chain of nodes takes a time proportional to its length.

It was quadratic: each new node read the list of the nodes of its group three times (default name, check of
the name, lookup of the node by name when it is declared to Python), and each connection walked the whole
chain upstream to look for a cycle. This test fails if the last quarter of an 8000-node chain takes much
longer to create than the first one. It also checks what the two shortcuts must not change: a node is found
by its name after a rename and inside a Group, the name of a destroyed node is free, and a connection that
would make a cycle is refused.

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

    # the nodes are found by name, also after a rename and inside a Group
    assert app.getNode("Dot%d" % count).getScriptName() == "Dot%d" % count
    renamed = nodes[9].setScriptName("Renamed10")
    assert renamed
    assert app.getNode("Dot10") is None
    assert app.getNode("Renamed10") is not None
    group = app.createNode("fr.inria.built-in.Group")
    inside = app.createNode("fr.inria.built-in.Dot", -1, group)
    assert inside.getScriptName() == "Dot1", inside.getScriptName()
    found = app.getNode(group.getScriptName() + ".Dot1")
    assert found is not None and found.getScriptName() == "Dot1"
    assert app.getNode("Dot1").getInput(0) is None  # the first node of the chain, not the one of the Group

    # the name of a destroyed node is free: the next default name is the smallest free one
    leaf = app.createNode("fr.inria.built-in.Dot")
    assert leaf.getScriptName() == "Dot10", leaf.getScriptName()
    leaf.destroy()
    assert app.getNode("Dot10") is None
    again = app.createNode("fr.inria.built-in.Dot")
    assert again.getScriptName() == "Dot10", again.getScriptName()

    # a cycle is still refused: the first node of the chain cannot read the last one, nor itself
    assert not nodes[0].canConnectInput(0, nodes[-1])
    assert not nodes[0].canConnectInput(0, nodes[0])
    # a node that nothing reads can read any other node
    assert again.canConnectInput(0, nodes[-1])
    connected = again.connectInput(0, nodes[-1])
    assert connected
    assert not nodes[0].canConnectInput(0, again)


natronheadless.run(main)
