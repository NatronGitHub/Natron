#!/bin/bash
# Helpers of macos_dmg.yml and macos_sdk.yml: the macOS MacPorts SDK of the DMG of one
# architecture (x86_64 or arm64), on GitHub's macOS 15 runners (macos-15-intel, macos-15). The SDK
# is made by tools/tart/provision.sh (the steps of the arm64 tart SDK image, minus disk, nobrew and
# clt), with BUNDLE_ONLY_REBUILD=1; it is saved as a zstd tarball of /opt/local, /opt/osmesa,
# /opt/llvm, /opt/MacPorts-Natron and ~/provision-logs: the artifact natron-sdk-macos-ARCH-<key>
# of the run that built it, and, for the SDKs of RB-2.6, natron-sdk-macos-ARCH-<key>.tar.zst on
# the macos-sdk release (published by macos_dmg.yml, kept by the retention rule of sdk_release.sh).
#
#   macos_sdk.sh find ARCH KEY MODE  print "name run_id what" of the SDK of ARCH to start from
#                                    (what: reuse, update or scratch; run_id: "release" for the
#                                    macos-sdk release; see below)
#   macos_sdk.sh select-xcode        select the Xcode that builds the SDK and the DMG ($XCODE_APP)
#   macos_sdk.sh hide-homebrew       move the runner's Homebrew (/usr/local, /opt/homebrew) out of the way
#   macos_sdk.sh unhide-homebrew     put it back (its zstd and git are used to save the SDK)
#   macos_sdk.sh download NAME RUN DIR   download the SDK or state artifact NAME of run RUN (or the
#                                    asset NAME.tar.zst of the macos-sdk release, RUN "release")
#                                    into DIR/natron-sdk.tar.zst, checked with zstd -t, with
#                                    retries (needs Homebrew's gh and zstd, and GH_TOKEN)
#   macos_sdk.sh restore FILE        extract a saved SDK (needs Homebrew's zstd)
#   macos_sdk.sh run DEADLINE STEP...  run provision.sh STEPs; stop them at DEADLINE (seconds
#                                    since the epoch): exit status 0 if all done, 3 if stopped
#   macos_sdk.sh save FILE [final]   tar the SDK into FILE (final: without the build directories
#                                    and the logs; the MacPorts registry and the port archives
#                                    are kept, so that port works on the unpacked SDK)
#   macos_sdk.sh sources DIR         list the sources of the provisioned SDK (every active port:
#                                    tools/license/source-archive.sh collect -S, which only works
#                                    where the SDK was provisioned) into DIR/SOURCES.txt and
#                                    DIR/sources.tar.xz, published with the SDK archive; the
#                                    SOURCES.txt also goes into the SDK, as
#                                    /opt/local/etc/natron-sdk-SOURCES.txt (run it before save)
#   macos_sdk.sh steps               print the provision.sh steps of the SDK
set -euo pipefail

# the SDK artifact of ARCH is natron-sdk-macos-ARCH-<key> (macos_sdk.yml)
ARTIFACT_PREFIX=natron-sdk-macos-
# the release of the SDKs of RB-2.6, with the same names (+ .tar.zst)
RELEASE=macos-sdk
SDK_RELEASE=$(cd "$(dirname "$0")" && pwd)/sdk_release.sh
# The Xcode of the SDK and the DMG: one whose macOS SDK is at most one macOS release above the
# deployment target (NATRON_MACOS_RELEASE_MIN, 14.0), which is the well-supported case (Xcode 16.4,
# macOS 15.5 SDK); the runner (macOS 15) follows the same rule. Both move when the target moves.
# It is part of the SDK key, but an update of an SDK keeps the ports built with the old Xcode:
# after changing it, run macos_arm64.yml and macos_x86_64.yml with sdk=scratch.
XCODE_APP=/Applications/Xcode_16.4.app
# SDK steps of provision.sh on a runner: not disk, nobrew (Homebrew is hidden instead) and clt (the
# runner's Xcode is used: GitHub has no macOS 14 runner, and no Command Line Tools 15.3)
SDK_STEPS="macports macports_conf overlay sync pins osmesa compiler tools libs python_qt dmgtools rebuild_target fixups"
# reuse an SDK of the same definition only if it is less than this old: older ones are updated, so
# that the SDK in use is refreshed (the artifacts expire after 90 days)
REUSE_MAX_DAYS=30
# find: the branches whose SDK may be updated when there is none of this branch or of the default
# branch (besides those of the pull requests into the default branch); "sdk: scratch" resets an
# SDK that came from one of them
FALLBACK_BRANCHES="RB-2.6 RB-2.7"
PATHS=(opt/local opt/osmesa opt/llvm opt/MacPorts-Natron "${HOME#/}/provision-logs")

