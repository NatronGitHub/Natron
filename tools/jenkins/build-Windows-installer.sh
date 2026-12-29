#!/bin/bash
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <http://www.natron.fr/>,
# Copyright (C) 2018-2027 The Natron developers
# Copyright (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****
#
# Build the two Windows downloads: the portable zip, which users unzip and run in place, and the
# installer, <name>-Setup.exe
#

set -e # Exit immediately if a command exits with a non-zero status
set -u # Treat unset variables as an error when substituting.
#set -x # Print commands and their arguments as they are executed.

echo "*** Windows portable zip and installer..."

source common.sh
source manageBuildOptions.sh
source manageLog.sh

pushd () {
    command pushd "$@" > /dev/null
}

popd () {
    command popd "$@" > /dev/null
}

# List the DLLs to bundle, from the import tables of the binaries (updateBuildOptions first, for
# TMP_BINARIES_PATH). The FFmpeg, LibRaw and (COMMERCIAL) libheif and libtiff of the licence come
# first, as on PATH at run time (common.sh). An empty LIBHEIF_PATH or LIBTIFF_PATH adds no entry.
updateBuildOptions
env MINGW_PREFIX="$SDK_HOME" TMP_BINARIES_PATH="$TMP_BINARIES_PATH" PYVER="$PYVER" QT_VERSION_MAJOR="${QT_VERSION_MAJOR}" NATRON_LICENSE="$NATRON_LICENSE" \
    FFMPEG_PATH="$FFMPEG_PATH" DLL_SEARCH_DIRS="$FFMPEG_PATH/bin:$LIBRAW_PATH/bin:${LIBHEIF_PATH:+$LIBHEIF_PATH/bin:}${LIBTIFF_PATH:+$LIBTIFF_PATH/bin:}$SDK_HOME/bin" \
    ./genDllVersions.sh

source dllVersions.sh

if [ -z "${NATRON_BUILD_CONFIG:-}" ]; then
    echo "NATRON_BUILD_CONFIG empty"
    exit 1
fi




if [ -d "${BUILD_ARCHIVE_DIRECTORY}" ]; then
    rm -rf "${BUILD_ARCHIVE_DIRECTORY}"
fi

mkdir -p "${BUILD_ARCHIVE_DIRECTORY}"
# the list of bundled DLLs, for comparing packages
cp dllVersions.txt "${BUILD_ARCHIVE_DIRECTORY}/${INSTALLER_BASENAME}-dlls.txt"

# If we are in DEBUG_SYMBOLS mode there might already be deployed portable trees, remove them
if [ ! -z "$DEBUG_SCRIPTS" ]; then
    (cd "${TMP_BINARIES_PATH}" ; find . -type d -name 'Natron-*' -exec rm -rf {} \;) || true
fi


mkdir -p "${TMP_PORTABLE_DIR}"

# Everything goes into the portable tree ${TMP_PORTABLE_DIR}, from which the two Windows downloads
# are made (#1498): the portable zip (the tree's contents at the zip's root, no Setup.exe in it),
# which runs from wherever it is unzipped, so the tree must hold everything Natron needs at run
# time and rely on nothing in the registry or on PATH; and the installer, Inno Setup's
# <name>-Setup.exe, a download of its own that has the files compressed in it (Natron.iss, built
# with NatronSource). The Qt Installer Framework installers are retired (#1133).

# make sure we have mt (to embed the plug-in manifests) and Inno Setup's compiler (ISCC.exe, an x86
# program, which also runs emulated on ARM64): ISCC.exe on PATH, or the newest "Inno Setup */ISCC.exe"
# in Program Files (no pinned version: a new major version is found too)
ISCC_BIN="$(command -v ISCC.exe || true)"
if [ -z "${ISCC_BIN}" ]; then
    # (sorted on the "Inno Setup <version>" folder, whichever Program Files it is in)
    ISCC_BIN="$(ls -d "/c/Program Files (x86)"/Inno\ Setup\ */ISCC.exe "/c/Program Files"/Inno\ Setup\ */ISCC.exe 2>/dev/null |
        sed -e 's@^.*/Inno Setup \([^/]*\)/ISCC\.exe$@\1\t&@' | sort -V | tail -1 | cut -f2 || true)"
