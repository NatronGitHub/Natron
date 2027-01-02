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

set -e # Exit immediately if a command exits with a non-zero status
set -u # Treat unset variables as an error when substituting.
#set -x # Print commands and their arguments as they are executed.
#set -v # Prints shell input lines as they are read.
shopt -s extglob

echo "*** OSX installer..."

source common.sh
source manageBuildOptions.sh
source manageLog.sh

pushd () {
    command pushd "$@" > /dev/null
}

popd () {
    command popd > /dev/null
}

updateBuildOptions

echo "* macOS version:"
macosx=$(uname -r | sed 's|\([0-9][0-9]*\)\.[0-9][0-9]*\.[0-9][0-9]*|\1|')
case "${macosx}" in
23) echo "macOS 14.x    Sonoma";;
22) echo "macOS 13.x    Ventura";;
21) echo "macOS 12.x    Monterey";;
20) echo "macOS 11.x    Big Sur";;
19) echo "macOS 10.15.x Catalina";;
18) echo "macOS 10.14.x Mojave";;
17) echo "macOS 10.13.x High Sierra";;
16) echo "macOS 10.12.x Sierra";;
15) echo "OS X  10.11.x El Capitan";;
14) echo "OS X  10.10.x Yosemite";;
13) echo "OS X  10.9.x  Mavericks";;
12) echo "OS X  10.8.x  Mountain Lion";;
11) echo "OS X  10.7.x  Lion";;
10) echo "OS X  10.6.x  Snow Leopard";;
9) echo "OS X  10.5.x  Leopard";;
8) echo "OS X  10.4.x  Tiger";;
7) echo "OS X  10.3.x  Panther";;
6) echo "OS X  10.2.x  Jaguar";;
5) echo "OS X  10.1.x  Puma";;
*) echo "unknown macOS version: ${macosx}";;
esac

natronbins=(Natron NatronRenderer NatronProjectConverter natron-python Tests)
otherbins=(ffmpeg ffprobe iconvert idiff igrep iinfo exrheader tiffinfo) # iv maybe?

if [ "${SDK_HOME}" = "${MACPORTS}" ] && [ ! -h "${SDK_HOME}/Library/lib" ]; then
    echo "Error: missing link \"${SDK_HOME}/Library/lib\" to help macdeployqt find the Python framework, please execute the following and relaunch:"
    echo "sudo ln -s Frameworks \"${SDK_HOME}/Library/lib\""
    exit 1
fi

## Code signing
###############
# Docs about code signing:
# - Code Signing Resources https://developer.apple.com/forums/thread/707080
# - Resolving errSecInternalComponent errors https://developer.apple.com/forums/thread/712005 (when signing over ssh)
#CODE_SIGN_IDENTITY=${CODE_SIGN_IDENTITY:-8ZN4B9KT99}
CODE_SIGN_IDENTITY=${CODE_SIGN_IDENTITY:--}
if [ "${macosx}" -lt 13 ]; then
    # Do not try to sign on anything older than 10.9, it will fail with:
    # libbz2.1.0.dylib malformed object (unknown load command 11
    CODE_SIGN_IDENTITY=""
fi
BUNDLE_ID=fr.inria.Natron
if [ "${CODE_SIGN_IDENTITY}" = "-" ]; then
    # If identity is the single letter "-" (dash), ad-hoc signing is performed. Ad-hoc signing does not use
    # an identity at all, and identifies exactly one instance of code. Significant restrictions apply to the
    # use of ad-hoc signed code; consult documentation before using this.
    echo "code signing with ad-hoc signing."
    CODESIGN=codesign
elif [ -z "${CODE_SIGN_IDENTITY}" ]; then
    echo "no code signing."
    CODESIGN=true
elif (security find-identity -v -p codesigning | grep -F -q "${CODE_SIGN_IDENTITY}"); then
    echo "code signing identity ${CODE_SIGN_IDENTITY} found"
    CODESIGN=codesign
else
    echo "code signing identity ${CODE_SIGN_IDENTITY} not found: Disabling code signing."
    CODESIGN=true
fi
if [ -z "${CODE_SIGN_IDENTITY}" ] && [ "$(uname -m)" = "arm64" ]; then
    echo "Error: Apple silicon Mac binaries must be signed to be runnable"
    echo "see also:"
    echo "- https://mjtsai.com/blog/2020/08/19/apple-silicon-macs-to-require-signed-code/"
    echo "- https://eclecticlight.co/2020/08/22/apple-silicon-macs-will-require-signed-code/"
    exit 1
fi

CODE_SIGN_OPTS=( --force --sign "${CODE_SIGN_IDENTITY}" )
CODE_SIGN_MAIN_OPTS=( ) # empty by default, see https://stackoverflow.com/a/7577209 to expand it without getting "unbound variable" error
# entitlements for hardened runtime, see https://kb.froglogic.com/squish/mac/troubleshoot/hardened-runtime/
# We definitely need to disable library validation, because of external OpenFX plugins.
# Some of these plugins may require setting DYLD_LIBRARY_PATH
if [ "${macosx}" -ge 18 ]; then # Started with 10.14
    # see https://github.com/JetBrains/compose-multiplatform/issues/2887#issuecomment-1473702563
    cat > "${TMP_BINARIES_PATH}/natron.entitlements" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>com.apple.security.cs.allow-jit</key>
    <true/>
    <key>com.apple.security.cs.allow-unsigned-executable-memory</key>
    <true/>
	<key>com.apple.security.cs.disable-library-validation</key>
	<true/>
	<key>com.apple.security.cs.allow-dyld-environment-variables</key>
	<true/>
</dict>
</plist>
EOF
    CODE_SIGN_MAIN_OPTS+=( --options runtime )
    CODE_SIGN_OPTS+=( --timestamp )
    CODE_SIGN_MAIN_OPTS+=( --entitlements "${TMP_BINARIES_PATH}/natron.entitlements" )
fi
#if [ "${macosx}" -ge 13 ]; then
#    CODE_SIGN_OPTS+=( --deep )
#fi

#  clang's OpenMP lib
omplibs="omp"


if [ ! -d "${TMP_BINARIES_PATH}" ]; then
    echo "=====> NO ${TMP_BINARIES_PATH}, NOTHING TO DO HERE!"
    exit 1
fi

package="${TMP_PORTABLE_DIR}.app"
if [ -d "${package}" ]; then
    echo "${package} already exists, removing it"
    chmod -R u+w "${package}"
    rm -rf "${package}"
fi
mkdir -p "${package}/Contents/Frameworks"
mkdir -p "${package}/Contents/Plugins"
mkdir -p "${package}/Contents/MacOS"
mkdir -p "${package}/Contents/Plugins/OFX/Natron"

cp -a "${TMP_BINARIES_PATH}/bin/"* "${package}/Contents/MacOS/"
cp -a "${TMP_BINARIES_PATH}/OFX/Plugins/"*.ofx.bundle "${package}/Contents/Plugins/OFX/Natron/" || true
# the package must have every plug-in bundle (#2281)
"$CWD"/check-plugin-bundles.sh "${package}/Contents/Plugins/OFX/Natron"


cp -a "${TMP_BINARIES_PATH}/PyPlugs" "${package}/Contents/Plugins/"
# a Python module: Contents/Plugins is on the Python path
cp "${TMP_BINARIES_PATH}/natron_convert_project.py" "${package}/Contents/Plugins/"
cp -a "${TMP_BINARIES_PATH}/Resources" "${package}/Contents/"
# No __pycache__ of the PyPlugs of PyPlugs/ and of the OFX bundles (Contents/Resources/PyPlugs,
# #1854) may be packaged (#1923)
find "${package}/Contents/Plugins" -type d -name __pycache__ -prune -exec rm -rf {} +

# move Info.plist and PkgInfo, see "copy Info.plist and PkgInfo" in build-natron.sh
if [ ! -f "${package}/Contents/Info.plist" ] && [ -f "${package}/Contents/MacOS/Info.plist" ]; then
    mv "${package}/Contents/MacOS/Info.plist" "${package}/Contents/Info.plist"
fi
if [ -f "${package}/Contents/MacOS/PkgInfo" ]; then
    mv "${package}/Contents/MacOS/PkgInfo" "${package}/Contents/PkgInfo"
else
    echo "APPLNtrn" > "${package}/Contents/PkgInfo"
fi

