# shellcheck shell=bash disable=SC2034 # (used by macos_sdk.sh, which sources it)
# What defines the macOS SDK on GitHub's runners, besides tools/MacPorts and the tools/tart and
# tools/jenkins files that macos_sdk.sh key lists: sourced by macos_sdk.sh, and part of the SDK's
# definition key. Any change here makes the pinned SDKs stale: rebuild them (macos_sdk_build.yml)
# and commit the pin lines in tools/sdk-pins.txt in the same pull request.

# The Xcode of the SDK and the DMG: one whose macOS SDK is at most one macOS release above the
# deployment target (NATRON_MACOS_RELEASE_MIN, 14.0), which is the well-supported case (Xcode 16.4,
# macOS 15.5 SDK); the runner (macOS 15) follows the same rule. Both move when the target moves.
# An update of an SDK keeps the ports built with the old Xcode: after changing it, run
# macos_sdk_build.yml with mode scratch.
XCODE_APP=/Applications/Xcode_16.4.app
# SDK steps of provision.sh on a runner: not disk, nobrew (Homebrew is hidden instead) and clt (the
# runner's Xcode is used: GitHub has no macOS 14 runner, and no Command Line Tools 15.3)
SDK_STEPS="macports macports_conf overlay sync pins osmesa compiler tools libs python_qt dmgtools rebuild_target fixups"
