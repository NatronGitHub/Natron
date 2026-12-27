#!/bin/bash
# Helpers of the macOS SDK workflows (macos_sdk_build.yml, macos_sdk.yml) and of its users
# (macos_dmg.yml, ci.yml, the plug-in repositories): the macOS MacPorts SDK of the DMG of one
# architecture (x86_64 or arm64) and one flavour (SDK_FLAVOUR: qt5, Qt 5.15, PySide2 and Python
# 3.11, the SDK of RB-2.6's builds; qt6, Qt 6.12, PySide6 and Python 3.13, the SDK of RB-2.7's
# Qt 6 builds; default: the flavour of the branch, natron_sdk_flavour), on GitHub's macOS 15
# runners (macos-15-intel, macos-15). The SDK
# is made by tools/tart/provision.sh (the steps of the arm64 tart SDK image, minus disk, nobrew and
# clt), with BUNDLE_ONLY_REBUILD=1, only by the SDK workflow; the builds use the SDK that
# tools/sdk-pins.txt pins, and never update it. It is saved as zstd tarballs of /opt/local,
# /opt/osmesa, /opt/llvm, /opt/MacPorts-Natron and ~/provision-logs, under the id
# natron-sdk-macos-ARCH-<key>-<YYYYMMDD>-<run> (qt6: natron-sdk-macos-qt6-ARCH-..., so that a
# consumer that takes the newest natron-sdk-macos-ARCH- never gets a Qt 6 SDK): <id>.tar.zst for
# the builds, without MacPorts'
# port archives (var/macports/software), and <id>-full.tar.zst, with them, for the next update.
# They are the artifacts <id> and <id>-full of the run that built it, and, once pinned on RB-2.6, on the
# macos-sdk release (macos_sdk_build.yml's publish job, kept by the retention rule of
# sdk_release.sh while a maintained branch pins them).
#
# Without SDK_FLAVOUR, every command but select-xcode, check-runner (which reads
# tools/jenkins/macos-release.sh), hide-homebrew, unhide-homebrew, download and restore needs
# tools/jenkins/release-ref.sh (and, without SDK_BRANCH, Global/Macros.h) in the checkout: a
# sparse checkout without them sets SDK_FLAVOUR and SDK_BRANCH.
#
#   macos_sdk.sh key [COMMIT]        print the definition key of the SDK of the flavour at COMMIT
#                                    (see below)
#   macos_sdk.sh flavour             print the flavour (SDK_FLAVOUR, default the branch's:
#                                    natron_sdk_flavour of tools/jenkins/release-ref.sh, of
#                                    SDK_BRANCH or of natron_sdk_branch below)
#   macos_sdk.sh platform ARCH       print the platform field of its pin lines, macos-ARCH (qt5)
#                                    or macos-qt6-ARCH
#   macos_sdk.sh prefix ARCH         print the start of its SDK ids, natron-sdk-<platform>-
#   macos_sdk.sh branch              print the branch whose lines of tools/sdk-pins.txt this
#                                    build uses (SDK_BRANCH, else natron_sdk_branch of
#                                    tools/jenkins/release-ref.sh: of the base branch of a pull
#                                    request, of the branch or tag of a run, else of
#                                    Global/Macros.h; for a flavour that is not that branch's,
#                                    the flavour's: qt5 RB-2.6, qt6 RB-2.7)
#   macos_sdk.sh pin ARCH [any]      print "ID SHA256" of the SDK of ARCH that the line
#                                    "<branch> <platform> <id> <sha256>" of tools/sdk-pins.txt
#                                    pins (the other branches' and flavours' lines are
#                                    ignored); fail if there
#                                    is none or more than one, or if it is stale (unless any)
#   macos_sdk.sh check ARCH ID       fail if ID isn't an SDK id of ARCH and the flavour, or if it
#                                    is stale
#   macos_sdk.sh where ID            print "release" if the macos-sdk release has the SDK ID, else
#                                    the run id of the artifact ID
#   macos_sdk.sh select-xcode        select the Xcode that builds the SDK and the DMG ($XCODE_APP)
#   macos_sdk.sh check-runner        fail unless this runner and the selected Xcode may build the
#                                    release SDK and DMG: the runner's macOS at most one release
#                                    above the deployment target (NATRON_MACOS_RELEASE_MIN of
#                                    tools/jenkins/macos-release.sh; 14 -> 15 -> 26 -> 27...), and
#                                    the Xcode's macOS SDK still accepting that target (its
#                                    SDKSettings.plist's MinimumDeploymentTarget) and not older
#                                    than the target; it also fails on a version it can't read.
#                                    DEPLOYMENT_TARGET, RUNNER_MACOS, XCODE_SDK_VERSION and
#                                    XCODE_SDK_MIN override what it reads (for macos_sdk_test.sh)
#   macos_sdk.sh hide-homebrew       move the runner's Homebrew (/usr/local, /opt/homebrew) out of the way
#   macos_sdk.sh unhide-homebrew     put it back (its zstd and git are used to save the SDK)
#   macos_sdk.sh download NAME RUN DIR [SHA256 [FILE]]   download the SDK or state artifact
#                                    NAME of run RUN, its file FILE (default natron-sdk.tar.zst),
#                                    or the asset NAME.tar.zst of the macos-sdk release (RUN
#                                    "release"), into DIR/FILE, checked once: against SHA256 if
#                                    given, else the release's .sha256, else with zstd -t; with
#                                    retries (needs Homebrew's gh and zstd, and GH_TOKEN); never
#                                    from a run of a fork's pull request
#   macos_sdk.sh restore FILE        extract a saved SDK (needs Homebrew's zstd)
#   macos_sdk.sh run DEADLINE STEP...  run provision.sh STEPs; stop them at DEADLINE (seconds
#                                    since the epoch): exit status 0 if all done, 3 if stopped
#   macos_sdk.sh save FILE [final ID]  tar the SDK into FILE (final: the SDK ID, after a deep clean,
#                                    deep_clean, without the build
#                                    directories and the logs, as FILE, for the builds, without
#                                    the port archives, and as FILE-full.tar.zst (FILE without
#                                    .tar.zst), with them, so that port can update the unpacked
#                                    SDK; FILE.sha256 is the SHA-256 that a pin records, and
#                                    FILE-full.tar.zst.sha256 the one of the full archive)
#   macos_sdk.sh sources DIR         list the sources of the provisioned SDK (every active port:
#                                    tools/license/source-archive.sh collect -S, which only works
#                                    where the SDK was provisioned; -M /opt/osmesa:/opt/llvm, the
#                                    OSMesa and LLVM of osmesa-install; -P ~/provision-logs/from-sources,
#                                    the sources of the SDK that an update started from, when
#                                    there) into DIR/SOURCES.txt and
#                                    DIR/sources.tar.xz, published with the SDK archive; both
#                                    also go into the SDK, as
#                                    /opt/local/etc/natron-sdk-SOURCES.txt and
#                                    /opt/local/etc/natron-sdk-sources.tar.xz, which the DMG's
#                                    licence step reads (build-OSX-installer.sh, collect -P;
#                                    run it before save)
#   macos_sdk.sh steps               print the provision.sh steps of the SDK
set -euo pipefail

