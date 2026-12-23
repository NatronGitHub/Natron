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

set -e # Exit immediately if a command exits with a non-zero status
set -u # Treat unset variables as an error when substituting.
#set -x # Print commands and their arguments as they are executed.

# NATRON_EXTRA_CMAKE_FLAGS: extra arguments for cmake, e.g. "-DNATRON_FAST_MATH=ON"

source common.sh
source manageBuildOptions.sh
source manageLog.sh
updateBuildOptions

NO_BUILD=0
# If Natron is already built, exit when debugging scripts
if [ "${DEBUG_SCRIPTS:-}" = "1" ]; then
    if [ -f "$TMP_BINARIES_PATH/bin/Natron" ] || [ -f "$TMP_BINARIES_PATH/Natron.app/Contents/MacOS/Natron" ]; then
        NO_BUILD=1
    fi
fi


# Setup env
if [ "$PKGOS" = "Linux" ]; then
    #export PYTHONHOME="$SDK_HOME"
    export LD_LIBRARY_PATH="$SDK_HOME/lib:$SDK_HOME/qt${QT_VERSION_MAJOR}/lib"
    export PATH="$SDK_HOME/bin:$SDK_HOME/qt${QT_VERSION_MAJOR}/bin:$HOME/.cabal/bin:$PATH"
    export C_INCLUDE_PATH="${SDK_HOME}/include:${SDK_HOME}/qt${QT_VERSION_MAJOR}/include"
    export CPLUS_INCLUDE_PATH="${C_INCLUDE_PATH}"
fi

cd "$TMP_PATH"

# OpenColorIO-Configs setup
# OCIO_CONFIGS_VERSION, else the version of the tag or release branch being built, also when a
# tag is built as a snapshot (#2180), else that of the Natron tree checked out (a pull request
# branch: the version of its base branch, #2345) (release-ref.sh)
source "$CWD/release-ref.sh"
OCIO_CONFIGS_VERSION=${OCIO_CONFIGS_VERSION:-$(natron_ocio_configs_version "${NATRON_GIT_BRANCH:-}" "$TMP_PATH/Natron")}
echo "OpenColorIO-Configs: Natron-v$OCIO_CONFIGS_VERSION (NATRON_GIT_BRANCH=${NATRON_GIT_BRANCH:-})"

OCIO_CONFIGS_URL=https://github.com/NatronGitHub/OpenColorIO-Configs/archive/Natron-v${OCIO_CONFIGS_VERSION}.tar.gz
# sha256 of the tag archive of each version: add the version when a new tag is used
case "$OCIO_CONFIGS_VERSION" in
    2.6) OCIO_CONFIGS_SHA256=a48dd92dc75eac6b036c3217cb9768f6b6b8294852377aeba80a7f6092963faf ;;
    2.6_r1) OCIO_CONFIGS_SHA256=d7e0a91cba5d8c04739c36ef646220508afd46f84ad2ddc09094b7be749fa37b ;;
    2.6_r2) OCIO_CONFIGS_SHA256=7becdb6ace1c2532f7a456fa6e372d626a16dd0d3d8b1f9191ae2c38ce19843b ;;
    3.0) OCIO_CONFIGS_SHA256=1d760f6a97fa0b44f69bdfe7d8e9949957fe4ccd1389b3059630094649ff249e ;;
    *) (>&2 echo "Error: build-natron.sh has no sha256 for OpenColorIO-Configs Natron-v${OCIO_CONFIGS_VERSION}"); exit 1 ;;
esac