fi
if [ -z "${ISCC_BIN}" ] || [ ! -x "${ISCC_BIN}" ]; then
    echo "Error: Inno Setup's ISCC.exe not found (PATH, Program Files/Inno Setup */): install it (choco install innosetup)"
    exit 1
fi
echo "ISCC: ${ISCC_BIN}"
NATRON_ISS_DIR="$INC_PATH/natron-setup"

MT_BIN=mt.exe
if ! which ${MT_BIN}; then
    # Add Windows SDK to path so that mt.exe is available: the one for the build machine (the x64
    # one also runs emulated on ARM64).
    WIN_SDK_MAJOR_VERSION=10
    WIN_SDK_BASE_PATH="/c/Program Files (x86)/Windows Kits/${WIN_SDK_MAJOR_VERSION}/bin"
    MT_HOST_ARCH=x64
    if [ "$ARCH" = "aarch64" ]; then
        MT_HOST_ARCH=arm64
    fi
    MT_BIN=$(find "${WIN_SDK_BASE_PATH}" -name mt.exe | grep "/${MT_HOST_ARCH}/" | sort -n | tail -1)
    if [[ -z "${MT_BIN}" ]]; then
        MT_BIN=$(find "${WIN_SDK_BASE_PATH}" -name mt.exe | grep "/x64/" | sort -n | tail -1)
    fi

    if [[ -z "${MT_BIN}" ]]; then
        echo "Failed to find mt.exe"
        exit 1
    fi
fi

# check_static_lgpl <dir>...: check-static-lgpl.sh, with LLVM's nm and objdump on the clang
# environments (CLANGARM64), which read ARM64 PE files (binutils' tools of UCRT64 read x86-64 ones)
check_static_lgpl() {
    # (the package's binaries are PE files of MSYSTEM_CARCH: x86_64 or aarch64)
    case "${MSYSTEM:-}" in
        CLANG*) CHECK_STATIC_LGPL_TARGET=${CHECK_STATIC_LGPL_TARGET:-pe-$MSYSTEM_CARCH} NM=${NM:-llvm-nm} OBJDUMP=${OBJDUMP:-llvm-objdump} "$LICENSE_TOOLS"/check-static-lgpl.sh "$@" ;;
        *) CHECK_STATIC_LGPL_TARGET=${CHECK_STATIC_LGPL_TARGET:-pe-$MSYSTEM_CARCH} "$LICENSE_TOOLS"/check-static-lgpl.sh "$@" ;;
    esac
}

strip_binaries() { # strip_binaries <dir>...
    local dir
    # no LGPL library linked statically (#2366): checked before stripping, while the binaries
    # still have their symbol tables
    check_static_lgpl "$@"
    if [ "$COMPILE_TYPE" = "debug" ]; then
        return 0
    fi
    for dir in "$@"; do
        echo "*** stripping binaries in $dir"
        find "$dir" -type f \( -iname '*.exe' -o -iname '*.dll' -o -iname '*.pyd' -o -iname '*.ofx' \) -exec strip -s {} \;
        echo "*** stripping binaries in $dir... done!"
    done
}

