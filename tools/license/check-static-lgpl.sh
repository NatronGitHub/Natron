#!/bin/bash
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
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

# check-static-lgpl.sh DIR...
# Fail if a binary of the package trees DIR defines a function of an LGPL library other than that
# library itself: the library was linked statically. The packages ship the LGPL libraries as
# shared libraries, so that their source (source-archive.sh) is all they need (LGPL-2.1 section
# 6(b), LGPL-3.0 section 4(d)(1)); a static copy would also need the object files to relink it.
# It reads every symbol table that nm sees: on ELF files both the dynamic symbols and the full
# symbol table, the symbol tables of every architecture of a Mach-O file, and those of PE files
# (plus the export table of a PE file), so that before stripping it also sees a library hidden by
# an export list, e.g. in an OFX plug-in, which exports only its OFX entry points. The installers
# (build-*-installer.sh) run it on each tree just before stripping it; after stripping it would
# only see the exported symbols. A binary that neither nm nor objdump can read (an ARM64 PE file
# and binutils built without that target, such as Ubuntu's binutils package) fails the check,
# naming the file: set NM and OBJDUMP to tools that read it (llvm-nm, llvm-objdump; or
# binutils-multiarch's). A readable binary without any symbol passes. Only the binaries of the
# package's own format and machine
# (CHECK_STATIC_LGPL_TARGET, "<elf|macho|pe>-<x86_64|aarch64|i386|...>"; by default those of the
# build: the system's format (PE in an MSYS2 environment), and MSYSTEM_CARCH or uname -m) must
# be readable: a binary of another format or machine that the tools can't read gets a warning
# and is skipped. Such a binary can't
# load or link the package's libraries, so it can't hide a static copy of one: in the packages,
# they are the Windows launcher templates that pip (distlib's t64-arm.exe, w64-arm.exe...) and
# setuptools (cli-arm64.exe...) ship as data on every platform, built from their own launcher
# sources. Tested by check-static-lgpl_test.sh.
#
# LGPL: "<component>;<ERE of its library file names>;<functions it defines>", the component
# being the one of bundled-libraries.txt and components/README.md.

set -euo pipefail

LGPL="
FFmpeg;^(lib)?(avcodec|avdevice|avfilter|avformat|avutil|swresample|swscale|postproc)[.-];avcodec_version avformat_version avutil_version swscale_version swresample_version
Qt;^(lib)?Qt[56]?Core([.-]|$);qVersion
libshiboken;^(lib)?shiboken[26];_ZN8Shiboken4initEv
PySide;^(lib)?pyside[26][.-];_ZN6PySide4initEP7_object
Cairo;^libcairo[.-];cairo_version
Pango;^libpango-;pango_version
GLib;^libglib-;glib_check_version
gdk_pixbuf;^libgdk_pixbuf-;gdk_pixbuf_get_type
librsvg;^librsvg-;rsvg_handle_new
libheif;^libheif[.-];heif_get_version
libde265;^libde265[.-];de265_get_version
LibRaw;^libraw(_r)?[.-];libraw_version
libmp3lame;^libmp3lame[.-];get_lame_version
libsoxr;^libsoxr[.-];soxr_version
FriBidi;^libfribidi[.-];fribidi_get_bracket
libthai;^libthai[.-];th_brk_new
libiconv;^libiconv[.-];libiconv_open
libintl;^libintl[.-];libintl_gettext
mpg123;^libmpg123[.-];mpg123_init
TwoLAME;^libtwolame[.-];get_twolame_version
libsndfile;^libsndfile[.-];sf_version_string
libltdl;^libltdl[.-];lt_dlinit
GPGME;^libgpgme[.-];gpgme_check_version
libassuan;^libassuan[.-];assuan_new
libgpg-error;^libgpg-error[.-];gpg_strerror
libidn2;^libidn2[.-];idn2_check_version
libunistring;^libunistring[.-];u8_check
libdatrie;^libdatrie[.-];trie_new
util-linux;^lib(blkid|mount)[.-];blkid_get_library_version mnt_get_library_version
Graphite;^libgraphite2[.-];gr_engine_version
"

[ "$#" -gt 0 ] || { echo "Usage: $0 <package tree>..." >&2; exit 1; }
NM=${NM:-nm}
OBJDUMP=${OBJDUMP:-objdump}

