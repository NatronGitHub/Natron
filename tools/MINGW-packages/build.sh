#!/bin/sh
set -e -x
CWD=`pwd`
# mingw-w64-qt5-base is only built for CLANGARM64 (its mingw_arch)
QT5_BASE=
if [ "${MSYSTEM:-}" = CLANGARM64 ]; then
    QT5_BASE=mingw-w64-qt5-base
fi
PKGS="
mingw-w64-freetype
${QT5_BASE}
mingw-w64-libultrahdr
mingw-w64-x265
mingw-w64-boost
mingw-w64-openjpeg2
mingw-w64-libsndfile
mingw-w64-librsvg
mingw-w64-poppler
mingw-w64-libraw-gpl3
mingw-w64-libraw-lgpl
mingw-w64-openimageio
mingw-w64-seexpr-git
mingw-w64-ffmpeg-gpl2
mingw-w64-ffmpeg-lgpl
mingw-w64-libheif-lgpl
mingw-w64-libtiff-lgpl
mingw-w64-imagemagick
mingw-w64-sox
mingw-w64-osmesa
mingw-w64-python3.13
mingw-w64-pyside2
"
for pkg in ${PKGS}; do
    cd "${CWD}/$pkg"
    ${CWD}/makepkg.sh
    pacman -U "${MINGW_PACKAGE_PREFIX}"-*-any.pkg.tar.*
done