# installPlugin <plug-in name> [<name of the array of its private DLLs>]
function installPlugin() {
    local OFX_BINARY="$1" deps_name="${2:-}"
    local bundle="${TMP_PORTABLE_DIR}/Plugins/OFX/Natron/${OFX_BINARY}.ofx.bundle"
    local bindir="$bundle/Contents/${OFX_ARCHDIR}"
    local -a deps=()
    local depend

    if [ ! -d "${TMP_BINARIES_PATH}/OFX/Plugins/${OFX_BINARY}.ofx.bundle" ]; then
        return 0
    fi
    if [ -n "$deps_name" ]; then
        local -n deps_ref="$deps_name"
        deps=(${deps_ref[@]+"${deps_ref[@]}"})
    fi

    mkdir -p "${TMP_PORTABLE_DIR}/Plugins/OFX/Natron"
    cp -a "${TMP_BINARIES_PATH}/OFX/Plugins/${OFX_BINARY}.ofx.bundle" "${TMP_PORTABLE_DIR}/Plugins/OFX/Natron/"

    if [ "${#deps[@]}" -gt 0 ]; then
        cp "${deps[@]}" "$bindir/"
    fi

    # Strip the ofx binary and its private DLLs. This must be done before the manifest is embedded
    # (mt.exe below): nothing may touch the .ofx after that.
    strip_binaries "$bindir"

    if [ "${#deps[@]}" -gt 0 ]; then
        # The plug-in needs a manifest embedded into its own DLL that lists its private DLLs, which
        # are next to it. The DLLs that it shares with Natron are in bin/ (genDllVersions.sh).
        # The manifest file itself is not shipped.
        local manifest="${TMP_BINARIES_PATH}/${OFX_BINARY}.ofx.manifest"
        {
            echo "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            echo "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
            echo "<assemblyIdentity name=\"${OFX_BINARY}.ofx\" version=\"1.0.0.0\" type=\"win32\" processorArchitecture=\"${WIN_MANIFEST_ARCH}\"/>"
            for depend in "${deps[@]}"; do
                echo "<file name=\"$(basename "$depend")\"></file>"
            done
            echo "</assembly>"
        } > "$manifest"
        (cd "$bindir" && "${MT_BIN}" -nologo -manifest "$manifest" -outputresource:"${OFX_BINARY}.ofx;2")
        rm -f "$manifest"
    fi

    return 0
}

installPlugin IO
installPlugin Misc
installPlugin CImg
installPlugin Shadertoy
installPlugin Arena ARENA_DLL
# openfx-gmic's bundle, GMIC<G'MIC major>.ofx.bundle (GMIC4.ofx.bundle, #2671)
for b in "${TMP_BINARIES_PATH}"/OFX/Plugins/GMIC*.ofx.bundle; do
    installPlugin "$(basename "$b" .ofx.bundle)" GMIC_DLL
done
# installPlugin skips a missing bundle: the package must have them all (#2281)
"$CWD"/check-plugin-bundles.sh "${TMP_PORTABLE_DIR}/Plugins/OFX/Natron"
# the one G'MIC bundle (check-plugin-bundles.sh), which Natron.iss installs (GmicBundle)
GMIC_BUNDLE="$(basename "${TMP_PORTABLE_DIR}"/Plugins/OFX/Natron/GMIC*.ofx.bundle)"

location="${TMP_PORTABLE_DIR}"
mkdir -p "$location/docs" "$location/bin" "$location/lib" "$location/Resources" "$location/Plugins/PyPlugs"

