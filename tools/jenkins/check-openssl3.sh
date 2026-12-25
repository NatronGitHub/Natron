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

# check-openssl3.sh DIR
#
# Fail, and list them, if a Mach-O file under DIR (the app of a macOS package) links OpenSSL 3
# (libssl.3.dylib or libcrypto.3.dylib). The SDK has OpenSSL 4 (the overlay's openssl shim and
# its openssl4 users): a binary that still links OpenSSL 3 (a port built through the old shim, or
# a plug-in linked with -L${SDK_HOME}/lib before the shim moved) would put both in the app.
# Universal binaries are checked once, by their path: `file` also prints a
# "<path> (for architecture <arch>):" line for each of their slices, which is not a file.
# Tested by check-openssl3_test.sh.

set -euo pipefail

if [ $# -ne 1 ] || [ ! -d "$1" ]; then
    echo "usage: $0 DIR" >&2
    exit 2
fi

# -N: no padding; -F TAB: a separator that a path is unlikely to contain (unlike ':')
users=$(find "$1" -type f \( -perm -u+x -o -name '*.dylib' -o -name '*.so' \) -print0 |
    LC_ALL=C xargs -0 file -N -F $'\t' |
    LC_ALL=C awk -F '\t' '$2 ~ /Mach-O/ && $1 !~ / \(for architecture [^)]*\):?$/ {print $1}' |
    while IFS= read -r f; do
        # grep reads all of otool's output: grep -q could exit first and kill otool with SIGPIPE,
        # which pipefail would report as no match
        if otool -arch all -L "$f" | grep -E 'libssl\.3\.dylib|libcrypto\.3\.dylib' > /dev/null; then echo "$f"; fi
    done)
if [ -n "$users" ]; then
    echo "Error: these binaries link OpenSSL 3 (rebuild them against OpenSSL 4, see INSTALL_MACOS.md):"
    echo "$users"
    exit 1
fi
