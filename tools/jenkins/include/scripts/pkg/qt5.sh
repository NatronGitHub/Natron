#!/bin/bash

# Install Qt5
# see https://www.linuxfromscratch.org/blfs/view/svn/x/qt5.html
# Only the repositories of the Qt modules that the packages ship (tools/jenkins/qt-modules.sh,
# #2311): qtbase (Core, Gui, Widgets, Network, Concurrent, DBus, PrintSupport, Xml, the xcb
# platform plug-in), qttools (the UiTools library of PySide2's QtUiTools) and qtxmlpatterns (for
# the shiboken2 generator, see pkg/pyside2.sh). The others (qtwebengine, qt3d, qtdeclarative,
# qtmultimedia, qtsvg, qtimageformats...) are skipped: without qtdeclarative, PySide2's libpyside2
# is built without the QML engine (Qml, in the list for macOS and Windows).
QT5_REPOSITORIES="qtbase qttools qtxmlpatterns"
QT5_VERSION=5.15.19
QT5_VERSION_SHORT=${QT5_VERSION%.*}
QT5_TAR="qt-everywhere-opensource-src-${QT5_VERSION}.tar.xz"
QT5_SHA256=173c2326dae138bbb0d98921e9d911e55c00163d93a6db29f294b5e19ff306ae
QT5_SITE="https://download.qt.io/archive/qt/${QT5_VERSION_SHORT}/${QT5_VERSION}/single"
# KDE's Qt5 Patch Collection (https://community.kde.org/Qt5PatchCollection): the fixes that
# KDE backports from Qt 6 to its kde/5.15 branch of each module, on top of the last open-source
# 5.15 release (the v5.15.19-lts-lgpl tag), as in the MacPorts overlay's qt5 and MINGW-packages'
# qt5-base. Each diff is invent.kde.org's comparison of the tag with a pinned kde/5.15 commit,
# downloaded at build time (it is too large for Natron's sources) and checked by its sha256; the
# SDK source mirror ($THIRD_PARTY_SRC_URL) must have a copy. Each diff is
# `git diff --full-index <tag commit> <kde/5.15 commit>` of the module's KDE clone.
# Only for the modules of QT5_REPOSITORIES: qtxmlpatterns has no KDE commit.
# Fields: module, tag commit, kde/5.15 commit, sha256 of the diff.
# To update: the new kde/5.15 heads from `git ls-remote https://invent.kde.org/qt/qt/<module>.git`,
# then the sha256 of each downloaded diff, here and with its rmd160 and size in kde_patches of
# tools/MacPorts/aqua/qt5/Portfile (and the tag commits, if KDE retags); upload the new diffs to
# the mirror.
QT5_KDE_PATCHES=(
    "qtbase c68297f66533200c9ff626b056d096c78b4b94db 46aa5835798404f6608c9c3b881819ee10c5d351 cb1eb226c027b628c2f9ed4b9a796666e60129e7f04b2285943cfc78fbbbfd0a"
    "qttools 58e16bdc8e3e05dcf1770475237cb876044abc36 3e3ab58b40734a1b9bbb7e72b2969d1f752351b1 e0ffe7e10cb5af5477faa8096c9f3b8b8c1fad40af7c14c7ce0d44faf7404238"
)
# qt5_kde_patch MODULE KDECOMMIT: the file name of the module's KDE diff in $SRC_PATH
qt5_kde_patch() {
    echo "qt5-$1-${QT5_VERSION}-kde-${2:0:12}.diff"
}

if download_step; then
    download "$QT5_SITE" "$QT5_TAR" "$QT5_SHA256"
    for p in "${QT5_KDE_PATCHES[@]}"; do
        read -r m tag kde sha <<< "$p"
        download_urls "$(qt5_kde_patch "$m" "$kde")" "$sha" "https://invent.kde.org/qt/qt/${m}/-/compare/${tag}...${kde}?format=diff"
    done
fi
if build_step && { force_build || { [ "${REBUILD_QT5:-}" = "1" ]; }; }; then
    rm -rf "$QT5PREFIX"
fi
if dobuild; then
    export QTDIR="$QT5PREFIX"