# every plug-in bundle (GMIC<G'MIC major>.ofx.bundle among them: GMIC4.ofx.bundle, #2671)
for bundle in "${package}/Contents/Plugins/OFX/Natron"/*.ofx.bundle; do
    bin="$(basename "$bundle" .ofx.bundle)"
    ofx_binary="${bundle}/Contents/MacOS/${bin}.ofx"

    #Strip binary
    if [ -x "$ofx_binary" ] && [ "$COMPILE_TYPE" != "debug" ]; then
        echo "* stripping $ofx_binary";
        # Retain the original binary for QA and use with the util 'atos'
        #mv -f "$ofx_binary" "${binary}_FULL";
        if [ "${BITS}" = "Universal" ] && lipo "$ofx_binary" -verify_arch i386 x86_64; then
            # Extract each arch into a "thin" binary for stripping
            lipo "$ofx_binary" -thin x86_64 -output "${ofx_binary}_x86_64";
            lipo "$ofx_binary" -thin i386   -output "${ofx_binary}_i386";

            # Perform desired stripping on each thin binary.
            strip -S -x -r "${ofx_binary}_i386";
            strip -S -x -r "${ofx_binary}_x86_64";
            # Make the new universal binary from our stripped thin pieces.
            lipo -arch i386 "${ofx_binary}_i386" -arch x86_64 "${ofx_binary}_x86_64" -create -output "${ofx_binary}";

            # We're now done with the temp thin binaries, so chuck them.
            rm -f "${ofx_binary}_i386";
            rm -f "${ofx_binary}_x86_64";
        # Do not strip, otherwise we get the following error "the __LINKEDIT segment does not cover the end of the file"
        #else
        #   strip -S -x -r "${ofx_binary}"
        fi
        #rm -f "${ofx_binary}_FULL";
    else
        echo "$ofx_binary not found for stripping"
    fi
done


if [ "${COMPILE_TYPE:-}" != "debug" ]; then

PLUGINDIR="${package}/Contents/Plugins"
# move all libraries to the same place, put symbolic links instead
for plugin in "${PLUGINDIR}/OFX/Natron"/*.ofx.bundle; do
    pushd "${plugin}/Contents/Libraries"
    # relative path to the ${package}/Contents/Frameworks dir
    frameworks="../../../../../../Frameworks"
    for lib in lib*.dylib; do
        if [ -f "${lib}" ]; then
            if [ -f "$frameworks/${lib}" ]; then
                rm "${lib}"
            else
                mv "${lib}" "$frameworks/${lib}"
            fi
            ln -sf "$frameworks/${lib}" "${lib}"
        fi
    done
    if [ "${COMPILER}" = "clang-omp" ]; then # use clang's OpenMP libraries everywhere
        for l in ${omplibs}; do
            lib="lib${l}.dylib"
            for deplib in "${plugin}"/Contents/MacOS/*.ofx "${plugin}"/Contents/Libraries/lib*dylib ; do
                if [ -f "${deplib}" ]; then
                    install_name_tool -change "${SDK_HOME}/lib/libomp/${lib}" "@executable_path/../Frameworks/${lib}" "${deplib}"
                fi
            done
        done
    fi
    popd # pushd "${plugin}/Contents/Libraries"
done

fi

SDK_HOME="${SDK_HOME:-/opt/local}"
LOCAL="/usr/local"
HOMEBREW="${LOCAL}"
if [ -e "/brew2/local" ]; then
    HOMEBREW="/brew2/local"
elif [ -e "/opt/homebrew" ]; then
    HOMEBREW="/opt/homebrew"
fi
SBKVER="1.2"
QT_VERSION_MAJOR=${QT_VERSION_MAJOR:-5}
if [ "${QT_VERSION_MAJOR}" -lt 5 ]; then
    echo "QT_VERSION_MAJOR ${QT_VERSION_MAJOR} not supported."
    exit 1
fi
QTDIR=${QTDIR:-${SDK_HOME}/libexec/qt${QT_VERSION_MAJOR}}
# the version directory of the Qt frameworks (QtCore.framework/Versions/5/QtCore; Qt 6: Versions/A)
if [ "${QT_VERSION_MAJOR}" = 5 ]; then
    QT_FW_VERSION=5
else
    QT_FW_VERSION=A
fi
PYTHON_HOME=${PYTHON_HOME:-${SDK_HOME}/Library/Frameworks/Python.framework/Versions/${PYVER}}
# The package ships the SDK's ssl and hashlib modules: with an OpenSSL that its Python wasn't
# patched for, they build but don't load (the overlay's python311 and python313 carry the patch).
if ! "${PYTHON_HOME}/bin/python${PYVER}" -c 'import ssl, _hashlib'; then
    echo "Error: the SDK's Python ${PYVER} can't load its ssl and _hashlib modules"
    exit 1
fi

if [ "${QT_VERSION_MAJOR}" = 4 ]; then
    QT_VERSION=$(pkg-config --modversion QtCore)
else
    QT_VERSION=$(pkg-config --modversion Qt${QT_VERSION_MAJOR}Core)
fi
QT_VERSION_MINOR=$(echo $QT_VERSION | cut -d. -f2)

## the Qt frameworks that the DMG ships (#2311)
# shellcheck source=qt-modules.sh
source "${CWD}/qt-modules.sh"
case "${QT_VERSION_MAJOR}" in
5|6)
    qt_libs=()
    for m in "${NATRON_QT_MODULES[@]}"; do
        qt_libs+=( "Qt${m}" )
    done
    unset m
    qt_frameworks_dir="${QTDIR}/lib"
    SBKVER="${QT_VERSION_MAJOR}.${QT_VERSION_MINOR}"
    ;;
esac
STRIP=1

# macdeployqt only works if the package name has the same name as the executable inside:
# ERROR: Could not find bundle binary for "/Users/devernay/Development/workspace/tmp/tmp_deploy/Natron-RB-2.3-201909281526-05aaefe-64-no-installer.app"
# ERROR: "error: otool: can't open file:  (No such file or directory)
app_for_macdeployqt="$(dirname "${package}")/Natron.app"
[ -e  "${app_for_macdeployqt}" ] && rm -rf "${app_for_macdeployqt}"
# make a temporary link to Natron.app
ln -sf "${package}" "${app_for_macdeployqt}"
MACDEPLOYQT_OPTS=( -no-strip )

for bin in "${natronbins[@]}" "${otherbins[@]}"; do
    binary="$app_for_macdeployqt/Contents/MacOS/${bin}"
    bindir="${SDK_HOME}/bin"
    case "${bin}" in
        # the FFmpeg of the license (COMMERCIAL: ffmpeg-lgpl, see common.sh)
        ffmpeg|ffprobe) bindir="${FFMPEG_PATH}/bin";;
    esac
    if [ ! -e "${binary}" ] && [ -e "${bindir}/${bin}" ]; then
        cp "${bindir}/${bin}" "${binary}"
    fi
    if [ -e "${binary}" ]; then
        MACDEPLOYQT_OPTS+=( -executable="${binary}" )
    fi
done

if [ -n "${CODE_SIGN_IDENTITY}" ]; then
    echo "* executing macdeployqt without code signing"
    #MACDEPLOYQT_OPTS+=( -codesign="${CODE_SIGN_IDENTITY}" )
fi
#if [ "${macosx}" -ge 18 ]; then
#    MACDEPLOYQT_OPTS+=( -hardened-runtime )
#fi

echo Executing: "${QTDIR}"/bin/macdeployqt "${app_for_macdeployqt}" "${MACDEPLOYQT_OPTS[@]}"
#echo "********** DISABLED! press return"
#read
"${QTDIR}"/bin/macdeployqt "${app_for_macdeployqt}" "${MACDEPLOYQT_OPTS[@]}"
# remove temp link
rm  "${app_for_macdeployqt}"

# check_qt_refs DIR...: fail if a Mach-O file in the directories DIR... (recursively) loads a Qt
# framework that is not shipped (qt-modules.sh), e.g. a framework that was left out below while
# Natron, a kept plug-in or libpyside2 still links it: the app would not launch.
check_qt_refs() {
    local f fw bad=0
    while IFS= read -r f; do
        for fw in $(otool -L "${f}" 2>/dev/null | tail -n +2 | grep -o -E '/Qt[0-9A-Za-z]+\.framework/' | tr -d / | sort -u); do
            if ! natron_qt_shipped "${fw}"; then
                echo "Error: ${f#"${package}/"} loads ${fw}, which is not one of the Qt modules that Natron ships: add it to tools/jenkins/qt-modules.sh"
                bad=1
            fi
        done
    done < <(find "$@" -type f \( -perm -u+x -o -name '*.dylib' -o -name '*.so' \) -print0 | xargs -0 file -N -F $'\t' | awk -F '\t' '$2 ~ /Mach-O/ {sub(/ \(for architecture [^)]*\):?$/, "", $1); print $1}' | sort -u)
    return "${bad}"
}

# macdeployqt deploys every plug-in of the directories that the binaries need (all of
# imageformats/, which also has qt5-qtwebengine's libqpdf.dylib, linking QtPdf and embedding
# PDFium, when that port is installed; the SDK no longer has it), and the frameworks that these
# plug-ins link: leave out the plug-ins that link a Qt framework that is not shipped
# (qt-modules.sh), the plug-in directories of NATRON_QT_PLUGIN_DIRS_LEFT_OUT and the plug-ins of
# NATRON_QT_PLUGINS_LEFT_OUT, then these frameworks. Nothing that stays may load them (check_qt_refs).
# linked_libs FILE...: the file names of the libraries that the Mach-O files FILE... load (not their
# own ids), one per line
linked_libs() {
    local f id
    for f in "$@"; do
        id=$(otool -D "${f}" 2>/dev/null | awk 'NR > 1 {print; exit}')
        otool -L "${f}" 2>/dev/null | awk -v id="${id}" '/^\t/ && $1 != id {n = $1; sub(/.*\//, "", n); print n}'
    done | sort -u
}
echo "*** Removing the Qt plug-ins and frameworks that Natron doesn't ship"
# (the libraries that they link: the candidates of prune_left_out_libs below)
left_out_links=""
for plugin in "${package}/Contents/PlugIns"/*/*.dylib; do
    [ -f "${plugin}" ] || continue
    # (the Qt frameworks that the plug-in links)
    # shellcheck disable=SC2046 # (one framework name per word)
    if ! natron_qt_plugin_shipped "${plugin}" ||
       ! natron_qt_shipped $(otool -L "${plugin}" | grep -o -E '/Qt[0-9A-Za-z]+\.framework/' | tr -d /); then
        echo "* Leaving out the Qt plug-in ${plugin#"${package}/Contents/PlugIns/"}"
        left_out_links+=$'\n'$(linked_libs "${plugin}")
        rm -f "${plugin}"
        rmdir "$(dirname "${plugin}")" 2>/dev/null || true # (if it is empty now)
    fi
done
for fw in "${package}/Contents/Frameworks"/Qt*.framework; do
    [ -d "${fw}" ] || continue
    if ! natron_qt_shipped "${fw}"; then
        echo "* Leaving out $(basename "${fw}")"
        # shellcheck disable=SC2046 # (the framework's binaries, without spaces in their paths)
        left_out_links+=$'\n'$(linked_libs $(find "${fw}" -type f -perm -u+x))
        rm -rf "${fw}"
    fi
done
unset plugin fw