cp -a "${TMP_BINARIES_PATH}/docs/natron"/* "$location/docs/"
cp -a "${TMP_BINARIES_PATH}/PyPlugs"/* "$location/Plugins/PyPlugs/"
# a Python module: Plugins/ is on the Python path
cp "${TMP_BINARIES_PATH}/natron_convert_project.py" "$location/Plugins/"

# the test program, run below and removed before the zip is made
cp "${TMP_BINARIES_PATH}/bin/Tests.exe" "$location/bin/"

cp "${TMP_BINARIES_PATH}/bin/Natron.exe" "$location/bin/Natron.exe"
cp "${TMP_BINARIES_PATH}/bin/NatronRenderer.exe" "$location/bin/NatronRenderer.exe"

if [ -f "${TMP_BINARIES_PATH}/bin/NatronProjectConverter.exe" ]; then
    cp "${TMP_BINARIES_PATH}/bin/NatronProjectConverter.exe" "$location/bin/NatronProjectConverter.exe"
fi

if [ -f "${TMP_BINARIES_PATH}/bin/natron-python.exe" ]; then
    cp "${TMP_BINARIES_PATH}/bin/natron-python.exe" "$location/bin/natron-python.exe"
fi

# OIIO, OpenEXR, libtiff and FFmpeg tools (listed by genDllVersions.sh)
cp "${NATRON_TOOLS[@]}" "$location/bin/"

mkdir -p "${location}"/Resources/{pixmaps,stylesheets,etc/fonts}
cp "$CWD/include/config/natronProjectIcon_windows.ico" "$location/Resources/pixmaps/"
cp "${TMP_BINARIES_PATH}/Resources/stylesheets/mainstyle.qss" "$location/Resources/stylesheets/"
cp -LR "${TMP_BINARIES_PATH}/Resources/OpenColorIO-Configs" "$location/Resources/"
cp -a "${TMP_BINARIES_PATH}/Resources/etc/fonts"/* "$location/Resources/etc/fonts/"
# poppler-data, for Arena's ReadPDF, which only GPL builds have (poppler-data's cidToUnicode,
# nameToUnicode and unicodeMap are GPL-2.0 or GPL-3.0, its COPYING; its cMap is Adobe's)
if [ "$NATRON_LICENSE" = "GPL" ]; then
    cp -a "$SDK_HOME/share/poppler" "$location/Resources/"
    # Arena's ReadPDF reads poppler-data from <the host's directory>/../Resources/poppler: without its
    # CMaps, a PDF whose CJK fonts are not embedded renders blank ("Missing language pack"), #2922
    [ -s "$location/Resources/poppler/cMap/Adobe-Japan1/UniJIS-UCS2-H" ] ||
        { echo "Error: $SDK_HOME/share/poppler has no cMap/Adobe-Japan1/UniJIS-UCS2-H (poppler-data)"; exit 1; }
fi

# Qt plug-ins, and the DLLs of genDllVersions.sh (the Qt DLLs of qt-modules.sh among them, for
# PySide). Only the plug-ins that link no other Qt module (genDllVersions.sh lists the others in
# QT_LEFT_OUT, e.g. the SQL drivers, #2228, and the plug-ins of the GPL-3.0-only Qt modules).
cp -a "$SDK_HOME/share/qt${QT_VERSION_MAJOR}/plugins"/* "$location/bin/"
for p in "${QT_LEFT_OUT[@]}"; do
    case "$p" in
        PySide*/*) ;; # (removed below)
        *) rm -f "$location/bin/$p" ;;
    esac
done
# the plug-in directories that are now empty (e.g. sqldrivers, qmltooling)
for d in "$SDK_HOME/share/qt${QT_VERSION_MAJOR}/plugins"/*/; do
    rmdir "$location/bin/$(basename "$d")" 2> /dev/null || true
done
unset p d
cp "${NATRON_DLL[@]}" "$location/bin/"

strip_binaries "$location/bin"

# Copy Python distrib
mkdir -p "${TMP_PORTABLE_DIR}/Plugins"
cp -a "$SDK_HOME/lib/python${PYVER}" "${TMP_PORTABLE_DIR}/lib/"


# PySide2/shiboken2 go with Qt5 and PySide6/shiboken6 with Qt6, as in genDllVersions.sh.
if [ "$QT_VERSION_MAJOR" = 5 ]; then
    PYSIDE_MAJOR=2
else
    PYSIDE_MAJOR="$QT_VERSION_MAJOR"
fi
PYSIDE_PLUGIN_PATH="${TMP_PORTABLE_DIR}/Plugins/PySide${PYSIDE_MAJOR}"
mv "${TMP_PORTABLE_DIR}/lib/python${PYVER}/site-packages/PySide${PYSIDE_MAJOR}" "${TMP_PORTABLE_DIR}/lib/python${PYVER}/site-packages/shiboken${PYSIDE_MAJOR}" "${TMP_PORTABLE_DIR}/Plugins"
# Only the PySide modules that link no other Qt module than those of qt-modules.sh: not, e.g., the
# GPL-3.0-only QtCharts (QT_LEFT_OUT of genDllVersions.sh, with their .pyi)
for p in "${QT_LEFT_OUT[@]}"; do
    case "$p" in
        PySide"${PYSIDE_MAJOR}"/*) rm -f "${PYSIDE_PLUGIN_PATH}/${p#*/}".* ;;
    esac
done
unset p

rm -rf "${TMP_PORTABLE_DIR}/lib/python${PYVER}"/{test,config,config-"${PYVER}"m}

( cd "${TMP_PORTABLE_DIR}/lib/python${PYVER}/site-packages";
for dir in *; do
if [ -d "$dir" ]; then
    rm -rf "$dir"
fi
done
)

