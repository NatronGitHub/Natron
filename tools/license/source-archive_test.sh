#!/bin/bash
# Unit test of source-archive.sh without SourceForge, MacPorts or MSYS2: stub port and pacman
# commands, made-up prefixes, file:// downloads, local git repositories and mirror listings
# (-L). The Linux collection runs build-Linux-sdk.sh's SOURCES_LIST mode on this checkout, and the
# SDK image's build.sh (PREPARE_ONLY=1) on a copy of it. Run it after changing source-archive.sh,
# the SDK's download functions or tools/docker/natron-sdk-rockylinux.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
script=$here/source-archive.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
sha() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | awk '{ print $1 }'; }

pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; shift; [ $# -eq 0 ] || printf '%s\n' "$@"; failed=1; }
# expect NAME FILE ERE: FILE has a line matching ERE
expect() { if grep -q -E "$3" "$2"; then pass "$1"; else fail "$1: no line matching '$3' in $2" "$(cat "$2")"; fi; }

mkdir -p "$tmp/bin"
# no command of this test may write to SourceForge
printf '#!/bin/sh\necho "rsync called: $*" >> "%s/calls"\nexit 1\n' "$tmp" > "$tmp/bin/rsync"
cp "$tmp/bin/rsync" "$tmp/bin/sftp"
chmod +x "$tmp/bin/rsync" "$tmp/bin/sftp"
export PATH="$tmp/bin:$PATH"
# (the repository of the copy on GitHub, and GitHub Actions' annotations: only what a test gives)
unset GH_REPO GITHUB_REPOSITORY GITHUB_ACTIONS
# (git refuses local submodule clones by default since 2.38.1)
export GIT_ALLOW_PROTOCOL=file
commit=$(git -C "$root" rev-parse HEAD)

# --- collect, Linux: every source of the SDK
out=$tmp/linux
"$script" collect -p linux -a x86_64 -n "$root" -o "$out" -s "$tmp/linux-SOURCES.txt" -g "$root" > "$tmp/log" 2>&1 ||
    fail "collect linux" "$(cat "$tmp/log")"
n=$(grep -c '^file' "$out/SOURCES-MANIFEST.txt" || true)
if [ "$n" -ge 100 ]; then pass "collect linux: the SDK's tarballs ($n)"; else fail "collect linux: $n tarballs"; fi
expect "collect linux: the commit" "$out/SOURCES-MANIFEST.txt" "^id	Natron-$commit$"
expect "collect linux: osmesa-install at its commit" "$out/SOURCES-MANIFEST.txt" "^git	osmesa-install	https://github.com/devernay/osmesa-install	[0-9a-f]{40}$"
# (and the Mesa, GLU and LLVM tarballs that it builds OSMesa from, which collect -M lists on macOS
# and Windows)
for t in 'mesa-[0-9.]+\.tar\.xz' 'glu-[0-9.]+\.tar\.gz' 'llvm-project-[0-9.]+\.src\.tar\.xz'; do
    expect "collect linux: OSMesa's ${t%%-*} tarball" "$out/SOURCES-MANIFEST.txt" "^file	$t	[0-9a-f]{64}	https://"
done
expect "collect linux: a -g checkout" "$out/SOURCES-MANIFEST.txt" "^git	$(basename "$root")	.*	$commit$"
expect "collect linux: a pinned sha256" "$out/SOURCES-MANIFEST.txt" "^file	mesa-25\.0\.7\.tar\.xz	592272df3cf01e85e7db300c449df5061092574d099da275d19e97ef0510f8a6	https://"
expect "collect linux: SOURCES.txt points to the commit's folder" "$tmp/linux-SOURCES.txt" "https://sourceforge.net/projects/natron/files/Third_Party/Sources/Natron-$commit/"
if cmp -s "$tmp/linux-SOURCES.txt" "$out/SOURCES.txt"; then pass "collect linux: SOURCES.txt in the sources directory"; else fail "collect linux: SOURCES.txt copy"; fi
expect "collect linux: SOURCES.txt says which list to use" "$tmp/linux-SOURCES.txt" "^      first build's: use the SOURCES-MANIFEST\.txt that comes with your$"
expect "collect linux: SOURCES.txt points to the copy on GitHub" "$tmp/linux-SOURCES.txt" "^  https://github\.com/NatronGitHub/Natron/releases/tag/natron-sources$"
expect "collect linux: and names its assets" "$tmp/linux-SOURCES.txt" "^Natron-$commit-SOURCES-MANIFEST-linux-x86_64\.txt; the upstream source archives on$"
expect "collect linux: and the release of a release's sources" "$tmp/linux-SOURCES.txt" "^\(for a package of a release vX\.Y\.Z: on the release sources-vX\.Y\.Z,$"
# an unpublished package (a workflow artifact): a test build whose source is its commit, said first
expect "collect linux: the plug-ins' upstream files (plugin_upstream)" "$tmp/linux/SOURCES-MANIFEST.txt" "^file	pocketfft/[0-9a-f]{40}/pocketfft_hdronly\.h	[0-9a-f]{64}	https://"
if grep -q '^file	vcpkg/' "$tmp/linux/SOURCES-MANIFEST.txt"; then fail "collect linux: openfx-gmic's vcpkg archives listed (not mirrored)"; else pass "collect linux: no vcpkg archive of openfx-gmic (referenced by its URL)"; fi
expect "collect linux: an unpublished package is a test build" "$tmp/linux-SOURCES.txt" "^test build, not distributed: its source is the commit$"
if [ "$(sed -n 4p "$tmp/linux-SOURCES.txt")" = "If this package is not an asset of a release of NatronGitHub/Natron" ] &&
    [ "$(sed -n 8p "$tmp/linux-SOURCES.txt")" = "$commit of https://github.com/NatronGitHub/Natron," ]; then
    pass "collect linux: the test-build paragraph comes first, with the commit"
else
    fail "collect linux: the test-build paragraph" "$(head -12 "$tmp/linux-SOURCES.txt")"
fi

# --- collect, Linux: the sources of -a's architecture, not of this host's (uname -m), e.g.
# pkg/librsvg.sh's cargo-c binary
mkdir -p "$tmp/fake-uname"
cat > "$tmp/fake-uname/uname" <<'EOF2'
#!/bin/sh
if [ "$1" = -m ]; then echo "$FAKE_UNAME_M"; else exec /usr/bin/uname "$@"; fi
EOF2
chmod +x "$tmp/fake-uname/uname"
for t in "x86_64 aarch64" "aarch64 x86_64"; do
    a=${t% *} host=${t#* }
    PATH="$tmp/fake-uname:$PATH" FAKE_UNAME_M=$host "$script" collect -p linux -a "$a" -n "$root" -o "$tmp/linux-$a" \
        -s "$tmp/linux-$a-SOURCES.txt" > "$tmp/log" 2>&1 || fail "collect linux -a $a on an $host host" "$(cat "$tmp/log")"
    expect "collect linux -a $a on an $host host: cargo-c for $a" "$tmp/linux-$a/SOURCES-MANIFEST.txt" "^file	cargo-c-[0-9.]+-$a-unknown-linux-musl\.tar\.gz	"
    if grep -q "cargo-c-[0-9.]*-$host-unknown-linux-musl" "$tmp/linux-$a/SOURCES-MANIFEST.txt"; then
        fail "collect linux -a $a on an $host host: lists the host's cargo-c"
    else
        pass "collect linux -a $a on an $host host: not the host's cargo-c"
    fi
done

# --- collect, macOS: the ports that own the bundled libraries
mkdir -p "$tmp/opt/lib" "$tmp/opt/etc/macports" "$tmp/ports/multimedia/x264/files" "$tmp/ports/_resources/port1.0/group" \
    "$tmp/default/_resources/port1.0/group" "$tmp/mac/Frameworks/QtFoo.framework/Versions/5" "$tmp/mac/Frameworks/a b"
echo lib > "$tmp/opt/lib/libx264.165.dylib"
printf '%s\n' 'PortGroup cmake 1.1' > "$tmp/ports/multimedia/x264/Portfile"
echo patch > "$tmp/ports/multimedia/x264/files/patch-a.diff"
mkdir -p "$tmp/ports/graphics/ImageMagick7"
echo 'name ImageMagick7' > "$tmp/ports/graphics/ImageMagick7/Portfile"
echo 0123456789abcdef0123456789abcdef01234567 > "$tmp/ports/.git_commit"
# a PortGroup of the port's tree that uses one of the default tree
printf '%s\n' 'PortGroup muniversal 1.1' > "$tmp/ports/_resources/port1.0/group/cmake-1.1.tcl"
echo muniversal > "$tmp/default/_resources/port1.0/group/muniversal-1.1.tcl"
printf '%s\n' "file://$tmp/somewhere" "file://$tmp/default [default]" > "$tmp/opt/etc/macports/sources.conf"
cp "$tmp/opt/lib/libx264.165.dylib" "$tmp/mac/Frameworks/"
echo lib > "$tmp/mac/Frameworks/libmystery.dylib"
echo lib > "$tmp/mac/Frameworks/libNatronOwn.dylib"
# under the prefix, but no port owns it (e.g. pip's)
echo lib > "$tmp/opt/lib/libpip.dylib"
cp "$tmp/opt/lib/libpip.dylib" "$tmp/mac/Frameworks/"
# a framework binary from elsewhere, and a library in a path with a space
echo bin > "$tmp/mac/Frameworks/QtFoo.framework/Versions/5/QtFoo"
chmod +x "$tmp/mac/Frameworks/QtFoo.framework/Versions/5/QtFoo"
echo lib > "$tmp/mac/Frameworks/a b/libspace.dylib"
# the SDK's registry (registered paths under /opt/local, as MacPorts records them): x264 owns
# libx264; nothing owns libpip (pip's), which is only on disk
mkdir -p "$tmp/opt/var/macports/registry"
python3 -I - "$tmp/opt/var/macports/registry/registry.db" <<'EOF2'
import sqlite3, sys
con = sqlite3.connect(sys.argv[1])
con.executescript(
    "CREATE TABLE ports (id INTEGER PRIMARY KEY, name TEXT, version TEXT, revision INTEGER,"
    " variants TEXT, requested INTEGER, state TEXT);"
    "CREATE TABLE files (id INTEGER, path TEXT, actual_path TEXT, active INTEGER, binary BOOL);"
    "CREATE TABLE dependencies (id INTEGER, name TEXT, variants TEXT);"
    "INSERT INTO ports VALUES (1, 'x264', '0.165.3222', 0, '+natron', 1, 'installed');"
    "INSERT INTO ports VALUES (2, 'ImageMagick7', '7.1.2-37', 0, '+natron', 1, 'installed');"
    "INSERT INTO files VALUES (1, '/opt/local/lib/libx264.165.dylib', '/opt/local/lib/libx264.165.dylib', 1, 1);"
    "INSERT INTO files VALUES (1, '/opt/local/include/x264.h', '/opt/local/include/x264.h', 1, 0);")
con.commit()
EOF2
# (port provides: not used, the registry gives the owners)
cat > "$tmp/bin/port" <<EOF
#!/bin/bash
if [ "\$1" = provides ]; then
    echo x >> "$tmp/provides-calls"
    shift
    for p; do
        case "\$p" in
            $tmp/opt/lib/libx264.165.dylib) echo "\$p is provided by: x264" ;;
            $tmp/opt/lib/libpip.dylib) echo "\$p is not provided by a MacPorts port." ;;
            *) echo "\$p does not exist." ;;
        esac
    done
    exit 0
fi
# (ImageMagick7, active in the SDK only: a version with a "-", and a default variant, x11, that
# conflicts with the installed natron one, as port distfiles says)
# (port -q info --line --version --revision PORT: the version of the ports tree's Portfile)
if [ "\$2" = info ]; then
    case "\$6" in
        x264) printf '0.165.3222\t0\n' ;;
        ImageMagick7) printf '7.1.2-37\t0\n' ;;
        *) exit 1 ;;
    esac
    exit 0
fi
case "\$1 \$2 \$3" in
    "-q installed active") printf '%s\n' "  x264 @0.165.3222_0+natron (active)" "  ImageMagick7 @7.1.2-37_0+natron (active)"; exit 0 ;;
    "-q installed ImageMagick7") echo "  ImageMagick7 @7.1.2-37_0+natron (active)"; exit 0 ;;
    "dir ImageMagick7 ") echo "$tmp/ports/graphics/ImageMagick7"; exit 0 ;;
    "-q variants ImageMagick7") printf '%s\n' '   natron: Natron' '     * conflicts with x11' '[+]x11: Enable X11 support'; exit 0 ;;
    "-q distfiles ImageMagick7")
        [ "\$4 \$5" = "+natron -x11" ] || { echo "Error: ImageMagick7: Variant natron conflicts with x11" >&2; exit 1; }
        printf '%s\n' '[ImageMagick-7.1.2-37.tar.xz] /opt/local/var/macports/distfiles/ImageMagick7/ImageMagick-7.1.2-37.tar.xz' \
            ' sha256: c90991757eaff744e6a03be56a6ecbce5d72447f009b1e2e742edaabfab4137f' ' size: 10368160' \
            '  https://github.com/ImageMagick-7.1.2-37.tar.xz'
        exit 0 ;;
esac
case "\$1 \$2" in
    "-q installed") echo "  x264 @0.165.3222_0+natron (active)" ;;
    "dir x264") echo "$tmp/ports/multimedia/x264" ;;
    "-q distfiles")
        [ "\$4" = +natron ] || exit 1
        printf '%s\n' '[x264-1.tar.bz2] /opt/local/var/macports/distfiles/x264/x264-1.tar.bz2' ' rmd160: 55' \
            ' sha256: 6eeb82934e69fd51e043bd8c5b0d152839638d1ce7aa4eea65a3fedcf83ff224' ' size: 848719' \
            '  https://code.videolan.org/x264-1.tar.bz2' '  https://distfiles.macports.org/x264/x264-1.tar.bz2' '  http://third.example/x264-1.tar.bz2' ;;
    *) exit 1 ;;
esac
EOF
chmod +x "$tmp/bin/port"
out=$tmp/macos
SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -o "$out" -s "$tmp/mac/SOURCES.txt" "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 ||
    fail "collect macos" "$(cat "$tmp/log")"
if [ ! -e "$tmp/provides-calls" ]; then pass "collect macos: the owners come from the registry, not port provides"; else fail "collect macos: port provides called $(wc -l < "$tmp/provides-calls") times"; fi
# (one mapping of the bundled files to the SDK's ports, sdk_usage_macos.py's: no copy here)
if grep -qE '^(index_prefix|port_owners)\(\)|port provides' "$script"; then fail "collect macos: source-archive.sh keeps its own port lookup"; else pass "collect macos: no copy of the port lookup"; fi
# -l: a port linked statically (ImageMagick7 +natron in Arena.ofx), which no bundled file belongs to
if grep -q "^port	ImageMagick7	" "$out/SOURCES-MANIFEST.txt"; then fail "collect macos: ImageMagick7 without -l"; else pass "collect macos: no static port without -l"; fi
SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -l ImageMagick7 -o "$tmp/macos-l" -s "$tmp/macos-l.txt" "$tmp/mac/Frameworks" > "$tmp/log-l" 2>&1 ||
    fail "collect macos -l" "$(cat "$tmp/log-l")"
expect "collect macos -l: the port linked statically" "$tmp/macos-l/SOURCES-MANIFEST.txt" "^port	ImageMagick7	7\.1\.2-37_0\+natron$"
expect "collect macos -l: its distfile" "$tmp/macos-l/SOURCES-MANIFEST.txt" "^file	MacPorts/ImageMagick7/ImageMagick-7\.1\.2-37\.tar\.xz	c90991757eaff744e6a03be56a6ecbce5d72447f009b1e2e742edaabfab4137f	"
expect "collect macos -l: its Portfile" "$tmp/macos-l/macports/ImageMagick7/Portfile" "^name ImageMagick7$"
expect "collect macos -l: and the owners of the bundled files" "$tmp/macos-l/SOURCES-MANIFEST.txt" "^port	x264	0\.165\.3222_0\+natron$"
if SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -l nosuchport -o "$tmp/macos-l2" -s "$tmp/macos-l2.txt" "$tmp/mac/Frameworks" > "$tmp/log-l" 2>&1; then
    fail "collect macos -l: a port that isn't installed accepted"
else
    expect "collect macos -l: a port that isn't installed fails" "$tmp/log-l" "collect -l: the port nosuchport, linked statically, is not installed and active"
fi
# -M: OSMesa and LLVM built by osmesa-install (no port), linked statically into Shadertoy: the
# sources that osmesa.sh pins, osmesa-install at the commit of the install's stamp
osmesa_pins=$root/tools/jenkins/include/scripts/pkg/osmesa.sh
osmesa_var() { (set +u; eval "$(grep -E '^OSMESA_[A-Z0-9_]+=' "$osmesa_pins")"; eval "echo \"\$$1\""); }
mkdir -p "$tmp/opt-osmesa/osmesa/lib/pkgconfig" "$tmp/opt-osmesa/llvm/include/llvm/Config"
printf 'Name: osmesa\nVersion: %s\n' "$(osmesa_var OSMESA_VERSION)" > "$tmp/opt-osmesa/osmesa/lib/pkgconfig/osmesa.pc"
# (with CRLFs, as in the Windows archives)
printf '#define LLVM_VERSION_STRING "%s"\r\n' "$(osmesa_var OSMESA_LLVM_VERSION)" > "$tmp/opt-osmesa/llvm/include/llvm/Config/llvm-config.h"
oc=fedcba9876543210fedcba9876543210fedcba98
echo "$oc" > "$tmp/opt-osmesa/osmesa/osmesa-install-commit"
SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -M "$tmp/opt-osmesa/osmesa" -o "$tmp/macos-m" -s "$tmp/macos-m.txt" "$tmp/mac/Frameworks" > "$tmp/log-l" 2>&1 ||
    fail "collect macos -M" "$(cat "$tmp/log-l")"
expect "collect -M: Mesa's tarball" "$tmp/macos-m/SOURCES-MANIFEST.txt" "^file	$(osmesa_var OSMESA_TAR)	$(osmesa_var OSMESA_SHA256)	https://archive\.mesa3d\.org/"
expect "collect -M: GLU's tarball" "$tmp/macos-m/SOURCES-MANIFEST.txt" "^file	$(osmesa_var OSMESA_GLU_TAR)	$(osmesa_var OSMESA_GLU_SHA256)	https://"
expect "collect -M: LLVM's tarball" "$tmp/macos-m/SOURCES-MANIFEST.txt" "^file	$(osmesa_var OSMESA_LLVM_TAR)	$(osmesa_var OSMESA_LLVM_SHA256)	https://github\.com/llvm/"
expect "collect -M: osmesa-install at the install's commit" "$tmp/macos-m/SOURCES-MANIFEST.txt" "^git	osmesa-install	https://github\.com/devernay/osmesa-install	$oc$"
rm "$tmp/opt-osmesa/osmesa/osmesa-install-commit"
SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -M "$tmp/opt-osmesa/osmesa:$tmp/opt-osmesa/llvm" -o "$tmp/macos-m2" -s "$tmp/macos-m2.txt" "$tmp/mac/Frameworks" > "$tmp/log-l" 2>&1 ||
    fail "collect macos -M without a stamp" "$(cat "$tmp/log-l")"
expect "collect -M: osmesa-install at osmesa.sh's commit, without a stamp" "$tmp/macos-m2/SOURCES-MANIFEST.txt" "^git	osmesa-install	https://github\.com/devernay/osmesa-install	$(osmesa_var OSMESA_INSTALL_COMMIT)$"
if grep -q "No such file" "$tmp/log-l"; then fail "collect -M without a stamp: an error message" "$(cat "$tmp/log-l")"; else pass "collect -M without a stamp: no error message"; fi
printf 'Version: 18.3.6\n' > "$tmp/opt-osmesa/osmesa/lib/pkgconfig/osmesa.pc"
if SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -M "$tmp/opt-osmesa/osmesa" -o "$tmp/macos-m3" -s "$tmp/macos-m3.txt" "$tmp/mac/Frameworks" > "$tmp/log-l" 2>&1; then
    fail "collect -M: another Mesa accepted"
else
    expect "collect -M: another Mesa fails" "$tmp/log-l" "collect -M: .* has Mesa 18\.3\.6, osmesa\.sh pins $(osmesa_var OSMESA_VERSION)"
fi
if "$script" collect -p linux -a x86_64 -n "$root" -M "$tmp/opt-osmesa/osmesa" -o "$tmp/linux-m" -s "$tmp/linux-m.txt" > "$tmp/log-l" 2>&1; then
    fail "collect -M: accepted on Linux"
else
    expect "collect -M: refused on Linux" "$tmp/log-l" "collect -M: is for macOS and Windows"
fi
expect "collect macos: the port and its variants" "$out/SOURCES-MANIFEST.txt" "^port	x264	0\.165\.3222_0\+natron$"
expect "collect macos: its distfile, two URLs, its size" "$out/SOURCES-MANIFEST.txt" "^file	MacPorts/x264/x264-1\.tar\.bz2	6eeb82934e69fd51e043bd8c5b0d152839638d1ce7aa4eea65a3fedcf83ff224	https://code\.videolan\.org/x264-1\.tar\.bz2 https://distfiles\.macports\.org/x264/x264-1\.tar\.bz2	848719$"
expect "collect macos: a library without a port" "$out/SOURCES-MANIFEST.txt" "^unmapped	.*/libmystery\.dylib$"
expect "collect macos: a library under the prefix that no port owns" "$out/SOURCES-MANIFEST.txt" "^unmapped	$tmp/mac/Frameworks/libpip\.dylib$"
expect "collect macos: a framework binary without a port" "$out/SOURCES-MANIFEST.txt" "^unmapped	$tmp/mac/Frameworks/QtFoo\.framework/Versions/5/QtFoo$"
expect "collect macos: a path with a space" "$out/SOURCES-MANIFEST.txt" "^unmapped	$tmp/mac/Frameworks/a b/libspace\.dylib$"
expect "collect macos: the ports tree's revision" "$out/SOURCES-MANIFEST.txt" "^portstree	$tmp/ports	0123456789abcdef0123456789abcdef01234567$"
if [ -f "$out/macports/_resources/port1.0/group/cmake-1.1.tcl" ] && [ -f "$out/macports/_resources/port1.0/group/muniversal-1.1.tcl" ]; then
    pass "collect macos: the PortGroups, from the port's tree and the default tree"
else
    fail "collect macos: the PortGroups" "$(find "$out/macports")"
fi
# an https [default] source (ports_https_source: the tarball's tree, var/macports/sources/<host>/ports)
mkdir -p "$tmp/opt/var/macports/sources/distfiles.macports.org/ports/_resources/port1.0/group"
cp "$tmp/default/_resources/port1.0/group/muniversal-1.1.tcl" "$tmp/opt/var/macports/sources/distfiles.macports.org/ports/_resources/port1.0/group/"
cp "$tmp/opt/etc/macports/sources.conf" "$tmp/sources.conf.file"
printf '%s\n' "file://$tmp/somewhere" "https://distfiles.macports.org/ports.tar.gz [default]" > "$tmp/opt/etc/macports/sources.conf"
SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -o "$tmp/macos-https" -s "$tmp/macos-https.txt" "$tmp/mac/Frameworks" > "$tmp/log-https" 2>&1 ||
    fail "collect macos, https default source" "$(cat "$tmp/log-https")"
if [ -f "$tmp/macos-https/macports/_resources/port1.0/group/muniversal-1.1.tcl" ]; then
    pass "collect macos: the default tree's PortGroups, with an https [default] source"
else
    fail "collect macos: the default tree's PortGroups, with an https [default] source" "$(find "$tmp/macos-https/macports")"
fi
mv "$tmp/sources.conf.file" "$tmp/opt/etc/macports/sources.conf"
expect "collect macos: the warning" "$tmp/log" "no package owns"
if [ -f "$out/macports/x264/Portfile" ] && [ -f "$out/macports/x264/files/patch-a.diff" ]; then
    pass "collect macos: the Portfile and files/"
else
    fail "collect macos: the Portfile and files/" "$(find "$out")"
fi
s=0
SOURCE_ARCHIVE_STRICT=1 SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -o "$tmp/macos2" -s "$tmp/mac/SOURCES2.txt" "$tmp/mac/Frameworks" > /dev/null 2>&1 || s=$?
if [ "$s" = 1 ]; then pass "collect macos: SOURCE_ARCHIVE_STRICT=1 fails on an unmapped library"; else fail "collect macos strict: status $s"; fi
if grep -q libNatronOwn "$out/SOURCES-MANIFEST.txt"; then fail "collect macos: Natron's own library listed"; else pass "collect macos: Natron's own libraries need no owner"; fi
SOURCE_ARCHIVE_STRICT=1 SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -o "$tmp/macos3" -s "$tmp/mac/SOURCES3.txt" \
    -x '^(libmystery\.|libpip\.|QtFoo$|libspace\.)' "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 || fail "collect macos -x" "$(cat "$tmp/log")"
expect "collect macos: -x, a library that needs no source" "$tmp/macos3/SOURCES-MANIFEST.txt" "^nosource	.*/libmystery\.dylib$"

# --- collect, Windows: the MSYS2 packages, and Natron's own (their PKGBUILD's sources)
pkgbuild=$root/tools/MINGW-packages/mingw-w64-ffmpeg-gpl2/PKGBUILD
ffver=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; echo "$pkgver-$pkgrel"' _ "$pkgbuild")
ffbase=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; echo "$pkgbase"' _ "$pkgbuild")
fftar=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; s=${source[0]}; echo "${s##*/}"' _ "$pkgbuild")
mkdir -p "$tmp/ucrt64/bin" "$tmp/ucrt64/ffmpeg-gpl2/bin" "$tmp/win/bin" "$tmp/db/mingw-w64-ucrt-x86_64-x264-0.165-1" \
    "$tmp/db/mingw-w64-ucrt-x86_64-natron_ffmpeg-gpl2-$ffver" "$tmp/db/mingw-w64-ucrt-x86_64-cfitsio-1~4.6.2-1"
