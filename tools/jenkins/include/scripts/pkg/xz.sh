#!/bin/bash

# Install xz (required to uncompress source tarballs)
# see http://www.linuxfromscratch.org/lfs/view/development/chapter08/xz.html
XZ_VERSION=5.8.5
XZ_TAR="xz-${XZ_VERSION}.tar.bz2"
XZ_SHA256=68510a9bfaf7ab6b76d2020dcbe1500d8d242b2f5fcb1402e18d31e3b8b58273
XZ_SITE="https://github.com/tukaani-project/xz/releases/download/v${XZ_VERSION}"
if download_step; then
    download "$XZ_SITE" "$XZ_TAR" "$XZ_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/liblzma.pc" ] || [ "$(pkg-config --modversion liblzma)" != "$XZ_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$XZ_TAR"
    pushd "xz-$XZ_VERSION"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --libdir="$SDK_HOME/lib" --enable-shared --enable-static
    make -j${MKJOBS}
    make install
    popd
    rm -rf "xz-$XZ_VERSION"
    end_build
fi