# release-ref.sh (only here: the jobs that check out this script alone, for the commands that
# don't read the pins nor take the flavour from the branch, don't need it nor Global/Macros.h)
release_ref() {
    # shellcheck source=../../tools/jenkins/release-ref.sh disable=SC1091
    . "$(cd "$(dirname "$0")/../.." && pwd)/tools/jenkins/release-ref.sh"
}
# the branch of this checkout (SDK_BRANCH, else natron_sdk_branch)
tree_branch() {
    if [ -n "${SDK_BRANCH:-}" ]; then
        [[ $SDK_BRANCH =~ ^RB-[0-9]+\.[0-9]+$ ]] || { echo "::error::macos_sdk.sh: SDK_BRANCH is a release branch, RB-X.Y, not $SDK_BRANCH" >&2; exit 2; }
        echo "$SDK_BRANCH"; return
    fi
    release_ref
    natron_sdk_branch "${GITHUB_BASE_REF:-${GITHUB_REF_NAME:-}}" "$(cd "$(dirname "$0")/../.." && pwd)" ||
        { echo "::error::macos_sdk.sh: no branch for the SDK pins (not a release branch or tag, and no version in Global/Macros.h): set SDK_BRANCH" >&2; exit 1; }
}
# the branch of the pins: SDK_BRANCH, else this checkout's, unless the flavour is another branch's
# (a qt6 SDK built on RB-2.6: the lines of RB-2.7, its first branch; a qt5 SDK on a newer branch:
# RB-2.6's)
branch() {
    local b
    b=$(tree_branch)
    if [ -z "${SDK_BRANCH:-}" ] && [ "$(release_ref; natron_sdk_flavour "$b")" != "$FLAVOUR" ]; then
        b=$(release_ref; natron_flavour_branch "$FLAVOUR")
    fi
    echo "$b"
}

# The flavour: qt5 (the only one before 2026-12-17, whose ids and pin lines keep their names) or
# qt6. Its suffix, -qt6, goes after "macos" in the platform field of the pin lines and in the SDK
# ids. The definition files that only one flavour uses are left out of the key of the other
# (key), so that a change of Qt 5's overlay ports doesn't make the Qt 6 SDKs stale, nor the
# reverse. Without SDK_FLAVOUR, the flavour of the branch (natron_sdk_flavour: qt5 on RB-2.6, qt6
# after it), so that the workflows that use the pinned SDK are the same files on every branch;
# the commands that don't depend on it take qt5 then, and need no release-ref.sh, as do the
# plug-in repositories' jobs, which check out this script with sdk_release.sh and
# tools/sdk-pins.txt only (no tools/jenkins/release-ref.sh) and build with the qt5 SDKs.
FLAVOUR=${SDK_FLAVOUR:-}
if [ -z "$FLAVOUR" ]; then
    case ${1:-} in
        select-xcode|check-runner|hide-homebrew|unhide-homebrew|download|restore|where) FLAVOUR=qt5 ;;
        *)
            if [ ! -f "$(cd "$(dirname "$0")/../.." && pwd)/tools/jenkins/release-ref.sh" ]; then
                FLAVOUR=qt5
            else
                fbranch=$(tree_branch)
                FLAVOUR=$(release_ref; natron_sdk_flavour "$fbranch") ||
                    { echo "::error::macos_sdk.sh: no SDK flavour for the branch $fbranch: set SDK_FLAVOUR" >&2; exit 1; }
            fi ;;
    esac
