#!/bin/bash
# Unit test of check-static-lgpl.sh, on small libraries built with the C compiler (CC, default cc):
# a library that defines an LGPL library's function fails the check, also when it hides that
# function (an OFX plug-in exports only its entry points: the check runs before stripping); the
# LGPL library itself and a program that links it dynamically pass; and, with a stub nm, that the
# jump stub of a PE file's imported function is not taken for a definition. Run it after changing
# check-static-lgpl.sh.
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/check-static-lgpl.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
cc=${CC:-cc}
case "$(uname -s)" in
    Darwin) shared=(-dynamiclib); ext=dylib ;;
    *) shared=(-shared -fPIC); ext=so ;;
esac

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_ERE DIR
check() {
    local name="$1" status="$2" re="$3" out s=0
    out=$(bash "$script" "$4" 2>&1) || s=$?
    if [ "$s" != "$status" ]; then
        echo "FAIL $name: exit status $s, expected $status"; echo "$out"
        failed=1
    elif [ -n "$re" ] && ! echo "$out" | grep -q -E "$re"; then
        echo "FAIL $name: no output matching '$re'"; echo "$out"
        failed=1
    elif [ -z "$re" ] && [ -n "$out" ]; then
        echo "FAIL $name: unexpected output"; echo "$out"
        failed=1
    else
        echo "PASS $name"
    fi
}

cd "$tmp"
echo 'int heif_get_version(void) { return 1; }' > heif.c
echo 'int heif_get_version(void); int main(void) { return heif_get_version(); }' > main.c
"$cc" "${shared[@]}" -o "libheif.1.$ext" heif.c
"$cc" "${shared[@]}" -o "libother.$ext" heif.c
"$cc" -o app main.c -L. "$tmp/libheif.1.$ext"
# a plug-in with a static libheif that it doesn't export
printf '%s\n' '__attribute__((visibility("hidden"))) int heif_get_version(void) { return 1; }' \
    'int OfxGetNumberOfPlugins(void) { return heif_get_version(); }' > plugin.c
"$cc" "${shared[@]}" -o Plugin.ofx plugin.c

mkdir ok bad
cp "libheif.1.$ext" app ok/
check "the LGPL library and a program that links it" 0 "" ok
cp "libheif.1.$ext" "libother.$ext" bad/
check "another library with the LGPL library's code" 1 "bad/libother.$ext defines heif_get_version: it has libheif \(LGPL\) linked statically" bad
mkdir hidden
cp Plugin.ofx hidden/
check "a plug-in that hides the LGPL library's code" 1 "hidden/Plugin.ofx defines heif_get_version: it has libheif \(LGPL\) linked statically" hidden

# PE files, with a stub nm (it prints $tmp/nm/<file name>) and objdump (nothing): an unstripped
# plug-in that calls a DLL's function without dllimport has a jump stub named after it, next to
# its __imp_ pointer (MinGW, x86-64 and 32-bit x86); without the __imp_ pointer, the function is
# defined there
mkdir -p nm pe-import pe-static
# shellcheck disable=SC2016
printf '#!/bin/sh\nfor a; do f=$a; done\ncase "$1" in -D) exit 1 ;; esac\ncat "%s/nm/${f##*/}"\n' "$tmp" > stubnm
printf '#!/bin/sh\nexit 0\n' > stubobjdump
chmod +x stubnm stubobjdump
printf '%s\n' '0000000180001000 T OfxGetNumberOfPlugins' '0000000180002000 T avcodec_version' \
    '0000000180009000 R __imp_avcodec_version' > nm/IO.ofx
printf '%s\n' '10001000 T _avformat_version' '10009000 I __imp__avformat_version' > nm/IO32.ofx
printf '%s\n' '0000000180001000 T OfxGetNumberOfPlugins' '0000000180002000 T avcodec_version' > nm/Static.ofx
: > pe-import/IO.ofx
: > pe-import/IO32.ofx
: > pe-static/Static.ofx
NM=$tmp/stubnm OBJDUMP=$tmp/stubobjdump check "a PE plug-in that imports an LGPL DLL's functions (jump stubs)" 0 "" pe-import
NM=$tmp/stubnm OBJDUMP=$tmp/stubobjdump check "a PE plug-in with the LGPL library's code" 1 "pe-static/Static.ofx defines avcodec_version: it has FFmpeg \(LGPL\) linked statically" pe-static

exit "$failed"
