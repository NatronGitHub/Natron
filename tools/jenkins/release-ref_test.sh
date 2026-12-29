#!/bin/bash
# Unit test of release-ref.sh (the version of a source tree, and the OpenColorIO-Configs version,
# the branch of the SDK pins and the release tag of a ref): run it after changing release-ref.sh (BASH_UNDER_TEST=/bin/bash
# runs it with another bash, e.g. macOS' bash 3.2).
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
# natron_key_inputs.sh name the refs, without a source tree
# (2.6 uses the revised configs, tag Natron-v2.6_r2, and 2.7 the same as 2.6)
for t in "tags/v2.6.0-rc1 2.6_r2" "v2.6.0-rc1 2.6_r2" "refs/tags/v2.6.0-beta2 2.6_r2" "v2.6.0 2.6_r2" \
    "v2.10.1-alpha.1 2.10" "RB-2.6 2.6_r2" "origin/RB-2.6 2.6_r2" "refs/heads/RB-2.7 2.6_r2" \
    "v2.7.0-beta1 2.6_r2" "RB-2.8 2.8" \
    "RB-2.6-fix 2.6_r2" "master 3.0" "release-packaging 3.0" "v-test 3.0" " 3.0"; do
    ref=${t% *}
    check "ocio $ref" "${t##* }" "$(natron_ocio_configs_version "$ref")"
done

# the version of a source tree (Global/Macros.h, as CMakeLists.txt reads it), or "none"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/release-ref_test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
# make_tree DIR MAJOR MINOR: a Global/Macros.h of version MAJOR.MINOR (the RB-2.6 layout: one set of
# macros per maintained version, then those of the branch)
make_tree() {
    mkdir -p "$1/Global"
    printf '%s\n' '#define NATRON_VERSION_MAJOR_30 3' '#define NATRON_VERSION_MINOR_30 0' \
        "#define NATRON_VERSION_MAJOR_$2$3 $2" "#define NATRON_VERSION_MINOR_$2$3 $3" \
        "#define NATRON_VERSION_MAJOR NATRON_VERSION_MAJOR_$2$3" \
        "#define NATRON_VERSION_MINOR NATRON_VERSION_MINOR_$2$3" > "$1/Global/Macros.h"
}
make_tree "$tmp/t26" 2 6
make_tree "$tmp/t27" 2 7
make_tree "$tmp/t210" 2 10
mkdir -p "$tmp/broken/Global"
echo '#define NATRON_VERSION_MAJOR 2' > "$tmp/broken/Global/Macros.h"
treev() { natron_tree_version "$1" || echo none; }
check "tree 2.6" 2.6 "$(treev "$tmp/t26")"
check "tree 2.10" 2.10 "$(treev "$tmp/t210")"
check "tree without Macros.h" none "$(treev "$tmp/none")"
check "tree with a broken Macros.h" none "$(treev "$tmp/broken")"
# this checkout's own tree, as natron_key_inputs.sh and build-natron.sh read it
top=$(cd "$(dirname "$0")/../.." && pwd)
v=$(treev "$top")
[[ ! $v =~ ^[0-9]+\.[0-9]+$ ]] || v=ok
check "tree of this checkout" ok "$v"

# a branch that is neither a release branch nor a version tag (a pull request branch): the
# version of its tree, the one of the branch it was made from; 3.0 only when the tree has none
for t in "feature-x t26 2.6_r2" "feature-x t27 2.6_r2" "master t210 2.10" "origin/fix-1 t26 2.6_r2" "feature-x none 3.0" \
    "feature-x broken 3.0"; do
    read -r ref dir want <<< "$t"
    check "ocio $ref (tree $dir)" "$want" "$(natron_ocio_configs_version "$ref" "$tmp/$dir" 2> /dev/null)"
done
# a tree without a version says so on stderr (stdout is only the version)
err=$(natron_ocio_configs_version feature-x "$tmp/broken" 2>&1 > /dev/null)
check "ocio feature-x (tree broken) warns" "release-ref.sh: no version in $tmp/broken/Global/Macros.h: OpenColorIO-Configs 3.0" "$err"
check "ocio feature-x (tree t26) is silent" "" "$(natron_ocio_configs_version feature-x "$tmp/t26" 2>&1 > /dev/null)"
# tags and release branches: the version of the ref, whatever the tree says
for t in "v2.6.0-rc1 t210 2.6_r2" "tags/v2.6.0 t210 2.6_r2" "RB-2.7 t210 2.6_r2" "RB-2.8 t26 2.8" "origin/RB-2.6 t210 2.6_r2"; do
    read -r ref dir want <<< "$t"
    check "ocio $ref (tree $dir)" "$want" "$(natron_ocio_configs_version "$ref" "$tmp/$dir")"
done

# the branch of the SDK pins: of a version tag or a release branch, else of the tree; none without
sdkb() { natron_sdk_branch "$@" || echo none; }
for t in "v2.6.0-rc1 t210 RB-2.6" "refs/tags/v2.6.0 t210 RB-2.6" "RB-2.7 t26 RB-2.7" "refs/heads/RB-2.6 t210 RB-2.6" \
    "origin/RB-2.6 t210 RB-2.6" "gh-readonly-queue/RB-2.7/pr-1234-0123abcd t26 RB-2.7" \
    "refs/heads/gh-readonly-queue/RB-2.6/pr-5-ff t210 RB-2.6" "RB-2.6-fix t210 RB-2.10" "feature-x t26 RB-2.6" "v-test t26 RB-2.6" "feature-x none none" \
    "feature-x broken none"; do
    read -r ref dir want <<< "$t"
    check "sdk branch $ref (tree $dir)" "$want" "$(sdkb "$ref" "$tmp/$dir")"
done
check "sdk branch feature-x (no tree)" none "$(sdkb feature-x)"
check "sdk branch of this checkout" "RB-$(treev "$top")" "$(sdkb feature-x "$top")"

# the SDK flavour of a release branch: qt5 up to RB-2.6, qt6 after; none for anything else
sdkf() { natron_sdk_flavour "$@" || echo none; }
for t in "RB-2.6 qt5" "RB-2.5 qt5" "RB-1.9 qt5" "RB-2.7 qt6" "RB-2.10 qt6" "RB-3.0 qt6" "RB-2.6-fix none" "v2.6.0 none" "master none"; do
    read -r b want <<< "$t"
    check "sdk flavour $b" "$want" "$(sdkf "$b")"
done
check "sdk flavour (empty)" none "$(sdkf "")"
# the pins branch of each flavour (qt5: the last qt5 branch; qt6: the first qt6 one), the inverse of natron_sdk_flavour on it
for t in "qt5 RB-2.6" "qt6 RB-2.7" "qt7 none"; do
    read -r f want <<< "$t"
    check "flavour branch $f" "$want" "$(natron_flavour_branch "$f" || echo none)"
    [ "$want" = none ] || check "flavour of the flavour branch $f" "$f" "$(natron_sdk_flavour "$want")"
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
