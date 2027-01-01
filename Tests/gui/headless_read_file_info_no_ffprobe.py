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

"""Headless test: pressing the File Info button of a Read node from a script prints something about ffprobe.

The button of a movie runs the ffprobe program next to NatronRenderer, which only the packages have. Without it (a build
tree, as in CI), the press threw a C++ exception through the script, which ended NatronRenderer; it now prints an error
that names ffprobe. With it, ffprobe's own output, which starts with "ffprobe version", is printed.

Skipped without ReadFFmpeg (openfx-io, set OFX_PLUGIN_PATH).
"""

import natronheadless


def main(app):
    natronheadless.require_plugins("fr.inria.openfx.ReadFFmpeg")
    read = app.createNode("fr.inria.openfx.ReadFFmpeg")
    natronheadless.check(read is not None, "ReadFFmpeg was not created")
    button = read.getParam("fileInfo")
    natronheadless.check(button is not None, "the Read node has no fileInfo button")
    _, output = natronheadless.output_of(button.trigger)
    natronheadless.check("ffprobe" in output, "nothing about ffprobe:\n" + output)


natronheadless.run(main)
