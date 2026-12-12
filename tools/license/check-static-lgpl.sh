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
# symbol table, and the symbol tables of Mach-O and PE files (plus the export table of a PE file),
# so that before stripping it also sees a library hidden by an export list, e.g. in an OFX
# plug-in, which exports only its OFX entry points. The installers (build-*-installer.sh) run it
# on each tree just before stripping it; after stripping it would only see the exported
# symbols. Tested by check-static-lgpl_test.sh.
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
        case "$1" in
            *.dll|*.pyd|*.ofx|*.exe)
                "$OBJDUMP" -p "$1" 2> /dev/null |
                    awk '/^\[Ordinal\/Name Pointer\] Table/ { t = 1; next } t && NF == 0 { t = 0 } t && /^\t\[/ { print "- T " $NF }' ;;
        esac
    } | awk '
        # (__imp__N on 32-bit x86)
        $NF ~ /^__imp_/ { s = substr($NF, 7); sub(/^_/, "", s); imp[s] = 1; next }
        $(NF-1) ~ /^[TtWi]$/ { s = $NF; sub(/^_/, "", s); sub(/@.*/, "", s); def[s] = 1 }
        END { for (s in def) if (!(s in imp)) print s }'
}
failed=0
allfunctions=$(echo "$LGPL" | awk -F';' 'NF == 3 { n = split($3, a, " "); for (i = 1; i <= n; i++) print a[i] }')
while IFS= read -r f; do
    # only the LGPL functions that the file defines
    found=$(defined_functions "$f" | grep -x -F "$allfunctions" | sort -u || true)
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