fi
case $FLAVOUR in
    qt5) FTAG='' OTHER_ONLY=(tools/MacPorts/python/py-pyside6) ;;
    qt6) FTAG=-qt6 OTHER_ONLY=(tools/MacPorts/aqua/qt5 tools/MacPorts/python/py-pyside2) ;;
    *) echo "::error::macos_sdk.sh: SDK_FLAVOUR is qt5 or qt6, not $FLAVOUR" >&2; exit 2 ;;
esac
export SDK_FLAVOUR=$FLAVOUR

# the SDK of ARCH is natron-sdk-macos[-qt6]-ARCH-<id>, <id> being <key>-<YYYYMMDD>-<run> (its
# definition key, the UTC date and the run that built it, macos_sdk.yml): an artifact of that
# run, and, once it is pinned on RB-2.6, assets of the macos-sdk release
ARTIFACT_PREFIX=natron-sdk-macos$FTAG-
# the release of the SDKs of RB-2.6, with the same names (+ .tar.zst)
RELEASE=macos-sdk
SDK_RELEASE=$(cd "$(dirname "$0")" && pwd)/sdk_release.sh
PATHS=(opt/local opt/osmesa opt/llvm opt/MacPorts-Natron "${HOME#/}/provision-logs")

# XCODE_APP and SDK_STEPS, part of the SDK's definition key (unlike the rest of this script): read
# only by the commands that use them, so that the plug-in repositories' jobs, which check out this
# script with sdk_release.sh and tools/sdk-pins.txt only, can run the others (pin, where, download,
# restore) without macos_sdk_definition.sh
definition() {
    # shellcheck source=macos_sdk_definition.sh disable=SC1091
    . "$(cd "$(dirname "$0")" && pwd)/macos_sdk_definition.sh"
}

# deep_clean: MacPorts' deep clean of the finished SDK, before its final save (save final), on
# the runner that provisioned it: the inactive ports (an update replaces images, and leaves the
# old ones inactive), the images in var/macports/software that belong to no installed port, the
# build directories (work directories), distfiles and incoming archives, and the ports trees of
# var/macports/sources that sources.conf no longer names. It keeps the registry, the images of
# the active ports (the -full archive needs them to deactivate or reinstall a port) and the
# ports trees of sources.conf (collect -S and the next update read them). du -sh before and after.
# Every failure returns at once (save then saves the SDK as it is, with a warning), and the image
# list is checked before anything is deleted.
MP=${MACPORTS_PREFIX:-/opt/local}
# image_name: the paths on stdin without the extension of an archive or of its signature (.rmd160,
# .sig: MacPorts keeps them next to the archive)
image_name() {
    sed -E -e 's/\.(rmd160|sig)$//' -e 's/\.(tbz2|tbz|tgz|tar|tar\.(gz|bz2|xz|lz4|lzma|zst)|txz|tlz4|tlzma|xar|zip|cpio|cpgz)$//'
}
# installed_images: the images of the installed ports (port location installed, without their
# extensions), one per installed port, else fail: an empty or short list would delete images
installed_images() {
    local list n
    list=$("$MP/bin/port" -q location installed | image_name) || { echo "::error::deep_clean: port location installed failed" >&2; return 1; }
    n=$("$MP/bin/port" -q installed | wc -l | tr -d ' ') || { echo "::error::deep_clean: port installed failed" >&2; return 1; }
    if [ -z "$list" ] || [ "$(wc -l <<< "$list" | tr -d ' ')" != "$n" ]; then
        echo "::error::deep_clean: port location installed gave $(grep -c . <<< "$list" || true) images for $n installed ports" >&2
        return 1
    fi
    printf '%s\n' "$list"
}
deep_clean() {
    local port=$MP/bin/port var=$MP/var/macports inactive keep f d host hosts
    sudo du -sh "$MP" "$var/software" "$var/build" "$var/distfiles" "$var/sources" 2> /dev/null || true
    installed_images > /dev/null || return 1
    inactive=$("$port" -q echo inactive) || { echo "::error::deep_clean: port echo inactive failed" >&2; return 1; }
    if [ -n "$inactive" ]; then
        echo "uninstalling the inactive ports: $(tr -s ' \n' ' ' <<< "$inactive")"
        # -f: an inactive image that other ports are registered against (the registry records a
        # dependency by name, which the active image of the same port satisfies), as step_update
        # does for py-numpy; every port that is still needed is active
        sudo "$port" -N -f uninstall inactive || { echo "::error::deep_clean: port uninstall inactive failed" >&2; return 1; }
    fi
    keep=$(installed_images) || return 1
    for d in "$var"/software/*/; do
        [ -d "$d" ] || continue
        for f in "$d"*; do
            [ -e "$f" ] || continue
            if ! grep -qxF "$(image_name <<< "$f")" <<< "$keep"; then
                echo "removing $f (no installed port has it)"
                sudo rm -rf "$f"
            fi
        done
        sudo rmdir "$d" 2> /dev/null || true
    done
    # (what "port clean --all installed" would remove, without reading every Portfile)
    sudo rm -rf "${var:?}"/build/* "${var:?}"/distfiles/* "${var:?}"/incoming/*
    # the ports trees of the sources that sources.conf no longer names (e.g. the rsync tree that the
    # MacPorts installer synced before ports_https_source switched to the https tarball); selfupdate
    # is MacPorts' own. (Not "awk | grep -q" in the test: under pipefail, grep -q's early exit
    # would fail it.)
    hosts=$(awk '!/^[[:space:]]*#/ && NF { print $1 }' "$MP/etc/macports/sources.conf" | sed -n 's|^[a-z]*://\([^/]*\)/.*|\1|p') ||
        { echo "::error::deep_clean: can't read sources.conf" >&2; return 1; }
    for d in "$var"/sources/*/; do
        [ -d "$d" ] || continue
        host=$(basename "$d")
        [ "$host" = selfupdate ] && continue
        if ! grep -qxF "$host" <<< "$hosts"; then
            echo "removing the ports tree $d (not in sources.conf)"
            sudo rm -rf "$d"
        fi
    done
    sudo du -sh "$MP" "$var/software" "$var/build" "$var/distfiles" "$var/sources" 2> /dev/null || true
}

