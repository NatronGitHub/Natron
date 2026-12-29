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

# see https://stackoverflow.com/a/24067243
function version_gt() { test "$(printf '%s\n' "$@" | $GSORT -V | head -n 1)" != "$1"; }

# The time limit, in seconds, of each process (NATRON_VALGRIND_SHARDS) of the Linux x86_64 package script's
# (build-Linux-installer.sh) unit tests under valgrind (run_with_backtrace): the suite, without
# NATRON_VALGRIND_GTEST_FILTER's tests, took 40 minutes on a GitHub x86_64 runner on 2026-12-20 (1411 tests), and
# 6041 s (1786 tests) on 2026-12-29 on an 8-core x86_64 host, in the Rocky 9 SDK image of 2026-12-22, as one process.
# In two shards, they took 4054 s on a 4-core host and 3163 s on an 8-core host on 2026-12-29; on the GitHub runner on
# 2026-12-30 (run 52641562580), the first took 4883 s, 3178 s of them in one test that valgrind's default scheduler
# starved (see NATRON_VALGRIND's --fair-sched=yes). The package job allows 345 minutes (linux_packages.yml) for the
# shards and its other steps (about 72 minutes): two shards of that first one's length take about 235 minutes, and two
# shards at their limits (with run_with_backtrace's 4 minutes past it) about 320
NATRON_VALGRIND_TIME_LIMIT=7200

# The number of processes (gtest shards, run one after the other) of the Linux x86_64 package script's unit tests under
# valgrind, each within NATRON_VALGRIND_TIME_LIMIT: memcheck's memory grows with the tests that one process runs; for
# the whole suite, one process reached 11.2 GB after 85 % of its tests on 2026-12-29 (the package job's runner has
# 16 GB), and the two shards peaked at 8.5 and 8.1 GB
NATRON_VALGRIND_SHARDS=2

# The Tests that the Linux x86_64 package script (build-Linux-installer.sh) doesn't run
# under valgrind, where each shard of the suite must fit in NATRON_VALGRIND_TIME_LIMIT; all of them run without valgrind in CI
# (ci.yml) and in the package runs on the other platforms:
# - DeepGraphRender.VeryDeepChain (a 5000-node graph) takes 7 minutes without valgrind and more than
#   the whole limit with it; VeryDeepMaskChainLayers and VeryDeepChainOfDisabledNodes(NeedingOpenGL) (long chains too)
#   take 20 s without valgrind and 440 s and 400 s with it;
# - NodeGroup.DeactivateGroupInputDoesNotDeadlockWithRenderThread (2000 deactivate/activate cycles
#   against a render thread) took from 48 to 743 s with it, depending on how valgrind schedules the threads;
# - OperationCost.* load and save projects and create nodes several times each, on two sizes: under
#   valgrind, one load of its 50-filter project takes 10 s.
NATRON_VALGRIND_GTEST_FILTER="-DeepGraphRender.VeryDeepChain:DeepGraphRender.VeryDeepMaskChainLayers:DeepGraphRender.VeryDeepChainOfDisabledNodes:DeepGraphRender.VeryDeepChainOfDisabledNodesNeedingOpenGL:NodeGroup.DeactivateGroupInputDoesNotDeadlockWithRenderThread:OperationCost.*"

# run_with_backtrace LIMIT COMMAND [ARGS...]: runs the command with a time limit of LIMIT seconds;
# if it is still running at the limit, the backtraces of all the threads of its programs are printed
# first (#2137, #2179), then it is stopped, and the function returns 124 (the old "timeout -s
# KILL" returned 137). Linux, macOS and Windows: see run-with-backtrace.sh. RUN_WITH_BACKTRACE, its
# path, is what Natron-Tests' runTests.sh runs each render and custom test with.
RUN_WITH_BACKTRACE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/run-with-backtrace.sh"
# shellcheck source=run-with-backtrace.sh
source "$RUN_WITH_BACKTRACE"

# The paths, the platform (PKGOS), the Linux SDK prefix and architecture, the pinned pip versions,
# MKJOBS: the settings that the Linux SDK build shares with these scripts
# shellcheck source=sdk-common.sh
source "$(dirname "${BASH_SOURCE[0]}")/sdk-common.sh"

