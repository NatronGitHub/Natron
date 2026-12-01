#!/bin/bash
# Unit test of release-ref.sh: run it after changing release-ref.sh
# (BASH_UNDER_TEST=/bin/bash runs it with another bash, e.g. macOS' bash 3.2).
set -euo pipefail

if [ -z "${RELEASE_REF_TEST_INNER:-}" ] && [ -n "${BASH_UNDER_TEST:-}" ]; then
    exec env RELEASE_REF_TEST_INNER=1 "$BASH_UNDER_TEST" "$0" "$@"
fi
# shellcheck source=release-ref.sh
. "$(cd "$(dirname "$0")" && pwd)/release-ref.sh"
failed=0

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1: expected '$2', got '$3'"
        failed=1
    fi
}

# the OpenColorIO-Configs version, as launchBuildMain.sh (NATRON_GIT_BRANCH) and
# natron_key_inputs.sh name the refs
for t in "tags/v2.6.0-rc1 2.6" "v2.6.0-rc1 2.6" "refs/tags/v2.6.0-beta2 2.6" "v2.6.0 2.6" \
    "v2.10.1-alpha.1 2.10" "RB-2.6 2.6" "origin/RB-2.6 2.6" "refs/heads/RB-2.7 2.7" \
    "RB-2.6-fix 2.6" "master 3.0" "release-packaging 3.0" "v-test 3.0" " 3.0"; do
    ref=${t% *}
    check "ocio $ref" "${t##* }" "$(natron_ocio_configs_version "$ref")"
done

[ "$failed" = 0 ] && echo "release-ref_test.sh: all tests passed" || echo "release-ref_test.sh: FAILED"
exit "$failed"
