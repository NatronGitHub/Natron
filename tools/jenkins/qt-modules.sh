# shellcheck shell=bash
# The Qt modules that the Natron packages ship (#2311), one list for the three packagers:
# build-OSX-installer.sh (the DMG), build-Linux-installer.sh, and genDllVersions.sh with
# build-Windows-installer.sh. Source it after setting QT_VERSION_MAJOR. Works with bash 3.2 (the
# macOS /bin/bash): no ${var,,}.
#
# Natron links Qt Core, Gui, Network, Widgets and Concurrent (QT_COMPONENTS in CMakeLists.txt; Qt 6
# adds OpenGLWidgets, which needs OpenGL). Its Python bindings load PySide's QtCore, QtGui and
# QtWidgets (typesystem_engine.xml, typesystem_natronGui.xml), and its startup imports qtpy.QtCore
# and qtpy.QtGui (AppManager.cpp). libpyside2 links the QML engine, Qml (MacPorts and MSYS2: the
# Linux SDK builds PySide2 without it). The platform plug-ins need DBus (macOS cocoa, Linux xcb and
# ibus) and PrintSupport (macOS cocoa). Xml is for PySide's QtUiTools (loading .ui files from
# Python), which imports PySide's QtXml; in Qt 6, UiTools is a shared library. Natron doesn't use
# Svg (no QtSvg include, no Qt::Svg link, its icons are PNG files): it is left out, with the SVG
# image format and icon engine plug-ins and PySide's QtSvg (Qt 6: and SvgWidgets). So are the
# plug-ins of the qtimageformats module (TIFF, WebP, ICNS, TGA, WBMP, JPEG 2000, MNG, HEIF), which
# link only shipped modules (NATRON_QT_PLUGINS_LEFT_OUT): Natron reads images through its OpenFX
# readers, not QImageReader, and qtbase's own PNG, JPEG, GIF and ICO support stays.
#
# Every other Qt module is left out, with the Qt plug-ins and the PySide modules that link it:
# QtWebEngine (Chromium) and QtPdf (PDFium), Qt 3D, Qt Quick, Qt Multimedia, Qt Sql, the
# GPL-3.0-only modules (Qt Charts, Data Visualization, Network Authorization, Designer, Virtual
# Keyboard, Quick 3D), ... A Python script that imports one of their PySide modules (e.g.
# PySide2.QtWebEngineWidgets) gets an ImportError.
#
# A Qt plug-in or a PySide module is shipped when every Qt library that it links is shipped
# (natron_qt_shipped) and present: e.g. PySide2's QtNetwork, QtPrintSupport, QtXml, QtUiTools and
# QtOpenGLFunctions, which link only modules of the list. The QML debugging plug-ins (qmltooling)
# are left out too.
#
# The Linux SDK builds only the Qt repositories that these modules come from (not qtsvg and
# qtimageformats; its Qt 6, qtbase and qttools, has no Qml either, so its PySide6 has no
# libpyside6qml); the macOS qt5 SDK doesn't have them either (the overlay's py311-pyside2, qt3d
# and qtdeclarative don't depend on them), the qt6 one does (qttools, for UiTools, depends on
# qtdeclarative, which needs them): keep QT5_REPOSITORIES and
# QT6_REPOSITORIES in include/scripts/pkg/qt5.sh and pkg/qt6.sh, and the PySide modules in
# pkg/pyside2.sh, pkg/pyside6.sh and tools/MacPorts/python/py-pyside6, in step with this list (the
# SDK image has no copy of this file).

NATRON_QT_MODULES=( Core Gui Widgets Network Concurrent DBus PrintSupport Xml Qml )
if [ "${QT_VERSION_MAJOR:-5}" -ge 6 ]; then
    NATRON_QT_MODULES+=( OpenGL OpenGLWidgets UiTools )
fi
# The private libraries of the shipped platform plug-ins: libQt5XcbQpa, for the Linux xcb plug-in
# and its GLX and EGL integrations. They have no PySide module.
NATRON_QT_HELPER_LIBS=( XcbQpa )
# The Qt plug-in directories that are left out even though their plug-ins link only shipped
# modules: the QML debugger connectors, which only act with -qmljsdebugger.
NATRON_QT_PLUGIN_DIRS_LEFT_OUT=( qmltooling )
# The Qt plug-ins that are left out even though they link only shipped modules (DIR/NAME, NAME
# without "lib" and extension): those of the qtimageformats module (Qt 5 and 6; qjp2 and qmng are
# Qt 5 only).
NATRON_QT_PLUGINS_LEFT_OUT=( imageformats/qicns imageformats/qjp2 imageformats/qmacheif
                             imageformats/qmacjp2 imageformats/qmng imageformats/qtga
                             imageformats/qtiff imageformats/qwbmp imageformats/qwebp )

