#!/bin/bash

# Install expat
# see http://www.linuxfromscratch.org/lfs/view/development/chapter08/expat.html
EXPAT_VERSION=2.11.0
EXPAT_TAR="expat-${EXPAT_VERSION}.tar.xz"
EXPAT_SHA256=61e7614b602201c28a189dafee78f5bceaee192bbde46a930752ff09cf5542fa
EXPAT_TAG="R_${EXPAT_VERSION//./_}"
EXPAT_SITE="https://github.com/libexpat/libexpat/releases/download/${EXPAT_TAG}"
if download_step; then
    download "$EXPAT_SITE" "$EXPAT_TAR" "$EXPAT_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_EXPAT:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/include/expat*.h "$SDK_HOME"/lib/libexpat* "$SDK_HOME"/lib/pkgconfig/expat* || true
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/expat.pc" ] || [ "$(pkg-config --modversion expat)" != "$EXPAT_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$EXPAT_TAR"
    pushd "expat-${EXPAT_VERSION}"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --disable-static --enable-shared
    make -j${MKJOBS}
    make install
    popd
    rm -rf "expat-${EXPAT_VERSION}"
    end_build
fi