# Strip Python
PYDIR="${TMP_PORTABLE_DIR}/lib/python${PYVER:-}"
find "${PYDIR}" -type f -name '*.pyo' -exec rm {} \;
(cd "${PYDIR}"; xargs rm -rf || true) < "$INC_PATH/python-exclude.txt"
# -prune: see build-Linux-installer.sh
(cd "${TMP_PORTABLE_DIR}" ;
    find . -type d -name __pycache__ -prune -exec rm -rf {} +
)

# (check-static-lgpl.sh: see strip_binaries)
check_static_lgpl "${PYSIDE_PLUGIN_PATH}" "${TMP_PORTABLE_DIR}/lib/python${PYVER:-}"
if [ "$COMPILE_TYPE" != "debug" ]; then
for dir in "${PYSIDE_PLUGIN_PATH}" "${TMP_PORTABLE_DIR}/lib/python${PYVER:-}"; do
    echo "*** stripping binaries in $dir"
    find "$dir" -type f \( -iname '*.exe' -o -iname '*.dll' -o -iname '*.pyd' -o -iname '*.ofx' \) -exec strip -s {} \;
    echo "*** stripping binaries in $dir... done!"
done
fi

# python zip

export PY_BIN="$SDK_HOME/bin/python${PYVER}.exe"
export PYDIR="$PYDIR"
#. "$CWD"/zip-python.sh
. "$CWD"/zip-python-mingw.sh

NATRON_PYTHON="${TMP_PORTABLE_DIR}/bin/natron-python"
# Install pip
if [ -x "${NATRON_PYTHON}" ]; then
    pushd "$PYDIR/../.."
    # pip and the Python packages that Natron ships (qtpy, and other useful ones; no setuptools,
    # wheel and psutil), at the versions and with the sha256 of sdk-common.sh and common.sh.
    # The bundle's Python installs pip from its wheel (ensurepip is not shipped, see python-exclude.txt).
    bundle_python_packages "${NATRON_PYTHON}" -- "$PYTHON_PACKAGING_REQUIREMENT" "${BUNDLED_PYTHON_REQUIREMENTS[@]}"
    # Run extra user provided pip install scripts
    if [ -f "${EXTRA_PYTHON_MODULES_SCRIPT:-}" ]; then
        "${NATRON_PYTHON}" "$EXTRA_PYTHON_MODULES_SCRIPT" || true
    fi
    "${NATRON_PYTHON}" -m compileall -f "${PYDIR}/site-packages"
    popd
fi

# Nothing that the package ships may be past its VFX Reference Platform cap (G49: Python, Boost,
# NumPy, OpenEXR, Imath, OpenColorIO), read from the names of its files
python3 -I "$VFX_CAPS" package --platform windows "${TMP_PORTABLE_DIR}"


# Mesa's software OpenGL goes to bin/mesa/, not bin/: a user whose OpenGL driver is not good enough
# can fall back on it, with the installer's optional component (Natron.iss, sgl), or, with the
# portable zip, by copying the DLLs of bin/mesa/ to bin/ (getstarted-installation-windows.rst).
# It is osmesa-install's unmangled Mesa WGL build of the architecture (UCRT64 for x86_64,
# CLANGARM64 for ARM64; llvmpipe, LLVM, and on x86_64 winpthreads, linked statically, only Windows
# system DLLs needed): opengl32.dll and libgallium_wgl.dll, which it loads; its README.txt and
# licenses/ (Mesa's and LLVM's licences and third-party notices, and on x86_64 winpthreads'
# licence) go to docs/licenses/mesa-wgl/, where the Linux packages have the licences of their
# bundled libraries (build-Linux-installer.sh).
# (Not MSYS2's mesa package: its libgallium_wgl.dll needs LLVM's DLL and four others, and it tries
# the graphics card, through its d3d12 and zink drivers, before llvmpipe.)
# MESA_WGL_TAG (the osmesa-install release, in MESA_WGL_URL) and the MESA_WGL_SHA256 of each
# architecture are the only pin of that build, separate from the OSMesa pins (the release's .sha256
# next to each zip has its sha256).
MESA_WGL_TAG=osmesa-mesa-25.0.7-llvm-19.1.7-r8
mesa_wgl_files=(opengl32.dll libgallium_wgl.dll README.txt licenses/Mesa-license.rst
                licenses/Mesa-third-party-notices.txt licenses/Mesa/MIT licenses/LLVM-LICENSE.TXT
                licenses/LLVM-third-party-notices.txt)
