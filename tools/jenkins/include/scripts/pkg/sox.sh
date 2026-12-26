#!/bin/bash
# install sox (for openfx-arena's AudioCurve plugin)
# SoX 14.4.2 (2015) is unmaintained and has unpatched CVEs: use sox_ng, the maintained fork that
# Debian, Fedora and Homebrew moved to (https://codeberg.org/sox_ng/sox_ng). It keeps the libSoX API;
# --enable-replace installs the compatibility names that AudioCurve uses: sox.h (-> sox_ng.h),
# sox.pc (-> sox_ng.pc, -lsox_ng), libsox.so (-> libsox_ng.so) and the sox command (-> sox_ng).
# The library itself is libsox_ng.so.5 (14.4.2: libsox.so.3), so its users are rebuilt.
SOX_VERSION=14.9.0.1
SOX_TAR="sox_ng-${SOX_VERSION}.tar.gz"
SOX_SHA256=0e17171b4a4963f431419c234ea81612bb4c5d2d44d934954abc0e4498d8863b
SOX_SITE="https://codeberg.org/sox_ng/sox_ng/releases/download/sox_ng-${SOX_VERSION}"
if download_step; then
    download_urls "$SOX_TAR" "$SOX_SHA256" \
        "$SOX_SITE/$SOX_TAR"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/sox.pc" ] || [ "$(pkg-config --modversion sox)" != "$SOX_VERSION" ]; }; }; then
    start_build
    # remove SoX 14.4.2 (libsox.so.3, sox.h, sox.pc): --enable-replace turns them into links
    rm -f "$SDK_HOME"/lib/libsox.* "$SDK_HOME"/lib/pkgconfig/sox.pc "$SDK_HOME"/include/sox.h
    untar "$SRC_PATH/$SOX_TAR"
    pushd "sox_ng-${SOX_VERSION}"
    # --without-opus: sox_ng's Opus reader (src/opus.c) is GPL 2.0 only, which the packages, GPL 3.0
    # as a whole (OpenSSL, Apache 2.0, in the same plug-in), can't include;
    # --without-ffmpeg: don't run an ffmpeg command for the formats that libsox can't read (new in
    # sox_ng; SoX 14.4.2 had no such fallback);
    # the other optional parts are off explicitly, as on macOS and Windows (MacPorts audio/sox,
    # MINGW-packages mingw-w64-sox), so that a library added to the SDK image doesn't change the
    # build: no OpenMP, libltdl, libmagic, LADSPA, FFTW, SpeexDSP, AMR, libdolbyb or libebur128,
    # and no audio output driver (AudioCurve only reads files)
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --enable-shared --disable-static --enable-replace \
        --without-opus --without-ffmpeg \
        --disable-openmp --without-libltdl --without-magic --without-ladspa --without-fftw --without-speexdsp \
        --without-amrwb --without-amrnb --without-dolbyb --without-ebur128 \
        --without-alsa --without-ao --without-pulseaudio --without-sndio --without-oss --without-sunaudio
    make -j${MKJOBS}
    make install
    popd
    rm -rf "sox_ng-${SOX_VERSION}"
    end_build
fi
