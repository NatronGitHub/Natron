#!/bin/bash
# Unit test of check-openssl3.sh, on a made-up app with stand-ins for `file` and `otool` (so that
# it also runs on Linux): run it after changing check-openssl3.sh (BASH_UNDER_TEST=/bin/bash runs
# it with another bash, e.g. macOS' bash 3.2).
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/check-openssl3.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

# Stand-ins: a file whose first line is "universal" is a two-slice universal Mach-O, "macho" a
# thin one, anything else is data; otool -arch all -L prints the file's other lines (its "links").
mkdir "$tmp/bin"
cat > "$tmp/bin/file" <<'STUB'
#!/bin/bash
sep=:
while [ $# -gt 0 ]; do
    case "$1" in
        -N) ;;
        -F) sep="$2"; shift ;;
        *) case "$(head -1 "$1")" in
               universal) printf '%s%s Mach-O universal binary with 2 architectures\n' "$1" "$sep"
                          printf '%s (for architecture x86_64)%s Mach-O 64-bit x86_64\n' "$1" "$sep"
                          printf '%s (for architecture arm64)%s Mach-O 64-bit arm64\n' "$1" "$sep" ;;
               macho) printf '%s%s Mach-O 64-bit arm64\n' "$1" "$sep" ;;
               *) printf '%s%s data\n' "$1" "$sep" ;;
           esac ;;
    esac
    shift
done
STUB
cat > "$tmp/bin/otool" <<'STUB'
#!/bin/bash
# (every architecture of a universal file: -arch all; a plain -L reads only the host's slice)
[ "$1 $2 $3" = "-arch all -L" ] && [ -f "$4" ] || { echo "otool: can't open $4 (args: $*)" >&2; exit 1; }
echo "$4:"; tail -n +2 "$4"
STUB
chmod +x "$tmp/bin/file" "$tmp/bin/otool"

run() { PATH="$tmp/bin:$PATH" "${BASH_UNDER_TEST:-bash}" "$script" "$@"; }

# check NAME EXPECTED_STATUS EXPECTED_OUTPUT_ERE UNEXPECTED_OUTPUT_ERE ARGS...
check() {
    local name="$1" status="$2" re="$3" nre="$4" out s=0
    shift 4
    out=$(run "$@" 2>&1) || s=$?
    if [ "$s" = "$status" ] && echo "$out" | grep -q -E "$re" && ! echo "$out" | grep -q -E "$nre"; then
        echo "PASS $name"
    else
        echo "FAIL $name: exit status $s (expected $status), output:"; echo "$out"
        failed=1
    fi
}

app="$tmp/My App.app/Contents"
mkdir -p "$app/MacOS" "$app/Frameworks" "$app/Plugins/OFX.ofx.bundle/Contents/MacOS"
printf 'universal\n/opt/local/libexec/openssl4/lib/libssl.4.dylib\n' > "$app/MacOS/Natron"
printf 'macho\n@rpath/libcrypto.4.dylib\n' > "$app/Frameworks/libcurl.4.dylib"
printf 'data\nlibssl.3.dylib\n' > "$app/Frameworks/notes.so"
chmod +x "$app/MacOS/Natron"
check "an app linking only OpenSSL 4 passes" 0 '^$|.*' 'Error|otool' "$tmp/My App.app"

printf 'universal\n@rpath/libcrypto.3.dylib\n' > "$app/Plugins/OFX.ofx.bundle/Contents/MacOS/Arena: old.ofx"
chmod +x "$app/Plugins/OFX.ofx.bundle/Contents/MacOS/Arena: old.ofx"
check "a universal binary linking OpenSSL 3 is reported once, by its path" 1 \
    "^$tmp/My App.app/Contents/Plugins/OFX.ofx.bundle/Contents/MacOS/Arena: old.ofx\$" \
    'for architecture|otool|notes\.so|Natron$' "$tmp/My App.app"
out=$(run "$tmp/My App.app" 2>&1) || true
if [ "$(echo "$out" | grep -c 'Arena: old.ofx')" = 1 ]; then echo "PASS listed once"; else echo "FAIL listed once: $out"; failed=1; fi

printf 'macho\n/opt/local/libexec/openssl3/lib/libssl.3.dylib\n' > "$app/Frameworks/libQt5Network.5.dylib"
check "a thin library linking libssl.3 is reported" 1 'libQt5Network\.5\.dylib' 'for architecture' "$tmp/My App.app"

check "no argument" 2 'usage' 'Error' 
check "not a directory" 2 'usage' 'Error' "$tmp/none"

if [ "$failed" = 0 ]; then echo "check-openssl3_test.sh: all passed"; else exit 1; fi
