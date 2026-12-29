#!/bin/bash
# Unit test of collect_bundled_licenses.sh, without any package manager or network: made-up
# bundles, with stand-ins for dpkg, rpm, pacman, port and curl first on the PATH, and Natron's
# real tools/license lists. Run it after changing collect_bundled_licenses.sh or the lists:
# .github/workflows/collect_bundled_licenses_test.sh (BASH_UNDER_TEST=/bin/bash runs the script
# with another bash, e.g. macOS' bash 3.2).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
script=$here/collect_bundled_licenses.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0
# (the realpath of $tmp: macOS' /var/folders is /private/var/folders, and readlink -f gives that)
tmp=$(cd "$tmp" && pwd -P)
db=$tmp/db
mkdir -p "$db" "$tmp/bin"
touch "$db/dpkg" "$db/rpm" "$db/pacman" "$db/port"

run() { "${BASH_UNDER_TEST:-bash}" "$script" "$@"; }

# the stand-ins, which read $db: dpkg "<file> <package> <version>", rpm "<file> <package>
# <version>" and "L <package> <licence file>", pacman "<file> <package> <version>", "L <package>
# <file>" and "I <package> <licences>", port "<file> <port> <version>", "C <port> <file>" and
# "I <port> <licences>". Stand-ins for curl (the SPDX texts of MIT, Zlib, LGPL-2.1-or-later,
# GPL-3.0-or-later, Apache-2.0 and BSD-3-Clause,
# a failed download of LGPL-2.0-or-later, a transfer of MPL-1.1 that breaks after the HTTP 200,
# HTTP 404 for the others) and cygpath.
cat > "$tmp/bin/dpkg" <<EOF
#!/bin/bash
[ "\$1" = -S ] && awk -v f="\$2" '\$1 == f {print \$2 ": " f; n++} END {exit !n}' "$db/dpkg"
EOF
cat > "$tmp/bin/dpkg-query" <<EOF
#!/bin/bash
case \$1 in
-s) echo "Package: \$2" ;;
*) awk -v p="\${@: -1}" '\$2 == p {print \$3}' "$db/dpkg" ;;
esac
EOF
cat > "$tmp/bin/rpm" <<EOF
#!/bin/bash
case \$1 in
-qf) awk -v f="\${@: -1}" '\$1 == f {print \$2, \$3; n++} END {exit !n}' "$db/rpm" ;;
-qL) awk -v p="\$2" '\$1 == "L" && \$2 == p {print \$3}' "$db/rpm" ;;
-qi) echo "Name        : \$2" ;;
esac
EOF
cat > "$tmp/bin/pacman" <<EOF
#!/bin/bash
case \$1 in
-Qo) awk -v f="\$2" '\$1 == f {print f " is owned by " \$2 " " \$3; n++} END {exit !n}' "$db/pacman" ;;
-Qlq) awk -v p="\$2" '\$1 == "L" && \$2 == p {print \$3}' "$db/pacman" ;;
-Qi) echo "Name            : \$2"
    awk -v p="\$2" '\$1 == "I" && \$2 == p {sub(/^I [^ ]+ /, ""); print "Licenses        : " \$0}' "$db/pacman" ;;
esac
EOF
cat > "$tmp/bin/port" <<EOF
#!/bin/bash
[ "\$1" != -q ] || shift
case \$1 in
provides) awk -v f="\$2" '\$1 == f {print f " is provided by: " \$2}' "$db/port" ;;
installed) awk -v p="\$2" '\$2 == p && \$1 != "C" && \$1 != "I" {print "  " p " " \$3 " (active)"; exit}' "$db/port" ;;
contents) awk -v p="\$2" '\$1 == "C" && \$2 == p {print "  " \$3}' "$db/port" ;;
info) if [ "\$2" = --line ]; then
        awk -v p="\${@: -1}" '\$1 == "I" && \$2 == p {sub(/^I [^ ]+ /, ""); print}' "$db/port"
    else echo "\$2 @version"; fi ;;
esac
EOF
cat > "$tmp/bin/curl" <<'EOF'
#!/bin/bash
out='' url='' w=''
while [ $# -gt 0 ]; do case $1 in -o) out=$2; shift ;; -w) w=$2; shift ;; -*) ;; *) url=$1 ;; esac; shift; done
case ${url##*/} in
MIT.txt | Zlib.txt | LGPL-2.1-or-later.txt | GPL-3.0-or-later.txt | Apache-2.0.txt | BSD-3-Clause.txt) echo "SPDX ${url##*/}" > "$out"; code=200 ;;
LGPL-2.0-or-later.txt) [ -z "$w" ] || printf 000; exit 7 ;;
MPL-1.1.txt) echo "Mozilla Public Lic" > "$out"; [ -z "$w" ] || printf 200; exit 18 ;;
*) echo "404: Not Found" > "$out"; code=404 ;;
esac
[ -z "$w" ] || printf '%s' "$code"
EOF
cat > "$tmp/bin/cygpath" <<'EOF'
#!/bin/bash
echo "$2" | tr '\\' / | sed 's|^C:|/c|'
EOF
chmod +x "$tmp/bin"/*
export PATH="$tmp/bin:$PATH"

# check NAME EXPECTED ACTUAL
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS $1"
    else
        echo "FAIL $1"; printf '  expected:\n%s\n  actual:\n%s\n' "$2" "$3"
        failed=1
    fi
}
# collect NAME ARGS...: run the script, keep its output in $tmp/NAME.out and its status in $status
collect() {
    local name=$1
    shift
    status=0
    run "$@" > "$tmp/$name.out" 2>&1 || status=$?
}
# files DIR: the files below DIR, sorted
files() { (cd "$1" && find . -type f | sed 's|^\./||' | LC_ALL=C sort); }
# a library file
mklib() { mkdir -p "$(dirname "$1")"; echo "binary $(basename "$1")" > "$1"; }

# 1. Linux, Natron's SDK and the system's RPMs, with a sources file (as ldd gives it): a symlink
# owned through its target, an RPM without licence file (Natron's component text instead), a
# library of the SDK (natron-sdk, with its component text), a library that CI built into a prefix
# (its share/licenses), and one that nobody knows
sdk=$tmp/linux/sdk
mkdir -p "$sdk"
printf 'id natron-sdk-linux-x86_64-0123abcd\nimage natron-sdk\n' > "$sdk/natron-sdk.txt"
sys=$tmp/linux/usr
mklib "$sys/lib64/libfoo.so.1.2.3"
ln -s libfoo.so.1.2.3 "$sys/lib64/libfoo.so.1"
mklib "$sys/share/licenses/foo/COPYING"
mklib "$sys/lib64/libvorbis.so.0"
mklib "$sdk/magick7/lib/libMagickCore-7.Q32HDRI.so.10"
mklib "$sdk/lib/libpangocairo-1.0.so.0"
mklib "$tmp/linux/seexpr/lib/libSeExpr2.so"
mklib "$tmp/linux/seexpr/share/licenses/SeExpr/LICENSE"
mklib "$tmp/linux/other/lib/libmystery.so.2"
cat > "$db/rpm" <<EOF
$sys/lib64/libfoo.so.1.2.3 foo 1.2.3-1.el9
L foo $sys/share/licenses/foo/COPYING
$sys/lib64/libvorbis.so.0 libvorbis 1.3.7-5.el9
EOF
b=$tmp/linux/Plugin.ofx.bundle
mkdir -p "$b/Libraries" "$b/Contents/Linux-x86-64"
mklib "$b/Contents/Linux-x86-64/Plugin.ofx"
: > "$tmp/linux/sources.txt"
for s in "$sys/lib64/libfoo.so.1" "$sys/lib64/libvorbis.so.0" "$sdk/magick7/lib/libMagickCore-7.Q32HDRI.so.10" \
    "$sdk/lib/libpangocairo-1.0.so.0" "$tmp/linux/seexpr/lib/libSeExpr2.so" "$tmp/linux/other/lib/libmystery.so.2"; do
    cp "$s" "$b/Libraries/$(basename "$s")"
    echo "$(basename "$s") $s" >> "$tmp/linux/sources.txt"
done
collect linux -f "$tmp/linux/sources.txt" linux "$b" "$sdk"
lic=$b/Contents/Resources/Licenses
check "linux: status (warnings only)" 0 "$status"
check "linux: LIBRARIES.txt" "libMagickCore-7.Q32HDRI.so.10 natron-sdk natron-sdk-linux-x86_64-0123abcd
libSeExpr2.so SeExpr -
libfoo.so.1 foo 1.2.3-1.el9
libmystery.so.2 none -
libpangocairo-1.0.so.0 natron-sdk natron-sdk-linux-x86_64-0123abcd
libvorbis.so.0 libvorbis 1.3.7-5.el9" "$(LC_ALL=C sort "$lic/LIBRARIES.txt")"
check "linux: licence files" "LIBRARIES.txt
SeExpr/LICENSE
foo/COPYING
libvorbis/LICENSE-libvorbis.txt
libvorbis/PACKAGE-INFO.txt
libvorbis/README.md
natron-sdk/LICENSE-ImageMagick-NOTICE.txt
natron-sdk/LICENSE-ImageMagick.txt
natron-sdk/LICENSE-LGPL-2.1.txt
natron-sdk/README.md
natron-sdk/natron-sdk.txt" "$(files "$lic")"
check "linux: the RPM without licence file gets a notice" 1 \
    "$(grep -c '^::notice::RPM libvorbis (libvorbis.so.0) has no licence file: Natron.s licence texts of libvorbis: LICENSE-libvorbis.txt$' "$tmp/linux.out")"
check "linux: the unknown library gets a warning" 1 "$(grep -c '^::warning::no licence for: libmystery.so.2' "$tmp/linux.out")"
check "linux: Natron's lists don't have it either" 1 "$(grep -c '^::notice::not in Natron.s .* libmystery.so.2$' "$tmp/linux.out")"
collect linux-strict -s -f "$tmp/linux/sources.txt" -o "$tmp/linux/strict" linux "$b" "$sdk"
check "linux -s: a warning fails" 1 "$status"
# an SDK made before the pins: its natron-sdk.txt has a hash line, no id line
printf 'hash 0123abcd\nimage natron-sdk\n' > "$sdk/natron-sdk.txt"
collect linux-hash -f "$tmp/linux/sources.txt" -o "$tmp/linux/hash" linux "$b" "$sdk"
check "linux, an SDK with a hash line: its hash is the version" "libpangocairo-1.0.so.0 natron-sdk 0123abcd" \
    "$(grep '^libpangocairo' "$tmp/linux/hash/LIBRARIES.txt")"
# openfx-io's layout: the libraries next to the plug-in binary, in Contents/Linux-x86-64
b=$tmp/linux/IO.ofx.bundle
mklib "$b/Contents/Linux-x86-64/IO.ofx"
cp "$sys/lib64/libfoo.so.1" "$b/Contents/Linux-x86-64/"
collect linux-io -s -f "$tmp/linux/sources.txt" linux "$b"
check "linux, libraries in Contents/Linux-x86-64: status, LIBRARIES.txt" "0
libfoo.so.1 foo 1.2.3-1.el9" "$status
$(cat "$b/Contents/Resources/Licenses/LIBRARIES.txt")"

# 2. Linux with dpkg, without a sources file: found in the SDK, then in the system directories
# (usrmerge: dpkg knows /usr/lib/x as /lib/x, not reproduced here); a copyright file that refers to
# two common licences
mklib "$sdk/lib/libzz.so.1"
# (another copy below the SDK's lib, which a search below it could find first)
mklib "$sdk/lib/a-wheel/libzz.so.1"
mkdir -p "$tmp/doc/zlib1g" "$tmp/common"
echo "See $tmp/common/{GPL-2,LGPL-2.1}" > "$tmp/doc/zlib1g/copyright"
echo GPL-2 > "$tmp/common/GPL-2"
echo LGPL-2.1 > "$tmp/common/LGPL-2.1"
echo "$sdk/lib/libzz.so.1 zlib1g:amd64 1:1.3.dfsg-3" > "$db/dpkg"
b=$tmp/deb/Plugin.ofx.bundle
mklib "$b/Libraries/libzz.so.1"
collect deb linux "$b"
check "dpkg, not in the SDK: not found (no SDK given, not in the system)" 1 "$(grep -c '^::warning::libzz.so.1: not found' "$tmp/deb.out")"
rm -rf "$b/Contents"
DEBIAN_DOC=$tmp/doc COMMON_LICENSES=$tmp/common collect deb linux "$b" "$sdk"
check "dpkg: status" 0 "$status"
check "dpkg: LIBRARIES.txt" "libzz.so.1 zlib1g 1:1.3.dfsg-3" "$(cat "$b/Contents/Resources/Licenses/LIBRARIES.txt")"
check "dpkg: licence files" "LIBRARIES.txt
common-licenses/GPL-2
common-licenses/LGPL-2.1
zlib1g/copyright" "$(files "$b/Contents/Resources/Licenses")"
echo "$sdk/lib/libzz.so.1 zlib1g 1
$sdk/lib/libzz.so.1 zlib 1" > "$db/dpkg"
collect deb2 -o "$tmp/deb/two" linux "$b" "$sdk"
check "dpkg: two owners fail" 1 "$status"
# a package without copyright file (its dpkg-query -s, and its component's texts), installed in
# two versions (a warning)
echo "$sdk/lib/libzz.so.1 libvorbis0a:amd64 1.3.7-1
$tmp/elsewhere libvorbis0a:amd64 1.3.7-2" > "$db/dpkg"
mv "$b/Libraries/libzz.so.1" "$b/Libraries/libvorbis.so.0"
echo "libvorbis.so.0 $sdk/lib/libzz.so.1" > "$tmp/deb/sources.txt"
DEBIAN_DOC=$tmp/doc collect deb3 -f "$tmp/deb/sources.txt" -o "$tmp/deb/three" linux "$b" "$sdk"
check "dpkg without copyright: status, LIBRARIES.txt, licence files" "0
libvorbis.so.0 libvorbis0a 1.3.7-1
LIBRARIES.txt
libvorbis0a/LICENSE-libvorbis.txt
libvorbis0a/PACKAGE-INFO.txt
libvorbis0a/README.md" "$status
$(cat "$tmp/deb/three/LIBRARIES.txt")
$(files "$tmp/deb/three")"
check "dpkg without copyright: PACKAGE-INFO.txt" "Package: libvorbis0a:amd64" \
    "$(head -1 "$tmp/deb/three/libvorbis0a/PACKAGE-INFO.txt")"
check "dpkg: several versions, a warning" 1 \
    "$(grep -c '^::warning::libvorbis0a:amd64 has several versions installed: 1.3.7-1 1.3.7-2 ' "$tmp/deb3.out")"
: > "$db/dpkg"

# 3. Windows (MSYS2): a package with licence files (their paths below share/licenses kept), one
# with none whose component Natron's lists have, which also gets the SPDX texts of its spdx:
# licences (libpng's "spdx:MIT  LGPL": MIT, not the legacy LGPL's), one with a
# "custom" licence that Natron's lists have, one with a "custom" licence that nobody has; a
# Windows path in the sources file
u=$tmp/ucrt64
for l in zlib1.dll libpng16-16.dll libvorbis-0.dll libodd-1.dll; do mklib "$u/bin/$l"; done
mklib "$u/share/licenses/zlib/LICENSE"
# (a copyright file that isn't a Debian package's: its common-licenses path isn't looked up)
echo "See /usr/share/common-licenses/GPL-2" > "$u/share/licenses/zlib/copyright"
cat > "$db/pacman" <<EOF
$u/bin/zlib1.dll mingw-w64-ucrt-x86_64-zlib 1.3.1-1
L mingw-w64-ucrt-x86_64-zlib $u/share/licenses/zlib/
L mingw-w64-ucrt-x86_64-zlib $u/share/licenses/zlib/LICENSE
L mingw-w64-ucrt-x86_64-zlib $u/share/licenses/zlib/copyright
I mingw-w64-ucrt-x86_64-zlib spdx:Zlib
$u/bin/libpng16-16.dll mingw-w64-ucrt-x86_64-libpng 1.6.50-1
I mingw-w64-ucrt-x86_64-libpng spdx:MIT  LGPL
$u/bin/libvorbis-0.dll mingw-w64-ucrt-x86_64-libvorbis 1.3.7-2
I mingw-w64-ucrt-x86_64-libvorbis custom
$u/bin/libodd-1.dll mingw-w64-ucrt-x86_64-odd 1-1
I mingw-w64-ucrt-x86_64-odd custom
EOF
b=$tmp/win/Plugin.ofx.bundle
mklib "$b/Contents/Win64/Plugin.ofx"
for l in zlib1.dll libpng16-16.dll libvorbis-0.dll libodd-1.dll; do cp "$u/bin/$l" "$b/Contents/Win64/"; done
collect win windows "$b" "$u"
lic=$b/Contents/Resources/Licenses
check "windows: status (warnings only)" 0 "$status"
check "windows: LIBRARIES.txt" "libodd-1.dll mingw-w64-ucrt-x86_64-odd 1-1
libpng16-16.dll mingw-w64-ucrt-x86_64-libpng 1.6.50-1
libvorbis-0.dll mingw-w64-ucrt-x86_64-libvorbis 1.3.7-2
zlib1.dll mingw-w64-ucrt-x86_64-zlib 1.3.1-1" "$(LC_ALL=C sort "$lic/LIBRARIES.txt")"
check "windows: licence files" "LIBRARIES.txt
mingw-w64-ucrt-x86_64-libpng/LICENSE-libpng.txt
mingw-w64-ucrt-x86_64-libpng/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-libpng/README.md
mingw-w64-ucrt-x86_64-libvorbis/LICENSE-libvorbis.txt
mingw-w64-ucrt-x86_64-libvorbis/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-libvorbis/README.md
mingw-w64-ucrt-x86_64-odd/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-zlib/LICENSE-zlib.txt
mingw-w64-ucrt-x86_64-zlib/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-zlib/README.md
mingw-w64-ucrt-x86_64-zlib/zlib/LICENSE
mingw-w64-ucrt-x86_64-zlib/zlib/copyright
spdx/MIT.txt" "$(files "$lic")"
check "windows: an MSYS2 copyright file: no common-licenses warning" 0 "$(grep -c 'common-licenses' "$tmp/win.out")"
check "windows: the custom licence that nobody has: a warning" 1 \
    "$(grep -c '^::warning::MSYS2 package mingw-w64-ucrt-x86_64-odd (libodd-1.dll) has no licence file, and neither' "$tmp/win.out")"
check "windows: its PACKAGE-INFO.txt says so" "Licence texts (SPDX): none" \
    "$(tail -1 "$lic/mingw-w64-ucrt-x86_64-odd/PACKAGE-INFO.txt")"
# Natron's lists with CRLF lines (a Windows checkout with core.autocrlf=true): the same texts
crlf=$tmp/natron-crlf
mkdir -p "$crlf/components"
for f in bundled-libraries.txt components/README.md components/LICENSE-libvorbis.txt components/LICENSE-libpng.txt components/LICENSE-zlib.txt; do
    sed -e $'s/$/\r/' "$here/../../tools/license/$f" > "$crlf/$f"
done
NATRON_LICENSE_DIR=$crlf collect win-crlf -o "$tmp/win/crlf" windows "$b" "$u"
check "windows, CRLF lists: status, the same licence files" "0
$(files "$lic")" "$status
$(files "$tmp/win/crlf")"
# a licence text of Natron's lists that can't be copied: an error
sed 's/; LICENSE-libvorbis.txt/; LICENSE-libvorbis.txt LICENSE-nonexistent.txt/' \
    "$here/../../tools/license/bundled-libraries.txt" > "$crlf/bundled-libraries.txt"
NATRON_LICENSE_DIR=$crlf collect win-nocopy -o "$tmp/win/nocopy" windows "$b" "$u"
check "windows, a licence text that can't be copied: status 2, an error" "2 1" \
    "$status $(grep -c "^Error: can't copy $crlf/components/LICENSE-nonexistent.txt (of libvorbis, " "$tmp/win-nocopy.out")"
# the SPDX texts, for a package that Natron's lists don't have
rm -f "$b/Contents/Win64/libvorbis-0.dll" "$b/Contents/Win64/libodd-1.dll"
mv "$b/Contents/Win64/libpng16-16.dll" "$b/Contents/Win64/libpong-16.dll"
printf '%s\n' "libpong-16.dll C:\\msys64${u//\//\\}\\bin\\libpng16-16.dll" >"$tmp/win/sources.txt"
echo "zlib1.dll $u/bin/zlib1.dll" >> "$tmp/win/sources.txt"
collect win2 -s -f "$tmp/win/sources.txt" -o "$tmp/win/lic2" windows "$b" "$u"
check "windows, a Windows path in the sources (cygpath -u)" 1 "$(grep -c "^libpong-16.dll: /c/msys64$u/bin/libpng16-16.dll" "$tmp/win2.out")"
# (the stand-in cygpath gives a path that doesn't exist, so the library has no package)
check "windows -s: an unknown library fails" 1 "$status"
echo "libpong-16.dll $u/bin/libpng16-16.dll" > "$tmp/win/sources.txt"
echo "zlib1.dll $u/bin/zlib1.dll" >> "$tmp/win/sources.txt"
collect win3 -s -f "$tmp/win/sources.txt" -o "$tmp/win/lic3" windows "$b" "$u"
check "windows: SPDX texts (spdx:MIT and the legacy LGPL, whose download fails: -s fails)" "1
LIBRARIES.txt
mingw-w64-ucrt-x86_64-libpng/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-zlib/LICENSE-zlib.txt
mingw-w64-ucrt-x86_64-zlib/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-zlib/README.md
mingw-w64-ucrt-x86_64-zlib/zlib/LICENSE
mingw-w64-ucrt-x86_64-zlib/zlib/copyright
spdx/MIT.txt" "$status
$(files "$tmp/win/lic3")"
check "windows: the failed SPDX download is a warning" 1 \
    "$(grep -c '^::warning::MSYS2 package mingw-w64-ucrt-x86_64-libpng (libpong-16.dll): could not download the SPDX text of LGPL-2.0-or-later ' "$tmp/win3.out")"
check "windows: PACKAGE-INFO.txt lists the SPDX texts" \
    "Licence texts (SPDX): spdx/MIT.txt" "$(tail -1 "$tmp/win/lic3/mingw-w64-ucrt-x86_64-libpng/PACKAGE-INFO.txt")"
# packages that Natron's lists have, whose declared licences differ from their component's:
# MSYS2's ffmpeg is spdx:GPL-3.0-or-later, FFmpeg's texts GPL-2.0 and LGPL-2.1 (both texts);
# natron_seexpr-git's legacy "Apache2" is only a category (SeExpr's texts alone, Disney's
# LICENSE-SeExpr.txt and LICENSE-Apache-2.0.txt)
mklib "$u/bin/avcodec-62.dll"
mklib "$u/bin/libSeExpr2.dll"
cat >> "$db/pacman" <<EOF
$u/bin/avcodec-62.dll mingw-w64-ucrt-x86_64-ffmpeg 9.1-2
I mingw-w64-ucrt-x86_64-ffmpeg spdx:GPL-3.0-or-later
$u/bin/libSeExpr2.dll mingw-w64-ucrt-x86_64-natron_seexpr-git 2.11-1
I mingw-w64-ucrt-x86_64-natron_seexpr-git Apache2
EOF
b=$tmp/win/Declared.ofx.bundle
mklib "$b/Contents/Win64/Declared.ofx"
cp "$u/bin/avcodec-62.dll" "$u/bin/libSeExpr2.dll" "$b/Contents/Win64/"
collect win4 -s windows "$b" "$u"
lic=$b/Contents/Resources/Licenses
check "windows, declared licences: status, licence files" "0
LIBRARIES.txt
mingw-w64-ucrt-x86_64-ffmpeg/LICENSE-GPL-2.0.txt
mingw-w64-ucrt-x86_64-ffmpeg/LICENSE-LGPL-2.1.txt
mingw-w64-ucrt-x86_64-ffmpeg/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-ffmpeg/README.md
mingw-w64-ucrt-x86_64-natron_seexpr-git/LICENSE-Apache-2.0.txt
mingw-w64-ucrt-x86_64-natron_seexpr-git/LICENSE-SeExpr.txt
mingw-w64-ucrt-x86_64-natron_seexpr-git/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-natron_seexpr-git/README.md
spdx/GPL-3.0-or-later.txt" "$status
$(files "$lic")"
check "windows, declared licences: PACKAGE-INFO.txt lists both" \
    "Licence texts (Natron's tools/license/components): FFmpeg: LICENSE-GPL-2.0.txt LICENSE-LGPL-2.1.txt
Licence texts (SPDX): spdx/GPL-3.0-or-later.txt" "$(tail -2 "$lic/mingw-w64-ucrt-x86_64-ffmpeg/PACKAGE-INFO.txt")"
check "windows, a legacy licence name: no SPDX text" "Licence texts (SPDX): none" \
    "$(tail -1 "$lic/mingw-w64-ucrt-x86_64-natron_seexpr-git/PACKAGE-INFO.txt")"
check "windows, declared licences: the notice names both" 1 \
    "$(grep -c '^::notice::MSYS2 package mingw-w64-ucrt-x86_64-ffmpeg (avcodec-62.dll) has no licence file: Natron.s licence texts of FFmpeg: LICENSE-GPL-2.0.txt LICENSE-LGPL-2.1.txt; the SPDX texts spdx/GPL-3.0-or-later.txt$' "$tmp/win4.out")"
# a library that a plug-in repository's MSYS2 bundle has and Natron's packages don't: openfx-io's
# opencore-amr, through MSYS2's FFmpeg, whose package installs no licence file and has pacman's
# legacy "Apache". Natron's lists have its component: it gets its texts (the NOTICE that the Apache
# 2.0 asks for), not the SPDX Apache-2.0 text alone
amr="libopencore-amrnb-0.dll libopencore-amrwb-0.dll"
for l in $amr; do mklib "$u/bin/$l"; done
cat >> "$db/pacman" <<EOF2
$u/bin/libopencore-amrnb-0.dll mingw-w64-ucrt-x86_64-opencore-amr 0.1.6-1
$u/bin/libopencore-amrwb-0.dll mingw-w64-ucrt-x86_64-opencore-amr 0.1.6-1
I mingw-w64-ucrt-x86_64-opencore-amr Apache
EOF2
b=$tmp/win/Amr.ofx.bundle
mklib "$b/Contents/Win64/Amr.ofx"
for l in $amr; do cp "$u/bin/$l" "$b/Contents/Win64/"; done
collect win-amr -s windows "$b" "$u"
lic=$b/Contents/Resources/Licenses
check "windows, opencore-amr (openfx-io's MSYS2 FFmpeg): status, LIBRARIES.txt, licence files" "0
libopencore-amrnb-0.dll mingw-w64-ucrt-x86_64-opencore-amr 0.1.6-1
libopencore-amrwb-0.dll mingw-w64-ucrt-x86_64-opencore-amr 0.1.6-1
LIBRARIES.txt
mingw-w64-ucrt-x86_64-opencore-amr/LICENSE-Apache-2.0.txt
mingw-w64-ucrt-x86_64-opencore-amr/LICENSE-opencore-amr.txt
mingw-w64-ucrt-x86_64-opencore-amr/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-opencore-amr/README.md" "$status
$(LC_ALL=C sort "$lic/LIBRARIES.txt")
$(files "$lic")"
check "windows, opencore-amr: in Natron's lists" 0 "$(grep -c '^::notice::not in Natron' "$tmp/win-amr.out")"
check "windows, opencore-amr: PACKAGE-INFO.txt names its component's texts" \
    "Licence texts (Natron's tools/license/components): opencore-amr: LICENSE-Apache-2.0.txt LICENSE-opencore-amr.txt
Licence texts (SPDX): none" "$(tail -2 "$lic/mingw-w64-ucrt-x86_64-opencore-amr/PACKAGE-INFO.txt")"
# a package that ships its own licence files, Cairo's (COPYING and the LGPL-2.1, as MSYS2's cairo
# and mpg123): also Natron's texts of its component, the README.md that conveys it under the GPL
# 3.0 and the GPL 3.0 text
mklib "$u/bin/libcairo-2.dll"
mklib "$u/share/licenses/cairo/COPYING"
mklib "$u/share/licenses/cairo/COPYING-LGPL-2.1"
cat >> "$db/pacman" <<EOF
$u/bin/libcairo-2.dll mingw-w64-ucrt-x86_64-cairo 1.18.4-1
L mingw-w64-ucrt-x86_64-cairo $u/share/licenses/cairo/COPYING
L mingw-w64-ucrt-x86_64-cairo $u/share/licenses/cairo/COPYING-LGPL-2.1
I mingw-w64-ucrt-x86_64-cairo spdx:LGPL-2.1-only OR MPL-1.1
EOF
b=$tmp/win/Cairo.ofx.bundle
mklib "$b/Contents/Win64/Cairo.ofx"
cp "$u/bin/libcairo-2.dll" "$b/Contents/Win64/"
collect win5 -s windows "$b" "$u"
check "windows, a package with its own licence files: status, also its component's texts" "0
LIBRARIES.txt
mingw-w64-ucrt-x86_64-cairo/LICENSE-GPL-3.0.txt
mingw-w64-ucrt-x86_64-cairo/LICENSE-LGPL-2.1.txt
mingw-w64-ucrt-x86_64-cairo/PACKAGE-INFO.txt
mingw-w64-ucrt-x86_64-cairo/README.md
mingw-w64-ucrt-x86_64-cairo/cairo/COPYING
mingw-w64-ucrt-x86_64-cairo/cairo/COPYING-LGPL-2.1" "$status
$(files "$b/Contents/Resources/Licenses")"
check "windows: the README.md that conveys Cairo under the GPL 3.0" yes \
    "$(grep -q '^\* Cairo (LGPL 2\.1 or MPL 1\.1; these binaries convey it under the GPL 3\.0' "$b/Contents/Resources/Licenses/mingw-w64-ucrt-x86_64-cairo/README.md" && echo yes || echo no)"

# 4. macOS (MacPorts): a symlink whose target belongs to another port (openssl's stub, openssl3),
# a framework (its binary), a port without licence file (SPDX texts from its licence names; one
# that SPDX doesn't have), a port whose only "licence" files are third-party ones, with the same
# name (qt6-qtbase: both kept, by path, and Natron's Qt texts), a port without licence file that
# Natron's lists have, whose licence category isn't an SPDX id (bzip2 "BSD": Natron's texts
# only, not BSD-3-Clause's)
m=$tmp/opt/local
mklib "$m/libexec/openssl3/lib/libcrypto.3.dylib"
mkdir -p "$m/lib"
ln -s ../libexec/openssl3/lib/libcrypto.3.dylib "$m/lib/libcrypto.3.dylib"
mklib "$m/share/doc/openssl3/LICENSE.txt"
mklib "$m/Library/Frameworks/Python.framework/Versions/3.13/Python"
ln -s Versions/3.13/Python "$m/Library/Frameworks/Python.framework/Python"
mklib "$m/Library/Frameworks/Python.framework/Versions/3.13/lib/python3.13/LICENSE.txt"
mklib "$m/lib/libmyth.0.dylib"
mklib "$m/lib/libbz2.1.0.dylib"
q=$m/libexec/qt6/lib/QtCore.framework
mklib "$q/Versions/A/QtCore"
ln -s Versions/A/QtCore "$q/QtCore"
for d in extra-cmake-modules kwin; do mklib "$m/libexec/qt6/lib/cmake/Qt6/3rdparty/$d/COPYING-CMAKE-SCRIPTS"; done
cat > "$db/port" <<EOF
$m/lib/libcrypto.3.dylib openssl @3_0
$m/libexec/openssl3/lib/libcrypto.3.dylib openssl3 @3.6.0_0
C openssl3 $m/share/doc/openssl3/LICENSE.txt
$m/Library/Frameworks/Python.framework/Versions/3.13/Python python313 @3.13.9_0
C python313 $m/Library/Frameworks/Python.framework/Versions/3.13/lib/python3.13/LICENSE.txt
$m/lib/libmyth.0.dylib myth @1.0_0
I myth {LGPL-2.1+ Bogus-1}
$m/lib/libbz2.1.0.dylib bzip2 @1.0.8_0
I bzip2 BSD
$q/Versions/A/QtCore qt6-qtbase @6.9.3_0
C qt6-qtbase $m/libexec/qt6/lib/cmake/Qt6/3rdparty/extra-cmake-modules/COPYING-CMAKE-SCRIPTS
C qt6-qtbase $m/libexec/qt6/lib/cmake/Qt6/3rdparty/kwin/COPYING-CMAKE-SCRIPTS
EOF
b=$tmp/mac/Plugin.ofx.bundle
mklib "$b/Contents/MacOS/Plugin.ofx"
mklib "$b/Contents/Libraries/libcrypto.3.dylib"
mklib "$b/Contents/Libraries/libmyth.0.dylib"
mklib "$b/Contents/Libraries/libbz2.1.0.dylib"
mklib "$b/Contents/Libraries/README.txt"
mkdir -p "$b/Contents/Frameworks"
cp -R "$m/Library/Frameworks/Python.framework" "$q" "$b/Contents/Frameworks/"
collect mac -s macos "$b" "$m"
lic=$b/Contents/Resources/Licenses
check "macos: status" 0 "$status"
check "macos: LIBRARIES.txt (not README.txt; the versions without port's @)" "Python.framework python313 3.13.9_0
QtCore.framework qt6-qtbase 6.9.3_0
libbz2.1.0.dylib bzip2 1.0.8_0
libcrypto.3.dylib openssl3 3.6.0_0
libmyth.0.dylib myth 1.0_0" "$(LC_ALL=C sort "$lic/LIBRARIES.txt")"
check "macos: licence files" "LIBRARIES.txt
bzip2/LICENSE-bzip2.txt
bzip2/PORT-INFO.txt
bzip2/README.md
myth/PORT-INFO.txt
openssl3/LICENSE-OpenSSL.txt
openssl3/README.md
openssl3/share/doc/openssl3/LICENSE.txt
python313/LICENSE-Python.txt
python313/Library/Frameworks/Python.framework/Versions/3.13/lib/python3.13/LICENSE.txt
python313/README.md
qt6-qtbase/LICENSE-GPL-2.0.txt
qt6-qtbase/LICENSE-GPL-3.0.txt
qt6-qtbase/LICENSE-LGPL-3.0.txt
qt6-qtbase/LICENSE-Qt-LGPL.txt
qt6-qtbase/README.md
qt6-qtbase/libexec/qt6/lib/cmake/Qt6/3rdparty/extra-cmake-modules/COPYING-CMAKE-SCRIPTS
qt6-qtbase/libexec/qt6/lib/cmake/Qt6/3rdparty/kwin/COPYING-CMAKE-SCRIPTS
spdx/LGPL-2.1-or-later.txt" "$(files "$lic")"
check "macos: a listed port's licence category: no SPDX text" "Licence texts (SPDX): none" \
    "$(tail -1 "$lic/bzip2/PORT-INFO.txt")"

# a second copy of a framework below the SDK (MacPorts' qt5 and qt6), without -f: the copy that
# the bundled one matches (here, identical content), no warning; a transfer that breaks after the
# HTTP 200: a warning, no truncated text
mkdir -p "$m/libexec/qt5/lib/QtCore.framework/Versions/5"
echo "another QtCore" > "$m/libexec/qt5/lib/QtCore.framework/Versions/5/QtCore"
ln -s Versions/5/QtCore "$m/libexec/qt5/lib/QtCore.framework/QtCore"
sed "s/^I myth .*/I myth {LGPL-2.1+ MPL-1.1}/" "$db/port" > "$db/port.new" && mv "$db/port.new" "$db/port"
collect mac2 -s -o "$tmp/mac/lic2" macos "$b" "$m"
check "macos, two copies: the matching one, qt6's (-s: only the SPDX warning)" "1 QtCore.framework qt6-qtbase 6.9.3_0 0" \
    "$status $(grep '^QtCore' "$tmp/mac/lic2/LIBRARIES.txt") $(grep -c 'several copies' "$tmp/mac2.out")"
