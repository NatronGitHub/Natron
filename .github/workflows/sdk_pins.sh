# shellcheck shell=bash
# The SDK pins of tools/sdk-pins.txt, the same for the Linux and the macOS SDKs: the branch whose
# lines a build uses, the default flavour, and the pin of one platform, checked. Sourced by
# linux_sdk.sh and macos_sdk.sh, only for the commands that need it: branch, pin and check, and,
# in a checkout that has tools/jenkins/release-ref.sh, every command that takes its flavour from
# the branch (no SDK_FLAVOUR). A sparse checkout that runs those lists it next to the script, the
# plug-in repositories' jobs that run pin included; the others (their macos_sdk.sh where,
# download, restore...) can leave it out.
# Not part of an SDK's definition key.
#
# The caller sets:
#   PINS_TOOL     its name, for the messages (linux_sdk.sh, macos_sdk.sh)
#   PINS_ROOT     the root of the checkout
#   FLAVOUR       qt5 or qt6 (sdk_branch, sdk_pin; sdk_tree_flavour sets it)
#   FTAG          the flavour's suffix in the platforms and ids: empty (qt5) or -qt6 (sdk_pin)
# and, for sdk_pin, the SDK's words and a function:
#   PINS_OS       Linux, macOS
#   PINS_SUM      what the last field of a pin line is: "image digest" (Linux), "sha256" (macOS)
#   PINS_SUM_DESC the same, spelled out for the error about it
#   PINS_DOC      the page that says how to pin an SDK
#   PINS_WORKFLOW the workflow that builds and pins one: "linux_sdk.yml"
#   PINS_FIRST    how to build a flavour's first SDK, if that needs saying ("" or "...; ")
#   PINS_MODE     how to run PINS_WORKFLOW for a stale pin, if that needs saying ("" or " (...)")
#   PINS_CHANGED  the definition files, for the stale error ("tools/MacPorts, provision.sh, ...")
#   sdk_key       prints the definition key of this commit's SDK of the flavour

# release-ref.sh (only here: the jobs that check out the SDK script alone, for the commands that
# don't read the pins nor take the flavour from the branch, need neither it nor Global/Macros.h)
sdk_release_ref() {
    # shellcheck source=../../tools/jenkins/release-ref.sh disable=SC1091
    . "$PINS_ROOT/tools/jenkins/release-ref.sh"
}

# the branch of this checkout (SDK_BRANCH, else natron_sdk_branch)
sdk_tree_branch() {
    if [ -n "${SDK_BRANCH:-}" ]; then
        [[ $SDK_BRANCH =~ ^RB-[0-9]+\.[0-9]+$ ]] || { echo "::error::$PINS_TOOL: SDK_BRANCH is a release branch, RB-X.Y, not $SDK_BRANCH" >&2; exit 2; }
        echo "$SDK_BRANCH"; return
    fi
    sdk_release_ref
    natron_sdk_branch "${GITHUB_BASE_REF:-${GITHUB_REF_NAME:-}}" "$PINS_ROOT" ||
        { echo "::error::$PINS_TOOL: no branch for the SDK pins (not a release branch or tag, and no version in Global/Macros.h): set SDK_BRANCH" >&2; exit 1; }
}

# the branch of the pins: SDK_BRANCH, else this checkout's, unless the flavour is another branch's
# (a qt6 SDK built on RB-2.6: the lines of RB-2.7, its first branch; a qt5 SDK on a newer branch:
# RB-2.6's)
sdk_branch() {
    local b
    b=$(sdk_tree_branch)
    if [ -z "${SDK_BRANCH:-}" ] && [ "$(sdk_release_ref; natron_sdk_flavour "$b")" != "$FLAVOUR" ]; then
        b=$(sdk_release_ref; natron_flavour_branch "$FLAVOUR")
    fi
    echo "$b"
}

# sdk_tree_flavour: set FLAVOUR to the flavour of the branch (natron_sdk_flavour: qt5 on RB-2.6,
# qt6 after it); only in a checkout that has release-ref.sh (the callers take qt5 without it: the
# plug-in repositories' sparse checkouts, which build with the qt5 SDKs)
sdk_tree_flavour() {
    local fbranch
    fbranch=$(sdk_tree_branch)
    FLAVOUR=$(sdk_release_ref; natron_sdk_flavour "$fbranch") ||
        { echo "::error::$PINS_TOOL: no SDK flavour for the branch $fbranch: set SDK_FLAVOUR" >&2; exit 1; }
}

# sdk_pin pin|check PLATFORM PREFIX [any|ID]: pin: print "ID SUM" of the SDK that the line
# "<branch> PLATFORM <id> <sum>" of tools/sdk-pins.txt (SDK_PINS: another pin file, for the
# tests) pins for this build's branch (sdk_branch; the other branches' and flavours' lines are
# ignored), SUM being 64 hex digits; fail, with the way out, if there is none or more than one,
# or if it is stale: if its definition key (in ID, PREFIX<key>-<YYYYMMDD>-<run>) is not this
# commit's (sdk_key); any: not checked (the SDK that an update starts from, or that the publish
# job archives). check: fail if ID is not an SDK id of PREFIX, or if it is stale.
sdk_pin() {
    local cmd=$1 p=$2 prefix=$3 arg=${4:-} b line id sum what key
    local arch=${p##*-}
    if [ "$cmd" = pin ]; then
        [ -z "$arg" ] || [ "$arg" = any ] || { echo "$PINS_TOOL pin: the second argument is any, not $arg" >&2; exit 2; }
        b=$(sdk_branch)
        line=$(awk -v b="$b" -v p="$p" '$1 == b && $2 == p {print $3, $4}' "${SDK_PINS:-$PINS_ROOT/tools/sdk-pins.txt}")
        if [ "$(grep -c . <<< "$line")" -gt 1 ]; then
            echo "::error::tools/sdk-pins.txt has more than one $b $p line: keep one ($PINS_DOC)" >&2
            exit 1
        fi
        read -r id sum <<< "$line"
        if [ -z "${id:-}" ]; then
            echo "::error::tools/sdk-pins.txt pins no $PINS_OS $arch${FTAG:+ qt6} SDK for $b (a line \"$b $p <SDK id> <$PINS_SUM>\"): run $PINS_WORKFLOW (flavour $FLAVOUR) on this branch and commit the line it prints (${PINS_FIRST}the lines of a branch newer than RB-2.6: in a pull request on RB-2.6, $PINS_DOC)" >&2
            exit 1
        fi
        [[ ${sum:-} =~ ^[0-9a-f]{64}$ ]] ||
            { echo "::error::the $b $p line of tools/sdk-pins.txt has no $PINS_SUM_DESC: ${sum:-none} ($PINS_DOC)" >&2; exit 1; }
        what=pinned
    else
        id=$arg sum='' what=given arg=''
    fi
    [[ $id =~ ^$prefix([0-9a-f]{16})-[0-9]{8}-[0-9]+$ ]] ||
        { echo "::error::$id is not a $PINS_OS $arch${FTAG:+ qt6} SDK id ($prefix<key>-<YYYYMMDD>-<run>)" >&2; exit 1; }
    if [ "$arg" != any ]; then
        key=$(sdk_key)
        if [ "${BASH_REMATCH[1]}" != "$key" ]; then
            echo "::error::the $what $PINS_OS $arch${FTAG:+ qt6} SDK $id is stale: it was built from the SDK definition ${BASH_REMATCH[1]}, and this commit's is $key ($PINS_CHANGED changed). Run $PINS_WORKFLOW (flavour $FLAVOUR) on this branch$PINS_MODE and commit the line it prints in tools/sdk-pins.txt ($PINS_DOC)" >&2
            exit 1
        fi
    fi
    if [ "$cmd" = pin ]; then echo "$id $sum"; fi
}
