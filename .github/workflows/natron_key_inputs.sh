#!/bin/bash
# The inputs of the build key of Natron's package workflows (#2156; "Weekly runs" in
# Documentation/source/maintainers/github-builds.rst), as NAME=VALUE lines for
# "sdk_release.sh key": what goes into the packages and their published test results.
#
#   natron_key_inputs.sh WORKFLOW NATRON_TESTS_REF [NAME=VALUE...]
#
# Prints self (GITHUB_SHA), workflow (the git blob of WORKFLOW, a file of this checkout),
# plugin.openfx-io, -misc, -arena and -gmic (the commits of their branches, Global/plugin-branches.sh,
# as launchBuildMain.sh takes them; on a release tag run, v2.6.0-rc1, of their Natron-2.6.0-rc1
# tags, which must exist), natron_tests (the commit of NATRON_TESTS_REF in Natron-Tests),
# ocio_configs (the commit of the OpenColorIO-Configs tag that build-natron.sh downloads), and the
# platform's own NAME=VALUEs (its SDK, osmesa-install, ...). The release tag and the configs are
# those of tools/jenkins/release-ref.sh. A commit that can't be resolved is "unknown-<run id>", so
# that the key never matches; a missing plug-in tag is an error.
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
# shellcheck source=../../tools/jenkins/release-ref.sh
. tools/jenkins/release-ref.sh
# a release tag (v2.6.0-rc1): the plug-ins at their Natron-2.6.0-rc1 tags, as launchBuildMain.sh
# builds them (#2051)
release=
if [ "${GITHUB_REF_TYPE:-}" = tag ] && release=$(natron_release_tag "$ref"); then
    release=Natron-${release%% *}
    IO_BRANCH=$release MISC_BRANCH=$release ARENA_BRANCH=$release GMIC_BRANCH=$release
fi
# the OpenColorIO-Configs version of build-natron.sh: of the tag (v2.6.0-rc1: 2.6_r1), of the
# release branch (RB-2.6: 2.6_r1), else of this checkout's Global/Macros.h (a pull request branch:
# that of its base branch, #2345); 2.6 maps to its revision 2.6_r1 (natron_ocio_configs_revision)
ocio=$(natron_ocio_configs_version "$ref" .)

# the commit of a plug-in repository's branch, or of its tag for a release (an error if missing)
plugin() {
    local c
    c=$(commit "NatronGitHub/$1" "$2")
    if [ -n "$release" ] && [[ $c == unknown-* ]]; then
        echo "::error::NatronGitHub/$1: could not resolve tag $2 (missing, or ls-remote failed): tag every plug-in repository before Natron (Releases, Documentation/source/maintainers/github-builds.rst)" >&2
        return 1
    fi
    echo "$c"
}
io=$(plugin openfx-io "$IO_BRANCH")
misc=$(plugin openfx-misc "$MISC_BRANCH")
arena=$(plugin openfx-arena "$ARENA_BRANCH")
gmic=$(plugin openfx-gmic "$GMIC_BRANCH")

echo "self=${GITHUB_SHA:?}"
echo "workflow=$(git rev-parse "HEAD:$workflow")"
echo "plugin.openfx-io=$io"
echo "plugin.openfx-misc=$misc"
echo "plugin.openfx-arena=$arena"
echo "plugin.openfx-gmic=$gmic"
echo "natron_tests=$(commit NatronGitHub/Natron-Tests "$tests_ref")"
echo "ocio_configs=$(commit NatronGitHub/OpenColorIO-Configs "Natron-v$ocio")"
for i in "$@"; do echo "$i"; done