echo dll > "$tmp/ucrt64/bin/libx264-165.dll"
# (Natron's static ImageMagick, which openfx-arena links: no DLL)
impkgbuild=$root/tools/MINGW-packages/mingw-w64-imagemagick/PKGBUILD
imver=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; echo "$pkgver-$pkgrel"' _ "$impkgbuild")
imbase=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; echo "$pkgbase"' _ "$impkgbuild")
imtar=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; s=${source[0]}; s=${s%%::*}; echo "${s##*/}"' _ "$impkgbuild")
mkdir -p "$tmp/db/mingw-w64-ucrt-x86_64-natron_imagemagick-$imver"
printf '%%BASE%%\n%s\n' "$imbase" > "$tmp/db/mingw-w64-ucrt-x86_64-natron_imagemagick-$imver/desc"
echo dll > "$tmp/ucrt64/ffmpeg-gpl2/bin/avcodec-62.dll"
# a package with an epoch, and a DLL under the prefix that no package owns
echo dll > "$tmp/ucrt64/bin/libcfitsio-10.dll"
echo dll > "$tmp/ucrt64/bin/libpip.dll"
cp "$tmp/ucrt64/bin/libx264-165.dll" "$tmp/ucrt64/ffmpeg-gpl2/bin/avcodec-62.dll" "$tmp/ucrt64/bin/libcfitsio-10.dll" \
    "$tmp/ucrt64/bin/libpip.dll" "$tmp/win/bin/"
printf '%%NAME%%\nmingw-w64-ucrt-x86_64-x264\n\n%%BASE%%\nmingw-w64-x264\n' > "$tmp/db/mingw-w64-ucrt-x86_64-x264-0.165-1/desc"
printf '%%BASE%%\nmingw-w64-cfitsio\n' > "$tmp/db/mingw-w64-ucrt-x86_64-cfitsio-1~4.6.2-1/desc"
printf '%%BASE%%\n%s\n' "$ffbase" > "$tmp/db/mingw-w64-ucrt-x86_64-natron_ffmpeg-gpl2-$ffver/desc"
# (pacman -Qo: one line per owned path, an error for the others, as pacman prints them)
cat > "$tmp/bin/pacman" <<EOF
#!/bin/bash
if [ "\$1" = -Qo ]; then
    shift
    s=0
    for p; do
        case "\$p" in
            $tmp/ucrt64/bin/libx264-165.dll) echo "\$p is owned by mingw-w64-ucrt-x86_64-x264 0.165-1" ;;
            $tmp/ucrt64/ffmpeg-gpl2/bin/avcodec-62.dll) echo "\$p is owned by mingw-w64-ucrt-x86_64-natron_ffmpeg-gpl2 $ffver" ;;
            $tmp/ucrt64/bin/libcfitsio-10.dll) echo "\$p is owned by mingw-w64-ucrt-x86_64-cfitsio 1:4.6.2-1" ;;
            $tmp/ucrt64/bin/libfreetype-6.dll) echo "\$p is owned by mingw-w64-ucrt-x86_64-freetype \$STUB_FREETYPE_VERSION" ;;
            *) echo "error: No package owns \$p" >&2; s=1 ;;
        esac
    done
    exit \$s
fi
case "\$1 \$2" in
    "-Q mingw-w64-ucrt-x86_64-x264") echo "\$2 0.165-1" ;;
    "-Q mingw-w64-ucrt-x86_64-cfitsio") echo "\$2 1:4.6.2-1" ;;
    "-Q mingw-w64-ucrt-x86_64-natron_ffmpeg-gpl2") echo "\$2 $ffver" ;;
    "-Q mingw-w64-ucrt-x86_64-natron_imagemagick") echo "\$2 $imver" ;;
    "-Q mingw-w64-ucrt-x86_64-osmesa") [ -n "\${STUB_OSMESA_VERSION:-}" ] || exit 1; echo "\$2 \$STUB_OSMESA_VERSION" ;;
    "-Q mingw-w64-ucrt-x86_64-freetype") [ -n "\${STUB_FREETYPE_VERSION:-}" ] || exit 1; echo "\$2 \$STUB_FREETYPE_VERSION" ;;
    *) exit 1 ;;
esac
EOF
chmod +x "$tmp/bin/pacman"
out=$tmp/windows
MINGW_PREFIX=$tmp/ucrt64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 SOURCE_ARCHIVE_PACMAN_DB=$tmp/db \
    "$script" collect -p windows -a x86_64 -n "$root" -o "$out" -s "$tmp/win/SOURCES.txt" "$tmp/win/bin" > "$tmp/log" 2>&1 ||
    fail "collect windows" "$(cat "$tmp/log")"
expect "collect windows: an MSYS2 package's source package" "$out/SOURCES-MANIFEST.txt" "^file	MSYS2/mingw-w64-x264-0\.165-1\.src\.tar\.zst	-	https://repo\.msys2\.org/mingw/sources/mingw-w64-x264-0\.165-1\.src\.tar\.zst$"
expect "collect windows: a Natron package's upstream tarball" "$out/SOURCES-MANIFEST.txt" "^file	MSYS2-natron/$ffbase/$fftar	[0-9a-f]{64}	https://"
expect "collect windows: an epoch, as in MSYS2's file names" "$out/SOURCES-MANIFEST.txt" "^file	MSYS2/mingw-w64-cfitsio-1~4\.6\.2-1\.src\.tar\.zst	-	https://repo\.msys2\.org/mingw/sources/mingw-w64-cfitsio-1~4\.6\.2-1\.src\.tar\.zst$"
if [ "$(grep "^unmapped" "$out/SOURCES-MANIFEST.txt")" = "$(printf 'unmapped\t%s' "$tmp/win/bin/libpip.dll")" ]; then
    pass "collect windows: only the DLL that no package owns is unmapped"
else
    fail "collect windows: unmapped" "$(cat "$out/SOURCES-MANIFEST.txt")"
fi
# -l: a package linked statically (natron_imagemagick in Arena.ofx), named without MINGW_PACKAGE_PREFIX
if grep -q "natron_imagemagick" "$out/SOURCES-MANIFEST.txt"; then fail "collect windows: natron_imagemagick without -l"; else pass "collect windows: no static package without -l"; fi
MINGW_PREFIX=$tmp/ucrt64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 SOURCE_ARCHIVE_PACMAN_DB=$tmp/db \
    "$script" collect -p windows -a x86_64 -n "$root" -l natron_imagemagick -o "$tmp/windows-l" -s "$tmp/windows-l.txt" "$tmp/win/bin" > "$tmp/log-l" 2>&1 ||
    fail "collect windows -l" "$(cat "$tmp/log-l")"
expect "collect windows -l: the package linked statically" "$tmp/windows-l/SOURCES-MANIFEST.txt" "^package	mingw-w64-ucrt-x86_64-natron_imagemagick	$imver	$imbase$"
expect "collect windows -l: its upstream tarball" "$tmp/windows-l/SOURCES-MANIFEST.txt" "^file	MSYS2-natron/$imbase/$imtar	[0-9a-f]{64}	https://"
expect "collect windows -l: and the owners of the bundled files" "$tmp/windows-l/SOURCES-MANIFEST.txt" "^package	mingw-w64-ucrt-x86_64-x264	0\.165-1	mingw-w64-x264$"
if MINGW_PREFIX=$tmp/ucrt64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 SOURCE_ARCHIVE_PACMAN_DB=$tmp/db \
    "$script" collect -p windows -a x86_64 -n "$root" -l osmesa -o "$tmp/windows-l2" -s "$tmp/windows-l2.txt" "$tmp/win/bin" > "$tmp/log-l" 2>&1; then
    fail "collect windows -l: a package that isn't installed accepted"
else
    expect "collect windows -l: a package that isn't installed fails" "$tmp/log-l" "collect -l: the package osmesa \(mingw-w64-ucrt-x86_64-osmesa\), linked statically, is not installed"
fi
# -M on Windows without a stamp: osmesa-install at the commit of Natron's osmesa package (its
# PKGBUILD's _commit), the prebuilt archive's
pkgbuild_commit=$(sed -n 's/^_commit=//p' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD")
printf 'Name: osmesa\nVersion: %s\n' "$(osmesa_var OSMESA_VERSION)" > "$tmp/opt-osmesa/osmesa/lib/pkgconfig/osmesa.pc"
osmesa_pkgver=$(sed -n 's/^_osmesa=//p' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD")-$(sed -n 's/^pkgrel=//p' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD")
STUB_OSMESA_VERSION=$osmesa_pkgver MINGW_PREFIX=$tmp/ucrt64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 SOURCE_ARCHIVE_PACMAN_DB=$tmp/db \
    "$script" collect -p windows -a x86_64 -n "$root" -M "$tmp/opt-osmesa/osmesa" -o "$tmp/windows-m" -s "$tmp/windows-m.txt" "$tmp/win/bin" > "$tmp/log-l" 2>&1 ||
    fail "collect windows -M" "$(cat "$tmp/log-l")"
expect "collect windows -M: osmesa-install at the osmesa PKGBUILD's _commit" "$tmp/windows-m/SOURCES-MANIFEST.txt" "^git	osmesa-install	https://github\.com/devernay/osmesa-install	$pkgbuild_commit$"
# (an installed osmesa package of another PKGBUILD, or none: not that commit)
for v in 25.0.7-1 ""; do
    if STUB_OSMESA_VERSION=$v MINGW_PREFIX=$tmp/ucrt64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 SOURCE_ARCHIVE_PACMAN_DB=$tmp/db \
        "$script" collect -p windows -a x86_64 -n "$root" -M "$tmp/opt-osmesa/osmesa" -o "$tmp/windows-m2" -s "$tmp/windows-m2.txt" "$tmp/win/bin" > "$tmp/log-l" 2>&1; then
        fail "collect windows -M: osmesa package ${v:-not installed} accepted"
    else
        expect "collect windows -M: osmesa package ${v:-not installed} fails" "$tmp/log-l" "collect -M: mingw-w64-ucrt-x86_64-osmesa is ${v:-not installed}, its PKGBUILD \(.*\) is $osmesa_pkgver"
    fi
done
# a package of one of Natron's pkgbases (freetype, which MSYS2 has too): MSYS2's own (its packager
# MSYS2's CI, in its current and its pre-2026-05 formats) gets MSYS2's source package, at another
# version or at the -n checkout's; a Natron build (no packager) gets the checkout's PKGBUILD's
# sources at its version, and fails at another
ftpkgbuild=$root/tools/MINGW-packages/mingw-w64-freetype/PKGBUILD
ftver=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; echo "$pkgver-$pkgrel"' _ "$ftpkgbuild")
ftbase=$(MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 bash -c 'source "$1" > /dev/null 2>&1; echo "${pkgbase:-${pkgname[0]}}"' _ "$ftpkgbuild")
ftold=1.0.0-1
msys2_ci='CI (https://github.com/msys2/msys2-autobuild/actions/runs/20000000000/job/50000000000)'
msys2_ci_old='CI (msys2/msys2-autobuild/0123abcd/12345678901)'
mkdir -p "$tmp/win-ft/bin"
echo dll > "$tmp/ucrt64/bin/libfreetype-6.dll"
cp "$tmp/ucrt64/bin/libfreetype-6.dll" "$tmp/win-ft/bin/"
# ft_collect VERSION PACKAGER OUT: collect the bundle with freetype VERSION installed, built by PACKAGER
ft_collect() {
    rm -rf "$tmp/db/mingw-w64-ucrt-x86_64-freetype-"*
    mkdir -p "$tmp/db/mingw-w64-ucrt-x86_64-freetype-$1"
    printf '%%BASE%%\n%s\n\n%%PACKAGER%%\n%s\n' "$ftbase" "$2" > "$tmp/db/mingw-w64-ucrt-x86_64-freetype-$1/desc"
    STUB_FREETYPE_VERSION=$1 MINGW_PREFIX=$tmp/ucrt64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 SOURCE_ARCHIVE_PACMAN_DB=$tmp/db \
        "$script" collect -p windows -a x86_64 -n "$root" -o "$3" -s "$3.txt" "$tmp/win-ft/bin" > "$tmp/log-ft" 2>&1
}
ft_collect "$ftver" "Unknown Packager" "$tmp/windows-ft1" || fail "collect windows: Natron's freetype" "$(cat "$tmp/log-ft")"
expect "collect windows: Natron's freetype, at the checkout's version, from its PKGBUILD" "$tmp/windows-ft1/SOURCES-MANIFEST.txt" "^file	MSYS2-natron/$ftbase/"
i=2
for v in "$ftold" "$ftver"; do
    for packager in "$msys2_ci" "$msys2_ci_old"; do
        out=$tmp/windows-ft$i; i=$((i + 1))
        ft_collect "$v" "$packager" "$out" || fail "collect windows: MSYS2's freetype $v, $packager" "$(cat "$tmp/log-ft")"
        expect "collect windows: MSYS2's freetype $v ($packager), from MSYS2's source package" "$out/SOURCES-MANIFEST.txt" "^file	MSYS2/$ftbase-$v\.src\.tar\.zst	-	"
        if grep -q "MSYS2-natron/$ftbase/" "$out/SOURCES-MANIFEST.txt"; then fail "collect windows: MSYS2's freetype $v ($packager) with Natron's sources"; fi
    done
done
s=0; ft_collect "$ftold" "Unknown Packager" "$tmp/windows-ft9" || s=$?
if [ "$s" = 1 ] && grep -q "mingw-w64-ucrt-x86_64-freetype $ftold (packager: Unknown Packager) is not MSYS2's, and .*/tools/MINGW-packages builds $ftbase $ftver: give -n" "$tmp/log-ft"; then
    pass "collect windows: a Natron package at another version than the checkout's fails"
else
    fail "collect windows: a Natron package of another checkout: status $s" "$(cat "$tmp/log-ft")"
fi
rm -rf "$tmp/db/mingw-w64-ucrt-x86_64-freetype-"* "$tmp/ucrt64/bin/libfreetype-6.dll"
if "$script" collect -p linux -a x86_64 -n "$root" -l ImageMagick7 -o "$tmp/linux-l" -s "$tmp/linux-l.txt" > "$tmp/log" 2>&1; then
    fail "collect -l: accepted on Linux"
else
    expect "collect -l: refused on Linux" "$tmp/log" "collect -l: is for the ports and packages of a macOS or Windows package or bundle"
fi

# --- collect -S: the SDK archives (every active port; every Natron MSYS2 package)
out=$tmp/macos-sdk
"$script" collect -S -p macos -a arm64 -n "$root" -o "$out" -s "$out/SOURCES.txt" > "$tmp/log" 2>&1 || fail "collect -S macos" "$(cat "$tmp/log")"
expect "collect -S macos: every active port" "$out/SOURCES-MANIFEST.txt" "^port	x264	"
expect "collect -S macos: the SDK's platform" "$out/SOURCES-MANIFEST.txt" "^platform	macos-sdk-arm64$"
expect "collect -S macos: SOURCES.txt says \"archive\"" "$out/SOURCES.txt" "^ +archive, as the build wrote it\)"
expect "collect -S macos: SOURCES.txt says \"every port\"" "$out/SOURCES.txt" "and patches of every port$"
# the qt6 SDK of the same commit: a platform of its own, so that its SOURCES-MANIFEST-<platform>.txt
# and sources archive in Natron-<commit>/ don't replace the qt5 SDK's
SDK_FLAVOUR=qt6 "$script" collect -S -p macos -a arm64 -n "$root" -o "$tmp/macos-qt6-sdk" -s "$tmp/macos-qt6-sdk/SOURCES.txt" > "$tmp/log" 2>&1 ||
    fail "collect -S macos qt6" "$(cat "$tmp/log")"
expect "collect -S macos qt6: the qt6 SDK's platform" "$tmp/macos-qt6-sdk/SOURCES-MANIFEST.txt" "^platform	macos-qt6-sdk-arm64$"
expect "collect -S macos qt6: SOURCES.txt names the qt6 SDK's manifest" "$tmp/macos-qt6-sdk/SOURCES.txt" "SOURCES-MANIFEST-macos-qt6-sdk-arm64\.txt"
s=0; SDK_FLAVOUR=qt7 "$script" collect -S -p macos -a arm64 -n "$root" -o "$tmp/macos-qt7-sdk" -s "$tmp/qt7.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "SDK_FLAVOUR is qt5 or qt6, not qt7" "$tmp/log"; then pass "collect: an unknown SDK_FLAVOUR is refused"; else fail "collect SDK_FLAVOUR=qt7: status $s" "$(cat "$tmp/log")"; fi
expect "collect macos: a package's SOURCES.txt says \"every bundled library\"" "$tmp/mac/SOURCES.txt" "and patches of every bundled library$"
expect "collect -S macos: a version with a \"-\", a default variant negated" "$out/SOURCES-MANIFEST.txt" "^file	MacPorts/ImageMagick7/ImageMagick-7\.1\.2-37\.tar\.xz	c90991757eaff744e6a03be56a6ecbce5d72447f009b1e2e742edaabfab4137f	https://github\.com/ImageMagick-7\.1\.2-37\.tar\.xz	10368160$"
sed 's/"-q variants ImageMagick7")/"-q variants none")/' "$tmp/bin/port" > "$tmp/port-conflict"
mkdir -p "$tmp/bin-conflict"
install -m 755 "$tmp/port-conflict" "$tmp/bin-conflict/port"
s=0; PATH="$tmp/bin-conflict:$PATH" "$script" collect -S -p macos -a arm64 -n "$root" -o "$tmp/macos-sdk-x" -s "$tmp/x.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "port distfiles ImageMagick7 .* failed" "$tmp/log" && grep -q "conflicts with x11" "$tmp/log"; then
    pass "collect -S macos: a port distfiles failure fails, with its error"
else
    fail "collect -S macos: port distfiles failure: status $s" "$(cat "$tmp/log")"
fi
# the ports tree's Portfile of another version than the installed one, a port that no tree has
sed "s/printf '7.1.2-37/printf '7.1.2-38/" "$tmp/bin/port" > "$tmp/bin-conflict/port"
s=0; PATH="$tmp/bin-conflict:$PATH" "$script" collect -S -p macos -a arm64 -n "$root" -o "$tmp/macos-sdk-v" -s "$tmp/v.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "ImageMagick7 7.1.2-37_0 is installed, but its Portfile (.*) is 7.1.2-38_0" "$tmp/log"; then
    pass "collect -S macos: a Portfile of another version than the installed one fails"
else
    fail "collect -S macos: Portfile version: status $s" "$(cat "$tmp/log")"
fi
sed 's/"dir ImageMagick7 ") echo .*/"dir ImageMagick7 ") exit 1 ;;/' "$tmp/bin/port" > "$tmp/bin-conflict/port"
s=0; PATH="$tmp/bin-conflict:$PATH" "$script" collect -S -p macos -a arm64 -n "$root" -o "$tmp/macos-sdk-d" -s "$tmp/d.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "port dir ImageMagick7 failed" "$tmp/log"; then
    pass "collect -S macos: a port that no ports tree has fails"
else
    fail "collect -S macos: port dir: status $s" "$(cat "$tmp/log")"
fi
# -P: an update kept ImageMagick7 at its installed version (the tree has 7.1.2-38), or no tree has
# it any more: its Portfile, files/, PortGroups and distfiles come from the earlier SDK's sources
prev=$tmp/prev-sources
mkdir -p "$prev/macports/ImageMagick7/files" "$prev/macports/_resources/port1.0/group"
printf 'PortGroup old 1.0\n' > "$prev/macports/ImageMagick7/Portfile"
echo patch > "$prev/macports/ImageMagick7/files/patch-old.diff"
echo 'proc old {} {}' > "$prev/macports/_resources/port1.0/group/old-1.0.tcl"
printf '%s\n' "# prev" "$(printf 'port\tImageMagick7\t7.1.2-37_0+natron')" \
    "$(printf 'file\tMacPorts/ImageMagick7/ImageMagick-7.1.2-37.tar.xz\tc909\thttps://old.example/IM.tar.xz\t10')" \
    "$(printf 'port\tx264\t0.165.3222_0+natron')" "$(printf 'portstree\t/old/ports\tabc')" > "$prev/SOURCES-MANIFEST.txt"
sed "s/printf '7.1.2-37/printf '7.1.2-38/" "$tmp/bin/port" > "$tmp/bin-conflict/port"
s=0; PATH="$tmp/bin-conflict:$PATH" "$script" collect -S -P "$prev" -p macos -a arm64 -n "$root" -o "$tmp/macos-sdk-p" -s "$tmp/p.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -qxF "$(printf 'file\tMacPorts/ImageMagick7/ImageMagick-7.1.2-37.tar.xz\tc909\thttps://old.example/IM.tar.xz\t10')" "$tmp/macos-sdk-p/SOURCES-MANIFEST.txt" &&
    [ -f "$tmp/macos-sdk-p/macports/ImageMagick7/files/patch-old.diff" ] && [ -f "$tmp/macos-sdk-p/macports/_resources/port1.0/group/old-1.0.tcl" ] &&
    grep -q "^portstree	/old/ports	abc$" "$tmp/macos-sdk-p/SOURCES-MANIFEST.txt" && grep -q "^port	x264	" "$tmp/macos-sdk-p/SOURCES-MANIFEST.txt"; then
    pass "collect -S -P macos: an outdated port's Portfile, files/, PortGroups and distfiles from the earlier SDK"
else
    fail "collect -S -P macos: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/macos-sdk-p/SOURCES-MANIFEST.txt" 2> /dev/null)"
fi
sed 's/"dir ImageMagick7 ") echo .*/"dir ImageMagick7 ") exit 1 ;;/' "$tmp/bin/port" > "$tmp/bin-conflict/port"
s=0; PATH="$tmp/bin-conflict:$PATH" "$script" collect -S -P "$prev" -p macos -a arm64 -n "$root" -o "$tmp/macos-sdk-p2" -s "$tmp/p2.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ -f "$tmp/macos-sdk-p2/macports/ImageMagick7/Portfile" ]; then
    pass "collect -S -P macos: a port that no ports tree has any more, from the earlier SDK"
else
    fail "collect -S -P macos: no tree: status $s" "$(cat "$tmp/log")"
fi
sed "s/printf '7.1.2-37/printf '7.1.2-38/" "$tmp/bin/port" > "$tmp/bin-conflict/port"
sed -i.bak 's/7\.1\.2-37_0+natron/7.1.2-36_0+natron/' "$prev/SOURCES-MANIFEST.txt"
s=0; PATH="$tmp/bin-conflict:$PATH" "$script" collect -S -P "$prev" -p macos -a arm64 -n "$root" -o "$tmp/macos-sdk-p3" -s "$tmp/p3.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "does not list ImageMagick7 7.1.2-37_0+natron" "$tmp/log"; then
    pass "collect -S -P macos: the earlier SDK has another version: fails"
else
    fail "collect -S -P macos: other version: status $s" "$(cat "$tmp/log")"
fi
# -P without -S: a package (or a plug-in bundle) with the sources of the SDK it is built with. A
# port that the ports tree has at another version (ImageMagick7, linked statically: -l) comes from
# the SDK's sources, the others (x264) from the tree; the manifest names the SDK
sdksrc=$tmp/sdk-sources
rm -rf "$sdksrc"; cp -pR "$prev" "$sdksrc"
sed -i.bak 's/7\.1\.2-36_0+natron/7.1.2-37_0+natron/' "$sdksrc/SOURCES-MANIFEST.txt"
printf '%s\n' "$(printf 'id\tNatron-%s' "$commit")" "$(printf 'platform\tmacos-sdk-arm64')" >> "$sdksrc/SOURCES-MANIFEST.txt"
sed "s/printf '7.1.2-37/printf '7.1.2-38/" "$tmp/bin/port" > "$tmp/bin-conflict/port"
s=0; PATH="$tmp/bin-conflict:$PATH" SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -P "$sdksrc" -p macos -a arm64 -n "$root" -l ImageMagick7 \
    -o "$tmp/macos-p4" -s "$tmp/p4.txt" "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 || s=$?
m=$tmp/macos-p4/SOURCES-MANIFEST.txt
if [ "$s" = 0 ] && grep -qxF "$(printf 'file\tMacPorts/ImageMagick7/ImageMagick-7.1.2-37.tar.xz\tc909\thttps://old.example/IM.tar.xz\t10')" "$m" &&
    [ -f "$tmp/macos-p4/macports/ImageMagick7/files/patch-old.diff" ] && [ -f "$tmp/macos-p4/macports/_resources/port1.0/group/old-1.0.tcl" ] &&
    grep -q "^file	MacPorts/x264/x264-1\.tar\.bz2	6eeb" "$m" && grep -q "^platform	macos-arm64$" "$m" &&
    grep -qxF "$(printf 'sdk\tNatron-%s\tmacos-sdk-arm64' "$commit")" "$m"; then
    pass "collect -P macos: a package's port that the tree has at another version, from its SDK's sources; the SDK named"
else
    fail "collect -P macos (package): status $s" "$(cat "$tmp/log")" "$(cat "$m" 2> /dev/null)"
fi
# (without -P, the same package fails: the namesake that the SDK left at its version)
s=0; PATH="$tmp/bin-conflict:$PATH" SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -l ImageMagick7 \
    -o "$tmp/macos-p5" -s "$tmp/p5.txt" "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "ImageMagick7 7.1.2-37_0 is installed, but its Portfile (.*) is 7.1.2-38_0: upgrade" "$tmp/log"; then
    pass "collect macos without -P: a package's port at another version than the tree's fails"
else
    fail "collect macos without -P: status $s" "$(cat "$tmp/log")"
fi
# (the sources of another architecture's SDK, or of a package, not an SDK: refused)
for plat in macos-sdk-x86_64 macos-arm64; do
    sed "s/^platform	.*/platform	$plat/" "$sdksrc/SOURCES-MANIFEST.txt" > "$tmp/sdk-other.txt"
    rm -rf "$tmp/sdk-other"; cp -pR "$sdksrc" "$tmp/sdk-other"; mv "$tmp/sdk-other.txt" "$tmp/sdk-other/SOURCES-MANIFEST.txt"
    s=0; SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -P "$tmp/sdk-other" -p macos -a arm64 -n "$root" -o "$tmp/macos-p6" -s "$tmp/p6.txt" "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 || s=$?
    if [ "$s" = 1 ] && grep -q "collect -P: .* is not the macos-sdk-arm64 or macos-qt6-sdk-arm64 SDK's (collect -S): $plat$" "$tmp/log"; then
        pass "collect -P macos: the sources of a $plat manifest are refused"
    else
        fail "collect -P macos: $plat accepted: status $s" "$(cat "$tmp/log")"
    fi
