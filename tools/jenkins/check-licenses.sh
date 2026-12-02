#!/bin/bash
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

# check-licenses.sh NATRON_SOURCES DIR...
#
# Fail if a library that a package bundles in DIR... has no licence entry in Natron's
# tools/license (check-bundled-licenses.sh, #2228): the one of the Natron sources being packaged
# (NATRON_SOURCES, the checkout of launchBuildMain.sh), whose README and GuiResources.qrc are the
# ones in the package, else the one next to these scripts. (Not in common.sh, which is part of
# the Linux SDK hash.)

set -euo pipefail

if [ "$#" -lt 2 ]; then
    echo "Usage: $0 <Natron sources> <library directory>..." >&2
    exit 1
fi
sources="$1"
shift
for d in "$sources/tools/license" "$(cd "$(dirname "$0")" && pwd)/../license"; do
    if [ -f "$d/check-bundled-licenses.sh" ]; then
        echo "*** Checking the licence entries of the bundled libraries ($d)"
        exec bash "$d/check-bundled-licenses.sh" "$@"
    fi
done
echo "Error: no tools/license/check-bundled-licenses.sh in $sources or next to $0" >&2
exit 1
