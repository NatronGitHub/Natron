#!/bin/bash

# Install curl
# see http://www.linuxfromscratch.org/blfs/view/svn/basicnet/curl.html
CURL_VERSION=8.24.0
CURL_TAR="curl-${CURL_VERSION}.tar.bz2"
CURL_SHA256=ceb3210eb2fb7b7fe7f461fb128da4eb7e71214717d7418ecfd01149041e7822
CURL_SITE="https://curl.haxx.se/download"
if download_step; then
    download "$CURL_SITE" "$CURL_TAR" "$CURL_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/libcurl.pc" ] || [ "$(pkg-config --modversion libcurl)" != "$CURL_VERSION" ] || openssl_changed curl; }; }; then
    start_build
    untar "$SRC_PATH/$CURL_TAR"
    pushd "curl-${CURL_VERSION}"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --enable-threaded-resolver --prefix="$SDK_HOME" --with-openssl="$SDK_HOME" --without-libpsl
    make -j${MKJOBS}
    make install
    popd
    rm -rf "curl-${CURL_VERSION}"
    openssl_record curl
    end_build
fi