if [ "$ARCH" = "x86_64" ]; then
    MESA_WGL_URL=https://github.com/devernay/osmesa-install/releases/download/${MESA_WGL_TAG}/mesa-wgl-${MESA_WGL_TAG}-windows-ucrt64-x86_64.zip
    MESA_WGL_SHA256=5742acc8b8f214fea05e84d2fa8edfffe4fed6341799acd17cd09d4ffcd11459
    mesa_wgl_files+=(licenses/winpthreads-COPYING)
elif [ "$ARCH" = "aarch64" ]; then
    MESA_WGL_URL=https://github.com/devernay/osmesa-install/releases/download/${MESA_WGL_TAG}/mesa-wgl-${MESA_WGL_TAG}-windows-clangarm64-aarch64.zip
    MESA_WGL_SHA256=20f6ac2f124c08c7440500ac6363258b2359d9e100f9a909478d49289b5d5da7
else
    echo "Error: no software OpenGL (Mesa) for ARCH=$ARCH"
    exit 1
fi
mesa_wgl_zip="${MESA_WGL_URL##*/}"
if [ ! -d "$SRC_PATH/${mesa_wgl_zip%.zip}/mesa-wgl" ]; then
    ( cd "$SRC_PATH";
      rm -rf "$mesa_wgl_zip" "${mesa_wgl_zip%.zip}" "${mesa_wgl_zip%.zip}.tmp"
      $CURL --fail "$MESA_WGL_URL" --output "$mesa_wgl_zip"
      if ! echo "${MESA_WGL_SHA256}  ${mesa_wgl_zip}" | sha256sum -c -; then
          echo "Error: $mesa_wgl_zip does not have the expected sha256"
          exit 1
      fi
      # (into a temporary directory first: an interrupted unzip leaves nothing for the next run)
      unzip -q "$mesa_wgl_zip" -d "${mesa_wgl_zip%.zip}.tmp"
      mv "${mesa_wgl_zip%.zip}.tmp" "${mesa_wgl_zip%.zip}"
    )
fi
mesa_wgl_dir="$SRC_PATH/${mesa_wgl_zip%.zip}/mesa-wgl"
for f in "${mesa_wgl_files[@]}"; do
    if [ ! -f "$mesa_wgl_dir/$f" ]; then
        echo "Error: $mesa_wgl_zip has no mesa-wgl/$f"
        exit 1
    fi
done
mkdir -p "${TMP_PORTABLE_DIR}/bin/mesa"
cp "$mesa_wgl_dir/opengl32.dll" "$mesa_wgl_dir/libgallium_wgl.dll" "${TMP_PORTABLE_DIR}/bin/mesa/"
# (README.txt names the licence files by their paths under licenses/)
mkdir -p "${TMP_PORTABLE_DIR}/docs/licenses/mesa-wgl"
cp -R "$mesa_wgl_dir/README.txt" "$mesa_wgl_dir/licenses" "${TMP_PORTABLE_DIR}/docs/licenses/mesa-wgl/"

# Generate documentation
bash "$CWD"/gen-natron-doc.sh

# At this point we can run Natron unit tests to check that the deployment is ok. This is their only
# run in the build (build-natron.sh doesn't run them).
echo "Running Tests program..."
rm -rf "$LOCALAPPDATA\\INRIA\\Natron"* &> /dev/null || true
# With only the bundle's bin/ and the Windows directories on PATH (not $SDK_HOME/bin), so that a
# DLL missing from bin/ makes it fail to start. A failed test fails the build, as on Linux (#2431).
# No Python caches (PYTHONDONTWRITEBYTECODE): Tests.exe loads the PyPlugs, and their __pycache__
# would be zipped with the tree (#1923). run_with_backtrace (common.sh): a hung test prints the
# backtraces of all threads (MSYS2's gdb or lldb, if installed) before it is stopped (#2179).
BUNDLE_PATH="${TMP_PORTABLE_DIR}/bin:$(cygpath -u -S):$(cygpath -u -W)"
if ! run_with_backtrace 300 env PYTHONDONTWRITEBYTECODE=1 PATH="$BUNDLE_PATH" "${TMP_PORTABLE_DIR}/bin/Tests.exe" --gtest_list_tests > /dev/null; then
    echo "Error: Tests.exe does not start with PATH=$BUNDLE_PATH: a DLL is probably missing from bin/ (genDllVersions.sh)"
    exit 1
