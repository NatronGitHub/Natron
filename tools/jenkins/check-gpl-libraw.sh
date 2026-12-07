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

# check-gpl-libraw.sh DIR
#
# Fail if the GPL package tree DIR bundles no LibRaw, or a LibRaw without both GPL demosaic
# packs: GPL2 (AHD-Mod, AFD, VCD, Mixed, LMMSE) and GPL3 (AMaZE). The licence notices say that
# the GPL packages have them; an SDK still on an old LibRaw (e.g. a macOS SDK update that kept
# "libraw +gpl2") would otherwise make a package without AMaZE. check-commercial-bundle.sh
# makes the opposite check on COMMERCIAL packages, with the same symbol names. Tested by
# check-gpl-libraw_test.sh.

set -euo pipefail

if [ "$#" != 1 ] || [ ! -d "$1" ]; then
    echo "Usage: $0 <package tree>" >&2
    exit 1
fi
failed=0
found=0
# libraw_r.24.dylib, libraw_r.so.24, libraw_r-24.dll, and the non-thread-safe libraw (regular
# files only: the .so and .dylib symbolic links point to one of them)
while IFS= read -r -d '' f; do
    found=1
    for sym in vcd_interpolate amaze_demosaic; do
        if ! LC_ALL=C grep -a -q "$sym" "$f"; then
            echo "Error: $f has no $sym: LibRaw without the GPL$([ "$sym" = amaze_demosaic ] && echo 3 || echo 2) demosaic pack" >&2
            failed=1
        fi
    done
done < <(find "$1" -type f \( -name 'libraw_r.*' -o -name 'libraw_r-*.dll' -o -name 'libraw.*' -o -name 'libraw-*.dll' \) ! -name '*.la' ! -name '*.a' ! -name '*.pc' -print0)
if [ "$found" = 0 ]; then
    echo "Error: $1 bundles no LibRaw" >&2
    failed=1
fi
[ "$failed" = 1 ] || echo "Info: the bundled LibRaw has the GPL2 and GPL3 demosaic packs"
exit "$failed"