done
# (the qt6 SDK's sources: accepted)
sed 's/^platform	.*/platform	macos-qt6-sdk-arm64/' "$sdksrc/SOURCES-MANIFEST.txt" > "$tmp/sdk-other/SOURCES-MANIFEST.txt"
s=0; SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -P "$tmp/sdk-other" -p macos -a arm64 -n "$root" -o "$tmp/macos-p7" -s "$tmp/p7.txt" "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -qxF "$(printf 'sdk\tNatron-%s\tmacos-qt6-sdk-arm64' "$commit")" "$tmp/macos-p7/SOURCES-MANIFEST.txt"; then
    pass "collect -P macos: the qt6 SDK's sources, named in the sdk line"
else
    fail "collect -P macos qt6: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/macos-p7/SOURCES-MANIFEST.txt" 2> /dev/null)"
fi
s=0; "$script" collect -P "$sdksrc" -p linux -a x86_64 -n "$root" -o "$tmp/linux-p" -s "$tmp/linux-p.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "collect: -P is for macOS" "$tmp/log"; then pass "collect -P on Linux fails"; else fail "collect -P linux: status $s" "$(cat "$tmp/log")"; fi
s=0; "$script" collect -N -P "$sdksrc" -p macos -a arm64 -n "$root" -o "$tmp/macos-pn" -s "$tmp/pn.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "collect: -P is for macOS, with the sources of an SDK" "$tmp/log"; then pass "collect -P -N fails"; else fail "collect -P -N: status $s" "$(cat "$tmp/log")"; fi
# -c: a copy of Natron's tools/ without git (the tart VM)
mkdir -p "$tmp/nogit"
"$script" collect -S -p macos -a arm64 -n "$tmp/nogit" -c "$commit" -o "$tmp/macos-sdk-c" -s "$tmp/macos-sdk-c/SOURCES.txt" > "$tmp/log" 2>&1 ||
    fail "collect -S -c macos" "$(cat "$tmp/log")"
expect "collect -c: the commit given" "$tmp/macos-sdk-c/SOURCES-MANIFEST.txt" "^commit	$commit$"
s=0; "$script" collect -S -p macos -a arm64 -n "$tmp/nogit" -c 1234567 -o "$tmp/macos-sdk-c2" -s "$tmp/c2.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "not a full commit sha" "$tmp/log"; then pass "collect -c: a short sha is refused"; else fail "collect -c short: status $s" "$(cat "$tmp/log")"; fi
out=$tmp/windows-sdk
rm -f "$tmp/bin/pacman"
MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$root" -o "$out" -s "$tmp/wsdk-SOURCES.txt" > "$tmp/log" 2>&1 ||
    fail "collect -S windows" "$(cat "$tmp/log")"
expect "collect -S windows: Natron's packages, without pacman" "$out/SOURCES-MANIFEST.txt" "^file	MSYS2-natron/$ffbase/$fftar	[0-9a-f]{64}	https://"
if grep -q "^file	MSYS2/" "$out/SOURCES-MANIFEST.txt"; then fail "collect -S windows: an MSYS2 package"; else pass "collect -S windows: no MSYS2 package"; fi
expect "collect -S windows: SOURCES.txt is an SDK archive's" "$tmp/wsdk-SOURCES.txt" "^Natron's windows-sdk-x86_64 build SDK, commit $commit:$"
# (the releases page of the test-build paragraph aside)
# (grep -q on a pipe: under pipefail, an early match could kill the first grep, and take the
# pipeline's failure for no match)
if grep -q -e natron-sources -e "/releases" < <(grep -v '^(https://github\.com/NatronGitHub/Natron/releases)$' "$tmp/wsdk-SOURCES.txt"); then fail "collect -S: an SDK's source on GitHub, which no job uploads"; else pass "collect -S: SourceForge only"; fi
expect "collect -S windows: a git source's commit" "$out/SOURCES-MANIFEST.txt" "^git	seexpr	https://github\.com/wdas/SeExpr	[0-9a-f]{7,40}$"
# in an MSYS2 environment, only its packages (mingw_arch): qt5-base is CLANGARM64's only
for env in UCRT64 CLANGARM64; do
    MSYSTEM=$env MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$root" -o "$tmp/wsdk-$env" -s "$tmp/wsdk-$env.txt" > "$tmp/log" 2>&1 ||
        fail "collect -S windows $env" "$(cat "$tmp/log")"
done
# the osmesa package is osmesa-install's prebuilt archive: also the sources it was built from, those
# of osmesa.sh at its PKGBUILD's _commit, without -M (nothing installed)
for env in UCRT64 CLANGARM64; do
    m=$tmp/wsdk-$env/SOURCES-MANIFEST.txt
    expect "collect -S windows $env: the osmesa package's archive" "$m" "^file	MSYS2-natron/mingw-w64-osmesa-install/osmesa-install-osmesa-mesa-.*\.tar\.xz	[0-9a-f]{64}	https://github\.com/devernay/osmesa-install/releases/"
    expect "collect -S windows $env: Mesa's tarball" "$m" "^file	$(osmesa_var OSMESA_TAR)	$(osmesa_var OSMESA_SHA256)	https://"
    expect "collect -S windows $env: GLU's tarball" "$m" "^file	$(osmesa_var OSMESA_GLU_TAR)	$(osmesa_var OSMESA_GLU_SHA256)	https://"
    expect "collect -S windows $env: LLVM's tarball" "$m" "^file	$(osmesa_var OSMESA_LLVM_TAR)	$(osmesa_var OSMESA_LLVM_SHA256)	https://"
    expect "collect -S windows $env: osmesa-install at the PKGBUILD's _commit" "$m" "^git	osmesa-install	https://github\.com/devernay/osmesa-install	$pkgbuild_commit$"
done
# (a PKGBUILD of another Mesa than osmesa.sh's: the archive was not built from those sources)
mkdir -p "$tmp/wnatron/tools/MINGW-packages/mingw-w64-osmesa" "$tmp/wnatron/tools/jenkins/include/scripts/pkg"
cp "$osmesa_pins" "$tmp/wnatron/tools/jenkins/include/scripts/pkg/"
sed 's/^_osmesa=.*/_osmesa=18.3.6/' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD" > "$tmp/wnatron/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD"
if MSYSTEM=UCRT64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$tmp/wnatron" -c "$commit" -o "$tmp/wsdk-m" -s "$tmp/wsdk-m.txt" > "$tmp/log-l" 2>&1; then
    fail "collect -S windows: an osmesa PKGBUILD of another Mesa accepted"
else
    expect "collect -S windows: an osmesa PKGBUILD of another Mesa fails" "$tmp/log-l" "mingw-w64-osmesa/PKGBUILD has Mesa 18\.3\.6, osmesa\.sh pins $(osmesa_var OSMESA_VERSION)"
fi
# (the PKGBUILD's _commit, not osmesa.sh's, and none fails)
sed 's/^_commit=.*/_commit=0123456789abcdef0123456789abcdef01234567/' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD" > "$tmp/wnatron/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD"
MSYSTEM=UCRT64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$tmp/wnatron" -c "$commit" -o "$tmp/wsdk-c" -s "$tmp/wsdk-c.txt" > "$tmp/log-l" 2>&1 ||
    fail "collect -S windows: another osmesa _commit" "$(cat "$tmp/log-l")"
expect "collect -S windows: osmesa-install at the PKGBUILD's own _commit" "$tmp/wsdk-c/SOURCES-MANIFEST.txt" "^git	osmesa-install	https://github\.com/devernay/osmesa-install	0123456789abcdef0123456789abcdef01234567$"
sed '/^_commit=/d' "$root/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD" > "$tmp/wnatron/tools/MINGW-packages/mingw-w64-osmesa/PKGBUILD"
if MSYSTEM=UCRT64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$tmp/wnatron" -c "$commit" -o "$tmp/wsdk-c2" -s "$tmp/wsdk-c2.txt" > "$tmp/log-l" 2>&1; then
    fail "collect -S windows: an osmesa PKGBUILD without _commit accepted"
else
    expect "collect -S windows: an osmesa PKGBUILD without _commit fails" "$tmp/log-l" "collect -S: no _commit in .*mingw-w64-osmesa/PKGBUILD"
fi
expect "collect -S windows CLANGARM64: a git source without a name, at its commit" "$tmp/wsdk-CLANGARM64/SOURCES-MANIFEST.txt" "^git	qtbase	https://invent\.kde\.org/qt/qt/qtbase	[0-9a-f]{40}$"
if grep -q "qtbase" "$tmp/wsdk-UCRT64/SOURCES-MANIFEST.txt"; then fail "collect -S windows UCRT64: CLANGARM64's qt5-base listed"; else pass "collect -S windows UCRT64: only its packages"; fi
# Windows has one package repository for both flavours: one name
SDK_FLAVOUR=qt6 MSYSTEM=UCRT64 MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$root" -o "$tmp/wsdk-qt6" -s "$tmp/wsdk-qt6.txt" > "$tmp/log" 2>&1 ||
    fail "collect -S windows qt6" "$(cat "$tmp/log")"
expect "collect -S windows qt6: the one package repository's platform" "$tmp/wsdk-qt6/SOURCES-MANIFEST.txt" "^platform	windows-sdk-x86_64$"

# --- collect -i: a plug-in repository's own bundle (openfx-io, ...)
pc=0123456789abcdef0123456789abcdef01234567
sc0=89abcdef0123456789abcdef0123456789abcdef
# -K: the sources of the Linux SDK archive it was built with (collect -S's output, extracted)
mkdir -p "$tmp/sdk-src"
printf 'id\tNatron-%s\ncommit\t%s\nplatform\tlinux-sdk-x86_64\nversion\t\n' "$sc0" "$sc0" > "$tmp/sdk-src/SOURCES-MANIFEST.txt"
printf 'file\tffmpeg-8.0.tar.xz\t%s\thttps://ffmpeg.org/releases/ffmpeg-8.0.tar.xz\n' "$(printf '%064d' 1)" >> "$tmp/sdk-src/SOURCES-MANIFEST.txt"
printf 'git\tosmesa-install\thttps://github.com/devernay/osmesa-install\t%s\n' "$sc0" >> "$tmp/sdk-src/SOURCES-MANIFEST.txt"
out=$tmp/plugin-linux
"$script" collect -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -K "$tmp/sdk-src" -o "$out" -s "$tmp/plugin-linux.SOURCES.txt" > "$tmp/log" 2>&1 ||
    fail "collect -i -K linux" "$(cat "$tmp/log")"
expect "collect -i: the plug-in's folder" "$out/SOURCES-MANIFEST.txt" "^id	openfx-io-$pc$"
expect "collect -i: the plug-in's commit" "$out/SOURCES-MANIFEST.txt" "^commit	$pc$"
expect "collect -i: Natron's tree at its commit" "$out/SOURCES-MANIFEST.txt" "^git	Natron	.*	$commit$"
expect "collect -K: Natron's tree at the SDK's commit" "$out/SOURCES-MANIFEST.txt" "^git	Natron	.*	$sc0$"
expect "collect -K: the SDK" "$out/SOURCES-MANIFEST.txt" "^sdk	Natron-$sc0	linux-sdk-x86_64$"
expect "collect -K: the SDK's tarballs" "$out/SOURCES-MANIFEST.txt" "^file	ffmpeg-8\.0\.tar\.xz	0{63}1	https://"
expect "collect -K: the SDK's git sources" "$out/SOURCES-MANIFEST.txt" "^git	osmesa-install	https://github\.com/devernay/osmesa-install	$sc0$"
if [ "$(grep -c '^file' "$out/SOURCES-MANIFEST.txt")" = 1 ]; then pass "collect -K: no listing of NATRON_SRC's SDK"; else fail "collect -K: other files" "$(cat "$out/SOURCES-MANIFEST.txt")"; fi
# -K: a qt6 SDK archive's sources
mkdir -p "$tmp/sdk-src-qt6"
sed 's/^platform	linux-sdk-x86_64$/platform	linux-qt6-sdk-x86_64/' "$tmp/sdk-src/SOURCES-MANIFEST.txt" > "$tmp/sdk-src-qt6/SOURCES-MANIFEST.txt"
"$script" collect -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -K "$tmp/sdk-src-qt6" -o "$tmp/plugin-linux-qt6" -s "$tmp/plugin-linux-qt6.SOURCES.txt" > "$tmp/log" 2>&1 ||
    fail "collect -i -K linux qt6" "$(cat "$tmp/log")"
expect "collect -K: a qt6 SDK" "$tmp/plugin-linux-qt6/SOURCES-MANIFEST.txt" "^sdk	Natron-$sc0	linux-qt6-sdk-x86_64$"
expect "collect -i: SOURCES.txt names the plug-in's bundle" "$tmp/plugin-linux.SOURCES.txt" "^openfx-io \(development build\), commit $pc, linux-x86_64 bundle:$"
expect "collect -i: SOURCES.txt points to the plug-in's folder" "$tmp/plugin-linux.SOURCES.txt" "^  https://sourceforge\.net/projects/natron/files/Third_Party/Sources/openfx-io-$pc/$"
expect "collect -i: the plug-in's source archive" "$tmp/plugin-linux.SOURCES.txt" "^      openfx-io at this commit, with its submodules and build scripts$"
expect "collect -i: Natron's build scripts" "$tmp/plugin-linux.SOURCES.txt" "^source Natron\.$"
expect "collect -i: Natron's canonical URL" "$out/SOURCES-MANIFEST.txt" "^git	Natron	https://github\.com/NatronGitHub/Natron	$commit$"
# GitHub first (the plug-in repository's own releases, which its job uploads with the bundle), then
# SourceForge
f=$tmp/plugin-linux.SOURCES.txt
expect "collect -i: SOURCES.txt names GitHub, SourceForge and the distributions" "$f" "^bundle is available, at no charge, from GitHub and from SourceForge, and a$"
expect "collect -i: the plug-in repository's natron-sources release" "$f" "^  https://github\.com/NatronGitHub/openfx-io/releases/tag/natron-sources$"
expect "collect -i: the manifest's asset name" "$f" "^  openfx-io-$pc-SOURCES-MANIFEST-linux-x86_64\.txt$"
expect "collect -i: Natron's mirrors for the upstream files" "$f" "^and on the releases natron-sources-upstream-1, -2, \.\.\. of$"
expect "collect -i: the manifest's name on SourceForge" "$f" "^\(the last one named SOURCES-MANIFEST-linux-x86_64\.txt there\)\.$"
expect "collect -i: a distribution's source packages at their URLs" "$f" "^there\. A source package of a Linux distribution \(Ubuntu, Debian\), and an$"
gl=$(grep -n "^  https://github\.com/NatronGitHub/openfx-io/releases/tag/natron-sources$" "$f" | cut -d: -f1)
sl=$(grep -n "^  https://sourceforge\.net/projects/natron/files/Third_Party/Sources/openfx-io-$pc/$" "$f" | cut -d: -f1)
if [ -n "$gl" ] && [ -n "$sl" ] && [ "$gl" -lt "$sl" ]; then pass "collect -i: GitHub first, SourceForge second"; else fail "collect -i: the order of the copies" "$(cat "$f")"; fi
if grep -q -e "NatronGitHub/openfx-io/releases/tag/natron-sources-upstream" -e "openfx-io/releases, each" -e "sources-vX" "$f"; then fail "collect -i: the plug-in repository's upstream releases named" "$(cat "$f")"; else pass "collect -i: no upstream release of the plug-in repository"; fi
# (a plug-in bundle: its own repository's workflows; an SDK archive: also published as the Linux
# SDK image, which is no test build)
if [ -s "$tmp/plugin-linux.SOURCES.txt" ] && ! grep -q "test build" "$tmp/plugin-linux.SOURCES.txt"; then pass "collect -i: no test-build paragraph"; else fail "collect -i: a test-build paragraph"; fi
expect "collect -S: an unpublished SDK archive is a test build" "$tmp/wsdk-SOURCES.txt" "^If this archive is not an asset of a release of NatronGitHub/Natron$"
expect "collect -S: but not the Linux SDK image" "$tmp/wsdk-SOURCES.txt" "^nor the Linux SDK image ghcr\.io/natrongithub/natron-sdk-rockylinux9,$"
expect "collect -S: its other sources" "$tmp/wsdk-SOURCES.txt" "^with its submodules, and the other sources \(the upstream archives\)$"
if grep -q "SourceForge" "$tmp/wsdk-SOURCES.txt" && [ "$(grep -c 'sourceforge\.net/.*/Natron-[0-9a-f]*/' "$tmp/wsdk-SOURCES.txt")" = 1 ]; then
    pass "collect -S: one SourceForge folder (build.sh's label reads it)"
else
    fail "collect -S: the SourceForge folder" "$(cat "$tmp/wsdk-SOURCES.txt")"
fi
expect "collect -i: questions to the plug-in's repository" "$tmp/plugin-linux.SOURCES.txt" "Questions: https://github\.com/NatronGitHub/openfx-io/issues$"
SOURCE_ARCHIVE_VERSION=2.6.0 "$script" collect -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -K "$tmp/sdk-src" -o "$tmp/plugin-v" -s "$tmp/plugin-v.txt" > /dev/null 2>&1 ||
    fail "collect -i SOURCE_ARCHIVE_VERSION"
expect "collect -i: SOURCE_ARCHIVE_VERSION" "$tmp/plugin-v.txt" "^openfx-io 2\.6\.0, commit $pc, linux-x86_64 bundle:$"
if grep -q -e " bundle:$" -e "this bundle" -e "git/Natron-" "$tmp/linux-SOURCES.txt"; then fail "collect: Natron's SOURCES.txt says bundle"; else pass "collect: Natron's own SOURCES.txt unchanged"; fi
# -i with the macOS mapping
SOURCE_ARCHIVE_MACPORTS_PREFIX=$tmp/opt "$script" collect -p macos -a arm64 -n "$root" -i "openfx-arena-$pc" -o "$tmp/plugin-macos" -s "$tmp/plugin-macos.txt" \
    -x '^(libmystery\.|libpip\.|QtFoo$|libspace\.)' "$tmp/mac/Frameworks" > "$tmp/log" 2>&1 || fail "collect -i macos" "$(cat "$tmp/log")"
expect "collect -i macos: the ports of the bundled libraries" "$tmp/plugin-macos/SOURCES-MANIFEST.txt" "^port	x264	0\.165\.3222_0\+natron$"
# -N: no SDK (MSVC); every bundled library is unmapped unless -x matches it; -f: downloaded sources
mkdir -p "$tmp/msvc/Win64"
echo dll > "$tmp/msvc/Win64/vcomp140.dll"; echo dll > "$tmp/msvc/Win64/libfoo.dll"; echo dll > "$tmp/msvc/Win64/LIBBAR.DLL"
# (an executable plug-in binary, as on Linux and macOS: not a library)
echo ofx > "$tmp/msvc/Win64/GMIC.ofx"; chmod +x "$tmp/msvc/Win64/GMIC.ofx"
# (the last line without a final newline; URLs separated by spaces; a size)
# (files of plugin_upstream, by their path and sha256)
gsha=75edac80b2ea682612fb59f746f27a699e63ea478a0ab4cc35548922508a53cc
pp=pocketfft/2b80f5e8f323e5c5f5aa8f4f579265d9c364728d/pocketfft_hdronly.h psha=c24d4e4ad1bc3a4b58fe658b90f3675588d5cb73787fb728e439fa1135c1fe5d
printf '# the G'"'"'MIC release\ngmic_4.1.1.tar.gz\t%s\thttps://gmic.eu/files/source/gmic_4.1.1.tar.gz https://distfiles.example/gmic_4.1.1.tar.gz\n\n%s\t%s\thttps://raw.example/p.h\t123' "$gsha" "$pp" "$psha" > "$tmp/extra.txt"
out=$tmp/plugin-msvc
"$script" collect -N -p windows -a x86_64 -n "$root" -i "openfx-gmic-$pc" -f "$tmp/extra.txt" -x '^vcomp140\.dll$' -o "$out" -s "$tmp/plugin-msvc.txt" "$tmp/msvc" > "$tmp/log" 2>&1 ||
    fail "collect -N" "$(cat "$tmp/log")"
expect "collect -N: a library unmapped" "$out/SOURCES-MANIFEST.txt" "^unmapped	$tmp/msvc/Win64/libfoo\.dll$"
expect "collect -N: a library in capitals unmapped" "$out/SOURCES-MANIFEST.txt" "^unmapped	$tmp/msvc/Win64/LIBBAR\.DLL$"
expect "collect -N: SOURCES.txt, Natron built none of its libraries" "$tmp/plugin-msvc.txt" "^The scripts of Natron that it was bundled with are the git source Natron\.$"
if [ -e "$out/.owned" ] || [ "$(ls -A "$out" | sort | tr '\n' ' ')" != "SOURCES-MANIFEST.txt SOURCES.txt " ]; then fail "collect -N: other files in the sources" "$(ls -A "$out")"; else pass "collect -N: only the manifest and SOURCES.txt in the sources"; fi
expect "collect -N: -x, a library that needs no source" "$out/SOURCES-MANIFEST.txt" "^nosource	$tmp/msvc/Win64/vcomp140\.dll$"
expect "collect -f: a tarball, two URLs" "$out/SOURCES-MANIFEST.txt" "^file	gmic_4\.1\.1\.tar\.gz	$gsha	https://gmic\.eu/files/source/gmic_4\.1\.1\.tar\.gz https://distfiles\.example/gmic_4\.1\.1\.tar\.gz$"
expect "collect -f: a file in a folder, with its size, on a last line without a newline" "$out/SOURCES-MANIFEST.txt" "^file	$pp	$psha	https://raw\.example/p\.h	123$"
printf 'ffmpeg_7.0.orig.tar.xz\t%s\thttp://archive.ubuntu.com/ubuntu/pool/universe/f/ffmpeg/ffmpeg_7.0.orig.tar.xz https://launchpad.net/ubuntu/+archive/primary/+sourcefiles/ffmpeg/7.0/ffmpeg_7.0.orig.tar.xz\n' "$(printf '%064d' 7)" > "$tmp/deb.txt"
"$script" collect -N -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -f "$tmp/deb.txt" -o "$tmp/plugin-deb" -s "$tmp/plugin-deb.txt" > "$tmp/log" 2>&1 ||
    fail "collect -i: a distribution's source package" "$(cat "$tmp/log")"
expect "collect -i: a distribution's source package, not on Natron's mirrors" "$tmp/plugin-deb/SOURCES-MANIFEST.txt" "^file	ffmpeg_7\.0\.orig\.tar\.xz	0{63}7	http://archive\.ubuntu\.com/"
# a plug-in's sparse Natron checkout (source-archive.sh alone): the check needs nothing else;
# openfx-gmic's -f files: G'MIC's and pocketfft's on Natron's mirrors, its Linux static zlib and
# libpng and its vcpkg archives at their upstream URLs (plugin_urls)
mkdir -p "$tmp/sparse/tools/license"; cp "$script" "$tmp/sparse/tools/license/"
printf '%s\t%s\t%s\n' \
    gmic_4.1.1.tar.gz "$gsha" https://github.com/GreycLab/gmic/releases/download/v.4.1.1/gmic_4.1.1.tar.gz \
    "$pp" "$psha" "https://raw.githubusercontent.com/mreineck/pocketfft/2b80f5e8f323e5c5f5aa8f4f579265d9c364728d/pocketfft_hdronly.h" \
    zlib-1.3.1.tar.gz 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz \
    libpng-1.6.59.tar.xz d80dd2a38a37f803cb9b6ac7b14bd6e74ddc3b654780a8380bdf93523fdb4389 https://download.sourceforge.net/libpng/libpng-1.6.59.tar.xz \
    vcpkg/madler-zlib-v1.3.2.tar.gz b99a0b86c0ba9360ec7e78c4f1e43b1cbdf1e6936c8fa0f6835c0cd694a495a1 https://github.com/madler/zlib/archive/v1.3.2.tar.gz \
    vcpkg/pnggroup-libpng-v1.6.59.tar.gz 2540302a1844ad2b2b501977abecfa850f265f97b78f065a712ab4074a89f5b5 https://github.com/pnggroup/libpng/archive/v1.6.59.tar.gz \
    > "$tmp/gmic-files.txt"
s=0; "$tmp/sparse/tools/license/source-archive.sh" collect -N -p linux -a x86_64 -n "$tmp/sparse" -c "$commit" -i "openfx-gmic-$pc" -f "$tmp/gmic-files.txt" -o "$tmp/plugin-sparse" -s "$tmp/plugin-sparse.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ]; then pass "collect -i: a sparse Natron checkout, source-archive.sh alone"; else fail "collect -i sparse: status $s" "$(cat "$tmp/log")"; fi
# (a listed file of another content: both checksums)
printf 'gmic_4.1.1.tar.gz\t%s\thttps://gmic.eu/files/source/gmic_4.1.1.tar.gz\n' "$(printf '%064d' 9)" > "$tmp/gmic-other.txt"
s=0; "$tmp/sparse/tools/license/source-archive.sh" collect -N -p linux -a x86_64 -n "$tmp/sparse" -c "$commit" -i "openfx-gmic-$pc" -f "$tmp/gmic-other.txt" -o "$tmp/plugin-sparse2" -s "$tmp/plugin-sparse2.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^not on Natron's mirrors: gmic_4\.1\.1\.tar\.gz (sha256 0\{63\}9, Natron's list has $gsha)$" "$tmp/log"; then
    pass "collect -i: a listed file of another sha256 fails, with both checksums"
else
    fail "collect -i: a listed file of another sha256: status $s" "$(cat "$tmp/log")"