cmd=${1:-}; shift || true
case $cmd in
branch)
    branch
    ;;
flavour)
    echo "$FLAVOUR"
    ;;
platform|prefix)
    arch=${1:-}
    case $arch in x86_64|arm64) ;; *) echo "$cmd: ARCH is x86_64 or arm64, not $arch" >&2; exit 2 ;; esac
    if [ "$cmd" = platform ]; then echo "macos$FTAG-$arch"; else echo "$ARTIFACT_PREFIX$arch-"; fi
    ;;
key)
    # The definition key of the SDK at COMMIT (default HEAD): the first 16 hex digits of the
    # sha256 of the git tree entries (mode, blob sha, path) of what defines it, and only that:
    # the overlay's ports (not its skills, maintainer notes, nor the Portfile.orig and
    # Portfile.patch that only track upstream), sync.sh and macports-env.sh, provision.sh,
    # check-minos.sh, macos-release.sh (the target and the osmesa-install commit), omp-probe.cpp
    # (the OpenMP check of the compiler step) and macos_sdk_definition.sh (XCODE_APP, the steps).
    # Not tools/sdk-pins.txt, this script, nor the Natron build (build-dmg.sh, the rest of
    # tools/jenkins). Nor the ports that only the other flavour installs (OTHER_ONLY): the qt5
    # key is the one that this computation gave before the flavours.
    root=$(cd "$(dirname "$0")/../.." && pwd)
    git -C "$root" ls-tree -r "${1:-HEAD}" -- tools/MacPorts tools/tart/provision.sh tools/tart/check-minos.sh \
            tools/jenkins/macos-release.sh tools/jenkins/omp-probe.cpp .github/workflows/macos_sdk_definition.sh |
        awk -F '\t' -v other="${OTHER_ONLY[*]}" '
            BEGIN { n = split(other, o, " ") }
            { for (i = 1; i <= n; i++) if (index($2, o[i] "/") == 1) next }
            $2 !~ "^tools/MacPorts/" ||
            $2 == "tools/MacPorts/sync.sh" || $2 == "tools/MacPorts/macports-env.sh" ||
            $2 !~ "^tools/MacPorts/skills/" && $2 !~ "^tools/MacPorts/[^/]+$" && $2 !~ "/Portfile[.](orig|patch)$"' |
        { if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi; } | cut -c1-16
    ;;
pin|check)
    # pin ARCH [any]: the SDK of ARCH that the line of this build's branch in tools/sdk-pins.txt
    # pins, "ID SHA256" (the SHA-256 of ID.tar.zst). Fails, with the way out, if there is none, or if it is stale: if its definition
    # key (in ID) is not the one of this commit (key); "any": not checked (the SDK that an update
    # starts from). check ARCH ID: fails if the SDK ID of ARCH is malformed or stale.
    arch=$1
    case $arch in x86_64|arm64) ;; *) echo "$cmd: ARCH is x86_64 or arm64, not $arch" >&2; exit 2 ;; esac
    root=$(cd "$(dirname "$0")/../.." && pwd)
    doc="https://natron.readthedocs.io/en/rb-2.6/maintainers/github-builds.html#the-macos-sdk"
    if [ "$cmd" = pin ]; then
        # (SDK_PINS: another pin file, for macos_sdk_test.sh). linux_sdk.sh parses the pins the
        # same way (a copy, so that the plug-in repositories check out one script here):
        # linux_sdk_test.sh compares the two.
        b=$(branch)
        p=macos$FTAG-$arch
        line=$(awk -v b="$b" -v p="$p" '$1 == b && $2 == p {print $3, $4}' "${SDK_PINS:-$root/tools/sdk-pins.txt}")
        if [ "$(grep -c . <<< "$line")" -gt 1 ]; then
            echo "::error::tools/sdk-pins.txt has more than one $b $p line: keep one ($doc)" >&2
            exit 1
        fi
        read -r id sum <<< "$line"
        if [ -z "${id:-}" ] || ! [[ ${sum:-} =~ ^[0-9a-f]{64}$ ]]; then
            echo "::error::tools/sdk-pins.txt pins no macOS $arch${FTAG:+ qt6} SDK for $b (a line \"$b $p <SDK id> <sha256>\"): run macos_sdk_build.yml (flavour $FLAVOUR) on this branch and commit the line it prints (a flavour's first SDK: mode scratch, or from_<arch>, an SDK of the macos-sdk release; the lines of a branch newer than RB-2.6: in a pull request on RB-2.6, $doc)" >&2
            exit 1
        fi
        what=pinned
    else
        id=${2:-} sum='' what=given
    fi
    [[ $id =~ ^$ARTIFACT_PREFIX$arch-([0-9a-f]{16})-[0-9]{8}-[0-9]+$ ]] || { echo "::error::$id is not a macOS $arch${FTAG:+ qt6} SDK id ($ARTIFACT_PREFIX$arch-<key>-<YYYYMMDD>-<run>)" >&2; exit 1; }
    if [ "${3:-}" != any ] && [ "${2:-}" != any ]; then
        key=$("$0" key)
        if [ "${BASH_REMATCH[1]}" != "$key" ]; then
            echo "::error::the $what macOS $arch${FTAG:+ qt6} SDK $id is stale: it was built from the SDK definition ${BASH_REMATCH[1]}, and this commit's is $key (tools/MacPorts, provision.sh, ... changed). Run macos_sdk_build.yml (flavour $FLAVOUR) on this branch (mode update) and commit the line it prints in tools/sdk-pins.txt ($doc)" >&2
            exit 1
        fi
    fi
    if [ "$cmd" = pin ]; then echo "$id $sum"; fi
    ;;