# The valgrind command of the Linux x86_64 package script (build-Linux-installer.sh),
# run with NATRON_VALGRIND_ENV:
# - no error limit (by default memcheck stops reporting after 10,000,000 errors, or 1,000 different
#   ones, so that an error repeated in a loop hides all the later ones), and exit status 99 if any
#   error remains outside the suppressions, which fails the job (valgrind_status explains it);
# - each error printed with its suppression and 40 frames, so that an exact one can be added to
#   include/natron/valgrind.supp;
# - the fair scheduler: valgrind runs one thread at a time, and by default it passes the turn
#   through a pipe, which the thread that gives it up (by a yield, or at the end of its time slice)
#   can take back at once. On the GitHub runner, the loop of a race test then kept it for most of
#   the time, so that the other thread, which the test waits for, barely ran
#   (OfxParamReadAsOne.LinkedValueSetByAnotherThread and .AnimationKeyedByAnotherThread: 113 and
#   148 of their 200 writes in 60 s; ProjectAutoSave.CallbackDuringPyPlugInfos: not done after
#   600 s; OfxMultiThreadSuite.ImagesAreReleasedOnAnotherThread: the image not taken in 10 s;
#   ReadWriteDecoderChoice.PluginReadOnAnotherThreadWhileTheMainThreadReplacesIt: 3178 s), while
#   on another host they took seconds. --fair-sched=yes gives the turn to the threads in the order they asked for it
#   (https://valgrind.org/docs/manual/manual-core.html#manual-core.pthreads_perf_sched), in every
#   test; those race tests also sleep briefly under valgrind (NatronTest::runningOnValgrind()),
#   which gives the turn with either scheduler. On the 615 tests that came before
#   CallbackDuringPyPlugInfos in that run, it took 1 % longer.
# QT_ENABLE_REGEXP_JIT=0: the PCRE2 JIT of QRegularExpression generates code that valgrind can't
# follow (frames "???" with no object) and that reads 16 bytes at a time past the end of the string;
# without it, PCRE2's interpreter gives the same matches, and valgrind checks them.
NATRON_VALGRIND=(valgrind --tool=memcheck --fair-sched=yes --error-limit=no --error-exitcode=99 --num-callers=40 --gen-suppressions=all --suppressions="$INC_PATH/natron/valgrind.supp")
NATRON_VALGRIND_ENV=(QT_ENABLE_REGEXP_JIT=0)

# valgrind_status STATUS: prints why a NATRON_VALGRIND run failed, returns STATUS
valgrind_status() {
    if [ "$1" = 99 ]; then
        echo "*** valgrind found memory errors (each one is printed above with its suppression): fix them, or add an exact suppression to tools/jenkins/include/natron/valgrind.supp, only for an error that its header allows"
    elif [ "$1" = 137 ]; then
        echo "*** valgrind was killed (SIGKILL), most likely by the kernel's out-of-memory killer: memcheck's memory grows with the tests that one process runs, so raise NATRON_VALGRIND_SHARDS (common.sh)"
    fi
    return "$1"
}

# valgrind_tests TESTS: runs the Tests binary TESTS under NATRON_VALGRIND, without
# NATRON_VALGRIND_GTEST_FILTER's tests, in NATRON_VALGRIND_SHARDS gtest shards run one after the
# other, each within NATRON_VALGRIND_TIME_LIMIT; every shard runs, and the function returns the
# status of the first shard that failed (each failure explained by valgrind_status)
valgrind_tests() {
    local shard shard_status status=0
    for (( shard = 0; shard < NATRON_VALGRIND_SHARDS; shard++ )); do
        echo "*** Tests under valgrind: shard $(( shard + 1 )) of $NATRON_VALGRIND_SHARDS"
        shard_status=0
        run_with_backtrace "$NATRON_VALGRIND_TIME_LIMIT" env "${NATRON_VALGRIND_ENV[@]}" PYTHONDONTWRITEBYTECODE=1 GTEST_FILTER="$NATRON_VALGRIND_GTEST_FILTER" GTEST_TOTAL_SHARDS="$NATRON_VALGRIND_SHARDS" GTEST_SHARD_INDEX="$shard" QT_QPA_PLATFORM=offscreen "${NATRON_VALGRIND[@]}" "$1" || shard_status=$?
        if [ "$shard_status" != 0 ]; then
            valgrind_status "$shard_status" || true
            [ "$status" != 0 ] || status=$shard_status
        fi
    done
    return "$status"
}