fi
# (openfx-misc's OSMesa tarballs: those that the checkout's pkg/osmesa.sh pins)
mkdir -p "$tmp/sparse/tools/jenkins/include/scripts/pkg"; cp "$root/tools/jenkins/include/scripts/pkg/osmesa.sh" "$tmp/sparse/tools/jenkins/include/scripts/pkg/"
awk -F'\t' '$1 == "file" && $2 ~ /^(mesa|glu|llvm-project)-/ { print $2 "\t" $3 "\t" $4 }' "$tmp/linux/SOURCES-MANIFEST.txt" > "$tmp/osmesa-files.txt"
s=0; "$tmp/sparse/tools/license/source-archive.sh" collect -N -p windows -a x86_64 -n "$tmp/sparse" -c "$commit" -i "openfx-misc-$pc" -f "$tmp/osmesa-files.txt" -o "$tmp/plugin-sparse" -s "$tmp/plugin-sparse.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ "$(wc -l < "$tmp/osmesa-files.txt" | tr -d ' ')" = 3 ]; then pass "collect -i: the OSMesa tarballs of pkg/osmesa.sh"; else fail "collect -i osmesa: status $s" "$(cat "$tmp/log")"; fi
# (every URL must be on plugin_urls' servers: not a mixed list, a look-alike host or a ".." segment)
printf '%s\t%s\t%s\n' zm-1.0.tar.gz "$(printf '%064d' 10)" "https://github.com/madler/zlib/releases/download/v1.0/zm-1.0.tar.gz https://example.org/zm-1.0.tar.gz" \
    zh-1.0.tar.gz "$(printf '%064d' 11)" https://github.com.example.org/madler/zlib/releases/download/v1.0/zh-1.0.tar.gz \
    zd-1.0.tar.gz "$(printf '%064d' 12)" https://github.com/madler/zlib/../../example/x/archive/zd-1.0.tar.gz \
    zok-1.0.tar.gz "$(printf '%064d' 13)" https://github.com/madler/zlib/archive/v1.0.tar.gz > "$tmp/urls.txt"
s=0; "$script" collect -N -p linux -a x86_64 -n "$root" -i "openfx-gmic-$pc" -f "$tmp/urls.txt" -o "$tmp/plugin-urls" -s "$tmp/plugin-urls.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ "$(grep -c "^not on Natron's mirrors: " "$tmp/log")" = 3 ] && grep -q ": zm-1\.0\.tar\.gz$" "$tmp/log" &&
    grep -q ": zh-1\.0\.tar\.gz$" "$tmp/log" && grep -q ": zd-1\.0\.tar\.gz$" "$tmp/log"; then
    pass "collect -i: a mixed URL list, a look-alike host and a .. segment fail; zlib's archive passes"
else
    fail "collect -i: plugin_urls: status $s" "$(cat "$tmp/log")"
fi
printf 'zz-1.0.tar.gz\t%s\thttps://example.org/zz-1.0.tar.gz\n' "$(printf '%064d' 8)" > "$tmp/other.txt"
s=0; "$script" collect -N -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -f "$tmp/other.txt" -o "$tmp/plugin-other" -s "$tmp/plugin-other.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^not on Natron's mirrors: zz-1\.0\.tar\.gz$" "$tmp/log" && grep -q "add the files above to plugin_upstream" "$tmp/log"; then
    pass "collect -i: a file of no known location fails, naming it and the list"
else
    fail "collect -i: a file of no known location: status $s" "$(cat "$tmp/log")"
fi
# (openfx-io's -f files that Natron's Linux SDK builds from, FFmpeg's and SeExpr's: on Natron's
# mirrors, by the path and sha256 of the SDK's list at the checkout, which a sparse checkout without
# the SDK's scripts can't read; a file of that name and another sha256 fails, with both)
awk -F'\t' '$1 == "file" && $2 ~ /^(ffmpeg|SeExpr)-[0-9.]+\.tar\.[a-z]+$/ { print $2 "\t" $3 "\t" $4 }' "$tmp/linux/SOURCES-MANIFEST.txt" > "$tmp/sdk-files.txt"
s=0; "$script" collect -N -p linux -a x86_64-ubuntu24 -n "$root" -i "openfx-io-$pc" -f "$tmp/sdk-files.txt" -o "$tmp/plugin-sdkf" -s "$tmp/plugin-sdkf.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ "$(wc -l < "$tmp/sdk-files.txt" | tr -d ' ')" = 2 ]; then pass "collect -i: files of the Linux SDK's list, by path and sha256"; else fail "collect -i: the Linux SDK's files: status $s" "$(cat "$tmp/sdk-files.txt" "$tmp/log")"; fi
fsha=$(awk -F'\t' '$1 ~ /^ffmpeg-/ { print $2 }' "$tmp/sdk-files.txt")
awk -F'\t' -v z="$(printf '%064d' 14)" '$1 ~ /^ffmpeg-/ { $2 = z } { print }' OFS='\t' "$tmp/sdk-files.txt" > "$tmp/sdk-other.txt"
s=0; "$script" collect -N -p linux -a x86_64-ubuntu24 -n "$root" -i "openfx-io-$pc" -f "$tmp/sdk-other.txt" -o "$tmp/plugin-sdko" -s "$tmp/plugin-sdko.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ "$(grep -c "^not on Natron's mirrors: " "$tmp/log")" = 1 ] &&
    grep -q "^not on Natron's mirrors: ffmpeg-[0-9.]*\.tar\.xz (sha256 0\{62\}14, Natron's list has $fsha)$" "$tmp/log"; then
    pass "collect -i: a Linux SDK file of another sha256 fails, with both checksums"
else
    fail "collect -i: a Linux SDK file of another sha256: status $s" "$(cat "$tmp/log")"
fi
s=0; "$tmp/sparse/tools/license/source-archive.sh" collect -N -p linux -a x86_64 -n "$tmp/sparse" -c "$commit" -i "openfx-io-$pc" -f "$tmp/sdk-files.txt" -o "$tmp/plugin-sdks" -s "$tmp/plugin-sdks.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ "$(grep -c "^not on Natron's mirrors: " "$tmp/log")" = 2 ] && grep -q "the Natron checkout has no tools/jenkins/sdk-common\.sh or tools/jenkins/include/scripts/" "$tmp/log"; then
    pass "collect -i: without the SDK's scripts, the Linux SDK's files fail, naming what to check out"
else
    fail "collect -i: the Linux SDK's files in a sparse checkout: status $s" "$(cat "$tmp/log")"
fi
# (the sparse checkout that a plug-in repository's Linux job uses for them: source-archive.sh,
# tools/jenkins/sdk-common.sh and tools/jenkins/include/scripts/, nothing else)
mkdir -p "$tmp/sparse-sdk/tools/license" "$tmp/sparse-sdk/tools/jenkins/include"
cp "$script" "$tmp/sparse-sdk/tools/license/"
cp "$root/tools/jenkins/sdk-common.sh" "$tmp/sparse-sdk/tools/jenkins/"
cp -R "$root/tools/jenkins/include/scripts" "$tmp/sparse-sdk/tools/jenkins/include/"
s=0; "$tmp/sparse-sdk/tools/license/source-archive.sh" collect -N -p linux -a x86_64-ubuntu24 -n "$tmp/sparse-sdk" -c "$commit" -i "openfx-io-$pc" -f "$tmp/sdk-files.txt" -o "$tmp/plugin-sdkp" -s "$tmp/plugin-sdkp.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ]; then pass "collect -i: the Linux SDK's files in a checkout of source-archive.sh, sdk-common.sh and include/scripts/"; else fail "collect -i: the Linux SDK's files in the documented sparse checkout: status $s" "$(cat "$tmp/log")"; fi
# (a SOURCES_LIST that fails, here without pkg/: the files are reported, with the reason)
mkdir -p "$tmp/sparse-nopkg/tools/license" "$tmp/sparse-nopkg/tools/jenkins/include/scripts"
cp "$script" "$tmp/sparse-nopkg/tools/license/"
cp "$root/tools/jenkins/sdk-common.sh" "$tmp/sparse-nopkg/tools/jenkins/"
cp "$root/tools/jenkins/include/scripts/build-Linux-sdk.sh" "$tmp/sparse-nopkg/tools/jenkins/include/scripts/"
s=0; "$tmp/sparse-nopkg/tools/license/source-archive.sh" collect -N -p linux -a x86_64 -n "$tmp/sparse-nopkg" -c "$commit" -i "openfx-io-$pc" -f "$tmp/sdk-files.txt" -o "$tmp/plugin-sdkn" -s "$tmp/plugin-sdkn.txt" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ "$(grep -c "^not on Natron's mirrors: " "$tmp/log")" = 2 ] && grep -q "its SOURCES_LIST failed, above)" "$tmp/log"; then
    pass "collect -i: a failed SOURCES_LIST reports the files, with the reason"
else
    fail "collect -i: a failed SOURCES_LIST: status $s" "$(cat "$tmp/log")"
fi
"$script" collect -N -p linux -a x86_64 -n "$root" -i "openfx-misc-$pc" -o "$tmp/plugin-nodir" -s "$tmp/plugin-nodir.txt" > "$tmp/log" 2>&1 ||
    fail "collect -N without a bundled directory" "$(cat "$tmp/log")"
if [ -s "$tmp/plugin-nodir/SOURCES-MANIFEST.txt" ] && ! grep -q '^unmapped' "$tmp/plugin-nodir/SOURCES-MANIFEST.txt"; then pass "collect -N without a bundled directory"; else fail "collect -N without a bundled directory: manifest"; fi
if grep -q -E '^(package|port)	|MSYS2' "$out/SOURCES-MANIFEST.txt"; then fail "collect -N: a package listed"; else pass "collect -N: no SDK listed"; fi
if grep -q GMIC.ofx "$out/SOURCES-MANIFEST.txt"; then fail "collect -N: the plug-in binary listed"; else pass "collect -N: the plug-in binary needs no owner"; fi
# refused: a short commit, a bad -f line, a path out of Third_Party/Sources, -S with -i, -N with -K
refused() { # refused NAME ERE ARGS...: collect ARGS fails with ERE
    local name="$1" ere="$2" s=0
    shift 2
    "$script" collect "$@" > "$tmp/log" 2>&1 || s=$?
    if [ "$s" = 1 ] && grep -q -E -e "$ere" "$tmp/log"; then pass "$name"; else fail "$name: status $s" "$(cat "$tmp/log")"; fi
}
refused "collect -p linux: an unknown architecture is refused" "unknown architecture arm64 \\(x86_64 or aarch64\\)" -N -p linux -a arm64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r0" -s "$tmp/r0.txt"
if [ ! -e "$tmp/r0" ]; then pass "collect -p linux: an unknown architecture touches no output"; else fail "collect -p linux: an unknown architecture wrote $tmp/r0"; fi
# -a ARCH-LABEL: a second bundle of one commit and architecture gets its own platform; the SDK
# and the Linux sources are ARCH's
"$script" collect -N -p linux -a x86_64-ubuntu24 -n "$root" -i "openfx-io-$pc" -o "$tmp/r-label" -s "$tmp/r-label.txt" > "$tmp/log" 2>&1 ||
    fail "collect -a ARCH-LABEL" "$(cat "$tmp/log")"
expect "collect -a ARCH-LABEL: the platform has the label" "$tmp/r-label/SOURCES-MANIFEST.txt" "^platform	linux-x86_64-ubuntu24$"
"$script" collect -p linux -a x86_64-rocky9 -n "$root" -i "openfx-io-$pc" -K "$tmp/sdk-src" -o "$tmp/r-label-k" -s "$tmp/r-label-k.txt" > "$tmp/log" 2>&1 ||
    fail "collect -K -a ARCH-LABEL" "$(cat "$tmp/log")"
expect "collect -K -a ARCH-LABEL: the platform has the label" "$tmp/r-label-k/SOURCES-MANIFEST.txt" "^platform	linux-x86_64-rocky9$"
expect "collect -K -a ARCH-LABEL: the SDK of ARCH" "$tmp/r-label-k/SOURCES-MANIFEST.txt" "^sdk	Natron-$sc0	linux-sdk-x86_64$"
refused "collect -p linux: an unknown architecture with a label is refused" "unknown architecture arm64 \\(x86_64 or aarch64\\)" -N -p linux -a arm64-ubuntu24 -n "$root" -i "openfx-io-$pc" -o "$tmp/r0" -s "$tmp/r0.txt"
refused "collect: a label with a / is refused" "-a x86_64-a/b is not ARCH or ARCH-LABEL" -N -p linux -a x86_64-a/b -n "$root" -i "openfx-io-$pc" -o "$tmp/r0" -s "$tmp/r0.txt"
refused "collect: a label with a space is refused" "-a x86_64-a b is not ARCH or ARCH-LABEL" -N -p windows -a "x86_64-a b" -n "$root" -i "openfx-io-$pc" -o "$tmp/r0" -s "$tmp/r0.txt"
refused "collect: a label with a + is refused" "-a x86_64-a\\+b is not ARCH or ARCH-LABEL" -N -p linux -a x86_64-a+b -n "$root" -i "openfx-io-$pc" -o "$tmp/r0" -s "$tmp/r0.txt"
refused "collect -i: a short commit is refused" "not <repo>-<full commit sha>" -N -p linux -a x86_64 -n "$root" -i openfx-io-0123456 -o "$tmp/r1" -s "$tmp/r1.txt"
printf 'a.tar.gz\tnotasha\thttps://x/a.tar.gz\n' > "$tmp/bad1.txt"
refused "collect -f: a bad line is refused" "not \"<name><TAB><sha256><TAB><urls>" -N -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -f "$tmp/bad1.txt" -o "$tmp/r2" -s "$tmp/r2.txt"
n=0
for bad in ../a.tar.gz a/../b.tar.gz git/x.tar.xz MacPorts/p/x.tar.gz MSYS2-natron/x.tar.gz "sha256-$(printf '%064d' 5)/x.tar.gz" \
    Natron-abc/x.tar.gz "openfx-io-0123456/x.tar.gz" "a b.tar.gz" /abs.tar.gz; do
    n=$((n + 1))
    printf '%s\t%s\thttps://x/a.tar.gz\n' "$bad" "$(printf '%064d' 6)" > "$tmp/bad-$n.txt"
    refused "collect -f: $bad is refused" "not a path of its own" -N -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -f "$tmp/bad-$n.txt" -o "$tmp/r3" -s "$tmp/r3.txt"
done
printf 'a.tar.gz\t-\thttps://x/a.tar.gz\n' > "$tmp/bad-nosha.txt"
refused "collect -f: a source without its sha256 is refused" "not \"<name>" -N -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -f "$tmp/bad-nosha.txt" -o "$tmp/r3" -s "$tmp/r3.txt"
refused "collect: -S with -i is refused" "no -i, -K or -N" -S -p windows -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r4" -s "$tmp/r4.txt"
refused "collect: -S with -N is refused" "no -i, -K or -N" -S -N -p windows -a x86_64 -n "$root" -o "$tmp/r4" -s "$tmp/r4.txt"
refused "collect -K: another architecture's SDK is refused" "is not the linux-sdk-aarch64 or linux-qt6-sdk-aarch64 SDK's" -K "$tmp/sdk-src" -p linux -a aarch64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r7" -s "$tmp/r7.txt"
refused "collect -K: off Linux is refused" "-K is for the Linux SDK archive" -K "$tmp/sdk-src" -p windows -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r8" -s "$tmp/r8.txt" "$tmp/msvc"
refused "collect -K: a directory without a manifest, without an awk error" "^Error: collect -K: .* has no SOURCES-MANIFEST\.txt$" -K "$tmp/msvc" -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r9" -s "$tmp/r9.txt"
if grep -q awk "$tmp/log"; then fail "collect -K without a manifest: an awk error" "$(cat "$tmp/log")"; else pass "collect -K without a manifest: one error"; fi
refused "collect -i -p linux without -K or -N is refused" "give the SDK archive's sources \(-K\) or -N" -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r10" -s "$tmp/r10.txt"
refused "collect -i: Natron's own id is refused" "is for a plug-in repository" -N -p linux -a x86_64 -n "$root" -i "Natron-$pc" -o "$tmp/r11" -s "$tmp/r11.txt"
refused "collect: a missing bundled directory is refused" "no directory $tmp/nowhere" -N -p windows -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r12" -s "$tmp/r12.txt" "$tmp/nowhere"
refused "collect: -N with -K is refused" "-N \(no SDK\) and -K" -N -K "$tmp/sdk-src" -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r5" -s "$tmp/r5.txt"
refused "collect -K: a package's manifest is refused" "is not the linux-sdk-x86_64 or linux-qt6-sdk-x86_64 SDK's" -K "$tmp/plugin-linux" -p linux -a x86_64 -n "$root" -i "openfx-io-$pc" -o "$tmp/r6" -s "$tmp/r6.txt"

# --- stage: a made-up commit, with a submodule, and made-up upstream files
git init -q "$tmp/sub" && echo sub > "$tmp/sub/s.txt" && git -C "$tmp/sub" add s.txt && git -C "$tmp/sub" -c user.name=t -c user.email=t@t commit -q -m s
git init -q "$tmp/nat" && echo nat > "$tmp/nat/n.txt" && git -C "$tmp/nat" add n.txt &&
    git -C "$tmp/nat" -c protocol.file.allow=always submodule -q add "$tmp/sub" libs/sub &&
    git -C "$tmp/nat" -c user.name=t -c user.email=t@t commit -q -m n
c=$(git -C "$tmp/nat" rev-parse HEAD)
sc=$(git -C "$tmp/sub" rev-parse HEAD)
mkdir -p "$tmp/up"
echo one > "$tmp/up/one.tar.gz"; echo two > "$tmp/up/two.tar.gz"; echo three > "$tmp/up/three.src.tar.zst"
echo four-new > "$tmp/up/four.tar.gz"; echo five > "$tmp/up/five.tar.gz"
manifest() { # manifest DIR PLATFORM ID LINE...
    local d="$1" p="$2" id="$3"
    shift 3
    mkdir -p "$d"
    { printf 'id\t%s\ncommit\t%s\nplatform\t%s\n' "$id" "${id#Natron-}" "$p"; printf '%s\n' "$@"; } > "$d/SOURCES-MANIFEST.txt"
    echo "SOURCES" > "$d/SOURCES.txt"
}
manifest "$tmp/m1" linux-x86_64 "Natron-$c" \
    "$(printf 'file\tone.tar.gz\t%s\tfile://%s/up/one.tar.gz' "$(sha "$tmp/up/one.tar.gz")" "$tmp")" \
    "$(printf 'file\ttwo.tar.gz\t%s\tfile://%s/up/two.tar.gz' "$(sha "$tmp/up/two.tar.gz")" "$tmp")" \
    "$(printf 'git\tsub\t%s\t%s' "$tmp/sub" "$sc")" \
    "$(printf 'file\tMacPorts/p/four.tar.gz\t%s\tfile://%s/up/four.tar.gz\t9' "$(sha "$tmp/up/four.tar.gz")" "$tmp")" \
    "$(printf 'file\tMacPorts/p/five.tar.gz\t%s\tfile://%s/up/five.tar.gz\t5' "$(sha "$tmp/up/five.tar.gz")" "$tmp")"
manifest "$tmp/m2" windows-x86_64 "Natron-$c" \
    "$(printf 'file\tMSYS2/three.src.tar.zst\t-\tfile://%s/up/three.src.tar.zst' "$tmp")"
# the mirror already has two.tar.gz, five.tar.gz, and an older four.tar.gz (another size: the
# distfile was replaced upstream under the same name)
printf '4 two.tar.gz\n123 boost.tar.gz\n5 MacPorts/p/five.tar.gz\n4 MacPorts/p/four.tar.gz\n' > "$tmp/listing"
st=$tmp/stage
if "$script" stage -n "$tmp/nat" -o "$st" -L "$tmp/listing" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1; then
    pass "stage"
else
    fail "stage" "$(cat "$tmp/log")"
fi
top=$st/Third_Party/Sources
printf '%s\n' MSYS2/three.src.tar.zst "MacPorts/p/sha256-$(sha "$tmp/up/four.tar.gz")/four.tar.gz" "git/sub-$sc.tar.xz" one.tar.gz > "$tmp/expected-upload"
if cmp -s "$tmp/expected-upload" "$st/upload-upstream.txt"; then pass "stage: only the files the mirror lacks are uploaded"; else fail "stage: upload list" "$(cat "$st/upload-upstream.txt")"; fi
[ ! -e "$top/two.tar.gz" ] && pass "stage: a file on the mirror is not downloaded" || fail "stage: two.tar.gz downloaded"
# (the lists in files: a grep -q that stops reading must not leave tar blocked, if SIGPIPE is ignored)
tar -tJf "$top/Natron-$c/Natron-$c-src.tar.xz" > "$tmp/src-list"
tar -tJf "$top/Natron-$c/Natron-$c-sources-windows-x86_64.tar.xz" > "$tmp/platform-list"
expect "stage: Natron with its submodules" "$tmp/src-list" "^Natron-$c/libs/sub/s\.txt$"
expect "stage: the per-platform archive" "$tmp/platform-list" "SOURCES-MANIFEST\.txt$"
expect "stage: the sha256 of an unpinned file" "$top/Natron-$c/SOURCES-MANIFEST-windows-x86_64.txt" "^file	MSYS2/three\.src\.tar\.zst	$(sha "$tmp/up/three.src.tar.zst")	"
expect "stage: the rsync commands" "$tmp/log" "rsync -av --ignore-existing --files-from=$st/upload-upstream.txt $top/ <user>@frs\.sourceforge\.net:/home/frs/project/natron/Third_Party/Sources/"
expect "stage: a replaced distfile, under its sha256" "$top/Natron-$c/SOURCES-MANIFEST-linux-x86_64.txt" "^file	MacPorts/p/sha256-$(sha "$tmp/up/four.tar.gz")/four\.tar\.gz	"
[ ! -e "$top/MacPorts/p/five.tar.gz" ] && pass "stage: a distfile of the same size on the mirror is not downloaded" || fail "stage: five.tar.gz downloaded"
# (stage asks rsync its version, for its upload commands: upload_rsync)
if grep -qv -- ' --version$' "$tmp/calls" 2> /dev/null; then fail "stage: rsync or sftp called" "$(cat "$tmp/calls")"; else pass "stage: nothing uploaded"; fi

# check after the "upload"
(cd "$top" && find . -type f | sed 's|^\./||' | while read -r f; do echo "$(wc -c < "$f" | tr -d ' ') $f"; done) > "$tmp/listing2"
cat "$tmp/listing" >> "$tmp/listing2"
if "$script" check -L "$tmp/listing2" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1; then pass "check: everything on the mirror"; else fail "check" "$(cat "$tmp/log")"; fi
grep -v "one.tar.gz" "$tmp/listing2" > "$tmp/listing3"
s=0; "$script" check -L "$tmp/listing3" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "missing on the mirror: one.tar.gz" "$tmp/log"; then pass "check: a missing file"; else fail "check missing: status $s" "$(cat "$tmp/log")"; fi
sed 's|^5 MacPorts/p/five.tar.gz$|6 MacPorts/p/five.tar.gz|' "$tmp/listing2" > "$tmp/listing4"
s=0; "$script" check -L "$tmp/listing4" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "missing on the mirror: MacPorts/p/sha256-.*/five.tar.gz" "$tmp/log"; then pass "check: a distfile replaced on the mirror"; else fail "check replaced: status $s" "$(cat "$tmp/log")"; fi
echo "7 MacPorts/p/sha256-$(sha "$tmp/up/five.tar.gz")/five.tar.gz" >> "$tmp/listing4"
s=0; "$script" check -L "$tmp/listing4" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "another size on the mirror: MacPorts/p/sha256-.*/five.tar.gz (7 bytes, the manifest gives 5)" "$tmp/log"; then pass "check: a distfile of another size"; else fail "check size: status $s" "$(cat "$tmp/log")"; fi
s=0; "$script" check -L "$tmp/listing2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "usage: check" "$tmp/log"; then pass "check needs a directory"; else fail "check without a directory: status $s" "$(cat "$tmp/log")"; fi

# the mirror's listing read with sftp (not rsync, whose openrsync SourceForge refuses), one batch
# per depth, from a stub that serves a folder as SourceForge's sftp does: the commands echoed, the
# entries of "ls -la <dir>" by their names alone, "." and ".." included, some dated with a year;
# names with spaces, a name that starts with ".", and an empty folder
mirror=$tmp/sf-mirror
while read -r size f; do
    mkdir -p "$mirror/$(dirname "$f")"
    head -c "$size" /dev/zero > "$mirror/$f"
done < "$tmp/listing2"
mkdir -p "$mirror/empty dir" "$mirror/MacPorts/old port"
echo old > "$mirror/MacPorts/old port/a file.tar.gz"
echo hidden > "$mirror/MacPorts/old port/.hidden.tar.gz"
mkdir -p "$tmp/bin-sftp"
cat > "$tmp/bin-sftp/sftp" <<EOF
#!/bin/bash
echo "sftp \$*" >> "$tmp/sftp-calls"
case " \$* " in *" -o BatchMode=yes -b - u@frs.sourceforge.net "*) ;; *) echo "bad arguments: \$*" >&2; exit 1 ;; esac
[ -z "\${SFTP_FAIL:-}" ] || { echo "Connection closed" >&2; exit 255; }
while IFS= read -r line; do
    echo "sftp> \$line"
    case "\$line" in
        "cd /home/frs/project/natron/Third_Party/Sources") ;;
        "ls -la "*)
            d=\${line#ls -la }; d=\${d#\"}; d=\${d%\"}
            for e in "$mirror/\$d"/.* "$mirror/\$d"/*; do
                [ -e "\$e" ] || continue
                n=\${e##*/}
                if [ -d "\$e" ]; then
                    printf 'drwxr-xr-x    1 u        root            3 Dec 24 19:00 %s\n' "\$n"
                else
                    printf -- '-rw-r--r--    1 u        root     %8d May  6  2019 %s\n' "\$(wc -c < "\$e" | tr -d ' ')" "\$n"
                fi
            done ;;
        *) echo "unexpected command: \$line" >&2; exit 1 ;;
    esac
