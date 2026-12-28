#!/bin/bash
# Copy the licences of the libraries bundled in an OFX plug-in bundle into it: one directory per
# package in <licence directory>, and <licence directory>/LIBRARIES.txt, "<library> <package>
# <version>" lines. The one copy of this script, for the repositories that bundle libraries
# (openfx-io, openfx-arena, and Natron if it wants), as sdk_release.sh; they run it from a
# checkout of NatronGitHub/Natron at the commit they pin, with tools/license.
#
#   collect_bundled_licenses.sh [-s] [-f <sources>] [-o <licence directory>] <platform> <bundle> [<SDK>]
#
# <platform>: linux, windows or macos. <bundle>: the <name>.ofx.bundle directory, whose bundled
# libraries are, as check-bundled-licenses.sh reads them, the *.so, *.so.N, *.dll, *.dylib and
# *.framework entries of Libraries (linux), Contents/Win64 (windows), Contents/Libraries and
# Contents/Frameworks (macos); on linux also those of Contents/Linux-* (openfx-io's testing
# bundles keep them next to the plug-in binary). <licence directory>: by default
# <bundle>/Contents/Resources/Licenses.
# <SDK>: where the libraries were copied from: Natron's Linux SDK (e.g. /opt/Natron-sdk; none for
# the system libraries only), the MSYS2 prefix (windows, default MINGW_PREFIX), the MacPorts prefix
# of Natron's macOS SDK (macos, default /opt/local).
# -f <sources>: "<bundled library> <path it was copied from>" lines (paths as cygpath -u or
# Windows paths); without it, each library is looked up by name in <SDK>'s lib, lib64, bin,
# libexec and Library/Frameworks, then below them, then (linux) in the system library
# directories. When <SDK> has several copies of that name (MacPorts' qt5 and qt6 frameworks,
# giflib5's and giflib6's libgif.7.dylib), the one the bundled copy was made from: identical
# content, or the same LC_UUID (macos) or GNU build-id (linux), which install_name_tool, strip,
# patchelf and codesign keep; none or several matching is an error (status 2) that names them.
# Pass -f when the libraries come from several prefixes (e.g. an FFmpeg built into its own prefix).
# -s: strict: exit with status 1 if there was any warning (a missing licence text, a failed SPDX
# download, several installed versions of a library).
#
# The package of each library (the file a symlink points to, readlink -f):
# - a Debian package (dpkg): its copyright file, and the texts of /usr/share/common-licenses that
#   the copyright files refer to, once, in common-licenses/;
# - an RPM (rpm): its licence files (rpm -qL), with their paths below /usr/share/licenses;
# - an MSYS2 package (pacman, windows): PACKAGE-INFO.txt (pacman -Qi) and its share/licenses files;
#   and always its component's texts (below), because Natron's components/README.md says under
#   which licence the bundle conveys it (Cairo's and mpg123's LGPL-2.1 code under the GPL 3.0, as
#   LGPL-2.1 section 3 allows), which the package's own files don't (they are only its COPYING
#   and LGPL-2.1 texts);
# - a MacPorts port (port, macos): the licence files among its files (port contents), with their
#   paths below <SDK>, or PORT-INFO.txt (port info); and always its component's texts (below),
#   because those files can be third-party ones (qt6-qtbase has only CMake scripts' COPYING);
# - a library below Natron's Linux SDK that no package owns: "natron-sdk", version the SDK's hash,
#   with the SDK's natron-sdk.txt;
# - a library that the caller's CI built into a prefix: the only directory of
#   <prefix>/share/licenses, version "-";
# - else "natron-components", or "none" if Natron's lists don't have it either (a warning).
# A library whose package has no licence file gets, with a notice, the licence texts that
# Natron's tools/license/bundled-libraries.txt gives its component (the files of
# tools/license/components, and its README.md, which names each component and its licence), and
# the SPDX texts of the licences that its package lists (spdx/<id>.txt), or a warning when neither
# has a text; a failed SPDX download is a warning (an id that SPDX doesn't have isn't). The SPDX
# texts of an MSYS2 package's spdx: licences, which are exact and can differ from its component's
# (MSYS2's ffmpeg is GPL-3.0-or-later), are always added; those of pacman's legacy names and of
# MacPorts' licence names, which are only categories ("GPL", "BSD" for any BSD licence), only
# when Natron's lists don't have the package's component.
# A licence text of Natron's lists that can't be copied is an error (exit status 2, as the other
# errors in the inputs).
# The natron-sdk libraries always get their component's texts. A library that
# bundled-libraries.txt doesn't list gets a notice: Natron's check-bundled-licenses.sh would
# fail on a Natron package that bundles it.
# Runs with macOS' bash 3.2 (no associative arrays, mapfile or ${x,,}). Tested by
# collect_bundled_licenses_test.sh.
set -euo pipefail

