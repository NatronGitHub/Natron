#!/bin/bash

# Install libultrahdr (Ultra HDR JPEG: a JPEG with an HDR gain map, for OIIO)
# see https://github.com/google/libultrahdr/releases
# The same version as Natron's macOS (overlay port graphics/libultrahdr) and Windows (MSYS2) builds.
# It uses the SDK's libjpeg-turbo (UHDR_BUILD_DEPS=OFF: no clone at configure time), without
# OpenGL ES (no EGL in the SDK), the sample application, tests, benchmarks or fuzzers.
LIBULTRAHDR_VERSION=1.5.1
LIBULTRAHDR_TAR="libultrahdr-${LIBULTRAHDR_VERSION}.tar.gz"
LIBULTRAHDR_SHA256=54d3f36c1d2b56ef9b8e63fd3f5fcac56c2c4540f8a56e0cc952f5010d790191
if download_step; then
    download_github google libultrahdr "$LIBULTRAHDR_VERSION" v "$LIBULTRAHDR_TAR" "$LIBULTRAHDR_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/libuhdr.pc" ] || [ "$(pkg-config --modversion libuhdr)" != "$LIBULTRAHDR_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$LIBULTRAHDR_TAR"
    pushd "libultrahdr-${LIBULTRAHDR_VERSION}"
    cmake -S . -B _build -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" \
        -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" -DCMAKE_PREFIX_PATH="$SDK_HOME" -DBUILD_SHARED_LIBS=ON \
        -DUHDR_BUILD_DEPS=OFF -DUHDR_ENABLE_GLES=OFF -DUHDR_BUILD_EXAMPLES=OFF -DUHDR_BUILD_TESTS=OFF \
        -DUHDR_BUILD_BENCHMARK=OFF -DUHDR_BUILD_FUZZERS=OFF -DUHDR_BUILD_JAVA=OFF -DUHDR_ENABLE_WERROR=OFF
    cmake --build _build -j${MKJOBS}
    cmake --install _build
    # the static library is only a by-product of the shared build
    rm -f "$SDK_HOME/lib/libuhdr.a"
    popd
    rm -rf "libultrahdr-${LIBULTRAHDR_VERSION}"
    end_build
fi