done
EOF
chmod +x "$tmp/bin-sftp/sftp"
# (mirror_listing alone, from the script)
listing_of() {
    # (the sed program as an argument: bash 3.2 drops the braces of "/^f() {/,/^}/p" inside "$(...)")
    # shellcheck disable=SC2016 # (the inner shell expands them)
    PATH="$tmp/bin-sftp:$PATH" "$BASH" -c 'set -euo pipefail; die() { echo "Error: $*" >&2; exit 1; }
        SF_HOST=frs.sourceforge.net SF_DIR=/home/frs/project/natron/Third_Party/Sources
        eval "$(sed -n "$3" "$1")"; mirror_listing u "" "$2"' _ "$script" "$1" '/^mirror_listing() {/,/^}/p'
}
(cd "$mirror" && find . -type f | sed 's|^\./||' | while IFS= read -r f; do echo "$(wc -c < "$f" | tr -d ' ') $f"; done) | sort > "$tmp/sf-expected"
rm -f "$tmp/sftp-calls"
if listing_of "$tmp/sf-listing" > "$tmp/log" 2>&1 && sort "$tmp/sf-listing" | cmp -s - "$tmp/sf-expected"; then
    pass "mirror listing: every file with its size, read with sftp"
else
    fail "mirror listing with sftp" "$(cat "$tmp/log"; sort "$tmp/sf-listing" | diff - "$tmp/sf-expected")"
fi
depth=$(cd "$mirror" && find . -type d | awk -F/ '{ print NF }' | sort -n | tail -1)
if [ "$(wc -l < "$tmp/sftp-calls" | tr -d ' ')" = "$depth" ]; then pass "mirror listing: one sftp batch per depth"; else fail "mirror listing: $(wc -l < "$tmp/sftp-calls") sftp runs for $depth depths" "$(cat "$tmp/sftp-calls")"; fi
if PATH="$tmp/bin-sftp:$PATH" "$script" check -u u "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1; then pass "check -u: the listing read with sftp"; else fail "check -u (sftp listing)" "$(cat "$tmp/log")"; fi
s=0; SFTP_FAIL=1 PATH="$tmp/bin-sftp:$PATH" "$script" check -u u "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "cannot list /home/frs/project/natron/Third_Party/Sources on frs.sourceforge.net" "$tmp/log"; then pass "check -u: a failed sftp fails"; else fail "check -u failed sftp: status $s" "$(cat "$tmp/log")"; fi
# stage's upload commands with openrsync first in PATH: rsync 3 by its MacPorts path, and a warning
mkdir -p "$tmp/bin-openrsync"
printf '#!/bin/sh\n[ "$1" = --version ] && { echo "openrsync: protocol version 29"; echo "rsync version 2.6.9 compatible"; exit 0; }\nexit 1\n' > "$tmp/bin-openrsync/rsync"
chmod +x "$tmp/bin-openrsync/rsync"
s=0; PATH="$tmp/bin-openrsync:$PATH" "$script" stage -n "$tmp/nat" -o "$tmp/st-openrsync" -L "$tmp/listing" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^  /opt/local/bin/rsync -av --ignore-existing --files-from=" "$tmp/log" && grep -q "Warning: rsync is openrsync" "$tmp/log" && ! grep -q -- "--mkpath" "$tmp/log"; then
    pass "stage: with openrsync, the upload commands use rsync 3"
else
    fail "stage with openrsync: status $s" "$(cat "$tmp/log")"
fi

# staged (linux_sdk.yml's plan job): the folder's manifests on the "mirror" (the staged tree, as
# file://), read over HTTP(S)
if SOURCE_ARCHIVE_SF_DOWNLOAD=file://$top "$script" staged "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1; then
    pass "staged: the source of both manifests is on the mirror"
else
    fail "staged" "$(cat "$tmp/log")"
fi
cp -R "$top" "$tmp/sf-partial"
grep -v "	one\.tar\.gz	" "$top/Natron-$c/SOURCES-MANIFEST-linux-x86_64.txt" > "$tmp/sf-partial/Natron-$c/SOURCES-MANIFEST-linux-x86_64.txt"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-partial "$script" staged "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^not on the mirror: one\.tar\.gz$" "$tmp/log"; then pass "staged: a source that the mirror's manifest lacks fails"; else fail "staged partial: status $s" "$(cat "$tmp/log")"; fi
rm "$tmp/sf-partial/Natron-$c/SOURCES-MANIFEST-windows-x86_64.txt"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-partial "$script" staged "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^not staged: file://.*/SOURCES-MANIFEST-windows-x86_64\.txt can't be downloaded" "$tmp/log"; then pass "staged: no manifest on the mirror fails"; else fail "staged missing: status $s" "$(cat "$tmp/log")"; fi

# stage refuses
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st2" -L "$tmp/listing" "$tmp/macos" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "unmapped" "$tmp/log"; then pass "stage refuses an unmapped library"; else fail "stage unmapped: status $s" "$(cat "$tmp/log")"; fi
manifest "$tmp/m3" macos-arm64 "Natron-0000000000000000000000000000000000000000"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st3" -L "$tmp/listing" "$tmp/m1" "$tmp/m3" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "not all of one commit" "$tmp/log"; then pass "stage refuses two commits"; else fail "stage two commits: status $s" "$(cat "$tmp/log")"; fi
# two directories of one commit and one platform (two bundles collected with the same -p and -a):
# each would write the same SOURCES-MANIFEST-<platform>.txt and sources archive, the last one winning
manifest "$tmp/m3b" linux-x86_64 "Natron-$c" "$(printf 'file\tMSYS2/three.src.tar.zst\t-\tfile://%s/up/three.src.tar.zst' "$tmp")"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st3b" -L "$tmp/listing" "$tmp/m1" "$tmp/m2" "$tmp/m3b" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^Error: $tmp/m1 and $tmp/m3b are both the source of Natron-$c for linux-x86_64" "$tmp/log" && [ ! -e "$tmp/st3b" ]; then
    pass "stage refuses two directories for the same platform"
else
    fail "stage same platform: status $s" "$(cat "$tmp/log")"
fi
mkdir -p "$tmp/m3c"
printf 'id\tNatron-%s\ncommit\t%s\n' "$c" "$c" > "$tmp/m3c/SOURCES-MANIFEST.txt"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st3c" -L "$tmp/listing" "$tmp/m1" "$tmp/m3c" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^Error: $tmp/m3c/SOURCES-MANIFEST.txt has no platform line" "$tmp/log" && [ ! -e "$tmp/st3c" ]; then
    pass "stage refuses a manifest without a platform"
else
    fail "stage no platform: status $s" "$(cat "$tmp/log")"
fi
manifest "$tmp/m4" linux-x86_64 "Natron-$c" "$(printf 'file\tone.tar.gz\t%s\tfile://%s/up/one.tar.gz' "$(sha "$tmp/up/two.tar.gz")" "$tmp")"
# (and the mirror doesn't have it either: SOURCE_ARCHIVE_SF_DOWNLOAD, the URL tried after the
# manifest's, is an empty directory)
mkdir -p "$tmp/sf-empty"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-empty "$script" stage -n "$tmp/nat" -o "$tmp/st4" -L "$tmp/listing" "$tmp/m4" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q -F "file://$tmp/up/one.tar.gz: sha256 $(sha "$tmp/up/one.tar.gz"), expected $(sha "$tmp/up/two.tar.gz"): trying the next URL" "$tmp/log" &&
    grep -q -x "Error: cannot download one.tar.gz with sha256 $(sha "$tmp/up/two.tar.gz") from any of its URLs" "$tmp/log" && ! grep -q "^Staged" "$tmp/log" &&
    [ ! -e "$tmp/st4/Third_Party/Sources/one.tar.gz" ] && ! grep -qx one.tar.gz "$tmp/st4/upload-upstream.txt"; then
    pass "stage: a wrong sha256 fails, and the rejected file is neither kept nor uploaded"
else
    fail "stage wrong sha256: status $s" "$(cat "$tmp/log")"
fi
# a URL that serves other bytes than the pinned file (Codeberg's archive/<tag>.tar.gz, built on the
# fly, while distfiles.macports.org keeps the pinned file): the next URL is tried
mkdir -p "$tmp/up/rebuilt"
echo eight > "$tmp/up/eight.tar.gz"; echo eight-rebuilt > "$tmp/up/rebuilt/eight.tar.gz"
manifest "$tmp/m4b" linux-x86_64 "Natron-$c" \
    "$(printf 'file\teight.tar.gz\t%s\tfile://%s/up/rebuilt/eight.tar.gz file://%s/up/eight.tar.gz' "$(sha "$tmp/up/eight.tar.gz")" "$tmp" "$tmp")"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-empty "$script" stage -n "$tmp/nat" -o "$tmp/st4b" -L "$tmp/listing" "$tmp/m4b" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && cmp -s "$tmp/st4b/Third_Party/Sources/eight.tar.gz" "$tmp/up/eight.tar.gz" &&
    grep -q -F "file://$tmp/up/rebuilt/eight.tar.gz: sha256 $(sha "$tmp/up/rebuilt/eight.tar.gz"), expected $(sha "$tmp/up/eight.tar.gz"): trying the next URL" "$tmp/log" &&
    grep -q -x eight.tar.gz "$tmp/st4b/upload-upstream.txt" &&
    grep -q -F "$(printf 'file\teight.tar.gz\t%s\t' "$(sha "$tmp/up/eight.tar.gz")")" "$tmp/st4b/Third_Party/Sources/Natron-$c/SOURCES-MANIFEST-linux-x86_64.txt"; then
    pass "stage: a URL that serves other bytes than the pinned file tries the next URL"
else
    fail "stage: other bytes at the first URL: status $s" "$(cat "$tmp/log")"
fi
s=0; SOURCE_ARCHIVE_MAX_SIZE=3 "$script" stage -n "$tmp/nat" -o "$tmp/st5" -L "$tmp/listing" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "over SourceForge's 10 GB limit" "$tmp/log"; then pass "stage: SourceForge's file size limit"; else fail "stage size limit: status $s" "$(cat "$tmp/log")"; fi
# the limit itself: a file of exactly SOURCE_ARCHIVE_MAX_SIZE bytes is refused, one byte less passes
head -c 5000 /dev/urandom > "$tmp/up/big.tar.gz"
manifest "$tmp/m5" linux-x86_64 "Natron-$c" "$(printf 'file\tbig.tar.gz\t%s\tfile://%s/up/big.tar.gz' "$(sha "$tmp/up/big.tar.gz")" "$tmp")"
s=0; SOURCE_ARCHIVE_MAX_SIZE=5000 "$script" stage -n "$tmp/nat" -o "$tmp/st6" -L "$tmp/listing" "$tmp/m5" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "big.tar.gz is 5000 bytes, at or over SourceForge's 10 GB limit" "$tmp/log"; then
    pass "stage: a file of exactly the size limit is refused"
else
    fail "stage size limit, exactly: status $s" "$(cat "$tmp/log")"
fi
s=0; SOURCE_ARCHIVE_MAX_SIZE=5001 "$script" stage -n "$tmp/nat" -o "$tmp/st6" -L "$tmp/listing" "$tmp/m5" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ]; then pass "stage: a file one byte below the size limit"; else fail "stage size limit, one byte below: status $s" "$(cat "$tmp/log")"; fi

# one name, one content within a run: two manifests (the two macOS architectures) with two
# contents of a distfile that the mirror doesn't have yet
mkdir -p "$tmp/up/arm" "$tmp/up/x86"
echo arm > "$tmp/up/arm/six.tar.gz"; echo x86-64 > "$tmp/up/x86/six.tar.gz"
manifest "$tmp/m6" macos-arm64 "Natron-$c" \
    "$(printf 'file\tMacPorts/q/six.tar.gz\t%s\tfile://%s/up/arm/six.tar.gz\t4' "$(sha "$tmp/up/arm/six.tar.gz")" "$tmp")"
manifest "$tmp/m7" macos-x86_64 "Natron-$c" \
    "$(printf 'file\tMacPorts/q/six.tar.gz\t%s\tfile://%s/up/x86/six.tar.gz\t7' "$(sha "$tmp/up/x86/six.tar.gz")" "$tmp")"
st=$tmp/st7
top=$st/Third_Party/Sources
s=0; "$script" stage -n "$tmp/nat" -o "$st" -L "$tmp/listing" "$tmp/m6" "$tmp/m7" > "$tmp/log" 2>&1 || s=$?
x86=MacPorts/q/sha256-$(sha "$tmp/up/x86/six.tar.gz")/six.tar.gz
if [ "$s" = 0 ] && cmp -s "$top/MacPorts/q/six.tar.gz" "$tmp/up/arm/six.tar.gz" && cmp -s "$top/$x86" "$tmp/up/x86/six.tar.gz" &&
    grep -q -F "$(printf 'file\tMacPorts/q/six.tar.gz\t%s' "$(sha "$tmp/up/arm/six.tar.gz")")" "$top/Natron-$c/SOURCES-MANIFEST-macos-arm64.txt" &&
    grep -q -F "$(printf 'file\t%s\t%s' "$x86" "$(sha "$tmp/up/x86/six.tar.gz")")" "$top/Natron-$c/SOURCES-MANIFEST-macos-x86_64.txt"; then
    pass "stage: two contents of one name in one run, the second under its sha256"
else
    fail "stage: two contents of one name: status $s" "$(cat "$tmp/log")" "$(find "$top/MacPorts")"
fi

# an unpinned file already on the mirror: the sha256 of the mirror's copy, not of upstream's
mkdir -p "$tmp/sf/MSYS2"
echo three-on-the-mirror > "$tmp/sf/MSYS2/three.src.tar.zst"
printf '20 MSYS2/three.src.tar.zst\n' > "$tmp/listing-three"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf "$script" stage -n "$tmp/nat" -o "$tmp/st8" -L "$tmp/listing-three" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q -F "$(printf 'file\tMSYS2/three.src.tar.zst\t%s' "$(sha "$tmp/sf/MSYS2/three.src.tar.zst")")" "$tmp/st8/Third_Party/Sources/Natron-$c/SOURCES-MANIFEST-windows-x86_64.txt" &&
    ! grep -q -x MSYS2/three.src.tar.zst "$tmp/st8/upload-upstream.txt"; then
    pass "stage: an unpinned file on the mirror gets the mirror's sha256"
else
    fail "stage: unpinned file on the mirror: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/st8/Third_Party/Sources/Natron-$c/SOURCES-MANIFEST-windows-x86_64.txt")"
fi

# a URL whose download leaves no file is a failure, even when curl exits 0 (a second safeguard
# behind --retry-all-errors: an empty 200, or a curl that exits 0 without a file): the next URL
# is tried
mkdir -p "$tmp/bin-curl0"
# shellcheck disable=SC2016 # the stub's own $a, $u and $@
printf '#!/bin/sh\nfor a; do u=$a; done\ncase $u in */nothing/*) exit 0 ;; esac\nexec "%s" "$@"\n' "$(command -v curl)" > "$tmp/bin-curl0/curl"
chmod +x "$tmp/bin-curl0/curl"
echo seven > "$tmp/up/seven.tar.gz"
manifest "$tmp/m10" linux-x86_64 "Natron-$c" \
    "$(printf 'file\tseven.tar.gz\t%s\tfile://%s/nothing/seven.tar.gz file://%s/up/seven.tar.gz' "$(sha "$tmp/up/seven.tar.gz")" "$tmp" "$tmp")"
s=0; PATH="$tmp/bin-curl0:$PATH" "$script" stage -n "$tmp/nat" -o "$tmp/st10" -L "$tmp/listing" "$tmp/m10" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && cmp -s "$tmp/st10/Third_Party/Sources/seven.tar.gz" "$tmp/up/seven.tar.gz" &&
    grep -q -x seven.tar.gz "$tmp/st10/upload-upstream.txt"; then
    pass "stage: a download that left no file tries the next URL"
else
    fail "stage: a download that left no file: status $s" "$(cat "$tmp/log")"
fi

# a git source at a commit that no branch has any more (its branch was rebased or deleted, as the
# Natron commit of an SDK built on a pull request's branch): a clone lacks it, so stage fetches
# it by its sha (a file:// URL, so that the clone gets only what a branch reaches), with its
# submodule; a commit that the repository doesn't have fails, saying so
git init -q "$tmp/gone" && echo a > "$tmp/gone/a.txt" && git -C "$tmp/gone" add a.txt &&
    git -C "$tmp/gone" -c user.name=t -c user.email=t@t commit -q -m a && git -C "$tmp/gone" branch -M main &&
    git -C "$tmp/gone" checkout -q -b pr && echo b > "$tmp/gone/b.txt" && git -C "$tmp/gone" add b.txt &&
    git -C "$tmp/gone" -c protocol.file.allow=always submodule -q add "$tmp/sub" libs/sub &&
    git -C "$tmp/gone" -c user.name=t -c user.email=t@t commit -q -m b
gc=$(git -C "$tmp/gone" rev-parse HEAD)
git clone -q --bare "$tmp/gone" "$tmp/gone.git" && git -C "$tmp/gone.git" symbolic-ref HEAD refs/heads/main &&
    git -C "$tmp/gone.git" branch -q -D pr &&
    git -C "$tmp/gone.git" config uploadpack.allowAnySHA1InWant true
manifest "$tmp/m11" linux-x86_64 "Natron-$c" "$(printf 'git\tgone\tfile://%s/gone.git\t%s' "$tmp" "$gc")"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st11" -L "$tmp/listing" "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && tar -tJf "$tmp/st11/Third_Party/Sources/git/gone-$gc.tar.xz" > "$tmp/gone-list" &&
    grep -qx gone/b.txt "$tmp/gone-list" && grep -qx gone/libs/sub/s.txt "$tmp/gone-list" &&
    grep -q "^$gc is on no branch or tag of file://$tmp/gone\.git: fetching it by its sha$" "$tmp/log"; then
    pass "stage: a commit on no branch is fetched by its sha, with its submodules"
else
    fail "stage: a commit on no branch: status $s" "$(cat "$tmp/log")"
fi
manifest "$tmp/m12" linux-x86_64 "Natron-$c" "$(printf 'git\tgone\tfile://%s/gone.git\t%s' "$tmp" "$(printf '%040d' 1)")"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st12" -L "$tmp/listing" "$tmp/m12" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^Error: cannot check out file://$tmp/gone\.git at $(printf '%040d' 1): on no branch or tag, and it can't be fetched by its sha$" "$tmp/log"; then
    pass "stage: a commit that the repository lacks fails"
else
    fail "stage: a commit that the repository lacks: status $s" "$(cat "$tmp/log")"
fi
# a git source that can't be cloned (invent.kde.org refuses GitHub's runners): SourceForge's
# archive of the commit is taken; without one, or with a file that is no archive, stage fails and
# keeps nothing
manifest "$tmp/m-refused" linux-x86_64 "Natron-$c" "$(printf 'git\tgone\tfile://%s/refused.git\t%s' "$tmp" "$gc")"
for has in archive page nothing; do
    sf=$tmp/sf-refused-$has
    mkdir -p "$sf/git"
    case $has in
        archive) cp "$tmp/st11/Third_Party/Sources/git/gone-$gc.tar.xz" "$sf/git/" ;;
        page) echo "<html>" > "$sf/git/gone-$gc.tar.xz" ;;
    esac
    f=$tmp/st-refused-$has/Third_Party/Sources/git/gone-$gc.tar.xz
    s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$sf "$script" stage -n "$tmp/nat" -o "$tmp/st-refused-$has" -L "$tmp/listing" "$tmp/m-refused" > "$tmp/log" 2>&1 || s=$?
    if [ $has = archive ]; then
        if [ "$s" = 0 ] && cmp -s "$f" "$sf/git/gone-$gc.tar.xz" &&
            grep -qx "git/gone-$gc.tar.xz" "$tmp/st-refused-$has/upload-upstream.txt" &&
            grep -q "^file://$tmp/refused\.git can't be cloned: took git/gone-$gc\.tar\.xz from SourceForge$" "$tmp/log"; then
            pass "stage: a git source that can't be cloned is taken from SourceForge"
        else
            fail "stage: a git source that can't be cloned: status $s" "$(cat "$tmp/log")"
        fi
    elif [ "$s" = 1 ] && [ ! -e "$f" ] &&
        grep -q "^Error: cannot clone file://$tmp/refused\.git, and cannot download git/gone-$gc\.tar\.xz from SourceForge$" "$tmp/log"; then
        pass "stage: a git source that can't be cloned fails when SourceForge has $has"
    else
        fail "stage: a git source that can't be cloned, SourceForge has $has: status $s" "$(cat "$tmp/log")"
    fi
done

# stage, a plug-in repository's bundle: its folder, and the plug-in with its submodules (-n: its clone)
git init -q "$tmp/plug" && echo plug > "$tmp/plug/p.txt" && git -C "$tmp/plug" add p.txt &&
    git -C "$tmp/plug" -c protocol.file.allow=always submodule -q add "$tmp/sub" SupportExt &&
    git -C "$tmp/plug" -c user.name=t -c user.email=t@t commit -q -m p
plc=$(git -C "$tmp/plug" rev-parse HEAD)
manifest "$tmp/m9" linux-x86_64 "openfx-io-$plc" "$(printf 'git\tNatron\t%s\t%s' "$tmp/nat" "$c")"
# (a plug-in bundle's upstream files are not copied to SourceForge either: its folder only)
manifest "$tmp/m9u" linux-x86_64 "openfx-io-$plc" "$(printf 'git\tNatron\t%s\t%s' "$tmp/nat" "$c")" \
    "$(printf 'file\tone.tar.gz\t%s\thttp://archive.ubuntu.com/ubuntu/pool/one.tar.gz' "$(sha "$tmp/up/one.tar.gz")")"
s=0; "$script" stage -n "$tmp/plug" -o "$tmp/st9" -L "$tmp/listing" "$tmp/m9u" > "$tmp/log" 2>&1 || s=$?
top=$tmp/st9/Third_Party/Sources
if [ "$s" = 0 ] && [ -s "$top/openfx-io-$plc/openfx-io-$plc-src.tar.xz" ] && [ -s "$top/openfx-io-$plc/SOURCES-MANIFEST-linux-x86_64.txt" ]; then
    tar -tJf "$top/openfx-io-$plc/openfx-io-$plc-src.tar.xz" > "$tmp/plug-list"
    expect "stage -i: the plug-in with its submodules" "$tmp/plug-list" "^openfx-io-$plc/SupportExt/s\.txt$"
    if [ ! -s "$tmp/st9/upload-upstream.txt" ] && [ "$(cd "$top" && find . -type f | grep -vc "^\./openfx-io-$plc/")" = 0 ]; then
        pass "stage -i: the plug-in's folder only, no upstream file or git archive"
    else
        fail "stage -i: upstream files staged" "$(cat "$tmp/st9/upload-upstream.txt")" "$(cd "$top" && find . -type f)"
    fi
    expect "stage -i: the manifest keeps its upstream files" "$top/openfx-io-$plc/SOURCES-MANIFEST-linux-x86_64.txt" "^file	one\.tar\.gz	"
else
    fail "stage -i: status $s" "$(cat "$tmp/log")" "$(find "$top" 2> /dev/null)"
fi
(cd "$top" && find . -type f | sed 's|^\./||' | while read -r f; do echo "$(wc -c < "$f" | tr -d ' ') $f"; done) > "$tmp/listing9"
if "$script" check -L "$tmp/listing9" "$tmp/m9u" > "$tmp/log" 2>&1; then pass "check -i: the folder alone is enough"; else fail "check -i" "$(cat "$tmp/log")"; fi
# (its upstream files, on Natron's mirror: not its git sources, nor a distribution's source package)
manifest "$tmp/m9m" linux-x86_64 "openfx-io-$plc" "$(printf 'git\tNatron\t%s\t%s' "$tmp/nat" "$c")" \
    "$(printf 'file\tone.tar.gz\t%s\thttp://archive.ubuntu.com/ubuntu/pool/one.tar.gz' "$(sha "$tmp/up/one.tar.gz")")" \
    "$(printf 'file\tMSYS2/x.src.tar.zst\t-\thttps://repo.msys2.org/mingw/sources/x.src.tar.zst')"
s=0; "$script" check -L "$tmp/listing9" "$tmp/m9m" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^missing on the mirror: MSYS2/x\.src\.tar\.zst$" "$tmp/log" && ! grep -q -e "git/" -e "one\.tar\.gz" "$tmp/log"; then
    pass "check -i: an upstream file missing on Natron's mirror"
else
    fail "check -i, a missing upstream file: status $s" "$(cat "$tmp/log")"
fi
{ cat "$tmp/listing9"; echo "10 MSYS2/x.src.tar.zst"; } > "$tmp/listing9m"
if "$script" check -L "$tmp/listing9m" "$tmp/m9m" > "$tmp/log" 2>&1 && grep -q "^the folders of the plug-in bundles are on the mirror, and the upstream files that Natron's mirrors keep for them on the mirror (" "$tmp/log"; then
    pass "check -i: the folder and the upstream files"
else
    fail "check -i, the upstream files" "$(cat "$tmp/log")"
fi
# staged, a plug-in bundle (its sources job, after collect, before its folder is uploaded): its
# upstream files on SourceForge, over HTTP(S); a file of another size on the mirror than the
# manifest gives: its sha256-<sha256>/ path
mkdir -p "$tmp/sf-plug/MSYS2"
echo x > "$tmp/sf-plug/MSYS2/x.src.tar.zst"
cp "$tmp/up/one.tar.gz" "$tmp/sf-plug/"
one=$(sha "$tmp/up/one.tar.gz") onesize=$(wc -c < "$tmp/up/one.tar.gz" | tr -d ' ')
manifest "$tmp/m12" linux-x86_64 "openfx-io-$plc" "$(printf 'git\tNatron\t%s\t%s' "$tmp/nat" "$c")" \
    "$(printf 'file\tdeb_1.orig.tar.xz\t%s\thttps://deb.debian.org/debian/pool/main/d/deb/deb_1.orig.tar.xz' "$(printf '%064d' 7)")" \
    "$(printf 'file\tMSYS2/x.src.tar.zst\t-\thttps://repo.msys2.org/mingw/sources/x.src.tar.zst')" \
    "$(printf 'file\tone.tar.gz\t%s\tfile://%s/up/one.tar.gz\t%s' "$one" "$tmp" "$onesize")"
if SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m12" > "$tmp/log" 2>&1 &&
    grep -q "^Natron's mirror has the 2 upstream files of the plug-in bundles" "$tmp/log" &&
    grep -q "^the plug-in folder's openfx-io-$plc/SOURCES-MANIFEST-linux-x86_64\.txt is not on SourceForge yet (" "$tmp/log"; then
    pass "staged -i: the upstream files on Natron's mirror, the folder not yet (said, not a failure)"
else
    fail "staged -i" "$(cat "$tmp/log")"
fi
mkdir -p "$tmp/sf-plug/openfx-io-$plc"; echo m > "$tmp/sf-plug/openfx-io-$plc/SOURCES-MANIFEST-linux-x86_64.txt"
rm "$tmp/sf-plug/MSYS2/x.src.tar.zst"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m12" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^not on Natron's mirror: MSYS2/x\.src\.tar\.zst$" "$tmp/log" && ! grep -q -e deb_1 -e "one\.tar\.gz" -e "stage and upload" "$tmp/log" &&
    grep -q "^the plug-in folder's openfx-io-$plc/SOURCES-MANIFEST-linux-x86_64\.txt is on SourceForge$" "$tmp/log"; then
    pass "staged -i: an upstream file missing on Natron's mirror fails"
else
    fail "staged -i, a missing file: status $s" "$(cat "$tmp/log")"
fi
echo x > "$tmp/sf-plug/MSYS2/x.src.tar.zst"
echo other > "$tmp/sf-plug/one.tar.gz"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m12" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^not on Natron's mirror: sha256-$one/one\.tar\.gz (its one\.tar\.gz has 6 bytes, the manifest gives $onesize)$" "$tmp/log"; then
    pass "staged -i: another content of that name, its sha256-<sha256>/ path missing"
else
    fail "staged -i, another content: status $s" "$(cat "$tmp/log")"
fi
# (SourceForge unreachable: said so, not "not on the mirror")
s=0; SOURCE_ARCHIVE_SF_RETRY=0 SOURCE_ARCHIVE_SF_DOWNLOAD=http://127.0.0.1:1 "$script" staged "$tmp/m12" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^cannot read from SourceForge (curl exit status 7): http://127\.0\.0\.1:1/MSYS2/x\.src\.tar\.zst; none of the 2 upstream files of the plug-in bundles was checked: run this again$" "$tmp/log" && ! grep -q "^not on Natron's mirror" "$tmp/log"; then
    pass "staged -i: SourceForge unreachable"
else
    fail "staged -i, unreachable: status $s" "$(cat "$tmp/log")"
fi
mkdir -p "$tmp/sf-plug/sha256-$one"; cp "$tmp/up/one.tar.gz" "$tmp/sf-plug/sha256-$one/"
if SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m12" > "$tmp/log" 2>&1; then
    pass "staged -i: another content of that name, at its sha256-<sha256>/ path"
else
    fail "staged -i, at its sha256 path" "$(cat "$tmp/log")"
fi
# (a Natron package and a plug-in bundle together; a bundle without a mirrored file)
manifest "$tmp/m13" linux-x86_64 "Natron-$c" "$(printf 'file\tone.tar.gz\t%s\tfile://%s/up/one.tar.gz' "$one" "$tmp")"
mkdir -p "$tmp/sf-plug/Natron-$c"; grep '^file' "$tmp/m13/SOURCES-MANIFEST.txt" > "$tmp/sf-plug/Natron-$c/SOURCES-MANIFEST-linux-x86_64.txt"
if SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m13" "$tmp/m12" > "$tmp/log" 2>&1 &&
    grep -q "^the mirror has the source of every Natron manifest$" "$tmp/log" && grep -q "^Natron's mirror has the 2 upstream files" "$tmp/log"; then
    pass "staged: a Natron package and a plug-in bundle"
else
    fail "staged, Natron and plug-in" "$(cat "$tmp/log")"
fi
rm "$tmp/sf-plug/Natron-$c/SOURCES-MANIFEST-linux-x86_64.txt"
s=0; SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m13" "$tmp/m12" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^Error: stage and upload the source first" "$tmp/log"; then pass "staged: a Natron folder missing, said so"; else fail "staged, Natron folder missing: status $s" "$(cat "$tmp/log")"; fi
if SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-plug "$script" staged "$tmp/m9u" > "$tmp/log" 2>&1 &&
    grep -q "^the plug-in bundles have no upstream file that Natron's mirrors keep" "$tmp/log"; then
    pass "staged -i: no mirrored file, said so"
else
    fail "staged -i, no mirrored file" "$(cat "$tmp/log")"
fi
# (over HTTP(S), with a stub curl: by the final HTTP code, not curl's exit status, which Apple's
# curl gets wrong with --retry; 404 and 410 missing; a 503 tried again one at a time, and the
# rest not checked once one is refused again; the Content-Length of the last response only)
mkdir -p "$tmp/bin-sfcurl"
cat > "$tmp/bin-sfcurl/curl" <<EOF
#!/bin/sh
for u; do :; done
echo "\$u" >> "$tmp/sfcurl.log"
n=\$(grep -cxF -- "\$u" "$tmp/sfcurl.log")
case \$u in
    *sha256-*|*busy*) printf 'HTTP/1.1 503 Service Unavailable\r\n\r\ncode=503\n' ;;
    *once*) if [ "\$n" -le 4 ]; then printf 'HTTP/1.1 503 Service Unavailable\r\n\r\ncode=503\n'; else printf 'HTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\ncode=200\n'; fi ;;
    *gone404*) printf 'HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\ncode=404\n' ;;
    *gone410*) printf 'HTTP/1.1 410 Gone\r\n\r\ncode=410\n' ;;
    *redirect*) printf 'HTTP/1.1 302 Found\r\nContent-Length: 5\r\nLocation: x\r\n\r\nHTTP/1.1 200 OK\r\n\r\ncode=200\n' ;;
    *) printf 'HTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\ncode=200\n' ;;
esac
exit 0
EOF
chmod +x "$tmp/bin-sfcurl/curl"
sfm() { # sfm DIR NAME...: a plug-in manifest of MSYS2 files NAME (unpinned)
    local d=$1 n l=()
    shift
    for n; do l+=("$(printf 'file\tMSYS2/%s\t-\thttps://repo.msys2.org/mingw/sources/%s' "$n" "$n")"); done
    manifest "$d" windows-x86_64 "openfx-io-$plc" "${l[@]}"
}
sfstaged() { : > "$tmp/sfcurl.log"; s=0; SOURCE_ARCHIVE_SF_RETRY=0 SOURCE_ARCHIVE_SF_DOWNLOAD=https://sf.invalid PATH="$tmp/bin-sfcurl:$PATH" "$script" staged "$@" > "$tmp/log" 2>&1 || s=$?; }
sfm "$tmp/m14" a.zst gone404.zst gone410.zst
sfstaged "$tmp/m14"
if [ "$s" = 1 ] && grep -q "^not on Natron's mirror: MSYS2/gone404\.zst$" "$tmp/log" && grep -q "^not on Natron's mirror: MSYS2/gone410\.zst$" "$tmp/log" &&
    ! grep -q -e "a\.zst" -e "cannot read" -e "stage and upload" "$tmp/log"; then
    pass "staged -i, HTTP: 404 and 410 missing (curl exiting 0)"
else
    fail "staged -i, HTTP 404/410: status $s" "$(cat "$tmp/log")"
fi
sfm "$tmp/m15" a.zst b-once.zst
sfstaged "$tmp/m15"
if [ "$s" = 0 ] && [ "$(grep -c "b-once" "$tmp/sfcurl.log")" = 5 ]; then pass "staged -i, HTTP: a 503 tried again one at a time"; else fail "staged -i, HTTP 503 once: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/sfcurl.log")"; fi
sfm "$tmp/m16" a.zst b-busy.zst c-busy.zst d-busy.zst
sfstaged "$tmp/m16"
if [ "$s" = 1 ] && grep -q "^cannot read from SourceForge (HTTP 503): MSYS2/b-busy\.zst$" "$tmp/log" &&
    grep -q "^SourceForge refused the requests above, and 2 more upstream files were not checked: run this again$" "$tmp/log" &&
    [ "$(grep -c "c-busy" "$tmp/sfcurl.log")" = 4 ] && [ "$(grep -c "b-busy" "$tmp/sfcurl.log")" = 8 ] && ! grep -q "not on Natron's mirror" "$tmp/log"; then
    pass "staged -i, HTTP: a lasting 503 stops the one-at-a-time pass"
else
    fail "staged -i, HTTP lasting 503: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/sfcurl.log")"
fi
manifest "$tmp/m17" windows-x86_64 "openfx-io-$plc" "$(printf 'file\tMSYS2/a-redirect.zst\t%s\thttps://x/a\t7' "$one")" "$(printf 'file\tMSYS2/b.zst\t%s\thttps://x/b\t7' "$one")"
sfstaged "$tmp/m17"
if [ "$s" = 1 ] && grep -q "^cannot read from SourceForge (HTTP 503): MSYS2/sha256-$one/b\.zst$" "$tmp/log" && ! grep -q -e "a-redirect" -e "not on Natron's mirror" "$tmp/log"; then
    pass "staged -i, HTTP: the size of the last response; a sha256 path refused is not missing"
else
    fail "staged -i, HTTP size and sha256 path: status $s" "$(cat "$tmp/log")"
fi

# --- the Linux SDK image (tools/docker/natron-sdk-rockylinux/build.sh, PREPARE_ONLY=1, on a copy of
# the tracked files it uses, committed): the SDK's SOURCES.txt at the root of SDK_HOME, where the
# archive made from the image has it, the manifest, and the label, in the final stage only
im=$tmp/image
mkdir -p "$im"
(cd "$root" && git ls-files -z tools/docker/natron-sdk-rockylinux tools/jenkins tools/license/source-archive.sh |
    tar --null -T - -cf -) | tar -C "$im" -xf -
git -C "$im" init -q
git -C "$im" add -A
git -C "$im" -c user.name=test -c user.email=test@example.com -c commit.gpgsign=false commit -q -m test
icommit=$(git -C "$im" rev-parse HEAD)
d=$im/tools/docker/natron-sdk-rockylinux
if PREPARE_ONLY=1 "$d/build.sh" arm64 > "$tmp/log" 2>&1 && "$d/split-stages.sh" "$d/Dockerfile" >> "$tmp/log" 2>&1; then
    expect "image: the SDK of the archive is /opt/Natron-sdk" "$d/Dockerfile.final" "^COPY --from=intermediate /opt/Natron-sdk /opt/Natron-sdk$"
    expect "image: SOURCES.txt at the root of the SDK" "$d/Dockerfile.final" "^COPY natron-sdk-sources/SOURCES\.txt /opt/Natron-sdk/SOURCES\.txt$"
    expect "image: the manifest" "$d/Dockerfile.final" "^COPY natron-sdk-sources/sources\.tar\.xz /opt/Natron-sdk\.sources\.tar\.xz$"
    expect "image: the label names the file and the folder" "$d/Dockerfile.final" \
        "^LABEL org\.natrongithub\.sdk\.sources=\"/opt/Natron-sdk/SOURCES\.txt: .*https://sourceforge\.net/projects/natron/files/Third_Party/Sources/Natron-$icommit/\"$"
    if grep -q natron-sdk-sources "$d"/Dockerfile.stage*; then fail "image: the sources in a stage (its cache would change with every commit)"; else pass "image: the sources in the final stage only"; fi
    expect "image: the SDK's SOURCES.txt, of this commit and arch" "$d/natron-sdk-sources/SOURCES.txt" "^Natron's linux-sdk-aarch64 build SDK, commit $icommit:$"
    n=$(tar -xJf "$d/natron-sdk-sources/sources.tar.xz" -O ./SOURCES-MANIFEST.txt | grep -c '^file' || true)
    if [ "$n" -ge 100 ]; then pass "image: the manifest lists the SDK's tarballs ($n)"; else fail "image: the manifest lists $n tarballs"; fi
else
    fail "image: build.sh PREPARE_ONLY=1" "$(cat "$tmp/log")"
fi

# --- prune: only the folders of commits without packages; never an upstream file
printf '%s\n' "10 one.tar.gz" "10 Natron-aaaa111/Natron-aaaa111-src.tar.xz" "10 Natron-bbbb222/Natron-bbbb222-src.tar.xz" \
    "10 Natron-bbbb222/SOURCES-MANIFEST-linux-x86_64.txt" > "$tmp/plist"
"$script" prune -L "$tmp/plist" aaaa > "$tmp/log" 2>&1 || fail "prune" "$(cat "$tmp/log")"
expect "prune: an unpublished commit's folder" "$tmp/log" "^rmdir /home/frs/project/natron/Third_Party/Sources/Natron-bbbb222$"
expect "prune: its files" "$tmp/log" "^rm /home/frs/project/natron/Third_Party/Sources/Natron-bbbb222/SOURCES-MANIFEST-linux-x86_64\.txt$"
if grep -q -e "aaaa" -e "one.tar.gz" "$tmp/log"; then fail "prune: a published folder or an upstream file" "$(cat "$tmp/log")"; else pass "prune keeps the published folders and the upstream files"; fi
# the plug-in repositories' folders (with a manifest), never another folder of that form
p1=openfx-io-1111111111111111111111111111111111111111
p2=openfx-gmic-2222222222222222222222222222222222222222
printf '%s\n' "10 $p1/$p1-src.tar.xz" "10 $p1/SOURCES-MANIFEST-linux-x86_64.txt" "10 $p2/SOURCES-MANIFEST-windows-x86_64.txt" \
    "10 CImg-3333333333333333333333333333333333333333/CImg.h" "10 sha256-$(printf '%064d' 4)/x.tar.gz" >> "$tmp/plist"
"$script" prune -L "$tmp/plist" aaaa 2222222 > "$tmp/log" 2>&1 || fail "prune plug-ins" "$(cat "$tmp/log")"
expect "prune: an unpublished plug-in commit's folder" "$tmp/log" "^rmdir /home/frs/project/natron/Third_Party/Sources/$p1$"
expect "prune: its files" "$tmp/log" "^rm /home/frs/project/natron/Third_Party/Sources/$p1/$p1-src\.tar\.xz$"
if [ "$(grep -c "^rm .*/$p1/$p1-src\.tar\.xz$" "$tmp/log")" = 1 ]; then pass "prune: each file once"; else fail "prune: duplicates" "$(cat "$tmp/log")"; fi
# the folder names are strings, not regular expressions: open.fx-<c> would match openXfx-<c>
p3=open.fx-3333333333333333333333333333333333333333
p4=openXfx-3333333333333333333333333333333333333333
printf '%s\n' "10 $p3/SOURCES-MANIFEST-linux-x86_64.txt" "10 $p4/SOURCES-MANIFEST-linux-x86_64.txt" > "$tmp/plist2"
"$script" prune -L "$tmp/plist2" aaaa > "$tmp/log2" 2>&1 || fail "prune: names with a dot" "$(cat "$tmp/log2")"
if [ "$(grep -c "^rm .*/$p4/SOURCES-MANIFEST-linux-x86_64\.txt$" "$tmp/log2")" = 1 ]; then pass "prune: a folder name is a string"; else fail "prune: a folder name used as a regular expression" "$(cat "$tmp/log2")"; fi
if grep -q -e "$p2" -e CImg -e sha256- "$tmp/log"; then fail "prune: a published plug-in folder, or a folder without a manifest" "$(cat "$tmp/log")"; else pass "prune keeps the published plug-in folders and the other folders"; fi
s=0; "$script" prune -L "$tmp/plist" > /dev/null 2>&1 || s=$?
[ "$s" = 1 ] && pass "prune needs the published commits" || fail "prune without commits: status $s"

# --- the copy on GitHub, with a fake gh (no network): each release is a directory of $tmp/gh, its
# assets its files; "gh release upload" of an existing name fails, as without --clobber. Every
# write is logged in $tmp/gh.log ("<tag> create|upload|delete <name>"). $tmp/gh/<tag>.dates:
# the dates of the assets (prune), "<name> <date>" lines (default 2026-12-18T00:00:00Z);
# $tmp/gh/<tag>.starter: the names of its incomplete assets (state "starter", an upload cut
# short; its updatedAt: its date). GH_FAKE_RACE: the upload of that asset fails after another
# "job" uploaded it (other bytes with GH_FAKE_RACE_OTHER); GH_FAKE_FINISH: an incomplete asset
# becomes complete at the second read of its state (another job's upload in progress);
# GH_FAKE_CORRUPT: that asset is stored truncated, as "uploaded"; GH_FAKE_LIMIT: a release
# refuses an asset past that number; GH_FAKE_429: the first upload is refused for the rate
# limits (every upload with GH_FAKE_429_ALL); GH_FAKE_GONE: the deletion of that asset fails, another job having deleted it;
# GH_FAKE_502: the first upload of that asset fails with an HTTP 502 after leaving it incomplete
# (complete with GH_FAKE_502_DONE: the server finished it; another job's complete asset with
# GH_FAKE_502_OTHER); GH_FAKE_HIDE: the first upload of that asset fails with an HTTP 404 while
# another job's upload of it is in progress, which the next listing leaves out (complete in the
# one after; with GH_FAKE_HIDE_ALL, every upload of it fails so, and no listing has it);
# GH_FAKE_403_UPLOAD: the upload of that asset is refused (HTTP 403), nothing stored. "gh api repos/{owner}/{repo}/commits/TAG": the commit in $tmp/gh.tags/TAG
# (a tag that exists). "create" also logs its options ("<tag> create-options <options>"); it fails
# with GH_FAKE_CREATE_FAIL, and with --target when GH_FAKE_403_TARGET is set (GITHUB_TOKEN).
# GH_FAKE_REPOS: one such tree per repository instead, GH_FAKE_REPOS/<owner>/<name> (GH_REPO's),
# with its own .log and .tags; <tag>.draft marks a draft release (list --json isDraft); "release
# download TAG -p GLOB -D DIR" copies the assets that GLOB matches, and fails if none does;
# GH_FAKE_LIST_FAIL: "release list" fails; GH_FAKE_DOWNLOAD_FAIL: "release download" fails.
cat > "$tmp/bin/gh" <<'EOF'
#!/bin/bash
r=$GH_FAKE
if [ -n "${GH_FAKE_REPOS:-}" ]; then r=$GH_FAKE_REPOS/${GH_REPO:?the fake gh needs GH_REPO}; mkdir -p "${r%/*}"; fi
if [ "$1" = api ]; then
    case $2 in "repos/{owner}/{repo}/commits/"*) ;; *) exit 1 ;; esac
    t=${2##*/}
    [ -f "$r.tags/$t" ] || { echo "HTTP 404: No commit found for SHA: $t" >&2; exit 1; }
    cat "$r.tags/$t"; exit 0
fi
[ "$1" = release ] || exit 1
case $2 in
    list)
        [ -z "${GH_FAKE_LIST_FAIL:-}" ] || { echo "HTTP 401: Bad credentials" >&2; exit 1; }
        for d in "$r"/*/; do
            [ -d "$d" ] || continue
            t=$(basename "$d")
            case "$*" in *isDraft*) if [ -e "$r/$t.draft" ]; then echo "$t true"; else echo "$t false"; fi ;; *) echo "$t" ;; esac
        done
        exit 0 ;;
esac
cmd=$2 tag=$3
shift 3
state() { if grep -qxF -- "$1" "$r/$tag.starter" 2> /dev/null; then echo starter; else echo uploaded; fi; }
case $cmd in
    view)
        [ -d "$r/$tag" ] || exit 1
        case "$*" in
            *updatedAt*)
                if [ -n "${GH_FAKE_FINISH:-}" ]; then
                    if [ -e "$r.finish" ]; then : > "$r/$tag.starter"; else touch "$r.finish"; fi
                fi
                for f in "$r/$tag"/*; do [ -f "$f" ] || continue
                    if [ "${f##*/}" = "${GH_FAKE_HIDE:-}" ] && { [ -n "${GH_FAKE_HIDE_ALL:-}" ] || [ -e "$r.hide" ]; }; then rm -f "$r.hide"; continue; fi
                    d=$(awk -v n="${f##*/}" '$1 == n { print $2 }' "$r/$tag.dates" 2> /dev/null)
                    echo "$(state "${f##*/}") ${d:-2026-12-18T00:00:00Z} sha256:$(shasum -a 256 "$f" | cut -d' ' -f1) ${f##*/}"; done ;;
            *digest*) for f in "$r/$tag"/*; do [ -f "$f" ] || continue
                          printf '%s %s sha256:%s %s\n' "$(state "${f##*/}")" "$(wc -c < "$f" | tr -d ' ')" \
                              "$(shasum -a 256 "$f" | cut -d' ' -f1)" "${f##*/}"; done ;;
            *createdAt*) for f in "$r/$tag"/*; do [ -f "$f" ] || continue
                          d=$(awk -v n="${f##*/}" '$1 == n { print $2 }' "$r/$tag.dates" 2> /dev/null)
                          echo "${d:-2026-12-18T00:00:00Z} ${f##*/}"; done ;;
            *--json*) for f in "$r/$tag"/*; do [ -f "$f" ] && echo "${f##*/}"; done ;;
        esac ;;
    create)
        [ ! -d "$r/$tag" ] || exit 1
        mkdir -p "$r"
        [ -z "${GH_FAKE_CREATE_FAIL:-}" ] || { echo "HTTP 422: Validation Failed" >&2; exit 1; }
        case " $* " in *" --target "*)
            [ -z "${GH_FAKE_403_TARGET:-}" ] || { echo "HTTP 403: Resource not accessible by integration" >&2; exit 1; } ;;
        esac
        mkdir "$r/$tag"; echo "$tag create" >> "$r.log"
        o=()
        while [ $# -gt 0 ]; do case $1 in --title|--notes) shift 2 ;; *) o+=("$1"); shift ;; esac; done
        echo "$tag create-options ${o[*]}" >> "$r.log" ;;
    upload)
        [ -d "$r/$tag" ] || exit 1
        if [ -n "${GH_FAKE_429_ALL:-}" ] || { [ -n "${GH_FAKE_429:-}" ] && [ ! -e "$r.429" ]; }; then
            touch "$r.429"; echo "HTTP 403: You have exceeded a secondary rate limit" >&2; exit 1
        fi
        for f; do
            n=${f##*/}
            if [ "$n" = "${GH_FAKE_502:-}" ] && [ ! -e "$r.502" ]; then
                touch "$r.502"
                if [ -n "${GH_FAKE_502_OTHER:-}" ]; then echo "another job's bytes" > "$r/$tag/$n"
                elif [ -n "${GH_FAKE_502_DONE:-}" ]; then cp "$f" "$r/$tag/$n"; else head -c 1 "$f" > "$r/$tag/$n"; echo "$n" >> "$r/$tag.starter"; fi
                echo "HTTP 502: Bad Gateway" >&2; exit 1
            fi
            if [ "$n" = "${GH_FAKE_403_UPLOAD:-}" ]; then echo "HTTP 403: Resource not accessible by integration" >&2; exit 1; fi
            if [ "$n" = "${GH_FAKE_HIDE:-}" ] && { [ -n "${GH_FAKE_HIDE_ALL:-}" ] || [ ! -e "$r.hidden" ]; }; then
                touch "$r.hidden" "$r.hide"; echo "another job's bytes" > "$r/$tag/$n"
                echo "HTTP 404: Not Found (https://uploads.github.com/repos/o/r/releases/1/assets?label=&name=$n)" >&2; exit 1
            fi
            if [ "$(find "$r/$tag" -type f | wc -l)" -ge "${GH_FAKE_LIMIT:-1000}" ]; then echo "HTTP 422: Validation Failed" >&2; exit 1; fi
            if [ "$n" = "${GH_FAKE_RACE:-}" ]; then
                if [ -n "${GH_FAKE_RACE_OTHER:-}" ]; then echo "another job's bytes" > "$r/$tag/$n"; else cp "$f" "$r/$tag/$n"; fi
                exit 1
            fi
            [ ! -e "$r/$tag/$n" ] || { echo "asset under the same name already exists: $n" >&2; exit 1; }
            if [ "$n" = "${GH_FAKE_CORRUPT:-}" ]; then head -c 1 "$f" > "$r/$tag/$n"; else cp "$f" "$r/$tag/$n"; fi
            echo "$tag upload $n" >> "$r.log"
        done ;;
    download)
        [ -d "$r/$tag" ] || exit 1
        [ -z "${GH_FAKE_DOWNLOAD_FAIL:-}" ] || { echo "HTTP 502: Bad Gateway" >&2; exit 1; }
        g='' o=.
        while [ $# -gt 0 ]; do case $1 in -p) g=$2; shift 2 ;; -D) o=$2; shift 2 ;; *) shift ;; esac; done
        mkdir -p "$o"
        n=0
        for f in "$r/$tag"/*; do
            # shellcheck disable=SC2053 # a glob
            [ -f "$f" ] && [[ ${f##*/} == $g ]] || continue
            cp "$f" "$o/"; n=$((n + 1))
        done
        [ "$n" -gt 0 ] || { echo "no assets match the file pattern" >&2; exit 1; } ;;
    delete-asset)
        if [ "$1" = "${GH_FAKE_GONE:-}" ]; then rm -f "$r/$tag/$1"; exit 1; fi
        rm "$r/$tag/$1" && echo "$tag delete $1" >> "$r.log"
        if [ -f "$r/$tag.starter" ]; then grep -vxF -- "$1" "$r/$tag.starter" > "$r/$tag.s" || true; mv "$r/$tag.s" "$r/$tag.starter"; fi ;;
    *) exit 1 ;;
