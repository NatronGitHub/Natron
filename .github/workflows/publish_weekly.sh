#!/bin/bash
# Publish one package of a weekly or on-demand run of RB-2.6 (the natron_testing jobs of
# linux_packages.yml, build_installer.yml, macos_arm64.yml and macos_x86_64.yml), with its
# Natron-Tests results and its build key. gh reads GH_TOKEN and GH_REPO from the environment;
# GITHUB_REF_NAME, GITHUB_SHA and BUILD_DATE (YYYYMMDD, the key job's date) must be set.
#
#   publish_weekly.sh [-m FILE]... BUILD_NAME PLATFORM FILE...
#
# Every FILE is BUILD_NAME<suffix> (e.g. BUILD_NAME.tar.xz, -tests.txt, -unit_tests_failures.zip,
# -build-key.txt), PLATFORM is <OS>-<arch> (e.g. Linux-x86_64, macOS-arm64). Each FILE replaces
# the stable asset Natron-<branch>-PLATFORM<suffix> of natron_testing (attach_to_prerelease.sh -r),
# and is added to natron-weekly as Natron-<branch>-PLATFORM-<BUILD_DATE>-<commit><suffix>
# (sdk_release.sh upload), whose builds of PLATFORM older than 30 days are then deleted, except
# the two newest (sdk_release.sh prune). See "The natron_testing pre-release" and "The
# natron-weekly pre-release" in Documentation/source/maintainers/github-builds.rst.
#
# -m: the macOS 15 results (BUILD_NAME-macos15<suffix>), for a macOS PLATFORM: they replace
# Natron-<branch>-PLATFORM-macos15<suffix> on natron_testing and go to natron-weekly with the
# others. On macOS without -m (that test job got no runner), the macOS 15 results of an earlier
# run are deleted from natron_testing, so that all the PLATFORM assets there come from this run.
set -euo pipefail

usage() { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }
m15=()
while getopts m: opt; do
    case $opt in
    m) m15+=("$OPTARG") ;;
    *) usage ;;
    esac
done
shift $((OPTIND - 1))
[ $# -ge 3 ] || usage
build=$1 platform=$2
shift 2
: "${GITHUB_REF_NAME:?}" "${GITHUB_SHA:?}" "${BUILD_DATE:?}"
dir=$(dirname "$0")
stable=Natron-$GITHUB_REF_NAME-$platform
case $platform in
macOS-*) ;;
*) [ ${#m15[@]} = 0 ] || { echo "Error: -m is for a macOS PLATFORM, not $platform"; exit 2; } ;;
esac

"$dir/attach_to_prerelease.sh" -r "$build" "$stable" natron_testing "$@"
if [ "${platform#macOS-}" != "$platform" ]; then
    if [ ${#m15[@]} -gt 0 ]; then
        "$dir/attach_to_prerelease.sh" -r "$build-macos15" "$stable-macos15" natron_testing "${m15[@]}"
    else
        assets=$(gh release view natron_testing --json assets --jq '.assets[].name')
        for a in "$stable"-macos15-tests.txt "$stable"-macos15-tests-summary.txt \
            "$stable"-macos15-tests-failures.zip "$stable"-macos15-tests-failures.zip.sha256; do
            if grep -q -x -F -- "$a" <<< "$assets"; then
                echo "No macOS 15 results in this run: deleting $a of an earlier run"
                gh release delete-asset natron_testing "$a" -y
            fi
        done
    fi
fi

"$dir/sdk_release.sh" upload -t "Natron weekly builds" \
    -N "Dated weekly packages of Natron RB-2.6 with their Natron-Tests results, kept 30 days (the two newest of each platform and architecture are always kept). The latest ones are also on natron_testing, under stable names. Not releases. See \"The natron-weekly pre-release\" in Documentation/source/maintainers/github-builds.rst." \
    -s -unit_tests_failures.zip=-tests-failures.zip -s -macos15-unit_tests_failures.zip=-macos15-tests-failures.zip \
    -b "$build" -a "$stable-$BUILD_DATE-${GITHUB_SHA:0:7}" natron-weekly "$@" ${m15[@]+"${m15[@]}"}
# only the dated ids, <YYYYMMDD>-<sha>: the stable names never match
"$dir/sdk_release.sh" prune -u '[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]+' natron-weekly "$stable-"