where)
    # Where the SDK ID is: "release" if the macos-sdk release has ID.tar.zst complete (its
    # .sha256, which sdk_release.sh upload adds last; not only ID-full.tar.zst or the sources),
    # else the run that built it (the last field of ID), which has it as the artifact ID.
    # (SDK_RELEASE_ASSETS: the "<date> <name>" lines of the assets, for macos_sdk_test.sh)
    # (-R: the repository of GH_REPO or GITHUB_REPOSITORY, else gh's, that of the checkout)
    id=$1
    repo=${GH_REPO:-${GITHUB_REPOSITORY:-}}
    if [ -n "${SDK_RELEASE_ASSETS:-}" ]; then
        list=$(cat "$SDK_RELEASE_ASSETS")
    elif ! list=$(gh release view "$RELEASE" ${repo:+-R "$repo"} --json assets --jq '.assets[] | "\(.createdAt) \(.name)"'); then
        # (then the artifact of the run, which expires after 30 days)
        echo "::warning::cannot read the $RELEASE release${repo:+ of $repo}: looking for the SDK $id as an artifact of its run" >&2
        list=
    fi
    if awk -v n="$id.tar.zst.sha256" '$2 == n {f = 1} END {exit !f}' <<< "$list"; then
        echo release
    else
        echo "${id##*-}"
    fi
    ;;
select-xcode)
    definition
    [ -d "$XCODE_APP" ] || { echo "::error::$XCODE_APP is not on this runner image: pick another Xcode in macos_sdk_definition.sh (XCODE_APP)"; ls -d /Applications/Xcode*.app; exit 1; }
    sudo xcode-select -s "$XCODE_APP/Contents/Developer"
    xcodebuild -version
    xcrun --sdk macosx --show-sdk-version
    ;;
