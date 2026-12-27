# shellcheck shell=bash disable=SC2034 # sourced; the variables are used by the sourcing scripts
# macOS release settings (sourced by tools/jenkins/common.sh and the tools/tart scripts): the
# single place to change when the oldest supported macOS changes.
#
# Maintainer decisions: 2026-11-18, Natron 2.6 for macOS runs on macOS 14 (Sonoma) or later;
# 2026-11-21, macOS 14 is the distribution baseline: every Mach-O file of the DMG has minos 14.0,
# and the DMG loads only system libraries that macOS 14 has (tools/tart/check-system-libs.sh); the
# GitHub-built arm64 DMG was tested once on a clean macOS 14 (tools/tart/natron-test.sh, #2047),
# to repeat after a change of the SDK or of this target. The release DMGs are built
# on GitHub's macOS 15 runners (.github/workflows/macos_dmg.yml: a build runner is at most one
# macOS release above the target, with Xcode 16.4); the tart SDK image (macOS 14, the Command Line
# Tools with the macOS 14 SDK, no Xcode) is a maintainer tool, not part of the release path (#2047).
#
# Changing the target also means: a new BASE_IMAGE and CLT_VERSION below, rebuilding the SDK image
# (tools/tart/natron-sdk.sh create), the build runners of macos_arm64.yml, macos_x86_64.yml and
# macos_sdk_build.yml and XCODE_APP in .github/workflows/macos_sdk_definition.sh (then rebuild the
# SDKs with macos_sdk_build.yml, mode scratch, and pin them), and the system
# requirements in the User Guide.

# Oldest macOS the release runs on: MACOSX_DEPLOYMENT_TARGET of release builds (NATRON_MACOS_MIN,
# see common.sh), macosx_deployment_target in MacPorts, and the default target of check-minos.sh.
NATRON_MACOS_RELEASE_MIN=14.0
# Command Line Tools installed in the SDK image (tools/tart/provision.sh, step_clt): 15.3 has the
# macOS 14.4 SDK (and 13.3) and Apple clang 15.0.0.
NATRON_MACOS_CLT_VERSION=15.3
# tart base image of the SDK image and of the clean test VMs (tools/tart), pinned by digest so that
# a release SDK image is reproducible: the image used on 2026-11-21 (macOS 14.8.7). To try the
# newest one, override it: BASE_IMAGE=ghcr.io/cirruslabs/macos-sonoma-base:latest; to move the
# pin, put the new digest here (tart pull prints it; tart list shows it).
NATRON_MACOS_BASE_IMAGE=ghcr.io/cirruslabs/macos-sonoma-base@sha256:e2ebdfc4d354b336fe00d729c11a8136a019b8046f41cc183a2fe51b85d18f49
# osmesa-install commit that builds OSMesa and LLVM in the SDK of the GitHub macOS DMG workflows
# (.github/workflows/macos_sdk.yml), so that this SDK doesn't change with osmesa-install
# master; the tart VMs use the host's osmesa-install checkout (tools/tart/tart-common.sh). An SDK
# update rebuilds OSMesa and LLVM when they are not the Mesa/LLVM versions of provision.sh
# (osmesa_version, osmesa_llvm_version) or were not built by this commit (osmesa_ok, #2050).
NATRON_OSMESA_INSTALL_COMMIT=0d71274b26e4834226decd532fa7b3e0fef2f206
# The osmesa-install release of that commit (its tag's commit), whose macOS archives the SDK
# installs instead of building OSMesa and LLVM (provision.sh osmesa_from_archive; the Windows osmesa
# package takes the same release's archives, tools/MINGW-packages/mingw-w64-osmesa), and their
# SHA-256 (the release's SHA256SUMS), for NATRON_MACOS_RELEASE_MIN's macOS (macos14). Move all three
# together.
NATRON_OSMESA_INSTALL_TAG=osmesa-mesa-25.0.7-llvm-19.1.7-r3
NATRON_OSMESA_ARCHIVE_SHA256_ARM64=c7aecf7b672f5260cd30d387ac1927f9974bdc21e45b8c3173d6dd49ed922572
NATRON_OSMESA_ARCHIVE_SHA256_X86_64=32639b76e5084cfdf3714b2a7dcc31936525fd3531e05a1309c838b9c6c0dccd
