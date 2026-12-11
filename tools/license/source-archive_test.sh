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
expect "collect linux: a -g checkout" "$out/SOURCES-MANIFEST.txt" "^git	$(basename "$root")	.*	$commit$"
expect "collect linux: a pinned sha256" "$out/SOURCES-MANIFEST.txt" "^file	mesa-25\.0\.7\.tar\.xz	592272df3cf01e85e7db300c449df5061092574d099da275d19e97ef0510f8a6	https://"
expect "collect linux: SOURCES.txt points to the commit's folder" "$tmp/linux-SOURCES.txt" "https://sourceforge.net/projects/natron/files/Third_Party/Sources/Natron-$commit/"
if cmp -s "$tmp/linux-SOURCES.txt" "$out/SOURCES.txt"; then pass "collect linux: SOURCES.txt in the sources directory"; else fail "collect linux: SOURCES.txt copy"; fi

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
# (port provides: one line per path, as MacPorts prints them; called once, for all the paths)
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
if [ "$(wc -l < "$tmp/provides-calls" | tr -d ' ')" = 1 ]; then pass "collect macos: one port provides for all the libraries"; else fail "collect macos: port provides called $(wc -l < "$tmp/provides-calls") times"; fi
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
            *) echo "error: No package owns \$p" >&2; s=1 ;;
        esac
    done
    exit \$s
fi
case "\$1 \$2" in
    "-Q mingw-w64-ucrt-x86_64-x264") echo "\$2 0.165-1" ;;
    "-Q mingw-w64-ucrt-x86_64-cfitsio") echo "\$2 1:4.6.2-1" ;;
    "-Q mingw-w64-ucrt-x86_64-natron_ffmpeg-gpl2") echo "\$2 $ffver" ;;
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

# --- collect -S: the SDK archives (every active port; every Natron MSYS2 package)
out=$tmp/macos-sdk
"$script" collect -S -p macos -a arm64 -n "$root" -o "$out" -s "$out/SOURCES.txt" > "$tmp/log" 2>&1 || fail "collect -S macos" "$(cat "$tmp/log")"
expect "collect -S macos: every active port" "$out/SOURCES-MANIFEST.txt" "^port	x264	"
expect "collect -S macos: the SDK's platform" "$out/SOURCES-MANIFEST.txt" "^platform	macos-sdk-arm64$"
expect "collect -S macos: SOURCES.txt says \"archive\"" "$out/SOURCES.txt" "^ +archive, as the build wrote it\)"
expect "collect -S macos: SOURCES.txt says \"every port\"" "$out/SOURCES.txt" "and patches of every port$"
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
expect "collect -S windows: a git source's commit" "$out/SOURCES-MANIFEST.txt" "^git	seexpr	https://github\.com/wdas/SeExpr	[0-9a-f]{7,40}$"
# in an MSYS2 environment, only its packages (mingw_arch): qt5-base is CLANGARM64's only
for env in UCRT64 CLANGARM64; do
    MSYSTEM=$env MINGW_PACKAGE_PREFIX=mingw-w64-ucrt-x86_64 "$script" collect -S -p windows -a x86_64 -n "$root" -o "$tmp/wsdk-$env" -s "$tmp/wsdk-$env.txt" > "$tmp/log" 2>&1 ||
        fail "collect -S windows $env" "$(cat "$tmp/log")"
done
expect "collect -S windows CLANGARM64: a git source without a name, at its commit" "$tmp/wsdk-CLANGARM64/SOURCES-MANIFEST.txt" "^git	qtbase	https://invent\.kde\.org/qt/qt/qtbase	[0-9a-f]{40}$"
if grep -q "qtbase" "$tmp/wsdk-UCRT64/SOURCES-MANIFEST.txt"; then fail "collect -S windows UCRT64: CLANGARM64's qt5-base listed"; else pass "collect -S windows UCRT64: only its packages"; fi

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
[ ! -e "$tmp/calls" ] && pass "stage: nothing uploaded" || fail "stage: rsync or sftp called" "$(cat "$tmp/calls")"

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

# stage refuses
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st2" -L "$tmp/listing" "$tmp/macos" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "unmapped" "$tmp/log"; then pass "stage refuses an unmapped library"; else fail "stage unmapped: status $s" "$(cat "$tmp/log")"; fi
manifest "$tmp/m3" macos-arm64 "Natron-0000000000000000000000000000000000000000"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st3" -L "$tmp/listing" "$tmp/m1" "$tmp/m3" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "not all of one commit" "$tmp/log"; then pass "stage refuses two commits"; else fail "stage two commits: status $s" "$(cat "$tmp/log")"; fi
manifest "$tmp/m4" linux-x86_64 "Natron-$c" "$(printf 'file\tone.tar.gz\t%s\tfile://%s/up/one.tar.gz' "$(sha "$tmp/up/two.tar.gz")" "$tmp")"
s=0; "$script" stage -n "$tmp/nat" -o "$tmp/st4" -L "$tmp/listing" "$tmp/m4" > "$tmp/log" 2>&1 || s=$?
if [ "$s" = 1 ] && grep -q "one.tar.gz: sha256 .*, expected $(sha "$tmp/up/two.tar.gz")" "$tmp/log" && ! grep -q "^Staged" "$tmp/log"; then
    pass "stage: a wrong sha256 fails"
else
    fail "stage wrong sha256: status $s" "$(cat "$tmp/log")"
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
s=0; "$script" prune -L "$tmp/plist" > /dev/null 2>&1 || s=$?
[ "$s" = 1 ] && pass "prune needs the published commits" || fail "prune without commits: status $s"

exit "$failed"
