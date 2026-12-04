#!/bin/bash

# Install readline
# see http://www.linuxfromscratch.org/lfs/view/development/chapter08/readline.html
READLINE_VERSION=8.3
READLINE_VERSION_MAJOR=8 # ${READLINE_VERSION%.*}
READLINE_TAR="readline-${READLINE_VERSION}.tar.gz"
READLINE_SHA256=fe5383204467828cd495ee8d1d3c037a7eba1389c22bc6a041f627976f9061cc
READLINE_SITE="https://ftp.gnu.org/gnu/readline"
# readline's official patches, readline83-001 to readline83-006 (8.3.006), applied in order as
# MacPorts does: the sha256 of each, in order
READLINE_PATCH_SHA256=(
    21f0a03106dbe697337cd25c70eb0edbaa2bdb6d595b45f83285cdd35bac84de
    e27364396ba9f6debf7cbaaf1a669e2b2854241ae07f7eca74ca8a8ba0c97472
    72dee13601ce38f6746eb15239999a7c56f8e1ff5eb1ec8153a1f213e4acdb29
    1f189c4566aa35950964647b9ec3be1a821e42b86048129c63eb7f9d4d2f5a74
    5481adbe161c9f6ba972c74db9e18c7aa351d3df3035cc4a673a1aa06247d1c6
    4ebd261a608287796e171af0ea9af5a1e3122e46672accda2484b6698c47c1a4
)
READLINE_PATCHLEVEL=$(printf %03d "${#READLINE_PATCH_SHA256[@]}")
READLINE_PATCH_SITE="${READLINE_SITE}/readline-${READLINE_VERSION}-patches"
READLINE_PATCHES=( )
for i in "${!READLINE_PATCH_SHA256[@]}"; do
    READLINE_PATCHES+=("readline${READLINE_VERSION//./}-$(printf %03d $((i + 1)))")
done
if download_step; then
    download "$READLINE_SITE" "$READLINE_TAR" "$READLINE_SHA256"
    for i in "${!READLINE_PATCHES[@]}"; do
        download "$READLINE_PATCH_SITE" "${READLINE_PATCHES[$i]}" "${READLINE_PATCH_SHA256[$i]}"
    done
fi
# the version and patch level that were built (the patches don't change the library name)
READLINE_STAMP="$SDK_HOME/share/readline-version"
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/libreadline.so.${READLINE_VERSION_MAJOR}" ] || [ "$(cat "$READLINE_STAMP" 2>/dev/null)" != "${READLINE_VERSION}.${READLINE_PATCHLEVEL}" ]; }; }; then
    start_build
    untar "$SRC_PATH/$READLINE_TAR"
    pushd "readline-${READLINE_VERSION}"
    for p in "${READLINE_PATCHES[@]}"; do
        patch -p0 -i "$SRC_PATH/$p"
    done
    sed -i '/MV.*old/d' Makefile.in
    sed -i '/{OLDSUFF}/c:' support/shlib-install
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME"
    make -j${MKJOBS} SHLIB_LIBS="-L${SDK_HOME}/lib -lncursesw"
    make install
    popd
    rm -rf "readline-${READLINE_VERSION}"
    mkdir -p "$(dirname "$READLINE_STAMP")"
    echo "${READLINE_VERSION}.${READLINE_PATCHLEVEL}" > "$READLINE_STAMP"
    end_build
fi