fi
if build_step && { force_build || { [ ! -s "$QT5PREFIX/lib/pkgconfig/Qt5Core.pc" ] || [ "$(env PKG_CONFIG_PATH=$QT5PREFIX/lib/pkgconfig:$PKG_CONFIG_PATH pkg-config --modversion Qt5Core)" != "$QT5_VERSION" ] || openssl_changed qt5; }; }; then
    start_build
    untar "$SRC_PATH/$QT5_TAR"
    pushd "qt-everywhere-src-${QT5_VERSION}"
    # KDE's patches. git apply, not patch: the qtbase diff renames files
    # (the print dialog's icons), which patch doesn't do. GIT_CEILING_DIRECTORIES keeps git apply
    # out of an enclosing git repository, where it would take the paths as relative to its top
    # and skip them all without an error. The tests are not built (-nomake tests): leave them out.
    for p in "${QT5_KDE_PATCHES[@]}"; do
        read -r m tag kde sha <<< "$p"
        ( cd "$m" && GIT_CEILING_DIRECTORIES="$(dirname "$PWD")" git apply -p1 --exclude='tests/*' "$SRC_PATH/$(qt5_kde_patch "$m" "$kde")" )
    done
    # OpenSSL 4 (pkg/openssl.sh), after KDE's patches: Qt's backports of qtbase 0e240204b59c
    # (ASN.1 times parsed by OpenSSL) and e806630e694d (QTBUG-145221: the const X.509 API and the
    # opaque ASN1_STRING of OpenSSL 4), the same files as MINGW-packages' qt5-base 0101 and 0102
    # (from Arch Linux's qt5-base), which it applies on the same KDE commit. They build against
    # OpenSSL 3 too.
    for p in qtbase-${QT5_VERSION}-openssl4-1-asn1-time.patch qtbase-${QT5_VERSION}-openssl4-2.patch; do
        patch -d qtbase -Np1 -i "$INC_PATH/patches/Qt5/$p"
    done
    # configure runs syncqt in a git checkout: the forwarding headers of the release tarball
    # (include/) don't have the ones of the headers that KDE's patches add (QtCore/qtsan_impl.h)
    mkdir -pv qtbase/.git
    QT5_SKIP=()
    for r in qt*/; do
        r="${r%/}"
        case " $QT5_REPOSITORIES " in
            *" $r "*) ;;
            *) QT5_SKIP+=( -skip "$r" ) ;;
        esac
    done
    # -no-pch: the precompiled headers use several GB of disk space (the 40 GB podman VM was full)
    # Install Qt5 by running the following commands: 
    env CFLAGS="$BF" CXXFLAGS="$BF" OPENSSL_LIBS="-L$SDK_HOME/lib -lssl -lcrypto" ./configure -prefix "$QT5PREFIX" \
            -sysconfdir /etc/xdg                      \
            -confirm-license                          \
            -opensource                               \
            -dbus-linked                              \
            -openssl-linked                           \
            -system-harfbuzz                          \
            -system-sqlite                            \
            -nomake examples                          \
            -nomake tests                             \
            -no-pch                                   \
            -no-rpath                                 \
            -syslog                                   \
            -xcb                                      \
            -xcb-xlib                                 \
            -xkbcommon                                \
            "${QT5_SKIP[@]}"
    make -j${MKJOBS}
    make install
    # The X11 platform plug-in, which Natron needs: -xcb makes configure fail if its
    # dependencies are missing, but check that it was built and installed.
    if [ ! -s "$QT5PREFIX/plugins/platforms/libqxcb.so" ] || [ ! -s "$QT5PREFIX/lib/libQt5XcbQpa.so.5" ]; then
        (>&2 echo "Error: the Qt5 xcb platform plug-in ($QT5PREFIX/plugins/platforms/libqxcb.so) was not built.")
        exit 1
    fi
    # Remove references to the build directory from installed library dependency (prl) files by running the following command as the root user: 
    find $QT5PREFIX/ -name \*.prl -exec sed -i -e '/^QMAKE_PRL_BUILD_DIR/d' {} \;
    popd
    rm -rf "qt-everywhere-src-${QT5_VERSION}"
    openssl_record qt5
    end_build
fi
