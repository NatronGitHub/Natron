#!/bin/bash

# Install libvpl (Intel Video Processing Library dispatcher, for FFmpeg's QSV encoders)
# see https://github.com/intel/libvpl/releases
# MIT. libvpl.so.2 is linked by FFmpeg and bundled; it loads Intel's GPU runtime from the system
# at run time, which is not bundled: libmfx-gen.so.1.2 (oneVPL; it uses the system's libva and
# Intel's media driver, and opens the GPU itself, since FFmpeg is built without VA-API and gives it
# no VA display), or the older Media SDK's libmfxhw64.so.1, which needs that VA display and so
# doesn't work here. The same version as MSYS2's mingw-w64-libvpl (Windows).
# vpl.pc and VPLConfigVersion.cmake have the API version (2.17), not the release (2.17.0): the
# release is recorded in $SDK_HOME/share/natron-sdk/libvpl.version.
LIBVPL_VERSION=2.17.0
LIBVPL_TAR="libvpl-${LIBVPL_VERSION}.tar.gz"
LIBVPL_SHA256=4de3e2faf1e8307fb282e4a43f443191810f6a6b0a484fffa7995ba1c814c6ec
if download_step; then
    download_github intel libvpl "${LIBVPL_VERSION}" v "${LIBVPL_TAR}" "$LIBVPL_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/vpl.pc" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/libvpl.version" 2>/dev/null)" != "$LIBVPL_VERSION" ]; }; }; then
    REBUILD_FFMPEG=1
    start_build
    untar "$SRC_PATH/$LIBVPL_TAR"
    pushd "libvpl-${LIBVPL_VERSION}"
    # no examples or tests (INSTALL_DEV stays on: it installs the headers and vpl.pc)
    cmake -S . -B _build -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" \
        -DBUILD_SHARED_LIBS=ON -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DINSTALL_EXAMPLES=OFF
    cmake --build _build -j"${MKJOBS}"
    cmake --install _build
    popd
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$LIBVPL_VERSION" > "$SDK_HOME/share/natron-sdk/libvpl.version"
    rm -rf "libvpl-${LIBVPL_VERSION}"
    end_build
fi
