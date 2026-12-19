#!/bin/bash

# Install openjpeg
# see http://www.linuxfromscratch.org/blfs/view/svn/general/openjpeg2.html
OPENJPEG2_VERSION=2.5.4
# patch-openjpeg-2.5.4-cve-2026-107080.diff: the fix of https://github.com/uclouvain/openjpeg/pull/1674 for
# CVE-2026-107080 (encoder), which no release has yet; drop it with the next release.
# recorded in $SDK_HOME/share/natron-sdk/openjpeg.version: a change rebuilds OpenJPEG in an existing SDK
OPENJPEG2_SDK_VERSION="${OPENJPEG2_VERSION}+cve2026"
OPENJPEG2_VERSION_SHORT=${OPENJPEG2_VERSION%.*}
OPENJPEG2_TAR="openjpeg-${OPENJPEG2_VERSION}.tar.gz"
OPENJPEG2_SHA256=a695fbe19c0165f295a8531b1e4e855cd94d0875d2f88ec4b61080677e27188a
if download_step; then
    download_github uclouvain openjpeg "${OPENJPEG2_VERSION}" v "${OPENJPEG2_TAR}" "$OPENJPEG2_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_OPENJPEG:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/lib/libopenjp* || true
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/libopenjp2.pc" ] || [ "$(pkg-config --modversion libopenjp2)" != "$OPENJPEG2_VERSION" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/openjpeg.version" 2>/dev/null)" != "$OPENJPEG2_SDK_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$OPENJPEG2_TAR"
    pushd "openjpeg-${OPENJPEG2_VERSION}"
    patch -p1 -i "$INC_PATH/patches/openjpeg/patch-openjpeg-${OPENJPEG2_VERSION}-cve-2026-107080.diff"
    mkdir build
    pushd build
    cmake .. -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF"  -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE"
    cmake --build . -j"${MKJOBS}"
    cmake --install .
    # ffmpeg < 3.4 looks for openjpeg 2.1
    #if [ ! -e "${SDK_HOME}/include/openjpeg-2.1" ]; then
    #    ln -sfv openjpeg-2.3 "${SDK_HOME}/include/openjpeg-2.1"
    #fi
    popd
    popd
    rm -rf "openjpeg-${OPENJPEG2_VERSION}"
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$OPENJPEG2_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/openjpeg.version"
    end_build
fi
