#!/bin/bash

# Install openssl
# OpenSSL 4.1, the 4.x series with the longest support (to 2027-11-23,
# https://openssl-library.org/source/), as MSYS2 and the MacPorts overlay's openssl. Its
# libraries are libssl.so.4 and libcrypto.so.4: everything that links them (curl, libarchive,
# cmake, libzip, git, Python, Qt) is built after this step, and rebuilt in an SDK update when the
# OpenSSL major version changes (openssl_changed in build-Linux-sdk.sh). Python (3.11 and 3.13)
# and Qt 5.15 need the patches of pkg/python3.sh and pkg/qt5.sh; Qt 6.12 supports OpenSSL 4.
OPENSSL_VERSION=4.1.1
OPENSSL_TAR="openssl-${OPENSSL_VERSION}.tar.gz"
OPENSSL_SITE="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}"
# Fedora's options (https://src.fedoraproject.org/rpms/openssl) without the weak protocols,
# ciphers and algorithms; installed into lib (not lib64), without the tests or the docs
# (install_sw: libraries, headers, programs; install_ssldirs: the configuration directory)
OPENSSL_CONFIG="--libdir=lib no-tests no-docs enable-camellia enable-seed enable-rfc3779 enable-cms no-mdc2 no-ec2m no-sm2 no-sm4"
OPENSSL_INSTALL_TARGETS="install_sw install_ssldirs"
OPENSSL_SHA256=cb6a1080edd2f71fd0cf785d57df479fe67998aa166151f407cb50e50db8fc62
if download_step; then
    download "$OPENSSL_SITE" "$OPENSSL_TAR" "$OPENSSL_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/openssl.pc" ] || [ "$(env PKG_CONFIG_PATH="$SDK_HOME/lib/pkgconfig:$SDK_HOME/share/pkgconfig" pkg-config --modversion openssl)" != "$OPENSSL_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$OPENSSL_TAR"
    pushd "openssl-$OPENSSL_VERSION"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./config --prefix="$SDK_HOME" shared ${OPENSSL_CONFIG}
    perl configdata.pm --dump
    # no parallel build for openssl < 1.1.0, and it's safer to avoid parallel build
    # for a crypto library anyway:
    # https://github.com/openssl/openssl/issues/5762
    # https://github.com/openssl/openssl/issues/2331
    # https://github.com/openssl/openssl/issues/298
    make
    make ${OPENSSL_INSTALL_TARGETS}
    # OpenSSL 4 has no engines: remove OpenSSL 3's (they link libcrypto.so.3) when updating an SDK.
    # libssl.so.3 and libcrypto.so.3 stay: the OpenSSL users are rebuilt in their own, later steps
    # (openssl_changed), and until then cmake, git and the others still link them and must run; a
    # new SDK has neither.
    rm -rf "$SDK_HOME/lib/engines-3"
    popd
    rm -rf "openssl-$OPENSSL_VERSION"
    end_build
fi
