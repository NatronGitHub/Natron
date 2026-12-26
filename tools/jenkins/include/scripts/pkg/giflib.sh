#!/bin/bash

# Install giflib
# see http://www.linuxfromscratch.org/blfs/view/svn/general/giflib.html
# giflib 6 keeps the SONAME libgif.so.7. Its only API change is EGifSpew(), which gets an
# ErrorCode argument, and nothing in the SDK encodes with giflib (OpenImageIO, libwebp and libjxl
# only decode).
GIFLIB_VERSION=6.1.3
GIFLIB_TAR="giflib-${GIFLIB_VERSION}.tar.gz"
GIFLIB_SHA256=b65b66b99f0424b93525f987386f22fc5efb9da2bfc92ad4a532249aaffbab0e
GIFLIB_SITE="https://downloads.sourceforge.net/project/giflib/giflib-${GIFLIB_VERSION%%.*}.x"
# the installed version, from gif_lib.h (giflib installs no pkg-config file)
giflib_installed_version() {
    awk '/^#define GIFLIB_(MAJOR|MINOR|RELEASE) /{v = v (v == "" ? "" : ".") $3} END{print v}' "$SDK_HOME/include/gif_lib.h" 2>/dev/null
}
if download_step; then
    # Debian's copy of the release tarball first (the same file), then SourceForge
    download_urls "$GIFLIB_TAR" "$GIFLIB_SHA256" \
        "https://deb.debian.org/debian/pool/main/g/giflib/giflib_${GIFLIB_VERSION}.orig.tar.gz" \
        "$GIFLIB_SITE/$GIFLIB_TAR"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/libgif.so" ] || [ "$(giflib_installed_version)" != "$GIFLIB_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$GIFLIB_TAR"
    pushd "giflib-${GIFLIB_VERSION}"
    # only the shared library and its header: "make" and "make install" would also build the
    # utilities and the documentation (which needs xmlto), and install libutil.
    # The Makefile appends to CFLAGS ("CFLAGS +="), so $BF goes in the environment.
    env CFLAGS="$BF" make -j${MKJOBS} libgif.so
    env CFLAGS="$BF" make PREFIX="$SDK_HOME" install-include install-shared-lib
    popd
    rm -rf "giflib-${GIFLIB_VERSION}"
    end_build
fi