# natron_qt_module_of NAME: set REPLY to the Qt module of the Qt library NAME (in the case of NAME),
# or to "" if NAME is not a Qt library. NAME is a library name, with or without its directory:
# QtGui.framework (macOS), libQt5Gui.so.5 (Linux), Qt5Gui.dll (Windows), Qt53DCore.dll (module 3DCore).
# Qt plug-ins (qtiff.dll, libqxcb.so) and other names (qtpy) are not Qt libraries.
natron_qt_module_of() {
    local name="${1##*/}" nocase=0
    shopt -q nocasematch && nocase=1
    shopt -s nocasematch
    REPLY=""
    if [[ "$name" =~ ^qt([0-9a-z]+)\.framework$ ]]; then
        REPLY="${BASH_REMATCH[1]}"
    elif [[ "$name" =~ ^(lib)?qt[56]([0-9a-z]+)(\.so(\.[0-9.]+)?|\.dll)$ ]]; then
        REPLY="${BASH_REMATCH[2]}"
    fi
    [ "$nocase" = 1 ] || shopt -u nocasematch
}

# natron_qt_shipped NAME...: succeed if every Qt library among the library names NAME... is shipped
# (the names that are not Qt libraries are ignored).
natron_qt_shipped() {
    local name m ok nocase=0
    shopt -q nocasematch && nocase=1
    for name in "$@"; do
        natron_qt_module_of "$name"
        if [ -z "$REPLY" ]; then
            continue
        fi
        ok=0
        shopt -s nocasematch
        for m in "${NATRON_QT_MODULES[@]}" "${NATRON_QT_HELPER_LIBS[@]}"; do
            if [[ "$REPLY" == "$m" ]]; then
                ok=1
                break
            fi
        done
        [ "$nocase" = 1 ] || shopt -u nocasematch
        if [ "$ok" = 0 ]; then
            return 1
        fi
    done
    return 0
}

# natron_qt_plugin_dir_shipped DIR: succeed unless the Qt plug-in directory DIR (its name, or a path
# whose last component is the directory) is in NATRON_QT_PLUGIN_DIRS_LEFT_OUT.
natron_qt_plugin_dir_shipped() {
    local d="${1%/}" m
    d="${d##*/}"
    for m in "${NATRON_QT_PLUGIN_DIRS_LEFT_OUT[@]}"; do
        if [ "$d" = "$m" ]; then
            return 1
        fi
    done
    return 0
}

# natron_qt_plugin_shipped PLUGIN: succeed unless the Qt plug-in file PLUGIN (a path ending in
# DIR/FILE: imageformats/libqtiff.dylib, imageformats/qtiff.dll) is left out by its directory
# (NATRON_QT_PLUGIN_DIRS_LEFT_OUT) or by its name (NATRON_QT_PLUGINS_LEFT_OUT). It doesn't check
# the libraries that it links (natron_qt_shipped).
natron_qt_plugin_shipped() {
    local dir name m
    dir="${1%/*}"
    natron_qt_plugin_dir_shipped "$dir" || return 1
    name="${1##*/}"
    name="${name#lib}"
    name="${name%%.*}"
    for m in "${NATRON_QT_PLUGINS_LEFT_OUT[@]}"; do
        if [ "${dir##*/}/$name" = "$m" ]; then
            return 1
        fi
    done
    return 0
}

# natron_qt_check_libs DIR...: fail, listing them, if the directories DIR... (not their
# subdirectories) have Qt libraries that are not in the list.
natron_qt_check_libs() {
    local dir f bad=0
    for dir in "$@"; do
        for f in "$dir"/*; do
            [ -e "$f" ] || continue
            if ! natron_qt_shipped "$f"; then
                echo "Error: $f is not one of the Qt modules that Natron ships (tools/jenkins/qt-modules.sh)"
                bad=1
            fi
        done
    done
    return "$bad"
}
