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

# Usage: changed_files.sh BASE HEAD
#
# The "Changed files" job of ci.yml (pull requests and merge groups): lists the files that differ
# between the commits BASE and HEAD of the current git repository and prints two lines for
# $GITHUB_OUTPUT:
#   build=false  every changed file is one that the push trigger of ci.yml leaves out (IGNORED below:
#                documentation, root Markdown files, skills, templates, the Dependabot and Read the
#                Docs configurations, tools/tart): the build jobs
#                are skipped. Otherwise build=true.
#   cxx=false    no C or C++ change (see CXX below): on a ci:skip pull request the Windows job is
#                skipped. Otherwise cxx=true.
# It fails closed: when it can't tell (an empty diff, a git or grep error), it prints build=true and
# cxx=true and says why on stderr; it exits 0 then, so that the step's other lines still run. The
# file list goes to $GITHUB_STEP_SUMMARY when that is set. Test: .github/workflows/changed_files_test.sh
set -uo pipefail

# The paths that the push trigger of ci.yml leaves out, as one extended regular expression on the
# path from the repository root; KEPT are the paths under them that it keeps. Keep both in sync with
# the "paths:" list of ci.yml's push trigger (changed_files_test.sh checks it).
IGNORED='^(Documentation/.*|README\.md|INSTALL_[^/]*\.md|BUGS\.md|CONTRIBUTING\.md|CODE_OF_CONDUCT\.md|OpenColorIO-Configs-README\.md|skills/.*|\.github/ISSUE_TEMPLATE/.*|\.github/PULL_REQUEST_TEMPLATE\.md|\.github/dependabot\.yml|\.readthedocs\.yaml|tools/tart/.*)$'
KEPT='^(tools/tart/(provision|check-minos)\.sh|Documentation/source/_ext/(test_)?natron_plugin_tutorials\.py|Documentation/source/guide/tutorial_project\.py)$'
# C or C++ code for the ci:skip Windows rule: a C, C++, Objective-C or Objective-C++ source or header
# (the included sources .inc, .inl, .ipp, .tcc and .tpp too), a Windows resource or manifest, a
# CMakeLists.txt or .cmake file, or a file under .github; a submodule pointer (gitlink, mode 160000) is
# found in the raw diff
CXX='(\.(c|cc|cpp|cxx|c\+\+|h|hh|hpp|hxx|h\+\+|inc|inl|ipp|tcc|tpp|m|mm|rc|manifest)|(^|/)CMakeLists\.txt|\.cmake)$|(^|/)\.github/'

run_all() {  # run_all REASON: every job runs (fails closed: nothing is skipped)
    echo "::warning::$1: every build job runs" >&2
    echo "build=true"
    echo "cxx=true"
    exit 0
}

[ $# = 2 ] || run_all "usage: changed_files.sh BASE HEAD"
base=$1 head=$2
tmp=$(mktemp -d) || run_all "mktemp failed"
trap 'rm -rf "$tmp"' EXIT
# -z: the names as they are, one per NUL; without it git quotes the unusual ones ("Engine/caf\303\251.cpp"),
# which the patterns below would not match
git diff --name-only --no-renames -z "$base" "$head" > "$tmp/files" || run_all "git diff $base $head failed"
git diff --raw --no-renames "$base" "$head" > "$tmp/raw" || run_all "git diff --raw $base $head failed"
[ -s "$tmp/files" ] || run_all "no changed file between $base and $head"

if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    { echo '### Changed files'; echo '```'; tr '\0' '\n' < "$tmp/files"; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
fi

# grep -c counts the selected names (0 with exit status 1, which is no error here; 2 is an error)
built=$(grep -zcvE "$IGNORED" "$tmp/files")
status=$?
[ "$status" -le 1 ] || run_all "grep failed (status $status)"
kept=$(grep -zcE "$KEPT" "$tmp/files")
status=$?
[ "$status" -le 1 ] || run_all "grep failed (status $status)"
if [ "$built" -gt 0 ] || [ "$kept" -gt 0 ]; then
    build=true
    echo "Files that a build job reads changed: the build jobs run" >&2
else
    build=false
    echo "Only files that no job reads changed: the build jobs are skipped" >&2
fi

grep -zqiE "$CXX" "$tmp/files"
status=$?
if [ "$status" = 0 ]; then
    cxx=true
elif [ "$status" = 1 ]; then
    grep -qE '^:(160000 [0-7]{6}|[0-7]{6} 160000) ' "$tmp/raw"
    status=$?
    case $status in
        0) cxx=true ;;
        1) cxx=false ;;
        *) run_all "grep failed (status $status)" ;;
    esac
else
    run_all "grep failed (status $status)"
fi
echo "build=$build"
echo "cxx=$cxx"