OCIO_CONFIGS_DIR="$SRC_PATH/OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}"
if [ ! -d "$OCIO_CONFIGS_DIR" ]; then
    mkdir -p "$SRC_PATH" || true
    $CURL --fail "$OCIO_CONFIGS_URL" --output "$SRC_PATH/OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}.tar.gz"
    if command -v sha256sum > /dev/null 2>&1; then
        OCIO_CONFIGS_SUM=$(sha256sum "$SRC_PATH/OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}.tar.gz" | cut -d' ' -f1)
    else
        OCIO_CONFIGS_SUM=$(shasum -a 256 "$SRC_PATH/OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}.tar.gz" | cut -d' ' -f1)
    fi
    if [ "$OCIO_CONFIGS_SUM" != "$OCIO_CONFIGS_SHA256" ]; then
        (>&2 echo "Error: OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}.tar.gz has sha256 $OCIO_CONFIGS_SUM, expected $OCIO_CONFIGS_SHA256")
        rm -f "$SRC_PATH/OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}.tar.gz"
        exit 1
    fi
    tar xf "$SRC_PATH/OpenColorIO-Configs-Natron-v${OCIO_CONFIGS_VERSION}.tar.gz" -C "$SRC_PATH"/
    rm -rf "$OCIO_CONFIGS_DIR/aces_1.0.1/baked" || true
    rm -rf "$OCIO_CONFIGS_DIR/aces_1.0.1/python" || true
fi

cd Natron

# color
if [ ! -d "OpenColorIO-Configs" ]; then
    ln -sf "$OCIO_CONFIGS_DIR" OpenColorIO-Configs
fi


echo "===> Building Natron $NATRON_GIT_COMMIT from $NATRON_GIT_BRANCH using $MKJOBS threads."

if [ -n "$OPENFX_IO_GIT_COMMIT" ]; then
    IO_GIT_HASH="$OPENFX_IO_GIT_COMMIT"
else
    IO_GIT_HASH="$OPENFX_IO_GIT_BRANCH"
fi
if [ -n "$OPENFX_MISC_GIT_COMMIT" ]; then
    MISC_GIT_HASH="$OPENFX_MISC_GIT_COMMIT"
else
    MISC_GIT_HASH="$OPENFX_MISC_GIT_BRANCH"
fi
if [ -n "$OPENFX_ARENA_GIT_COMMIT" ]; then
    ARENA_GIT_HASH="$OPENFX_ARENA_GIT_COMMIT"
else
    ARENA_GIT_HASH="$OPENFX_ARENA_GIT_BRANCH"
fi
if [ -n "$OPENFX_GMIC_GIT_COMMIT" ]; then
    GMIC_GIT_HASH="$OPENFX_GMIC_GIT_COMMIT"
else
    GMIC_GIT_HASH="$OPENFX_GMIC_GIT_BRANCH"
fi


if [ "${IO_GIT_HASH:-}" = "" ] || [ "${MISC_GIT_HASH:-}" = "" ] || [ "${ARENA_GIT_HASH:-}" = "" ] || [ "${GMIC_GIT_HASH:-}" = "" ]; then
    echo "PLUGINS GIT COMMIT MISSING, did you call build-plugins.sh first?"
fi


# the bundled configs (CMakeLists.txt's NATRON_OCIO_CONFIGS): since 2.6_r1, the minimal default
# natron and nuke-default; blender, the default of the older versions, is a release asset of
# OpenColorIO-Configs (the tag archive still has it, and the tests use it from there)
OCIO_CONFIGS=()
case "$OCIO_CONFIGS_VERSION" in
    2.0) OCIO_CONFIGS+=(blender nuke-default) ;;
    2.6_r1|2.6_r2) OCIO_CONFIGS+=(natron nuke-default) ;;
    *) OCIO_CONFIGS+=(blender natron nuke-default) ;;
esac

RES_DIR="$TMP_BINARIES_PATH/Resources"

# CMake build: configure, build, "cmake --install" with the PORTABLE layout into a
# staging directory, then copy the result to the flat layout that the installer scripts
# read from $TMP_BINARIES_PATH: bin/ (with Info.plist and PkgInfo on macOS), Resources/,
# PyPlugs/, natron_convert_project.py, docs/natron/, and on macOS the DMG background.
# CMake generates the Python bindings during the build.
CMAKE_BUILD_DIR="$TMP_PATH/Natron-cmake-build"
CMAKE_INSTALL_DIR="$TMP_PATH/Natron-cmake-install"
# cmake is a native program on Windows: give it Windows paths
cmake_path() {
    if [ "$PKGOS" = "Windows" ]; then cygpath -m "$1"; else echo "$1"; fi
}