# defined_functions FILE: the functions that FILE defines, without Mach-O's leading underscore: its
# dynamic symbols (ELF) and its symbol table (all formats; none once stripped), plus the export
# table of a PE file (objdump -p), which a stripped DLL keeps. A PE function N that also has an
# __imp_N symbol is not defined there: it is the jump stub of a function imported from a DLL,
# which the linker adds to an unstripped binary that calls N without __declspec(dllimport)
# (FFmpeg's headers have none), next to __imp_N, the pointer that the DLL's import fills.
# Limit: a static copy that the binary calls through a __declspec(dllimport) declaration also gets
# an __imp_N (the linker warns "locally defined symbol imported", LNK4217) and is not seen.
defined_functions() {
    {
        "$NM" -D --defined-only "$1" 2> /dev/null || true
        "$NM" "$1" 2> /dev/null || true
        # every architecture of a fat Mach-O file: without -arch all, Apple's nm and llvm-nm read
        # only the host's slice when the file has one (the plain run above stays for an nm without
        # -arch, such as GNU nm)
        if [ "$(object_kind "$1")" = macho ]; then "$NM" -arch all "$1" 2> /dev/null || true; fi
        case "$1" in
            *.dll|*.pyd|*.ofx|*.exe)
                # the export table, as binutils' objdump prints it ("[Ordinal/Name Pointer] Table",
                # then "\t[   0] name" lines) or llvm-objdump ("Export Table:", a header line, then
                # "  1  0x1000  name" lines)
                "$OBJDUMP" -p "$1" 2> /dev/null |
                    awk '/^\[Ordinal\/Name Pointer\] Table/ { t = 1; next }
                         /^Export Table:/ { l = 1; next }
                         (t || l) && NF == 0 { t = l = 0 }
                         t && /^\t\[/ { print "- T " $NF }
                         l && $1 ~ /^[0-9]+$/ && $2 ~ /^0x/ && NF >= 3 { print "- T " $NF }' ;;
        esac
    } | awk '
        # (the blank lines between the architectures of a fat Mach-O file: $(NF-1) of an empty
        # line aborts BSD awk, and the file would pass unchecked)
        NF < 2 { next }
        # (__imp__N on 32-bit x86)
        $NF ~ /^__imp_/ { s = substr($NF, 7); sub(/^_/, "", s); imp[s] = 1; next }
        $(NF-1) ~ /^[TtWi]$/ { s = $NF; sub(/^_/, "", s); sub(/@.*/, "", s); def[s] = 1 }
        END { for (s in def) if (!(s in imp)) print s }'
}
# object_kind FILE: elf, macho, pe or ar from the file's first bytes; nothing for another file (a
# script, a data file with the executable bit)
object_kind() {
    case "$(head -c 8 "$1" | od -An -tx1 | tr -d ' \n')" in
        7f454c46*) echo elf ;;
        feedface*|feedfacf*|cefaedfe*|cffaedfe*|cafebabe*|cafebabf*) echo macho ;;
        4d5a*) echo pe ;;
        213c617263683e0a) echo ar ;;
    esac
}
# hexbytes FILE OFFSET COUNT: COUNT bytes of FILE from OFFSET, in hex, without spaces
hexbytes() { od -An -tx1 -j "$2" -N "$3" "$1" 2> /dev/null | tr -d ' \n'; }
# le16, le32, be16, be32 HEX: the number of a little- or big-endian hex string
le16() { echo $(( 16#${1:2:2}${1:0:2} )); }
le32() { echo $(( 16#${1:6:2}${1:4:2}${1:2:2}${1:0:2} )); }
# object_machine FILE KIND: x86_64, aarch64, i386, arm, another name, or nothing if unknown (a fat
# Mach-O file, a PE file without a PE header)
object_machine() {
    local h m off
    case "$2" in
        elf)
            # (e_machine, in the byte order of EI_DATA)
            h=$(hexbytes "$1" 18 2)
            if [ "$(hexbytes "$1" 5 1)" = 02 ]; then m=$(( 16#$h )); else m=$(le16 "$h"); fi
            case $m in 62) echo x86_64 ;; 183) echo aarch64 ;; 3) echo i386 ;; 40) echo arm ;; *) echo "elf$m" ;; esac ;;
        macho)
            # (cputype; cf fa ed fe and ce fa ed fe are little-endian files)
            case "$(hexbytes "$1" 0 4)" in
                cffaedfe|cefaedfe) m=$(le32 "$(hexbytes "$1" 4 4)") ;;
                feedfacf|feedface) m=$(( 16#$(hexbytes "$1" 4 4) )) ;;
                *) return 0 ;;
            esac
            case $m in 16777223) echo x86_64 ;; 16777228) echo aarch64 ;; 7) echo i386 ;; 12) echo arm ;; *) echo "macho$m" ;; esac ;;
        pe)
            # (the COFF machine field, after the "PE\0\0" signature at e_lfanew)
            h=$(hexbytes "$1" 60 4)
            [ ${#h} = 8 ] || return 0
            off=$(le32 "$h")
            [ "$(hexbytes "$1" "$off" 4)" = 50450000 ] || return 0
            m=$(le16 "$(hexbytes "$1" $((off + 4)) 2)")
            case $m in 34404) echo x86_64 ;; 43620) echo aarch64 ;; 332) echo i386 ;; 452) echo arm ;; *) echo "pe$m" ;; esac ;;
    esac
}
# the package's format and machine
if [ -z "${CHECK_STATIC_LGPL_TARGET:-}" ]; then
    # (MSYS2: uname -s is "<MSYSTEM>_NT-<Windows version>", e.g. UCRT64_NT-10.0 or
    # CLANGARM64_NT-10.0, and MSYSTEM is set; MSYS is the environment of MSYS2's own tools)
    case "$(uname -s)" in
        Darwin) target_kind=macho ;;
        MINGW*|MSYS*|CYGWIN*|*_NT-*) target_kind=pe ;;
        *) target_kind=elf ;;
    esac
    case "${MSYSTEM:-MSYS}" in MSYS) ;; *) target_kind=pe ;; esac
    case "${MSYSTEM_CARCH:-$(uname -m)}" in
        x86_64|amd64) target_machine=x86_64 ;;
        aarch64|arm64) target_machine=aarch64 ;;
        i?86) target_machine=i386 ;;
        *) target_machine=${MSYSTEM_CARCH:-$(uname -m)} ;;
    esac
    CHECK_STATIC_LGPL_TARGET=$target_kind-$target_machine