usage() {
    echo "usage: $0 [-s] [-f <sources>] [-o <licence directory>] linux|windows|macos <bundle> [<SDK>]" >&2
    exit 2
}

here=$(cd "$(dirname "$0")" && pwd)
# Natron's licence lists (tools/license of the same checkout)
NATRON_LICENSE_DIR=${NATRON_LICENSE_DIR:-$here/../../tools/license}
# the licence texts of https://github.com/spdx/license-list-data, at a pinned release
SPDX_LICENSE_LIST=v3.29.0
spdx_url=https://raw.githubusercontent.com/spdx/license-list-data/$SPDX_LICENSE_LIST/text
# Debian's copyright files and the common licences they refer to (variables for the test)
DEBIAN_DOC=${DEBIAN_DOC:-/usr/share/doc}
COMMON_LICENSES=${COMMON_LICENSES:-/usr/share/common-licenses}

strict=0 sources='' licdir=''
while getopts 'sf:o:' opt; do
    case $opt in
    s) strict=1 ;;
    f) sources=$OPTARG ;;
    o) licdir=$OPTARG ;;
    *) usage ;;
    esac
done
shift $((OPTIND - 1))
[ $# -ge 2 ] && [ $# -le 3 ] || usage
platform=$1 bundle=$2 sdk=${3:-}
case $platform in
linux) libdirs=("$bundle/Libraries" "$bundle"/Contents/Linux-*) ;;
windows) libdirs=("$bundle/Contents/Win64") sdk=${sdk:-${MINGW_PREFIX:-}} ;;
macos) libdirs=("$bundle/Contents/Libraries" "$bundle/Contents/Frameworks") sdk=${sdk:-/opt/local} ;;
*) usage ;;
esac
[ -d "$bundle" ] || { echo "Error: $bundle is not a directory" >&2; exit 2; }
[ -z "$sources" ] || [ -f "$sources" ] || { echo "Error: $sources not found" >&2; exit 2; }
licdir=${licdir:-$bundle/Contents/Resources/Licenses}
components=$NATRON_LICENSE_DIR/components
rules_file=$NATRON_LICENSE_DIR/bundled-libraries.txt
for f in "$rules_file" "$components/README.md"; do
    [ -f "$f" ] || { echo "Error: $f not found (NATRON_LICENSE_DIR: Natron's tools/license)" >&2; exit 2; }
done
# the lines of bundled-libraries.txt, without comments, blank lines and CRs (a checkout with
# core.autocrlf=true has CRLF lines); keep in step with tools/license/check-bundled-licenses.sh,
# which reads them the same way
rules=$(tr -d '\r' < "$rules_file" | sed -e 's/#.*//' -e '/^[[:space:]]*$/d')
# Natron's Linux SDK: its natron-sdk.txt (its id is the version; hash in the SDKs made before
# tools/sdk-pins.txt pinned them)
sdk_version=-
if [ "$platform" = linux ] && [ -n "$sdk" ]; then
    [ -f "$sdk/natron-sdk.txt" ] || { echo "Error: $sdk (the SDK) has no natron-sdk.txt" >&2; exit 2; }
    sdk_version=$(sed -n 's/^id //p' "$sdk/natron-sdk.txt")
    [ -n "$sdk_version" ] || sdk_version=$(sed -n 's/^hash //p' "$sdk/natron-sdk.txt")
    sdk_version=${sdk_version:--}
fi

warnings=0
warn() { echo "::warning::$*"; warnings=$((warnings + 1)); }
notice() { echo "::notice::$*"; }

