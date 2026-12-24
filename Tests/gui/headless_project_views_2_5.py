# -*- coding: utf-8 -*-
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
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

"""Headless test: a project saved by Natron 2.5.0 with three views in a custom order (Right, Center, Left), a custom
default layer and a JoinViews node with a Dot on the input of each view (Tests/data/ProjectViews-2.5.ntp, made by
ProjectViews-2.5.py) loads as saved: the views keep their order, the Views and Default Layers lists their values,
which the project saves again unchanged, and each Dot stays on the input of its view.
"""

import os
import re
import shutil
import tempfile

import NatronEngine

import natronheadless
from natronheadless import check

DATA = os.path.join(os.path.dirname(os.path.abspath(natronheadless.__file__)), os.pardir, "data")
TEXT = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText


def saved_value(text, name):
    """The saved value of the project parameter name in a text project."""
    m = re.search(r"<Name>%s</Name>.*?<Value>(.*?)</Value>" % name, text, re.DOTALL)
    check(m is not None, "no %s in the project" % name)
    return m.group(1)


def main(app):
    tmp = tempfile.mkdtemp(prefix="natron-test-views25-")
    try:
        source = os.path.join(tmp, "ProjectViews-2.5.ntp")  # a copy: loading writes a lock file next to it
        shutil.copy(os.path.join(DATA, "ProjectViews-2.5.ntp"), source)
        with open(source) as f:
            saved = f.read()
        loaded = app.loadProject(source)
        check(loaded is not None, "could not load " + source)

        views = list(loaded.getViewNames())
        check(views == ["Right", "Center", "Left"], "the views: %r" % views)
        join = loaded.getNode("JoinViews1")
        check(join is not None, "no JoinViews1")
        connections = {}
        for i in range(join.getMaxInputCount()):
            node = join.getInput(i)
            connections[join.getInputLabel(i)] = None if node is None else node.getScriptName()
        check(connections == {"Right": "DotRight", "Center": "DotCenter", "Left": "DotLeft"},
              "the inputs of JoinViews1: %r" % connections)

        resaved = os.path.join(tmp, "resaved.ntp")
        check(loaded.saveProjectAs(resaved, TEXT), "saveProjectAs(%s) failed" % resaved)
        with open(resaved) as f:
            text = f.read()
        for name in ("viewsList", "defaultLayers"):
            check(saved_value(text, name) == saved_value(saved, name),
                  "%s: %r saved again as %r" % (name, saved_value(saved, name), saved_value(text, name)))
        check("&lt;Name&gt;Custom&lt;/Name&gt;&lt;Channels&gt;X Y&lt;/Channels&gt;" in saved_value(text, "defaultLayers"),
              "the custom layer is not in the Default Layers list")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


natronheadless.run(main)
