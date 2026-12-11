#!/bin/bash

# Install glib
# see http://www.linuxfromscratch.org/blfs/view/svn/general/glib2.html
# We explicitly disable SElinux, see https://github.com/NatronGitHub/Natron/issues/265
GLIB_VERSION=2.88.3 # requires meson, but also a recent version of binutils
GLIB_VERSION_SHORT=${GLIB_VERSION%.*}
GLIB_TAR="glib-${GLIB_VERSION}.tar.xz"
GLIB_SHA256=ab24d24e698dfa1e408b7bcdb508f4aafc906185a8b8ce72fdf79bbbdc9b383b
GLIB_SITE="https://download.gnome.org/sources/glib/${GLIB_VERSION_SHORT}"
if download_step; then
    download "$GLIB_SITE" "$GLIB_TAR" "$GLIB_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/glib-2.0.pc" ] || [ "$(pkg-config --modversion glib-2.0)" != "$GLIB_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$GLIB_TAR"
    pushd "glib-${GLIB_VERSION}"
    # apply patches from http://www.linuxfromscratch.org/blfs/view/svn/general/glib2.html
    patch -Np1 -i "$INC_PATH/patches/glib/glib-2.60.2-skip_warnings-1.patch"
    mkdir build
    pushd build
    env CFLAGS="$BF" CXXFLAGS="$BF" meson --prefix="$SDK_HOME" --libdir="lib" \
        --buildtype=release \
        -Dman=false -Dgtk_doc=false \
        -Dselinux=disabled -Dtests=false -Dintrospection=disabled \
        -Dsysprof=disabled -Dlibelf=disabled -Ddtrace=disabled -Dsystemtap=disabled \
        ..
    env CFLAGS="$BF" CXXFLAGS="$BF" ninja
    env CFLAGS="$BF" CXXFLAGS="$BF" ninja install
    popd
    popd
    rm -rf "glib-${GLIB_VERSION}"
    end_build
fi
