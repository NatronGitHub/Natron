#!/bin/bash

# Install Qt6 (the qt6 flavour of the SDK, SDK_FLAVOUR=qt6 in build-Linux-sdk.sh)
# see https://doc.qt.io/qt-6/linux-building.html
# The latest Qt 6.x release (6.12.1 today), not the VFX Reference Platform's Qt 6.8, whose LTS patch
# releases reach open source months after the commercial ones (the guidelines, "CI and packages"):
# the same release as MacPorts' qt6 (the macOS qt6 SDK) and MSYS2's qt6-base, and as PySide6
# (pkg/pyside6.sh). Only the repositories of the Qt modules that the packages ship
# (tools/jenkins/qt-modules.sh, #2311): qtbase (Core, Gui, Widgets, Network, Concurrent, DBus,
# PrintSupport, Xml, OpenGL, OpenGLWidgets, the xcb platform plug-in) and qttools (UiTools, for
# PySide6's QtUiTools), each from its own tarball. Without qtdeclarative, PySide6 is built without
# libpyside6qml. No Natron patch: Qt 6 has the QMenu fix of QTBUG-57849 (which Natron's Menu applies
# with Qt 5, Gui/Menu.cpp), and its QMutex uses futexes.
QT6_REPOSITORIES="qtbase qttools"
QT6_VERSION=6.12.1
QT6_VERSION_SHORT=${QT6_VERSION%.*}
QT6_SITE="https://download.qt.io/official_releases/qt/${QT6_VERSION_SHORT}/${QT6_VERSION}/submodules"
# "<repository> <sha256>" of each tarball (the .sha256 files next to them)
QT6_TARS=(
    "qtbase cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53"
    "qttools 0d3d1a7eba32d1477f36211fb527c2c75f60cb10f3ddc41fdb804fd94147b640"
)
qt6_tar() { echo "$1-everywhere-src-${QT6_VERSION}.tar.xz"; }

if download_step; then
    for t in "${QT6_TARS[@]}"; do
        read -r r sha <<< "$t"
        download "$QT6_SITE" "$(qt6_tar "$r")" "$sha"
    done
fi
if build_step && { force_build || { [ "${REBUILD_QT6:-}" = "1" ]; }; }; then
    rm -rf "$QT6PREFIX"
fi
if dobuild; then
    export QTDIR="$QT6PREFIX"
fi
qt6_config_version() { echo "$QT6PREFIX/lib/cmake/Qt6Core/Qt6CoreConfigVersion.cmake"; }
if build_step && { force_build || [ ! -s "$(qt6_config_version)" ] || ! grep -qF "set(PACKAGE_VERSION \"$QT6_VERSION\")" "$(qt6_config_version)" || openssl_changed qt6; }; then
    start_build
    for r in $QT6_REPOSITORIES; do
        untar "$SRC_PATH/$(qt6_tar "$r")"
    done
    # qtbase (-no-pch: the precompiled headers use several GB of disk space)
    pushd "qtbase-everywhere-src-${QT6_VERSION}"
    mkdir _build
    pushd _build
    # The SDK's pkg-config searches only the SDK, but the xcb plug-in's X11, xcb and xkbcommon
    # libraries are the system's (YUM_XCB in build-Linux-sdk.sh): without the system directories,
    # Qt finds no x11.pc or xkbcommon-x11.pc, xkbcommon_x11 is off and -xcb fails. They come
    # after the SDK's, so that the SDK's libraries still win.
    env CFLAGS="$BF" CXXFLAGS="$BF" PKG_CONFIG_PATH="$PKG_CONFIG_PATH:/usr/lib64/pkgconfig:/usr/share/pkgconfig" \
        ../configure -prefix "$QT6PREFIX" \
            -sysconfdir /etc/xdg                      \
            -release                                  \
            -opensource                               \
            -confirm-license                          \
            -dbus-linked                              \
            -openssl-linked                           \
            -system-harfbuzz                          \
            -system-sqlite                            \
            -nomake examples                          \
            -nomake tests                             \
            -no-pch                                   \
            -no-rpath                                 \
            -xcb                                      \
            -xkbcommon                                \
            -- -DCMAKE_PREFIX_PATH="$SDK_HOME" -DOPENSSL_ROOT_DIR="$SDK_HOME"
    cmake --build . --parallel "${MKJOBS}"
    cmake --install .
    popd
    popd
    # The X11 platform plug-in, which Natron needs: -xcb makes configure fail if its
    # dependencies are missing, but check that it was built and installed.
    if [ ! -s "$QT6PREFIX/plugins/platforms/libqxcb.so" ] || [ ! -s "$QT6PREFIX/lib/libQt6XcbQpa.so.6" ]; then
        (>&2 echo "Error: the Qt6 xcb platform plug-in ($QT6PREFIX/plugins/platforms/libqxcb.so) was not built.")
        exit 1
    fi
    # qttools: only the UiTools library, Designer (which UiTools is built with) and qdbus; not
    # the other tools, nor qdoc (which needs libclang)
    pushd "qttools-everywhere-src-${QT6_VERSION}"
    mkdir _build
    pushd _build
    env CFLAGS="$BF" CXXFLAGS="$BF" "$QT6PREFIX/bin/qt-configure-module" .. -- \
        -DFEATURE_assistant=OFF -DFEATURE_linguist=OFF -DFEATURE_qdoc=OFF -DFEATURE_clang=OFF \
        -DFEATURE_pixeltool=OFF -DFEATURE_qtdiag=OFF -DFEATURE_qtplugininfo=OFF \
        -DFEATURE_distancefieldgenerator=OFF -DFEATURE_kmap2qmap=OFF -DFEATURE_qev=OFF \
        -DFEATURE_qtattributionsscanner=OFF
    cmake --build . --parallel "${MKJOBS}"
    cmake --install .
    popd
    popd
    if [ ! -s "$QT6PREFIX/lib/libQt6UiTools.so.6" ]; then
        (>&2 echo "Error: Qt6 UiTools ($QT6PREFIX/lib/libQt6UiTools.so.6) was not built.")
        exit 1
    fi
    for r in $QT6_REPOSITORIES; do
        rm -rf "$r-everywhere-src-${QT6_VERSION}"
    done
    openssl_record qt6
    end_build
fi