check "macos, a broken SPDX transfer: a warning, no text" "1 no" \
    "$(grep -c '^::warning::MacPorts port myth (libmyth.0.dylib): could not download the SPDX text of MPL-1.1 ' "$tmp/mac2.out") $([ -e "$tmp/mac/lic2/spdx/MPL-1.1.txt" ] && echo yes || echo no)"
# two copies of a library of the same name (giflib5's and giflib6's libgif.7.dylib), the bundled
# one changed (install_name_tool, codesign): the one whose LC_UUID it has (a fake otool -l)
cat > "$tmp/bin/otool" <<'EOF2'
#!/bin/bash
[ "$1" = -l ] && sed -n 's/^uuid=/    uuid /p' "$2"
EOF2
chmod +x "$tmp/bin/otool"
for v in 5 6; do
    mkdir -p "$m/libexec/giflib$v/lib"
    printf '%s\n' "giflib $v" "uuid=0000000$v-AAAA" > "$m/libexec/giflib$v/lib/libgif.7.dylib"
    echo "$m/libexec/giflib$v/lib/libgif.7.dylib giflib$v @$v.0_0" >> "$db/port"
done
gb=$tmp/mac/Gif.ofx.bundle
mklib "$gb/Contents/MacOS/Gif.ofx"
mkdir -p "$gb/Contents/Libraries"
printf '%s\n' "giflib 6, relinked" "uuid=00000006-AAAA" > "$gb/Contents/Libraries/libgif.7.dylib"
collect gif -o "$tmp/mac/lic-gif" macos "$gb" "$m"
check "macos, two same-name libraries: the one with the bundled LC_UUID" "giflib6" \
    "$(awk '$1 == "libgif.7.dylib" {print $2}' "$tmp/mac/lic-gif/LIBRARIES.txt")"
