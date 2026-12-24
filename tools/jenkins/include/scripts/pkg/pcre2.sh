#!/bin/bash

# Install pcre2 (required by glib)
# see http://www.linuxfromscratch.org/blfs/view/svn/general/pcre2.html
PCRE2_VERSION=10.50
PCRE2_TAR="pcre2-${PCRE2_VERSION}.tar.bz2"
PCRE2_SHA256=7fab184d17d8f24f52deb4eb3782af7484541913cbc75295c5d292b1cf9e1a1d
PCRE2_SITE="https://github.com/PhilipHazel/pcre2/releases/download/pcre2-${PCRE2_VERSION}"
if download_step; then
    download "$PCRE2_SITE" "$PCRE2_TAR" "$PCRE2_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/libpcre2-8.pc" ] || [ "$(pkg-config --modversion libpcre2-8)" != "$PCRE2_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$PCRE2_TAR"
    pushd "pcre2-${PCRE2_VERSION}"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --disable-docs --disable-static --enable-shared --enable-unicode --enable-jit --enable-pcre2-16 --enable-pcre2-32 --enable-pcre2grep-libz --enable-pcre2grep-libbz2 --enable-pcre2test-libreadline
    make -j${MKJOBS}
    make install
    popd
    rm -rf "pcre2-${PCRE2_VERSION}"
    end_build
fi