fi
testfail=0
run_with_backtrace 1800 env PYTHONDONTWRITEBYTECODE=1 PATH="$BUNDLE_PATH" "${TMP_PORTABLE_DIR}/bin/Tests.exe" || testfail=1
# MSYS2's Google Test is a DLL, which genDllVersions.sh bundled for Tests.exe only: remove it too (it
# stays listed in the <installer>-dlls.txt report, copied above)
rm -f "${TMP_PORTABLE_DIR}/bin/Tests.exe" "${TMP_PORTABLE_DIR}"/bin/libgtest*.dll
if [ $testfail != 0 ]; then
    echo "Error: the bundled Natron tests FAILED"
    exit 1
fi
echo "Done"

# Clean and perms
(cd "${TMP_PORTABLE_DIR}" && find . -type d -name .git -prune -exec rm -rf {} \;)

# every bundled library has a licence entry (#2228)
# (bin/mesa too: the DLLs of the software OpenGL)
"$CWD"/check-licenses.sh "$TMP_PATH/Natron" "${TMP_PORTABLE_DIR}/bin" "${TMP_PORTABLE_DIR}/bin/mesa" "${TMP_PORTABLE_DIR}/Plugins/OFX/Natron/"*.ofx.bundle/Contents/"${OFX_ARCHDIR}"
# The corresponding source of the package (#2366): no LGPL library linked statically (each tree
# was checked before stripping, in strip_binaries; this covers the files copied after), then
# SOURCES.txt (where the source is, on SourceForge) and the manifest of every source, which the
# maintainer's "tools/license/source-archive.sh stage" reads to upload the sources (bin/mesa's
# opengl32.dll and libgallium_wgl.dll, Mesa and LLVM, and on x86_64 winpthreads, are under permissive
# licences, MIT, BSD, BSL 1.0 and Apache 2.0 with LLVM Exceptions: no source needed, -x)
check_static_lgpl "${TMP_PORTABLE_DIR}"
source_archive_git=()
for d in "$TMP_PATH"/openfx-io "$TMP_PATH"/openfx-misc "$TMP_PATH"/openfx-arena "$TMP_PATH"/openfx-gmic; do
    if [ -d "$d/.git" ]; then source_archive_git+=(-g "$d"); fi
done
# the packages that a plug-in links statically, which no bundled DLL belongs to (-l): Natron's
# static ImageMagick (openfx-arena) and OSMesa with its LLVM (openfx-misc's Shadertoy); the osmesa
# package is osmesa-install's prebuilt archive, so -M adds the sources it was built from
source_archive_static=()
if [ -d "${TMP_PORTABLE_DIR}/Plugins/OFX/Natron/Arena.ofx.bundle" ]; then source_archive_static+=(-l natron_imagemagick); fi
if [ -d "${TMP_PORTABLE_DIR}/Plugins/OFX/Natron/Shadertoy.ofx.bundle" ]; then source_archive_static+=(-l osmesa -M "$OSMESA_PATH:$LLVM_PATH"); fi
env NATRON_VERSION="${NATRON_VERSION_STRING:-}" "$LICENSE_TOOLS"/source-archive.sh collect -p windows -a "$MSYSTEM_CARCH" -n "$TMP_PATH/Natron" \
    -o "${TMP_PORTABLE_DIR}/docs/sources" -s "${TMP_PORTABLE_DIR}/SOURCES.txt" ${source_archive_git[@]+"${source_archive_git[@]}"} \
    ${source_archive_static[@]+"${source_archive_static[@]}"} \
    -x '^(opengl32|libgallium_wgl)\.dll$' "${TMP_PORTABLE_DIR}/bin" "${TMP_PORTABLE_DIR}/lib" "${TMP_PORTABLE_DIR}/Plugins"
