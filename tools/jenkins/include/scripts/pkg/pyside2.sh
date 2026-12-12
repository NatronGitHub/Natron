#!/bin/bash

# Install pyside2
# see https://pypi.org/project/PySide2/
#
# PySide2 is built from source (shiboken2 module and generator, PySide2 modules,
# headers, typesystems and CMake config files, as needed to build Natron): PyPI has no
# PySide2 wheel for Python 3.11 (pkg/python3.sh), and its wheels have no shiboken2 generator.
# The source build needs libclang, installed by the Dockerfile: on Rocky Linux 9, EPEL's
# clang19-devel/llvm19-devel (in /usr/lib64/llvm19), because AppStream's clang 22 is too
# recent for shiboken2 5.15.19 (see SHIBOKEN2_CLANG_VERSION in build-Linux-sdk.sh).
# the latest open-source 5.15 release
PYSIDE2_VERSION="5.15.19"
PYSIDE2_SHA256=c5640f5fc754522d4ac4b21af89d9922f7146fd32ab62d3494f58c7c7055d4c5
PYSIDE2_TAR="pyside-setup-opensource-src-${PYSIDE2_VERSION}.tar.xz"
PYSIDE2_SITE="https://download.qt.io/official_releases/QtForPython/pyside2/PySide2-${PYSIDE2_VERSION}-src"

if download_step; then
    download "$PYSIDE2_SITE" "$PYSIDE2_TAR" "$PYSIDE2_SHA256"
fi
PYSIDE2_SHIBOKEN2="$SDK_HOME/bin/shiboken2"
if build_step && { force_build || [ ! -x "$PYSIDE2_SHIBOKEN2" ] || [ "$("$PYSIDE2_SHIBOKEN2" --version | head -1 | sed -e 's/^.* v\([^ ]*\)/\1/')" != "$PYSIDE2_VERSION" ]; }; then
    start_build
    # shiboken2 must find clang's builtin headers (stddef.h...), also when building
    # Natron: the Dockerfile sets LLVM_INSTALL_DIR in the SDK image too.
    export LLVM_INSTALL_DIR="${LLVM_INSTALL_DIR:-/usr}"
    untar "$SRC_PATH/$PYSIDE2_TAR"
    pushd "pyside-setup-opensource-src-${PYSIDE2_VERSION}"
    # libclang >= 16 support (PYSIDE-2288), backported from shiboken6 to 5.15 by
    # openSUSE, from nixpkgs c1834898eb (pkgs/development/python-modules/pyside2).
    # Without them, the generated QtGui wrappers don't compile, e.g.
    # "'DragMove' is not a member of 'QOpenGLShader'". The order matters.
    for p in "$INC_PATH"/patches/pyside2/shiboken2-clang-*.patch; do
        patch -Np1 -i "$p"
    done
    mkdir _build
    pushd _build
    # It's OK to install in $SDK_HOME and not $QT5PREFIX, even if it's qt5-specific,
    # because PySide2 only works with Qt5 anyway.
    # Only the PySide modules that the packages ship (the ones that link only the Qt modules
    # of tools/jenkins/qt-modules.sh, #2311). Modules that are not in the SDK's Qt5 are skipped.
    cmake .. -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" \
        -DCMAKE_PREFIX_PATH="$QT5PREFIX;$SDK_HOME" \
        -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" -DPYTHON_EXECUTABLE="$PY3_EXE" -DBUILD_TESTS=OFF \
        -DMODULES="Core;Gui;Widgets;PrintSupport;Network;Concurrent;OpenGLFunctions;Svg;Xml;UiTools" \
        -GNinja
    # The shiboken2 Python module first: the <Module>_pyi targets import it, but depend only on
    # their module (add_dependencies in sources/pyside2/cmake/Macros/PySideModules.cmake), so a
    # parallel build may run generate_pyi.py while shiboken2.cpython-*.so is being linked
    # ("ImportError: ... shiboken2.cpython-311-x86_64-linux-gnu.so: file too short").
    ninja -j"${MKJOBS}" shibokenmodule
    ninja -j"${MKJOBS}"
    ninja install
    popd
    popd
    rm -rf "pyside-setup-opensource-src-${PYSIDE2_VERSION}"
    # Also install QtPy for better forward-compatibility https://github.com/NatronGitHub/Natron/pull/687
    # (it was installed with PySide 1.2.4 when that was also built for Python 3)
    # (with the sha256 of its PyPI wheel, as tools/tart/provision.sh)
    printf '%s\n' "qtpy==1.11.2 --hash=sha256:83c502973e9fdd7b648d8267a421229ea3d9a0651c22e4c65a4d9228479c39b6" > qtpy-requirements.txt
    "$PY3_EXE" -m pip install --require-hashes --only-binary :all: -r qtpy-requirements.txt
    rm qtpy-requirements.txt
    end_build
fi
