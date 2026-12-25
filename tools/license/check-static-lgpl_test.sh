#!/bin/bash
# Unit test of check-static-lgpl.sh, on small libraries built with the C compiler (CC, default cc):
# a library that defines an LGPL library's function fails the check, also when it hides that
# function (an OFX plug-in exports only its entry points: the check runs before stripping); the
# LGPL library itself and a program that links it dynamically pass; and, with a stub nm, that the
# jump stub of a PE file's imported function is not taken for a definition, and that llvm-objdump's
# export table is read; that every architecture of a fat Mach-O file is read, and nm's blank lines
# between them, and that a failing symbol filter fails the check; a stripped binary and a script
# pass; a file that nm and objdump can't read (random bytes, or a PE file whose architecture they
# don't know) fails, unless it is a binary of another format or machine than the package's (pip's
# launchers), which is skipped. Run it after changing check-static-lgpl.sh.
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
    elif [ -n "$re" ] && ! grep -q -E "$re" <<< "$out"; then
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

# a fat Mach-O plug-in whose other architecture has the static copy (nm reads only the host's
# slice without -arch all; Apple's toolchain only)
if [ "$(uname -s)" = Darwin ] && command -v lipo > /dev/null; then
    case "$(uname -m)" in arm64) other=x86_64 host=arm64 ;; *) other=arm64 host=x86_64 ;; esac
    echo 'int OfxGetNumberOfPlugins(void) { return 0; }' > clean.c
    "$cc" "${shared[@]}" -arch "$other" -o "plugin-$other.ofx" plugin.c
    "$cc" "${shared[@]}" -arch "$host" -o "plugin-$host.ofx" clean.c
    mkdir fat
    lipo -create -output fat/Plugin.ofx "plugin-$other.ofx" "plugin-$host.ofx"
    check "a fat plug-in with the LGPL library's code in its other architecture" 1 "fat/Plugin.ofx defines heif_get_version: it has libheif \(LGPL\) linked statically" fat
fi
# PE files, with a stub nm (it prints $tmp/nm/<file name>) and objdump (nothing): an unstripped
# plug-in that calls a DLL's function without dllimport has a jump stub named after it, next to
# its __imp_ pointer (MinGW, x86-64 and 32-bit x86); without the __imp_ pointer, the function is
# defined there
mkdir -p nm pe-import pe-static
# shellcheck disable=SC2016
printf '#!/bin/sh\nfor a; do f=$a; done\ncase "$1" in -D) exit 1 ;; esac\ncat "%s/nm/${f##*/}"\n' "$tmp" > stubnm
printf '#!/bin/sh\nexit 0\n' > stubobjdump
chmod +x stubnm stubobjdump
# a symbol filter that fails (an awk error) fails the check instead of passing the file unread
mkdir -p awkfail/bin awkfail/tree
# shellcheck disable=SC2016
printf '#!/bin/sh\ncase "$*" in *__imp_*) echo "awk: stub failure" >&2; exit 2 ;; esac\nexec %s "$@"\n' \
    "$(command -v awk)" > awkfail/bin/awk
chmod +x awkfail/bin/awk
cp Plugin.ofx awkfail/tree/
PATH=$tmp/awkfail/bin:$PATH check "a symbol filter that fails" 1 "the symbols of .*awkfail/tree/Plugin.ofx could not be read" awkfail/tree

# nm's output for a fat Mach-O file that has no slice of the host: a blank line and a header
# before each architecture (a stub nm; the file starts with the fat magic)
mkdir -p fatnm fat-stub
printf '%s\n' '' 'Plugin.ofx (for architecture x86_64):' '0000000000001000 T _OfxGetNumberOfPlugins' \
    '0000000000002000 t _heif_get_version' '' 'Plugin.ofx (for architecture i386):' \
    '00001000 T _OfxGetNumberOfPlugins' > fatnm/Plugin.ofx
# shellcheck disable=SC2016
printf '#!/bin/sh\nfor a; do f=$a; done\ncase "$1" in -D) exit 1 ;; esac\ncat "%s/fatnm/${f##*/}"\n' "$tmp" > fatstubnm
chmod +x fatstubnm
printf '\312\376\272\276' > fat-stub/Plugin.ofx
NM=$tmp/fatstubnm OBJDUMP=$tmp/stubobjdump check "nm's blank lines between a fat file's architectures" 1 "fat-stub/Plugin.ofx defines heif_get_version: it has libheif \(LGPL\) linked statically" fat-stub

