#!/bin/bash

# Install zlib
# see http://www.linuxfromscratch.org/lfs/view/development/chapter08/zlib.html
ZLIB_VERSION=1.4
ZLIB_TAR="zlib-${ZLIB_VERSION}.tar.gz"
ZLIB_SHA256=02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584
ZLIB_SITE="https://github.com/madler/zlib/releases/download/v${ZLIB_VERSION}"
if download_step; then
    download "$ZLIB_SITE" "$ZLIB_TAR" "$ZLIB_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_ZLIB:-}" = "1" ]; }; }; then
    rm -rf $SDK_HOME/lib/libz.* || true
    rm -f $SDK_HOME/lib/pkgconfig/zlib.pc || true
fi
# (the version check updates an existing SDK: the soname stays libz.so.1)
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/libz.so.1" ] || [ "$(pkg-config --modversion zlib)" != "$ZLIB_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$ZLIB_TAR"
    pushd "zlib-${ZLIB_VERSION}"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME"
    make -j${MKJOBS}
    make install
    popd
    rm -rf "zlib-${ZLIB_VERSION}"
    end_build
fi