# macOS and Windows: the SDK prefix and the architecture (Linux: sdk-common.sh)
if [ "$PKGOS" = "OSX" ]; then
    macosx=$(uname -r | sed 's|\([0-9][0-9]*\)\.[0-9][0-9]*\.[0-9][0-9]*|\1|')
    case "$macosx" in
        [1-8])
            BITS=32
            ARCH=i386
           ;;
        9|10)
            BITS=Universal
            ARCH=Universal
            ;;
        *)
            BITS=64
            ARCH=$(uname -m)
            ;;
    esac;
    # Deployment target. Release builds set NATRON_MACOS_MIN to the oldest macOS supported by the
    # release (NATRON_MACOS_RELEASE_MIN in macos-release.sh, 14.0; tools/tart/provision.sh sets it):
    # the MacPorts libraries that are bundled must be built for it too (macosx_deployment_target
    # in macports.conf, see INSTALL_MACOS.md), and launchBuildMain.sh checks the DMG with
    # check-minos.sh. Otherwise (development builds), build for this Mac's macOS, so that the
    # plug-ins, which refuse to bundle a library newer than the target (OFX_DEPLOY_STRICT_MINOS),
    # can bundle MacPorts' ordinary binary archives. An explicit MACOSX_DEPLOYMENT_TARGET wins.
    # shellcheck source=macos-release.sh
    . "$(dirname "${BASH_SOURCE[0]}")/macos-release.sh"
    if [ -z "${MACOSX_DEPLOYMENT_TARGET:-}" ]; then
        if [ -n "${NATRON_MACOS_MIN:-}" ]; then
            MACOSX_DEPLOYMENT_TARGET=$NATRON_MACOS_MIN
        else
            MACOSX_DEPLOYMENT_TARGET=$(sw_vers -productVersion)
            case "$MACOSX_DEPLOYMENT_TARGET" in
                10.*) MACOSX_DEPLOYMENT_TARGET=$(echo "$MACOSX_DEPLOYMENT_TARGET" | cut -d. -f-2) ;;
                *) MACOSX_DEPLOYMENT_TARGET=$(echo "$MACOSX_DEPLOYMENT_TARGET" | cut -d. -f1).0 ;;
            esac
        fi
    fi
    export MACOSX_DEPLOYMENT_TARGET
    MACPORTS="/opt/local"
    LOCAL="/usr/local"
    HOMEBREW="${LOCAL}"
    if [ -e "/brew2/local" ]; then
        HOMEBREW="/brew2/local"
    elif [ -e "/opt/homebrew" ]; then
        HOMEBREW="/opt/homebrew"
    fi
    if [ -e "${MACPORTS}" ]; then
        SDK_HOME="${SDK_HOME:-${MACPORTS}}"
    elif [ -e "${HOMEBREW}" ]; then
        SDK_HOME="${SDK_HOME:-${HOMEBREW}}"
    else
        SDK_HOME="${SDK_HOME:-${LOCAL}}"
    fi

    # Path where GPL builds are stored
    CUSTOM_BUILDS_PATH="/opt"

    # sed adds a newline on OSX! http://stackoverflow.com/questions/13325138/why-does-sed-add-a-new-line-in-osx
    # let's use gsed in binary mode.
    # gsed is provided by the gsed package on MacPorts or the gnu-sed package on homebrew
    # when using this variable, do not double-quote it ("$GSED"), because it contains options
    GSED="${SDK_HOME}/bin/gsed -b"
    GSORT="${SDK_HOME}/bin/gsort"
    PATH="${SDK_HOME}/bin:$PATH"
    # timeout is available in GNU coreutils:
    # sudo port install coreutils
    # or
    # brew install coreutils
    TIMEOUT="${SDK_HOME}/bin/gtimeout"
elif [ "$PKGOS" = "Windows" ]; then
    # MSYS2 MinGW environment (UCRT64, CLANG64, CLANGARM64): everything comes from the environment
    # (MINGW_PREFIX, MINGW_PACKAGE_PREFIX, MSYSTEM_CARCH), never from uname -m, which reports
    # the x86_64 MSYS runtime when it runs emulated on ARM64 (#1494).
    if [ -z "${MINGW_PREFIX:-}" ] || [ -z "${MSYSTEM_CARCH:-}" ]; then
        (>&2 echo "Error: run this in an MSYS2 UCRT64, CLANG64 or CLANGARM64 shell (MINGW_PREFIX and MSYSTEM_CARCH are not set; MSYSTEM=${MSYSTEM:-})")
        exit 1
    fi
    SDK_HOME="$MINGW_PREFIX"
    ARCH="$MSYSTEM_CARCH"
    case "$ARCH" in
        x86_64)
            WIN_ARCH=x86_64           # installer names (Natron-<version>-Windows-x86_64)
            WIN_MANIFEST_ARCH=amd64   # processorArchitecture of the plug-in manifests
            OFX_ARCHDIR=Win64         # OFX plug-in binary directory (ofxhArchDirs.h)
            ;;
        aarch64)
            WIN_ARCH=arm64
            WIN_MANIFEST_ARCH=arm64
            OFX_ARCHDIR=Win-arm64
            ;;
        *)
            (>&2 echo "Error: unsupported Windows architecture MSYSTEM_CARCH=$ARCH")
            exit 1
            ;;
    esac
    # BITS: only 64-bit Windows is supported (MSYS2 has no 32-bit UCRT or clang environment)
    if [ -n "${BITS:-}" ] && [ "$BITS" != "64" ]; then
        (>&2 echo "Error: Unsupported BITS=$BITS (only 64-bit Windows builds are supported)")
        exit 1
    fi
    BITS=64
    # the compiler of the environment: gcc on UCRT64, clang on CLANG64 and CLANGARM64
    case "${MINGW_PACKAGE_PREFIX:-}" in
        *-clang-*) MINGW_TOOLCHAIN=clang ;;
        *) MINGW_TOOLCHAIN=gcc ;;
    esac
    # define TMP, which is used by QDir::tempPath http://doc.qt.io/qt-4.8/qdir.html#tempPath,
    # so that the Qt programs of each MSYS2 environment use their own temporary directory
    TMP="$TMPDIR/${MSYSTEM:-mingw64}"
    export TMP
    if [ ! -d "$TMP" ]; then
        mkdir -p "$TMP"
    fi
    MINGW_PACKAGES_PATH="$CWD/../MINGW-packages"

    # Windows build bot can build both 32 and 64 bit so provide 2 different tmp directory depending on the build
    TMP_PATH="$TMP_PATH${BITS}"
    # Path where GPL builds are stored
    CUSTOM_BUILDS_PATH="$SDK_HOME"