printf '%s\n' '0000000180001000 T OfxGetNumberOfPlugins' '0000000180002000 T avcodec_version' \
    '0000000180009000 R __imp_avcodec_version' > nm/IO.ofx
printf '%s\n' '10001000 T _avformat_version' '10009000 I __imp__avformat_version' > nm/IO32.ofx
printf '%s\n' '0000000180001000 T OfxGetNumberOfPlugins' '0000000180002000 T avcodec_version' > nm/Static.ofx
# (a PE file starts with "MZ")
for f in pe-import/IO.ofx pe-import/IO32.ofx pe-static/Static.ofx; do printf 'MZ' > "$f"; done
NM=$tmp/stubnm OBJDUMP=$tmp/stubobjdump check "a PE plug-in that imports an LGPL DLL's functions (jump stubs)" 0 "" pe-import
NM=$tmp/stubnm OBJDUMP=$tmp/stubobjdump check "a PE plug-in with the LGPL library's code" 1 "pe-static/Static.ofx defines avcodec_version: it has FFmpeg \(LGPL\) linked statically" pe-static
# llvm-objdump's export table (llvm-nm sees no symbol in a DLL without a symbol table)
mkdir -p pe-llvm
printf 'MZ' > pe-llvm/Static.dll
: > nm/Static.dll
printf '%s\n' '#!/bin/sh' 'cat <<EOT' 'Export Table:' ' DLL name: Static.dll' ' Ordinal base: 1' \
    ' Ordinal      RVA  Name' '       1   0x1000  avcodec_version' '' 'EOT' > stubllvmobjdump
chmod +x stubllvmobjdump
NM=$tmp/stubnm OBJDUMP=$tmp/stubllvmobjdump check "a PE DLL with the LGPL library's code in its export table (llvm-objdump)" 1 "pe-llvm/Static.dll defines avcodec_version: it has FFmpeg \(LGPL\) linked statically" pe-llvm

# readable binaries without any symbol, and a script, pass
mkdir stripped
cp "libheif.1.$ext" app stripped/
strip stripped/app
case "$ext" in dylib) strip -x "stripped/libheif.1.$ext" ;; *) strip "stripped/libheif.1.$ext" ;; esac
printf '#!/bin/sh\necho hi\n' > stripped/launcher
chmod +x stripped/launcher
check "stripped binaries and a script" 0 "" stripped

# files that nm and objdump can't read fail, each named: random bytes, and a PE file of an
# architecture that they don't know (binutils without the ARM64 PE target: a stub nm and objdump
# that fail as they do)
mkdir unreadable
head -c 4096 /dev/urandom | LC_ALL=C tr -d 'MZ\177' > unreadable/libnoise.$ext
cp "libheif.1.$ext" unreadable/
check "random bytes" 1 "unreadable/libnoise.$ext is not an ELF, Mach-O or PE file" unreadable
mkdir pe-arm64
printf 'MZ' > pe-arm64/Plugin.ofx
# shellcheck disable=SC2016
printf '#!/bin/sh\nfor a; do f=$a; done\necho "nm: $f: file format not recognized" >&2\nexit 1\n' > failnm
# shellcheck disable=SC2016
printf '#!/bin/sh\necho "objdump: $2: file format not recognized" >&2\nexit 1\n' > failobjdump
chmod +x failnm failobjdump
NM=$tmp/failnm OBJDUMP=$tmp/failobjdump check "a PE file that nm and objdump can't read" 1 "can't read .*pe-arm64/Plugin.ofx \(pe\), so it can't be checked.*file format not recognized" pe-arm64
# pe_header MACHINE: a PE file's header (MZ, e_lfanew = 0x40, "PE\0\0", the COFF machine, as octal
# escapes, little-endian)
pe_header() { printf 'MZ'; head -c 58 /dev/zero; printf '\100\000\000\000PE\000\000%b' "$1"; head -c 64 /dev/zero; }
# pip's and setuptools' Windows launcher templates, data on every platform: an ARM64 PE file that
# binutils without that target can't read, in a package of another format or machine, is skipped
mkdir -p launchers/lib/python3.11/site-packages/pip/_vendor/distlib
pe_header '\144\252' > launchers/lib/python3.11/site-packages/pip/_vendor/distlib/t64-arm.exe
NM=$tmp/failnm OBJDUMP=$tmp/failobjdump CHECK_STATIC_LGPL_TARGET=elf-x86_64 \
    check "an unreadable ARM64 PE launcher in a Linux x86-64 package (skipped)" 0 "Warning: .*distlib/t64-arm\.exe \(pe, aarch64\), not of the package's format and machine \(elf-x86_64\): skipped" launchers
