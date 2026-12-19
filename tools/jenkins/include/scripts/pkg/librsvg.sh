#!/bin/bash

# Install librsvg (without vala support)
# see http://www.linuxfromscratch.org/blfs/view/systemd/general/librsvg.html
# Rust comes from rust-toolset (see the Dockerfile generation in build-Linux-sdk.sh).
# 2.52 or later is needed by openfx-arena's ReadSVG for the exact document size
# (rsvg_handle_get_intrinsic_size_in_pixels). 2.59 and later build with meson and cargo-c
# (cargo-cbuild); 2.63 needs Rust 1.92 or later. The 2.58 series got no fix for CVE-2026-96889.
# The library keeps its name and SONAME (librsvg-2.so.2) and its pkg-config name (librsvg-2.0).
# The tarball doesn't vendor the Rust crates: cargo downloads them (the versions of Cargo.lock).
# The options are those of MSYS2's mingw-w64-librsvg (the Windows packages): no AVIF (dav1d),
# no GDK-Pixbuf loader, no introspection, no vala, no docs.
LIBRSVG_VERSION=2.63.5
LIBRSVG_VERSION_SHORT=${LIBRSVG_VERSION%.*}
LIBRSVG_TAR="librsvg-${LIBRSVG_VERSION}.tar.xz"
LIBRSVG_SHA256=66c5f04477d5a7b12da2d14fc7d7f4773b43ad3db77746d97d5d4c53c9858b2d
LIBRSVG_SITE="https://download.gnome.org/sources/librsvg/${LIBRSVG_VERSION_SHORT}"
# cargo-c (cargo-cbuild, cargo-cinstall), a build tool only: upstream's static (musl) binaries,
# unpacked in the build directory, not installed in the SDK.
CARGO_C_VERSION=0.10.28
case "${ARCH:-}" in
    x86_64) CARGO_C_TARGET=x86_64-unknown-linux-musl; CARGO_C_SHA256=debde8114216946e3f48cd8ec0c92e79734ec728baacd73e99d2889b56f18b3b ;;
    aarch64) CARGO_C_TARGET=aarch64-unknown-linux-musl; CARGO_C_SHA256=8a04c74e5e430a8d508142cdbe6174583b9f268f16904484484d75bbffcb01c0 ;;
    *) CARGO_C_TARGET=""; CARGO_C_SHA256="" ;;
esac
CARGO_C_TAR="cargo-c-${CARGO_C_VERSION}-${CARGO_C_TARGET}.tar.gz"
CARGO_C_URL="https://github.com/lu-zero/cargo-c/releases/download/v${CARGO_C_VERSION}/cargo-c-${CARGO_C_TARGET}.tar.gz"
if download_step; then
    download "$LIBRSVG_SITE" "$LIBRSVG_TAR" "$LIBRSVG_SHA256"
    if [ -n "$CARGO_C_TARGET" ]; then
        download_urls "$CARGO_C_TAR" "$CARGO_C_SHA256" "$CARGO_C_URL"
    fi
fi
if build_step && { force_build || { [ "${REBUILD_SVG:-}" = "1" ]; }; }; then
    rm -rf "$SDK_HOME"/include/librsvg* "$SDK_HOME"/lib/librsvg* "$SDK_HOME"/lib/pkgconfig/librsvg* || true
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/librsvg-2.0.pc" ] || [ "$(pkg-config --modversion librsvg-2.0)" != "$LIBRSVG_VERSION" ]; }; }; then
    start_build
    if [ -z "$CARGO_C_TARGET" ]; then
        (>&2 echo "Error: no cargo-c binary for ${ARCH:-}: add it to pkg/librsvg.sh")
        exit 1
    fi
    if ! command -v cargo > /dev/null; then
        if [ ! -s "$HOME/.cargo/env" ]; then
            (>&2 echo "Error: librsvg requires rust. Please install rust by executing:")
            (>&2 echo "$SDK_HOME/bin/curl https://sh.rustup.rs -sSf | sh")
            exit 1
        fi
        source "$HOME/.cargo/env"
    fi
    if [ "$ARCH" = "x86_64" ]; then
        RUSTFLAGS="-C target-cpu=x86-64"
    else
        RUSTFLAGS="-C target-cpu=generic"
    fi
    export RUSTFLAGS
    # remove the previous build first (2.58's libtool files and librsvg-2.so.2.58.5)
    rm -rf "$SDK_HOME"/include/librsvg-2.0 "$SDK_HOME"/lib/librsvg-2.* "$SDK_HOME"/lib/pkgconfig/librsvg-2.0.pc
    mkdir -p cargo-c-bin
    tar -C cargo-c-bin -xzf "$SRC_PATH/$CARGO_C_TAR"
    CARGO_C_BIN="$PWD/cargo-c-bin"
    untar "$SRC_PATH/$LIBRSVG_TAR"
    pushd "librsvg-${LIBRSVG_VERSION}"
    # Fetch the crates first, without the SDK's libraries: a system cargo (e.g. rust-toolset)
    # uses the system libcurl, which may not work with them. Then build offline, with the SDK's
    # libraries (the linker must find the SDK's glib, not the system one).
    env -u LD_LIBRARY_PATH cargo fetch --locked
    export CARGO_NET_OFFLINE=true
    env PATH="$CARGO_C_BIN:$PATH" CFLAGS="$BF" CXXFLAGS="$BF" meson setup _build --prefix="$SDK_HOME" --libdir=lib \
        --buildtype=release -Ddefault_library=shared -Davif=disabled -Ddocs=disabled -Dintrospection=disabled \
        -Dpixbuf=enabled -Dpixbuf-loader=disabled -Drsvg-convert=enabled -Dtests=false -Dvala=disabled
    env PATH="$CARGO_C_BIN:$PATH" meson compile -C _build -j "${MKJOBS}"
    env PATH="$CARGO_C_BIN:$PATH" meson install -C _build
    popd
    rm -rf "librsvg-${LIBRSVG_VERSION}" cargo-c-bin
    end_build
fi
