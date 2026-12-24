#!/bin/bash

# Install pyside6 (the qt6 flavour of the SDK, SDK_FLAVOUR=qt6 in build-Linux-sdk.sh)
# see https://pypi.org/project/PySide6/
#
# PySide6 is built from source (shiboken6 module and generator, PySide6 modules, headers,
# typesystems and CMake config files, as needed to build Natron): the PyPI wheels have no
# shiboken6 generator, and are built against their own Qt. The release of the SDK's Qt
# (pkg/qt6.sh), as on macOS (tools/MacPorts/python/py-pyside6). The source build needs libclang
# (PySide6 6.12 supports libclang 16 to 23), installed by the Dockerfile (EPEL's
# clang19-devel/llvm19-devel, in /usr/lib64/llvm19: see SHIBOKEN2_CLANG_VERSION in
# build-Linux-sdk.sh).
PYSIDE6_VERSION="6.12.1"
PYSIDE6_SHA256=0aa1cc6fccad1a3d326c01a793597d2c7cc9c81a9da2c2dd37e5d0bab04f2300
PYSIDE6_TAR="pyside-setup-everywhere-src-${PYSIDE6_VERSION}.tar.xz"
PYSIDE6_SITE="https://download.qt.io/official_releases/QtForPython/pyside6/PySide6-${PYSIDE6_VERSION}-src"

if download_step; then
    download "$PYSIDE6_SITE" "$PYSIDE6_TAR" "$PYSIDE6_SHA256"
fi
PYSIDE6_SHIBOKEN6="$SDK_HOME/bin/shiboken6"
if build_step && { force_build || [ ! -x "$PYSIDE6_SHIBOKEN6" ] || [ "$("$PYSIDE6_SHIBOKEN6" --version | head -1 | sed -e 's/^.* v\([^ ]*\)/\1/')" != "$PYSIDE6_VERSION" ]; }; then
    start_build
    # shiboken6 must find clang's builtin headers (stddef.h...), also when building
    # Natron: the Dockerfile sets LLVM_INSTALL_DIR in the SDK image too.
    export LLVM_INSTALL_DIR="${LLVM_INSTALL_DIR:-/usr}"
    untar "$SRC_PATH/$PYSIDE6_TAR"
    pushd "pyside-setup-everywhere-src-${PYSIDE6_VERSION}"
    mkdir _build
    pushd _build
    # In $SDK_HOME, not $QT6PREFIX, as PySide2 in the qt5 SDK.
    # Only the PySide modules that the packages ship (the ones that link only the Qt modules
    # of tools/jenkins/qt-modules.sh, #2311). NO_QT_TOOLS: pyside-tools without copies of Qt's
    # tools (designer, uic, rcc...).
    cmake .. -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" \
        -DCMAKE_PREFIX_PATH="$QT6PREFIX;$SDK_HOME" \
        -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" -DPython_EXECUTABLE="$PY3_EXE" -DBUILD_TESTS=OFF \
        -DNO_QT_TOOLS=yes \
        -DMODULES="Core;Gui;Widgets;Network;Concurrent;DBus;OpenGL;OpenGLWidgets;PrintSupport;Xml;UiTools" \
        -GNinja
    # the shiboken6 Python module first, as for PySide2 (pkg/pyside2.sh): the <Module>_pyi
    # targets import it
    ninja -j"${MKJOBS}" shibokenmodule
    ninja -j"${MKJOBS}"
    ninja install
    # the CMake packages that Natron's Qt 6 build finds (RB-2.7's CMakeLists.txt: Shiboken6Tools,
    # PySide6::pyside6, Shiboken6::libshiboken), as tools/tart/provision.sh checks on macOS
    for c in PySide6/PySide6Config Shiboken6/Shiboken6Config Shiboken6Tools/Shiboken6ToolsConfig; do
        if [ ! -f "$SDK_HOME/lib/cmake/$c.cmake" ]; then
            (>&2 echo "Error: PySide6 installed no $SDK_HOME/lib/cmake/$c.cmake, which Natron's CMake build needs.")
            exit 1
        fi
    done
    popd
    popd
    rm -rf "pyside-setup-everywhere-src-${PYSIDE6_VERSION}"
    # QtPy 2 (QtPy 1 has no PySide6), with the sha256 of its PyPI wheel, as tools/tart/provision.sh
    printf '%s\n' "qtpy==2.4.3 --hash=sha256:72095afe13673e017946cc258b8d5da43314197b741ed2890e563cf384b51aa1" > qtpy-requirements.txt
    "$PY3_EXE" -m pip install --require-hashes --only-binary :all: --no-deps -r qtpy-requirements.txt
    rm qtpy-requirements.txt
    "$PY3_EXE" -c "import PySide6.QtCore, PySide6.QtGui, PySide6.QtWidgets, PySide6.QtUiTools, qtpy.QtCore; print('PySide6', PySide6.__version__, 'Qt', PySide6.QtCore.qVersion())"
    end_build
fi
