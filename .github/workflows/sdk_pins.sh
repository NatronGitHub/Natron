#!/bin/bash
# The SDK pins of tools/sdk-pins.txt, read the same way by linux_sdk.sh and macos_sdk.sh, which
# source this file (a checkout of either script, the plug-in repositories' sparse checkouts
# included, needs it too): the branch whose lines a build uses, the flavour, the line of a
# platform, and the checks of an SDK id and of its definition key. Before sourcing it, the script
# sets SDK_SCRIPT (its name, for the messages) and SDK_ROOT (the top of the checkout).
# Not run on its own.

# release-ref.sh (only here: the jobs that check out the scripts alone, for the commands that
# don't read the pins nor take the flavour from the branch, need neither it nor Global/Macros.h)
release_ref() {
    # shellcheck source=../../tools/jenkins/release-ref.sh disable=SC1091
    . "$SDK_ROOT/tools/jenkins/release-ref.sh"
}
# the branch of this checkout (SDK_BRANCH, else natron_sdk_branch)
tree_branch() {
    if [ -n "${SDK_BRANCH:-}" ]; then
        [[ $SDK_BRANCH =~ ^RB-[0-9]+\.[0-9]+$ ]] || { echo "::error::$SDK_SCRIPT: SDK_BRANCH is a release branch, RB-X.Y, not $SDK_BRANCH" >&2; exit 2; }
        echo "$SDK_BRANCH"; return
    fi
    release_ref
    natron_sdk_branch "${GITHUB_BASE_REF:-${GITHUB_REF_NAME:-}}" "$SDK_ROOT" ||
        { echo "::error::$SDK_SCRIPT: no branch for the SDK pins (not a release branch or tag, and no version in Global/Macros.h): set SDK_BRANCH" >&2; exit 1; }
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
# sdk_flavour CMD QT5_CMD...: set FLAVOUR (SDK_FLAVOUR, else qt5 for the commands QT5_CMD..., which
# don't depend on it, and for a checkout without release-ref.sh, else the flavour of the branch,
# natron_sdk_flavour: qt5 on RB-2.6, qt6 after it), FTAG (its suffix in the platform fields and the
# ids: none for qt5, -qt6), and export SDK_FLAVOUR
sdk_flavour() {
    local cmd=$1 c fbranch
    shift
    FLAVOUR=${SDK_FLAVOUR:-}
    if [ -z "$FLAVOUR" ]; then
        for c in "$@"; do [ "$cmd" != "$c" ] || FLAVOUR=qt5; done
    fi
    if [ -z "$FLAVOUR" ]; then
        if [ ! -f "$SDK_ROOT/tools/jenkins/release-ref.sh" ]; then
            FLAVOUR=qt5
        else
            fbranch=$(tree_branch)
            FLAVOUR=$(release_ref; natron_sdk_flavour "$fbranch") ||
                { echo "::error::$SDK_SCRIPT: no SDK flavour for the branch $fbranch: set SDK_FLAVOUR" >&2; exit 1; }
        fi
    fi
    # shellcheck disable=SC2034 # read by the script that sources this file
    case $FLAVOUR in
        qt5) FTAG='' ;;
        qt6) FTAG=-qt6 ;;
        *) echo "::error::$SDK_SCRIPT: SDK_FLAVOUR is qt5 or qt6, not $FLAVOUR" >&2; exit 2 ;;
    esac
    export SDK_FLAVOUR=$FLAVOUR
}
# sdk_pin_line BRANCH PLATFORM DOC: print "<id> <field>" of the line "BRANCH PLATFORM <id> <field>"
# of the pins (SDK_PINS, for the tests, else tools/sdk-pins.txt), nothing if there is none; fail
# if there are more
sdk_pin_line() {
    local line
    line=$(awk -v b="$1" -v p="$2" '$1 == b && $2 == p {print $3, $4}' "${SDK_PINS:-$SDK_ROOT/tools/sdk-pins.txt}")
    if [ "$(grep -c . <<< "$line")" -gt 1 ]; then
        echo "::error::tools/sdk-pins.txt has more than one $1 $2 line: keep one ($3)" >&2
        exit 1
    fi
    echo "$line"
}
# sdk_id_key PREFIX ARCH ID WHAT: print the definition key of the SDK ID of ARCH, whose ids start
# with PREFIX (natron-sdk-<platform>-); fail if it isn't one (WHAT: e.g. "macOS arm64 qt6")
sdk_id_key() {
    [[ $3 =~ ^$1$2-([0-9a-f]{16})-[0-9]{8}-[0-9]+$ ]] ||
        { echo "::error::$3 is not a $4 SDK id ($1$2-<key>-<YYYYMMDD>-<run>)" >&2; exit 1; }
    echo "${BASH_REMATCH[1]}"
}
# sdk_fresh HOW WHAT ID SDK_KEY KEY CHANGED RUN DOC: fail if the SDK ID (HOW: pinned or given;
# WHAT: as in sdk_id_key), built from the definition SDK_KEY, is stale: KEY is this commit's (what
# CHANGED; RUN: the workflow run that makes a fresh one)
sdk_fresh() {
    if [ "$4" != "$5" ]; then
        echo "::error::the $1 $2 SDK $3 is stale: it was built from the SDK definition $4, and this commit's is $5 ($6 changed). Run $7 and commit the line it prints in tools/sdk-pins.txt ($8)" >&2
        exit 1
    fi
}
