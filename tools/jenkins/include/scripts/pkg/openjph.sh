#!/bin/bash

# Install OpenJPH (HTJ2K, High-Throughput JPEG 2000, for OIIO)
# see https://github.com/aous72/OpenJPH/releases
# The same version as Natron's macOS (MacPorts) and Windows (MSYS2) builds. Only the library:
# the command-line tools (and their TIFF support) are not needed.
OPENJPH_VERSION=0.33.0
OPENJPH_TAR="OpenJPH-${OPENJPH_VERSION}.tar.gz"
OPENJPH_SHA256=3437f296ff8531b35558650b0ed7fde45cad39394329eef4064a3d4900cf101f
if download_step; then
    download_github aous72 OpenJPH "$OPENJPH_VERSION" "" "$OPENJPH_TAR" "$OPENJPH_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/openjph.pc" ] || [ "$(pkg-config --modversion openjph)" != "$OPENJPH_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$OPENJPH_TAR"
    pushd "OpenJPH-${OPENJPH_VERSION}"
    cmake -S . -B _build -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" \
        -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" -DBUILD_SHARED_LIBS=ON \
        -DOJPH_BUILD_EXECUTABLES=OFF -DOJPH_ENABLE_TIFF_SUPPORT=OFF -DOJPH_BUILD_TESTS=OFF
    cmake --build _build -j${MKJOBS}
    cmake --install _build
    popd
    rm -rf "OpenJPH-${OPENJPH_VERSION}"
    end_build
fi
