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

# check-bundled-licenses.sh DIR...
#
# Fail if a library bundled in a Natron package has no licence entry (#2228). DIR... are the
# directories where the package puts its libraries, each read without its subdirectories: e.g.
# Natron.app/Contents/Frameworks and Natron.app/Contents/Plugins/OFX/Natron/*/Contents/Libraries
# (macOS), lib and Plugins/OFX/Natron/*/Libraries (Linux), bin and
# Plugins/OFX/Natron/*/Contents/Win64 (Windows). Their libraries are the *.dylib, *.so, *.so.N,
# *.dll and *.framework entries. An argument that still contains a '*' (a glob of the caller that
# matched nothing) is skipped. The Python packages in site-packages are not checked: their wheels
# ship their own licences (*.dist-info).
#
# bundled-libraries.txt, next to this script, gives the component of each library: each line is
# "<ERE matched against the file name> ; <component> ; <licence files>". The component is the
# name of a line "* <component> (<licence>) ..." of components/README.md, the About window's list,
# and the licence files (none if the README's line says where the licence text is) are files of
# components/, each listed in Gui/GuiResources.qrc. The first line that matches is used.
#
# Also checks, without any DIR, that each components/LICENSE-*.txt file is in GuiResources.qrc.
# Exit status: 0 if every check passes, 1 otherwise. Tested by check-bundled-licenses_test.sh.

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
COMPONENTS_DIR="${COMPONENTS_DIR:-$here/components}"
LIBRARIES_LIST="${LIBRARIES_LIST:-$here/bundled-libraries.txt}"
QRC="${QRC:-$here/../../Gui/GuiResources.qrc}"
readme="$COMPONENTS_DIR/README.md"
failed=0

error() {
    echo "Error: $*" >&2
    failed=1
}

for f in "$readme" "$LIBRARIES_LIST" "$QRC"; do
    if [ ! -f "$f" ]; then
        echo "Error: $f not found" >&2
        exit 1
    fi
done

# every licence text is shown in the About window
for f in "$COMPONENTS_DIR"/LICENSE-*.txt; do
    [ -f "$f" ] || continue
    name="$(basename "$f")"
    if ! grep -q -F "alias=\"$name\">../tools/license/components/$name</file>" "$QRC"; then
        error "$name is not in $(basename "$QRC")"
    fi
done

# the lines of bundled-libraries.txt, without comments, blank lines and CRs (a checkout with
# core.autocrlf=true has CRLF lines); keep in step with
# .github/workflows/collect_bundled_licenses.sh, which reads them the same way
rules="$(tr -d '\r' < "$LIBRARIES_LIST" | sed -e 's/#.*//' -e '/^[[:space:]]*$/d')"

# each rule names a README component and existing licence files
while IFS=';' read -r re component files; do
    component="$(echo "$component" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
    if [ -z "$component" ]; then
        error "$(basename "$LIBRARIES_LIST"): no component for '$re'"
        continue
    fi
    if ! grep -q -F "* $component (" "$readme"; then
        error "$(basename "$LIBRARIES_LIST"): component '$component' has no '* $component (' line in README.md"
    fi
    for f in $files; do
        [ -f "$COMPONENTS_DIR/$f" ] || error "$(basename "$LIBRARIES_LIST"): $f (of '$component') not found in $COMPONENTS_DIR"
    done
done <<< "$rules"

# libraries DIR: print the names of the libraries in DIR
libraries() {
    local lib name
    for lib in "$1"/*; do
        name="$(basename "$lib")"
        case "$name" in
            *.dylib|*.so|*.so.[0-9]*|*.dll|*.DLL|*.framework) echo "$name";;
        esac
    done
}

# unmatched: print the names read from stdin that no rule matches
unmatched() {
    # (the rules from the environment: awk -v would interpret their backslashes)
    RULES="$rules" awk '
        BEGIN {
            n = split(ENVIRON["RULES"], lines, "\n")
            for (i = 1; i <= n; i++) {
                split(lines[i], fields, ";")
                re[i] = fields[1]
                gsub(/^[ \t]+|[ \t]+$/, "", re[i])
            }
        }
        {
            for (i = 1; i <= n; i++) {
                if ($0 ~ re[i]) {
                    next
                }
            }
            print
        }'
}

# each bundled library has a rule
for dir in "$@"; do
    if [ ! -d "$dir" ]; then
        case "$dir" in
            # a glob of the caller that matched nothing (no plug-in with a Libraries directory)
            *'*'*) ;;
            *) error "$dir is not a directory";;
        esac
        continue
    fi
    # the libraries of dir that no rule matches
    missing="$(libraries "$dir" | unmatched)"
    for name in $missing; do
        error "$dir/$name: no licence entry (add it to $(basename "$LIBRARIES_LIST") and components/README.md)"
    done
done

exit "$failed"
