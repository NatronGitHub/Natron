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

# check-plugin-bundles.sh DIR
#
# Fail if the OFX plug-in directory DIR of a package (Plugins/OFX/Natron) lacks one of the
# plug-in bundles that every Natron package ships, or if a bundle has no plug-in binary
# (Contents/<arch>/<name>.ofx) (#2281). build-plugins.sh skips a plug-in repository that was not
# checked out, and the package scripts skip a bundle that is not there: without this check, the
# package would be made without it. Tested by check-plugin-bundles_test.sh.

set -euo pipefail

# openfx-io, openfx-misc (Misc, CImg and Shadertoy), openfx-arena and openfx-gmic
BUNDLES="IO Misc CImg Shadertoy Arena GMIC"

if [ "$#" != 1 ] || [ ! -d "$1" ]; then
    echo "Usage: $0 <OFX plug-in directory>" >&2
    exit 1
fi
failed=0
for b in $BUNDLES; do
    bundle="$1/$b.ofx.bundle"
    if [ ! -d "$bundle" ]; then
        echo "Error: the package has no $b.ofx.bundle (in $1)" >&2
        failed=1
        continue
    fi
    found=0
    for f in "$bundle"/Contents/*/"$b.ofx"; do
        [ -f "$f" ] && found=1
    done
    if [ "$found" = 0 ]; then
        echo "Error: $bundle has no Contents/<arch>/$b.ofx" >&2
        failed=1
    fi
done
[ "$failed" = 1 ] || echo "Info: the package has the $BUNDLES plug-in bundles"
exit "$failed"