# component LIB: print "<component>;<licence files>" of the first rule of bundled-libraries.txt
# whose ERE matches LIB (nothing if none does); keep in step with the matching of
# tools/license/check-bundled-licenses.sh
component() {
    # (the rules from the environment: awk -v would interpret their backslashes)
    RULES="$rules" awk -v lib="$1" 'BEGIN {
        n = split(ENVIRON["RULES"], lines, "\n")
        for (i = 1; i <= n; i++) {
            split(lines[i], f, ";")
            for (j = 1; j <= 3; j++) gsub(/^[ \t]+|[ \t]+$/, "", f[j])
            if (lib ~ f[1]) { print f[2] ";" f[3]; exit }
        }
    }'
}

# component_texts DIR LIB: copy the licence files of LIB's component, and components/README.md,
# into DIR; print "<component>: <files>" ("<component>: README.md" when the README's line says
# where the licence is), nothing if bundled-libraries.txt doesn't list LIB; status 1, with an
# error, if a file can't be copied (its callers then exit with status 2: a $(...) doesn't inherit
# set -e)
component_texts() {
    local c name files f
    c=$(component "$2")
    [ -n "$c" ] || return 0
    name=${c%%;*} files=${c#*;}
    mkdir -p "$1"
    for f in README.md $files; do
        cp "$components/$f" "$1/" || { echo "Error: can't copy $components/$f (of $name, in $rules_file)" >&2; return 1; }
    done
    echo "$name: ${files:-README.md}"
}

# pacman's legacy licence names (a pacman -Qi licence that isn't spdx:...): gmp "LGPL3 GPL",
# lame "LGPL", x265 "GPL", opencore-amr "Apache", Natron's natron_seexpr-git "Apache2" and "GPL2"
# (the Arch meaning); "custom" has no SPDX text
legacy_spdx() {
    case $1 in
    Apache | Apache2) echo Apache-2.0 ;;
    LGPL3) echo LGPL-3.0-or-later ;;
    LGPL) echo LGPL-2.0-or-later ;;
    GPL) echo GPL-2.0-or-later ;;
    GPL2) echo GPL-2.0-only ;;
    esac
}
# pacman_spdx_ids INFO [exact]: the SPDX ids of the licences in pacman -Qi's output INFO (pacman
# separates them with two spaces); with "exact", only those of its spdx: licences
pacman_spdx_ids() {
    local exact=${2:-}
    sed -n 's/^Licenses *: //p' <<< "$1" | awk -F'  ' '{for (i = 1; i <= NF; i++) print $i}' |
        while IFS= read -r entry; do
            case $entry in
            spdx:*) grep -oE '[A-Za-z0-9.+-]+' <<< "${entry#spdx:}" | grep -vxE 'AND|OR|WITH' || true ;;
            *) [ -n "$exact" ] || legacy_spdx "$entry" ;;
            esac
        done | sort -u
}
# the SPDX ids of MacPorts' licence names $1 ("port info --line --license": "MIT", "GPL-2+",
# "{LGPL-2.1+ MPL-1.1}"...); fallback skips the ids that SPDX doesn't have (HTTP 404)
port_spdx_ids() {
    tr -d '{}' <<< "$1" | tr ' ' '\n' | while read -r name; do
        case $name in
        '') ;;
        AGPL-* | GPL-* | LGPL-* | GFDL-*)
            v=${name#*-} later=-only
            case $v in *+) v=${v%+} later=-or-later ;; esac
            case $v in *.*) ;; *) v=$v.0 ;; esac
            echo "${name%%-*}-$v$later"
            ;;
        GPL | LGPL) legacy_spdx "$name" ;;
        Apache-2 | Apache-2+) echo Apache-2.0 ;;
        MPL-2 | MPL-2+) echo MPL-2.0 ;;
        Boost-1) echo BSL-1.0 ;;
        BSD) echo BSD-3-Clause ;;
        zlib) echo Zlib ;;
        libpng) echo Libpng ;;
        PSF) echo PSF-2.0 ;;
        *) echo "${name%+}" ;;
        esac
    done | sort -u
}
# spdx_text ID: copy the SPDX text of ID into $licdir/spdx/ID.txt, once; status 1 if SPDX has no
# such text (HTTP 404: "custom", MacPorts names that aren't SPDX ids), 2 if the download failed
spdx_text() {
    local f=$licdir/spdx/$1.txt code
    [ ! -f "$f" ] || return 0
    mkdir -p "$licdir/spdx"
    # (no -f: the HTTP status tells a missing text from a failed download; any failure of curl,
    # also after a 200, i.e. a truncated text, counts as no response; without -f, an HTTP 404 is
    # not an error, so curl retries only the network errors and the transient HTTP statuses
    # (408, 429, 5xx); -w writes once)
    code=$(curl -sSL --retry 5 --retry-delay 10 --retry-all-errors -o "$f" -w '%{http_code}' "$spdx_url/$1.txt") || code=000
    [ "$code" != 200 ] || return 0
    rm -f "$f"
    [ "$code" != 404 ] || return 1
    return 2
}
# fallback KIND PKG LIB INFO SPDX_IDS: the licence texts of a package without licence files: its
# component's (Natron's lists), in $licdir/PKG, and the SPDX texts of SPDX_IDS (the licences that
# the package declares, which can differ from its component's); lines "Licence texts (...): ..."
# appended to INFO (the package information file in $licdir/PKG)
fallback() {
    local kind=$1 pkg=$2 lib=$3 info=$4 ctexts stexts='' msg id rc
    ctexts=$(component_texts "$licdir/$pkg" "$lib") || exit 2
    for id in $5; do
        rc=0
        spdx_text "$id" || rc=$?
        case $rc in
        0) stexts="${stexts:+$stexts }spdx/$id.txt" ;;
        2) warn "$kind $pkg ($lib): could not download the SPDX text of $id ($spdx_url/$id.txt)" ;;
        esac
    done
    if [ -n "$ctexts$stexts" ]; then
        msg=''
        [ -z "$ctexts" ] || msg="Natron's licence texts of $ctexts"
        [ -z "$stexts" ] || msg="${msg:+$msg; }the SPDX texts $stexts"
        notice "$kind $pkg ($lib) has no licence file: $msg"
    else
        warn "$kind $pkg ($lib) has no licence file, and neither Natron's lists nor SPDX have its licence text"
    fi
    [ -z "$ctexts" ] || echo "Licence texts (Natron's tools/license/components): $ctexts" >> "$licdir/$pkg/$info"
    # (read by openfx-io's check_bundled_licenses.sh)
    echo "Licence texts (SPDX): ${stexts:-none}" >> "$licdir/$pkg/$info"
}
# copy_files PKG FILES ROOT: copy the files FILES (one per line; those not on disk are skipped)
# into $licdir/PKG, with their paths below ROOT, or only their names if they are not below it
copy_files() {
    local f rel
    mkdir -p "$licdir/$1"
    while IFS= read -r f; do
        [ -f "$f" ] || continue
        case $f in "$3"/*) rel=${f#"$3"/} ;; *) rel=$(basename "$f") ;; esac
        mkdir -p "$licdir/$1/$(dirname "$rel")"
        cp "$f" "$licdir/$1/$rel"
    done <<< "$2"
}
# the file that a bundled library was copied from: a framework's binary, the target of a symlink
real_file() {
    local f=$1
    case $f in *.framework) f=$f/$(basename "$f" .framework) ;; esac
    readlink -f "$f" 2> /dev/null || echo "$f"
}

# dpkg_owner FILE: print the package ("<name>[:<arch>]") that owns FILE (usrmerge: dpkg may know
# /usr/lib/x as /lib/x); status 1 if no package does, 2 if several do
dpkg_owner() {
    local p q out
    p=$(real_file "$1")
    for q in "$p" "${p#/usr}"; do
        out=$(dpkg -S "$q" 2> /dev/null | grep -v '^diversion by ' || true)
        [ -n "$out" ] || continue
        # "<package>[:<arch>]: <file>", or "<package>, <package>: <file>"
        if [ "$(wc -l <<< "$out")" -ne 1 ] || [[ ${out%%: *} == *", "* ]]; then
            echo "Error: several packages own $q: $out" >&2
            return 2
        fi
        echo "${out%%: *}"
        return 0
    done
    return 1
}

# binary_of PATH: the file whose identity stands for PATH (a framework: its binary)
binary_of() {
    local n
    case $1 in
    *.framework) n=$(basename "$1" .framework); readlink -f "$1/$n" 2> /dev/null || echo "$1/$n" ;;
    *) readlink -f "$1" 2> /dev/null || echo "$1" ;;
    esac
}
# binary_ids FILE: its build identities, one per line (macOS: the LC_UUID of each architecture;
# linux: the GNU build-id; none on windows, where only identical content matches)
binary_ids() {
    case $platform in
    macos) otool -l "$1" 2> /dev/null | awk '$1 == "uuid" {print $2}' | sort -u || true ;;
    linux) file -L "$1" 2> /dev/null | sed -n 's/.*BuildID\[[a-z0-9]*\]=\([0-9a-f]*\).*/\1/p' || true ;;
    esac
}
# same_binary BUNDLED CANDIDATE: whether the bundled copy was copied from CANDIDATE: identical
# content, or a common build identity (install_name_tool, strip, patchelf and codesign change
# the content, not the LC_UUID or the build-id; a thinned universal binary keeps one of its)
same_binary() {
    local a b ids
    a=$(binary_of "$1") b=$(binary_of "$2")
    cmp -s "$a" "$b" && return 0
    ids=$(binary_ids "$a")
    [ -n "$ids" ] && [ -n "$(comm -12 <(echo "$ids") <(binary_ids "$b"))" ]
}
# sdk_index: every file and directory below the SDK's library directories, "name<TAB>path",
# listed once (in $sdk_files)
sdk_files=''
trap '[ -z "$sdk_files" ] || rm -f "$sdk_files"' EXIT
sdk_index() {
    local d
    [ -z "$sdk_files" ] || return 0
    sdk_files=$(mktemp)
    for d in ${sdk:+"$sdk/lib" "$sdk/lib64" "$sdk/bin" "$sdk/libexec" "$sdk/Library/Frameworks"}; do
        if [ -d "$d" ]; then find "$d" \( -type f -o -type l -o -name '*.framework' \) 2> /dev/null; fi
    done | awk -F/ '{print $NF "\t" $0}' > "$sdk_files"
}

# source_of LIB FILE: set src to the path that LIB (the bundled FILE) was copied from: the sources
# file, else the SDK's copy of that name: the one directly in its library directories if FILE
# matches it (same_binary), else the only one below them, else the one of those that FILE
# matches (none or several matching is an error, exit status 2); empty if not found. In the main
# shell, so that its warning counts for -s.
source_of() {
    local lib=$1 bundled=$2 found c d match='' n=0
    src=''
    if [ -n "$sources" ]; then
        src=$(awk -v l="$lib" '$1 == l {sub(/^[^ ]+ +/, ""); print; exit}' "$sources" | tr -d '\r')
        case $src in [A-Za-z]:[\\/]*) ! command -v cygpath > /dev/null || src=$(cygpath -u "$src") ;; esac
        return
    fi
    if [ -n "$sdk" ]; then
        # the directories themselves first, if the bundled copy is that one (below them, e.g. in
        # Python's site-packages, there can be identical copies)
        for d in "$sdk/lib" "$sdk/lib64" "$sdk/bin" "$sdk/libexec" "$sdk/Library/Frameworks"; do
            if [ -e "$d/$lib" ] && same_binary "$bundled" "$d/$lib"; then src=$d/$lib; return; fi
        done
        sdk_index
        # (copies of one file through symbolic links count once)
        found=$(awk -F'\t' -v l="$lib" '$1 == l {print $2}' "$sdk_files" | while IFS= read -r c; do
                    printf '%s\t%s\n' "$(binary_of "$c")" "$c"
                done | sort -t$'\t' -k1,1 -u | cut -f2)
        if [ -n "$found" ] && [ "$(wc -l <<< "$found")" -eq 1 ]; then src=$found; return; fi
        if [ -n "$found" ]; then
            while IFS= read -r c; do
                if same_binary "$bundled" "$c"; then match="$match$c"$'\n'; n=$((n + 1)); fi
            done <<< "$found"
            if [ "$n" -eq 1 ]; then src=${match%$'\n'}; return; fi
            echo "Error: $lib: the SDK has several copies ($(tr '\n' ' ' <<< "$found")), and $n of them match the bundled one${match:+ ($(tr '\n' ' ' <<< "${match%$'\n'}"))}: pass -f" >&2
            exit 2
        fi
    fi
    if [ "$platform" = linux ]; then
        for d in /usr/lib64 /lib64 /usr/lib/*-linux-gnu /lib/*-linux-gnu /usr/lib /lib; do
            [ ! -e "$d/$lib" ] || { src=$d/$lib; return; }
        done
    fi
}

mkdir -p "$licdir"
index=$licdir/LIBRARIES.txt
: > "$index"
n=0 missing='' unlisted='' common=''
for dir in "${libdirs[@]}"; do
    [ -d "$dir" ] || continue
    for f in "$dir"/*; do
        lib=$(basename "$f")
        case $lib in *.dylib | *.so | *.so.[0-9]* | *.dll | *.DLL | *.framework) ;; *) continue ;; esac
        n=$((n + 1))
        source_of "$lib" "$f"
        if [ -z "$src" ]; then
            warn "$lib: not found below ${sdk:-(no SDK)}${sources:+ nor in $sources}"
            src=/nonexistent/$lib
        fi
        real=$(real_file "$src")
        [ -n "$(component "$lib")" ] || unlisted="$unlisted $lib"
        pkg='' version=- qual='' rc=0
        if command -v dpkg > /dev/null; then
            qual=$(dpkg_owner "$src") || rc=$?
            [ "$rc" != 2 ] || exit 1
        fi
        if [ -n "$qual" ]; then
            pkg=${qual%%:*}
            version=$(dpkg-query -W -f '${Version}\n' "$qual" | sort -u)
            if [ "$(wc -l <<< "$version")" -ne 1 ]; then
                warn "$qual has several versions installed: $(tr '\n' ' ' <<< "$version")(LIBRARIES.txt: the first)"
                version=$(head -1 <<< "$version")
            fi
            if [ ! -d "$licdir/$pkg" ]; then
                mkdir -p "$licdir/$pkg"
                if [ -f "$DEBIAN_DOC/$pkg/copyright" ]; then
                    cp "$DEBIAN_DOC/$pkg/copyright" "$licdir/$pkg/"
                    # the common licences that it refers to: <dir>/<name>, or
                    # <dir>/{<name>,<name>...} (e.g. libffi8's)
                    common="$common $(grep -ohE "$COMMON_LICENSES/(\{[A-Za-z0-9._,-]+\}|[A-Za-z0-9._-]*[A-Za-z0-9])" \
                        "$DEBIAN_DOC/$pkg/copyright" | sed 's|.*/||; s/[{}]//g' | tr ',' ' ' || true)"
                else
                    dpkg-query -s "$qual" > "$licdir/$pkg/PACKAGE-INFO.txt"
                    fallback "Debian package" "$pkg" "$lib" PACKAGE-INFO.txt ''
                fi
            fi
        elif command -v rpm > /dev/null &&
            owner=$(rpm -qf --qf '%{NAME} %{VERSION}-%{RELEASE}\n' "$real" 2> /dev/null); then
            [ "$(wc -l <<< "$owner")" -eq 1 ] || { echo "Error: several packages own $real: $owner" >&2; exit 1; }
            read -r pkg version <<< "$owner"
            if [ ! -d "$licdir/$pkg" ]; then
                files=$(rpm -qL "$pkg" | while IFS= read -r l; do [ ! -f "$l" ] || echo "$l"; done)
                if [ -n "$files" ]; then
                    copy_files "$pkg" "$files" /usr/share/licenses
                else
                    mkdir -p "$licdir/$pkg"
                    rpm -qi "$pkg" > "$licdir/$pkg/PACKAGE-INFO.txt"
                    fallback RPM "$pkg" "$lib" PACKAGE-INFO.txt ''
                fi
            fi
        elif [ "$platform" = windows ] && command -v pacman > /dev/null &&
            owner=$(pacman -Qo "$real" 2> /dev/null); then
            read -r pkg version <<< "${owner##* is owned by }"
            if [ ! -d "$licdir/$pkg" ]; then
                mkdir -p "$licdir/$pkg"
                info=$(pacman -Qi "$pkg")
                echo "$info" > "$licdir/$pkg/PACKAGE-INFO.txt"
                files=$(pacman -Qlq "$pkg" | grep '/share/licenses/.*[^/]$' || true)
                if [ -n "$files" ]; then
                    copy_files "$pkg" "$files" "$(sed -n '1s|\(.*/share/licenses\)/.*|\1|p' <<< "$files")"
                else
                    # (the legacy names are categories: their SPDX texts only for a package whose
                    # component Natron's lists don't have)
                    exact=''
                    [ -z "$(component "$lib")" ] || exact=exact
                    fallback "MSYS2 package" "$pkg" "$lib" PACKAGE-INFO.txt "$(pacman_spdx_ids "$info" "$exact")"
                fi
            fi
            # (with its own files too: they don't say that the bundle conveys it under the GPL)
            component_texts "$licdir/$pkg" "$lib" > /dev/null || exit 2
        # (the port of the file, not of a symlink to it: /opt/local/lib/libcrypto.3.dylib belongs
        # to the openssl stub, its target in /opt/local/libexec/openssl3 to openssl3)
        elif [ "$platform" = macos ] && command -v port > /dev/null &&
            pkg=$(port provides "$real" 2> /dev/null | sed -n 's/.* is provided by: *//p') &&
            [ -n "$pkg" ]; then
            # ("  <port> @<version>_<revision>[+<variant>...] (active)": without the @)
            version=$(port -q installed "$pkg" | awk '/(active)/ {print $2}' | head -1)
            version=${version#@}
            version=${version:--}
            if [ ! -d "$licdir/$pkg" ]; then
                files=$(port -q contents "$pkg" | sed 's/^ *//' | grep -iE '/(COPYING|LICEN[CS]E)[^/]*$' || true)
                if [ -n "$files" ]; then
                    copy_files "$pkg" "$files" "$sdk"
                else
                    mkdir -p "$licdir/$pkg"
                    port info "$pkg" > "$licdir/$pkg/PORT-INFO.txt"
                    # (MacPorts' licence names are categories: their SPDX texts only for a port
                    # whose component Natron's lists don't have)
                    ids=''
                    [ -n "$(component "$lib")" ] || ids=$(port_spdx_ids "$(port -q info --line --license "$pkg")")
                    fallback "MacPorts port" "$pkg" "$lib" PORT-INFO.txt "$ids"
                fi
            fi
            # (the files above can be third-party ones: qt6-qtbase's are only CMake scripts')
            component_texts "$licdir/$pkg" "$lib" > /dev/null || exit 2
        elif [ "$platform" = linux ] && [ -n "$sdk" ] && [[ $src == "$sdk"/* ]]; then
            pkg=natron-sdk version=$sdk_version
            [ -f "$licdir/$pkg/natron-sdk.txt" ] || { mkdir -p "$licdir/$pkg"; cp "$sdk/natron-sdk.txt" "$licdir/$pkg/"; }
            texts=$(component_texts "$licdir/$pkg" "$lib") || exit 2
            [ -n "$texts" ] ||
                warn "$lib (Natron's SDK) is not in Natron's bundled-libraries.txt: no licence text"
        else
            # a library that the caller's CI built into <prefix>/lib or bin, which has the licence
            # files in the only directory of <prefix>/share/licenses
            prefix=$(dirname "$(dirname "$src")")
            only='' count=0
            for d in "$prefix"/share/licenses/*/; do
                [ ! -d "$d" ] || only=$d count=$((count + 1))
            done
            if [ "$count" = 1 ]; then
                pkg=$(basename "$only")
                [ -d "$licdir/$pkg" ] || { mkdir -p "$licdir/$pkg"; cp -R "$only." "$licdir/$pkg/"; }
            else
                texts=$(component_texts "$licdir/natron-components" "$lib") || exit 2
                if [ -n "$texts" ]; then
                    pkg=natron-components
                    notice "$lib ($src) is in no package: Natron's licence texts of $texts"
                else
                    pkg=none
                    missing="$missing $lib"
                fi
            fi
        fi
        echo "$lib $pkg $version" >> "$index"
        echo "$lib: $src, from $pkg $version"
    done
done
[ "$n" -gt 0 ] || { echo "Error: no library in ${libdirs[*]}" >&2; exit 1; }

# the common licences that the Debian packages' copyright files refer to, once
for name in $(tr ' ' '\n' <<< "$common" | sort -u); do
    if [ -f "$COMMON_LICENSES/$name" ]; then
        mkdir -p "$licdir/common-licenses"
        cp "$COMMON_LICENSES/$name" "$licdir/common-licenses/"
    else
        warn "$COMMON_LICENSES/$name, which a copyright file refers to, doesn't exist"
    fi
done

[ -z "$missing" ] || warn "no licence for:$missing (LIBRARIES.txt: none)"
[ -z "$unlisted" ] ||
    notice "not in Natron's tools/license/bundled-libraries.txt (a Natron package that bundles them fails its licence check):$unlisted"
echo "$n libraries, $warnings warnings: $index"
[ "$strict" = 0 ] || [ "$warnings" = 0 ]