check-runner)
    # The rule of macos_sdk_definition.sh: building for the previous macOS release is the
    # well-supported case, while SDKs, toolchains and MacPorts binary archives two releases ahead
    # are not. Only the release builds (macos_sdk.yml, macos_dmg.yml) check it; CI's macOS job,
    # which builds for its runner's macOS, doesn't.
    # shellcheck source=../../tools/jenkins/macos-release.sh disable=SC1091
    . "$(cd "$(dirname "$0")/../.." && pwd)/tools/jenkins/macos-release.sh"
    target=${DEPLOYMENT_TARGET:-$NATRON_MACOS_RELEASE_MIN}
    runner=${RUNNER_MACOS:-$(sw_vers -productVersion)}
    if [ -z "${XCODE_SDK_VERSION:-}" ] || [ -z "${XCODE_SDK_MIN:-}" ]; then
        settings=$(xcrun --sdk macosx --show-sdk-path)/SDKSettings.plist
    fi
    sdk_version=${XCODE_SDK_VERSION:-$(plutil -extract Version raw "$settings")}
    sdk_min=${XCODE_SDK_MIN:-$(plutil -extract SupportedTargets.macosx.MinimumDeploymentTarget raw "$settings")}
    # the macOS release after major M: 11..14 -> M+1, 15 -> 26 (the year-based numbers), then M+1
    next_release() { if [ "$1" = 15 ]; then echo 26; else echo $(($1 + 1)); fi; }
    # A.B <= C.D, numerically
    # (-s: equal versions such as 14 and 14.0 keep their order, instead of sorting as text)
    version_le() { [ "$(printf '%s\n%s\n' "$1" "$2" | sort -s -t. -k1,1n -k2,2n -k3,3n | head -1)" = "$1" ]; }
    # a version that isn't A[.B[.C]] (an unexpected sw_vers or plist value) fails the check,
    # instead of failing the comparisons below, which would let it pass
    for v in "target=$target" "runner=$runner" "SDK=$sdk_version" "SDK minimum=$sdk_min"; do
        [[ ${v#*=} =~ ^[0-9]+(\.[0-9]+){0,2}$ ]] ||
            { echo "::error::check-runner: cannot read the ${v%%=*} version: '${v#*=}'"; exit 1; }
    done
    max=$(next_release "${target%%.*}")
    fail=0
    if [ "${runner%%.*}" -gt "$max" ]; then
        echo "::error::this runner runs macOS $runner, more than one release above the deployment target $target (at most macOS $max): build on a runner of macOS ${target%%.*} or $max, or move NATRON_MACOS_RELEASE_MIN, the build runners and XCODE_APP together (macos_sdk_definition.sh)"
        fail=1
    fi
    if [ "${sdk_version%%.*}" -gt "$max" ]; then
        echo "::error::the selected Xcode has the macOS $sdk_version SDK, more than one release above the deployment target $target (at most macOS $max): pick another XCODE_APP in macos_sdk_definition.sh"
        fail=1
    fi
    if ! version_le "$target" "$sdk_version"; then
        echo "::error::the selected Xcode has the macOS $sdk_version SDK, older than the deployment target $target: pick another XCODE_APP in macos_sdk_definition.sh"
        fail=1
    fi
    if ! version_le "$sdk_min" "$target"; then
        echo "::error::the selected Xcode's macOS $sdk_version SDK targets macOS $sdk_min and later, not the deployment target $target: pick another XCODE_APP in macos_sdk_definition.sh"
        fail=1
    fi
    [ "$fail" = 0 ] || exit 1
    echo "macOS $runner runner, macOS $sdk_version SDK (targets $sdk_min and later), deployment target $target: OK"
    ;;
hide-homebrew)
    # Homebrew must be gone, not only off the PATH. On Intel Macs it lives in /usr/local, whose
    # include and lib directories the compilers and the linker search by default; /usr is
    # read-only (signed system volume), so its contents are moved. On arm64 it is /opt/homebrew
    # (and /usr/local has other tools of the runner image), which build systems may still find
    # (e.g. CMake's default prefixes): both are moved.
    hidden=$HOME/usr-local.homebrew
    if [ -d "$hidden" ]; then echo "already hidden"; exit 0; fi
    sudo mkdir "$hidden"
    sudo find /usr/local -mindepth 1 -maxdepth 1 -exec mv {} "$hidden/" \;
    [ -z "$(ls -A /usr/local)" ] || { echo "could not empty /usr/local:"; ls -A /usr/local; exit 1; }
    [ ! -e /opt/homebrew ] || sudo mv /opt/homebrew "$HOME/opt-homebrew.homebrew"
    ;;
unhide-homebrew)
    hidden=$HOME/usr-local.homebrew
    [ ! -e "$HOME/opt-homebrew.homebrew" ] || sudo mv "$HOME/opt-homebrew.homebrew" /opt/homebrew
    [ -d "$hidden" ] || exit 0
    sudo find "$hidden" -mindepth 1 -maxdepth 1 -exec mv {} /usr/local/ \;
    sudo rmdir "$hidden"
    ;;
download)
    # not actions/download-artifact: it once ended "successfully" after 71 MB of a 4.3 GB SDK
    # The archive is read once more, to check it: against SHA256 if given (the pin's), else
    # against the release's .sha256, or the artifact's FILE.sha256 (a full SDK), else (a state)
    # with zstd -t.
    name=$1 run=$2 dir=$3 sum=${4:-} file=${5:-natron-sdk.tar.zst}
    if [ "$run" = release ]; then
        "$SDK_RELEASE" download ${sum:+-s "$sum"} "$RELEASE" "$name.tar.zst" "$dir"
        mv "$dir/$name.tar.zst" "$dir/$file"
        ls -l "$dir"
        exit 0
    fi
    check() {
        if [ -z "$sum" ] && [ -f "$dir/$file.sha256" ]; then sum=$(cut -d' ' -f1 "$dir/$file.sha256"); fi
        if [ -n "$sum" ]; then
            # (not sha256sum -c on stdin: macOS's own sha256sum only checks the files it is given)
            actual=$({ if command -v shasum > /dev/null; then shasum -a 256; else sha256sum; fi; } < "$dir/$file" | cut -d' ' -f1)
            [ "$actual" = "$sum" ] || { echo "$dir/$file: SHA-256 $actual, not $sum" >&2; return 1; }
        else
            zstd -tq "$dir/$file"
        fi
    }
    for i in 1 2 3; do
        rm -rf "$dir"; mkdir -p "$dir"
        # only the artifacts of a run of this repository's own branches: a pull request from a fork
        # runs here too, with its own workflow files, and can make an artifact of any name
        # (fails closed: no download while the run can't be looked up; gh prints its error on stdout)
        if ! head=$(gh api "repos/$GITHUB_REPOSITORY/actions/runs/$run" --jq '.head_repository.full_name // "a deleted repository"'); then
            echo "cannot look up the run $run of $GITHUB_REPOSITORY: no download" >&2
            head=''
        elif [ "$head" != "$GITHUB_REPOSITORY" ]; then
            echo "::error::run $run is a run of $head, not of $GITHUB_REPOSITORY (a pull request from a fork): its artifact $name is not used" >&2
            exit 1
        fi
        if [ -n "$head" ] && gh run download "$run" -R "$GITHUB_REPOSITORY" -n "$name" -D "$dir" && check; then
            ls -l "$dir"
            exit 0
        fi
        echo "download of $name from run $run failed or is incomplete (attempt $i)"
        # (SDK_RETRY_SECONDS: for macos_sdk_test.sh)
        sleep "${SDK_RETRY_SECONDS:-30}"
    done
    # (the usual cause: the artifact has expired, and the SDK was never published)
    echo "::error::cannot download the artifact $name of run $run after 3 attempts. The SDK artifacts of macos_sdk.yml expire 30 days after their build (the sdk-state ones after 3 days); an SDK that no pin has published on the $RELEASE release is then gone: rebuild it with macos_sdk_build.yml, mode scratch, and pin the new SDK" >&2
    exit 1
    ;;
