#!/bin/bash

# Install gdk-pixbuf
# see http://www.linuxfromscratch.org/blfs/view/svn/x/gdk-pixbuf.html
#GDKPIXBUF_VERSION=2.36.12 # last version to compile without meson
GDKPIXBUF_VERSION=2.44.8 # requires meson
# 2.44.8 + the upstream fix efe6586 for CVE-2026-81893 (JPEG ICC profile), see the patch header. The
# JPEG loader is built into libgdk_pixbuf here and on macOS; MSYS2 builds it with the native Windows
# loaders, which leave out io-jpeg.c. Drop the patch, and the "+efe6586" suffix, with the first release
# that contains it.
GDKPIXBUF_SDK_VERSION="${GDKPIXBUF_VERSION}+efe6586"
GDKPIXBUF_VERSION_SHORT=${GDKPIXBUF_VERSION%.*}
GDKPIXBUF_TAR="gdk-pixbuf-${GDKPIXBUF_VERSION}.tar.xz"
GDKPIXBUF_SHA256=919f529512961a12e81cd4b4b466a48c3933469e7f9a310c6513cd4fb252ba3c
GDKPIXBUF_SITE="https://download.gnome.org/sources/gdk-pixbuf/${GDKPIXBUF_VERSION_SHORT}"
if download_step; then
    download "$GDKPIXBUF_SITE" "$GDKPIXBUF_TAR" "$GDKPIXBUF_SHA256"
fi
# the patch level is recorded by this script, so that existing SDKs pick up the patched build
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/gdk-pixbuf-2.0.pc" ] || [ "$(pkg-config --modversion gdk-pixbuf-2.0)" != "$GDKPIXBUF_VERSION" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/gdk-pixbuf.version" 2>/dev/null)" != "$GDKPIXBUF_SDK_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$GDKPIXBUF_TAR"
    pushd "gdk-pixbuf-${GDKPIXBUF_VERSION}"
    patch -p1 -i "$INC_PATH/patches/gdk-pixbuf/0001-gdk-pixbuf-2.44.8-jpeg-icc-CVE-2026-81893-efe6586.patch"
    if version_gt "$GDKPIXBUF_VERSION" 2.36.12; then
        mkdir build
        pushd build

        env CFLAGS="$BF" CXXFLAGS="$BF" meson --prefix="$SDK_HOME" --libdir="lib" \
          --buildtype=release \
          -Dtiff=disabled -Dman=false -Dgtk_doc=false \
          -Dglycin=disabled -Dandroid=disabled -Dintrospection=disabled -Dtests=false -Dinstalled_tests=false -Dthumbnailer=disabled \
          ..
        env CFLAGS="$BF" CXXFLAGS="$BF" ninja
        env CFLAGS="$BF" CXXFLAGS="$BF" ninja install
        popd
    else
        env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --disable-docs --disable-static --enable-shared --without-libtiff
        make -j${MKJOBS}
        make install
    fi
    popd
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$GDKPIXBUF_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/gdk-pixbuf.version"
    rm -rf "gdk-pixbuf-${GDKPIXBUF_VERSION}"
    end_build
fi