# prune_left_out_libs DIR CANDIDATES ROOT...: macdeployqt also deploys the libraries that the
# plug-ins and frameworks left out above linked (libmng for qmng, libjasper for qjp2, ...), which
# nothing else may load. Remove those of the CANDIDATES (file names, one per line) that are
# lib*.dylib files of DIR and that no Mach-O file under ROOT... loads (through any name: a symlink
# of DIR counts for its target); a removed library's own libraries become candidates, until none
# goes. Only these candidates: a library of DIR that nothing links, but that is loaded by dlopen
# (a plug-in's optional module), is never removed. The steps below copy every library that they
# need again.
prune_left_out_libs() {
    local dir="$1" candidates="$2" c d f refs lib name removed=1 roots=()
    shift 2
    for d in "$@"; do [ -d "${d}" ] && roots+=( "${d}" ); done # (Contents/Plugins may not be there yet)
    while [ "${removed}" = 1 ]; do
        removed=0
        refs=$(find "${roots[@]}" -type f \( -perm -u+x -o -name '*.dylib' -o -name '*.so' -o -name '*.ofx' \) -print0 | xargs -0 file -N -F $'\t' |
                   awk -F '\t' '$2 ~ /Mach-O/ {sub(/ \(for architecture [^)]*\):?$/, "", $1); print $1}' | sort -u |
                   while IFS= read -r f; do linked_libs "${f}"; done | sort -u)
        refs=$(for name in ${refs}; do
                   echo "${name}"
                   if [ -L "${dir}/${name}" ]; then basename "$(readlink -f "${dir}/${name}")"; fi
               done | sort -u)
        for name in $(for c in ${candidates}; do
                          echo "${c}"
                          if [ -L "${dir}/${c}" ]; then basename "$(readlink -f "${dir}/${c}")"; fi
                      done | sort -u); do
            lib="${dir}/${name}"
            case "${name}" in lib*.dylib) ;; *) continue ;; esac
            [ -f "${lib}" ] && [ ! -L "${lib}" ] || continue
            if ! grep -q -x -F "${name}" <<< "${refs}"; then
                echo "* Leaving out ${name}, which only the left-out Qt plug-ins and frameworks loaded"
                candidates+=$'\n'$(linked_libs "${lib}")
                rm -f "${lib}"
                removed=1
            fi
        done
    done
    # (the symlinks to the removed libraries)
    find "${dir}" -maxdepth 1 -name 'lib*.dylib' -type l ! -exec test -e {} \; -exec rm -f {} \;
}
# (Contents/Plugins, the OFX plug-ins, and Contents/PlugIns, the Qt plug-ins, are one directory on a
# case-insensitive volume, two on a case-sensitive one)
prune_left_out_libs "${package}/Contents/Frameworks" "${left_out_links}" \
    "${package}/Contents/MacOS" "${package}/Contents/Frameworks" "${package}/Contents/PlugIns" "${package}/Contents/Plugins"
unset left_out_links
check_qt_refs "${package}/Contents/MacOS" "${package}/Contents/Frameworks" "${package}/Contents/PlugIns"

natron_binary="${package}/Contents/MacOS/Natron"
libdir="Frameworks"
pkglib="${package}/Contents/${libdir}"

if [ ! -x "${natron_binary}" ]; then
    echo "Error: ${natron_binary} does not exist or is not an executable"
    exit 1
fi

# Natron is built with clang on macOS (compiler-common.sh), as Qt and the MacPorts libraries:
# the GCC runtime (${SDK_HOME}/lib/libgcc) is not bundled.
if otool -L "${natron_binary}" | grep -F -q "${SDK_HOME}/lib/libgcc"; then
    echo "Error: ${natron_binary} uses ${SDK_HOME}/lib/libgcc: build Natron with clang on macOS"
    exit 1
fi
COPY_LIBCXX=0
if otool -L "${natron_binary}" | grep -F -q "@rpath/libc++"; then
    rpath=( $(otool -l "${natron_binary}" | grep -A 3 LC_RPATH | grep path|awk '{ print $2 }') )
    if [ ${#rpath[@]} -gt 0 ]; then
        for r in "${rpath[@]}"; do
            case "$r" in
                "${SDK_HOME}"/libexec/llvm-*/lib)
                    # compiled with LLVM and OpenMP: uses LLVM's libc++
                    COPY_LIBCXX=1
                    COPY_LIBCXX_FROM="$r"
                    ;;
            esac
        done
    fi
fi
if [ "${COPY_LIBCXX}" = 1 ]; then
    echo "* Will copy libc++ from ${COPY_LIBCXX_FROM}"
else
    echo "* Will not copy libc++"
fi

if [ -f "${pkglib}/libc++.1.dylib" ] || [ -f "${pkglib}/libc++abi.1.dylib" ]; then
    echo "Warning: ${pkglib}/libc++.1.dylib or ${pkglib}/libc++abi.1.dylib was copied by macdeployqt"
    rm "${pkglib}/libc++.1.dylib" "${pkglib}/libc++abi.1.dylib" || true
fi

echo "*** Copy and change exec_path of the whole Python framework with libraries..."
rm -rf "${pkglib}/Python.framework"
mkdir -p "${pkglib}/Python.framework/Versions/${PYVER}/lib"
ln -sf "${PYVER}" "${pkglib}/Python.framework/Versions/Current"
cp -r "${PYTHON_HOME}/lib/python${PYVER}" "${pkglib}/Python.framework/Versions/Current/lib/python${PYVER}"
rm -rf "${pkglib}/Python.framework/Versions/Current/Resources"
cp -r "${PYTHON_HOME}/Resources" "${pkglib}/Python.framework/Versions/Current/Resources"
rm -rf "${pkglib}/Python.framework/Versions/Current/Python"
cp "${PYTHON_HOME}/Python" "${pkglib}/Python.framework/Versions/Current/Python"
cp -r "${PYTHON_HOME}/include" "${pkglib}/Python.framework/Versions/Current/"
chmod -R u+w "${pkglib}/Python.framework"
chmod 755 "${pkglib}/Python.framework/Versions/Current/Python"
install_name_tool -id "@executable_path/../Frameworks/Python.framework/Versions/${PYVER}/Python" "${pkglib}/Python.framework/Versions/Current/Python"
ln -sf "Versions/Current/Python" "${pkglib}/Python.framework/Python"

rm -rf "${pkglib}/Python.framework/Versions/Current/lib/python${PYVER}/site-packages/"*
#FILES=`ls -l "${PYTHON_HOME}/lib|awk" '{print $9}'`
#for f in FILES; do
#    #FILE=echo "{$f}" | ${GSED} "s/cpython-34.//g"
#    cp -r "$f" "${pkglib}/Python.framework/Versions/Current/lib/$FILE"
#done

# a few elements of ${package}/Contents/Frameworks/Python.framework/Versions/${PYVER}/lib/python${PYVER}/lib-dynload may load other libraries
DYNLOAD="${pkglib}/Python.framework/Versions/Current/lib/python${PYVER}/lib-dynload"
if [ ! -d "${DYNLOAD}" ]; then
    echo "lib-dynload not present"
    exit 1
fi

echo "*** Copying and fixing ${SDK_HOME} dependencies..."
MPLIBS0="$(for i in "${pkglib}/Python.framework/Versions/Current/Python" "${DYNLOAD}"/*.so; do otool -L "$i" | grep -F "${SDK_HOME}/lib" | grep -F -v ':'; done |sort|uniq |awk '{print $1}')"
# also add first-level and second-level dependencies 
MPLIBS1="$(for i in ${MPLIBS0}; do echo "$i"; otool -L "$i" | grep -F "${SDK_HOME}/lib" | grep -F -v ':'; done |sort|uniq |awk '{print $1}')"
MPLIBS="$(for i in ${MPLIBS1}; do echo "$i"; otool -L "$i" | grep -F "${SDK_HOME}/lib" | grep -F -v ':'; done |sort|uniq |awk '{print $1}')"
for mplib in ${MPLIBS}; do
    if [ ! -f "${mplib}" ]; then
        echo "missing python lib-dynload depend ${mplib}"
        exit 1
    fi
    lib="$(echo "${mplib}" | awk -F / '{print $NF}')"
    if [ "${lib}" = "libc++.1.dylib" ] || [ "${lib}" = "libc++abi.1.dylib" ]; then
        echo "Error: ${lib} being copied from ${mplib}"
        exit 1
    fi
    if [ ! -f "${pkglib}/${lib}" ]; then
        cp "${mplib}" "${pkglib}/${lib}"
        chmod +w "${pkglib}/${lib}"
    fi
    install_name_tool -id "@executable_path/../Frameworks/${lib}" "${pkglib}/${lib}"
    for deplib in "${pkglib}/Python.framework/Versions/Current/Python" "${DYNLOAD}"/*.so; do
	if [ -f "${deplib}" ]; then
            install_name_tool -change "${mplib}" "@executable_path/../Frameworks/${lib}" "${deplib}"
        fi
    done
done

# also fix newly-installed libs
for mplib in ${MPLIBS}; do
    lib="$(echo "${mplib}" | awk -F / '{print $NF}')"
    for mplibsub in ${MPLIBS}; do
        deplib="$(echo "${mplibsub}" | awk -F / '{print $NF}')"
        install_name_tool -change "${mplib}" "@executable_path/../Frameworks/${lib}" "${pkglib}/${deplib}"
    done
done

# The Qt frameworks that the Qt plug-ins need (e.g. QtDBus for platforms/libqcocoa.dylib), and
# those that PySide may load: make sure they are all present
echo "*** Installing Qt plugins dependencies"
for qtlib in "${qt_libs[@]}"; do
    if [ ! -d "${package}/Contents/Frameworks/${qtlib}.framework" ] && [ -f "${qt_frameworks_dir}/${qtlib}.framework/Versions/${QT_FW_VERSION}/${qtlib}" ]; then
        fw="${package}/Contents/Frameworks/${qtlib}.framework"
        binary="${fw}/Versions/${QT_FW_VERSION}/${qtlib}"
        mkdir -p "$(dirname "${binary}")"
        cp "${qt_frameworks_dir}/${qtlib}.framework/Versions/${QT_FW_VERSION}/${qtlib}" "${binary}"
        (cd "${fw}/Versions"; ln -sf "${QT_FW_VERSION}" Current)
        (cd "${fw}"; ln -sf "Versions/Current/${qtlib}" .)
        # copy resources
        if [ -e "${qt_frameworks_dir}/${qtlib}.framework/Versions/${QT_FW_VERSION}/Resources" ]; then
            cp -a "${qt_frameworks_dir}/${qtlib}.framework/Versions/${QT_FW_VERSION}/Resources" "${fw}/Versions/${QT_FW_VERSION}/"
            (cd "${fw}"; ln -sf "Versions/Current/Resources" .)
        fi

        chmod +w "${binary}"
        install_name_tool -id "@executable_path/../Frameworks/${qtlib}.framework/Versions/${QT_FW_VERSION}/${qtlib}" "${binary}"
        for f in "${qt_libs[@]}"; do
            install_name_tool -change "${qt_frameworks_dir}/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "${binary}"
        done
        for lib in libcrypto.4.dylib libdbus-1.3.dylib libpng16.16.dylib libssl.4.dylib libz.1.dylib; do
            install_name_tool -change "${SDK_HOME}/lib/${lib}" "@executable_path/../Frameworks/${lib}" "${binary}"
        done
        for lib in libcrypto.4.dylib libssl.4.dylib; do
            install_name_tool -change "${SDK_HOME}/libexec/openssl4/lib/${lib}" "@executable_path/../Frameworks/${lib}" "${binary}"
        done
    fi
done

if [ "${COMPILER}" = "clang-omp" ]; then
    echo "*** Copying and fixing OpenMP support lib"
    for l in ${omplibs}; do
        lib="lib${l}.dylib"
        cp "${SDK_HOME}/lib/libomp/${lib}" "${pkglib}/${lib}"
        install_name_tool -id "@executable_path/../Frameworks/${lib}" "${pkglib}/${lib}"
    done
    for l in ${omplibs}; do
        lib="lib${l}.dylib"
        #install_name_tool -change "${SDK_HOME}/lib/libomp/${lib}" "@executable_path/../Frameworks/${lib}" "${natron_binary}"
        for deplib in "${pkglib}/"*.dylib "${pkglib}/"*".framework/Versions/${QT_FW_VERSION}/"* "${package}/Contents/MacOS/"*; do
            if [ -f "${deplib}" ] && [ -x "${deplib}" ]; then
                install_name_tool -change "${SDK_HOME}/lib/libomp/${lib}" "@executable_path/../Frameworks/${lib}" "${deplib}"
            fi
        done
    done
fi
# shellcheck disable=SC2043
#for f in Python; do
#    install_name_tool -change "${SDK_HOME}/Library/Frameworks/${f}.framework/Versions/${PYVER}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${PYVER}/${f}" "${natron_binary}"
#done

# fix library ids
echo "*** Fixing library IDs"
pushd "${pkglib}"
for deplib in *.framework/Versions/*/* lib*.dylib; do
    if [ -f "${deplib}" ]; then
        install_name_tool -id "@executable_path/../Frameworks/${deplib}" "${deplib}"
    fi
done
popd # pushd "${pkglib}"


# poppler-data, for Arena's ReadPDF, which only GPL builds have (poppler-data's cidToUnicode,
# nameToUnicode and unicodeMap are GPL-2.0 or GPL-3.0, its COPYING; its cMap is Adobe's)
if [ "${NATRON_LICENSE:-}" = "GPL" ]; then
    echo "*** Copying poppler resources"
    cp -a "${SDK_HOME}/share/poppler" "${package}/Contents/Resources/"
    # Arena's ReadPDF reads poppler-data from <the host's directory>/../Resources/poppler: without its
    # CMaps, a PDF whose CJK fonts are not embedded renders blank ("Missing language pack"), #2922
    [ -s "${package}/Contents/Resources/poppler/cMap/Adobe-Japan1/UniJIS-UCS2-H" ] ||
        { echo "Error: ${SDK_HOME}/share/poppler has no cMap/Adobe-Japan1/UniJIS-UCS2-H (poppler-data)"; exit 1; }
fi


# install PySide in site-packages
if [ "${QT_VERSION_MAJOR}" = 5 ]; then
    PYSIDE_PKG="PySide2"
else
    PYSIDE_PKG="PySide${QT_VERSION_MAJOR}"
fi

echo "*** Installing ${PYSIDE_PKG}..."

# the python "system"
pysys="darwin"
# The python-specific part in the pyside and shiboken library names: PySide2's are built for one
# Python (libpyside2.cpython-311-darwin.5.15.dylib, QtCore.cpython-311-darwin.so), PySide6's for
# the stable ABI (libpyside6.abi3.6.12.dylib, QtCore.abi3.so)
if [ "${QT_VERSION_MAJOR}" = 5 ]; then
    pypart=".cpython-${PYVERNODOT}-${pysys}"
    PYSIDE_MAJOR=2
else
    pypart=".abi3"
    PYSIDE_MAJOR="${QT_VERSION_MAJOR}"
fi

PYLIB="Python.framework/Versions/${PYVER}/lib/python${PYVER}"
PYSIDE="${PYLIB}/site-packages/${PYSIDE_PKG}"
rm -rf "${package}/Contents/Frameworks/${PYSIDE}"
cp -a "${SDK_HOME}/Library/Frameworks/${PYSIDE}" "${package}/Contents/Frameworks/${PYSIDE}"
# Only the PySide modules whose Qt frameworks are all shipped (qt-modules.sh), with their .pyi:
# not e.g. QtWebEngineWidgets or the GPL-3.0-only QtCharts. Nor PySide's Qt tools, which link
# frameworks that Natron doesn't ship (Designer.app: QtDesigner; PySide6 also has Assistant.app,
# Linguist.app, the QML tools and svgtoqml), nor what PySide6 has only to build bindings: its
# headers, documentation, typesystems and glue code, and lib/ (CMake and pkg-config files, and
# links to its libraries for the linker).
rm -rf "${package}/Contents/Frameworks/${PYSIDE}/Designer.app"
if [ "${QT_VERSION_MAJOR}" != 5 ]; then
    for f in Assistant.app Linguist.app lrelease lupdate qmlformat qmllint qmlls qsb svgtoqml doc include typesystems glue lib; do
        rm -rf "${package}/Contents/Frameworks/${PYSIDE}/${f}"
    done
fi
for pymod in "${package}/Contents/Frameworks/${PYSIDE}"/Qt*.so; do
    # (the Qt frameworks that the module links)
    # shellcheck disable=SC2046 # (one framework name per word)
    if ! natron_qt_shipped $(otool -L "${pymod}" | grep -o -E '/Qt[0-9A-Za-z]+\.framework/' | tr -d /); then
        pyname="$(basename "${pymod}")"
        echo "* Leaving out ${PYSIDE_PKG}.${pyname%%.*}"
        rm -f "${package}/Contents/Frameworks/${PYSIDE}/${pyname%%.*}".*
    fi
done
unset pymod pyname
if [ "${QT_VERSION_MAJOR}" = 5 ] || [ "${QT_VERSION_MAJOR}" = 6 ]; then
    PYSHIBOKEN="${PYLIB}/site-packages/shiboken${PYSIDE_MAJOR}"
    cp -a "${SDK_HOME}/Library/Frameworks/${PYSHIBOKEN}" "${package}/Contents/Frameworks/${PYSHIBOKEN}"
    rm -rf "${package}/Contents/Frameworks/${PYSHIBOKEN}/docs"
    # (Shiboken6: also its headers and lib/, as PySide6's above)
    [ "${QT_VERSION_MAJOR}" = 5 ] || rm -rf "${package}/Contents/Frameworks/${PYSHIBOKEN}/include" "${package}/Contents/Frameworks/${PYSHIBOKEN}/lib"
    (cd "${package}/Contents/Frameworks" && ln -sf "${PYSHIBOKEN}/libshiboken${PYSIDE_MAJOR}"*.dylib .)
    (cd "${package}/Contents/Frameworks" && ln -sf "${PYSIDE}/libpyside${PYSIDE_MAJOR}"*.dylib .)
    # The PySide/Shiboken rpaths of every binary (Natron, NatronRenderer, natron-python, ...) are
    # rewritten further down, in the loop over "${bins[@]}", with "|| true": binaries built with
    # "cmake -DNATRON_INSTALL_LAYOUT=PORTABLE" have relative rpaths only, and nothing to rewrite.
    for binary in  "${package}/Contents/Frameworks/${PYSHIBOKEN}"/lib*.dylib "${package}/Contents/Frameworks/${PYSIDE}"/lib*.dylib; do
        for f in "${qt_libs[@]}"; do
            install_name_tool -change "${qt_frameworks_dir}/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "${binary}"
        done
        dylib=$(basename "${binary}")
        install_name_tool -id "@executable_path/../Frameworks/${dylib}" "${binary}"
        install_name_tool -change "${SDK_HOME}/lib/${dylib}" "@executable_path/../Frameworks/${dylib}" "${binary}"
    done
else
    echo "Unsupported Qt version: ${QT_VERSION_MAJOR}"
    exit 1
fi



echo "*** Cleaning Python..."
# remove pyo files
#find "${package}/Contents/Frameworks/${PYLIB}" -type f -name '*.pyo' -exec rm {} \;
# prune large python files
(cd "${package}/Contents/Frameworks/${PYLIB}"; xargs rm -rf || true) < "${INC_PATH}/python-exclude.txt"

pycfg="${package}/Contents/Frameworks/${PYLIB}/config-${PYVER}-${pysys}"
pushd "${pycfg}"
chmod -x Makefile Setup Setup.config Setup.local config.c config.c.in python.o || true
rm -f "libpython${PYVER}.a" "libpython${PYVER}.dylib"
# yes, the static library is actually a link to the dynamic library on OS X (check before doing this on other archs)
ln -sf ../../../Python "libpython${PYVER}.a"
ln -sf ../../../Python "libpython${PYVER}.dylib"
popd # pushd "${package}/Contents/Frameworks/${PYLIB}/config"

(cd "${package}/Contents/Frameworks/Python.framework/Versions/${PYVER}/lib"; ln -sf ../Python "libpython${PYVER}.dylib")

echo "*** Fixing sonames in ${PYSIDE_PKG}..."
pushd "${package}/Contents/Frameworks/${PYSIDE}"
for qtlib in "${qt_libs[@]}" ;do
    for binary in "${qtlib}.so" "${qtlib}${pypart}.so"; do
        if [ ! -e "${binary}" ]; then
            continue
        fi
        install_name_tool -id "@executable_path/../Frameworks/${PYSIDE}/${qtlib}.so" "${binary}"
        for f in "${qt_libs[@]}"; do
            install_name_tool -change "${qt_frameworks_dir}/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "${binary}"
        done

        for l in  pyside${PYSIDE_MAJOR}${pypart}.${SBKVER} shiboken${PYSIDE_MAJOR}${pypart}.${SBKVER}; do
            dylib="lib${l}.dylib"
            install_name_tool -change "${SDK_HOME}/lib/${dylib}" "@executable_path/../Frameworks/${dylib}" "${binary}"
        done

        if otool -L "${binary}" | grep -F "${SDK_HOME}"; then
            echo "Error: MacPorts libraries remaining in ${binary}, please check"
            exit 1
        fi
    done
done
popd

#############################################################################
# Other binaries
echo "*** Fixing sonames in binaries and dynamic libraries..."
pushd "${package}/Contents"
# We also check dynamic libraries, because we've seen issues, e.g. with libavdevice.*.dylib, which is a dependency of ffmpeg and ffprobe
bins=( "${natronbins[@]/#/MacOS/}" "${otherbins[@]/#/MacOS/}" )
while [ ${#bins[@]} -gt 0 ]; do
    more_bins=( )
    for binary in "${bins[@]}"; do
        if [ ! -e "${binary}" ]; then
            continue
        fi
        # Fix Qt libs
        for f in "${qt_libs[@]}"; do
            install_name_tool -change "${qt_frameworks_dir}/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "${binary}"
        done
        for l in  pyside${PYSIDE_MAJOR}${pypart}.${SBKVER} shiboken${PYSIDE_MAJOR}${pypart}.${SBKVER}; do
            dylib="lib${l}.dylib"
            install_name_tool -change "${SDK_HOME}/lib/${dylib}" "@executable_path/../Frameworks/${dylib}" "${binary}"
        done

        # fix macports libs
        MPLIBS0="$(otool -L "${binary}" | grep -F "${SDK_HOME}/lib" | grep -F -v ':' |sort|uniq |awk '{print $1}')"
        # also add first-level and second-level dependencies 
        MPLIBS1="$(for i in ${MPLIBS0}; do echo "$i"; otool -L "$i" | grep -F "${SDK_HOME}/lib" | grep -F -v ':'; done |sort|uniq |awk '{print $1}')"
        MPLIBS="$(for i in ${MPLIBS1}; do echo "$i"; otool -L "$i" | grep -F "${SDK_HOME}/lib" | grep -F -v ':'; done |sort|uniq |awk '{print $1}')"
        for mplib in ${MPLIBS}; do
            if [ ! -f "${mplib}" ]; then
                echo "Error: missing ${binary} depend ${mplib}"
                exit 1
            fi
            lib="$(echo "${mplib}" | awk -F / '{print $NF}')"
            if [ ! -f "${pkglib}/${lib}" ]; then
                echo "* copying missing lib ${lib}"
                if [ "${lib}" = "libc++.1.dylib" ] || [ "${lib}" = "libc++abi.1.dylib" ]; then
                    echo "Error: ${lib} being copied from ${mplib}"
                    exit 1
                fi
                cp "${mplib}" "${pkglib}/${lib}"
                chmod +w "${pkglib}/${lib}"
                install_name_tool -id "@executable_path/../Frameworks/${lib}" "${pkglib}/${lib}"
                more_bins+=( "${pkglib}/${lib}" )
            fi
            install_name_tool -change "${mplib}" "@executable_path/../Frameworks/${lib}" "${binary}"
        done
        # Fix rpath
        if [ ! -x "${binary}" ]; then
            continue
        fi
        if [ "${COMPILER}" = "clang-omp" ]; then
            for l in ${omplibs}; do
                lib="lib${l}.dylib"
                install_name_tool -change "${SDK_HOME}/lib/libomp/${lib}" "@executable_path/../Frameworks/${lib}" "${binary}" || true
            done
        fi
        for f in Python; do
            install_name_tool -change "${SDK_HOME}/Library/Frameworks/${f}.framework/Versions/${PYVER}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${PYVER}/${f}" "${binary}" || true
        done
        
        install_name_tool -rpath "${SDK_HOME}/Library/Frameworks/${PYSHIBOKEN}" "@executable_path/../Frameworks/${PYSHIBOKEN}" "${binary}" || true
        install_name_tool -rpath "${SDK_HOME}/Library/Frameworks/${PYSIDE}" "@executable_path/../Frameworks/${PYSIDE}" "${binary}" || true
    done
    if [ ${#more_bins[@]} -gt 0 ]; then
        bins=( "${more_bins[@]}" )
    else
        bins=( )
    fi
done
popd # "${package}/Contents"

echo "*** Obfuscate the MacPorts/Homebrew/SDK paths..."
# generate a pseudo-random string which has the same length as ${SDK_HOME}
RANDSTR="R7bUU6jiFvqrPy6zLVPwIC3b93R2b1RG2qD3567t8hC3b93R2b1RG2qD3567t8h"
MACPORTSRAND=${RANDSTR:0:${#MACPORTS}}
HOMEBREWRAND=${RANDSTR:1:${#HOMEBREW}}
LOCALRAND=${RANDSTR:2:${#LOCAL}}
SDKRAND=${RANDSTR:3:${#SDK_HOME}}

for deplib in "${pkglib}/"*.framework/Versions/*/* "${pkglib}/"lib*.dylib; do
    if [ ! -f "${deplib}" ]; then
        continue
    fi
    if otool -L "${deplib}" | grep -F "${MACPORTS}"; then
        echo "Error: MacPorts libraries remaining in ${deplib}, please check"
        exit 1
    fi
    if otool -L "${deplib}" | grep -F "${HOMEBREW}"; then
        echo "Error: Homebrew libraries remaining in ${deplib}, please check"
        exit 1
    fi
    if otool -L "${deplib}" | grep -F "${SDK_HOME}"; then
        echo "Error: SDK libraries remaining in ${deplib}, please check"
        exit 1
    fi
done

for bin in "${natronbins[@]}" "${otherbins[@]}"; do
    echo "*** Fixing rpath in ${bin}..."
    binary="${package}/Contents/MacOS/${bin}"
    if [ -f "${binary}" ]; then
        if otool -L "${binary}" | grep -F "${MACPORTS}"; then
            echo "Error: MacPorts libraries remaining in ${binary}, please check"
            exit 1
        fi
        if otool -L "${binary}" | grep -F "${HOMEBREW}"; then
            echo "Error: Homebrew libraries remaining in ${binary}, please check"
            exit 1
        fi
        if otool -L "${binary}" | grep -F "${SDK_HOME}"; then
            echo "Error: SDK libraries remaining in ${binary}, please check"
            exit 1
        fi
        # check if rpath does not contains some path, see https://stackoverflow.com/a/15394738
        rpath=( $(otool -l "${binary}" | grep -A 3 LC_RPATH | grep path|awk '{ print $2 }') )
        if [ ${#rpath[@]} -eq 0 ] || [[ ! " ${rpath[*]} " =~ " @loader_path/../${libdir} " ]]; then
            echo "Warning: The runtime search path in ${binary} does not contain \"@loader_path/../${libdir}\". Please set it in your Xcode project, or link the binary with the flags -Xlinker -rpath -Xlinker \"@loader_path/../${libdir}\" . Fixing it!"
            #exit 1
            install_name_tool -add_rpath "@loader_path/../${libdir}" "${binary}"
        fi
        # remove remnants of llvm path (libraries were copied already)
        if [ ${#rpath[@]} -gt 0 ]; then
            for r in "${rpath[@]}"; do
                case "${r}" in
                    "${SDK_HOME}"/libexec/llvm-*/lib)
                        if [ "${COPY_LIBCXX}" = 1 ] && [ "${COPY_LIBCXX_FROM}" = "${r}" ]; then
                            echo "* Changing rpath ${r} to @loader_path/../${libdir}/libcxx in ${binary}"
                            install_name_tool -rpath "${r}" "@loader_path/../${libdir}/libcxx" "${binary}"
                        else
                            echo "* Removing rpath ${r} from ${binary}"
                            install_name_tool -delete_rpath "${r}" "${binary}"
                        fi
                        ;;
                    "${SDK_HOME}"/lib)
                        echo "* Removing rpath ${r} from ${binary}"
                        install_name_tool -delete_rpath "${r}" "${binary}"
                        ;;
                esac
            done
        fi
        # Test dirs
        if [ ! -d "${pkglib}" ]; then
            mkdir "${pkglib}"
        fi

        ### FIX FRAMEWORKS (must be done before dylibs)
        
        # maydeployqt only fixes the main binary, fix others too
        for f in "${qt_libs[@]}"; do
            install_name_tool -change "${qt_frameworks_dir}/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${QT_FW_VERSION}/${f}" "${binary}"
        done

        # Copy and change exec_path of the whole Python framework with libraries
        # shellcheck disable=SC2043
        for f in Python; do
            install_name_tool -change "${SDK_HOME}/Library/Frameworks/${f}.framework/Versions/${PYVER}/${f}" "@executable_path/../Frameworks/${f}.framework/Versions/${PYVER}/${f}" "${binary}"
        done


        ### FIX DYLIBS
        
        if [ "${COMPILER}" = "clang-omp" ]; then
            for l in ${omplibs}; do
                lib="lib${l}.dylib"
                cp "${SDK_HOME}/lib/libomp/${lib}" "${pkglib}/${lib}"
                install_name_tool -id "@executable_path/../Frameworks/${lib}" "${pkglib}/${lib}"
            done
            for l in ${omplibs}; do
                lib="lib${l}.dylib"
                install_name_tool -change "${SDK_HOME}/lib/libomp/${lib}" "@executable_path/../Frameworks/${lib}" "${binary}"
                for deplib in "${pkglib}/"*.dylib "${pkglib}/"*".framework/Versions/${QT_FW_VERSION}/"*; do
                    if [ -f "${deplib}" ]; then
                        install_name_tool -change "${SDK_HOME}/lib/libomp/${lib}" "@executable_path/../Frameworks/${lib}" "${deplib}"
                    fi
                done
            done
        fi

        # Find out the library dependencies
        # (i.e. ${LOCAL} or ${MACPORTS}), then loop until no changes.
        nfiles=0
        alllibs=( )
        endl=true
        while $endl; do
            #echo -e "\033[1mLooking for dependencies.\033[0m Round" $a
            # see http://stackoverflow.com/questions/7577052/bash-empty-array-expansion-with-set-u
            libs=( $(otool -L "${pkglib}"/*.dylib "${binary}" 2>/dev/null | grep -F compatibility | cut -d\( -f1 | grep -e "${LOCAL}"'\|'"${HOMEBREW}"'\|'"${MACPORTS}"'\|'"${SDK_HOME}" | sort | uniq) )
            if [ -n "${libs[*]-}" ]; then
                # cp option '-n': do not overwrite any existing file (mainly for pyside and shiboken, which were copied before)
                cp -n "${libs[@]}" "${pkglib}" || true
                # shellcheck disable=SC2012
                alllibs=( $(ls "${alllibs[@]+${alllibs[@]}}" "${libs[@]}" | sort | uniq) )
            fi
            # shellcheck disable=SC2012
            nnfiles="$(ls "${pkglib}" | wc -l)"
            if [ "$nnfiles" = "$nfiles" ]; then
                endl=false
            else
                nfiles=$nnfiles
            fi
        done

        # all the libraries were copied, now change the names...
        ## We use @rpath instead of @executable_path/../${libdir} because it's shorter
        ## than /opt/local, so it always works. The downside is that the XCode project
        ## has to link the binary with "Runtime search paths" set correctly
        ## (e.g. to "@loader_path/../Frameworks @loader_path/../Libraries" ),
        ## or the binary has to be linked with the following flags:
        ## -Wl,-rpath,@loader_path/../Frameworks -Wl,-rpath,@loader_path/../Libraries
        if [ -n "${alllibs[*]-}" ]; then
            changes=( )
            for l in "${alllibs[@]}"; do
                changes=( ${changes[@]+"${changes[@]}"} -change "$l" "@rpath/$(basename "$l")" )
            done
            if [ -n "${changes[*]-}" ]; then
                for f in  "${pkglib}"/* "${binary}"; do
                    # avoid directories
                    if [ -f "$f" ]; then
                        chmod +w "$f"
                        if ! install_name_tool "${changes[@]}" "$f"; then
                            echo "Error: 'install_name_tool ${changes[*]} $f' failed"
                            exit 1
                        fi
                        if ! install_name_tool -id "@rpath/$(basename "$f")" "$f"; then
                            echo "Error: 'install_name_tool -id @rpath/$(basename "$f") $f' failed"
                            exit 1
                        fi
                    fi
                done
            fi
        fi

        # extra steps (maybe not really necessary)
        #Change @executable_path for binary deps
        for l in boost_serialization-mt boost_thread-mt boost_system-mt expat.1 cairo.2 pyside${PYSIDE_MAJOR}${pypart}.${SBKVER} shiboken${PYSIDE_MAJOR}${pypart}.${SBKVER} intl.8; do
                lib="lib${l}.dylib"
            install_name_tool -change "${SDK_HOME}/lib/${lib}" "@executable_path/../Frameworks/${lib}" "${binary}"
        done

        # NOT NECESSARY?
        if false; then
            # Fix any remaining MacPorts libs
            alllibs=( "${package}/Contents/Frameworks/"lib*.dylib )
            for l in "${alllibs[@]+${alllibs[@]}}"; do
                lib="$(basename "$l")"
                install_name_tool -change "${SDK_HOME}/lib/${lib}" "@executable_path/../Frameworks/${lib}" "${binary}"
	        done
	    fi

        if otool -L "${binary}" | grep -F "${MACPORTS}"; then
            echo "Error: MacPorts libraries remaining in ${binary}, please check"
            exit 1
        fi
        if otool -L "${binary}" | grep -F "${HOMEBREW}"; then
            echo "Error: Homebrew libraries remaining in ${binary}, please check"
            exit 1
        fi
        if otool -L "${binary}" | grep -F "${SDK_HOME}"; then
            echo "Error: SDK libraries remaining in ${binary}, please check"
            exit 1
        fi

        ${GSED} -e "s@${MACPORTS}@${MACPORTSRAND}@g" -e "s@${HOMEBREW}@${HOMEBREWRAND}@g" -e "s@${LOCAL}@${LOCALRAND}@g" -e "s@${SDK_HOME}@${SDKRAND}@g" --in-place "${binary}"
    fi
done

# The rpaths and library loads into the build machine's MacPorts, Homebrew, /usr/local or SDK
# that are left in Contents/Frameworks (#2142): the obfuscation below would make them relative
# paths (R7bUU6jiFv/lib), which dyld resolves against the current directory. Those libraries were
# copied into the bundle: the rpaths are deleted, and each load (in PySide2's QtUiTools and
# QtOpenGLFunctions modules and tools, Python.app...) names the bundled copy, relative to the file
# (@loader_path). tools/tart/check-system-libs.sh fails on a relative rpath or load in the DMG.
echo "*** Making the build machine's rpaths and library loads bundle-relative"
find "${pkglib}" -type f -print0 | xargs -0 file -N -F $'\t' |
    awk -F '\t' '$2 ~ /Mach-O/ && $1 !~ / \(for architecture [^)]*\):?$/ {print $1}' |
    while IFS= read -r f; do
        # @loader_path/<up>: the path from the file's directory to ${pkglib}
        up=""
        d="$(dirname "${f}")"
        while [ "${d}" != "${pkglib}" ] && [ "${d}" != / ]; do up="../${up}"; d="$(dirname "${d}")"; done
        for r in $(otool -l "$f" | awk '$1 == "cmd" {cmd = $2} $1 == "path" && cmd == "LC_RPATH" {print $2}'); do
            case "${r}" in
                "${MACPORTS}"|"${MACPORTS}"/*|"${HOMEBREW}"|"${HOMEBREW}"/*|"${LOCAL}"|"${LOCAL}"/*|"${SDK_HOME}"|"${SDK_HOME}"/*)
                    echo "* Removing rpath ${r} from ${f}"
                    install_name_tool -delete_rpath "${r}" "${f}"
                    ;;
            esac
        done
        for l in $(otool -l "$f" | awk '$1 == "cmd" {cmd = $2} $1 == "name" && (cmd == "LC_LOAD_DYLIB" || cmd == "LC_LOAD_WEAK_DYLIB" || cmd == "LC_REEXPORT_DYLIB") {print $2}'); do
            case "${l}" in
                "${MACPORTS}"/*|"${HOMEBREW}"/*|"${LOCAL}"/*|"${SDK_HOME}"/*)
                    # the bundled copy: a Qt or other framework, else a library of Frameworks
                    rest=""
                    for p in "${QTDIR}/lib" "${SDK_HOME}/Library/Frameworks" "${MACPORTS}/Library/Frameworks"; do
                        if [ "${l#"${p}"/}" != "${l}" ] && [ -f "${pkglib}/${l#"${p}"/}" ]; then
                            rest="${l#"${p}"/}"
                            break
                        fi
                    done
                    if [ -z "${rest}" ] && [ -f "${pkglib}/$(basename "${l}")" ]; then
                        rest="$(basename "${l}")"
                    fi
                    if [ -z "${rest}" ]; then
                        echo "Error: ${f} loads ${l}, which is not in ${pkglib}"
                        exit 1
                    fi
                    echo "* Changing ${l} to @loader_path/${up}${rest} in ${f}"
                    install_name_tool -change "${l}" "@loader_path/${up}${rest}" "${f}"
                    ;;
            esac
        done
    done

# One last check for MacPorts libs
echo "*** Checking for remaining MacPorts depends"
alllibs=( "${package}/Contents/Frameworks/"lib*.dylib )
for l in "${alllibs[@]+${alllibs[@]}}"; do
    lib="$(basename "$l")"
    
    # NOT NECESSARY?
    if false; then
	for l2 in "${alllibs[@]+${alllibs[@]}}"; do
	    lib2="$(basename "${l2}")"
	    install_name_tool -change "${SDK_HOME}/lib/${lib2}" "@executable_path/../Frameworks/${lib}" "${package}/Contents/Frameworks/${lib}"
	done
    fi
    
    if otool -L "${package}/Contents/Frameworks/${lib}" | grep -F "${MACPORTS}"; then
        echo "Error: MacPorts libraries remaining in ${package}/Contents/Frameworks/${lib}, please check"
        exit 1
    fi
    if otool -L "${package}/Contents/Frameworks/${lib}" | grep -F "${HOMEBREW}"; then
        echo "Error: Homebrew libraries remaining in ${package}/Contents/Frameworks/${lib}, please check"
        exit 1
    fi
    if otool -L "${package}/Contents/Frameworks/${lib}" | grep -F "${SDK_HOME}"; then
        echo "Error: SDK libraries remaining in ${package}/Contents/Frameworks/${lib}, please check"
        exit 1
    fi

    ${GSED} -e "s@${MACPORTS}@${MACPORTSRAND}@g" -e "s@$HOMEBREW@${HOMEBREWRAND}@g" -e "s@${LOCAL}@${LOCALRAND}@g" -e "s@${SDK_HOME}@${SDKRAND}@g" --in-place "${package}/Contents/Frameworks/${lib}"
done

# every bundled library has a licence entry (#2228)
"$CWD"/check-licenses.sh "$TMP_PATH/Natron" "${package}/Contents/Frameworks" "${package}/Contents/Plugins/OFX/Natron/"*.ofx.bundle/Contents/Libraries
# The corresponding source of the package (#2366): no LGPL library linked statically (checked
# before the binaries are stripped below; the plug-ins' strip above is for Universal i386
# builds only), then SOURCES.txt (where the source is, on SourceForge) and the manifest of every source, which the
# maintainer's "tools/license/source-archive.sh stage" reads to upload the sources
"$LICENSE_TOOLS"/check-static-lgpl.sh "${package}"
source_archive_git=()
for d in "$TMP_PATH"/openfx-io "$TMP_PATH"/openfx-misc "$TMP_PATH"/openfx-arena "$TMP_PATH"/openfx-gmic; do
    if [ -d "$d/.git" ]; then source_archive_git+=(-g "$d"); fi
done
# what a plug-in links statically, which no bundled library belongs to: the port ImageMagick7
# +natron (openfx-arena, -l), and OSMesa with its LLVM (openfx-misc's Shadertoy, -M: built by
# osmesa-install, not a port; their source is part of Shadertoy's, which is GPL)
source_archive_static=()
if [ -d "${package}/Contents/Plugins/OFX/Natron/Arena.ofx.bundle" ]; then source_archive_static+=(-l ImageMagick7); fi
if [ -d "${package}/Contents/Plugins/OFX/Natron/Shadertoy.ofx.bundle" ]; then source_archive_static+=(-M "$OSMESA_PATH:$LLVM_PATH"); fi
# MACOS_SDK_SOURCES: the sources of the SDK (its "collect -S" output, extracted: macos_dmg.yml, and
# ~admin/natron-sdk-sources in the tart image, natron-build.sh), which list every port at its
# installed version: a bundled file's port (or a port with a file of the same name) that the SDK
# left at its version, whose Portfile the ports tree no longer has, is taken from them (-P)
source_archive_sdk=()
if [ -n "${MACOS_SDK_SOURCES:-}" ]; then source_archive_sdk=(-P "$MACOS_SDK_SOURCES"); fi
env NATRON_VERSION="${NATRON_VERSION_STRING:-}" "$LICENSE_TOOLS"/source-archive.sh collect -p macos -a "$(uname -m)" -n "$TMP_PATH/Natron" \
    -o "${package}/Contents/Resources/sources" -s "${package}/Contents/Resources/SOURCES.txt" ${source_archive_git[@]+"${source_archive_git[@]}"} \
    ${source_archive_static[@]+"${source_archive_static[@]}"} ${source_archive_sdk[@]+"${source_archive_sdk[@]}"} "${package}/Contents"
# GPL packages: the bundled LibRaw has both GPL demosaic packs (AMaZE included), as the licence
# notices say
if [ "${NATRON_LICENSE:-}" = "GPL" ]; then
    "$CWD"/check-gpl-libraw.sh "${package}"
fi

# and now, obfuscate all the default paths in dynamic libraries

find "${pkglib}" -type f -exec ${GSED} -e "s@${MACPORTS}@${MACPORTSRAND}@g" -e "s@$HOMEBREW@${HOMEBREWRAND}@g" -e "s@${LOCAL}@${LOCALRAND}@g" -e "s@${SDK_HOME}@${SDKRAND}@g" --in-place {} \;

if [ "${STRIP}" = 1 ]; then
    echo "*** Strip executables..."
    for bin in "${natronbins[@]}" "${otherbins[@]}"; do
        binary="${package}/Contents/MacOS/${bin}";

        if [ -x "${binary}" ] && [ "$COMPILE_TYPE" != "debug" ]; then
            echo "* stripping ${binary}";
            # Retain the original binary for QA and use with the util 'atos'
            #mv -f "${binary}" "${binary}_FULL";
            if [ "${BITS}" = "Universal" ] && lipo "${binary}" -verify_arch x86_64 i386; then
                # Extract each arch into a "thin" binary for stripping
                lipo "${binary}" -thin x86_64 -output "${binary}_x86_64";
                lipo "${binary}" -thin i386   -output "${binary}_i386";

                # Perform desired stripping on each thin binary.
                strip -S -x -r "${binary}_i386";
                strip -S -x -r "${binary}_x86_64";

                # Make the new universal binary from our stripped thin pieces.
                lipo -arch i386 "${binary}_i386" -arch x86_64 "${binary}_x86_64" -create -output "${binary}";


                # We're now done with the temp thin binaries, so chuck them.
                rm -f "${binary}_i386";
                rm -f "${binary}_x86_64";
# Do not strip, otherwise we get the following error "the __LINKEDIT segment does not cover the end of the file"
# else
#               strip -S -x -r "${binary}"
            fi
            #rm -f "${binary}_FULL";
        fi
    done
fi

# copy LLVM's libc++ if the binaries use it (built with a MacPorts clang: see the rpaths above)
if [ "$COPY_LIBCXX" = 1 ]; then
    echo "*** Copying libc++ and libc++abi from ${COPY_LIBCXX_FROM} to ${package}/Contents/Frameworks/libcxx"
    mkdir -p "${package}/Contents/Frameworks/libcxx"
    cp "${COPY_LIBCXX_FROM}/libc++.1.dylib" "${package}/Contents/Frameworks/libcxx"
    cp "${COPY_LIBCXX_FROM}/libc++abi.1.dylib" "${package}/Contents/Frameworks/libcxx"
fi


export PY_BIN="${SDK_HOME}/bin/python${PYVER:-}"
export PYDIR="${pkglib}/Python.framework/Versions/${PYVER}/lib/python${PYVER}"
. "${CWD}/zip-python.sh"
NATRON_PYTHON="${package}/Contents/MacOS/natron-python"

# Install pip
if [ -x "${NATRON_PYTHON}" ]; then
    #"${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${CODE_SIGN_MAIN_OPTS[@]}" "${NATRON_PYTHON}"
    #"${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${package}/Contents/Frameworks/Python.framework" "${DYNLOAD}/"*.so
    echo "*** Installing pip"
    pushd "${PYDIR}/../.."
    # pip and the Python packages that Natron ships (qtpy, and other useful ones), at the versions
    # and with the sha256 of sdk-common.sh and common.sh, installed by the SDK's Python into the
    # bundle's site-packages
    PYTHON_PATH="$SDK_HOME/lib/python${PYVER}"
    bundle_python_packages "${PY_EXE}" --upgrade --target "${PYDIR}/site-packages" -- \
        "${PYTHON_SETUPTOOLS_REQUIREMENTS[@]}" "$PYTHON_PACKAGING_REQUIREMENT" \
        "${BUNDLED_PYTHON_REQUIREMENTS[@]}" "$BUNDLED_PYTHON_PSUTIL"
    # Run extra user provided pip install scripts
    if [ -f "${EXTRA_PYTHON_MODULES_SCRIPT:-}" ]; then
        "${PY_EXE}" "$EXTRA_PYTHON_MODULES_SCRIPT" || true
    fi
    # "${PY_EXE}" -m compileall -f "${PYDIR}/site-packages"
    "${PY_EXE}" -m compileall -f -q "${PYDIR}"
fi

# Before signing: only the Qt frameworks of qt-modules.sh, and nothing in the app (PySide2 included)
# loads another one
echo "*** Checking that the app has and loads only the Qt frameworks of qt-modules.sh"
natron_qt_check_libs "${pkglib}"
check_qt_refs "${package}/Contents"

# Must be done before signing frameworks, because these are sealed resources
if [ -x "${NATRON_PYTHON}" ]; then
    echo "* Signing python shared objects"
    find "${DYNLOAD}" -iname '*.so' -or -iname '*.dylib'| while read libfile; do
        "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${libfile}"
    done
    find "${PYDIR}/site-packages" -iname '*.so' -or -iname '*.dylib'| while read libfile; do
        "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${libfile}"
    done
    rm -rf "${PYDIR}/__pycache__" "${PYDIR}/*/__pycache__" || true
fi

echo "*** Signing frameworks"
pushd "${package}/Contents/Frameworks"
"${CODESIGN}" "${CODE_SIGN_OPTS[@]}" ./*.framework
popd

echo "*** Signing libraries"
(cd "${package}/Contents/Frameworks"; "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" ./*.dylib)

echo "* Signing OFX plugins"
(cd "${package}/Contents/Plugins/OFX/Natron"; "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" ./*.bundle)

echo "*** Signing extra binaries"
(cd "${package}/Contents/MacOS"; "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${CODE_SIGN_MAIN_OPTS[@]+"${CODE_SIGN_MAIN_OPTS[@]}"}" !(Natron))
echo "*** Signing app"
"${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${CODE_SIGN_MAIN_OPTS[@]+"${CODE_SIGN_MAIN_OPTS[@]}"}" "${package}"

if [ -f "${pkglib}/libc++.1.dylib" ] || [ -f "${pkglib}/libc++abi.1.dylib" ]; then
    echo "Error: ${pkglib}/libc++.1.dylib or ${pkglib}/libc++abi.1.dylib was copied by mistake"
    exit 1
fi


# # "${CODESIGN}" again for safety
# if [ "${QT_VERSION_MAJOR}" = 5 ]; then
#     # extra "${CODESIGN}" using macdeployqt
#     # macdeployqt only works if the package name has the same name as the executable inside:
#     app_for_macdeployqt="$(dirname "${package}")/Natron.app"
#     [ -f  "${app_for_macdeployqt}" ] && rm "${app_for_macdeployqt}"
#     # make a temporary link to Natron.app
#     ln -sf "${package}" "${app_for_macdeployqt}"
#     echo Executing: "${QTDIR}"/bin/macdeployqt "${app_for_macdeployqt}" "${MACDEPLOYQT_OPTS[@]}"
#     "${QTDIR}"/bin/macdeployqt "${app_for_macdeployqt}" "${MACDEPLOYQT_OPTS[@]}"
#     # remove temp link
#     rm  "${app_for_macdeployqt}"
# fi
# "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" \
#  "${package}/Contents/Frameworks"/*.framework \
#  "${package}/Contents/Frameworks"/*.dylib \
#  "${DYNLOAD}/"*.so \
#  "${PYDIR}/site-packages/"*/*.so
# "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${CODE_SIGN_MAIN_OPTS[@]+"${CODE_SIGN_MAIN_OPTS[@]}"}" \
#  "${package}" \
#  "${package}/Contents/MacOS"/*

# The Tests below (and the plug-in documentation generator, when gen-natron-doc.sh runs it) run
# Natron from the package, which imports the PyPlugs of Contents/Plugins/PyPlugs and of the OFX
# bundles (Contents/Resources/PyPlugs, #1854): no __pycache__ may be written into the package
# (#1923). The OFX bundles are signed above and not again, so a __pycache__ in them would also make
# the final codesign --verify --deep --strict fail.
export PYTHONDONTWRITEBYTECODE=1
# Generate documentation
cd "${CWD}"
echo "*** Generating doc"
bash gen-natron-doc.sh

cd "${TMP_BINARIES_PATH}"


# At this point we can run Natron unit tests to check that the deployment is ok.
echo "*** Run basic unit tests"
# Check manually that the Tests file is there, because gtimeout crashes if binary is not present
if [ ! -e "${PORTABLE_DIRNAME}.app/Contents/MacOS/Tests" ]; then
    echo "${PORTABLE_DIRNAME}.app/Contents/MacOS/Tests is not present! This is a bug"
    exit 1
fi
# The only run of the unit tests in the build (build-natron.sh doesn't run them): a failed test
# fails the build, with Qt 5 too, as on Linux and Windows. run_with_backtrace (common.sh): a hung
# test prints the backtraces of all threads (lldb) before it is stopped (#2179). lldb can't attach
# to a program signed with the hardened runtime (above) unless it has the get-task-allow
# entitlement, which notarization refuses: Tests, deleted below before the package is sealed and
# notarized, is re-signed with it for this run. The shipped binaries (NatronRenderer, which the
# Natron-Tests suites run from the DMG) keep their signature: a hung one is stopped without
# backtraces.
if [ -f "${TMP_BINARIES_PATH}/natron.entitlements" ]; then
    sed 's|^</dict>|    <key>com.apple.security.get-task-allow</key>\
    <true/>\
</dict>|' "${TMP_BINARIES_PATH}/natron.entitlements" > "${TMP_BINARIES_PATH}/natron-tests.entitlements"
    "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" --options runtime --entitlements "${TMP_BINARIES_PATH}/natron-tests.entitlements" \
        "${PORTABLE_DIRNAME}.app/Contents/MacOS/Tests"
fi
rm -rf "$HOME/Library/Caches/INRIA/Natron"* &> /dev/null || true
run_with_backtrace 1800 "${PORTABLE_DIRNAME}.app/Contents/MacOS/Tests"
rm "${PORTABLE_DIRNAME}.app/Contents/MacOS/Tests"

# Issue with __pycache__ being generated inside the python directories:
# https://developer.apple.com/forums/thread/75060
# This may prevent further runs of Natron...
if [ -x "${NATRON_PYTHON}" ]; then
    rm -rf "${PYDIR}/__pycache__" "${PYDIR}/*/__pycache__" || true
    "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${package}/Contents/Frameworks/Python.framework"
    # Make the python directories read-only so that  no __pycache__ is created,
    # because that would break the signature.
    chmod -R a-w "${PYDIR}"
fi

echo "*** Signing app again to seal resources"
"${CODESIGN}" "${CODE_SIGN_OPTS[@]}" "${CODE_SIGN_MAIN_OPTS[@]+"${CODE_SIGN_MAIN_OPTS[@]}"}" "${package}"

echo "*** Checking app signature"
CODE_SIGN_VERIFY_OPTS=(  --verify --deep --verbose=2 )
if [ "${macosx}" -ge 15 ]; then
    # On macOS >= 10.11 El Capitan we can use --strict
    CODE_SIGN_VERIFY_OPTS+=( --strict )
fi
"${CODESIGN}" "${CODE_SIGN_VERIFY_OPTS[@]}" "${package}"


# A COMMERCIAL build must not contain or link any GPL library (#1302, #1177)
if [ "${NATRON_LICENSE:-}" = "COMMERCIAL" ]; then
    echo "*** Checking that the COMMERCIAL app has no GPL component"
    "${CWD}"/check-commercial-bundle.sh "${package}"
fi

echo "*** Checking that nothing in the app links OpenSSL 3"
"${CWD}"/check-openssl3.sh "${package}"

# Nothing that the app ships may be past its VFX Reference Platform cap (G49: Python, Boost,
# NumPy, OpenEXR, Imath, OpenColorIO), read from the names of its files
python3 -I "$VFX_CAPS" package --platform macos "${package}"

echo "*** Creating the disk image"
# Make the dmg
APP_NAME=Natron

DMG_FINAL="${INSTALLER_BASENAME}.dmg"
DMG_TMP="tmp${DMG_FINAL}"


if [ -f "${TMP_BINARIES_PATH}/splashscreen.png" ]; then
    DMG_BACK="${TMP_BINARIES_PATH}/splashscreen.png"
else 
    DMG_BACK="${TMP_BINARIES_PATH}/splashscreen.jpg"
fi

if [ ! -f "${DMG_BACK}" ]; then
    echo "Could not find ${DMG_BACK}, make sure it was copied properly"
fi

if [ -e /Volumes/"${APP_NAME}" ]; then
    umount -f /Volumes/"${APP_NAME}"
fi
if [ -e "${DMG_TMP}" ]; then
    rm -f "${DMG_TMP}"
fi
if [ -e "${DMG_FINAL}" ]; then
    rm -f "${DMG_FINAL}"
fi

# Name the portable archive to the name of the application
mv "${PORTABLE_DIRNAME}.app" "${APP_NAME}.app"
# --- Build the styled DMG without Finder/AppleScript (no TCC dependency) ---
# Historically the window background and icon layout were applied by driving
# Finder via AppleScript (osascript). That requires GUI Automation (TCC)
# permission and fails in headless/CI or unprivileged sessions with a
# "-10004 privilege violation". We now write the .DS_Store layout directly with
# dmgbuild (https://dmgbuild.readthedocs.io), which needs no Finder.
# dmgbuild availability is verified early by launchBuildMain.sh; installation is
# documented in INSTALL_MACOS.md ("macOS packaging tools").

# reduce contrast / brighten the background image (unchanged behaviour)
DMG_BACK_NAME="$(basename "${DMG_BACK}")"
DMG_BACK_TMP="$(pwd)/dmg-background-${DMG_BACK_NAME}"
oiiotool -i "${DMG_BACK}" --powc 0.3 -o "${DMG_BACK_TMP}"

# window size follows the background image; icon layout unchanged
# (104px icons, app at (120,180), Applications alias at (400,180))
# (sips is part of macOS). Finder draws the background at its size in points
# (pixels at 72 dpi), from the top left of the window's content, and the
# WindowBounds of the .DS_Store are the whole window, title bar included: the
# window is taller than the background by the title bar, or the bottom of the
# background is hidden. The title bar is 32 points on macOS 27 (measured); on
# other versions it may differ, leaving a small band of the window's colour
# below the background or hiding a few points of it. A user who shows
# Finder's status bar in every window (View > Show Status Bar) still loses its
# height: ShowStatusBar of the .DS_Store doesn't hide it.
DMG_TITLE_BAR=32
# the image that dmgbuild uses, oiiotool's output
dmg_width=$(sips -g pixelWidth "${DMG_BACK_TMP}" | awk '/pixelWidth:/ {print $2}')
dmg_height=$(sips -g pixelHeight "${DMG_BACK_TMP}" | awk '/pixelHeight:/ {print $2}')
dmg_dpi_x=$(sips -g dpiWidth "${DMG_BACK_TMP}" | awk '/dpiWidth:/ {printf "%d", $2 + 0.5}')
dmg_dpi_y=$(sips -g dpiHeight "${DMG_BACK_TMP}" | awk '/dpiHeight:/ {printf "%d", $2 + 0.5}')
if [ -z "${dmg_width}" ] || [ -z "${dmg_height}" ]; then
    echo "Error: cannot read the size of the DMG background ${DMG_BACK_TMP}" >&2
    exit 1
fi
# compared as strings, so that a missing or unreadable resolution fails too
if [ "${dmg_dpi_x}" != 72 ] || [ "${dmg_dpi_y}" != 72 ]; then
    # the window would not match the background: Finder sizes it in points
    echo "Error: the DMG background ${DMG_BACK_TMP} is ${dmg_dpi_x:-?}x${dmg_dpi_y:-?} dpi; it must be 72 dpi (one pixel per point)" >&2
    exit 1
fi
dmg_window_height=$(( dmg_height + DMG_TITLE_BAR ))

cat > dmgbuild_settings.py <<EOT
import os.path
app = os.path.abspath("${APP_NAME}.app")
appname = os.path.basename(app)
format = "UDBZ"                      # bzip2-compressed, as before
volume_name = "${APP_NAME}"
files = [app]
symlinks = {"Applications": "/Applications"}
background = os.path.abspath("${DMG_BACK_TMP}")
window_rect = ((200, 200), (${dmg_width}, ${dmg_window_height}))
default_view = "icon-view"
show_icon_preview = False
icon_size = 104
icon_locations = {appname: (120, 180), "Applications": (400, 180)}
EOT

rm -f "${DMG_FINAL}"
dmgbuild -s dmgbuild_settings.py "${APP_NAME}" "${DMG_FINAL}"
rm -f dmgbuild_settings.py "${DMG_BACK_TMP}"

# Sign the DMG only with a real identity. Once a browser has quarantined it,
# macOS refuses to open an ad-hoc signed DMG ("Apple could not verify ... is
# free of malware"), while it mounts an unsigned one and checks only the app,
# which "Open Anyway" in System Settings → Privacy & Security then allows.
if [ "${CODE_SIGN_IDENTITY}" != "-" ]; then
    "${CODESIGN}" "${CODE_SIGN_OPTS[@]}" -i "${BUNDLE_ID}" "${DMG_FINAL}" || echo "Warning: codesign of ${DMG_FINAL} failed (no signing identity?); continuing unsigned."
fi

# Rename to the original portable dir name so that the unit tests script can be the same
# than the one used for other platforms
mv "${APP_NAME}.app" "${PORTABLE_DIRNAME}.app"

# (dmgbuild manages its own temporary image; there is no DMG_TMP to remove)
#rm -rf splashscreen.*


# echo "* Checking that the image can be mounted"
# DIRNAME=`hdiutil attach "${DMG_FINAL}" | grep -F /dev/disk | grep -F Apple_HFS|${GSED} -e 's@.*/Volumes@/Volumes@'`
# if [ -z "${DIRNAME:-}" ]; then
#     echo "Error: cannot find disk image mount point for '${DMG_FINAL}'"
#     exit 1
# else
#     DISK=`echo $DIRNAME | ${GSED} -e s@/Volumes/@@`
#     hdiutil eject "/Volumes/${DISK}"
# fi
if [ -d "${BUILD_ARCHIVE_DIRECTORY}" ]; then
    rm -rf "${BUILD_ARCHIVE_DIRECTORY}"
fi
mkdir -p "${BUILD_ARCHIVE_DIRECTORY}"
mv "${DMG_FINAL}" "${BUILD_ARCHIVE_DIRECTORY}/"

echo "*** Artifacts:"
ls -R  "${BUILD_ARCHIVE_DIRECTORY}"
echo "*** OSX installer: done!"

# Local variables:
# mode: shell-script
# sh-basic-offset: 4
# sh-indent-comment: t
# indent-tabs-mode: nil
# End:
