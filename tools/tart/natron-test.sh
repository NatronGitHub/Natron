#!/bin/bash
# Run the Natron-Tests regression suite on a Natron DMG, in a clean, throw-away clone of the stock
# macOS 14 Sonoma image ($TEST_BASE_IMAGE, cirruslabs' "vanilla" image; macOS 14 is the oldest macOS
# that Natron 2.6 supports): no Xcode, no Command Line Tools, no MacPorts, no Homebrew, no Natron
# sources. Only the DMG's Natron.app and the Natron-Tests data are copied in. This checks that the
# DMG is self-contained. Run on the DMGs of each beta, rc and final release, once they are attached
# to the GitHub release of the tag and before it is announced.
#
#   natron-test.sh [options] NATRON.dmg
#     -o DIR      where to write the results (default: the DMG's directory)
#     -n DIR      Natron-Tests clone on the host, only a cache of its git objects (default:
#                 $NATRON_TESTS_SRC, cloned if missing): its working tree is never used
#     -r REF      Natron-Tests branch, tag or full commit sha to test, fetched from $NATRON_TESTS_URL
#                 (default: $NATRON_TESTS_REF, or master)
#     -k          keep the test VM afterwards (default: delete it)
#     -i IMAGE    image to clone (default: $TEST_BASE_IMAGE, see tart-common.sh)
#
# TEST=TestFoo or TESTCUSTOM=TestBar in the environment run a single test (see runTests.sh); the
# results are then named <dmg name>-partial-<test>-*, not as release assets.
# runTests.sh reports the known failures (Natron-Tests' integration/known_failures/common.txt, macos.txt, arm64.txt
# or x86_64.txt) as "KNOWN FAIL" and those that passed as "UNEXPECTED PASS" (the lists must then be
# updated, through a Natron-Tests pull request); natron-test.sh needs a Natron-Tests with these lists.
# Exit status: 0 if every test passed or is a known failure, 1 otherwise: a test failed that isn't
# a known failure, a known failure passed (UNEXPECTED PASS), or the suite did not run. A release gate.
# Results, as in the Natron release assets (tools/jenkins/runUnitTests.sh):
#   <dmg name>-tests.txt                  runTests.sh's result.txt (one "Test : PASS", "FAIL",
#                                         "KNOWN FAIL" or "UNEXPECTED PASS" line per test)
#   <dmg name>-unit_tests_failures.zip    the failed tests' outputs and references, in a
#                                         <dmg name>-unit_tests_failures/ directory
#   <dmg name>-tests.log                  runTests.sh's output
#   <dmg name>-tests-summary.txt          the counts of PASS, FAIL, KNOWN FAIL, UNEXPECTED PASS,
#                                         and the Natron-Tests commit tested
set -euo pipefail
. "$(dirname "$0")/tart-common.sh"
# shellcheck disable=SC2034 # read by tart-common.sh
VM_AGENT=0   # the vanilla image has no tart guest agent ("tart exec")

OUT=
KEEP=0
NATRON_TESTS_SRC=${NATRON_TESTS_SRC:-$THIRD_PARTY/Natron-Tests}
NATRON_TESTS_URL=${NATRON_TESTS_URL:-https://github.com/NatronGitHub/Natron-Tests.git}
NATRON_TESTS_REF=${NATRON_TESTS_REF:-master}
TEST_TIMEOUT=${TEST_TIMEOUT:-14400}   # seconds, for the whole suite
while getopts "o:n:r:ki:h" opt; do
    case $opt in
        o) OUT=$OPTARG ;;
        n) NATRON_TESTS_SRC=$OPTARG ;;
        r) NATRON_TESTS_REF=$OPTARG ;;
        k) KEEP=1 ;;
        i) TEST_BASE_IMAGE=$OPTARG ;;
        *) sed -n 2,32p "$0"; exit 1 ;;
    esac
done
shift $((OPTIND - 1))
[ $# = 1 ] && [ -f "$1" ] || { sed -n 2,32p "$0"; exit 1; }
DMG=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
NAME=$(basename "$DMG" .dmg)
OUT=${OUT:-$(dirname "$DMG")}
mkdir -p "$OUT"
# a partial run (TEST or TESTCUSTOM) must not produce files with the release asset names
if [ -n "${TEST:-}${TESTCUSTOM:-}" ]; then
    NAME="$NAME-partial-$(echo "${TEST:-}${TESTCUSTOM:-}" | tr -c 'A-Za-z0-9._\n-' _)"
fi
# never leave the results of an earlier run next to the DMG, even if this one is aborted
rm -f "$OUT/$NAME-tests.log" "$OUT/$NAME-tests.txt" "$OUT/$NAME-tests-summary.txt" "$OUT/$NAME-unit_tests_failures.zip"

# The test data, exported on the host (the guest has no git without the Command Line Tools): the
# commit of $NATRON_TESTS_REF on $NATRON_TESTS_URL, as CI tests with Natron-Tests master, never the
# working tree of the host's clone, which may be behind or have local changes (the references and
# known-failures lists must be those of the branch). Fetched into a ref of our own, so the clone's
# branches and remote-tracking refs are not touched.
if [ ! -d "$NATRON_TESTS_SRC/.git" ]; then
    log "cloning $NATRON_TESTS_URL into $NATRON_TESTS_SRC"
    git clone --depth 1 "$NATRON_TESTS_URL" "$NATRON_TESTS_SRC"
fi
NT_REF=refs/natron-test/fetched
# (a shallow clone, as made here, stays shallow; a full one is not made shallow)
depth=
[ "$(git -C "$NATRON_TESTS_SRC" rev-parse --is-shallow-repository)" = false ] || depth=--depth=1
[ -n "$NATRON_TESTS_REF" ] || die "-r: empty Natron-Tests ref"
# a branch, else a tag, else a full commit sha (GitHub serves a fetch by sha), as CI's natron_tests_ref
for r in "refs/heads/$NATRON_TESTS_REF" "refs/tags/$NATRON_TESTS_REF" "$NATRON_TESTS_REF" ""; do
    [ -n "$r" ] || die "could not fetch $NATRON_TESTS_REF (branch, tag or full commit sha) of $NATRON_TESTS_URL"
    git -C "$NATRON_TESTS_SRC" fetch -q $depth "$NATRON_TESTS_URL" "+$r:$NT_REF" 2> /dev/null && break
done
NT_COMMIT="$(git -C "$NATRON_TESTS_SRC" log -1 --format='%H %cs %s' "$NT_REF")"
log "Natron-Tests: $NT_COMMIT ($NATRON_TESTS_REF of $NATRON_TESTS_URL)"
NT=$(mktemp -d "$TART_RUN/natron-tests.XXXXXX")
rm_export() { rm -rf "$NT"; }
trap rm_export EXIT   # replaced below
git -C "$NATRON_TESTS_SRC" archive "$NT_REF" | tar -x -C "$NT"
[ -f "$NT/integration/known_failures/common.txt" ] ||
    die "Natron-Tests $NATRON_TESTS_REF has no integration/known_failures/common.txt: use a Natron-Tests with the integration/ and parity/ layout"
# runTests.sh downloads two example projects from SourceForge, which is sometimes flaky:
# fetch them on the host, once, into the clone (untracked files there, kept as a cache), and copy
# them into the export's integration/ (runTests.sh uses them when they are valid zips)
"$(dirname "$0")/../utils/fetch_natron_examples.sh" "$NATRON_TESTS_SRC" Natron_2.3.12_Spaceship.zip Natron_2.3.12_BayMax.zip ||
    die "could not download the example projects from SourceForge"
cp "$NATRON_TESTS_SRC/Natron_2.3.12_Spaceship.zip" "$NATRON_TESTS_SRC/Natron_2.3.12_BayMax.zip" "$NT/integration/"

tart_lock
trap 'rm_export; tart_unlock' EXIT   # replaced by cleanup once the clone exists
VM=natron-test-$(date +%Y%m%d-%H%M%S)-$$
cleanup() {
    # no tart guest agent: shut down through ssh, if the VM got an address (vm_addr would
    # otherwise search for one for up to 25 minutes)
    if vm_running "$VM" && [ -s "$(vm_addr_cache "$VM")" ]; then
        vm_ssh "$VM" 'sudo /sbin/shutdown -h now' > /dev/null 2>&1 || true
        for _ in $(seq 30); do vm_running "$VM" || break; sleep 5; done
    fi
    if vm_running "$VM"; then vm_stop "$VM" || true; else rm -f "$(vm_addr_cache "$VM")"; fi
    if [ "$KEEP" = 0 ]; then tart delete "$VM" || log "Warning: could not delete $VM"; else log "kept VM $VM"; fi
    rm_export
    tart_unlock
}
log "cloning $TEST_BASE_IMAGE into $VM"
tart clone "$TEST_BASE_IMAGE" "$VM"
trap cleanup EXIT
vm_configure "$VM"
vm_start "$VM"

# cirruslabs' vanilla images install the Command Line Tools (since 2025-01): remove them. Then
# check that the clone is bare, which also catches a wrong image (e.g. the base image, with Homebrew).
log "checking that $VM has no developer tools, Homebrew or MacPorts"
vm_ssh "$VM" 'set -e
    if [ -e /Library/Developer/CommandLineTools ]; then
        echo "removing the Command Line Tools"
        sudo rm -rf /Library/Developer/CommandLineTools /var/db/xcode_select_link
        for p in $(pkgutil --pkgs | grep "^com\.apple\.pkg\.CLTools_"); do sudo pkgutil --forget "$p" > /dev/null 2>&1 || true; done
    fi
    bad=
    ! d=$(xcode-select -p 2> /dev/null) || bad="$bad developer-tools($d)"
    for f in /opt/homebrew /usr/local/bin/brew /opt/local /Library/Frameworks/Python.framework; do [ ! -e "$f" ] || bad="$bad $f"; done
    sw_vers
    [ -z "$bad" ] || { echo "not a bare macOS:$bad" >&2; exit 1; }' ||
    die "$VM is not a bare macOS: use the vanilla image (TEST_BASE_IMAGE, -i)"

# an x86_64 DMG runs under Rosetta, which a stock macOS installs on demand (softwareupdate uses the
# system proxy settings, not ALL_PROXY: set to the guest's SOCKS proxy for the install)
case $NAME in *x86_64*)
    log "installing Rosetta in $VM"
    vm_ssh "$VM" "set -e; hp=${GUEST_PROXY#*://}
        services=\$(networksetup -listallnetworkservices | tail -n +2 | grep -v '^\*')
        while read -r s; do sudo networksetup -setsocksfirewallproxy \"\$s\" \"\${hp%:*}\" \"\${hp##*:}\"; done <<< \"\$services\"
        st=0; sudo softwareupdate --install-rosetta --agree-to-license || st=\$?
        while read -r s; do sudo networksetup -setsocksfirewallproxystate \"\$s\" off; done <<< \"\$services\"
        [ \$st = 0 ] && arch -x86_64 /usr/bin/true" || die "could not install Rosetta in $VM"
    ;;
esac

log "copying $(basename "$DMG"), run-natron-tests.sh and Natron-Tests into $VM"
vm_rsync "$VM" "$DMG" natron.dmg
vm_rsync "$VM" "$(dirname "$0")/run-natron-tests.sh" run-natron-tests.sh
vm_rsync "$VM" "$NT/" Natron-Tests/ --delete
# the blender OpenColorIO config of the tests, which Natron.app doesn't bundle: from the tag archive
# of this checkout's OpenColorIO-Configs version (run-natron-tests.sh, in the VM, is not in a checkout)
ocio_tmp=$(mktemp -d "${TMPDIR:-/tmp}/natron-test-ocio.XXXXXX")
# shellcheck source=../jenkins/release-ref.sh
. "$(dirname "$0")/../jenkins/release-ref.sh"
"$(dirname "$0")/../../.github/workflows/download_test_data.sh" ocio \
    "$(natron_ocio_configs_version "" "$(dirname "$0")/../..")" "$ocio_tmp/OpenColorIO-Configs" ||
    die "could not download OpenColorIO-Configs"
vm_rsync "$VM" "$ocio_tmp/OpenColorIO-Configs/blender/" OpenColorIO-Configs/blender/ --delete
rm -rf "$ocio_tmp"

log "running Natron-Tests in $VM (TEST=${TEST:-all})"
status=0
# (printf %q: the remote shell parses the command line again)
vm_ssh "$VM" "rm -rf results && env ALL_PROXY=$GUEST_PROXY OCIO_CONFIGS_SRC=OpenColorIO-Configs TEST_TIMEOUT=$TEST_TIMEOUT ${TEST:+TEST=$(printf %q "$TEST")} ${TESTCUSTOM:+TESTCUSTOM=$(printf %q "$TESTCUSTOM")} \
    /bin/bash run-natron-tests.sh natron.dmg Natron-Tests results $(printf %q "$NAME")" || status=$?

log "copying the results to $OUT"
vm_rsync_back "$VM" results/ "$OUT/" || { log "Error: no results"; status=1; }
# the Natron-Tests commit that was tested, with the counts
[ ! -f "$OUT/$NAME-tests-summary.txt" ] || echo "Natron-Tests: $NT_COMMIT" >> "$OUT/$NAME-tests-summary.txt"
exit "$status"
