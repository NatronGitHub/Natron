#!/bin/bash

# Install FFmpeg
# see http://www.linuxfromscratch.org/blfs/view/svn/multimedia/ffmpeg.html
FFMPEG_VERSION=9.1
# see https://ffmpeg.org/download.html
FFMPEG_VERSION_LIBAVCODEC=63.24.100
FFMPEG_TAR="ffmpeg-${FFMPEG_VERSION}.tar.xz"
FFMPEG_SHA256=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
FFMPEG_SITE="https://ffmpeg.org/releases"
# 9.1 + the 10-bit simple IDCT saturation patch (openfx-io#266, "+idct10sat") and the dnxhd
# encoder mb_qscale patch (openfx-io#267, "+dnxqscale"), as on macOS (tools/MacPorts/multimedia/ffmpeg).
# Drop each patch, and its suffix, with the first release that contains the fix.
# "+natronmini2" (permanent): the configure options of the macOS +natronmini variant and of
# Windows (--disable-autodetect, no harfbuzz); change it when they change, so that SDKs rebuild.
FFMPEG_SDK_VERSION="${FFMPEG_VERSION}+idct10sat+dnxqscale+natronmini2"
if download_step; then
    download "$FFMPEG_SITE" "$FFMPEG_TAR" "$FFMPEG_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_FFMPEG:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/ffmpeg-* || true
fi
if build_step && { force_build || { [ ! -d "$SDK_HOME/ffmpeg-gpl2" ] || [ ! -d "$SDK_HOME/ffmpeg-lgpl" ] || [ "$(env PKG_CONFIG_PATH=$SDK_HOME/ffmpeg-gpl2/lib/pkgconfig:$PKG_CONFIG_PATH pkg-config --modversion libavcodec)" != "$FFMPEG_VERSION_LIBAVCODEC" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/ffmpeg.version" 2>/dev/null)" != "$FFMPEG_SDK_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$FFMPEG_TAR"
    pushd "ffmpeg-${FFMPEG_VERSION}"
    # Saturate the C 10-bit int16 simple IDCT row outputs, as the x86 SIMD does: aarch64 decoded
    # 10-bit DNxHD/DNxHR with full white with black 1-pixel columns (openfx-io#266). The same
    # patch as tools/MacPorts/multimedia/ffmpeg. FFMPEG_SDK_VERSION, recorded below, makes existing
    # SDKs pick it up.
    patch -p0 -i "$INC_PATH/patches/FFmpeg/patch-libavcodec-simple_idct10-saturate.diff"
    # Store the dnxhd encoder's per-macroblock qscale in 16 bits: it wrapped above 255, and DNxHR 444
    # of high-entropy images aborted the host (openfx-io#267). The same patch as on macOS.
    patch -p0 -i "$INC_PATH/patches/FFmpeg/patch-libavcodec-dnxhdenc-mb_qscale.diff"
    # The same options as macOS (tools/MacPorts/multimedia/ffmpeg, +natronmini) and Windows
    # (tools/MINGW-packages/mingw-w64-ffmpeg-gpl2 and -lgpl), apart from the threads and the
    # hardware codecs: --disable-autodetect, so that only these libraries are used (not ALSA,
    # V4L2 or VA-API, whatever the SDK image has). Keep the three in step.
    LGPL_SETTINGS=(
        "--disable-autodetect" "--enable-pthreads"
        "--enable-avfilter" "--enable-swscale" "--enable-swresample"
        "--enable-zlib" "--enable-bzlib" "--enable-lzma"
        "--enable-lcms2"
        "--enable-libaom" "--enable-libdav1d" "--enable-libvpx"
        "--enable-libopenh264" "--enable-libopenjpeg" "--enable-libtheora" "--enable-libsnappy" "--enable-libwebp"
        "--enable-librsvg"
        "--enable-libmp3lame" "--enable-libopus" "--enable-libvorbis" "--enable-libspeex" "--enable-libsoxr"
        "--enable-libmodplug"
        "--disable-iconv" "--disable-libvmaf" "--disable-libplacebo" "--disable-opencl" "--disable-vulkan"
        # no subtitles (libass, fontconfig, freetype, fribidi), Blu-ray (libbluray), TLS (gnutls:
        # https) or display support (#1531)
        "--disable-libass" "--disable-libbluray" "--disable-gnutls"
        "--disable-fontconfig" "--disable-libfreetype" "--disable-libfribidi" "--disable-sdl2" "--disable-libzimg"
        "--disable-libxcb" "--disable-libxcb-shm" "--disable-libxcb-xfixes" "--disable-libxcb-shape"
        "--disable-indev=jack" "--disable-outdev=xv" "--disable-xlib" "--disable-debug" )
    if [ "$ARCH" = "x86_64" ] || [ "$ARCH" = "i686" ]; then
        LGPL_SETTINGS+=( "--enable-x86asm" )
    fi
    # GPL version 2 or later: no --enable-version3, which would make the binaries GPL 3 (or LGPL 3
    # for the LGPL build), and never --enable-nonfree. None of the enabled libraries requires
    # version3 (configure fails otherwise): in FFmpeg 9.1 the version3 ones are gmp, libaribb24,
    # libastcenc, liblensfun, libopencore-amr*, libvo-amrwbenc, mbedtls, rkmpp and OpenSSL 3, and
    # libsmbclient (GPL 3).
    GPL_SETTINGS=( "${LGPL_SETTINGS[@]}" "--enable-gpl" "--enable-libx264" "--enable-libx265" "--enable-libxvid" )
    # ffmpeg_check_license LICENSE: fail unless configure gave FFmpeg that licence (the string of
    # "ffmpeg -L" and av*_license()) and no version3 or nonfree code, as the macOS ffmpeg-lgpl
    # subport and the Windows natron_ffmpeg-lgpl package check theirs
    ffmpeg_check_license() {
        if ! grep -q -F "#define FFMPEG_LICENSE \"$1\"" config.h; then
            (>&2 echo "Error: FFmpeg is not configured as $1: $(grep FFMPEG_LICENSE config.h)")
            exit 1
        fi
        if grep -q -E -e '--enable-(nonfree|version3)' config.h; then
            (>&2 echo "Error: FFmpeg is configured with version3 or nonfree code")
            exit 1
        fi
    }

    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME/ffmpeg-gpl2" --libdir="$SDK_HOME/ffmpeg-gpl2/lib" --enable-shared --disable-static "${GPL_SETTINGS[@]}"
    ffmpeg_check_license "GPL version 2 or later"
    make -j${MKJOBS}
    make install
    make distclean
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME/ffmpeg-lgpl" --libdir="$SDK_HOME/ffmpeg-lgpl/lib" --enable-shared --disable-static "${LGPL_SETTINGS[@]}"
    ffmpeg_check_license "LGPL version 2.1 or later"
    make install
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$FFMPEG_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/ffmpeg.version"
    popd
    rm -rf "ffmpeg-${FFMPEG_VERSION}"
    end_build
fi
