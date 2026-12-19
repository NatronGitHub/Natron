#!/bin/bash

# Install libraw
# see http://www.linuxfromscratch.org/blfs/view/svn/general/libraw.html
# LibRaw 0.19+ dropped the GPL demosaic packs: patch-libraw-0.22.3-gpl-demosaic-packs.diff restores them
# (from https://github.com/devernay/LibRaw/commit/56970694). When bumping LIBRAW_VERSION, check that
# the patch still applies and that "make check" (tests/demosaic_test) reports the packs.
# patch-libraw-0.22.3-half-size-centre.diff: half-size output with the three colours at the middle of each 2x2
# block: R and B interpolated there for 2x2 Bayer images; for Fuji X-Trans images, each colour interpolated linearly
# there from its nearest sites (the Delaunay triangle around the middle of the block)
# (https://github.com/NatronGitHub/openfx-io/issues/702).
# patch-libraw-0.22.3-cve-2026.diff: upstream fixes for CVE-2026-135167, -135177, -150694 and -150718 (no release
# has them yet); patch-libraw-0.22.3-cve-2026-135176.diff: Natron's fix for CVE-2026-135176 (LibRaw issue 894,
# no upstream fix yet). Drop them when LibRaw releases the fixes.
# The GPL builds use libraw-gpl3 (both packs: GPL 3.0 or later), the COMMERCIAL ones libraw-lgpl.
LIBRAW_VERSION=0.22.3
# recorded in $SDK_HOME/share/natron-sdk/libraw.version: a change rebuilds LibRaw (and OpenImageIO)
# in an existing SDK ("+gpl3": the GPL builds moved from libraw-gpl2 to libraw-gpl3; "+halfcentre2":
# patch-libraw-0.22.3-half-size-centre.diff, with X-Trans; "+cve2026": the CVE-2026 patches)
LIBRAW_SDK_VERSION="${LIBRAW_VERSION}+gpl3+halfcentre2+cve2026"
LIBRAW_PACKS_VERSION=0.18.8
LIBRAW_TAR="LibRaw-${LIBRAW_VERSION}.tar.gz"
LIBRAW_SHA256=789f3c33466210a1a0907f747a97c715d21bbf4af712f257fcbbd90111b227e4
LIBRAW_DEMOSAIC_PACK_GPL2="LibRaw-demosaic-pack-GPL2-${LIBRAW_PACKS_VERSION}.tar.gz"
LIBRAW_DEMOSAIC_PACK_GPL2_SHA256=0b24bcf7bbb5d13fde58bb071f94dc9354be09bc44b2bba0698493065e99f8da
LIBRAW_DEMOSAIC_PACK_GPL3="LibRaw-demosaic-pack-GPL3-${LIBRAW_PACKS_VERSION}.tar.gz"
LIBRAW_DEMOSAIC_PACK_GPL3_SHA256=ffd6916cd66c8101e4e6b589799f256c897748d2fd2486aa34c3705146dbc701
LIBRAW_SITE="https://www.libraw.org/data"
if download_step; then
    download "$LIBRAW_SITE" "$LIBRAW_TAR" "$LIBRAW_SHA256"
    download "$LIBRAW_SITE" "$LIBRAW_DEMOSAIC_PACK_GPL2" "$LIBRAW_DEMOSAIC_PACK_GPL2_SHA256"
    download "$LIBRAW_SITE" "$LIBRAW_DEMOSAIC_PACK_GPL3" "$LIBRAW_DEMOSAIC_PACK_GPL3_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_LIBRAW:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/libraw-gpl3 || true
    rm -rf "$SDK_HOME"/libraw-gpl2 || true
    rm -rf "$SDK_HOME"/libraw-lgpl || true
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/libraw-gpl3/lib/pkgconfig/libraw.pc" ] || [ "$(env PKG_CONFIG_PATH=$SDK_HOME/libraw-gpl3/lib/pkgconfig:$PKG_CONFIG_PATH pkg-config --modversion libraw)" != "$LIBRAW_VERSION" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/libraw.version" 2>/dev/null)" != "$LIBRAW_SDK_VERSION" ]; }; }; then
    start_build
    # remove the previous build (e.g. libraw_r.so.16 of 0.18) before installing the new one
    rm -rf "$SDK_HOME"/libraw-gpl3 "$SDK_HOME"/libraw-gpl2 "$SDK_HOME"/libraw-lgpl
    # make check must also report the expected demosaic packs
    check_packs() { grep -q "GPL2: $1, GPL3: $2" tests/demosaic_test.log || { cat tests/demosaic_test.log; echo "Error: expected GPL2: $1, GPL3: $2"; exit 1; }; }
    untar "$SRC_PATH/$LIBRAW_TAR"
    pushd "LibRaw-${LIBRAW_VERSION}"
    untar "$SRC_PATH/$LIBRAW_DEMOSAIC_PACK_GPL2"
    untar "$SRC_PATH/$LIBRAW_DEMOSAIC_PACK_GPL3"
    patch -p1 -i "$INC_PATH/patches/LibRaw/patch-libraw-${LIBRAW_VERSION}-gpl-demosaic-packs.diff"
    patch -p1 -i "$INC_PATH/patches/LibRaw/patch-libraw-${LIBRAW_VERSION}-half-size-centre.diff"
    patch -p1 -i "$INC_PATH/patches/LibRaw/patch-libraw-${LIBRAW_VERSION}-cve-2026.diff"
    patch -p1 -i "$INC_PATH/patches/LibRaw/patch-libraw-${LIBRAW_VERSION}-cve-2026-135176.diff"
    autoreconf -fi
    LIBRAW_PACK_GPL2_DIR="$PWD/LibRaw-demosaic-pack-GPL2-${LIBRAW_PACKS_VERSION}"
    LIBRAW_PACK_GPL3_DIR="$PWD/LibRaw-demosaic-pack-GPL3-${LIBRAW_PACKS_VERSION}"
    # the demosaic packs are off by default (LGPL build); configure fails if an enabled pack is missing
    LGPL_CONF_FLAGS=( --disable-static --enable-shared --enable-lcms --enable-jpeg )
    GPL3_CONF_FLAGS=( "${LGPL_CONF_FLAGS[@]}" --enable-demosaic-pack-gpl2="$LIBRAW_PACK_GPL2_DIR" --enable-demosaic-pack-gpl3="$LIBRAW_PACK_GPL3_DIR" )
    env CFLAGS="$BF" CXXFLAGS="$BF" CPPFLAGS="-D__STDC_LIMIT_MACROS -D__STDC_CONSTANT_MACROS" ./configure --prefix="$SDK_HOME/libraw-gpl3" "${GPL3_CONF_FLAGS[@]}"
    make -j${MKJOBS}
    make check   # tests/demosaic_test: checks which demosaic packs are active
    check_packs yes yes
    make install
    make distclean
    env CFLAGS="$BF" CXXFLAGS="$BF" CPPFLAGS="-D__STDC_LIMIT_MACROS -D__STDC_CONSTANT_MACROS" ./configure --prefix="$SDK_HOME/libraw-lgpl" "${LGPL_CONF_FLAGS[@]}"
    make -j${MKJOBS}
    make check   # tests/demosaic_test: checks which demosaic packs are active
    check_packs no no
    make install
    popd
    rm -rf "LibRaw-${LIBRAW_VERSION}"
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$LIBRAW_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/libraw.version"
    # OpenImageIO must be rebuilt against this libraw-gpl3 (the plugins and OIIO must use the same LibRaw)
    rm -rf "$SDK_HOME/lib/libOpenImage"* "$SDK_HOME/include/OpenImage"* || true
    end_build
fi
