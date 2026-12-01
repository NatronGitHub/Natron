#!/bin/bash
# The inputs of the build key of Natron's package workflows (#2156; "Weekly runs" in
# Documentation/source/maintainers/github-builds.rst), as NAME=VALUE lines for
# "sdk_release.sh key": what goes into the packages and their published test results.
#
#   natron_key_inputs.sh WORKFLOW NATRON_TESTS_REF [NAME=VALUE...]
#
# Prints self (GITHUB_SHA), workflow (the git blob of WORKFLOW, a file of this checkout),
# plugin.openfx-io, -misc, -arena and -gmic (the commits of their branches, Global/plugin-branches.sh,
# as launchBuildMain.sh takes them), natron_tests (the commit of NATRON_TESTS_REF in
# Natron-Tests), ocio_configs (the commit of the OpenColorIO-Configs tag that build-natron.sh
# downloads, tools/jenkins/release-ref.sh), and the platform's own NAME=VALUEs (its SDK, osmesa-install, ...). A commit that
# can't be resolved is "unknown-<run id>", so that the key never matches.
set -euo pipefail

[ $# -ge 2 ] || { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
workflow=$1 tests_ref=$2
shift 2

# the commit of a branch, tag or full commit of a GitHub repository: a branch first, then a tag
# (the commit it points to, for an annotated tag)
commit() {
    if [[ $2 =~ ^[0-9a-f]{40}$ ]]; then echo "$2"; return; fi
    git ls-remote "https://github.com/$1.git" "refs/heads/$2" "refs/tags/$2^{}" "refs/tags/$2" |
        awk -v b="refs/heads/$2" -v p="refs/tags/$2^{}" -v t="refs/tags/$2" '
            $2 == b {c[1] = $1} $2 == p {c[2] = $1} $2 == t {c[3] = $1}
            END {print (1 in c) ? c[1] : (2 in c) ? c[2] : c[3]}' | grep . ||
        { echo "::warning::no commit for $1 $2: the build key changes" >&2; echo "unknown-${GITHUB_RUN_ID:-0}"; }
}

# the plug-in branches of launchBuildMain.sh
IO_BRANCH=master MISC_BRANCH=master ARENA_BRANCH=master GMIC_BRANCH=master
# shellcheck disable=SC1091
[ ! -f Global/plugin-branches.sh ] || . Global/plugin-branches.sh
# the ref being built: tags/<tag> for a tag (as launchBuildMain.sh names it), else the branch
ref=${GITHUB_REF_NAME:-}
[ "${GITHUB_REF_TYPE:-}" != tag ] || ref=tags/$ref
# the OpenColorIO-Configs version of build-natron.sh: of the tag (v2.6.0-rc1: 2.6), of the
# branch (RB-2.6: 2.6), else 3.0
# shellcheck source=../../tools/jenkins/release-ref.sh
. tools/jenkins/release-ref.sh
ocio=$(natron_ocio_configs_version "$ref")

echo "self=${GITHUB_SHA:?}"
echo "workflow=$(git rev-parse "HEAD:$workflow")"
echo "plugin.openfx-io=$(commit NatronGitHub/openfx-io "$IO_BRANCH")"
echo "plugin.openfx-misc=$(commit NatronGitHub/openfx-misc "$MISC_BRANCH")"
echo "plugin.openfx-arena=$(commit NatronGitHub/openfx-arena "$ARENA_BRANCH")"
echo "plugin.openfx-gmic=$(commit NatronGitHub/openfx-gmic "$GMIC_BRANCH")"
echo "natron_tests=$(commit NatronGitHub/Natron-Tests "$tests_ref")"
echo "ocio_configs=$(commit NatronGitHub/OpenColorIO-Configs "Natron-v$ocio")"
for i in "$@"; do echo "$i"; done