printf '%s\n' "giflib 7?" "uuid=00000007-AAAA" > "$gb/Contents/Libraries/libgif.7.dylib"
collect gif2 -o "$tmp/mac/lic-gif2" macos "$gb" "$m"
check "macos, two same-name libraries, none matching: status 2, both paths" "2 1" \
    "$status $(grep -c "^Error: libgif.7.dylib: the SDK has several copies (.*giflib5/lib/libgif.7.dylib .*giflib6/lib/libgif.7.dylib .*), and 0 of them match" "$tmp/gif2.out")"
cp "$m/libexec/giflib6/lib/libgif.7.dylib" "$m/libexec/giflib5/lib/libgif.7.dylib"
cp "$m/libexec/giflib6/lib/libgif.7.dylib" "$gb/Contents/Libraries/libgif.7.dylib"
collect gif3 -o "$tmp/mac/lic-gif3" macos "$gb" "$m"
check "macos, two same-name libraries, both matching: status 2" "2 1" \
    "$status $(grep -c '^Error: libgif.7.dylib: .*, and 2 of them match' "$tmp/gif3.out")"
rm -rf "$m/libexec/giflib5" "$m/libexec/giflib6"

# 5. usage errors
collect usage1 solaris "$b"
check "an unknown platform: status 2" 2 "$status"
collect usage2 linux "$tmp/nonexistent"
check "no bundle: status 2" 2 "$status"
collect usage3 linux "$b" "$tmp/mac"
check "a Linux SDK without natron-sdk.txt: status 2" 2 "$status"
NATRON_LICENSE_DIR=$tmp/nonexistent collect usage4 macos "$b" "$m"
check "no Natron lists: status 2" 2 "$status"
mkdir -p "$tmp/empty.ofx.bundle/Libraries"
collect usage5 linux "$tmp/empty.ofx.bundle"
check "no library: status 1" 1 "$status"

if [ "$failed" != 0 ]; then
    echo "Some tests failed (outputs: run with the trap removed to keep $tmp)"
    exit 1
fi
echo "All tests passed"