restore)
    file=$1
    ls -l "$file"
    # the macports user and group (MacPorts builds as them) are created by the MacPorts .pkg: install
    # it first (the version of provision.sh), then the saved /opt/local replaces its files (tar
    # restores the owners by name)
    if ! id macports > /dev/null 2>&1; then
        # provision.sh's step, with its checksum and signature checks (its log and marker are
        # replaced by the saved ones below)
        # (provision.sh reads the checkout at its tart path, ~/Documents/third_party/Natron)
        mkdir -p "$HOME/Documents/third_party"
        ln -sfn "$(cd "$(dirname "$0")/../.." && pwd)" "$HOME/Documents/third_party/Natron"
        "$HOME/Documents/third_party/Natron/tools/tart/provision.sh" macports
        id macports
    fi
    sudo rm -rf /opt/local /opt/osmesa /opt/llvm /opt/MacPorts-Natron "$HOME/provision-logs"
    # -p: keep the owners (macports) and modes
    zstd -dc "$file" | sudo tar -xpf - -C /
    rm -f "$file"
    # A stage's state has no distfiles (see save), but a port build stopped at the deadline keeps
    # its work directory, whose state file says that the distfiles were fetched: MacPorts would
    # then "extract" the missing distfile into nothing (bzip2 fails, tar doesn't) and fail at the
    # patch phase on every retry (libassuan in run 46020996105). Forget the fetch and checksum of
    # those builds, so that MacPorts fetches their distfiles again; the later phases stay done.
    # (tee rewrites the file in place: it stays owned by, and writable for, the macports user)
    states=/opt/local/var/macports/build
    if [ -d "$states" ]; then
        sudo find "$states" -maxdepth 3 -path '*/work/.macports.*.state' -print0 |
            while IFS= read -r -d '' f; do
                sudo grep -qE '^target: org\.macports\.(fetch|checksum)$' "$f" || continue
                # fetch.type git or hg (libvpx, ctl): the fetch is a clone into the work directory,
                # which the state has (and a second clone into it would fail)
                [ -z "$(sudo find "$(dirname "$f")" -mindepth 2 -maxdepth 2 \( -name .git -o -name .hg \))" ] || continue
                echo "resumed build, its distfiles will be fetched again: $f"
                kept=$(sudo grep -vE '^target: org\.macports\.(fetch|checksum)$' "$f")
                printf '%s\n' "$kept" | sudo tee "$f" > /dev/null
            done
    fi
    sudo chown -R "$(id -un)" "$HOME/provision-logs"
    cat /opt/local/etc/natron-sdk.txt 2> /dev/null || true
    df -h /
    ;;
run)
    deadline=$1; shift
    steps=$*
    # an update interrupted by the deadline of the previous stage is finished first
    if [ -f "$HOME/provision-logs/update.pending" ] && [[ " $steps " != *" update "* ]]; then steps="update $steps"; fi
    echo "provision.sh $steps, until $(date -r "$deadline" '+%F %T')"
    # (the step logs that this stage writes: newer than this mark)
    stage_mark=$(mktemp)
    # in its own process group (perl's setpgrp), to stop all of it at the deadline
    # shellcheck disable=SC2086 # one word per step
    BUNDLE_ONLY_REBUILD=1 SDK_FLAVOUR=$FLAVOUR perl -e 'setpgrp(0, 0); exec @ARGV' "$HOME/Documents/third_party/Natron/tools/tart/provision.sh" $steps &
    pid=$!
    stopped=0
    while kill -0 "$pid" 2> /dev/null; do
        if [ "$(date +%s)" -ge "$deadline" ]; then
            echo "::notice::time budget of this stage reached: stopping provision.sh, the next stage resumes it"
            stopped=1
            # port runs as root through sudo: signal the whole group as root, then whatever is left
            sudo kill -TERM -- "-$pid" 2> /dev/null || true
            sleep 30
            sudo kill -KILL -- "-$pid" 2> /dev/null || true
            sudo pkill -KILL -f '/opt/local/bin/port' 2> /dev/null || true
            sudo pkill -KILL -f '/opt/local/var/macports/build/' 2> /dev/null || true
            # the compilers that MacPorts' builds started (nothing else builds on this runner)
            sudo pkill -KILL -x 'g?make|ninja|clang(\+\+)?|ld' 2> /dev/null || true
            sleep 5
            echo "::group::Processes left running"
            ps -axo pid,pgid,user,command | tail -40
            echo "::endgroup::"
            break
        fi
        sleep 20
    done
    rc=0; wait "$pid" || rc=$?
    # the ports that this stage built from source, and the number of ports it installed, from the
    # step logs (MacPorts' "--->  Building <port>", "--->  Installing <port> @<version>"); a
    # failing step is shown by provision.sh ("== <step>: FAILED" and its last lines). In a
    # subshell that can't change the status (3: resumed by the next stage).
    (
        for log in "$HOME"/provision-logs/*.log; do
            [ "$log" -nt "$stage_mark" ] || continue
            built=$(sed -n 's/^--->  Building \([^ ]*\).*/\1/p' "$log" | sort -u | tr '\n' ' ')
            installed=$(sed -n 's/^--->  Installing \([^ ]*\) @.*/\1/p' "$log" | sort -u | wc -l | tr -d ' ')
            built=${built% }
            [ -n "$built" ] || [ "$installed" != 0 ] || continue
            echo "$(basename "$log" .log): built ${built:-none}; installed $installed ports"
        done
    ) || true
    rm -f "$stage_mark"
    if [ "$stopped" = 1 ]; then
        # the step that was running keeps no done marker: it is re-run (MacPorts resumes its build)
        exit 3
    fi
    exit "$rc"
    ;;
