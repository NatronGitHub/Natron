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

# Usage: download_baymax.sh <Natron-Tests checkout>
# Puts the Robot image sequence of the BayMax example in <Natron-Tests>/BayMax/Robot, as Natron-Tests' runTests.sh
# does before it renders BayMax (the render soak test, Tests/gui/run_render_soak_test.py --graphs baymax, needs it
# without running runTests.sh). The zip comes from SourceForge (fetch_natron_examples.sh).
set -euo pipefail

tests="${1:?usage: $0 <Natron-Tests checkout>}"
[ -d "$tests/BayMax" ] || { echo "Error: $tests/BayMax not found"; exit 1; }
[ -d "$tests/BayMax/Robot" ] && exit 0

zip="Natron_2.3.12_BayMax.zip"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
bash "$(dirname "$0")/fetch_natron_examples.sh" "$work" "$zip"
(cd "$work" && unzip -qq "$zip")
mv "$work/Natron_2.3.12_BayMax/Robot" "$tests/BayMax/"
echo "BayMax/Robot: $(ls "$tests/BayMax/Robot" | wc -l) files"
