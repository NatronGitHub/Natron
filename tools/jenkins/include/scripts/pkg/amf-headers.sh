#!/bin/bash

# Install the AMD AMF headers (for FFmpeg's AMF encoders)
# see https://github.com/GPUOpen-LibrariesAndSDKs/AMF/releases
# Headers only (MIT): FFmpeg loads AMD's runtime (libamfrt64.so.1, from AMD's driver) at run
# time, so nothing of the driver is linked or bundled. The same version as MSYS2's
# mingw-w64-amf-headers (Windows).
AMF_HEADERS_VERSION=1.5.3
AMF_HEADERS_TAR="AMF-headers-v${AMF_HEADERS_VERSION}.tar.gz"
AMF_HEADERS_SHA256=0f521ad98041f8001147cded4a660127f18b1c27a801a5cd691bda1fa48381be
AMF_HEADERS_SITE="https://github.com/GPUOpen-LibrariesAndSDKs/AMF/releases/download/v${AMF_HEADERS_VERSION}"
if download_step; then
    download "$AMF_HEADERS_SITE" "$AMF_HEADERS_TAR" "$AMF_HEADERS_SHA256"
fi
# the version of the installed headers, as in AMF/core/Version.h
amf_headers_version() {
    awk '$1 == "#define" { v[$2] = $3 } END { if ("AMF_VERSION_MAJOR" in v) print v["AMF_VERSION_MAJOR"] "." v["AMF_VERSION_MINOR"] "." v["AMF_VERSION_RELEASE"] }' "$SDK_HOME/include/AMF/core/Version.h" 2>/dev/null
}
if build_step && { force_build || [ "$(amf_headers_version)" != "$AMF_HEADERS_VERSION" ]; }; then
    REBUILD_FFMPEG=1
    start_build
    untar "$SRC_PATH/$AMF_HEADERS_TAR"
    rm -rf "$SDK_HOME/include/AMF"
    mkdir -p "$SDK_HOME/include"
    cp -R "amf-headers-v${AMF_HEADERS_VERSION}/AMF" "$SDK_HOME/include/"
    # the tarball has no licence file (untar warns): the MIT notice is the comment at the top of
    # the headers (tools/license/components/LICENSE-AMF.txt)
    mkdir -p "$SDK_HOME/share/licenses/amf-headers"
    awk '/^\/\//{ print; next } { exit }' "amf-headers-v${AMF_HEADERS_VERSION}/AMF/core/Version.h" > "$SDK_HOME/share/licenses/amf-headers/LICENSE"
    rm -rf "amf-headers-v${AMF_HEADERS_VERSION}"
    end_build
fi
