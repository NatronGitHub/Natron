#!/bin/bash
# install libsndfile (for sox)
# see http://www.linuxfromscratch.org/blfs/view/svn/multimedia/libsndfile.html
LIBSNDFILE_VERSION=1.2.2
# patch-libsndfile-1.2.2-cve-2026.diff: the upstream fixes for CVE-2026-37555, -88372, -88386 and -109828
# (and the CVE-2022-33065 ones they build on), which no release has yet; drop it with the next release.
# recorded in $SDK_HOME/share/natron-sdk/libsndfile.version: a change rebuilds libsndfile in an existing SDK
LIBSNDFILE_SDK_VERSION="${LIBSNDFILE_VERSION}+cve2026"
LIBSNDFILE_TAR="libsndfile-${LIBSNDFILE_VERSION}.tar.xz"
LIBSNDFILE_SHA256=3799ca9924d3125038880367bf1468e53a1b7e3686a934f098b7e1d286cdb80e
#LIBSNDFILE_SITE="http://www.mega-nerd.com/libsndfile/files"
LIBSNDFILE_SITE="https://github.com/libsndfile/libsndfile/releases/download/${LIBSNDFILE_VERSION}"
if download_step; then
    download "$LIBSNDFILE_SITE" "$LIBSNDFILE_TAR" "$LIBSNDFILE_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/sndfile.pc" ] || [ "$(pkg-config --modversion sndfile)" != "$LIBSNDFILE_VERSION" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/libsndfile.version" 2>/dev/null)" != "$LIBSNDFILE_SDK_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$LIBSNDFILE_TAR"
    pushd "libsndfile-${LIBSNDFILE_VERSION}"
    patch -p1 -i "$INC_PATH/patches/libsndfile/patch-libsndfile-${LIBSNDFILE_VERSION}-cve-2026.diff"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --enable-shared --disable-static
    make -j${MKJOBS}
    make install
    popd
    rm -rf "libsndfile-${LIBSNDFILE_VERSION}"
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$LIBSNDFILE_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/libsndfile.version"
    end_build
fi
