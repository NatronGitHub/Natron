#!/bin/bash

# Install libxml2
# see http://www.linuxfromscratch.org/blfs/view/svn/general/libxml2.html
LIBXML2_VERSION=2.15.4
LIBXML2_VERSION_SHORT=${LIBXML2_VERSION%.*}

LIBXML2_TAR="libxml2-${LIBXML2_VERSION}.tar.xz"
LIBXML2_SHA256=98087fd181d9070724f3fbc65c7377db03038eb92bd882374daff44940138821
LIBXML2_SITE="https://download.gnome.org/sources/libxml2/${LIBXML2_VERSION_SHORT}"
# 2.15.4 + the upstream fixes of CVE-2026-137067 and CVE-2026-137069 (xmlTextReader reuse,
# https://gitlab.gnome.org/GNOME/libxml2/-/work_items/1163: three commits on master, not in a
# release yet, see the patch header). Nothing that the packages bundle reuses an xmlTextReader
# (librsvg and openfx-arena parse with fresh contexts), so macOS and Windows keep the unpatched
# 2.15.4. Drop the patch, and the "+cve137069" suffix, with the first release that has the fixes.
LIBXML2_SDK_VERSION="${LIBXML2_VERSION}+cve137069"
LIBXML2_ICU=1 # set to 1 if libxml2 should be compiled with ICU support. This implies things for Qt4 and QtWebkit.
if download_step; then
    download "$LIBXML2_SITE" "$LIBXML2_TAR" "$LIBXML2_SHA256"
fi
if build_step && { force_build || { [ "${REBUILD_XML:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/include/libxml2 "$SDK_HOME"/lib/libxml* "$SDK_HOME"/lib/pkgconfig/libxml* || true
fi
# the patch level is recorded by this script, so that existing SDKs pick up the patched build
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/libxml-2.0.pc" ] || [ "$(pkg-config --modversion libxml-2.0)" != "$LIBXML2_VERSION" ] || [ "$(cat "$SDK_HOME/share/natron-sdk/libxml2.version" 2>/dev/null)" != "$LIBXML2_SDK_VERSION" ]; }; }; then
    REBUILD_XSLT=1
    start_build
    untar "$SRC_PATH/$LIBXML2_TAR"
    pushd "libxml2-${LIBXML2_VERSION}"
    patch -p1 -i "$INC_PATH/patches/libxml2/0001-libxml2-2.15.4-xmlreader-reuse-CVE-2026-137067-137069.patch"
    if [ "$LIBXML2_ICU" -eq 1 ]; then
        icu_flag=--with-icu
    else
        icu_flag=--without-icu
    fi
    #  First fix a problem generating the Python3 module with Python-3.9.0 and later: 
    $GSED -i '/if Py/{s/Py/(Py/;s/)/))/}' python/{types.c,libxml.c}
    #  To ensure that the Python module can be built by Python-3.9.0, run: 
    $GSED -i '/_PyVerify_fd/,+1d' python/types.c
    #  If you are going to run the tests, disable one test that prevents the tests from completing: 
    $GSED -i 's/test.test/#&/' python/tests/tstLastError.py
    # If, and only if, you are using ICU-68.1, fix a build breakage caused by that version by running the following command: 
    # see https://www.mail-archive.com/blfs-dev@lists.linuxfromscratch.org/msg10387.html
    if [ "${ICU_VERSION:-}" = 68.1 ] || [ "${ICU_VERSION:-}" = 68.2 ]; then
        $GSED -i 's/ TRUE/ true/' encoding.c
    fi
    # The Python bindings of libxml2 >= 2.14 are generated from the doxygen XML docs. EL9's
    # doxygen 1.9.1 has no -q option.
    if [ -f doc/Makefile.in ]; then
        $GSED -i 's/$(DOXYGEN) -q /$(DOXYGEN) /' doc/Makefile.in
    fi
    # note: python3 module is necessary for itstool
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --disable-docs --disable-static --enable-shared --with-history $icu_flag --with-python PYTHON="$SDK_HOME/bin/python3" --with-lzma --with-threads
    make -j${MKJOBS}
    make install
    mkdir -p "$SDK_HOME/share/natron-sdk"
    echo "$LIBXML2_SDK_VERSION" > "$SDK_HOME/share/natron-sdk/libxml2.version"
    popd
    rm -rf "libxml2-${LIBXML2_VERSION}"
    end_build
fi
