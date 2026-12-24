#!/bin/bash

# Install FFmpeg
# see http://www.linuxfromscratch.org/blfs/view/svn/multimedia/ffmpeg.html
FFMPEG_VERSION=9.1
# see https://ffmpeg.org/download.html
FFMPEG_VERSION_LIBAVCODEC=63.24.100
FFMPEG_TAR="ffmpeg-${FFMPEG_VERSION}.tar.xz"
FFMPEG_SHA256=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
FFMPEG_SITE="https://ffmpeg.org/releases"
# 9.1 + the 10-bit simple IDCT saturation patch (openfx-io#266, "+idct10sat"), the dnxhd
# encoder mb_qscale patch (openfx-io#267, "+dnxqscale"), the prores_ks alpha series
# (openfx-io#815, "+prores815") and the mov muxer tmcd rate patch (openfx-io#255, "+tmcd255"),
# as on macOS (tools/MacPorts/multimedia/ffmpeg).
# Drop each patch, and its suffix, with the first release that contains the fix.
# "+natronmini3" (permanent): the configure options of the macOS +natronmini variant and of
# Windows (--disable-autodetect, no harfbuzz; 3: the hardware encoders); change it when they
# change, so that SDKs rebuild.
FFMPEG_SDK_VERSION="${FFMPEG_VERSION}+idct10sat+dnxqscale+prores815+tmcd255+natronmini3"
# FFMPEG_LGPL=1 also builds the LGPL variant (ffmpeg-lgpl), which only COMMERCIAL builds use. They
# are not done on Linux (launchBuildMain.sh refuses them), so the SDK has only ffmpeg-gpl2. Set it
# to 1 here, not in the environment, so that the SDK key changes with it.
FFMPEG_LGPL=0
if download_step; then
    download "$FFMPEG_SITE" "$FFMPEG_TAR" "$FFMPEG_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_FFMPEG:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/ffmpeg-* || true
fi
if build_step && { force_build || { [ ! -d "$SDK_HOME/ffmpeg-gpl2" ] || { [ "$FFMPEG_LGPL" = 1 ] && [ ! -d "$SDK_HOME/ffmpeg-lgpl" ]; } || [ "$(env PKG_CONFIG_PATH=$SDK_HOME/ffmpeg-gpl2/lib/pkgconfig:$PKG_CONFIG_PATH pkg-config --modversion libavcodec)" != "$FFMPEG_VERSION_LIBAVCODEC" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/ffmpeg.version" 2>/dev/null)" != "$FFMPEG_SDK_VERSION" ]; }; }; then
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
    # prores_ks with alpha: budget bits_per_mb for the color planes only (4444 and 4444 XQ
    # with alpha gave the same, very large, output), with three prores_ks_vulkan fixes first
    # (compiled out here: --disable-vulkan) and the FATE tests (openfx-io#815). Apply in order.
    for p in 1-vulkan-overquant-align 2-vulkan-gather-size 3-vulkan-field-alpha 4-fate-alpha-tests \
             5-alpha-budget 6-alpha-estimate-runflag; do
        patch -p0 -i "$INC_PATH/patches/FFmpeg/patch-libavcodec-prores-815-$p.diff"
    done
    # The mov muxer wrote the timecode track of a non-integer, non-x/1001 rate at the rounded
    # rate (2997/100 as 30/1), a 9.1 regression (openfx-io#255).
    patch -p0 -i "$INC_PATH/patches/FFmpeg/patch-libavformat-movenc-tmcd-rate-255.diff"
    # The same options as macOS (tools/MacPorts/multimedia/ffmpeg, +natronmini) and Windows
    # (tools/MINGW-packages/mingw-w64-ffmpeg-gpl2 and -lgpl), apart from the threads and the
    # hardware codecs (VideoToolbox on macOS; Media Foundation, DXVA2 and D3D11VA on Windows):
    # --disable-autodetect, so that only these libraries are used (not ALSA, V4L2 or VA-API,
    # whatever the SDK image has). Keep the three in step.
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
        # The hardware encoders, which openfx-io's WriteFFmpeg offers (as on Windows): NVIDIA
        # NVENC (h264/hevc/av1_nvenc, through the nv-codec-headers), AMD AMF (h264/hevc/av1_amf,
        # through the AMF headers) and Intel QSV (h264/hevc/av1/vp9/mpeg2/mjpeg_qsv, through
        # libvpl, which is bundled). NVENC and AMF load the driver's libraries at run time
        # (dlopen), and libvpl loads Intel's runtime: nothing of the drivers is linked or bundled,
        # and without the hardware the encoder only fails to open. ffnvcodec enables CUDA's
        # dynamic loader, not CUDA code (no cuda_nvcc or cuda_sdk, which are nonfree); no NVDEC
        # or CUVID decoders.
        "--enable-ffnvcodec" "--enable-nvenc" "--enable-amf" "--enable-libvpl"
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
    # libsmbclient (GPL 3), and the nonfree ones decklink, libfdk_aac, libfdk_xhe_aac, libmpeghdec,
    # cuda_nvcc and cuda_sdk (EXTERNAL_LIBRARY_NONFREE_LIST, HWACCEL_LIBRARY_NONFREE_LIST):
    # ffnvcodec, nvenc, amf and libvpl are in none of these lists.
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

    # ffmpeg_check_hw_encoders: fail unless configure enabled each hardware encoder (an encoder
    # whose header type is missing, e.g. av1_nvenc without NV_ENC_PIC_PARAMS_AV1, is silently left
    # out)
    ffmpeg_check_hw_encoders() {
        local e
        for e in H264_NVENC HEVC_NVENC AV1_NVENC H264_AMF HEVC_AMF AV1_AMF H264_QSV HEVC_QSV AV1_QSV; do
            if ! grep -q -x "#define CONFIG_${e}_ENCODER 1" config_components.h; then
                (>&2 echo "Error: FFmpeg is configured without the $(echo "$e" | tr '[:upper:]' '[:lower:]') encoder")
                exit 1
            fi
        done
    }

    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME/ffmpeg-gpl2" --libdir="$SDK_HOME/ffmpeg-gpl2/lib" --enable-shared --disable-static "${GPL_SETTINGS[@]}"
    ffmpeg_check_license "GPL version 2 or later"
    ffmpeg_check_hw_encoders
    make -j${MKJOBS}
    make install
    if [ "$FFMPEG_LGPL" = 1 ]; then
        make distclean
        env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME/ffmpeg-lgpl" --libdir="$SDK_HOME/ffmpeg-lgpl/lib" --enable-shared --disable-static "${LGPL_SETTINGS[@]}"
        ffmpeg_check_license "LGPL version 2.1 or later"
        ffmpeg_check_hw_encoders
        make -j${MKJOBS}
        make install
    fi
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$FFMPEG_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/ffmpeg.version"
    popd
    rm -rf "ffmpeg-${FFMPEG_VERSION}"
    end_build
fi
