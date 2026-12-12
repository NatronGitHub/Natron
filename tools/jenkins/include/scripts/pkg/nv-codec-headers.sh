#!/bin/bash

# Install nv-codec-headers (ffnvcodec, for FFmpeg's NVENC encoders)
# see https://github.com/FFmpeg/nv-codec-headers/tags
# Headers only (MIT): FFmpeg loads NVIDIA's driver libraries (libcuda, libnvidia-encode) at run
# time, so nothing of the driver is linked or bundled. The same version as MSYS2's
# mingw-w64-ffnvcodec-headers (Windows); 13.0 needs an NVIDIA driver 570 or newer (its README).
NVCODEC_HEADERS_VERSION=13.0.19.0
NVCODEC_HEADERS_TAR="nv-codec-headers-${NVCODEC_HEADERS_VERSION}.tar.gz"
NVCODEC_HEADERS_SHA256=86d15d1a7c0ac73a0eafdfc57bebfeba7da8264595bf531cf4d8db1c22940116
if download_step; then
    download_github FFmpeg nv-codec-headers "${NVCODEC_HEADERS_VERSION}" n "${NVCODEC_HEADERS_TAR}" "$NVCODEC_HEADERS_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/ffnvcodec.pc" ] || [ "$(pkg-config --modversion ffnvcodec)" != "$NVCODEC_HEADERS_VERSION" ]; }; }; then
    REBUILD_FFMPEG=1
    start_build
    untar "$SRC_PATH/$NVCODEC_HEADERS_TAR"
    pushd "nv-codec-headers-n${NVCODEC_HEADERS_VERSION}"
    make PREFIX="$SDK_HOME" LIBDIR=lib install
    # the tarball has no licence file (untar warns): the MIT notices are the comments at the top
    # of the headers, NVIDIA's (nvEncodeAPI.h, dynlink_cuviddec.h, dynlink_nvcuvid.h) and the one
    # of dynlink_cuda.h and dynlink_loader.h (tools/license/components/LICENSE-nv-codec-headers.txt)
    mkdir -p "$SDK_HOME/share/licenses/nv-codec-headers"
    for h in nvEncodeAPI.h dynlink_loader.h; do
        awk '{ print } /\*\//{ exit }' "include/ffnvcodec/$h"
        echo
    done > "$SDK_HOME/share/licenses/nv-codec-headers/LICENSE"
    popd
    rm -rf "nv-codec-headers-n${NVCODEC_HEADERS_VERSION}"
    end_build
fi