case "$COMPILE_TYPE" in
    debug) CMAKE_BUILD_TYPE=Debug;;
    relwithdebinfo) CMAKE_BUILD_TYPE=RelWithDebInfo;;
    *) CMAKE_BUILD_TYPE=Release;;
esac

# $CC, $CXX and $OBJECTIVE_CXX may carry flags (e.g. "clang++-mp-22 -stdlib=libc++ -std=c++17",
# -std=c++20 with Qt6; see compiler-common.sh):
# CMake needs the compiler alone, and the flags in CMAKE_<LANG>_FLAGS. A -std=... flag is
# dropped: CMakeLists.txt sets the C++ standard (C++17 with Qt5, C++20 with Qt6, from NATRON_QT6,
# with GNU extensions: -std=gnu++17/gnu++20).
# The compiler path must not contain spaces.
split_compiler() { # split_compiler VAR "compiler flags...": sets VAR_EXE and VAR_FLAGS
    local words i w flags=""
    read -r -a words <<< "$2"
    for ((i = 1; i < ${#words[@]}; i++)); do
        w="${words[$i]}"
        case "$w" in
            -std=*) ;;
            *) flags="$flags $w";;
        esac
    done
    printf -v "$1_EXE" '%s' "${words[0]}"
    printf -v "$1_FLAGS" '%s' "${flags# }"
}
split_compiler CMAKE_CC "$CC"
split_compiler CMAKE_CXX "$CXX"
split_compiler CMAKE_OBJCXX "$OBJECTIVE_CXX"

PYTHON_EXE="$PY_EXE"
if [ -x "$SDK_HOME/bin/python${PYVER}" ]; then
    PYTHON_EXE="$SDK_HOME/bin/python${PYVER}"
elif [ -x "$SDK_HOME/bin/python${PYVER}.exe" ]; then
    # MSYS2: keep the .exe, so that "cygpath -m" names an existing file for cmake
    PYTHON_EXE="$SDK_HOME/bin/python${PYVER}.exe"
fi

OCIO_CONFIGS_LIST="${OCIO_CONFIGS[*]}"
CMAKE_FLAGS=(
    -S "$(cmake_path "$PWD")"
    -B "$(cmake_path "$CMAKE_BUILD_DIR")"
    -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE"
    -DCMAKE_C_COMPILER="$CMAKE_CC_EXE"
    -DCMAKE_CXX_COMPILER="$CMAKE_CXX_EXE"
    -DCMAKE_C_FLAGS="${CMAKE_CC_FLAGS} ${BF:-}"
    -DCMAKE_CXX_FLAGS="${CMAKE_CXX_FLAGS} ${BF:-}"
    -DCMAKE_PREFIX_PATH="$(cmake_path "$QTDIR");$(cmake_path "$SDK_HOME")"
    -DPython3_EXECUTABLE="$(cmake_path "$PYTHON_EXE")"
    -DCMAKE_INSTALL_PREFIX="$(cmake_path "$CMAKE_INSTALL_DIR")"
    -DNATRON_INSTALL_LAYOUT=PORTABLE
    -DNATRON_OCIO_CONFIGS_DIR="$(cmake_path "$OCIO_CONFIGS_DIR")"
    -DNATRON_OCIO_CONFIGS="${OCIO_CONFIGS_LIST// /;}"
    -DNATRON_BUILD_TESTS=ON
    # Global/GitVersion.h (Natron -v, the About window): the commits of the package (empty: CMake
    # takes the checkout's)
    -DNATRON_GIT_BRANCH="${NATRON_GIT_BRANCH:-}"
    -DNATRON_GIT_COMMIT="${NATRON_GIT_COMMIT:-}"
    -DNATRON_IO_GIT_COMMIT="${IO_GIT_HASH:-}"
    -DNATRON_MISC_GIT_COMMIT="${MISC_GIT_HASH:-}"
    -DNATRON_ARENA_GIT_COMMIT="${ARENA_GIT_HASH:-}"
    -DNATRON_GMIC_GIT_COMMIT="${GMIC_GIT_HASH:-}"
)
if [ "$QT_VERSION_MAJOR" -ge 6 ]; then
    CMAKE_FLAGS+=(-DNATRON_QT6=ON)
fi
if [ "$CMAKE_BUILD_TYPE" = "RelWithDebInfo" ]; then
    # -O3 also with debug info (CMake's RelWithDebInfo default is -O2 -g)
    CMAKE_FLAGS+=(-DCMAKE_C_FLAGS_RELWITHDEBINFO="-O3 -g -DNDEBUG" -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O3 -g -DNDEBUG")
fi

# setup version (release flavour, build number, custom build name)
case "$NATRON_BUILD_CONFIG" in
    ALPHA|BETA|RC)
        if [ -z "${NATRON_BUILD_NUMBER:-}" ]; then
            echo "You must supply a NATRON_BUILD_NUMBER when NATRON_BUILD_CONFIG=$NATRON_BUILD_CONFIG"
            exit 1
        fi
        CMAKE_FLAGS+=(-DNATRON_BUILD_CONFIG="$NATRON_BUILD_CONFIG" -DNATRON_BUILD_NUMBER="$NATRON_BUILD_NUMBER")
        ;;
    SNAPSHOT)
        CMAKE_FLAGS+=(-DNATRON_BUILD_CONFIG=SNAPSHOT)
        # its date (CURRENT_DATE is YYYYMMDDHHMM, common.sh), that the update check compares with the latest
        # weekly build's (LATEST_WEEKLY-<os>-<arch>.txt: the date of the weekly run, never later than this one)
        if [[ ${CURRENT_DATE:-} =~ ^[0-9]{8} ]]; then
            CMAKE_FLAGS+=(-DNATRON_BUILD_DATE="${CURRENT_DATE:0:8}")
        fi
        ;;
    STABLE)
        CMAKE_FLAGS+=(-DNATRON_BUILD_CONFIG=STABLE)
        ;;
    CUSTOM)
        if [ -z "${NATRON_CUSTOM_BUILD_USER_NAME:-}" ]; then
            echo "You must supply a NATRON_CUSTOM_BUILD_USER_NAME when NATRON_BUILD_CONFIG=CUSTOM"
            exit 1
        fi
        CMAKE_FLAGS+=(-DNATRON_BUILD_CONFIG=CUSTOM -DNATRON_CUSTOM_BUILD_USER_NAME="$NATRON_CUSTOM_BUILD_USER_NAME")
        ;;