save)
    file=$1 final=${2:-} id=${3:-}
    excludes=(--exclude opt/local/var/macports/distfiles --exclude opt/local/var/macports/incoming)
    mkdir -p "$(dirname "$file")"
    du -sh /opt/local /opt/local/var/macports/software 2> /dev/null || true
    paths=(); for p in "${PATHS[@]}"; do [ ! -e "/$p" ] || paths+=("$p"); done
    if [ "$final" = final ]; then
        [ -n "$id" ] || { echo "save: final needs the SDK id" >&2; exit 2; }
        deep_clean || echo "::warning::deep_clean failed (above): the SDK is saved without it"
        excludes+=(--exclude 'opt/local/var/macports/build/*' --exclude 'opt/local/var/macports/logs/*')
        printf 'id %s\nflavour %s\ncommit %s\ndate %s\nrun %s/%s/actions/runs/%s\n' "$id" "$FLAVOUR" "${GITHUB_SHA:-}" "$(date -u '+%F %T')" \
            "${GITHUB_SERVER_URL:-}" "${GITHUB_REPOSITORY:-}" "${GITHUB_RUN_ID:-}" | sudo tee /opt/local/etc/natron-sdk.txt
        # the full SDK, for the next update (port needs the archives of the installed ports to
        # deactivate or reinstall them)
        full=${file%.tar.zst}-full.tar.zst
        sudo tar -cf - "${excludes[@]}" -C / "${paths[@]}" | zstd -T0 -3 -q -o "$full"
        (cd "$(dirname "$full")" && { if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi; } < "$(basename "$full")" |
            cut -d' ' -f1 > "$(basename "$full").sha256")
        # the SDK of the builds: they never run port install, upgrade or activate (the registry
        # stays, for port installed and port select)
        excludes+=(--exclude 'opt/local/var/macports/software/*')
    fi
    sudo tar -cf - "${excludes[@]}" -C / "${paths[@]}" | zstd -T0 -3 -q -o "$file"
    if [ "$final" = final ]; then
        (cd "$(dirname "$file")" && { if command -v sha256sum > /dev/null; then sha256sum; else shasum -a 256; fi; } < "$(basename "$file")" |
            cut -d' ' -f1 > "$(basename "$file").sha256")
        cat "$file.sha256"
    fi
    ls -l "$(dirname "$file")"
    df -h /
    ;;
sources)
    dir=$1
    root=$(cd "$(dirname "$0")/../.." && pwd)
    rm -rf "$dir"
    mkdir -p "$dir"
    # (the sources of the SDK that an update started from, for the ports that it left at their
    # version: macos_sdk.yml)
    prev=$HOME/provision-logs/from-sources
    if [ -f "$prev/SOURCES-MANIFEST.txt" ]; then set -- -P "$prev"; else set --; fi
    # (and OSMesa and LLVM, which osmesa-install built in /opt/osmesa and /opt/llvm: no port)
    if [ -d /opt/osmesa ]; then set -- "$@" -M /opt/osmesa:/opt/llvm; fi
    # (the flavour names the SDK in the manifest: macos-sdk-<arch>, or macos-qt6-sdk-<arch>)
    SDK_FLAVOUR=$FLAVOUR "$root/tools/license/source-archive.sh" collect -S "$@" -p macos -a "$(uname -m)" -n "$root" -o "$dir/sources" -s "$dir/SOURCES.txt"
    rm -rf "$prev"
    tar -C "$dir/sources" -cJf "$dir/sources.tar.xz" .
    rm -rf "$dir/sources"
    sudo cp "$dir/SOURCES.txt" /opt/local/etc/natron-sdk-SOURCES.txt
    sudo cp "$dir/sources.tar.xz" /opt/local/etc/natron-sdk-sources.tar.xz
    ls -l "$dir"
    ;;
steps)
    definition
    echo "$SDK_STEPS"
    ;;
*)
    sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2 ;;
esac
