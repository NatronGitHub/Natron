#!/bin/bash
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

# check-plugin-bundles.sh DIR
#
# Fail if the OFX plug-in directory DIR of a package (Plugins/OFX/Natron) lacks one of the
# plug-in bundles that every Natron package ships, has more than one G'MIC bundle
# (GMIC*.ofx.bundle: an old GMIC.ofx.bundle next to GMIC4.ofx.bundle), or if a bundle has no
# plug-in binary (Contents/<arch>/<name>.ofx) (#2281, #2671). build-plugins.sh skips a plug-in repository that was not
# checked out, and the package scripts skip a bundle that is not there: without this check, the
# package would be made without it. Tested by check-plugin-bundles_test.sh.

set -euo pipefail

if [ "$#" != 1 ] || [ ! -d "$1" ]; then
    echo "Usage: $0 <OFX plug-in directory>" >&2
    exit 1
fi
failed=0
found_bundles=""
# openfx-io, openfx-misc (Misc, CImg and Shadertoy), openfx-arena and openfx-gmic, whose bundle
# has G'MIC's major version in its name (GMIC4.ofx.bundle with G'MIC 4.x, openfx-gmic#363): a
# pattern, which must match exactly one bundle (quoted: it is expanded in DIR only, below)
for b in IO Misc CImg Shadertoy Arena 'GMIC*'; do
    # shellcheck disable=SC2206 # (the pattern $b is expanded on purpose)
    matches=("$1"/$b.ofx.bundle)
    bundle="${matches[0]}"
    if [ ! -d "$bundle" ]; then
        echo "Error: the package has no $b.ofx.bundle (in $1)" >&2
        failed=1
        continue
    fi
    if [ "${#matches[@]}" != 1 ]; then
        echo "Error: the package has more than one $b.ofx.bundle (in $1):" "${matches[@]##*/}" >&2
        failed=1
        continue
    fi
    name="$(basename "$bundle" .ofx.bundle)"
    found=0
    for f in "$bundle"/Contents/*/"$name.ofx"; do
        [ -f "$f" ] && found=1
    done
    if [ "$found" = 0 ]; then
        echo "Error: $bundle has no Contents/<arch>/$name.ofx" >&2
        failed=1
    fi
    found_bundles="${found_bundles:+$found_bundles }$name"
done
[ "$failed" = 1 ] || echo "Info: the package has the $found_bundles plug-in bundles"
exit "$failed"
