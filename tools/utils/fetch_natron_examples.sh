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

# Usage: fetch_natron_examples.sh <directory> <zip>...
# Downloads example projects (Natron_2.3.12_Spaceship.zip, Natron_2.3.12_BayMax.zip) from SourceForge
# into <directory> (Natron-Tests' integration/), where runTests.sh uses them when they are valid zips (a valid zip
# already there is kept). Used by tools/docker/natron-test.sh (linux_packages.yml),
# tools/tart/natron-test.sh, macos_dmg_tests.yml (called by macos_x86_64.yml and macos_arm64.yml),
# project_python_roundtrip.yml and download_baymax.sh (render_soak.yml); not by build_installer.yml's
# natron-tests job, where runTests.sh downloads them.
# SourceForge redirects each download to a mirror it picks, with a signed URL that the other mirrors
# accept too: that mirror is tried first, then a few others. A mirror slower than 300 kB/s for a
# minute is given up, and any download after 15 minutes (the BayMax zip is 160 MB, 9 minutes at
# 300 kB/s; on GitHub's runners a slow mirror took 30 minutes per try, #2068). A mirror that answers
# an HTTP 429 or 5xx, or times out connecting, is retried, twice at most and for a minute at most,
# before the next one; a slow one is not retried (--retry-max-time 60: it failed after a minute at
# least), nor one that refuses the connection. Exit status 1, with an error naming the zip, if a zip
# could not be downloaded.
set -euo pipefail

dir="${1:?usage: $0 <directory> <zip>...}"
shift
mirrors="phoenixnap.dl.sourceforge.net cfhcable.dl.sourceforge.net master.dl.sourceforge.net netix.dl.sourceforge.net"

# (Git for Windows may have no unzip: then Python's zipfile)
valid_zip() {
    if command -v unzip > /dev/null 2>&1; then
        unzip -tqq "$1" > /dev/null 2>&1
    else
        python3 -m zipfile -t "$1" > /dev/null 2>&1 || python -m zipfile -t "$1" > /dev/null 2>&1
    fi
}

mkdir -p "$dir"
status=0
for zip in "$@"; do
    file="$dir/$zip"
    ! valid_zip "$file" || continue
    url="https://downloads.sourceforge.net/project/natron/Examples/$zip"
    location=$( (curl -sI --max-time 60 "$url" || true) | awk 'tolower($1)=="location:"{print $2}' | tr -d '\r' | tail -1)
    [ -n "$location" ] || location="$url"
    ok=false
    for host in __auto__ $mirrors; do
        try="$location"
        [ "$host" = __auto__ ] || try=$(printf '%s' "$location" | sed -E "s#https?://[^/]+/#https://${host}/#")
        echo "downloading $zip (mirror: $host)"
        rm -f "$file"
        if curl -fsSL --retry 2 --retry-delay 10 --retry-max-time 60 --connect-timeout 30 --speed-limit 300000 --speed-time 60 --max-time 900 -o "$file" "$try" &&
                valid_zip "$file"; then
            ok=true
            break
        fi
    done
    if ! $ok; then
        rm -f "$file"
        echo "Error: could not download $zip from any SourceForge mirror" >&2
        status=1
    fi
done
exit "$status"