cmd=${1:-}; shift || true
case $cmd in
find)
    # The SDKs of ARCH on the macos-sdk release (those of RB-2.6, the default branch), then the
    # SDK artifacts of the earlier runs of this run's workflow (macos_x86_64.yml or
    # macos_arm64.yml; not expired, only those of its 40 newest runs): one of the same KEY (same
    # tools/MacPorts, provision.sh, ...) if it is recent enough, from the release first, else the
    # newest one of this branch or of the default branch, or else of a branch of FALLBACK_BRANCHES
    # or of a pull request into the default branch that is open or merged, which is updated
    # (MODE reuse or update: much faster than from scratch; an update neither downgrades nor
    # removes ports, so never from an arbitrary feature branch); none for MODE scratch, which
    # also resets an SDK that an update can't clean.
    arch=$1 key=$2 mode=$3
    case $arch in x86_64|arm64) ;; *) echo "find: ARCH is x86_64 or arm64, not $arch" >&2; exit 2 ;; esac
    prefix=$ARTIFACT_PREFIX$arch-
    [ "$mode" != scratch ] || { echo "- - scratch"; exit 0; }
    : "${GITHUB_REPOSITORY:?}" "${GITHUB_REF_NAME:?}" "${DEFAULT_BRANCH:?}" "${GITHUB_RUN_ID:?}"
    gh_retry() { local _; for _ in 1 2 3; do gh "$@" && return 0; sleep 20; done; return 1; }
    # the workflow of this run (macos_sdk.yml is called by it)
    workflow=$(gh_retry api "repos/$GITHUB_REPOSITORY/actions/runs/$GITHUB_RUN_ID" --jq .workflow_id)
    list=$(gh_retry api "repos/$GITHUB_REPOSITORY/actions/workflows/$workflow/runs?per_page=40" --jq '.workflow_runs[].id' |
        while read -r id; do
            [ "$id" != "$GITHUB_RUN_ID" ] || continue
            gh_retry api "repos/$GITHUB_REPOSITORY/actions/runs/$id/artifacts?per_page=100" --jq \
                ".artifacts[] | select((.name | startswith(\"$prefix\")) and (.expired | not)) |
                 \"\(.created_at) \(.name) \(.workflow_run.id) \(.workflow_run.head_branch)\""
        done | sort -r)
    echo "SDK artifacts found:" >&2; echo "${list:-(none)}" >&2
    # "<date> <name> release <default branch>", newest first
    released=$("$SDK_RELEASE" find "$RELEASE" "$prefix" | awk -v d="$DEFAULT_BRANCH" '{print $1, $2, "release", d}')
    echo "SDKs on the $RELEASE release:" >&2; echo "${released:-(none)}" >&2
    # (runs on Linux: GNU date)
    cutoff=$(date -u -d "$REUSE_MAX_DAYS days ago" +%Y-%m-%dT%H:%M:%SZ)
    if [ "$mode" = reuse ]; then
        hit=$(printf '%s\n%s\n' "$released" "$list" | awk -v n="$prefix$key" -v c="$cutoff" '$2 == n && $1 >= c {print $2, $3; exit}')
        [ -z "$hit" ] || { echo "$hit reuse"; exit 0; }
    fi
    base=$(printf '%s\n%s\n' "$released" "$list" | sort -r | awk -v b="$GITHUB_REF_NAME" -v d="$DEFAULT_BRANCH" '$4 == b || $4 == d {print $2, $3; exit}')
    if [ -z "$base" ]; then
        # the branches of the pull requests into the default branch: open, or merged (the 100
        # most recently updated closed ones), e.g. #2048's macos-arm64-github-dmg, whose SDK is
        # the first one of RB-2.6
        # (if GitHub can't list them: only FALLBACK_BRANCHES)
        # (only branches of this repository, not those of forks: a fork's master isn't ours)
        prs=$( { gh_retry api "repos/$GITHUB_REPOSITORY/pulls?base=$DEFAULT_BRANCH&state=open&per_page=100" \
                --jq ".[] | select(.head.repo.full_name == \"$GITHUB_REPOSITORY\") | .head.ref" &&
            gh_retry api "repos/$GITHUB_REPOSITORY/pulls?base=$DEFAULT_BRANCH&state=closed&sort=updated&direction=desc&per_page=100" \
                --jq ".[] | select(.merged_at != null and .head.repo.full_name == \"$GITHUB_REPOSITORY\") | .head.ref"; } ||
            echo "could not list the pull requests" >&2)
        allowed=$(printf '%s\n%s\n' "$FALLBACK_BRANCHES" "$prs" | tr ' ' '\n' | { grep . || true; } | LC_ALL=C sort -u | tr '\n' ' ')
        base=$(printf '%s\n%s\n' "$released" "$list" | sort -r | awk -v a="$allowed" '
            BEGIN { n = split(a, l, " "); for (i = 1; i <= n; i++) ok[l[i]] = 1 }
            NF >= 4 && ($4 in ok) {print $2, $3, $4; exit}')
        if [ -n "$base" ]; then
            echo "no SDK of $GITHUB_REF_NAME or $DEFAULT_BRANCH: updating the newest one of ${base##* } (a fallback branch, or of a pull request into $DEFAULT_BRANCH)" >&2
            base=${base% *}
        fi
    fi
    if [ -n "$base" ]; then echo "$base update"; else echo "- - scratch"; fi
    ;;
select-xcode)
    [ -d "$XCODE_APP" ] || { echo "::error::$XCODE_APP is not on this runner image: pick another Xcode in macos_sdk.sh (XCODE_APP)"; ls -d /Applications/Xcode*.app; exit 1; }
    sudo xcode-select -s "$XCODE_APP/Contents/Developer"
    xcodebuild -version
    xcrun --sdk macosx --show-sdk-version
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
    name=$1 run=$2 dir=$3
    if [ "$run" = release ]; then
        "$SDK_RELEASE" download "$RELEASE" "$name.tar.zst" "$dir"
        mv "$dir/$name.tar.zst" "$dir/natron-sdk.tar.zst"
        zstd -tq "$dir/natron-sdk.tar.zst"
        ls -l "$dir"
        exit 0
    fi
    for i in 1 2 3; do
        rm -rf "$dir"; mkdir -p "$dir"
        if gh run download "$run" -R "$GITHUB_REPOSITORY" -n "$name" -D "$dir" && zstd -tq "$dir/natron-sdk.tar.zst"; then
            ls -l "$dir"
            exit 0
        fi
        echo "download of $name from run $run failed or is incomplete (attempt $i)"
        sleep 30
    done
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
    # in its own process group (perl's setpgrp), to stop all of it at the deadline
    # shellcheck disable=SC2086 # one word per step
    BUNDLE_ONLY_REBUILD=1 perl -e 'setpgrp(0, 0); exec @ARGV' "$HOME/Documents/third_party/Natron/tools/tart/provision.sh" $steps &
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
            ps -axo pid,pgid,user,command | tail -40   # what is left running
            break
        fi
        sleep 20
    done
    rc=0; wait "$pid" || rc=$?
    if [ "$stopped" = 1 ]; then
        # the step that was running keeps no done marker: it is re-run (MacPorts resumes its build)
        exit 3
    fi
    exit "$rc"
    ;;