NM=$tmp/failnm OBJDUMP=$tmp/failobjdump CHECK_STATIC_LGPL_TARGET=pe-x86_64 \
    check "an unreadable ARM64 PE launcher in a Windows x86-64 package (skipped)" 0 "t64-arm\.exe \(pe, aarch64\), not of the package's format and machine \(pe-x86_64\): skipped" launchers
NM=$tmp/failnm OBJDUMP=$tmp/failobjdump CHECK_STATIC_LGPL_TARGET=pe-aarch64 \
    check "an unreadable PE file of the package's own machine fails" 1 "can't read .*t64-arm\.exe \(pe, aarch64\), so it can't be checked" launchers
# (an x86-64 one in an ARM64 Windows package is skipped too; by default, the package is the
# system's: a PE file is never of its format on Linux or macOS)
pe_header '\144\206' > launchers/lib/python3.11/site-packages/pip/_vendor/distlib/t64-arm.exe
NM=$tmp/failnm OBJDUMP=$tmp/failobjdump CHECK_STATIC_LGPL_TARGET=pe-aarch64 \
    check "an unreadable x86-64 PE launcher in a Windows ARM64 package (skipped)" 0 "t64-arm\.exe \(pe, x86_64\), not of the package's format and machine \(pe-aarch64\): skipped" launchers
NM=$tmp/failnm OBJDUMP=$tmp/failobjdump check "an unreadable PE launcher in a package of the system's format (skipped)" 0 "t64-arm\.exe \(pe, x86_64\), not of the package's format and machine" launchers
# the default target in MSYS2 shells (a stub uname): PE of MSYSTEM_CARCH, so an unreadable x86-64
# PE file fails in UCRT64 and is skipped in CLANGARM64
mkdir -p uname-ucrt64 uname-clangarm64
# shellcheck disable=SC2016
printf '%s\n' '#!/bin/sh' 'case "$1" in -m) echo x86_64 ;; *) echo UCRT64_NT-10.0-26100 ;; esac' > uname-ucrt64/uname
# shellcheck disable=SC2016
printf '%s\n' '#!/bin/sh' 'case "$1" in -m) echo aarch64 ;; *) echo CLANGARM64_NT-10.0-26100 ;; esac' > uname-clangarm64/uname
chmod +x uname-ucrt64/uname uname-clangarm64/uname
PATH=$tmp/uname-ucrt64:$PATH MSYSTEM=UCRT64 MSYSTEM_CARCH=x86_64 NM=$tmp/failnm OBJDUMP=$tmp/failobjdump \
    check "UCRT64, by default: an unreadable x86-64 PE file fails" 1 "can't read .*t64-arm\.exe \(pe, x86_64\), so it can't be checked" launchers
PATH=$tmp/uname-clangarm64:$PATH MSYSTEM=CLANGARM64 MSYSTEM_CARCH=aarch64 NM=$tmp/failnm OBJDUMP=$tmp/failobjdump \
    check "CLANGARM64, by default: an unreadable x86-64 PE file is skipped" 0 "t64-arm\.exe \(pe, x86_64\), not of the package's format and machine \(pe-aarch64\): skipped" launchers
# (in a subshell, which unsets them if this test runs in an MSYS2 shell; check sets failed there)
(
    unset MSYSTEM MSYSTEM_CARCH
    PATH=$tmp/uname-ucrt64:$PATH NM=$tmp/failnm OBJDUMP=$tmp/failobjdump \
        check "uname UCRT64_NT-..., without MSYSTEM: PE" 1 "can't read .*t64-arm\.exe \(pe, x86_64\), so it can't be checked" launchers
    exit "$failed"
) || failed=1

exit "$failed"