fi

GIT=git
if [ "$PKGOS" = "Windows" ]; then
    # see https://github.com/Alexpux/MSYS2-packages/issues/735
    GIT="env PATH=/usr/bin git"
elif [ -x "$SDK_HOME/bin/git" ]; then
    GIT="env LD_LIBRARY_PATH=$SDK_HOME/lib $SDK_HOME/bin/git"
fi

# The version of Python used by the SDK and to build Natron (Python 3)
PYV=3
PYTHON_ABIFLAGS=
if [[ $(type -P python3) ]]; then
    PY3VER="$(python3 -c "import platform; print('.'.join(platform.python_version_tuple()[:2]))")"
    PY3VERNODOT=$(echo ${PY3VER:-}| sed 's/\.//')
    PYVER="${PY3VER}"
    PYVERNODOT="${PY3VERNODOT}"
    case "${PYVER}" in
    3.[01234567])
        PYTHON_ABIFLAGS="m"
        ;;
    esac
    PYTHON_HOME="$(python${PYV} -c "import sys; print(sys.prefix)")"
fi
PY_EXE="$SDK_HOME/bin/python${PYV}"
# PY_LIB="$SDK_HOME/lib/libpython${PYVER}.so"
# PY_INC="$SDK_HOME/include/python${PYVER}"
# PYTHON_HOME="$SDK_HOME"
# PYTHON_PATH="$SDK_HOME/lib/python${PYVER}"
# PYTHON_INCLUDE="$SDK_HOME/include/python${PYVER}"
# export PYTHON_PATH PYTHON_INCLUDE


# The Qt major version: QT_VERSION_MAJOR, else that of the SDK flavour (SDK_FLAVOUR, else the
# flavour of this tree's branch, natron_sdk_flavour of release-ref.sh: qt5, Qt 5, up to RB-2.6;
# qt6, Qt 6, after it), so that the package workflows build Qt 6 on RB-2.7 with the same files;
# 5 when neither is known.
if [ -z "${QT_VERSION_MAJOR:-}" ]; then
    _natron_flavour=${SDK_FLAVOUR:-}
    if [ -z "$_natron_flavour" ] && [ -f "$(dirname "${BASH_SOURCE[0]}")/release-ref.sh" ]; then
        _natron_flavour=$(. "$(dirname "${BASH_SOURCE[0]}")/release-ref.sh" &&
            natron_sdk_flavour "$(natron_sdk_branch "" "$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)" 2> /dev/null)") || _natron_flavour=
    fi
    case $_natron_flavour in qt6) QT_VERSION_MAJOR=6 ;; *) QT_VERSION_MAJOR=5 ;; esac
    unset _natron_flavour
fi
export QT_VERSION_MAJOR
if [[ ${QT_VERSION_MAJOR} -lt 5 ]]; then
    echo "QT_VERSION_MAJOR ${QT_VERSION_MAJOR} not supported."
    exit 1
fi

# Windows: Natron is built with, and bundles, the Python that its PySide was built for, not the
# python3 on PATH. The package repository's PySide2 is built for natron_python3.13 (the VFX
# Reference Platform's Python, tools/MINGW-packages/mingw-w64-python3.13), which MSYS2 installs
# next to its own newer Python, the one that python3 runs and that the build tools (Sphinx) use.
# Without PySide (the plug-in builds), keep the python3 on PATH.
if [ "$PKGOS" = "Windows" ]; then
    if [ "${QT_VERSION_MAJOR}" = 5 ]; then
        _natron_pyside=PySide2
    else
        _natron_pyside="PySide${QT_VERSION_MAJOR}"
    fi
    _natron_pydirs=()
    for _natron_d in "$SDK_HOME"/lib/python3.*/site-packages/"${_natron_pyside}"; do
        [ -d "$_natron_d" ] && _natron_pydirs+=("$_natron_d")
    done
    if [ "${#_natron_pydirs[@]}" -gt 1 ]; then
        (>&2 echo "Error: ${_natron_pyside} is installed for more than one Python (${_natron_pydirs[*]}): uninstall the extra ones")
        exit 1
    elif [ "${#_natron_pydirs[@]}" = 1 ]; then
        _natron_d="${_natron_pydirs[0]%/site-packages/*}"
        PYVER="${_natron_d##*/python}"
        PYVERNODOT="${PYVER//./}"
        PYTHON_HOME="$SDK_HOME"
        PY_EXE="$SDK_HOME/bin/python${PYVER}"
        if [ "${PYVER}" != "${PY3VER:-}" ]; then
            echo "Python: ${PYVER}, the Python of ${_natron_pyside} (python3 is ${PY3VER:-missing})"
        fi
    fi
    unset _natron_pyside _natron_pydirs _natron_d
fi

unset LD_LIBRARY_PATH LD_RUN_PATH DYLD_LIBRARY_PATH LIBRARY_PATH CPATH PKG_CONFIG_PATH
# save the default PATH to avoid growing it each time we source this file
DEFAULT_PATH="${DEFAULT_PATH:-$PATH}"
PATH="$DEFAULT_PATH"