# GPL packages: the bundled LibRaw has both GPL demosaic packs (AMaZE included), as the licence
# notices say
if [ "${NATRON_LICENSE:-}" = "GPL" ]; then
    "$CWD"/check-gpl-libraw.sh "${TMP_PORTABLE_DIR}"
fi

# A COMMERCIAL build must not contain or link any GPL library (#1302, #1177). This runs on the
# finished tree (after Mesa, the docs and pip), just before it is zipped: it inspects the contents
# of the binaries, where genDllVersions.sh only checked the DLL names. The portable tree is the
# only one (there is no IFW packages/ tree any more).
if [ "$NATRON_LICENSE" = "COMMERCIAL" ]; then
    "$CWD"/check-commercial-bundle.sh "${TMP_PORTABLE_DIR}"
fi

# The portable zip (unless DISABLE_PORTABLE_ARCHIVE=1): the tree's contents at the zip's root, with
# no top-level folder, so that Explorer's "Extract All" and 7-Zip's "Extract to <name>\" make
# exactly one folder, named after the zip
if [ "$DISABLE_PORTABLE_ARCHIVE" != "1" ]; then
    (cd "${TMP_PORTABLE_DIR}" && zip -9 -q -r "${TMP_BINARIES_PATH}/${PORTABLE_DIRNAME}.zip" .)
    mv "${TMP_BINARIES_PATH}/${PORTABLE_DIRNAME}.zip" "${BUILD_ARCHIVE_DIRECTORY}/${PORTABLE_DIRNAME}.zip"
fi

# The installer: <name>-Setup.exe, next to the zip, with the files of the tree compressed in it.
# NatronArch: x64 on UCRT64, arm64 on CLANGARM64 (#1494). (MSYS2_ARG_CONV_EXCL: the /D, /O and /F
# options are not paths; the paths in them are already Windows paths.)
NATRON_ISS_ARCH=x64
if [ "$ARCH" = "aarch64" ]; then
    NATRON_ISS_ARCH=arm64
fi
# The licence page shows both licences: the source code is GPL 2.0 or later, and the package is
# distributed under the GPL 3.0 as a whole (the same notice as the About window's "License" tab,
# Gui/AboutWindow.cpp, and README.md: keep them in step)
NATRON_ISS_LICENSE="${TMP_PATH}/Natron-Setup-LICENSE.txt"
{
    echo "Natron's source code is licensed under the GNU General Public License, version 2 or (at your"
    echo "option) any later version. The binary packages distributed by the Natron developers also contain"
    echo "components under the GPL 3.0, the LGPL 3.0 and the Apache 2.0 licence, so they are distributed"
    echo "under the GPL 3.0 as a whole. Both licences follow: version 2, then version 3."
    echo
    echo
    cat "${TMP_PORTABLE_DIR}/docs/LICENSE.txt"
    echo
    echo
    cat "${TMP_PORTABLE_DIR}/docs/LICENSE-GPL-3.0.txt"
} > "${NATRON_ISS_LICENSE}"
(cd "${NATRON_ISS_DIR}" && MSYS2_ARG_CONV_EXCL='*' "${ISCC_BIN}" /Q "/DNatronArch=${NATRON_ISS_ARCH}" "/DNatronSource=$(cygpath -w "${TMP_PORTABLE_DIR}")" "/DNatronLicense=$(cygpath -w "${NATRON_ISS_LICENSE}")" "/DGmicBundle=${GMIC_BUNDLE}" "/O$(cygpath -w "${BUILD_ARCHIVE_DIRECTORY}")" "/F${INSTALLER_BASENAME}-Setup" Natron.iss)
if [ ! -f "${BUILD_ARCHIVE_DIRECTORY}/${INSTALLER_BASENAME}-Setup.exe" ]; then
    echo "Error: ISCC did not make ${BUILD_ARCHIVE_DIRECTORY}/${INSTALLER_BASENAME}-Setup.exe"
    exit 1
fi

echo "*** Artifacts:"
ls -R  "${BUILD_ARCHIVE_DIRECTORY}"
echo "*** Windows portable zip and installer: done!"

# Local variables:
# mode: shell-script
# sh-basic-offset: 4
# sh-indent-comment: t
# indent-tabs-mode: nil
# End:
