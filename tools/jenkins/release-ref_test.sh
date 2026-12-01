#!/bin/bash
# Unit test of release-ref.sh (the OpenColorIO-Configs version and the release tag of a ref): run
# it after changing release-ref.sh (BASH_UNDER_TEST=/bin/bash runs it with another bash, e.g.
# macOS' bash 3.2).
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

# the release tags: "VERSION STATUS NUMBER", or "none" (not a release tag)
release() { natron_release_tag "$1" || echo none; }
check "release v2.6.0-rc1" "2.6.0-rc1 RC 1" "$(release v2.6.0-rc1)"
check "release tags/v2.6.0-RC12" "2.6.0-RC12 RC 12" "$(release tags/v2.6.0-RC12)"
check "release refs/tags/v2.6.0-alpha3" "2.6.0-alpha3 ALPHA 3" "$(release refs/tags/v2.6.0-alpha3)"
check "release v2.6.0-beta.2" "2.6.0-beta.2 BETA 2" "$(release v2.6.0-beta.2)"
check "release v2.6.0" "2.6.0 STABLE 1" "$(release v2.6.0)"
check "release v2.10.11-rc2" "2.10.11-rc2 RC 2" "$(release v2.10.11-rc2)"
for ref in RB-2.6 master v2.6 v2.6.0-rc v2.6.0-rc1-test v2.6.0-gamma1 2.6.0-rc1 Natron-2.6.0-rc1 ""; do
    check "release $ref" none "$(release "$ref")"
done

[ "$failed" = 0 ] && echo "release-ref_test.sh: all tests passed" || echo "release-ref_test.sh: FAILED"
exit "$failed"