esac
EOF
chmod +x "$tmp/bin/gh"
export GH_FAKE=$tmp/gh SOURCE_ARCHIVE_GH_PACE=0 SOURCE_ARCHIVE_GH_RETRY=0 SOURCE_ARCHIVE_GH_WAIT=0
mkdir -p "$tmp/gh"
: > "$tmp/gh.log"
u=natron-sources-upstream-1
s=0; "$script" publish -n "$tmp/nat" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "every source of the manifests is on GitHub" "$tmp/log"; then pass "publish: staged, uploaded and checked"; else fail "publish: status $s" "$(cat "$tmp/log")"; fi
expect "publish: the uploads checked against the staged files" "$tmp/log" "^uploaded 11 files to GitHub \(0 already there\), checked$"
if grep -q "Upload it with" "$tmp/log"; then fail "publish: stage's upload hint, although publish uploads" "$(cat "$tmp/log")"; else pass "publish: no upload hint"; fi
for a in "$u/one.tar.gz" "$u/two.tar.gz" "$u/MSYS2+2Fthree.src.tar.zst" "$u/MacPorts+2Fp+2Ffour.tar.gz" "$u/git+2Fsub-$sc.tar.xz" \
    "natron-sources/Natron-$c-src.tar.xz" "natron-sources/Natron-$c-sources-windows-x86_64.tar.xz" \
    "natron-sources/Natron-$c-SOURCES-MANIFEST-linux-x86_64.txt"; do
    if [ -s "$tmp/gh/$a" ]; then pass "publish: $a"; else fail "publish: no $a" "$(cd "$tmp/gh" && find . -type f)"; fi
done
if cmp -s "$tmp/gh/$u/MacPorts+2Fp+2Ffour.tar.gz" "$tmp/up/four.tar.gz"; then pass "publish: an upstream file, as is"; else fail "publish: four.tar.gz differs"; fi
if [ "$(grep -n "upload Natron-" "$tmp/gh.log" | head -1 | cut -d: -f1)" -gt "$(grep -n "upload .*+2F" "$tmp/gh.log" | tail -1 | cut -d: -f1)" ]; then
    pass "publish: the package's folder after the upstream files"
else
    fail "publish: upload order" "$(cat "$tmp/gh.log")"
fi
# again, with the unpinned file gone upstream: nothing is uploaded or downloaded (its digest)
mv "$tmp/up/three.src.tar.zst" "$tmp/up/three.away"
: > "$tmp/gh.log"
s=0; "$script" publish -n "$tmp/nat" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ ! -s "$tmp/gh.log" ]; then pass "publish again: nothing replaced, an unpinned file not downloaded"; else fail "publish again: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"; fi
mv "$tmp/up/three.away" "$tmp/up/three.src.tar.zst"
# stage -G by hand prints the upload command; -q (publish's) doesn't
s=0; "$script" stage -G -n "$tmp/nat" -o "$tmp/st-g" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^Staged in $tmp/st-g what GitHub lacks\. Upload it with: .* upload " "$tmp/log"; then pass "stage -G: the upload hint"; else fail "stage -G: status $s" "$(cat "$tmp/log")"; fi
s=0; "$script" stage -G -q -n "$tmp/nat" -o "$tmp/st-gq" "$tmp/m1" "$tmp/m2" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && ! grep -q "Upload it with" "$tmp/log"; then pass "stage -G -q: no upload hint"; else fail "stage -G -q: status $s" "$(cat "$tmp/log")"; fi
# check -G: a missing asset; another content of the same size, which publish then puts at its
# sha256-<sha256>/ path
mv "$tmp/gh/$u/one.tar.gz" "$tmp/one.away"
s=0; "$script" check -G "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "missing on GitHub: one.tar.gz" "$tmp/log"; then pass "check -G: a missing asset"; else fail "check -G missing: status $s" "$(cat "$tmp/log")"; fi
head -c "$(wc -c < "$tmp/one.away")" /dev/zero > "$tmp/gh/$u/one.tar.gz"
one=$(sha "$tmp/up/one.tar.gz")
s=0; "$script" check -G "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "missing on GitHub: sha256-$one/one.tar.gz" "$tmp/log"; then pass "check -G: another content of the same size"; else fail "check -G sha256: status $s" "$(cat "$tmp/log")"; fi
s=0; "$script" publish -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && cmp -s "$tmp/gh/$u/sha256-$one+2Fone.tar.gz" "$tmp/up/one.tar.gz"; then
    pass "publish: another content of the same size goes to its sha256- path"
else
    fail "publish sha256-: status $s" "$(cat "$tmp/log")" "$(ls "$tmp/gh/$u")"
fi
rm "$tmp/gh/$u/sha256-$one+2Fone.tar.gz"
mv "$tmp/one.away" "$tmp/gh/$u/one.tar.gz"
# an incomplete asset (an upload cut short, older than 30 minutes): missing for check -G, deleted
# and sent again by publish
echo t > "$tmp/gh/$u/two.tar.gz"; echo two.tar.gz > "$tmp/gh/$u.starter"; echo "two.tar.gz 2026-12-01T00:00:00Z" > "$tmp/gh/$u.dates"
s=0; "$script" check -G "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "missing on GitHub: two.tar.gz" "$tmp/log"; then pass "check -G: an incomplete asset is missing"; else fail "check -G starter: status $s" "$(cat "$tmp/log")"; fi
: > "$tmp/gh.log"
s=0; "$script" publish -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && cmp -s "$tmp/gh/$u/two.tar.gz" "$tmp/up/two.tar.gz" && grep -qx "$u delete two.tar.gz" "$tmp/gh.log"; then
    pass "publish: an incomplete asset deleted and uploaded again"
else
    fail "publish starter: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"
fi
# two jobs at once: the other's upload of two.tar.gz is in progress (incomplete, 10 minutes old),
# and complete at the next read: left as it is
cp "$tmp/up/two.tar.gz" "$tmp/gh/$u/two.tar.gz"; echo two.tar.gz > "$tmp/gh/$u.starter"; echo "two.tar.gz 2026-12-19T23:50:00Z" > "$tmp/gh/$u.dates"
rm -f "$tmp/gh.finish"; : > "$tmp/gh.log"
s=0; SOURCE_ARCHIVE_NOW=1797724800 GH_FAKE_FINISH=1 "$script" publish -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && ! grep -q delete "$tmp/gh.log" && grep -q "maybe another job's upload: again in 0 s" "$tmp/log" &&
    grep -q "^two.tar.gz: already on $u (uploaded meanwhile)$" "$tmp/log"; then
    pass "publish: another job's upload in progress, waited for, not deleted"
else
    fail "publish: an upload in progress: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"
fi
# the same, still incomplete after every wait: deleted and sent again
echo t > "$tmp/gh/$u/two.tar.gz"; echo two.tar.gz > "$tmp/gh/$u.starter"; : > "$tmp/gh.log"
s=0; SOURCE_ARCHIVE_NOW=1797724800 SOURCE_ARCHIVE_GH_WAIT="0 0" "$script" publish -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ "$(grep -c "maybe another job's upload" "$tmp/log")" = 2 ] && grep -qx "$u delete two.tar.gz" "$tmp/gh.log" &&
    cmp -s "$tmp/gh/$u/two.tar.gz" "$tmp/up/two.tar.gz"; then
    pass "publish: an incomplete asset that stays so, deleted after the waits"
else
    fail "publish: an incomplete asset after the waits: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"
fi
rm -f "$tmp/gh/$u.dates"
# a release tag: the package's folder on the release of its sources, sources-<tag>, which the
# maintainer creates when tagging (create-sources-release: a pre-release at the tag's commit, which
# must exist), never CI; never on the tag's own release; the upstream files shared
mkdir "$tmp/td" "$tmp/gh.tags"
: > "$tmp/gh.log"
s=0; RUNNER_TEMP='' TMPDIR=$tmp/td "$script" publish -t v9.9.9 -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "no release sources-v9.9.9.*create-sources-release v9.9.9" "$tmp/log" && [ ! -s "$tmp/gh.log" ]; then
    pass "publish -t: without the release of its sources, fails at once, creating and uploading nothing"
else
    fail "publish -t without sources-<tag>: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"
fi
# (stage fails in its first step, the listing of GitHub, before any download: its only output)
if [ "$(wc -l < "$tmp/log" | tr -d ' ')" = 1 ]; then pass "publish -t without sources-<tag>: fails before staging anything"; else fail "publish -t without sources-<tag>: not at once" "$(cat "$tmp/log")"; fi
if [ -z "$(ls -A "$tmp/td")" ]; then pass "publish: a failed publish leaves no staging directory"; else fail "publish: left behind" "$(ls -A "$tmp/td")"; fi
s=0; "$script" check -G -t v9.9.9 "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "no release sources-v9.9.9" "$tmp/log"; then pass "check -G -t: without the release of its sources, its message"; else fail "check -G -t: status $s" "$(cat "$tmp/log")"; fi
s=0; "$script" create-sources-release v9.9.9 > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "no tag v9.9.9: tag the release first" "$tmp/log" && [ ! -d "$tmp/gh/sources-v9.9.9" ]; then
    pass "create-sources-release: not without the tag"
else
    fail "create-sources-release without its tag: status $s" "$(cat "$tmp/log")"
fi
tc=$(printf '%040d' 9)
echo "$tc" > "$tmp/gh.tags/v9.9.9"
# (CI's GITHUB_TOKEN: a tag at an older commit refused, HTTP 403, which gh_retry doesn't retry)
s=0; GH_FAKE_403_TARGET=1 "$script" create-sources-release v9.9.9 > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "run this with gh logged in as a maintainer" "$tmp/log" && [ ! -d "$tmp/gh/sources-v9.9.9" ]; then
    pass "create-sources-release: a tag refused (HTTP 403), what to do"
else
    fail "create-sources-release 403: status $s" "$(cat "$tmp/log")"
fi
: > "$tmp/gh.log"
s=0; "$script" create-sources-release v9.9.9 > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ -d "$tmp/gh/sources-v9.9.9" ]; then pass "create-sources-release"; else fail "create-sources-release: status $s" "$(cat "$tmp/log")"; fi
expect "create-sources-release: a pre-release (never the latest) at the tag's commit" "$tmp/gh.log" "^sources-v9\.9\.9 create-options --prerelease --target $tc$"
s=0; "$script" create-sources-release v9.9.9 > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "already there" "$tmp/log"; then pass "create-sources-release: again, nothing to do"; else fail "create-sources-release again: status $s" "$(cat "$tmp/log")"; fi
: > "$tmp/gh.log"
s=0; "$script" publish -t v9.9.9 -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ -s "$tmp/gh/sources-v9.9.9/Natron-$c-src.tar.xz" ] && [ ! -e "$tmp/gh/v9.9.9" ] && ! grep -q "natron-sources \| create" "$tmp/gh.log"; then
    pass "publish -t: the folder on sources-<tag>, not on the tag's release, nothing created, the upstream files already there"
else
    fail "publish -t: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"
fi
: > "$tmp/gh.log"
s=0; "$script" publish -t v9.9.9 -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ ! -s "$tmp/gh.log" ]; then pass "publish -t: again, nothing to do"; else fail "publish -t again: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"; fi
# (an upstream release that can't be created: the command to create it by hand, also with
# /bin/bash 3.2, whose set -u takes an empty array for unset)
mkdir -p "$tmp/gh-empty" "$tmp/gh-empty-tree/MSYS2"
echo x > "$tmp/gh-empty-tree/MSYS2/x-1.src.tar.zst"
s=0; GH_FAKE=$tmp/gh-empty GH_FAKE_CREATE_FAIL=1 /bin/bash "$script" upload "$tmp/gh-empty-tree" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -qF "create it by hand (gh release create natron-sources-upstream-1 --prerelease)" "$tmp/log"; then
    pass "upload: a release that can't be created, the command to create it (under /bin/bash)"
else
    fail "upload, a release that can't be created: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$tmp/gh-empty" "$tmp/gh-empty-tree" "$tmp/gh-empty.log"
for t in natron-sources sources-v9.9.9 natron_testing; do
    s=0; "$script" publish -t "$t" -n "$tmp/nat" "$tmp/m1" > "$tmp/log" 2>&1 || s=$?
    if [ "$s" = 1 ] && grep -q "not a release tag" "$tmp/log"; then pass "publish -t $t: refused, not a release tag"; else fail "publish -t $t: status $s" "$(cat "$tmp/log")"; fi
done
if [ "$("$script" sources-release v2.6.0)" = sources-v2.6.0 ]; then pass "sources-release: sources-<tag>"; else fail "sources-release v2.6.0: $("$script" sources-release v2.6.0 2>&1)"; fi

# the name of a release's sources is never taken for a Natron release: no workflow's tag filter
# matches it (a push of its tag, which gh release create makes, would start release builds), and
# the release-tag parsers refuse it
# tag_filters NAME: the workflows whose "tags:" filters match the tag NAME (GitHub's * matches
# every character but /, as the shell's here; no filter is a negation)
tag_filters() {
    local wf pat
    for wf in "$here"/../../.github/workflows/*.yml; do
        while read -r pat; do
            # shellcheck disable=SC2053 # a pattern
            [[ "$1" != $pat ]] || echo "${wf##*/}:$pat"
        done < <(awk '/^ *tags:/ { on = 1; next } on && /^ *- / { sub(/^ *- */, ""); gsub(/["\047]/, ""); print; next } { on = 0 }' "$wf")
    done
}
# (the filters are read: a release tag and a pre-release tag match them)
if grep -qx 'ci\.yml:v\*' <<< "$(tag_filters v2.6.0)" && grep -q '^linux_packages\.yml:' <<< "$(tag_filters v2.6.0-rc1)"; then
    pass "the workflows' tag filters are read"
else
    fail "the workflows' tag filters not read" "$(tag_filters v2.6.0-rc1)"
fi
for t in v2.6.0 v2.6.0-rc1 v2.6.0-beta.2 v2.6.0-alpha1 v2.6.0-RC1; do
    srel=$("$script" sources-release "$t")
    hits=$(tag_filters "$srel")
    if [ -z "$hits" ]; then pass "$srel: no workflow's tag filter"; else fail "$srel: matched by" "$hits"; fi
    case $srel in v[0-9]*) fail "$srel: taken for a release tag (v[0-9]*)" ;; *) pass "$srel: not a v[0-9]* tag" ;; esac
    # shellcheck source=SCRIPTDIR/../jenkins/release-ref.sh
    if (source "$here/../jenkins/release-ref.sh" && natron_release_tag "$srel") > /dev/null 2>&1; then
        fail "$srel: natron_release_tag takes it for a release"
    else
        pass "$srel: not a release for natron_release_tag"
    fi
done

# upload of a tree staged by hand (for instance while SourceForge refuses uploads): names with "+" and a sha256- folder, a new
# upstream release when one is full, an asset uploaded meanwhile by another job, a request
# refused for the rate limits
t=$tmp/tree/Third_Party/Sources
mkdir -p "$t/MSYS2" "$t/MacPorts/q/sha256-$(printf '%064d' 1)" "$t/Natron-$c" "$t/git"
echo plus > "$t/MSYS2/qt5-base-5.15+kde+r9-1.src.tar.zst"
echo seven > "$t/MacPorts/q/sha256-$(printf '%064d' 1)/seven.tar.gz"
echo snapshot > "$t/git/snap-1.tar.xz"
echo eight > "$t/eight.tar.gz"
echo m > "$t/Natron-$c/SOURCES-MANIFEST-macos-arm64.txt"
rm -rf "$tmp/gh" "$tmp/gh.429"; mkdir "$tmp/gh"; : > "$tmp/gh.log"
s=0; SOURCE_ARCHIVE_GH_MAX_ASSETS=3 GH_FAKE_RACE=git+2Fsnap-1.tar.xz GH_FAKE_RACE_OTHER=1 GH_FAKE_429=1 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ]; then pass "upload"; else fail "upload: status $s" "$(cat "$tmp/log")"; fi
if [ -s "$tmp/gh/natron-sources/Natron-$c-SOURCES-MANIFEST-macos-arm64.txt" ]; then pass "upload: a package's folder on natron-sources"
else fail "upload: the folder" "$(cd "$tmp/gh" && find . -type f)"; fi
ls "$tmp/gh"/natron-sources-upstream-*/ > "$tmp/assets" 2> /dev/null || true
expect "upload: \"+\" and \"/\" written +2B and +2F" "$tmp/assets" "^MSYS2\+2Fqt5-base-5\.15\+2Bkde\+2Br9-1\.src\.tar\.zst$"
expect "upload: a sha256- folder" "$tmp/assets" "^MacPorts\+2Fq\+2Fsha256-0{63}1\+2Fseven\.tar\.gz$"
if [ "$(find "$tmp/gh/natron-sources-upstream-1" -type f | wc -l | tr -d ' ')" = 3 ] &&
    [ "$(find "$tmp/gh/natron-sources-upstream-2" -type f | wc -l | tr -d ' ')" = 1 ]; then
    pass "upload: a new upstream release when the newest is full"
else
    fail "upload: releases" "$(cd "$tmp/gh" && find . -type f)"
fi
expect "upload: an asset uploaded meanwhile by another job, other bytes, is left" "$tmp/log" "^git\+2Fsnap-1\.tar\.xz: already on natron-sources-upstream-[0-9]+ \(uploaded meanwhile\)$"
expect "upload: only what this run uploaded is checked" "$tmp/log" "^uploaded 4 files to GitHub \(1 already there\), checked$"
expect "upload: a request refused for the rate limits, again" "$tmp/log" "GitHub refused or failed \(above\): again in 0 s$"
: > "$tmp/gh.log"
SOURCE_ARCHIVE_GH_MAX_ASSETS=3 "$script" upload "$t" > "$tmp/log" 2>&1 || fail "upload again" "$(cat "$tmp/log")"
if [ ! -s "$tmp/gh.log" ] && grep -qx "uploaded 0 files to GitHub (5 already there)" "$tmp/log"; then pass "upload again: every file found, new names included"; else fail "upload again" "$(cat "$tmp/log")" "$(cat "$tmp/gh.log")"; fi
# the default waits of a request that GitHub keeps refusing: 1, 5, 15, then 60 minutes (a
# rate-limit window), then the job fails (sleep stubbed: it logs its seconds)
mkdir -p "$tmp/bin-sleep"
# shellcheck disable=SC2016 # the stub's own $1
printf '#!/bin/sh\necho "$1" >> "%s/sleeps"\n' "$tmp" > "$tmp/bin-sleep/sleep"
chmod +x "$tmp/bin-sleep/sleep"
rm -rf "$tmp/gh" "$tmp/sleeps"; mkdir "$tmp/gh"
s=0; env -u SOURCE_ARCHIVE_GH_RETRY PATH="$tmp/bin-sleep:$PATH" GH_FAKE_429_ALL=1 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ "$(grep -v '^0$' "$tmp/sleeps" | head -4 | tr '\n' ' ')" = "60 300 900 3600 " ]; then
    pass "upload: a request refused for the rate limits, again after 1, 5, 15 and 60 minutes, then fails"
else
    fail "upload: the default retry waits: status $s" "$(cat "$tmp/sleeps" 2> /dev/null)" "$(tail -5 "$tmp/log")"
fi
# this job's own upload cut short by a server error (incomplete, then refused when tried again):
# repaired at once, without the waits for another job's upload; or completed by the server anyway
rm -rf "$tmp/gh" "$tmp/gh.502"; mkdir "$tmp/gh"; : > "$tmp/gh.log"
s=0; SOURCE_ARCHIVE_GH_WAIT=999 GH_FAKE_502=eight.tar.gz "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && ! grep -q "maybe another job" "$tmp/log" && grep -q "^eight.tar.gz: an incomplete asset on .*, this job's): deleting it" "$tmp/log" &&
    cmp -s "$tmp/gh/$u/eight.tar.gz" "$t/eight.tar.gz" && [ ! -s "$tmp/gh/$u.starter" ]; then
    pass "upload: its own upload cut short, repaired at once"
else
    fail "upload: its own cut short: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$tmp/gh" "$tmp/gh.502"; mkdir "$tmp/gh"
s=0; SOURCE_ARCHIVE_GH_WAIT=999 GH_FAKE_502=eight.tar.gz GH_FAKE_502_DONE=1 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^eight.tar.gz: uploaded (the server completed it)$" "$tmp/log" &&
    grep -q "^uploaded 5 files to GitHub (0 already there), checked$" "$tmp/log"; then
    pass "upload: its own upload that the server completed, counted and checked"
else
    fail "upload: completed by the server: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$tmp/gh" "$tmp/gh.502"; mkdir "$tmp/gh"
s=0; SOURCE_ARCHIVE_GH_WAIT=999 GH_FAKE_502=eight.tar.gz GH_FAKE_502_OTHER=1 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^eight.tar.gz: already on .* (uploaded meanwhile)$" "$tmp/log" &&
    grep -q "^uploaded 4 files to GitHub (1 already there), checked$" "$tmp/log"; then
    pass "upload: a retried upload that finds another job's content: not taken for its own"
else
    fail "upload: retried, another job's asset: status $s" "$(cat "$tmp/log")"
fi
# another job's upload in progress, which GitHub doesn't list yet (its HTTP 404 to this one's):
# sent again after a wait, then left as that job's once listed; still not listed after the last
# wait: fails; another refusal (HTTP 403) of an asset that isn't listed: fails at once
rm -rf "$tmp/gh" "$tmp/gh.hide" "$tmp/gh.hidden"; mkdir "$tmp/gh"
s=0; GH_FAKE_HIDE=eight.tar.gz "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^eight.tar.gz: not on $u, maybe another job's upload in progress: again in 0 s$" "$tmp/log" &&
    grep -q "^eight.tar.gz: already on $u (uploaded meanwhile)$" "$tmp/log" &&
    grep -q "^uploaded 4 files to GitHub (1 already there), checked$" "$tmp/log"; then
    pass "upload: another job's upload in progress, not listed yet: waited for"
else
    fail "upload: an unlisted upload in progress: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$tmp/gh" "$tmp/gh.hide" "$tmp/gh.hidden"; mkdir "$tmp/gh"
s=0; SOURCE_ARCHIVE_GH_WAIT="0 0" GH_FAKE_HIDE=eight.tar.gz GH_FAKE_HIDE_ALL=1 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ "$(grep -c "^eight.tar.gz: not on $u, maybe another job's upload in progress" "$tmp/log")" = 2 ] &&
    grep -q "cannot upload eight.tar.gz to the release $u" "$tmp/log"; then
    pass "upload: an asset still not listed after the last wait: fails"
else
    fail "upload: not listed, no wait left: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$tmp/gh" "$tmp/gh.hide" "$tmp/gh.hidden"; mkdir "$tmp/gh"
s=0; SOURCE_ARCHIVE_GH_WAIT="0 0" GH_FAKE_403_UPLOAD=eight.tar.gz "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && ! grep -q "maybe another job's upload in progress" "$tmp/log" &&
    grep -q "HTTP 403: Resource not accessible by integration" "$tmp/log" && grep -q "cannot upload eight.tar.gz to the release $u" "$tmp/log"; then
    pass "upload: another refusal of an asset that isn't listed: fails at once"
else
    fail "upload: an HTTP 403 upload: status $s" "$(cat "$tmp/log")"
fi
rm -f "$tmp/gh.hide" "$tmp/gh.hidden"
# a release that other jobs filled meanwhile (GitHub's limit): the next one
echo nine > "$t/nine.tar.gz"; echo ten > "$t/ten.tar.gz"
rm -rf "$tmp/gh"; mkdir "$tmp/gh"
s=0; SOURCE_ARCHIVE_GH_RELEASE_LIMIT=2 GH_FAKE_LIMIT=2 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ "$(find "$tmp/gh/natron-sources-upstream-1" -type f | wc -l | tr -d ' ')" = 2 ] &&
    [ "$(find "$tmp/gh/natron-sources-upstream-3" -type f | wc -l | tr -d ' ')" = 2 ] && grep -q "the release is full" "$tmp/log"; then
    pass "upload: a release full at GitHub's limit, the next one"
else
    fail "upload: a full release: status $s" "$(cat "$tmp/log")" "$(cd "$tmp/gh" && find . -type f)"
fi
rm "$t/nine.tar.gz" "$t/ten.tar.gz"
# natron-sources near GitHub's limit: refused, with what to do
rm -rf "$tmp/gh"; mkdir -p "$tmp/gh/natron-sources"; for k in 1 2 3; do echo x > "$tmp/gh/natron-sources/Natron-$c-x$k.txt"; done
s=0; SOURCE_ARCHIVE_GH_MAX_ASSETS=3 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "the release natron-sources would have 4 assets, near GitHub's limit of 1000" "$tmp/log"; then
    pass "upload: natron-sources near GitHub's limit"
else
    fail "upload: natron-sources full: status $s" "$(cat "$tmp/log")"
fi
# (only the files that this run would upload count: a folder already there adds nothing)
rm "$tmp/gh/natron-sources/Natron-$c-x3.txt"; cp "$t/Natron-$c/SOURCES-MANIFEST-macos-arm64.txt" "$tmp/gh/natron-sources/Natron-$c-SOURCES-MANIFEST-macos-arm64.txt"
s=0; SOURCE_ARCHIVE_GH_MAX_ASSETS=3 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "::warning::the release natron-sources will have 3 assets" "$tmp/log"; then
    pass "upload: a folder already there doesn't count; a warning near the limit"
else
    fail "upload: natron-sources at the limit: status $s" "$(cat "$tmp/log")"
fi
# an asset that GitHub doesn't hold as uploaded: the upload fails; a file over GitHub's limit
rm -rf "$tmp/gh"; mkdir "$tmp/gh"
s=0; GH_FAKE_CORRUPT=eight.tar.gz "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^another size on GitHub: eight.tar.gz (1 bytes, 6 staged)$" "$tmp/log"; then pass "upload: the uploaded assets checked"; else fail "upload: a corrupt asset: status $s" "$(cat "$tmp/log")"; fi
rm -rf "$tmp/gh"; mkdir "$tmp/gh"
s=0; SOURCE_ARCHIVE_GH_MAX_BYTES=8 "$script" upload "$t" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "at or over GitHub's 2 GiB limit per asset" "$tmp/log"; then pass "upload: a file over GitHub's limit"; else fail "upload: a big file: status $s" "$(cat "$tmp/log")"; fi

# prune -G (now: 2026-12-20, its cutoff 2026-11-20): the folders of unpublished commits older
# than 30 days; never a published commit's, a recent one's (the cutoff included), an upstream
# file or a release's; an asset that another job deleted meanwhile
rm -rf "$tmp/gh"; mkdir -p "$tmp/gh/natron-sources" "$tmp/gh/$u"; echo x > "$tmp/gh/$u/one.tar.gz"
old=0123456789abcdef0123456789abcdef01234567 pub=fedcba9876543210fedcba9876543210fedcba98 new=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
edge=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb past=cccccccccccccccccccccccccccccccccccccccc
for k in "$old" "$pub" "$new" "$edge" "$past"; do
    echo x > "$tmp/gh/natron-sources/Natron-$k-src.tar.xz"; echo x > "$tmp/gh/natron-sources/Natron-$k-SOURCES-MANIFEST-linux-x86_64.txt"
done
printf '%s\n' "Natron-$old-src.tar.xz 2026-10-01T00:00:00Z" "Natron-$old-SOURCES-MANIFEST-linux-x86_64.txt 2026-10-02T00:00:00Z" \
    "Natron-$pub-src.tar.xz 2026-10-01T00:00:00Z" "Natron-$pub-SOURCES-MANIFEST-linux-x86_64.txt 2026-10-01T00:00:00Z" \
    "Natron-$edge-src.tar.xz 2026-10-01T00:00:00Z" "Natron-$edge-SOURCES-MANIFEST-linux-x86_64.txt 2026-11-20T00:00:00Z" \
    "Natron-$past-src.tar.xz 2026-10-01T00:00:00Z" "Natron-$past-SOURCES-MANIFEST-linux-x86_64.txt 2026-11-19T23:59:59Z" > "$tmp/gh/natron-sources.dates"
: > "$tmp/gh.log"
# (2026-12-20T00:00:00Z)
now=1797724800
SOURCE_ARCHIVE_NOW=$now GH_FAKE_GONE="Natron-$past-src.tar.xz" "$script" prune -G "${pub:0:7}" > "$tmp/log" 2>&1 || fail "prune -G" "$(cat "$tmp/log")"
expect "prune -G: an old unpublished folder" "$tmp/gh.log" "^natron-sources delete Natron-$old-SOURCES-MANIFEST-linux-x86_64\.txt$"
expect "prune -G: all its files" "$tmp/gh.log" "^natron-sources delete Natron-$old-src\.tar\.xz$"
expect "prune -G: a folder just past the cutoff" "$tmp/gh.log" "^natron-sources delete Natron-$past-SOURCES-MANIFEST-linux-x86_64\.txt$"
expect "prune -G: an asset deleted meanwhile by another job" "$tmp/log" "^Natron-$past-src\.tar\.xz: already deleted$"
if grep -q -e "$pub" -e "$new" -e "$edge" -e upstream "$tmp/gh.log"; then
    fail "prune -G: a published or recent folder, or an upstream file" "$(cat "$tmp/gh.log")"
else
    pass "prune -G keeps the published and recent (the cutoff included) folders"
fi
s=0; "$script" prune -G -t v9.9.9 "${pub:0:7}" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "never deleted" "$tmp/log"; then pass "prune -G: never a release's sources"; else fail "prune -G v9.9.9: status $s" "$(cat "$tmp/log")"; fi
s=0; "$script" prune -G "not-a-commit" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ]; then pass "prune -G: refuses a bad commit list"; else fail "prune -G bad commit: status $s"; fi

# --- a plug-in repository's bundles on its own releases (-R, else GITHUB_REPOSITORY): its
# folder on its natron-sources, no upstream file (Natron's mirrors have them), nothing on
# Natron's; the folder's repository checked; prune -G on its releases, with the commits that
# published reads there
export GH_FAKE_REPOS=$tmp/repos
# (SourceForge, where check -G looks for an upstream file that Natron's releases lack: empty here)
mkdir -p "$tmp/sf-gh"
export SOURCE_ARCHIVE_SF_DOWNLOAD=file://$tmp/sf-gh SOURCE_ARCHIVE_SF_RETRY=0
io=$GH_FAKE_REPOS/NatronGitHub/openfx-io
nr=$GH_FAKE_REPOS/NatronGitHub/Natron
s=0; "$script" publish -R NatronGitHub/openfx-io -n "$tmp/plug" "$tmp/m9" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^the folders of the plug-in bundles are on GitHub, and the upstream files that Natron's mirrors keep for them on GitHub (NatronGitHub/Natron) (" "$tmp/log" && ! grep -q "every source" "$tmp/log"; then pass "publish -R: staged, uploaded and checked (the upstream files on Natron's releases, said so)"; else fail "publish -R: status $s" "$(cat "$tmp/log")"; fi
for a in "natron-sources/openfx-io-$plc-src.tar.xz" "natron-sources/openfx-io-$plc-sources-linux-x86_64.tar.xz" \
    "natron-sources/openfx-io-$plc-SOURCES-MANIFEST-linux-x86_64.txt"; do
    if [ -s "$io/$a" ]; then pass "publish -R: openfx-io's $a"; else fail "publish -R: no $a on openfx-io" "$(cd "$GH_FAKE_REPOS" && find . -type f)"; fi
done
tar -tJf "$io/natron-sources/openfx-io-$plc-src.tar.xz" > "$tmp/plug-list"
expect "publish -R: the plug-in with its submodules" "$tmp/plug-list" "^openfx-io-$plc/SupportExt/s\.txt$"
if [ ! -e "$nr" ]; then pass "publish -R: nothing on Natron's releases"; else fail "publish -R: Natron's releases touched" "$(find "$nr")"; fi
if [ ! -e "$io/$u" ] && ! grep -q "$u" "$io.log"; then pass "publish -R: no upstream file uploaded"; else fail "publish -R: an upstream release" "$(cat "$io.log")"; fi
if grep -q "The corresponding source of the bundles of openfx-io" "$tmp/log" || grep -q "^natron-sources create$" "$io.log"; then
    pass "publish -R: the plug-in repository's releases created there"
else
    fail "publish -R: releases" "$(cat "$io.log")"
fi
# (an upstream file of the list, an MSYS2 one, a distribution's source package: not uploaded either)
manifest "$tmp/m10" windows-x86_64 "openfx-io-$plc" \
    "$(printf 'file\tgmic_4.1.1.tar.gz\t%s\thttps://gmic.eu/files/source/gmic_4.1.1.tar.gz\t20859822' "$gsha")" \
    "$(printf 'file\tMSYS2/x.src.tar.zst\t-\thttps://repo.msys2.org/mingw/sources/x.src.tar.zst')" \
    "$(printf 'file\tdeb_1.orig.tar.xz\t%s\thttps://deb.debian.org/debian/pool/main/d/deb/deb_1.orig.tar.xz' "$(printf '%064d' 7)")"
: > "$io.log"
# (and check -G, at its end, fails: Natron's releases have neither the G'MIC nor the MSYS2 file)
s=0; "$script" publish -R NatronGitHub/openfx-io -n "$tmp/plug" "$tmp/m10" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^natron-sources upload openfx-io-$plc-SOURCES-MANIFEST-windows-x86_64\.txt$" "$io.log" && ! grep -q -e "$u" -e gmic -e deb_1 "$io.log"; then
    pass "publish -R: the files of Natron's mirrors and a distribution's, not uploaded"
else
    fail "publish -R m10: status $s" "$(cat "$tmp/log")" "$(cat "$io.log")"
fi
if grep -q "^missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): MSYS2/x\.src\.tar\.zst$" "$tmp/log" && grep -q "^missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): .*gmic_4\.1\.1\.tar\.gz$" "$tmp/log" &&
    ! grep -q deb_1 "$tmp/log" && [ ! -e "$nr" ]; then
    pass "publish -R: check -G, the upstream files missing on Natron's releases"
else
    fail "publish -R m10, check -G: status $s" "$(cat "$tmp/log")"
fi
# (check -G: the upstream files on Natron's natron-sources-upstream-<N>, read only)
manifest "$tmp/m11" windows-x86_64 "openfx-io-$plc" "$(printf 'file\tMSYS2/x.src.tar.zst\t-\thttps://repo.msys2.org/mingw/sources/x.src.tar.zst')" \
    "$(printf 'file\tone.tar.gz\t%s\tfile://%s/up/one.tar.gz\t%s' "$(sha "$tmp/up/one.tar.gz")" "$tmp" "$(wc -c < "$tmp/up/one.tar.gz" | tr -d ' ')")"
mkdir -p "$nr/$u"; echo x > "$nr/$u/MSYS2+2Fx.src.tar.zst"; cp "$tmp/up/one.tar.gz" "$nr/$u/"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "and the upstream files that Natron's mirrors keep for them on GitHub (NatronGitHub/Natron) (" "$tmp/log" && ! grep -q Warning "$tmp/log" && [ ! -e "$nr.log" ]; then
    pass "check -G -R: the upstream files on Natron's releases"
else
    fail "check -G -R m11: status $s" "$(cat "$tmp/log")"
fi
# (only Natron's upstream releases are read: a file on Natron's natron-sources is not one of them)
mkdir -p "$nr/natron-sources"; mv "$nr/$u/one.tar.gz" "$nr/natron-sources/"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): one\.tar\.gz$" "$tmp/log"; then
    pass "check -G -R: Natron's upstream releases only"
else
    fail "check -G -R m11, natron-sources: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$nr/natron-sources"
echo other > "$nr/$u/one.tar.gz"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): sha256-[0-9a-f]*/one\.tar\.gz$" "$tmp/log"; then
    pass "check -G -R: another content on Natron's releases"
else
    fail "check -G -R m11, another content: status $s" "$(cat "$tmp/log")"
fi
# (a file that Natron's releases lack but SourceForge has: a warning, no failure; on neither: a failure)
rm "$nr/$u/one.tar.gz"; cp "$tmp/up/one.tar.gz" "$tmp/sf-gh/"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^Warning: upstream files on SourceForge only, not on NatronGitHub/Natron's releases: 1 (one\.tar\.gz)$" "$tmp/log" &&
    grep -q "^on SourceForge only: one\.tar\.gz$" "$tmp/log" &&
    grep -q "on GitHub (NatronGitHub/Natron), or for 1 of them on SourceForge only (" "$tmp/log" && ! grep -q -e "x\.src" -e "^missing" "$tmp/log"; then
    pass "check -G -R: an upstream file on SourceForge only, a warning"
else
    fail "check -G -R m11, SourceForge only: status $s" "$(cat "$tmp/log")"
fi
rm "$tmp/sf-gh/one.tar.gz"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): one\.tar\.gz$" "$tmp/log" && ! grep -q Warning "$tmp/log"; then
    pass "check -G -R: an upstream file on neither mirror fails"
else
    fail "check -G -R m11, on neither mirror: status $s" "$(cat "$tmp/log")"
fi
# (another content of that name on SourceForge: the manifest's at its sha256 path, or missing)
echo other > "$tmp/sf-gh/one.tar.gz"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "^missing on Natron's mirrors (NatronGitHub/Natron's releases and SourceForge): sha256-$one/one\.tar\.gz$" "$tmp/log" && ! grep -q Warning "$tmp/log"; then
    pass "check -G -R: another content on SourceForge, the sha256 path asked for"
else
    fail "check -G -R m11, another content on SourceForge: status $s" "$(cat "$tmp/log")"
fi
mkdir -p "$tmp/sf-gh/sha256-$one"; cp "$tmp/up/one.tar.gz" "$tmp/sf-gh/sha256-$one/"
s=0; "$script" check -G -R NatronGitHub/openfx-io "$tmp/m11" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "^Warning: upstream files on SourceForge only, not on NatronGitHub/Natron's releases: 1 (sha256-$one/one\.tar\.gz)$" "$tmp/log"; then
    pass "check -G -R: the manifest's content at its sha256 path on SourceForge"
else
    fail "check -G -R m11, sha256 path on SourceForge: status $s" "$(cat "$tmp/log")"
fi
rm -rf "$tmp/sf-gh/one.tar.gz" "$tmp/sf-gh/sha256-$one"
# (SourceForge refusing: the first file alone, then the one-at-a-time pass stops; those files
# count as missing)
sfcheck() { : > "$tmp/sfcurl.log"; s=0; SOURCE_ARCHIVE_SF_RETRY=0 SOURCE_ARCHIVE_SF_DOWNLOAD=https://sf.invalid PATH="$tmp/bin-sfcurl:$PATH" "$script" check -G -R NatronGitHub/openfx-io "$@" > "$tmp/log" 2>&1 || s=$?; }
sfm "$tmp/m18" a.zst b-busy.zst c-busy.zst d-busy.zst
sfcheck "$tmp/m18"
if [ "$s" = 1 ] && grep -q "^upstream files that SourceForge refused: 1; not checked on it: 2; they count as missing$" "$tmp/log" &&
    grep -q "^missing on GitHub (NatronGitHub/Natron), and not checked on SourceForge: MSYS2/b-busy\.zst$" "$tmp/log" &&
    grep -q "^missing on GitHub (NatronGitHub/Natron), and not checked on SourceForge: MSYS2/d-busy\.zst$" "$tmp/log" &&
    [ "$(grep -c "a\.zst" "$tmp/sfcurl.log")" = 1 ] && [ "$(grep -c "b-busy" "$tmp/sfcurl.log")" = 8 ] &&
    [ "$(grep -c "c-busy" "$tmp/sfcurl.log")" = 4 ] && ! grep -q "^missing.*/a\.zst" "$tmp/log"; then
    pass "check -G -R: SourceForge refusing stops the one-at-a-time pass, and fails"
else
    fail "check -G -R m18: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/sfcurl.log")"
fi
sfm "$tmp/m19" a-busy.zst b.zst c.zst
sfcheck "$tmp/m19"
if [ "$s" = 1 ] && grep -q "^upstream files that SourceForge refused: 1; not checked on it: 2; they count as missing$" "$tmp/log" &&
    [ "$(grep -c "a-busy" "$tmp/sfcurl.log")" = 4 ] && [ "$(wc -l < "$tmp/sfcurl.log" | tr -d ' ')" = 4 ]; then
    pass "check -G -R: SourceForge refusing the first file, the others not asked for"
else
    fail "check -G -R m19: status $s" "$(cat "$tmp/log")" "$(cat "$tmp/sfcurl.log")"
fi
rm -rf "$nr"
: > "$io.log"
mkdir -p "$tmp/t-up/x"; echo x > "$tmp/t-up/x/a.tar.gz"
s=0; "$script" upload -R NatronGitHub/openfx-io "$tmp/t-up" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && [ ! -s "$io.log" ] && grep -q "take no upstream file" "$tmp/log"; then pass "upload -R: an upstream file refused on a plug-in repository"; else fail "upload -R upstream: status $s" "$(cat "$tmp/log")"; fi
# (stage -G -R: the upload command it prints has the -R)
s=0; "$script" stage -G -R NatronGitHub/openfx-io -n "$tmp/plug" -o "$tmp/st-io" "$tmp/m9" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -q "Upload it with: .* upload -R NatronGitHub/openfx-io $tmp/st-io/Third_Party/Sources$" "$tmp/log"; then
    pass "stage -G -R: the upload command with its -R"
else
    fail "stage -G -R: the upload command: status $s" "$(cat "$tmp/log")"
fi
# (GITHUB_REPOSITORY, in the plug-in repository's CI: the same, nothing left to upload)
: > "$io.log"
s=0; GITHUB_REPOSITORY=NatronGitHub/openfx-io "$script" publish -n "$tmp/plug" "$tmp/m9" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && [ ! -s "$io.log" ] && [ ! -e "$nr" ]; then pass "publish: GITHUB_REPOSITORY by default"; else fail "publish GITHUB_REPOSITORY: status $s" "$(cat "$tmp/log")" "$(cat "$io.log")"; fi
# (and under /bin/bash 3.2)
s=0; /bin/bash "$script" check -G -R NatronGitHub/openfx-io "$tmp/m9" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ]; then pass "check -G -R (under /bin/bash)"; else fail "check -G -R /bin/bash: status $s" "$(cat "$tmp/log")"; fi
# a folder on another repository's releases: refused before anything is staged or uploaded
: > "$io.log"
for x in "NatronGitHub/Natron $tmp/m9" "NatronGitHub/openfx-io $tmp/m1" "NatronGitHub/openfx-misc $tmp/m9"; do
    read -r rr mm <<< "$x"
    s=0; "$script" publish -R "$rr" -n "$tmp/nat" "$mm" > "$tmp/log" 2>&1 || s=$?
    if [ "$s" = 1 ] && grep -q "go to the releases of the repository .*, not of $rr: give -R <owner>/" "$tmp/log" &&
        [ ! -s "$GH_FAKE_REPOS/$rr.log" ] && [ ! -e "$nr" ]; then
        pass "publish -R $rr: another repository's folder ($(basename "$mm")) refused"
    else
        fail "publish -R $rr $(basename "$mm"): status $s" "$(cat "$tmp/log")"
    fi
done
mkdir -p "$tmp/t-io/openfx-io-$plc"; echo m > "$tmp/t-io/openfx-io-$plc/SOURCES-MANIFEST-macos-arm64.txt"
s=0; GITHUB_REPOSITORY=NatronGitHub/Natron "$script" upload "$tmp/t-io" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "not of NatronGitHub/Natron" "$tmp/log" && [ ! -e "$nr" ]; then pass "upload: another repository's folder refused"; else fail "upload, another repository's folder: status $s" "$(cat "$tmp/log")"; fi
# (no -R, GH_REPO or GITHUB_REPOSITORY: gh would take the checkout's repository; only Natron's folders)
s=0; "$script" upload "$tmp/t-io" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "not of NatronGitHub/Natron (no -R, GH_REPO or GITHUB_REPOSITORY): give -R <owner>/openfx-io" "$tmp/log" && [ ! -e "$nr" ]; then
    pass "upload: a plug-in folder without a repository refused"
else
    fail "upload, a plug-in folder without a repository: status $s" "$(cat "$tmp/log")"
fi
s=0; "$script" publish -R 'not a repo' -n "$tmp/plug" "$tmp/m9" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "not OWNER/NAME" "$tmp/log"; then pass "publish -R: a bad repository refused"; else fail "publish -R bad: status $s" "$(cat "$tmp/log")"; fi
# published: the commits of the bundles of openfx-io's releases (a dated asset, a SOURCES.txt, a
# release's tag, not a draft's, nor the names on the releases of the sources)
d1=1111111111111111111111111111111111111111 d2=2222222222222222222222222222222222222222 d3=3333333333333333333333333333333333333333
mkdir -p "$io/natron_testing" "$io/Natron-2.5.0" "$io/draft-x" "$io.tags"
echo x > "$io/natron_testing/openfx-io-master-Linux-x86_64-20261220-abcdef1.zip"
printf 'openfx-io (development build), commit %s, linux-x86_64 bundle:\n' "$d1" > "$io/natron_testing/openfx-io-master-Linux-x86_64-20261220-abcdef1.SOURCES.txt"
echo x > "$io/natron_testing/openfx-io-master-Linux-x86_64-20261220-abcdef1-debug.zip"
echo x > "$io/natron_testing/old-bundle.zip"
printf 'openfx-io 2.5.0, commit %s, windows-x86_64 bundle:\n' "$d2" > "$io/Natron-2.5.0/openfx-io-Windows.SOURCES.txt"
echo x > "$io/Natron-2.5.0/openfx-io-Windows.zip"
echo "$d3" > "$io.tags/Natron-2.5.0"
echo "$d3" > "$io.tags/natron_testing"
touch "$io/draft-x.draft"; echo x > "$io/draft-x/openfx-io-draft-20261201-9999999.zip"
# (an upstream release from before, as openfx-misc's: never read as a bundle's)
mkdir -p "$io/$u"; echo x > "$io/$u/foo-20240101-7777777.tar.gz"
s=0; "$script" published -R NatronGitHub/openfx-io > "$tmp/published" 2> "$tmp/log" || s=$?
printf '%s\n' "$d1" "$d2" "$d3" 9999999 abcdef1 | sort > "$tmp/published.expected"
if [ "$s" = 0 ] && cmp -s "$tmp/published" "$tmp/published.expected"; then
    pass "published: the dated assets, the SOURCES.txt and the tags, not the releases of the sources"
else
    fail "published: status $s" "$(cat "$tmp/published")" "$(cat "$tmp/log")"
fi
expect "published: an archive without SOURCES.txt, a warning" "$tmp/log" "^Warning: NatronGitHub/openfx-io natron_testing: old-bundle has no SOURCES\.txt$"
GITHUB_ACTIONS=true "$script" published -R NatronGitHub/openfx-io > /dev/null 2> "$tmp/log" || true
expect "published: the warning as an annotation on GitHub Actions" "$tmp/log" "^::warning::NatronGitHub/openfx-io natron_testing: old-bundle has no SOURCES\.txt$"
if grep -q -e "abcdef1-debug" -e "openfx-io-Windows has" "$tmp/log"; then fail "published: a covered archive warned about" "$(cat "$tmp/log")"; else pass "published: a build's other archives are covered"; fi
printf 'no commit here\n' > "$io/Natron-2.5.0/openfx-io-Windows.SOURCES.txt"
s=0; "$script" published -R NatronGitHub/openfx-io > /dev/null 2> "$tmp/log" || s=$?
if [ "$s" = 1 ] && grep -q "openfx-io-Windows.SOURCES.txt gives no commit" "$tmp/log"; then pass "published: a SOURCES.txt without a commit fails"; else fail "published, no commit: status $s" "$(cat "$tmp/log")"; fi
# (an error of gh: a failure, never a short list)
for k in "GH_FAKE_LIST_FAIL:cannot list the releases of NatronGitHub/openfx-io" "GH_FAKE_DOWNLOAD_FAIL:cannot download the SOURCES.txt of the release"; do
    s=0; env "${k%%:*}=1" "$script" published -R NatronGitHub/openfx-io > "$tmp/published" 2> "$tmp/log" || s=$?
    if [ "$s" = 1 ] && [ ! -s "$tmp/published" ] && grep -q "^Error: ${k#*:}" "$tmp/log"; then
        pass "published: ${k%%:*} fails, printing nothing"
    else
        fail "published ${k%%:*}: status $s" "$(cat "$tmp/published")" "$(cat "$tmp/log")"
    fi
done
rm "$io.tags/Natron-2.5.0"
s=0; "$script" published -R NatronGitHub/openfx-io > /dev/null 2> "$tmp/log" || s=$?
if [ "$s" = 1 ] && grep -q "cannot read the commit of the tag Natron-2.5.0" "$tmp/log"; then pass "published: a tag that can't be read fails"; else fail "published, a tag: status $s" "$(cat "$tmp/log")"; fi
# prune -G -R: an old folder of openfx-io whose commit is not published goes, the published one
# (the bundle just published) stays; Natron's releases untouched
echo x > "$io/natron-sources/openfx-io-$old-src.tar.xz"
# (another repository's folder, there by mistake: never judged against openfx-io's commits)
echo x > "$io/natron-sources/openfx-misc-$old-src.tar.xz"
printf '%s\n' "openfx-misc-$old-src.tar.xz 2026-10-01T00:00:00Z" "openfx-io-$old-src.tar.xz 2026-10-01T00:00:00Z" "openfx-io-$plc-src.tar.xz 2026-10-01T00:00:00Z" \
    "openfx-io-$plc-sources-linux-x86_64.tar.xz 2026-10-01T00:00:00Z" "openfx-io-$plc-SOURCES-MANIFEST-linux-x86_64.txt 2026-10-01T00:00:00Z" > "$io/natron-sources.dates"
: > "$io.log"
s=0; SOURCE_ARCHIVE_NOW=$now "$script" prune -G -R NatronGitHub/openfx-io "${plc:0:7}" "$d1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -qx "natron-sources delete openfx-io-$old-src.tar.xz" "$io.log" && ! grep -q "$plc" "$io.log" &&
    [ -s "$io/natron-sources/openfx-io-$plc-src.tar.xz" ] && [ ! -e "$nr" ]; then
    pass "prune -G -R: the plug-in repository's unpublished folder, on its own releases"
else
    fail "prune -G -R: status $s" "$(cat "$tmp/log")" "$(cat "$io.log")"
fi
if [ -s "$io/$u/foo-20240101-7777777.tar.gz" ] && ! grep -q "^$u " "$io.log"; then pass "prune -G -R: an upstream release from before untouched"; else fail "prune -G -R: the upstream release" "$(cat "$io.log")"; fi
if [ -s "$io/natron-sources/openfx-misc-$old-src.tar.xz" ] && ! grep -q openfx-misc "$io.log"; then
    pass "prune -G -R: another repository's folder kept"
else
    fail "prune -G -R: another repository's folder" "$(cat "$io.log")"
fi
# (the repository's name exactly, not a prefix: openfx's prune never takes openfx-io's folders)
ox=$GH_FAKE_REPOS/NatronGitHub/openfx
mkdir -p "$ox/natron-sources"
echo x > "$ox/natron-sources/openfx-$old-src.tar.xz"; echo x > "$ox/natron-sources/openfx-io-$old-src.tar.xz"
printf '%s\n' "openfx-$old-src.tar.xz 2026-10-01T00:00:00Z" "openfx-io-$old-src.tar.xz 2026-10-01T00:00:00Z" > "$ox/natron-sources.dates"
s=0; SOURCE_ARCHIVE_NOW=$now "$script" prune -G -R NatronGitHub/openfx "$d1" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 0 ] && grep -qx "natron-sources delete openfx-$old-src.tar.xz" "$ox.log" && ! grep -q openfx-io "$ox.log" &&
    [ -s "$ox/natron-sources/openfx-io-$old-src.tar.xz" ]; then
    pass "prune -G -R: the repository's name exactly, not a prefix"
else
    fail "prune -G -R: a name that is another's prefix: status $s" "$(cat "$tmp/log")" "$(cat "$ox.log" 2> /dev/null)"
fi
unset GH_FAKE_REPOS

exit "$failed"
