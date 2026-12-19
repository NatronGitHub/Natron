#!/bin/bash

# Install Python3
# see http://www.linuxfromscratch.org/blfs/view/svn/general/python3.html

# Python 3.11 for the qt5 SDK (with PySide2 5.15.19), Python 3.13 for the qt6 SDK (with
# PySide6 6.12; the Python of the VFX Reference Platform CY2027): see SDK_FLAVOUR in
# build-Linux-sdk.sh.
if [ "${SDK_FLAVOUR:-qt5}" = "qt6" ]; then
    PY3_VERSION=3.13.18
    PY3_SHA256=abb0102e6d4ae027509bcb82327d9dd85515b44a3ba8ad538cfc5e9847029f68
else
    PY3_VERSION=3.11.18
    PY3_SHA256=9120e0a653868f6e3698d36cdd99e5a58903ec9469e448f21d98f7b16d8fa290
fi
PY3_VERSION_SHORT=${PY3_VERSION%.*}
PY3_TAR="Python-${PY3_VERSION}.tar.xz"
PY3_SITE="https://www.python.org/ftp/python/${PY3_VERSION}"

PY3VER="${PY3_VERSION_SHORT}"
PY3VERNODOT=$(echo ${PY3VER:-}| sed 's/\.//')
PY3_EXE=$SDK_HOME/bin/python3
PY3_LIB=$SDK_HOME/lib/libpython${PY3VER}.so
PY3_INC=$SDK_HOME/include/python${PY3VER}
if [ -z "${PYV:-}" ] || [ "$PYV" = "3" ]; then
    PYV=3
    PYVER="${PY3VER}"
    PYVERNODOT="${PY3VERNODOT}"
    PY_EXE="$SDK_HOME/bin/python${PYV}"
    PY_LIB="$SDK_HOME/lib/libpython${PYVER}.so"
    PY_INC="$SDK_HOME/include/python${PYVER}"
    PYTHON_HOME="$SDK_HOME"
    PYTHON_PATH="$SDK_HOME/lib/python${PYVER}"
    PYTHON_INCLUDE="$SDK_HOME/include/python${PYVER}"
    export PYTHON_PATH PYTHON_INCLUDE
fi

if download_step; then
    download "$PY3_SITE" "$PY3_TAR" "$PY3_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/python3.pc" ] || [ "$(pkg-config --modversion python3)" != "$PY3_VERSION_SHORT" ] || openssl_changed python3; }; }; then
    start_build
    untar "$SRC_PATH/$PY3_TAR"
    pushd "Python-${PY3_VERSION}"
    # OpenSSL 4 (pkg/openssl.sh): CPython's OpenSSL 4 support (gh-146207) is only in 3.14 and
    # later. 3.11: the parts of it that its ssl module needs; 3.13: the 3.14 backport
    # (python/cpython#163379), the same patch as MINGW-packages' python3.13 (see each header).
    patch -Np1 -i "$INC_PATH/patches/Python/python-${PY3_VERSION_SHORT}-openssl4.patch"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME" --enable-shared --with-system-expat --with-system-ffi --with-ensurepip=yes --with-ensurepip=yes
    make -j${MKJOBS}
    make install
    if version_gt 3.8 "$PY3_VERSION"; then
        # python 3.7.x
        chmod -v 755 "$SDK_HOME/lib/libpython${PY3_VERSION_SHORT}m.so"
        chmod -v 755 "$SDK_HOME/lib/libpython3.so"
    fi
    # fixed versions (not the latest), with their sha256: pip, setuptools, wheel and packaging, as
    # in the bundles (sdk-common.sh)
    printf '%s\n' "pip==${PYTHON_PIP_VERSION} --hash=sha256:${PYTHON_PIP_WHEEL_SHA256}" "${PYTHON_SETUPTOOLS_REQUIREMENTS[@]}" \
        "$PYTHON_PACKAGING_REQUIREMENT" > python3-requirements.txt
    ${SDK_HOME}/bin/pip${PY3_VERSION_SHORT} install --require-hashes --only-binary :all: -r python3-requirements.txt
    rm python3-requirements.txt
    popd
    rm -rf "Python-${PY3_VERSION}"
    openssl_record python3
    end_build
fi
