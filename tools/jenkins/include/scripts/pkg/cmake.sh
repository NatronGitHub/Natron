#!/bin/bash

# Install cmake
# see http://www.linuxfromscratch.org/blfs/view/svn/general/cmake.html
#
# cmake 3.10.1 does not compile with the system libuv
# Utilities/cmlibuv/src/unix/posix-poll.c: In function 'uv__platform_loop_init':
# Utilities/cmlibuv/src/unix/posix-poll.c:37:7: error: 'uv_loop_t {aka struct uv_loop_s}' has no member named 'poll_fds'
#   loop->poll_fds = NULL;
#       ^~
# Since there is no way to disable libuv alone (--no-system-libuv unavailable in ./bootstrap),
# we disable all system libs. Voilà!
CMAKE_VERSION=3.31.12
CMAKE_VERSION_SHORT=${CMAKE_VERSION%.*}
CMAKE_TAR="cmake-${CMAKE_VERSION}.tar.gz"
CMAKE_SHA256=5f3fd5a54dfa65602bdbed64f981a72673cc19f2d304cc2955cf0dfa0cfd8272
CMAKE_SITE="https://cmake.org/files/v${CMAKE_VERSION_SHORT}"
if download_step; then
    download "$CMAKE_SITE" "$CMAKE_TAR" "$CMAKE_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/bin/cmake" ] || [ $("$SDK_HOME/bin/cmake" --version | head -1 |awk '{print $3}') != "$CMAKE_VERSION" ] || openssl_changed cmake; }; }; then
    start_build
    untar "$SRC_PATH/$CMAKE_TAR"
    pushd "cmake-${CMAKE_VERSION}"
    # --system-curl: the SDK's curl (built before, with the SDK's OpenSSL); CMake 3.31's bundled curl
    # doesn't build with OpenSSL 4 (ASN1_STRING is opaque)
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --no-system-libs --system-curl --prefix="$SDK_HOME"
    make -j${MKJOBS}
    make install
    popd
    rm -rf "cmake-${CMAKE_VERSION}"
    openssl_record cmake
    end_build
fi