save)
    file=$1 final=${2:-}
    excludes=(--exclude opt/local/var/macports/distfiles --exclude opt/local/var/macports/incoming)
    if [ "$final" = final ]; then
        excludes+=(--exclude 'opt/local/var/macports/build/*' --exclude 'opt/local/var/macports/logs/*')
        printf 'key %s\ncommit %s\ndate %s\nrun %s/%s/actions/runs/%s\n' "${SDK_KEY_SHORT:-}" "${GITHUB_SHA:-}" "$(date -u '+%F %T')" \
            "${GITHUB_SERVER_URL:-}" "${GITHUB_REPOSITORY:-}" "${GITHUB_RUN_ID:-}" | sudo tee /opt/local/etc/natron-sdk.txt
    fi
    mkdir -p "$(dirname "$file")"
    du -sh /opt/local 2> /dev/null || true
    paths=(); for p in "${PATHS[@]}"; do [ ! -e "/$p" ] || paths+=("$p"); done
    sudo tar -cf - "${excludes[@]}" -C / "${paths[@]}" | zstd -T0 -3 -q -o "$file"
    ls -l "$file"
    df -h /
    ;;
sources)
    dir=$1
    root=$(cd "$(dirname "$0")/../.." && pwd)
    rm -rf "$dir"
    mkdir -p "$dir"
    "$root/tools/license/source-archive.sh" collect -S -p macos -a "$(uname -m)" -n "$root" -o "$dir/sources" -s "$dir/SOURCES.txt"
    tar -C "$dir/sources" -cJf "$dir/sources.tar.xz" .
    rm -rf "$dir/sources"
    sudo cp "$dir/SOURCES.txt" /opt/local/etc/natron-sdk-SOURCES.txt
    ls -l "$dir"
    ;;
steps)
    echo "$SDK_STEPS"
    ;;
*)
    sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2 ;;
esac
