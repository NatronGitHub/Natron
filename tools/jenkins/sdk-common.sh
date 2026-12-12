#!/bin/bash
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <http://www.natron.fr/>,
# Copyright (C) 2018-2027 The Natron developers
# Copyright (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

# The settings that the Linux SDK build (include/scripts/build-Linux-sdk.sh and its
# include/scripts/pkg/*.sh) shares with the Natron build scripts, which source this file through
# common.sh. Only what builds the SDK goes here: the Linux SDK image is rebuilt when this file
# changes (its hash, .github/workflows/linux_sdk_hash.sh), not when common.sh or
# compiler-common.sh change. Natron-build-only settings go into common.sh.
# shellcheck disable=SC2034 # (settings: the scripts that source this file use them)

# sdk-common.sh (through common.sh) is sourced multiple times across scripts, so it may already
# have set CWD
if [ -z "${CWD:-}" ]; then
    CWD="$(pwd)"
fi

# Set common paths used across scripts
if [ -z "${WORKSPACE+x}" ] && [ -z "${GEN_DOCKERFILE+x}" ]; then
    (>&2 echo "Error: 'WORKSPACE' env is not defined -- required for build")
    exit 1
fi
TMP_PATH="${WORKSPACE:-}/tmp"
SRC_PATH="${WORKSPACE:-}/src"
INC_PATH="$CWD/include"
# posix name for temporary directory
TMPDIR=${TMPDIR:-/tmp}
export TMPDIR

LANG="C"
export LANG
GSED="sed -b"
GSORT="sort"
TIMEOUT="timeout"
#WGET="wget --referer https://natron.fr/"

# tell curl to continue downloads, follow redirects and retry transient network errors (a DNS
# failure, a reset connection, an HTTP 5xx; --retry-all-errors needs curl 7.71: macOS 12, Rocky
# Linux 9 and MSYS2 have it)
curlopts="--location --continue-at - --retry 5 --retry-delay 10 --retry-all-errors"
CURL="curl $curlopts"

# Get OS
#
system="$(uname -s)"
case "$system" in
Linux)
    PKGOS=${PKGOS:-Linux}
    ;;
Msys|MSYS_NT-*|MINGW64_NT-*|MINGW32_NT-*|UCRT64_NT-*|CLANG64_NT-*|CLANGARM64_NT-*)
    # MSYS2: uname -s is "<MSYSTEM>_NT-<Windows version>"
    PKGOS=${PKGOS:-Windows}
    ;;
Darwin)
    PKGOS=${PKGOS:-OSX}
    ;;
*)
    (>&2 echo "$system not supported!")
    exit 1
    ;;
esac

# Figure out architecture: 32bit, 64bit or Universal
#
# Default build flags
# backward compat with BIT for older build systems
BITS=${BITS:-${BIT:-}}
SDK_VERSION=sdk

case "$PKGOS" in
Linux|OSX|Windows) ;;
*)
    (>&2 echo "Error: Unsupported build platform PKGOS=$PKGOS")
    exit 1
    ;;
esac

# Linux: the SDK prefix and the architecture (the other platforms: common.sh)
if [ "$PKGOS" = "Linux" ]; then
    if [ -z "${ARCH:-}" ]; then
        case $(uname -m) in
            i?86) ARCH=i686 ;;
            arm64) ARCH=aarch64 ;; # e.g. when generating a Dockerfile on macOS
            *) ARCH=$(uname -m) ;;
        esac
        export ARCH
    fi
    
    if [ "$ARCH" = "i686" ]; then
        BITS=32
    elif [ "$ARCH" = "x86_64" ] || [ "$ARCH" = "aarch64" ]; then
        BITS=64
    else
        (>&2 echo "Error: unsupported Linux architecture: $ARCH")
        exit 1
    fi
    SDK_HOME="/opt/Natron-$SDK_VERSION"
    # Path where GPL builds are stored
    CUSTOM_BUILDS_PATH="$SDK_HOME"

    # the compiler flags of the SDK's packages (and of the Natron build scripts that use BF)
    if [ "${COMPILE_TYPE:-}" = "debug" ]; then
        BF="-g"
    else
        BF="-O2"
    fi
    if [ "$BITS" = "32" ]; then
        BF="$BF -march=i686 -mtune=i686"
    elif [ "$BITS" = "64" ]; then
        BF="$BF -fPIC"
    fi
fi

# Repo settings
#
if [ -f repo.sh ]; then
    source repo.sh
elif [ -f local.sh ]; then
    source local.sh
else
    REPO_DEST=buildmaster@downloads.natron.fr:../www/downloads.natron.fr
    REPO_URL=http://downloads.natron.fr
fi

# Natron mirror of the SDK source tarballs (on SourceForge): build-Linux-sdk.sh only uses it when
# every other source of a package fails (see download_urls() there)
THIRD_PARTY_SRC_URL=https://sourceforge.net/projects/natron/files/Third_Party/Sources
THIRD_PARTY_BIN_URL=https://natrongithub.github.io/files/bin

# pip, and the setuptools, wheel and packaging (which wheel needs) of the SDK's Python
# (pkg/python3.sh) and of the Python bundled with Natron (build-{Linux,OSX,Windows}-installer.sh,
# bundle_python_packages in common.sh; Windows, with Python 3.12 or later, gets no setuptools and
# wheel), at fixed versions, so that a build doesn't depend on the day it was made, and checked
# against the sha256 of their PyPI wheels (pip --require-hashes: the requirement lines below). To
# update: versions that support Python 3.11 to 3.14, and the sha256 of their wheels on PyPI
# (https://pypi.org/pypi/<name>/<version>/json, "digests").
PYTHON_PIP_VERSION=26.3
PYTHON_PIP_WHEEL_SHA256=f3b60b20ffaadd4415ed7957212a38ac63fa4c5fa375bd0f4a797777940fad13
PYTHON_SETUPTOOLS_REQUIREMENTS=(
    "setuptools==84.2.1 --hash=sha256:ca140b45d5325a9478f880e351484f62fef15f336462e449ca0c03c873d589c2"
    "wheel==0.48.0 --hash=sha256:3217dcc807155e45db462d7ef2431f5ddda0d7273b700d05a67b271ceb1287ab"
)
PYTHON_PACKAGING_REQUIREMENT="packaging==26.4 --hash=sha256:81383611a09c1bc0b08b76e0fd5829d7c6824c65b27a6aee339da133f4233ea2"

# Threads
#
# Set build threads to 2 if not exists
if [ -z "${MKJOBS:-}" ]; then
    case "$system" in
    Linux)
        DEFAULT_MKJOBS=$(nproc)
        ;;
    Darwin)
        DEFAULT_MKJOBS=$(sysctl -n hw.ncpu)
        ;;
    *)
        DEFAULT_MKJOBS=2
        ;;
    esac
    MKJOBS=$DEFAULT_MKJOBS
fi


# Local variables:
# mode: shell-script
# sh-basic-offset: 4
# sh-indent-comment: t
# indent-tabs-mode: nil
# End:
