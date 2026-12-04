#!/bin/bash

# install flex (for SeExpr)
# see http://www.linuxfromscratch.org/lfs/view/development/chapter08/flex.html
FLEX_VERSION=2.7.12
FLEX_TAR="flex-${FLEX_VERSION}.tar.gz"
FLEX_SHA256=4a9de7f658d6e6c07cc6d309a6bb99395db0d1980a03ff05255126c070142c99
FLEX_SITE="https://github.com/westes/flex/releases/download/v${FLEX_VERSION}"
if download_step; then
    download "$FLEX_SITE" "$FLEX_TAR" "$FLEX_SHA256"
    #download_github westes flex "${FLEX_VERSION}" v "${FLEX_TAR}"
fi
# (the version check updates an existing SDK)
if build_step && { force_build || { [ ! -s "$SDK_HOME/bin/flex" ] || [ "$("$SDK_HOME/bin/flex" --version)" != "flex $FLEX_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$FLEX_TAR"
    pushd "flex-${FLEX_VERSION}"
    # First, fix a problem introduced with glibc-2.26:
    sed -i "/math.h/a #include <malloc.h>" src/flexdef.h
    HELP2MAN=true ./configure --prefix="$SDK_HOME"
    make -j${MKJOBS}
    make install
    popd
    rm -rf "flex-${FLEX_VERSION}"
    end_build
fi
