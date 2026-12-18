#!/bin/sh
# Set up a rockylinux/rockylinux:9 container for the Natron Linux SDK archive
# (natron-sdk-linux-<arch>-<id>.tar.zst on the linux-sdk release, #2156), the SDK_HOME of the
# Rocky Linux 9 SDK image (tools/docker/natron-sdk-rockylinux) that tools/sdk-pins.txt pins: installs the system packages that
# the image has (natron-sdk-rpms.txt, "<name> <name>-<version>-<release>.<arch>" lines: the
# Rocky 9 toolchain, gcc-toolset, the -devel packages), as root, in the container: the versions
# of the image if dnf still has them all, else the current ones, with a warning. This route is
# rolling (the container and its packages move): a job that must be pinned (to skip an
# unchanged weekly) uses the pinned image, ghcr.io/natrongithub/natron-sdk-rockylinux9@sha256:<digest>.
# The archive is unpacked at its own path, /opt/Natron-sdk (its pkg-config files, Qt and Python
# have that prefix built in), e.g. mounted there. Then ". /opt/Natron-sdk/natron-sdk-env.sh"
# sets the environment of the image (PATH with the gcc-toolset and the SDK, PKG_CONFIG_PATH,
# LD_LIBRARY_PATH, ...), and the build runs under "scl enable gcc-toolset-14 --", as in CI.
# linux_sdk.yml copies this script into the archive (its publish job).
#
#   /opt/Natron-sdk/natron-sdk-setup.sh
set -eu
sdk=$(cd "$(dirname "$0")" && pwd)
dnf -y install dnf-plugins-core epel-release
dnf config-manager --set-enabled crb
if ! awk '{print $2}' "$sdk/natron-sdk-rpms.txt" | xargs dnf -y install; then
    echo "Warning: dnf doesn't have all the package versions of the SDK image any more: installing the current ones" >&2
    awk '{print $1}' "$sdk/natron-sdk-rpms.txt" | xargs dnf -y install
fi
dnf -y clean all
# the shiboken2 generator's libclang looks for clang's builtin headers in
# $LLVM_INSTALL_DIR/lib/clang (tools/jenkins/include/scripts/build-Linux-sdk.sh)
LLVM_INSTALL_DIR=$(sed -n "s/^export LLVM_INSTALL_DIR='\(.*\)'$/\1/p" "$sdk/natron-sdk-env.sh")
if [ -n "$LLVM_INSTALL_DIR" ] && [ -d "$LLVM_INSTALL_DIR/lib" ]; then
    ln -sfn /usr/lib/clang "$LLVM_INSTALL_DIR/lib/clang"
fi
