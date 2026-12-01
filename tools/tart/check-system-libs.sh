#!/bin/bash
# Check that the Mach-O files of a Natron DMG (or directory) load only the system libraries that
# a list allows: every non-weak load command (LC_LOAD_DYLIB, LC_REEXPORT_DYLIB) naming /usr/lib/...
# or /System/... must be in LIST. check-minos.sh can't see a link to a system library that the
# oldest supported macOS doesn't have (e.g. /usr/lib/libhvf.dylib, macOS 15.4+, which made
# Arena.ofx fail to load on macOS 14, #2047); the list holds the libraries of a DMG that passed
# Natron-Tests on a clean macOS 14 (tools/tart/natron-test.sh). Weak loads are fine (dyld skips
# them when missing). No LC_RPATH or library load may be a relative path (neither @-prefixed nor
# absolute, e.g. R7bUU6jiFv/lib, a build path scrubbed by build-OSX-installer.sh, #2142): dyld
# resolves it against the current directory.
#
#   check-system-libs.sh [-l LIST] PATH...   PATH: a .dmg (mounted read-only), a directory or a file
#   check-system-libs.sh -p PATH...          print the non-weak system libraries (to make a new LIST)
#
#   -l LIST   default: macos14-system-libs.txt next to this script (one path per line, # comments)
#
# Output: one "library<TAB>file" line per load that LIST doesn't allow, one "<load command>
# path<TAB>file" line per relative rpath or load. Exit status: 0 if all are allowed and none is
# relative, 1 otherwise, 2 on usage errors or if otool fails. Used by .github/workflows/macos_dmg.yml.
# When a new library is needed (a new dependency, or macOS-version-specific API in a port), check
# that macOS 14 has it (natron-test.sh on the DMG) before adding it to LIST.
set -euo pipefail
export LC_ALL=C
LIST=$(cd "$(dirname "$0")" && pwd)/macos14-system-libs.txt
PRINT=0
while getopts "l:ph" opt; do
    case $opt in
        l) LIST=$OPTARG ;;
        p) PRINT=1 ;;
        *) sed -n 2,19p "$0"; exit 2 ;;
    esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || { sed -n 2,19p "$0"; exit 2; }
command -v otool > /dev/null || { echo "check-system-libs.sh: otool not found" >&2; exit 2; }

tmp=$(mktemp -d "${TMPDIR:-/tmp}/check-system-libs.XXXXXX")
mounts=()
# shellcheck disable=SC2329 # called by the trap
cleanup() {
    local m
    for m in ${mounts[@]+"${mounts[@]}"}; do hdiutil detach -quiet "$m" || hdiutil detach -quiet -force "$m" || true; done
    rm -rf "$tmp"
}
trap cleanup EXIT
: > "$tmp/files"
for p in "$@"; do
    if [ -f "$p" ] && [ "${p%.dmg}" != "$p" ]; then
        m=$tmp/mnt$((${#mounts[@]})); mkdir "$m"
        hdiutil attach -quiet -readonly -nobrowse -noautoopen -mountpoint "$m" "$p"
        mounts+=("$m")
        find "$m" -type f -print0 >> "$tmp/files"
    elif [ -d "$p" ]; then
        find "$p" -type f -print0 >> "$tmp/files"
    elif [ -f "$p" ]; then
        printf '%s\0' "$p" >> "$tmp/files"
    else
        echo "check-system-libs.sh: $p: no such file or directory" >&2; exit 2
    fi
done
# the Mach-O executables, dylibs and bundles (not static archives: they load nothing)
xargs -0 file -N -F $'\t' < "$tmp/files" |
    awk -F '\t' '$2 ~ /Mach-O/ && $1 !~ / \(for architecture [^)]*\):?$/ {print $1}' > "$tmp/macho"
: > "$tmp/loads"
: > "$tmp/relative"
while IFS= read -r f; do
    otool -l "$f" > "$tmp/otool" 2> /dev/null || { echo "check-system-libs.sh: otool failed on $f" >&2; exit 2; }
    awk -v f="$f" -v relative="$tmp/relative" '
        $1 == "cmd" { cmd = $2 }
        $1 == "name" && (cmd == "LC_LOAD_DYLIB" || cmd == "LC_REEXPORT_DYLIB") && $2 ~ /^\/(usr\/lib|System)\// { print $2 "\t" f }
        $1 == "path" && cmd == "LC_RPATH" && $2 !~ /^[@\/]/ { print cmd " " $2 "\t" f >> relative }
        $1 == "name" && cmd ~ /^LC_(LOAD|LOAD_WEAK|REEXPORT)_DYLIB$/ && $2 !~ /^[@\/]/ { print cmd " " $2 "\t" f >> relative }' "$tmp/otool" >> "$tmp/loads"
done < "$tmp/macho"
if [ "$PRINT" = 1 ]; then
    cut -f1 "$tmp/loads" | sort -u
    exit 0
fi
[ -f "$LIST" ] || { echo "check-system-libs.sh: no list $LIST" >&2; exit 2; }
grep -v -e '^#' -e '^[[:space:]]*$' "$LIST" | sort -u > "$tmp/allowed"
status=0
awk -F '\t' 'NR == FNR { ok[$1] = 1; next } !($1 in ok)' "$tmp/allowed" "$tmp/loads" |
    sed "s|$tmp/mnt[0-9]*/||" > "$tmp/bad"
n=$(cut -f1 "$tmp/loads" | sort -u | wc -l | tr -d ' ')
if [ -s "$tmp/bad" ]; then
    cat "$tmp/bad"
    echo "check-system-libs: $(cut -f1 "$tmp/bad" | sort -u | wc -l | tr -d ' ') system libraries not in $(basename "$LIST") (of $n loaded non-weakly)" >&2
    status=1
else
    echo "check-system-libs: $(wc -l < "$tmp/macho" | tr -d ' ') Mach-O files, $n system libraries loaded non-weakly, all in $(basename "$LIST")" >&2
fi
if [ -s "$tmp/relative" ]; then
    sed "s|$tmp/mnt[0-9]*/||" "$tmp/relative"
    echo "check-system-libs: $(grep -c '^LC_RPATH ' "$tmp/relative") relative rpaths and $(grep -vc '^LC_RPATH ' "$tmp/relative") relative library loads in $(cut -f2 "$tmp/relative" | sort -u | wc -l | tr -d ' ') files" >&2
    status=1
fi
exit "$status"
