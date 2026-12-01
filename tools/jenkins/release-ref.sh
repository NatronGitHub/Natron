# shellcheck shell=bash # sourced
# What the Natron branch or tag being built selects, for every platform: sourced by build-natron.sh
# and .github/workflows/natron_key_inputs.sh, so that the packages and the build key agree.
# A REF is a branch or tag name, as given to launchBuildMain.sh or by GitHub (RB-2.6,
# origin/RB-2.6, v2.6.0-rc1, tags/v2.6.0-rc1, refs/tags/v2.6.0-rc1).
# Tested by release-ref_test.sh.

# natron_ocio_configs_version REF: the OpenColorIO-Configs version (the Natron-v<version> tag of
# NatronGitHub/OpenColorIO-Configs) for REF: that of a version tag (v2.6.0-rc1: 2.6) or of a
# release branch (RB-2.6: 2.6), else 3.0. Tag builds take it from the tag on every platform, whatever
# the build type (#2180).
natron_ocio_configs_version() {
    local ref=${1#refs/}
    ref=${ref#tags/}
    if [[ $ref =~ ^v([0-9]+\.[0-9]+) ]] || [[ $ref =~ RB-([0-9]+\.[0-9]+) ]]; then
        echo "${BASH_REMATCH[1]}"
    else
        echo 3.0
    fi
}