esac

if [ "$COMPILE_TYPE" != "debug" ]; then
    # No assertions. No fast math (the release builds use -O3 without it):
    # -ffinite-math-only defeats NaN and infinity checks (see #1277). Add
    # -DNATRON_FAST_MATH=ON to NATRON_EXTRA_CMAKE_FLAGS to get it.
    CMAKE_FLAGS+=(-DNATRON_NO_ASSERTIONS=ON)
fi

if [ "$PKGOS" = "OSX" ]; then
    CMAKE_FLAGS+=(
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET"
        -DCMAKE_OBJCXX_COMPILER="$CMAKE_OBJCXX_EXE"
        -DCMAKE_OBJCXX_FLAGS="$CMAKE_OBJCXX_FLAGS"
    )
fi

# every CMake build uses Ninja (the SDKs, MacPorts and MSYS2 provide it)
if ! command -v ninja >/dev/null 2>&1; then
    echo "Error: ninja not found in PATH"
    exit 1
fi
CMAKE_FLAGS+=(-G Ninja)

# Extra cmake flags passed from the command line (split on spaces, no globbing)
read -r -a CMAKE_FLAGS_EXTRA <<< "${NATRON_EXTRA_CMAKE_FLAGS:-}"
# (index loop: macOS /bin/bash 3.2 with set -u rejects expanding an empty array)
for ((i = 0; i < ${#CMAKE_FLAGS_EXTRA[@]}; i++)); do
    CMAKE_FLAGS+=("${CMAKE_FLAGS_EXTRA[$i]}")
done

if [ "$NO_BUILD" != "1" ]; then
    printStatusMessage "Building Natron with CMake..."
    rm -rf "$CMAKE_BUILD_DIR"
    set -x
    env CFLAGS= CXXFLAGS= cmake "${CMAKE_FLAGS[@]}"
    cmake --build "$(cmake_path "$CMAKE_BUILD_DIR")" -j"${MKJOBS}"
    set +x
fi

rm -rf "$CMAKE_INSTALL_DIR"
cmake --install "$(cmake_path "$CMAKE_BUILD_DIR")"
cmake --install "$(cmake_path "$CMAKE_BUILD_DIR")" --component Tests

if [ "${MINIMIZE_DISK_USAGE:-}" = "1" ]; then
    echo "Cleaning up files to minimize disk usage..."
    find "$CMAKE_BUILD_DIR" -type f \( -name '*.o' -o -name '*.obj' -o -name '*.a' \) -delete
fi

# stage the installed files into the layout the installer scripts expect
rm -rf "$TMP_BINARIES_PATH"/Natron* "$TMP_BINARIES_PATH/PyPlugs" "$RES_DIR/OpenColorIO-Configs" || true
rm -f "$TMP_BINARIES_PATH"/bin/Natron* "$TMP_BINARIES_PATH"/bin/natron-python* "$TMP_BINARIES_PATH"/bin/Tests* || true
mkdir -p "$TMP_BINARIES_PATH/bin" "$RES_DIR" "$TMP_BINARIES_PATH/docs/natron"
if [ "$PKGOS" = "OSX" ]; then
    CMAKE_APP_CONTENTS="$CMAKE_INSTALL_DIR/Natron.app/Contents"
    cp -a "$CMAKE_APP_CONTENTS/MacOS/." "$TMP_BINARIES_PATH/bin/"
    # build-OSX-installer.sh moves Info.plist and PkgInfo from bin/ to Contents/
    cp "$CMAKE_APP_CONTENTS/Info.plist" "$CMAKE_APP_CONTENTS/PkgInfo" "$TMP_BINARIES_PATH/bin/"
    cp -a "$CMAKE_APP_CONTENTS/Resources/." "$RES_DIR/"
    cp -a "$CMAKE_APP_CONTENTS/Plugins/PyPlugs" "$TMP_BINARIES_PATH/PyPlugs"
    cp "$CMAKE_APP_CONTENTS/Plugins/natron_convert_project.py" "$TMP_BINARIES_PATH/"
    cp Gui/Resources/Images/splashscreen.* "$TMP_BINARIES_PATH/"
else
    cp -a "$CMAKE_INSTALL_DIR/bin/." "$TMP_BINARIES_PATH/bin/"
    cp -a "$CMAKE_INSTALL_DIR/Resources/." "$RES_DIR/"
    cp -a "$CMAKE_INSTALL_DIR/Plugins/PyPlugs" "$TMP_BINARIES_PATH/PyPlugs"
    cp "$CMAKE_INSTALL_DIR/Plugins/natron_convert_project.py" "$TMP_BINARIES_PATH/"
    cp -a "$CMAKE_INSTALL_DIR/docs/natron/." "$TMP_BINARIES_PATH/docs/natron/"
fi
echo "*** $RES_DIR/OpenColorIO-Configs now contains:"
ls "$RES_DIR/OpenColorIO-Configs"

# The unit tests (Tests, installed above) run once, from the package, in build-<OS>-installer.sh:
# they check the code and the deployment (bundled libraries, RPATHs, plug-ins) at the same time.

# Local variables:
# mode: shell-script
# sh-basic-offset: 4
# sh-indent-comment: t
# indent-tabs-mode: nil
# End:
