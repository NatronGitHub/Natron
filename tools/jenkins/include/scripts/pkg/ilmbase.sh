#!/bin/bash

# Install Imath
# OpenEXR >= 3 uses Imath, the successor of IlmBase (a separate package before OpenEXR 2.4).
# Build it here, or OpenEXR fetches and builds its own.
# see https://github.com/AcademySoftwareFoundation/Imath/releases
IMATH_VERSION=3.2.3
IMATH_TAR="Imath-${IMATH_VERSION}.tar.gz"
IMATH_SHA256=e10c12b3f21f45bf08e09d4215d9c7691368d747beebd840de0b6fefed2df9f8
if download_step; then
    download_github AcademySoftwareFoundation Imath "${IMATH_VERSION}" v "${IMATH_TAR}" "$IMATH_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_EXR:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/lib/libImath* "$SDK_HOME"/include/Imath "$SDK_HOME"/lib/cmake/Imath || true
    rm -f "$SDK_HOME"/lib/pkgconfig/Imath.pc || true
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/Imath.pc" ] || [ "$(pkg-config --modversion Imath)" != "$IMATH_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$IMATH_TAR"
    pushd "Imath-${IMATH_VERSION}"
    mkdir build
    pushd build
    cmake .. -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_INSTALL_LIBDIR=lib \
          -DCMAKE_CXX_STANDARD=17 -DBUILD_TESTING=OFF -DPYTHON=OFF -DIMATH_INSTALL_PKG_CONFIG=ON
    cmake --build . -j"${MKJOBS}"
    cmake --install .
    popd
    popd
    rm -rf "Imath-${IMATH_VERSION}"
    end_build
fi