# Keep existing tag, else make a new one
if [ -z "${CURRENT_DATE:-}" ]; then
    CURRENT_DATE=$(date -u "+%Y%m%d%H%M")
fi

# The Python packages that the installers (build-{Linux,OSX,Windows}-installer.sh) put into the
# bundled Python, besides pip, setuptools, wheel and packaging (sdk-common.sh), at fixed versions
# and checked against the sha256 of their PyPI wheels (pip --require-hashes), as there. Pure Python:
BUNDLED_PYTHON_REQUIREMENTS=(
    "qtpy==2.4.3 --hash=sha256:72095afe13673e017946cc258b8d5da43314197b741ed2890e563cf384b51aa1"
    "six==1.17.0 --hash=sha256:4721f391ed90541fddacab5acf947aa0d3dc7d27b2e1e8eda2be8970586c3274"
)
# compiled: the abi3 wheels for Linux (x86_64, aarch64) and macOS (x86_64, arm64); not installed on
# Windows
BUNDLED_PYTHON_PSUTIL="psutil==7.2.2 \
--hash=sha256:076a2d2f923fd4821644f5ba89f059523da90dc9014e85f8e45a5774ca5bc6f9 \
--hash=sha256:b0726cecd84f9474419d67252add4ac0cd9811b04d61123054b9fb6f57df6e9e \
--hash=sha256:ed0cace939114f62738d808fdcecd4c869222507e266e574799e9c0faa17d486 \
--hash=sha256:1a7b04c10f32cc88ab39cbf606e117fd74721c831c98a27dc04578deb0c16979"

