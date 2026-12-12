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

# Usage: natron_commit.sh RENDERER|--sha=SHA GIT_DIR LABEL [FROM [NOTE]]
#
# Says which Natron commit a workflow tests (render_soak.yml, project_python_roundtrip.yml): the
# package they download may be older than the run's commit (natron_testing, the last green Build
# Installer run). The commit comes from "RENDERER -v" ("Natron version 2.6 at commit <sha> on
# branch <branch>"), which is right for the packages only, or from --sha=SHA: a source build gives
# the commit of its checkout (a CMake build's -v gives the placeholder commit of
# Global/GitVersion.h, #2746). It fetches that commit into the clone GIT_DIR of the repository for
# its date, and writes "LABEL: <sha> of <date> (FROM)" to the log and to $GITHUB_STEP_SUMMARY, with
# a link to the commit. When the commit is not the run's ($GITHUB_SHA), it adds a ::notice::
# annotation, or a ::warning:: when the commit is more than 7 days old (its package workflow has
# published nothing since) or can't be fetched; NOTE (with %s for the short sha) ends that
# message. It writes sha=<sha> to $GITHUB_OUTPUT. Exit status 1 if RENDERER -v gives no commit.
# Test: .github/workflows/natron_commit_test.sh
set -euo pipefail

usage="usage: $0 RENDERER|--sha=SHA GIT_DIR LABEL [FROM [NOTE]]"
renderer=${1:?$usage}
git_dir=${2:?$usage}
label=${3:?$usage}
from=${4:-}
note=${5:-}

case "$renderer" in
    --sha=*)
        sha=${renderer#--sha=}
        echo "$sha" | grep -Eqx '[0-9a-f]{40}' || { echo "::error::$renderer is not a full commit SHA"; exit 1; }
        ;;
    *)
        version=$(timeout 120 "$renderer" -v < /dev/null 2>&1 || true)
        echo "$version"
        # the first such line
        sha=$(echo "$version" | sed -n '/ at commit [0-9a-f]\{40\} /{s/.* at commit \([0-9a-f]\{40\}\) .*/\1/p;q;}')
        [ -n "$sha" ] || { echo "::error::$renderer -v gives no commit"; exit 1; }
        ;;
esac
[ -z "${GITHUB_OUTPUT:-}" ] || echo "sha=$sha" >> "$GITHUB_OUTPUT"

# the clones of actions/checkout are shallow: fetch the commit for its date
# (at most 5 minutes: a stalled fetch must not hold the job)
git -C "$git_dir" cat-file -e "$sha^{commit}" 2> /dev/null ||
    timeout 300 git -C "$git_dir" fetch -q --depth=1 origin "$sha" || true
if time=$(git -C "$git_dir" log -1 --format=%ct "$sha" 2> /dev/null); then
    date=$(git -C "$git_dir" log -1 --format=%cs "$sha")
else
    time="" date="an unknown date"
fi
url="${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-NatronGitHub/Natron}/commit/$sha"
line="$label: [${sha:0:10}]($url) of $date${from:+ ($from)}"
echo "$line"
[ -z "${GITHUB_STEP_SUMMARY:-}" ] || echo "$line" >> "$GITHUB_STEP_SUMMARY"
if [ -n "${GITHUB_SHA:-}" ] && [ "$sha" != "$GITHUB_SHA" ]; then
    msg="$label is of ${sha:0:10} ($date), not of the run's commit ${GITHUB_SHA:0:10}"
    # shellcheck disable=SC2059  # NOTE is a format with %s
    [ -z "$note" ] || msg="$msg: $(printf "$note" "${sha:0:10}")"
    if [ -z "$time" ]; then
        echo "::warning::$msg (a commit that $git_dir could not fetch)"
    elif [ "$(( $(date +%s) - time ))" -gt $(( 7 * 86400 )) ]; then
        echo "::warning::$msg (more than a week old)"
    else
        # e.g. a merge came after the package was built
        echo "::notice::$msg"
    fi
fi