fi
# check_readable FILE: fail, naming FILE and the tools' errors, if FILE is not an object file that
# nm (or, for a PE file, objdump -p) reads; a readable file without any symbol is fine. The file
# names that only binaries have (.dll, .so, ...) must be object files; an executable file that
# isn't one (a script) is not checked. An unreadable binary of another format or machine than the
# package's (CHECK_STATIC_LGPL_TARGET; an unknown machine counts as the package's) is skipped,
# with a warning (status 2).
check_readable() {
    local f="$1" kind err machine
    kind=$(object_kind "$f")
    if [ -z "$kind" ]; then
        case "${f##*/}" in
            *.dylib|*.so|*.so.*|*.dll|*.pyd|*.ofx|*.exe) ;;
            *) return 2 ;;
        esac
        echo "Error: $f is not an ELF, Mach-O or PE file: it can't be checked" >&2
        return 1
    fi
    err=$("$NM" "$f" 2>&1 > /dev/null) && return 0
    if [ "$kind" = pe ] && "$OBJDUMP" -p "$f" > /dev/null 2>&1; then
        return 0
    fi
    machine=$(object_machine "$f" "$kind")
    if [ -n "$machine" ] && [ "$kind-$machine" != "$CHECK_STATIC_LGPL_TARGET" ] && [ "$kind" != ar ]; then
        echo "Warning: $NM can't read $f ($kind, $machine), not of the package's format and machine ($CHECK_STATIC_LGPL_TARGET): skipped" >&2
        return 2
    fi
    echo "Error: $NM can't read $f ($kind${machine:+, $machine}), so it can't be checked; set NM and OBJDUMP to tools that read it (llvm-nm, llvm-objdump): ${err//$'\n'/; }" >&2
    return 1
}
failed=0
allfunctions=$(echo "$LGPL" | awk -F';' 'NF == 3 { n = split($3, a, " "); for (i = 1; i <= n; i++) print a[i] }')
while IFS= read -r f; do
    s=0
    check_readable "$f" || s=$?
    case $s in
        1) failed=1; continue ;;
        2) continue ;;
    esac
    # only the LGPL functions that the file defines
    # (a failure of the symbol filter fails the check: the file would pass unread; nm and objdump
    # failures are handled inside)
    if ! funcs=$(defined_functions "$f"); then
        echo "Error: the symbols of $f could not be read, so it can't be checked" >&2
        failed=1; continue
    fi
    found=$(grep -x -F "$allfunctions" <<< "$funcs" | sort -u || true)
    [ -n "$found" ] || continue
    name=${f##*/}
    while IFS=';' read -r component re functions; do
        [ -n "$component" ] || continue
        grep -q -E "$re" <<< "$name" && continue
        for fn in $functions; do
            if grep -q -x -F "$fn" <<< "$found"; then
                echo "Error: $f defines $fn: it has $component (LGPL) linked statically" >&2
                failed=1
            fi
        done
    done <<< "$LGPL"
done < <(find "$@" -type f \( -name '*.dylib' -o -name '*.so' -o -name '*.so.*' -o -name '*.dll' -o -name '*.pyd' -o -name '*.ofx' -o -name '*.exe' -o -perm -u+x \) ! -name '*.py' ! -name '*.sh' 2> /dev/null | sort)
exit "$failed"