# bundle_python_packages PYTHON [OPTION...] -- REQUIREMENT...: installs pip (PYTHON_PIP_VERSION)
# with PYTHON, from its PyPI wheel, checked against PYTHON_PIP_WHEEL_SHA256 (the wheel's pip
# installs the wheel), then the REQUIREMENTs (pip requirement lines with
# their sha256, e.g. BUNDLED_PYTHON_REQUIREMENTS) with pip --require-hashes, from wheels only.
# Each OPTION is passed to both pip install commands (e.g. --upgrade --target DIR).
bundle_python_packages() {
    local python="$1" pip_opts=() d whl sum
    shift
    while [ $# -gt 0 ] && [ "$1" != "--" ]; do
        pip_opts+=("$1")
        shift
    done
    [ $# -eq 0 ] || shift
    d=$(mktemp -d "${TMPDIR:-/tmp}/bundle-python.XXXXXX")
    # PYTHON is a native program on Windows: give it Windows paths for the wheel and the
    # requirements file, rather than rely on MSYS2's argument conversion (MSYS2's /tmp is not
    # D:/tmp).
    if [ "$PKGOS" = "Windows" ]; then
        d=$(cygpath -m "$d")
    fi
    whl="$d/pip-${PYTHON_PIP_VERSION}-py3-none-any.whl"
    $CURL --fail --output "$whl" "https://files.pythonhosted.org/packages/py3/p/pip/pip-${PYTHON_PIP_VERSION}-py3-none-any.whl"
    if command -v sha256sum >/dev/null 2>&1; then
        sum=$(sha256sum "$whl" | cut -d' ' -f1)
    else
        sum=$(shasum -a 256 "$whl" | cut -d' ' -f1)
    fi
    if [ "$sum" != "$PYTHON_PIP_WHEEL_SHA256" ]; then
        (>&2 echo "Error: $whl has sha256 $sum, expected $PYTHON_PIP_WHEEL_SHA256")
        exit 1
    fi
    # Run the wheel's pip as a module, the wheel in place of the current directory on sys.path, not
    # as "$python" "$whl/pip": on Windows, pip refuses to install itself when its program name
    # (sys.argv[0]) is "pip" ("To modify pip, please run ... -m pip"), and "-m pip" alone would run
    # the pip that PYTHON already has, if any (none in the Linux and Windows bundles).
    "$python" -c 'import runpy, sys; sys.path[0] = sys.argv.pop(1); runpy.run_module("pip", run_name="__main__", alter_sys=True)' \
        "$whl" install --no-index --no-deps ${pip_opts[@]+"${pip_opts[@]}"} "$whl"
    printf '%s\n' "$@" > "$d/requirements.txt"
    "$python" -m pip install --require-hashes --only-binary :all: ${pip_opts[@]+"${pip_opts[@]}"} -r "$d/requirements.txt"
    rm -rf "$d"
}


rsync_remote () {
    local from="$1"
    local to="$2"
    local opts=""
    if [ $# -eq 3 ]; then
        opts="$3"
    fi
    $TIMEOUT 3600 rsync -avz -O --chmod=ug=rwx --no-perms --no-owner --no-group --progress --verbose -e 'ssh -oBatchMode=yes' $opts "$from" "${REMOTE_USER}@${REMOTE_URL}:$to"
}

if [ -f "$HOME/.ssh/id_rsa_build_master" ] && ! type -p keychain > /dev/null; then
    (>&2 echo "Error: keychain not available, install from https://www.funtoo.org/Keychain")
    exit 1
fi

FFMPEG_PATH="$CUSTOM_BUILDS_PATH"
LIBRAW_PATH="$CUSTOM_BUILDS_PATH"
# macOS COMMERCIAL builds only: the prefix of the libheif without x264/x265 that replaces the
# bundled libheif (build-plugins.sh)
LIBHEIF_PATH=""
if [ "$PKGOS" = "Windows" ]; then
    if [ "${NATRON_LICENSE:-}" = "GPL" ]; then
        if [ -d "$CUSTOM_BUILDS_PATH/ffmpeg-gpl" ]; then
            FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-gpl"
        elif [ -d "$CUSTOM_BUILDS_PATH/ffmpeg-gpl2" ]; then
            FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-gpl2"
        else
            (>&2 echo "Warning: FFmpeg cannot be found in $SDK_HOME/ffmpeg-gpl or $SDK_HOME/ffmpeg-gpl2")
            (>&2 echo "Info: Setting FFMPEG_PATH=$SDK_HOME/ffmpeg-gpl2")
            FFMPEG_PATH="$SDK_HOME/ffmpeg-gpl2"
        fi
        LIBRAW_PATH="$CUSTOM_BUILDS_PATH/libraw-gpl3"
    elif [ -z "${NATRON_LICENSE+x}" ] || [ "${NATRON_LICENSE:-}" = "COMMERCIAL" ]; then
        FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-lgpl"
        LIBRAW_PATH="$CUSTOM_BUILDS_PATH/libraw-lgpl"
    fi
elif [ "$PKGOS" = "Linux" ]; then
    if [ "${NATRON_LICENSE:-}" = "GPL" ]; then
        if [ -d "$CUSTOM_BUILDS_PATH/ffmpeg-gpl" ]; then
            FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-gpl"
        elif [ -d "$CUSTOM_BUILDS_PATH/ffmpeg-gpl2" ]; then
            FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-gpl2"
        else
            (>&2 echo "FFmpeg cannot be found in $SDK_HOME/ffmpeg-gpl or $SDK_HOME/ffmpeg-gpl2")
            (>&2 echo "Info: Setting FFMPEG_PATH=$SDK_HOME/ffmpeg-gpl2")
            FFMPEG_PATH="$SDK_HOME/ffmpeg-gpl2"
        fi
        LIBRAW_PATH="$CUSTOM_BUILDS_PATH/libraw-gpl3"
    elif [ -z "${NATRON_LICENSE+x}" ] || [ "${NATRON_LICENSE:-}" = "COMMERCIAL" ]; then
        FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-lgpl"
        LIBRAW_PATH="$CUSTOM_BUILDS_PATH/libraw-lgpl"
    fi
elif [ "$PKGOS" = "OSX" ]; then
    LIBRAW_PATH="$SDK_HOME"
    FFMPEG_PATH="$SDK_HOME"
    if [ "${NATRON_LICENSE:-}" = "GPL" ]; then
        if [ -d "$CUSTOM_BUILDS_PATH/ffmpeg-gpl" ]; then
            FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-gpl"
        elif [ -d "$CUSTOM_BUILDS_PATH/ffmpeg-gpl2" ]; then
            FFMPEG_PATH="$CUSTOM_BUILDS_PATH/ffmpeg-gpl2"
        fi
        if [ -d "$CUSTOM_BUILDS_PATH/libraw-gpl3" ]; then
            LIBRAW_PATH="$CUSTOM_BUILDS_PATH/libraw-gpl3"
        fi
    elif [ -z "${NATRON_LICENSE+x}" ] || [ "${NATRON_LICENSE:-}" = "COMMERCIAL" ]; then
        # the MacPorts overlay's subports ffmpeg-lgpl, libraw-lgpl and libheif-lgpl
        # (tools/MacPorts), installed in $SDK_HOME/libexec next to the GPL ffmpeg and libraw
        # and to libheif (which links the GPL x264 and x265), or a custom build (#1302, #1177)
        for _lgpl_prefix in "$SDK_HOME/libexec/ffmpeg-lgpl" "$CUSTOM_BUILDS_PATH/ffmpeg-lgpl"; do
            if [ -d "$_lgpl_prefix" ]; then
                FFMPEG_PATH="$_lgpl_prefix"
                break
            fi
        done
        for _lgpl_prefix in "$SDK_HOME/libexec/libraw-lgpl" "$CUSTOM_BUILDS_PATH/libraw-lgpl"; do
            if [ -d "$_lgpl_prefix" ]; then
                LIBRAW_PATH="$_lgpl_prefix"
                break
            fi
        done
        for _lgpl_prefix in "$SDK_HOME/libexec/libheif-lgpl" "$CUSTOM_BUILDS_PATH/libheif-lgpl"; do
            if [ -d "$_lgpl_prefix" ]; then
                LIBHEIF_PATH="$_lgpl_prefix"
                break
            fi
        done
        unset _lgpl_prefix
    fi
fi

# Windows COMMERCIAL builds: the libheif without x264/x265 and the libtiff without JBIG-KIT
# (natron_libheif-lgpl and natron_libtiff-lgpl, #1449, #1177), whose bin/ come first in the DLL
# search directories of genDllVersions.sh. Empty if they are not installed (genDllVersions.sh skips
# empty entries, and fails on a COMMERCIAL build without them).
# shellcheck disable=SC2034 # (LIBTIFF_PATH is used by build-Windows-installer.sh)
if [ "$PKGOS" = "Windows" ]; then
    LIBHEIF_PATH=""
    LIBTIFF_PATH=""
    if [ "${NATRON_LICENSE:-}" = "COMMERCIAL" ]; then
        if [ -d "$SDK_HOME/libheif-lgpl" ]; then
            LIBHEIF_PATH="$SDK_HOME/libheif-lgpl"
        fi
        if [ -d "$SDK_HOME/libtiff-lgpl" ]; then
            LIBTIFF_PATH="$SDK_HOME/libtiff-lgpl"
        fi
    fi
fi

# ImageMagick 7, used by openfx-arena (build-plugins.sh). No SDK has ImageMagick 6.
# - Linux: the SDK's $SDK_HOME/magick7 (include/scripts/pkg/imagemagick7.sh);
# - macOS: MacPorts' ImageMagick7 +natron (tools/MacPorts/graphics/ImageMagick7), installed in
#   $SDK_HOME/lib/ImageMagick7;
# - Windows: natron_imagemagick (tools/MINGW-packages/mingw-w64-imagemagick), which replaces
#   MSYS2's imagemagick (a shared Q16 build) in the MSYS2 prefix.
if [ -z "${MAGICK7_PREFIX:-}" ]; then
    if [ "$PKGOS" = "Linux" ]; then
        MAGICK7_PREFIX="$SDK_HOME/magick7"
    elif [ "$PKGOS" = "OSX" ]; then
        MAGICK7_PREFIX="$SDK_HOME/lib/ImageMagick7"
    elif [ "$PKGOS" = "Windows" ]; then
        MAGICK7_PREFIX="${MINGW_PREFIX:-$SDK_HOME}"
    fi
fi

if [ -n "${OSMESA_PREFIX:-}" ] && [ -z "${LLVM_PREFIX:-}" ]; then
    # an OSMesa install needs the LLVM it was built with (e.g. Mesa 25.0.7 needs LLVM >= 15)
    (>&2 echo "Error: OSMESA_PREFIX=$OSMESA_PREFIX is set, so LLVM_PREFIX must be set too (e.g. /opt/llvm-19.1.7)")
    exit 1
fi
if [ -n "${OSMESA_PREFIX:-}" ]; then
    # e.g. OSMESA_PREFIX=/opt/osmesa-25.0.7 (with LLVM_PREFIX=/opt/llvm-19.1.7)
    OSMESA_PATH="${OSMESA_PREFIX}"
elif [ -d "$SDK_HOME/osmesa" ]; then
    OSMESA_PATH="$SDK_HOME/osmesa"
elif [ -d "/opt/osmesa" ]; then
    OSMESA_PATH="/opt/osmesa"
else
    (>&2 echo "Warning: OSMesa cannot be found in $SDK_HOME/osmesa or /opt/osmesa")
    (>&2 echo "Info: Setting OSMESA_PATH=$SDK_HOME/osmesa")
    OSMESA_PATH="$SDK_HOME/osmesa"
fi
# build-plugins.sh always builds openfx-misc's Shadertoy with OSMesa: the Tests run of
# build-*-installer.sh must render with it (Tests/ShadertoyOSMesa_Test.cpp fails instead of
# skipping)
export NATRON_TESTS_REQUIRE_OSMESA=1

if [ -n "${LLVM_PREFIX:-}" ]; then
    LLVM_PATH="${LLVM_PREFIX}"
elif [ -d "$SDK_HOME/llvm" ]; then
    # the LLVM next to OSMesa: Linux SDK, and Windows (the osmesa package has osmesa-install's
    # LLVM in ${MINGW_PREFIX}/llvm, #2042, #2141), even if MSYS2's llvm is installed
    LLVM_PATH="$SDK_HOME/llvm"
elif [ -d "/opt/llvm" ]; then
    LLVM_PATH="/opt/llvm"
else
    (>&2 echo "Warning: LLVM cannot be found in $SDK_HOME/llvm or /opt/llvm")
    (>&2 echo "Info: Setting LLVM_PATH=$SDK_HOME/llvm")
    LLVM_PATH="$SDK_HOME/llvm"
fi


# The Qt prefix (QTDIR): the first of $SDK_HOME/qt<N> (Linux SDK), $SDK_HOME/libexec/qt<N>
# (MacPorts) and $SDK_HOME (MSYS2) that has Qt's CMake package, lib/cmake/Qt<N>/Qt<N>Config.cmake
# (launchBuildMain.sh then reads its version, and stops if there is none).
QTDIR=
for _qt_prefix in "$SDK_HOME/qt${QT_VERSION_MAJOR}" "$SDK_HOME/libexec/qt${QT_VERSION_MAJOR}" "$SDK_HOME"; do
    if [ -f "$_qt_prefix/lib/cmake/Qt${QT_VERSION_MAJOR}/Qt${QT_VERSION_MAJOR}Config.cmake" ]; then
        QTDIR="$_qt_prefix"
        break
    fi
done
unset _qt_prefix
if [ -z "$QTDIR" ]; then
    (>&2 echo "Warning: Qt ${QT_VERSION_MAJOR} cannot be found in $SDK_HOME/qt${QT_VERSION_MAJOR}, $SDK_HOME/libexec/qt${QT_VERSION_MAJOR} or $SDK_HOME")
    (>&2 echo "Info: setting QTDIR=$SDK_HOME/qt${QT_VERSION_MAJOR}")
    QTDIR="$SDK_HOME/qt${QT_VERSION_MAJOR}"
fi
export QTDIR

BOOST_ROOT="$SDK_HOME"
if [ "$PKGOS" = "OSX" ] && [ -d "$SDK_HOME/libexec/boost/1.91" ]; then
    # the MacPorts SDK's single Boost, boost191 (tools/tart/provision.sh), has no links in $SDK_HOME
    BOOST_ROOT="$SDK_HOME/libexec/boost/1.91"
fi

PKG_CONFIG_PATH=
if [ "$PKGOS" = "Linux" ]; then
    # The compiler is gcc-toolset (Rocky Linux 9), and its C++ runtime is the system one:
    # don't use the SDK's old self-built GCC ($SDK_HOME/gcc).
    PATH="$SDK_HOME/bin:$QTDIR/bin:$FFMPEG_PATH/bin:$LIBRAW_PATH/bin:$PATH"
    LIBRARY_PATH="$SDK_HOME/lib:$QTDIR/lib:$FFMPEG_PATH/lib:$LIBRAW_PATH/lib"
    LD_LIBRARY_PATH="$SDK_HOME/lib:$QTDIR/lib:$FFMPEG_PATH/lib:$LIBRAW_PATH/lib"
    #LD_RUN_PATH="$SDK_HOME/lib:$QTDIR/lib:$FFMPEG_PATH/lib:$LIBRAW_PATH/lib"
    PKG_CONFIG_PATH="$SDK_HOME/lib/pkgconfig:$SDK_HOME/share/pkgconfig:$SDK_HOME/libdata/pkgconfig:$FFMPEG_PATH/lib/pkgconfig:$LIBRAW_PATH/lib/pkgconfig:$OSMESA_PATH/lib/pkgconfig:$PYTHON_HOME/lib/pkgconfig:$QTDIR/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
elif [ "$PKGOS" = "Windows" ]; then
    PKG_CONFIG_PATH="$FFMPEG_PATH/lib/pkgconfig:$LIBRAW_PATH/lib/pkgconfig:$OSMESA_PATH/lib/pkgconfig:$(cygpath -u ${PYTHON_HOME})/lib/pkgconfig:$QTDIR/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
elif [ "$PKGOS" = "OSX" ]; then
    PKG_CONFIG_PATH="$FFMPEG_PATH/lib/pkgconfig:$LIBRAW_PATH/lib/pkgconfig:$OSMESA_PATH/lib/pkgconfig:$PYTHON_HOME/lib/pkgconfig:$QTDIR/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
fi
export LD_LIBRARY_PATH LD_RUN_PATH DYLD_LIBRARY_PATH LIBRARY_PATH CPATH PKG_CONFIG_PATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH BOOST_ROOT

# Qt may not be installed yet, e.g. when building the SDK or generating its Dockerfile
if [ "${QT_VERSION_MAJOR}" = 4 ]; then
    QT_VERSION=$(pkg-config --modversion QtCore 2>/dev/null || true)
else
    QT_VERSION=$(pkg-config --modversion Qt${QT_VERSION_MAJOR}Core 2>/dev/null || true)
fi
QT_VERSION_MINOR=$(echo $QT_VERSION | cut -d. -f2)

# The licence tools of tools/license (check-static-lgpl.sh, source-archive.sh), which the
# installers run: those of the Natron checkout, the commit being built, else (a commit older than
# these tools) those next to these scripts. In the Linux SDK container, the scripts are in /home
# without tools/license.
LICENSE_TOOLS="$TMP_PATH/Natron/tools/license"
if [ ! -x "$LICENSE_TOOLS/check-static-lgpl.sh" ]; then
    LICENSE_TOOLS="$CWD/../license"
fi
# tools/vfx_caps.py, the installers' check of the VFX Reference Platform caps: found the same way
VFX_CAPS="$TMP_PATH/Natron/tools/vfx_caps.py"
if [ ! -f "$VFX_CAPS" ]; then
    VFX_CAPS="$CWD/../vfx_caps.py"
fi

# Load compiler related stuff
source $CWD/compiler-common.sh


# Local variables:
# mode: shell-script
# sh-basic-offset: 4
# sh-indent-comment: t
# indent-tabs-mode: nil
# End:
